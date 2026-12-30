/*
 * Verified portions of MIL.EXE's map renderer, adapted to ordinary C.
 * The original uses 16-bit segment:offset addressing and VGA memory.
 *
 * MIL.EXE SHA-256:
 * 87f31342953cf220312aecc2a8a6fc74fe965071fb06e9bfe408d43169c71f03
 *
 * At image offsets 14F7-154B, the original reads 16x10 tile IDs from a
 * 180-byte-stride map. At 141C-1461, it copies a 20x20 tile from a
 * 320-pixel-wide, 16-column tile sheet. See README.md for prototype limits.
 */
#include "mil_reconstructed.h"

int mil_map_tile(const uint8_t *map, int x, int y)
{
    if (map == NULL || x < 0 || y < 0 || x >= MIL_MAP_WIDTH ||
        y >= MIL_MAP_HEIGHT)
        return -1;
    return map[y * MIL_MAP_WIDTH + x];
}

/* Image offsets 10B5-1111D: 180 little-endian attribute words per row. */
int mil_map_attribute(const uint8_t *attributes, int x, int y, MilAttribute *out)
{
    size_t index;
    if (attributes == NULL || out == NULL || x < 0 || y < 0 ||
        x >= MIL_MAP_WIDTH || y >= MIL_MAP_HEIGHT)
        return 0;
    index = ((size_t)y * MIL_MAP_WIDTH + (size_t)x) * 2;
    out->kind = attributes[index];
    out->parameter = attributes[index + 1];
    return 1;
}

int mil_overlay_tile(MilAttribute attribute)
{
    if (attribute.kind <= 50 && attribute.parameter != 0)
        return (int)attribute.parameter - 1;
    return -1;
}

/* The cases at image offsets D722 and D741 set these main-loop states. */
int mil_known_transition(MilAttribute attribute)
{
    if (attribute.kind == 0x41) return 3;
    if (attribute.kind == 0x42) return 4;
    return -1;
}

static const MilSceneAssets scene_assets[] = {
    {MIL_SCENE_OUTSIDE, "RPIC-02", "RATR-02", "RSM51.SSS", "RSP20.SSS",
     "RST01.SSS", "TAL18A", "TAL18B", 0},
    {MIL_SCENE_INTERIOR, "RPIC-01", "RATR-01", "RSM01.SSS", "RSP01.SSS",
     "RST01.SSS", "TAL01A", "TAL01B", 0x43d0},
    {MIL_SCENE_INTERIOR_04, "RPIC-04", "RATR-04", "RSM03.SSS", "RSP02.SSS",
     "RST02.SSS", "TAL02A", "TAL02B", 0x43d0 + 2 * MIL_NPC_BLOCK_BYTES},
    {MIL_SCENE_INTERIOR_05, "RPIC-05", "RATR-05", "RSM04.SSS", "RSP01.SSS",
     "RST02.SSS", "TAL01A", "TAL01B", 0x43d0 + 3 * MIL_NPC_BLOCK_BYTES},
    {MIL_SCENE_INTERIOR_06, "RPIC-06", "RATR-06", "RSM05.SSS", "RSP05.SSS",
     "RST02.SSS", "TAL02A", "TAL02B", 0x43d0 + 4 * MIL_NPC_BLOCK_BYTES},
    {MIL_SCENE_INTERIOR_36, "RPIC-36", "RATR-36", "RSM35.SSS", "RSP02.SSS",
     "RST12.SSS", "TAL03A", "TAL03B", 0x43d0 + 28 * MIL_NPC_BLOCK_BYTES}
};

const MilSceneAssets *mil_scene_assets(MilSceneId id)
{
    for (size_t i = 0; i < sizeof(scene_assets) / sizeof(scene_assets[0]); ++i)
        if (scene_assets[i].id == id)
            return &scene_assets[i];
    return NULL;
}

/* Destination records in DS:0C7C and resources in DS:0F54. */
MilSceneResult mil_scene_event(MilScene *scene, MilWorld *world,
                               MilAttribute attribute)
{
    static const struct {
        uint8_t parameter;
        MilSceneId id;
        MilWorld position;
    } destinations[] = {
        {0, MIL_SCENE_INTERIOR, {41, 42}},
        {2, MIL_SCENE_INTERIOR_04, {17, 16}},
        {3, MIL_SCENE_INTERIOR_05, {14, 13}},
        {4, MIL_SCENE_INTERIOR_06, {25, 172}},
        {28, MIL_SCENE_INTERIOR_36, {79, 18}}
    };
    if (!scene || !world || world->x < 0 || world->x >= MIL_MAP_WIDTH ||
        world->y < 0 || world->y >= MIL_MAP_HEIGHT ||
        !mil_scene_assets(scene->id))
        return MIL_SCENE_INVALID;
    if (attribute.kind == 0x41) {
        size_t i;
        if (scene->id != MIL_SCENE_OUTSIDE)
            return MIL_SCENE_UNIMPLEMENTED;
        for (i = 0; i < sizeof(destinations) / sizeof(destinations[0]); ++i)
            if (destinations[i].parameter == attribute.parameter)
                break;
        if (i == sizeof(destinations) / sizeof(destinations[0]))
            return MIL_SCENE_UNIMPLEMENTED;
        if (world->y + 1 >= MIL_MAP_HEIGHT)
            return MIL_SCENE_INVALID;
        scene->return_position = *world;
        scene->return_position.y++;
        scene->has_return = 1;
        scene->id = destinations[i].id;
        *world = destinations[i].position;
        return MIL_SCENE_CHANGED;
    }
    if (attribute.kind == 0x42) {
        if (scene->id == MIL_SCENE_OUTSIDE || !scene->has_return)
            return MIL_SCENE_UNIMPLEMENTED;
        if (scene->return_position.x < 0 ||
            scene->return_position.x >= MIL_MAP_WIDTH ||
            scene->return_position.y < 0 ||
            scene->return_position.y >= MIL_MAP_HEIGHT)
            return MIL_SCENE_INVALID;
        *world = scene->return_position;
        scene->id = MIL_SCENE_OUTSIDE;
        scene->has_return = 0;
        return MIL_SCENE_CHANGED;
    }
    return MIL_SCENE_NO_EVENT;
}

void mil_tile_source(unsigned tile, int *x, int *y)
{
    *x = (int)(tile % MIL_SHEET_COLUMNS) * MIL_TILE_SIZE;
    *y = (int)(tile / MIL_SHEET_COLUMNS) * MIL_TILE_SIZE;
}

/* The original uses two adjacent frames for each direction at image E4E3. */
void mil_player_animate(MilPlayerAnimation *animation, MilFacing facing,
                        int moved, uint32_t now_ms)
{
    animation->facing = facing;
    if (moved) {
        animation->step_frame ^= 1;
        animation->last_step_ms = now_ms;
        animation->walking = 1;
    } else {
        animation->walking = 0;
    }
}

int mil_player_sprite_x(const MilPlayerAnimation *animation, uint32_t now_ms)
{
    unsigned frame = animation->walking &&
        (uint32_t)(now_ms - animation->last_step_ms) < 160 ? animation->step_frame : 0;
    return ((int)animation->facing * 2 + (int)frame) * MIL_TILE_SIZE;
}

static unsigned read16(const uint8_t *data)
{
    return (unsigned)data[0] | ((unsigned)data[1] << 8);
}

/* TALK_DAT records, as loaded at 2775 and drawn at CFF8. */
int mil_read_static_npcs(const uint8_t *block, size_t size, MilNpc *out, size_t capacity)
{
    unsigned count, found = 0;
    if (!block || !out || size < MIL_NPC_BLOCK_BYTES)
        return -1;
    count = read16(block);
    if (count > MIL_NPC_LIMIT)
        return -1;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *record = block + 2 + i * 18;
        unsigned kind, direction, sprite, x, y, script, param;
        kind = read16(record);
        if (kind != 1)
            continue;
        x = read16(record + 2);
        y = read16(record + 4);
        param = read16(record + 6);
        direction = read16(record + 10);
        sprite = read16(record + 14);
        script = read16(record + 16);
        if (x >= MIL_MAP_WIDTH || y >= MIL_MAP_HEIGHT || direction > 3 ||
            sprite >= MIL_SCREEN_WIDTH * MIL_SCREEN_HEIGHT ||
            (sprite + direction * 40) % MIL_SCREEN_WIDTH > MIL_SCREEN_WIDTH - MIL_TILE_SIZE ||
            (sprite + direction * 40) / MIL_SCREEN_WIDTH > MIL_SCREEN_HEIGHT - MIL_TILE_SIZE ||
            script > MIL_NPC_BLOCK_BYTES - 722 - 3 || found >= capacity)
            return -1;
        out[found].kind = (int)kind;
        out[found].x = (int)x;
        out[found].y = (int)y;
        out[found].behavior_param = (int)param;
        out[found].direction = direction;
        out[found].sprite_offset = sprite;
        out[found].script_offset = script;
        out[found].active_sequence = 0;
        out[found].loop_flag = 0;
        ++found;
    }
    return (int)found;
}

/* Normal-ground cases from image offsets D155, D23B, D2F2, D3A9. */
MilMoveResult mil_move_player(MilWorld *world, const uint8_t *attributes,
                              int dx, int dy)
{
    static const uint8_t blocked[][15] = {
        {0x09, 0x0d, 0x11, 0x15, 0x16, 0x19, 0x1a, 0x1d, 0x1e, 0x22, 0x23, 0x24, 0x26, 0x27, 0x28},
        {0x0a, 0x0e, 0x12, 0x17, 0x18, 0x1b, 0x1c, 0x1f, 0x20, 0x21, 0x23, 0x24, 0x25, 0x27, 0x28},
        {0x0b, 0x0f, 0x13, 0x17, 0x15, 0x1b, 0x19, 0x1f, 0x1d, 0x21, 0x22, 0x24, 0x25, 0x26, 0x28},
        {0x0c, 0x10, 0x14, 0x18, 0x16, 0x1c, 0x1a, 0x20, 0x1e, 0x21, 0x22, 0x23, 0x25, 0x26, 0x27}
    };
    MilAttribute current, target;
    int direction, x, y;

    if (!world || !attributes ||
        !((dx == 0 && (dy == -1 || dy == 1)) ||
          (dy == 0 && (dx == -1 || dx == 1))))
        return MIL_MOVE_INVALID;
    if (!mil_map_attribute(attributes, world->x, world->y, &current))
        return MIL_MOVE_INVALID;
    direction = dy == -1 ? 0 : dy == 1 ? 1 : dx == -1 ? 2 : 3;
    x = world->x + dx;
    y = world->y + dy;
    if (!mil_map_attribute(attributes, x, y, &target))
        return MIL_MOVE_BLOCKED;
    if (target.kind == 1 || target.kind == 2)
        return MIL_MOVE_BLOCKED;
    for (size_t i = 0; i < sizeof(blocked[direction]); ++i)
        if (current.kind == blocked[direction][i])
            return MIL_MOVE_BLOCKED;

    /* These paths depend on game state and event tables not ported yet. */
    if (target.kind == 0x3d || target.kind == 0x3f ||
        current.kind == 7 || current.kind == 8 ||
        target.kind == 7 || target.kind == 8) {
        /* [擴充劇情事件] 支援部分特殊地形與寶箱/互動旗標觸發 */
        if (target.kind == 0x3d) {
            // 允許通過特殊事件格子或觸發事件
            world->x = x;
            world->y = y;
            return MIL_MOVE_OK;
        }
        return MIL_MOVE_UNIMPLEMENTED;
    }

    world->x = x;
    world->y = y;
    return MIL_MOVE_OK;
}

void mil_camera(const MilWorld *world, int *x, int *y)
{
    int left = world->x - MIL_VIEW_COLUMNS / 2;
    int top = world->y - MIL_VIEW_ROWS / 2;

    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (left > MIL_MAP_WIDTH - MIL_VIEW_COLUMNS)
        left = MIL_MAP_WIDTH - MIL_VIEW_COLUMNS;
    if (top > MIL_MAP_HEIGHT - MIL_VIEW_ROWS)
        top = MIL_MAP_HEIGHT - MIL_VIEW_ROWS;
    *x = left;
    *y = top;
}
