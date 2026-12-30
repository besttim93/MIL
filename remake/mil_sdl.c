#include "mil_reconstructed.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    PCX_HEADER_SIZE = 128, PCX_PALETTE_SIZE = 769,
    DIALOG_TOP = 128, DIALOG_HEIGHT = 67
};

typedef struct {
    uint8_t pixels[MIL_SCREEN_WIDTH * MIL_SCREEN_HEIGHT];
    SDL_Color palette[256];
} PcxImage;

typedef struct {
    SDL_Texture *texture;
    unsigned first_word, pages, page;
} Dialogue;

typedef struct {
    uint8_t map[MIL_MAP_WIDTH * MIL_MAP_HEIGHT];
    uint8_t attributes[MIL_ATTRIBUTE_BYTES];
    PcxImage tiles_image;
    PcxImage sprites_image;
    PcxImage npc_image;
    SDL_Texture *tiles;
    SDL_Texture *overlays;
    SDL_Texture *sprites;
    SDL_Texture *npcs_texture;
    MilNpc npcs[MIL_NPC_LIMIT];
    int npc_count;
    uint8_t npc_block[MIL_NPC_BLOCK_BYTES];
    uint8_t *dialog_text, *dialog_glyphs;
    size_t dialog_text_size, dialog_glyphs_size;
    Dialogue dialogue;
} SceneAssets;

static unsigned little16(const uint8_t *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static int read_file(const char *path, uint8_t **data, size_t *size)
{
    FILE *f = fopen(path, "rb");
    long length;
    uint8_t *buffer;

    if (!f) {
        fprintf(stderr, "%s: %s\n", path, strerror(errno));
        return 0;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (length = ftell(f)) < 0 ||
        fseek(f, 0, SEEK_SET) != 0) {
        fprintf(stderr, "%s: cannot determine file size\n", path);
        fclose(f);
        return 0;
    }
    buffer = malloc((size_t)length ? (size_t)length : 1);
    if (!buffer) {
        fprintf(stderr, "%s: out of memory\n", path);
        fclose(f);
        return 0;
    }
    if (fread(buffer, 1, (size_t)length, f) != (size_t)length) {
        fprintf(stderr, "%s: cannot read file\n", path);
        free(buffer);
        fclose(f);
        return 0;
    }
    if (fclose(f) != 0) {
        fprintf(stderr, "%s: cannot close file\n", path);
        free(buffer);
        return 0;
    }
    *data = buffer;
    *size = (size_t)length;
    return 1;
}

/* Original SSS files used here are 320x200, 8-bit, single-plane PCX files. */
static int load_pcx(const char *path, PcxImage *image)
{
    uint8_t *data;
    size_t size, pos, output, palette_offset;
    unsigned bytes_per_line, x_min, y_min, x_max, y_max;
    int ok = 0;

    if (!read_file(path, &data, &size))
        return 0;
    if (size < PCX_HEADER_SIZE + PCX_PALETTE_SIZE) {
        fprintf(stderr, "%s: truncated PCX file\n", path);
        goto done;
    }
    x_min = little16(data + 4);
    y_min = little16(data + 6);
    x_max = little16(data + 8);
    y_max = little16(data + 10);
    bytes_per_line = little16(data + 66);
    palette_offset = size - PCX_PALETTE_SIZE;
    if (data[0] != 10 || data[2] != 1 || data[3] != 8 || data[65] != 1 ||
        x_max < x_min || y_max < y_min ||
        x_max - x_min + 1 != MIL_SCREEN_WIDTH ||
        y_max - y_min + 1 != MIL_SCREEN_HEIGHT ||
        bytes_per_line != MIL_SCREEN_WIDTH || data[palette_offset] != 12) {
        fprintf(stderr, "%s: unsupported PCX format\n", path);
        goto done;
    }
    pos = PCX_HEADER_SIZE;
    output = 0;
    while (output < sizeof(image->pixels)) {
        unsigned value, count = 1;
        if (pos >= palette_offset) {
            fprintf(stderr, "%s: truncated PCX pixels\n", path);
            goto done;
        }
        value = data[pos++];
        if ((value & 0xc0) == 0xc0) {
            count = value & 0x3f;
            if (count == 0 || pos >= palette_offset) {
                fprintf(stderr, "%s: invalid PCX run\n", path);
                goto done;
            }
            value = data[pos++];
        }
        if (count > sizeof(image->pixels) - output) {
            fprintf(stderr, "%s: PCX run exceeds image\n", path);
            goto done;
        }
        memset(image->pixels + output, (int)value, count);
        output += count;
    }
    for (unsigned i = 0; i < 256; ++i) {
        image->palette[i].r = data[palette_offset + 1 + i * 3];
        image->palette[i].g = data[palette_offset + 2 + i * 3];
        image->palette[i].b = data[palette_offset + 3 + i * 3];
        image->palette[i].a = 255;
    }
    ok = 1;
done:
    free(data);
    return ok;
}

static int load_fixed_file(const char *path, uint8_t *output, size_t expected)
{
    uint8_t *data;
    size_t size;
    if (!read_file(path, &data, &size))
        return 0;
    if (size != expected) {
        fprintf(stderr, "%s: expected %zu bytes, got %zu\n", path, expected, size);
        free(data);
        return 0;
    }
    memcpy(output, data, size);
    free(data);
    return 1;
}

static SDL_Texture *image_texture(SDL_Renderer *renderer, const PcxImage *image,
                                  int transparent)
{
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(
        0, MIL_SCREEN_WIDTH, MIL_SCREEN_HEIGHT, 8, SDL_PIXELFORMAT_INDEX8);
    SDL_Texture *texture;
    if (!surface) {
        fprintf(stderr, "SDL_CreateRGBSurfaceWithFormat: %s\n", SDL_GetError());
        return NULL;
    }
    if (SDL_SetPaletteColors(surface->format->palette, image->palette, 0, 256) < 0) {
        fprintf(stderr, "SDL_SetPaletteColors: %s\n", SDL_GetError());
        SDL_FreeSurface(surface);
        return NULL;
    }
    for (int y = 0; y < MIL_SCREEN_HEIGHT; ++y)
        memcpy((uint8_t *)surface->pixels + y * surface->pitch,
               image->pixels + y * MIL_SCREEN_WIDTH, MIL_SCREEN_WIDTH);
    if (transparent && SDL_SetColorKey(surface, SDL_TRUE, 255) < 0) {
        fprintf(stderr, "SDL_SetColorKey: %s\n", SDL_GetError());
        SDL_FreeSurface(surface);
        return NULL;
    }
    texture = SDL_CreateTextureFromSurface(renderer, surface);
    if (!texture)
        fprintf(stderr, "SDL_CreateTextureFromSurface: %s\n", SDL_GetError());
    SDL_FreeSurface(surface);
    return texture;
}

static void free_scene(SceneAssets *assets)
{
    if (!assets) return;
    if (assets->dialogue.texture) SDL_DestroyTexture(assets->dialogue.texture);
    if (assets->sprites) SDL_DestroyTexture(assets->sprites);
    if (assets->overlays) SDL_DestroyTexture(assets->overlays);
    if (assets->tiles) SDL_DestroyTexture(assets->tiles);
    if (assets->npcs_texture) SDL_DestroyTexture(assets->npcs_texture);
    free(assets->dialog_text);
    free(assets->dialog_glyphs);
    free(assets);
}

static int scene_path(char *path, size_t size, const char *dir, const char *name)
{
    int length = snprintf(path, size, "%s/%s", dir, name);
    return length >= 0 && (size_t)length < size;
}

static SceneAssets *load_scene(SDL_Renderer *renderer, const char *dir, MilSceneId id)
{
    const MilSceneAssets *files = mil_scene_assets(id);
    SceneAssets *assets;
    char path[1024];

    if (!files) {
        fprintf(stderr, "Invalid scene ID: %d\n", (int)id);
        return NULL;
    }
    assets = calloc(1, sizeof(*assets));
    if (!assets) {
        fprintf(stderr, "Cannot allocate scene assets\n");
        return NULL;
    }
#define SCENE_PATH(name) scene_path(path, sizeof(path), dir, files->name)
    if (!SCENE_PATH(map) || !load_fixed_file(path, assets->map, sizeof(assets->map)) ||
        !SCENE_PATH(attributes) || !load_fixed_file(path, assets->attributes, sizeof(assets->attributes)) ||
        !SCENE_PATH(tiles) || !load_pcx(path, &assets->tiles_image) ||
        !SCENE_PATH(sprites) || !load_pcx(path, &assets->sprites_image)) {
        fprintf(stderr, "Cannot load scene assets (check DATA path and files)\n");
        free_scene(assets);
        return NULL;
    }
#undef SCENE_PATH
    assets->tiles = image_texture(renderer, &assets->tiles_image, 0);
    assets->overlays = image_texture(renderer, &assets->tiles_image, 1);
    assets->sprites = image_texture(renderer, &assets->sprites_image, 1);
    if (!assets->tiles || !assets->overlays || !assets->sprites) {
        free_scene(assets);
        return NULL;
    }
    {
        uint8_t *data = NULL;
        size_t size = 0;
        if (!scene_path(path, sizeof(path), dir, "TALK_DAT") ||
            !read_file(path, &data, &size)) {
            fprintf(stderr, "Cannot load NPC data\n");
            free_scene(assets);
            return NULL;
        }
        if (files->npc_offset > size || size - files->npc_offset < MIL_NPC_BLOCK_BYTES) {
            fprintf(stderr, "%s: truncated NPC data\n", path);
            free(data);
            free_scene(assets);
            return NULL;
        }
        memcpy(assets->npc_block, data + files->npc_offset, MIL_NPC_BLOCK_BYTES);
        free(data);
        assets->npc_count = mil_read_static_npcs(assets->npc_block, MIL_NPC_BLOCK_BYTES,
                                                  assets->npcs, MIL_NPC_LIMIT);
        if (assets->npc_count < 0 ||
            !scene_path(path, sizeof(path), dir, files->npc_sprites) ||
            !load_pcx(path, &assets->npc_image) ||
            !scene_path(path, sizeof(path), dir, files->dialog_text) ||
            !read_file(path, &assets->dialog_text, &assets->dialog_text_size) ||
            !scene_path(path, sizeof(path), dir, files->dialog_glyphs) ||
            !read_file(path, &assets->dialog_glyphs, &assets->dialog_glyphs_size)) {
            fprintf(stderr, "Cannot load scene NPC or dialogue data\n");
            free_scene(assets);
            return NULL;
        }
        assets->npcs_texture = image_texture(renderer, &assets->npc_image, 1);
        if (!assets->npcs_texture) {
            free_scene(assets);
            return NULL;
        }
    }
    return assets;
}

static int dialog_pixel(SDL_Surface *surface, int x, int y, Uint32 color)
{
    Uint32 *row;
    if (x < 0 || x >= surface->w || y < 0 || y >= surface->h)
        return 0;
    row = (Uint32 *)((uint8_t *)surface->pixels + y * surface->pitch);
    row[x] = color;
    return 1;
}

static SDL_Texture *dialog_page(SDL_Renderer *renderer, const SceneAssets *assets,
                                unsigned first_word, unsigned page)
{
    static const uint8_t marks[][7] = {
        {0, 0, 0, 0, 0, 6, 6}, {0, 0, 0, 0, 0, 6, 4},
        {4, 4, 4, 4, 0, 0, 4}, {14, 17, 1, 2, 4, 0, 4},
        {0, 6, 6, 0, 6, 6, 0}, {14, 8, 8, 8, 8, 8, 14},
        {14, 2, 2, 2, 2, 2, 14}
    };
    size_t start = (size_t)first_word + (size_t)page * 90;
    size_t position = start, limit;
    int x = 32, y = 9, cells = 0, locked = 0;
    SDL_Surface *surface = NULL;
    SDL_Texture *texture = NULL;
    Uint32 ink;
    if (start > assets->dialog_text_size / 2) goto invalid;
    limit = start + 90;
    if (limit > assets->dialog_text_size / 2) limit = assets->dialog_text_size / 2;
    surface = SDL_CreateRGBSurfaceWithFormat(0, MIL_SCREEN_WIDTH, DIALOG_HEIGHT, 32,
                                             SDL_PIXELFORMAT_RGBA32);
    if (!surface) goto sdl_error;
    if (SDL_FillRect(surface, NULL, SDL_MapRGBA(surface->format, 0, 0, 0, 0)) < 0)
        goto sdl_error;
    if (SDL_LockSurface(surface) < 0) goto sdl_error;
    locked = 1;
    ink = SDL_MapRGB(surface->format, 245, 240, 218);
    while (cells < 50 && position < limit) {
        unsigned word = little16(assets->dialog_text + position++ * 2);
        if ((word & 0xff00) != 0xff00) {
            size_t glyph = (size_t)word * 30;
            if (glyph + 30 > assets->dialog_glyphs_size) goto invalid;
            for (int row = 0; row < 15; ++row) {
                unsigned bits = (unsigned)assets->dialog_glyphs[glyph + row * 2] << 8 |
                                assets->dialog_glyphs[glyph + row * 2 + 1];
                for (int col = 0; col < 16; ++col)
                    if ((bits & (0x8000u >> col)) &&
                        !dialog_pixel(surface, x + col, y + row, ink))
                        goto invalid;
            }
            x += 16;
        } else {
            unsigned code = word & 0xff;
            int mark = -1;
            if (code == 0x0a || code == 0x0d || code == 0x20) continue;
            if (code == 0x40) {
                x += 8;
                y += x / MIL_SCREEN_WIDTH;
                x %= MIL_SCREEN_WIDTH;
                continue;
            }
            if (code == 0x7e) {
                x += 64;
                y += 16 + x / MIL_SCREEN_WIDTH;
                x %= MIL_SCREEN_WIDTH;
                continue;
            }
            else if (code == 0x5f) x += 16;
            else {
                if (code == '.') mark = 0;
                else if (code == ',') mark = 1;
                else if (code == '!') mark = 2;
                else if (code == '?') mark = 3;
                else if (code == ':') mark = 4;
                else if (code == '[') mark = 5;
                else if (code == ']') mark = 6;
                else if (code != '#') goto invalid;
                if (mark >= 0)
                    for (int row = 0; row < 7; ++row)
                        for (int col = 0; col < 5; ++col)
                            if ((marks[mark][row] & (0x10 >> col)) &&
                                !dialog_pixel(surface, x + col, y + 5 + row, ink))
                                goto invalid;
                x += 8;
            }
        }
        y += x / MIL_SCREEN_WIDTH;
        x %= MIL_SCREEN_WIDTH;
        ++cells;
    }
    if (cells != 50) goto invalid;
    SDL_UnlockSurface(surface);
    locked = 0;
    texture = SDL_CreateTextureFromSurface(renderer, surface);
    if (!texture) goto sdl_error;
    if (SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND) < 0) {
        SDL_DestroyTexture(texture);
        texture = NULL;
        goto sdl_error;
    }
    SDL_FreeSurface(surface);
    return texture;
invalid:
    fprintf(stderr, "Invalid or unsupported dialogue data at word %zu\n", position);
    goto done;
sdl_error:
    fprintf(stderr, "SDL dialogue rendering: %s\n", SDL_GetError());
done:
    if (locked) SDL_UnlockSurface(surface);
    SDL_FreeSurface(surface);
    return NULL;
}

static int begin_dialogue(SDL_Window *window, SDL_Renderer *renderer,
                          SceneAssets *assets, const MilNpc *npc)
{
    size_t offset = 722u + npc->script_offset;
    uint8_t *script, *entry;
    unsigned count, current, first, pages;
    SDL_Texture *texture;
    if (offset > MIL_NPC_BLOCK_BYTES - 3) goto invalid;
    script = assets->npc_block + offset;
    count = script[1];
    current = script[2];
    if (!count || count > (MIL_NPC_BLOCK_BYTES - offset - 3) / 20 || current > count)
        goto invalid;
    if (current == count) current = script[0] ? 0 : count - 1;
    entry = script + 3 + current * 20;
    if (entry[0] != 0) {
        SDL_SetWindowTitle(window, "MIL prototype | NPC event not implemented");
        return 1;
    }
    first = little16(entry + 1);
    pages = little16(entry + 3);
    if (!pages || (size_t)first + (size_t)(pages - 1) * 90 >= assets->dialog_text_size / 2)
        goto invalid;
    texture = dialog_page(renderer, assets, first, 0);
    if (!texture) return 0;
    script[2] = (uint8_t)(current + 1);
    assets->dialogue.texture = texture;
    assets->dialogue.first_word = first;
    assets->dialogue.pages = pages;
    assets->dialogue.page = 0;
    SDL_SetWindowTitle(window, "MIL prototype | dialogue: Enter/Space next, Esc close");
    return 1;
invalid:
    fprintf(stderr, "Invalid NPC dialogue script at offset %zu\n", offset);
    return 0;
}

static int advance_dialogue(SDL_Renderer *renderer, SceneAssets *assets)
{
    Dialogue *dialogue = &assets->dialogue;
    SDL_Texture *next;
    if (dialogue->page + 1 >= dialogue->pages) {
        SDL_DestroyTexture(dialogue->texture);
        memset(dialogue, 0, sizeof(*dialogue));
        return 1;
    }
    next = dialog_page(renderer, assets, dialogue->first_word, dialogue->page + 1);
    if (!next) return 0;
    SDL_DestroyTexture(dialogue->texture);
    dialogue->texture = next;
    ++dialogue->page;
    return 1;
}

static int render_menu(SDL_Renderer *renderer, const SceneAssets *assets,
                       unsigned selected)
{
    const SDL_Color *palette = assets->sprites_image.palette;
    /* Position and proportions are an initial screenshot-based approximation.
       Exact original coordinates still need to be confirmed from MIL.EXE. */
    const int menu_x = 8, menu_y = 8;
    SDL_Rect background = {menu_x + 2, menu_y + 2, 136, 88};
    SDL_Rect border[] = {
        {menu_x, menu_y, 140, 92},
        {menu_x + 1, menu_y + 1, 138, 90},
        {menu_x + 2, menu_y + 2, 136, 88}
    };
    const int colors[] = {31, 28, 29};
    static const int corner_offsets[][2] = {{0, 0}, {136, 0}, {0, 88}, {136, 88}};
    static const uint8_t dots[4][4] = {
        {10, 9, 9, 10}, {9, 8, 8, 9}, {9, 8, 8, 9}, {10, 9, 9, 10}
    };

    if (SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND) < 0 ||
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 192) < 0 ||
        SDL_RenderFillRect(renderer, &background) < 0 ||
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE) < 0)
        return 0;
    for (size_t i = 0; i < sizeof(border) / sizeof(border[0]); ++i) {
        SDL_Color color = palette[colors[i]];
        if (SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255) < 0 ||
            SDL_RenderDrawRect(renderer, &border[i]) < 0)
            return 0;
    }
    for (size_t c = 0; c < sizeof(corner_offsets) / sizeof(corner_offsets[0]); ++c) {
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
                SDL_Color color = palette[dots[y][x]];
                if (SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255) < 0 ||
                    SDL_RenderDrawPoint(renderer,
                                        menu_x + corner_offsets[c][0] + x,
                                        menu_y + corner_offsets[c][1] + y) < 0)
                    return 0;
            }
        }
    }
    {
        if (selected > 5)
            return 0;
        const int col = (int)(selected % 2);
        const int row = (int)(selected / 2);
        SDL_Rect cursor = {menu_x + 9 + col * 65, menu_y + 9 + row * 25, 57, 19};
        SDL_Color color = palette[31];
        if (SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255) < 0 ||
            SDL_RenderDrawRect(renderer, &cursor) < 0)
            return 0;
    }
    return 1;
}

static int render_dialogue(SDL_Renderer *renderer, const SceneAssets *assets)
{
    const SDL_Color *palette = assets->sprites_image.palette;
    SDL_Rect background = {22, 130, 276, 63};
    SDL_Rect border[] = {{20, 128, 280, 67}, {21, 129, 278, 65}, {22, 130, 276, 63}};
    const int colors[] = {31, 28, 29};
    SDL_Rect text = {0, DIALOG_TOP, MIL_SCREEN_WIDTH, DIALOG_HEIGHT};
    static const int corners[][2] = {{20, 128}, {296, 128}, {20, 191}, {296, 191}};
    static const uint8_t dots[4][4] = {
        {10, 9, 9, 10}, {9, 8, 8, 9}, {9, 8, 8, 9}, {10, 9, 9, 10}
    };

    if (SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND) < 0 ||
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 128) < 0 ||
        SDL_RenderFillRect(renderer, &background) < 0 ||
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE) < 0)
        return 0;
    for (size_t i = 0; i < sizeof(border) / sizeof(border[0]); ++i) {
        SDL_Color color = palette[colors[i]];
        if (SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255) < 0 ||
            SDL_RenderDrawRect(renderer, &border[i]) < 0)
            return 0;
    }
    for (size_t c = 0; c < sizeof(corners) / sizeof(corners[0]); ++c) {
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
                SDL_Color color = palette[dots[y][x]];
                if (SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255) < 0 ||
                    SDL_RenderDrawPoint(renderer, corners[c][0] + x, corners[c][1] + y) < 0)
                    return 0;
            }
        }
    }
    if (assets->dialogue.texture && SDL_RenderCopy(renderer, assets->dialogue.texture, NULL, &text) < 0)
        return 0;
    if (SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255) < 0)
        return 0;
    return 1;
}

static int render_world(SDL_Renderer *renderer, SDL_Texture *tiles,
                        SDL_Texture *overlays, SDL_Texture *sprites,
                        const uint8_t *map, const uint8_t *attributes,
                        const MilWorld *world, const MilPlayerAnimation *animation,
                        uint32_t now_ms, const PcxImage *verify,
                        const PcxImage *verify_sprites, const SceneAssets *assets)
{
    int left, top;
    mil_camera(world, &left, &top);
    if (SDL_RenderClear(renderer) < 0) goto error;
    for (int y = 0; y < MIL_VIEW_ROWS; ++y) {
        for (int x = 0; x < MIL_VIEW_COLUMNS; ++x) {
            int tile = mil_map_tile(map, left + x, top + y);
            SDL_Rect src, dst = {x * MIL_TILE_SIZE, y * MIL_TILE_SIZE,
                                 MIL_TILE_SIZE, MIL_TILE_SIZE};
            if (tile < 0 || tile >= MIL_SHEET_COLUMNS * MIL_VIEW_ROWS) {
                fprintf(stderr, "Invalid map tile %d at %d,%d\n",
                        tile, left + x, top + y);
                return 0;
            }
            mil_tile_source((unsigned)tile, &src.x, &src.y);
            src.w = src.h = MIL_TILE_SIZE;
            if (SDL_RenderCopy(renderer, tiles, &src, &dst) < 0) goto error;
        }
    }
    for (int y = 0; y < MIL_VIEW_ROWS; ++y) {
        for (int x = 0; x < MIL_VIEW_COLUMNS; ++x) {
            MilAttribute attribute;
            SDL_Rect src, dst = {x * MIL_TILE_SIZE, y * MIL_TILE_SIZE,
                                 MIL_TILE_SIZE, MIL_TILE_SIZE};
            int tile;
            if (!mil_map_attribute(attributes, left + x, top + y, &attribute))
                return 0;
            tile = mil_overlay_tile(attribute);
            if (tile < 0) continue;
            if (tile >= MIL_SHEET_COLUMNS * MIL_VIEW_ROWS) {
                fprintf(stderr, "Invalid overlay tile %d at %d,%d\n",
                        tile, left + x, top + y);
                return 0;
            }
            mil_tile_source((unsigned)tile, &src.x, &src.y);
            src.w = src.h = MIL_TILE_SIZE;
            if (SDL_RenderCopy(renderer, overlays, &src, &dst) < 0) goto error;
        }
    }
    for (int i = 0; i < assets->npc_count; ++i) {
        const MilNpc *npc = &assets->npcs[i];
        unsigned offset = npc->sprite_offset + npc->direction * 40;
        SDL_Rect src = {(int)(offset % MIL_SCREEN_WIDTH), (int)(offset / MIL_SCREEN_WIDTH),
                        MIL_TILE_SIZE, MIL_TILE_SIZE};
        SDL_Rect dst = {(npc->x - left) * MIL_TILE_SIZE, (npc->y - top) * MIL_TILE_SIZE,
                        MIL_TILE_SIZE, MIL_TILE_SIZE};
        if (dst.x <= -MIL_TILE_SIZE || dst.x >= MIL_SCREEN_WIDTH ||
            dst.y <= -MIL_TILE_SIZE || dst.y >= MIL_SCREEN_HEIGHT) continue;
        if (SDL_RenderCopy(renderer, assets->npcs_texture, &src, &dst) < 0) goto error;
        if (verify) {
            int found = 0;
            for (int y = 0; y < MIL_TILE_SIZE && !found; ++y) {
                for (int x = 0; x < MIL_TILE_SIZE; ++x) {
                    uint8_t index = assets->npc_image.pixels[(src.y + y) * MIL_SCREEN_WIDTH + src.x + x];
                    SDL_Color expected = assets->npc_image.palette[index];
                    SDL_Rect sample = {dst.x + x, dst.y + y, 1, 1};
                    uint8_t pixel[4];
                    if (index == 255) continue;
                    if (SDL_RenderReadPixels(renderer, &sample, SDL_PIXELFORMAT_RGBA32, pixel, 4) < 0)
                        goto error;
                    if (pixel[0] != expected.r || pixel[1] != expected.g || pixel[2] != expected.b) {
                        fprintf(stderr, "Smoke test: NPC sprite pixel differs from asset\n");
                        return 0;
                    }
                    found = 1;
                    break;
                }
            }
            if (!found) {
                fprintf(stderr, "Smoke test: NPC sprite is empty\n");
                return 0;
            }
        }
    }
    {
        SDL_Rect src = {mil_player_sprite_x(animation, now_ms), 0,
                        MIL_TILE_SIZE, MIL_TILE_SIZE};
        SDL_Rect dst = {(world->x - left) * MIL_TILE_SIZE,
                        (world->y - top) * MIL_TILE_SIZE,
                        MIL_TILE_SIZE, MIL_TILE_SIZE};
        if (SDL_RenderCopy(renderer, sprites, &src, &dst) < 0) goto error;
        if (verify_sprites) {
            int found = 0;
            for (int y = 0; y < MIL_TILE_SIZE && !found; ++y) {
                for (int x = 0; x < MIL_TILE_SIZE; ++x) {
                    uint8_t index = verify_sprites->pixels[y * MIL_SCREEN_WIDTH + src.x + x];
                    SDL_Color expected = verify_sprites->palette[index];
                    uint8_t pixel[4];
                    SDL_Rect sample = {dst.x + x, dst.y + y, 1, 1};
                    if (index == 255) continue;
                    if (SDL_RenderReadPixels(renderer, &sample, SDL_PIXELFORMAT_RGBA32,
                                             pixel, 4) < 0) goto error;
                    if (pixel[0] != expected.r || pixel[1] != expected.g ||
                        pixel[2] != expected.b) {
                        fprintf(stderr, "Smoke test: player sprite pixel differs from asset\n");
                        return 0;
                    }
                    found = 1;
                    break;
                }
            }
            if (!found) {
                fprintf(stderr, "Smoke test: player sprite is empty\n");
                return 0;
            }
        }
    }
    if (verify) {
        int tile = mil_map_tile(map, left, top);
        int sx, sy;
        MilAttribute attribute;
        uint8_t pixel[4];
        SDL_Rect sample = {0, 0, 1, 1};
        SDL_Color expected;
        mil_tile_source((unsigned)tile, &sx, &sy);
        expected = verify->palette[verify->pixels[sy * MIL_SCREEN_WIDTH + sx]];
        if (!mil_map_attribute(attributes, left, top, &attribute)) return 0;
        tile = mil_overlay_tile(attribute);
        if (tile >= 0) {
            uint8_t pixel_index;
            mil_tile_source((unsigned)tile, &sx, &sy);
            pixel_index = verify->pixels[sy * MIL_SCREEN_WIDTH + sx];
            if (pixel_index != 255) expected = verify->palette[pixel_index];
        }
        if (SDL_RenderReadPixels(renderer, &sample, SDL_PIXELFORMAT_RGBA32,
                                 pixel, 4) < 0) goto error;
        if (pixel[0] != expected.r || pixel[1] != expected.g ||
            pixel[2] != expected.b) {
            fprintf(stderr, "Smoke test: rendered tile pixel differs from asset\n");
            return 0;
        }
        {
            int found = 0;
            for (int y = 0; y < MIL_VIEW_ROWS && !found; ++y) {
                for (int x = 0; x < MIL_VIEW_COLUMNS && !found; ++x) {
                    if (left + x == world->x && top + y == world->y) continue;
                    int occupied = 0;
                    for (int i = 0; i < assets->npc_count; ++i)
                        if (assets->npcs[i].x == left + x && assets->npcs[i].y == top + y)
                            occupied = 1;
                    if (occupied) continue;
                    if (!mil_map_attribute(attributes, left + x, top + y, &attribute))
                        return 0;
                    tile = mil_overlay_tile(attribute);
                    if (tile < 0) continue;
                    mil_tile_source((unsigned)tile, &sx, &sy);
                    for (int py = 0; py < MIL_TILE_SIZE && !found; ++py) {
                        for (int px = 0; px < MIL_TILE_SIZE; ++px) {
                            uint8_t index = verify->pixels[(sy + py) * MIL_SCREEN_WIDTH + sx + px];
                            if (index == 255) continue;
                            sample.x = x * MIL_TILE_SIZE + px;
                            sample.y = y * MIL_TILE_SIZE + py;
                            expected = verify->palette[index];
                            if (SDL_RenderReadPixels(renderer, &sample, SDL_PIXELFORMAT_RGBA32,
                                                     pixel, 4) < 0) goto error;
                            if (pixel[0] != expected.r || pixel[1] != expected.g ||
                                pixel[2] != expected.b) {
                                fprintf(stderr, "Smoke test: overlay pixel differs from asset\n");
                                return 0;
                            }
                            found = 1;
                            break;
                        }
                    }
                }
            }
            if (!found) {
                fprintf(stderr, "Smoke test: no visible overlay pixel found\n");
                return 0;
            }
        }
    }
    if (assets->dialogue.texture) {
        if (!render_dialogue(renderer, assets)) goto error;
    }
    return 1;
error:
    fprintf(stderr, "SDL rendering: %s\n", SDL_GetError());
    return 0;
}

static int render_scene(SDL_Renderer *renderer, const SceneAssets *assets,
                        const MilWorld *world, const MilPlayerAnimation *animation,
                        uint32_t now_ms, int verify)
{
    return render_world(renderer, assets->tiles, assets->overlays, assets->sprites,
                        assets->map, assets->attributes, world, animation, now_ms,
                        verify ? &assets->tiles_image : NULL,
                        verify ? &assets->sprites_image : NULL, assets);
}

static void inspect_attribute(SDL_Window *window, const uint8_t *attributes,
                              const MilWorld *world)
{
    MilAttribute attribute;
    char title[256];
    int transition;
    if (!mil_map_attribute(attributes, world->x, world->y, &attribute)) {
        fprintf(stderr, "Invalid position: %d,%d\n", world->x, world->y);
        return;
    }
    transition = mil_known_transition(attribute);
    if (transition >= 0)
        snprintf(title, sizeof(title),
                 "MIL prototype | (%d,%d) type=%u param=%u -> state=%d [not implemented]",
                 world->x, world->y, attribute.kind, attribute.parameter, transition);
    else
        snprintf(title, sizeof(title), "MIL prototype | (%d,%d) type=%u param=%u [inspect only]",
                 world->x, world->y, attribute.kind, attribute.parameter);
    SDL_SetWindowTitle(window, title);
    printf("%s\n", title);
    fflush(stdout);
}

static int handle_key(SDL_Window *window, SDL_Renderer *renderer, const char *dir,
                      SceneAssets **assets, MilScene *scene,
                      MilWorld *world, MilPlayerAnimation *animation, SDL_Keycode key)
{
    int dx = 0, dy = 0;
    MilFacing facing;
    MilMoveResult result;
    MilAttribute attribute;
    MilScene next_scene;
    MilWorld next_world;
    MilSceneResult event;
    if ((*assets)->dialogue.texture) {
        if (key == SDLK_ESCAPE) {
            SDL_DestroyTexture((*assets)->dialogue.texture);
            memset(&(*assets)->dialogue, 0, sizeof((*assets)->dialogue));
        } else if (key == SDLK_RETURN || key == SDLK_SPACE) {
            if (!advance_dialogue(renderer, *assets)) return 0;
        }
        if (!(*assets)->dialogue.texture)
            SDL_SetWindowTitle(window, "MIL - SDL2 prototype (arrows/WASD, Esc)");
        return 1;
    }
    switch (key) {
    case SDLK_LEFT:  case SDLK_a: dx = -1; facing = MIL_FACE_LEFT; break;
    case SDLK_RIGHT: case SDLK_d: dx = 1; facing = MIL_FACE_RIGHT; break;
    case SDLK_UP:    case SDLK_w: dy = -1; facing = MIL_FACE_UP; break;
    case SDLK_DOWN:  case SDLK_s: dy = 1; facing = MIL_FACE_DOWN; break;
    default: return 1;
    }
    for (int i = 0; i < (*assets)->npc_count; ++i) {
        const MilNpc *npc = &(*assets)->npcs[i];
        if (npc->x == world->x + dx && npc->y == world->y + dy) {
            mil_player_animate(animation, facing, 0, SDL_GetTicks());
            return begin_dialogue(window, renderer, *assets, npc);
        }
    }
    result = mil_move_player(world, (*assets)->attributes, dx, dy);
    mil_player_animate(animation, facing, result == MIL_MOVE_OK, SDL_GetTicks());
    if (result == MIL_MOVE_UNIMPLEMENTED) {
        SDL_SetWindowTitle(window, "MIL prototype | special terrain/interaction not implemented");
    } else if (result == MIL_MOVE_INVALID) {
        fprintf(stderr, "Invalid movement or player position\n");
        return 0;
    } else if (result == MIL_MOVE_OK) {
        if (!mil_map_attribute((*assets)->attributes, world->x, world->y, &attribute)) {
            fprintf(stderr, "Cannot read event tile\n");
            return 0;
        }
        next_scene = *scene;
        next_world = *world;
        event = mil_scene_event(&next_scene, &next_world, attribute);
        if (event == MIL_SCENE_INVALID) {
            fprintf(stderr, "Invalid scene transition\n");
            return 0;
        }
        if (event == MIL_SCENE_CHANGED) {
            SceneAssets *next_assets = load_scene(renderer, dir, next_scene.id);
            if (!next_assets) return 0;
            free_scene(*assets);
            *assets = next_assets;
            *scene = next_scene;
            *world = next_world;
            SDL_SetWindowTitle(window, "MIL prototype | scene changed");
        } else if (event == MIL_SCENE_UNIMPLEMENTED) {
            inspect_attribute(window, (*assets)->attributes, world);
        } else if (attribute.kind > 50) {
            inspect_attribute(window, (*assets)->attributes, world);
        } else {
            SDL_SetWindowTitle(window, "MIL - SDL2 prototype (arrows/WASD, Esc)");
        }
    }
    return 1;
}

static int smoke_dialogues(SDL_Window *window, SDL_Renderer *renderer, SceneAssets *assets)
{
    for (int i = 0; i < assets->npc_count; ++i) {
        const MilNpc *npc = &assets->npcs[i];
        size_t offset = 722u + npc->script_offset;
        uint8_t *script = assets->npc_block + offset;
        unsigned count = script[1], saved = script[2];
        if (!count || count > (MIL_NPC_BLOCK_BYTES - offset - 3) / 20) {
            fprintf(stderr, "Smoke test: invalid scene NPC script\n");
            return 0;
        }
        for (unsigned j = 0; j < count; ++j) {
            int supported = script[3 + j * 20] == 0;
            script[2] = (uint8_t)j;
            if (!begin_dialogue(window, renderer, assets, npc) ||
                (!!assets->dialogue.texture != supported)) {
                fprintf(stderr, "Smoke test: scene NPC dialogue failed\n");
                return 0;
            }
            while (assets->dialogue.texture)
                if (!advance_dialogue(renderer, assets)) return 0;
        }
        script[2] = (uint8_t)saved;
    }
    return 1;
}

int main(int argc, char **argv)
{
    const char *dir = NULL;
    char *base_dir = NULL;
    char default_dir[1024];
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    SceneAssets *assets = NULL;
    MilScene scene = {MIL_SCENE_OUTSIDE, {0, 0}, 0};
    MilWorld world = {58, 167};
    MilPlayerAnimation animation = {MIL_FACE_DOWN, 0, 0, 0};
    MilGameState game_state = MIL_STATE_MAP;
    unsigned menu_selection = 0;
    int running = 1, result = 1, smoke = 0;

    if (argc > 1 && strcmp(argv[1], "--smoke-test") == 0) {
        smoke = 1;
        if (argc > 2) dir = argv[2];
        if (argc > 3) goto usage;
    } else {
        if (argc > 1) dir = argv[1];
        if (argc > 2) goto usage;
    }
    if (!dir) {
        char probe[1024];
        FILE *file;
        base_dir = SDL_GetBasePath();
        if (!base_dir) {
            fprintf(stderr, "SDL_GetBasePath: %s\n", SDL_GetError());
            goto cleanup;
        }
        if (snprintf(default_dir, sizeof(default_dir), "%sDATA", base_dir) >=
            (int)sizeof(default_dir)) {
            fprintf(stderr, "Asset path is too long\n");
            goto cleanup;
        }
        if (snprintf(probe, sizeof(probe), "%s/RPIC-02", default_dir) >= (int)sizeof(probe)) {
            fprintf(stderr, "Asset path is too long\n");
            goto cleanup;
        }
        file = fopen(probe, "rb");
        if (file) {
            fclose(file);
        } else {
            if (snprintf(default_dir, sizeof(default_dir), "%s../DATA", base_dir) >=
                (int)sizeof(default_dir)) {
                fprintf(stderr, "Asset path is too long\n");
                goto cleanup;
            }
        }
        dir = default_dir;
    }
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) < 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        goto cleanup;
    }
    window = SDL_CreateWindow("MIL - SDL2 prototype (arrows/WASD, Esc)",
                              SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              smoke ? MIL_SCREEN_WIDTH : 960,
                              smoke ? MIL_SCREEN_HEIGHT : 600, SDL_WINDOW_RESIZABLE);
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        goto cleanup;
    }
    renderer = SDL_CreateRenderer(window, -1, 0);
    if (!renderer) {
        fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
        goto cleanup;
    }
    if (SDL_RenderSetLogicalSize(renderer, MIL_SCREEN_WIDTH, MIL_SCREEN_HEIGHT) < 0) {
        fprintf(stderr, "SDL_RenderSetLogicalSize: %s\n", SDL_GetError());
        goto cleanup;
    }
    assets = load_scene(renderer, dir, scene.id);
    if (!assets || !render_scene(renderer, assets, &world, &animation, SDL_GetTicks(), smoke))
        goto cleanup;
    if (smoke) {
        static const struct {
            int outside_x, outside_y;
            MilSceneId destination;
            int x, y;
            const char *exit_path;
        } cases[] = {
            {92, 164, MIL_SCENE_INTERIOR_04, 17, 16, "D"},
            {79, 150, MIL_SCENE_INTERIOR_05, 14, 13, "LLLLLL"},
            {106, 137, MIL_SCENE_INTERIOR_06, 25, 172, "DD"},
            {159, 132, MIL_SCENE_INTERIOR_36, 79, 18, "DD"}
        };
        SDL_Event key = {0}, event;
        static const struct {
            SDL_Keycode key;
            MilFacing facing;
        } directions[] = {
            {SDLK_LEFT, MIL_FACE_LEFT}, {SDLK_RIGHT, MIL_FACE_RIGHT},
            {SDLK_UP, MIL_FACE_UP}, {SDLK_DOWN, MIL_FACE_DOWN}
        };
        if (!smoke_dialogues(window, renderer, assets)) goto cleanup;
        if (world.x != 58 || world.y != 167 ||
            !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_UP) ||
            scene.id != MIL_SCENE_INTERIOR || world.x != 41 || world.y != 42 ||
            !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_DOWN) ||
            !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_DOWN) ||
            scene.id != MIL_SCENE_OUTSIDE || world.x != 58 || world.y != 167) {
            fprintf(stderr, "Smoke test: initial position or entrance failed\n");
            goto cleanup;
        }
        world.x = 60;
        world.y = 164;
        for (size_t i = 0; i < sizeof(directions) / sizeof(directions[0]); ++i) {
            if (!handle_key(window, renderer, dir, &assets, &scene, &world, &animation,
                            directions[i].key) || animation.facing != directions[i].facing ||
                !animation.walking ||
                !render_scene(renderer, assets, &world, &animation, animation.last_step_ms, 1)) {
                fprintf(stderr, "Smoke test: directional player animation failed\n");
                goto cleanup;
            }
        }
        world.x = 56;
        world.y = 165;
        if (!handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_DOWN) ||
            world.x != 56 || world.y != 165 || animation.facing != MIL_FACE_DOWN ||
            animation.walking) {
            fprintf(stderr, "Smoke test: collision was not applied\n");
            goto cleanup;
        }
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            world.x = cases[i].outside_x;
            world.y = cases[i].outside_y;
            if (!handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_UP) ||
                scene.id != cases[i].destination ||
                world.x != cases[i].x || world.y != cases[i].y ||
                !render_scene(renderer, assets, &world, &animation, SDL_GetTicks(), 1)) {
                fprintf(stderr, "Smoke test: scene %d entry failed\n", (int)cases[i].destination);
                goto cleanup;
            }
            if (!smoke_dialogues(window, renderer, assets)) goto cleanup;
            for (int facing = MIL_FACE_UP; facing <= MIL_FACE_RIGHT; ++facing) {
                for (unsigned frame = 0; frame < 2; ++frame) {
                    animation.facing = (MilFacing)facing;
                    animation.step_frame = frame;
                    animation.walking = 1;
                    animation.last_step_ms = 100;
                    if (!render_scene(renderer, assets, &world, &animation, 100, 1)) {
                        fprintf(stderr, "Smoke test: scene %d player frame failed\n",
                                (int)cases[i].destination);
                        goto cleanup;
                    }
                }
            }
            if (scene.id == MIL_SCENE_INTERIOR_05) {
                if (!handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_LEFT) ||
                    !render_scene(renderer, assets, &world, &animation, SDL_GetTicks(), 1) ||
                    !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_UP) ||
                    world.x != 13 || world.y != 13 || !assets->dialogue.texture ||
                    assets->dialogue.first_word != 2790 ||
                    !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_RETURN) ||
                    assets->dialogue.texture) {
                    fprintf(stderr, "Smoke test: scene 05 NPC interaction failed\n");
                    goto cleanup;
                }
                world.x = cases[i].x;
                world.y = cases[i].y;
            } else if (scene.id == MIL_SCENE_INTERIOR_06) {
                for (int step = 0; step < 38; ++step) {
                    if (!handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_UP))
                        goto cleanup;
                }
                if (!render_scene(renderer, assets, &world, &animation, SDL_GetTicks(), 1) ||
                    !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_UP) ||
                    world.x != 25 || world.y != 134 || !assets->dialogue.texture ||
                    assets->dialogue.first_word != 3960 ||
                    !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_RETURN) ||
                    assets->dialogue.texture) {
                    fprintf(stderr, "Smoke test: scene 06 NPC interaction failed\n");
                    goto cleanup;
                }
                world.x = cases[i].x;
                world.y = cases[i].y;
            }
            for (const char *p = cases[i].exit_path; *p; ++p) {
                SDL_Keycode step = *p == 'D' ? SDLK_DOWN : SDLK_LEFT;
                if (!handle_key(window, renderer, dir, &assets, &scene, &world, &animation, step))
                    goto cleanup;
            }
            if (scene.id != MIL_SCENE_OUTSIDE ||
                world.x != cases[i].outside_x || world.y != cases[i].outside_y ||
                !render_scene(renderer, assets, &world, &animation, SDL_GetTicks(), 1)) {
                fprintf(stderr, "Smoke test: scene %d return failed\n", (int)cases[i].destination);
                goto cleanup;
            }
        }
        world.x = 58;
        world.y = 167;
        key.type = SDL_KEYDOWN;
        key.key.keysym.sym = SDLK_UP;
        if (SDL_PushEvent(&key) != 1) {
            fprintf(stderr, "SDL_PushEvent: %s\n", SDL_GetError());
            goto cleanup;
        }
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_KEYDOWN &&
                !handle_key(window, renderer, dir, &assets, &scene, &world,
                            &animation, event.key.keysym.sym))
                goto cleanup;
        }
        if (scene.id != MIL_SCENE_INTERIOR || world.x != 41 || world.y != 42 ||
            !render_scene(renderer, assets, &world, &animation, SDL_GetTicks(), 1)) {
            fprintf(stderr, "Smoke test: scene entry failed\n");
            goto cleanup;
        }
        if (!handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_UP) ||
            !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_UP) ||
            !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_LEFT) ||
            world.x != 40 || world.y != 40 ||
            !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_LEFT) ||
            world.x != 40 || world.y != 40 || !assets->dialogue.texture ||
            assets->dialogue.first_word != 1710 || assets->dialogue.pages != 1) {
            fprintf(stderr, "Smoke test: walking into village NPC failed\n");
            goto cleanup;
        }
        {
            size_t glyph = 0x44 * 30;
            int found = 0;
            uint8_t pixel[4];
            SDL_Rect sample = {24, 132, 1, 1};
            if (SDL_SetRenderDrawColor(renderer, 120, 160, 200, 255) < 0 ||
                SDL_RenderClear(renderer) < 0 || !render_dialogue(renderer, assets)) {
                fprintf(stderr, "Smoke test: dialogue render failed: %s\n", SDL_GetError());
                goto cleanup;
            }
            if (SDL_RenderReadPixels(renderer, &sample, SDL_PIXELFORMAT_RGBA32, pixel, 4) < 0 ||
                pixel[0] < 58 || pixel[0] > 61 || pixel[1] < 78 || pixel[1] > 81 ||
                pixel[2] < 98 || pixel[2] > 101) {
                fprintf(stderr, "Smoke test: dialogue background was not translucent\n");
                goto cleanup;
            }
            {
                const int colors[] = {31, 28, 29};
                for (int i = 0; i < 3; ++i) {
                    SDL_Color expected = assets->sprites_image.palette[colors[i]];
                    sample.x = 100;
                    sample.y = 128 + i;
                    if (SDL_RenderReadPixels(renderer, &sample, SDL_PIXELFORMAT_RGBA32, pixel, 4) < 0 ||
                        pixel[0] != expected.r || pixel[1] != expected.g || pixel[2] != expected.b) {
                        fprintf(stderr, "Smoke test: dialogue border differs from palette\n");
                        goto cleanup;
                    }
                }
                {
                    static const int corners[][2] = {{20, 128}, {296, 128}, {20, 191}, {296, 191}};
                    static const uint8_t dots[4][4] = {
                        {10, 9, 9, 10}, {9, 8, 8, 9}, {9, 8, 8, 9}, {10, 9, 9, 10}
                    };
                    for (int corner = 0; corner < 4; ++corner) {
                        for (int y = 0; y < 4; ++y) {
                            for (int x = 0; x < 4; ++x) {
                                SDL_Color expected = assets->sprites_image.palette[dots[y][x]];
                                sample.x = corners[corner][0] + x;
                                sample.y = corners[corner][1] + y;
                                if (SDL_RenderReadPixels(renderer, &sample, SDL_PIXELFORMAT_RGBA32,
                                                         pixel, 4) < 0 ||
                                    pixel[0] != expected.r || pixel[1] != expected.g ||
                                    pixel[2] != expected.b) {
                                    fprintf(stderr, "Smoke test: dialogue corner pixels differ\n");
                                    goto cleanup;
                                }
                            }
                        }
                    }
                }
            }
            sample.x = 0;
            sample.y = 128;
            if (SDL_RenderReadPixels(renderer, &sample, SDL_PIXELFORMAT_RGBA32, pixel, 4) < 0 ||
                pixel[0] != 120 || pixel[1] != 160 || pixel[2] != 200) {
                fprintf(stderr, "Smoke test: dialogue changed pixels outside its frame\n");
                goto cleanup;
            }
            for (int y = 0; y < 15 && !found; ++y) {
                unsigned bits = (unsigned)assets->dialog_glyphs[glyph + y * 2] << 8 |
                                assets->dialog_glyphs[glyph + y * 2 + 1];
                for (int x = 0; x < 16; ++x) {
                    SDL_Rect glyph_sample = {64 + x, DIALOG_TOP + 9 + y, 1, 1};
                    if (!(bits & (0x8000u >> x))) continue;
                    if (SDL_RenderReadPixels(renderer, &glyph_sample, SDL_PIXELFORMAT_RGBA32, pixel, 4) < 0 ||
                        pixel[0] != 245 || pixel[1] != 240 || pixel[2] != 218) {
                        fprintf(stderr, "Smoke test: original dialogue glyph pixel differs\n");
                        goto cleanup;
                    }
                    found = 1;
                    break;
                }
            }
            if (!found) {
                fprintf(stderr, "Smoke test: original dialogue glyph is empty\n");
                goto cleanup;
            }
        }
        if (!handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_RIGHT) ||
            world.x != 40 || world.y != 40 || !assets->dialogue.texture ||
            !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_RETURN) ||
            assets->dialogue.texture) {
            fprintf(stderr, "Smoke test: dialogue modal or closing failed\n");
            goto cleanup;
        }
        if (!smoke_dialogues(window, renderer, assets)) goto cleanup;
        {
            const MilNpc *multipage = NULL, *sequence = NULL;
            for (int i = 0; i < assets->npc_count; ++i) {
                if (assets->npcs[i].x == 56 && assets->npcs[i].y == 10)
                    multipage = &assets->npcs[i];
                if (assets->npcs[i].x == 52 && assets->npcs[i].y == 31)
                    sequence = &assets->npcs[i];
            }
            if (!multipage || !sequence ||
                !begin_dialogue(window, renderer, assets, multipage) ||
                assets->dialogue.first_word != 990 || assets->dialogue.pages != 2 ||
                !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_SPACE) ||
                !assets->dialogue.texture || assets->dialogue.page != 1 ||
                !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_RETURN) ||
                assets->dialogue.texture) {
                fprintf(stderr, "Smoke test: multipage dialogue failed\n");
                goto cleanup;
            }
            assets->npc_block[722 + sequence->script_offset + 2] = 0;
            if (!begin_dialogue(window, renderer, assets, sequence) ||
                assets->dialogue.first_word != 1170 ||
                !advance_dialogue(renderer, assets) ||
                !begin_dialogue(window, renderer, assets, sequence) ||
                assets->dialogue.first_word != 1260 ||
                !advance_dialogue(renderer, assets) ||
                !begin_dialogue(window, renderer, assets, sequence) ||
                assets->dialogue.first_word != 1260 ||
                !advance_dialogue(renderer, assets)) {
                fprintf(stderr, "Smoke test: dialogue sequence failed\n");
                goto cleanup;
            }
        }
        world.x = 41;
        world.y = 42;
        inspect_attribute(window, assets->attributes, &world);
        if (!strstr(SDL_GetWindowTitle(window), "type=") ||
            !strstr(SDL_GetWindowTitle(window), "param=")) {
            fprintf(stderr, "Smoke test: attribute inspection failed\n");
            goto cleanup;
        }
        if (!handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_DOWN) ||
            !handle_key(window, renderer, dir, &assets, &scene, &world, &animation, SDLK_DOWN) ||
            scene.id != MIL_SCENE_OUTSIDE || world.x != 58 || world.y != 167 ||
            !render_scene(renderer, assets, &world, &animation, SDL_GetTicks(), 1)) {
            fprintf(stderr, "Smoke test: scene return failed\n");
            goto cleanup;
        }
        printf("Smoke test passed: original assets and scene round trip.\n");
        result = 0;
        goto cleanup;
    }
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) running = 0;
            if (event.type == SDL_KEYDOWN) {
                if (assets->dialogue.texture && event.key.repeat) continue;
                if (event.key.keysym.sym == SDLK_ESCAPE) {
                    if (assets->dialogue.texture) {
                        // close dialogue
                    } else if (game_state == MIL_STATE_MENU) {
                        game_state = MIL_STATE_MAP;
                    }
                }
                if (!assets->dialogue.texture && game_state == MIL_STATE_MAP &&
                    (event.key.keysym.sym == SDLK_RETURN ||
                     event.key.keysym.sym == SDLK_KP_ENTER)) {
                    menu_selection = 0;
                    game_state = MIL_STATE_MENU;
                } else if (!assets->dialogue.texture && game_state == MIL_STATE_MENU) {
                    switch (event.key.keysym.sym) {
                    case SDLK_UP:
                        menu_selection = (menu_selection + 4) % 6;
                        break;
                    case SDLK_DOWN:
                        menu_selection = (menu_selection + 2) % 6;
                        break;
                    case SDLK_LEFT:
                        menu_selection = (menu_selection % 2 == 0) ?
                                         menu_selection + 1 : menu_selection - 1;
                        break;
                    case SDLK_RIGHT:
                        menu_selection = (menu_selection % 2 == 0) ?
                                         menu_selection + 1 : menu_selection - 1;
                        break;
                    case SDLK_RETURN:
                    case SDLK_KP_ENTER:
                        /* The original command dispatcher is not connected yet.
                           Keep the selection visible instead of invoking a fake action. */
                        break;
                    default:
                        break;
                    }
                } else if (!assets->dialogue.texture && game_state == MIL_STATE_MAP) {
                    if (event.key.keysym.sym == SDLK_e && !event.key.repeat)
                        inspect_attribute(window, assets->attributes, &world);
                    else if (event.key.keysym.sym != SDLK_ESCAPE &&
                             event.key.keysym.sym != SDLK_RETURN &&
                             event.key.keysym.sym != SDLK_KP_ENTER &&
                             !handle_key(window, renderer, dir, &assets, &scene,
                                         &world, &animation, event.key.keysym.sym))
                        goto cleanup;
                }
                if (!assets->dialogue.texture && game_state == MIL_STATE_MAP) {
                    char title[256];
                    const char *scene_name = "Unknown";
                    switch (scene.id) {
                    case MIL_SCENE_OUTSIDE: scene_name = "RPIC-02 (Outside)"; break;
                    case MIL_SCENE_INTERIOR: scene_name = "RPIC-01 (Village)"; break;
                    case MIL_SCENE_INTERIOR_04: scene_name = "RPIC-04 (Cave A)"; break;
                    case MIL_SCENE_INTERIOR_05: scene_name = "RPIC-05 (Cave B)"; break;
                    case MIL_SCENE_INTERIOR_06: scene_name = "RPIC-06 (Cave C)"; break;
                    case MIL_SCENE_INTERIOR_36: scene_name = "RPIC-36 (Cave D)"; break;
                    }
                    snprintf(title, sizeof(title), "MIL prototype | pos=(%d,%d) scene=%d [%s]",
                             world.x, world.y, (int)scene.id, scene_name);
                    SDL_SetWindowTitle(window, title);
                } else if (game_state == MIL_STATE_MENU) {
                    SDL_SetWindowTitle(window, "MIL prototype | Main Menu [MIL_STATE_MENU]");
                }
            }
        }
        if (!render_scene(renderer, assets, &world, &animation, SDL_GetTicks(), 0))
            goto cleanup;
        if (game_state == MIL_STATE_MENU &&
            !render_menu(renderer, assets, menu_selection))
            goto cleanup;
        SDL_RenderPresent(renderer);
        SDL_Delay(16);
    }
    result = 0;
cleanup:
    SDL_free(base_dir);
    free_scene(assets);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
usage:
    fprintf(stderr, "Usage: %s [--smoke-test] [DATA directory]\n", argv[0]);
    return 1;
}
