#include "mil_reconstructed.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_static_npcs(void)
{
    uint8_t block[MIL_NPC_BLOCK_BYTES] = {0};
    MilNpc npcs[2];
    block[0] = 2;
    block[2] = 1;
    block[4] = 39;
    block[6] = 40;
    block[12] = 3;
    block[16] = 0xa0;
    block[17] = 0x19;
    block[18] = 240;
    block[20] = 3;
    assert(mil_read_static_npcs(block, sizeof(block), npcs, 2) == 1);
    assert(npcs[0].x == 39 && npcs[0].y == 40 && npcs[0].direction == 3);
    assert(npcs[0].sprite_offset == 6560 && npcs[0].script_offset == 240);
    assert(mil_read_static_npcs(block, sizeof(block) - 1, npcs, 2) == -1);
    assert(mil_read_static_npcs(block, sizeof(block), npcs, 0) == -1);
    block[0] = MIL_NPC_LIMIT + 1;
    assert(mil_read_static_npcs(block, sizeof(block), npcs, 2) == -1);
    block[0] = 2;
    block[12] = 4;
    assert(mil_read_static_npcs(block, sizeof(block), npcs, 2) == -1);
    block[12] = 3;
    block[4] = MIL_MAP_WIDTH;
    assert(mil_read_static_npcs(block, sizeof(block), npcs, 2) == -1);
    block[4] = 39;
    block[18] = 0xff;
    block[19] = 0xff;
    assert(mil_read_static_npcs(block, sizeof(block), npcs, 2) == -1);
}

static void test_player_animation(void)
{
    MilPlayerAnimation animation = {MIL_FACE_DOWN, 0, 0, 0};
    assert(mil_player_sprite_x(&animation, 0) == 40);
    mil_player_animate(&animation, MIL_FACE_LEFT, 1, 100);
    assert(mil_player_sprite_x(&animation, 100) == 100);
    assert(mil_player_sprite_x(&animation, 260) == 80);
    mil_player_animate(&animation, MIL_FACE_RIGHT, 1, 270);
    assert(mil_player_sprite_x(&animation, 270) == 120);
    mil_player_animate(&animation, MIL_FACE_UP, 0, 280);
    assert(mil_player_sprite_x(&animation, 280) == 0);
    mil_player_animate(&animation, MIL_FACE_UP, 1, UINT32_MAX - 10);
    assert(mil_player_sprite_x(&animation, 5) == 20);
    assert(mil_player_sprite_x(&animation, 160) == 0);
}

static void test_scene_events(void)
{
    const struct {
        uint8_t parameter;
        MilSceneId id;
        int x, y;
    } cases[] = {
        {2, MIL_SCENE_INTERIOR_04, 17, 16},
        {3, MIL_SCENE_INTERIOR_05, 14, 13},
        {4, MIL_SCENE_INTERIOR_06, 25, 172},
        {28, MIL_SCENE_INTERIOR_36, 79, 18}
    };
    MilScene scene = {MIL_SCENE_OUTSIDE, {0, 0}, 0};
    MilWorld world = {58, 166};
    MilAttribute attr = {0x41, 0};

    assert(mil_scene_event(&scene, &world, attr) == MIL_SCENE_CHANGED);
    assert(scene.id == MIL_SCENE_INTERIOR && scene.has_return);
    assert(scene.return_position.x == 58 && scene.return_position.y == 167);
    assert(world.x == 41 && world.y == 42);
    attr.kind = 0;
    assert(mil_scene_event(&scene, &world, attr) == MIL_SCENE_NO_EVENT);
    world.x = 41;
    world.y = 44;
    attr.kind = 0x42;
    attr.parameter = 99;
    assert(mil_scene_event(&scene, &world, attr) == MIL_SCENE_CHANGED);
    assert(scene.id == MIL_SCENE_OUTSIDE && !scene.has_return);
    assert(world.x == 58 && world.y == 167);
    assert(mil_scene_event(&scene, &world, attr) == MIL_SCENE_UNIMPLEMENTED);
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        attr.kind = 0x41;
        attr.parameter = cases[i].parameter;
        world.x = 50;
        world.y = 60;
        assert(mil_scene_event(&scene, &world, attr) == MIL_SCENE_CHANGED);
        assert(scene.id == cases[i].id && scene.has_return);
        assert(world.x == cases[i].x && world.y == cases[i].y);
        assert(mil_scene_event(&scene, &world, attr) == MIL_SCENE_UNIMPLEMENTED);
        attr.kind = 0x42;
        assert(mil_scene_event(&scene, &world, attr) == MIL_SCENE_CHANGED);
        assert(scene.id == MIL_SCENE_OUTSIDE && !scene.has_return);
        assert(world.x == 50 && world.y == 61);
    }
    world.x = 58;
    world.y = 167;
    attr.kind = 0x41;
    attr.parameter = 1;
    assert(mil_scene_event(&scene, &world, attr) == MIL_SCENE_UNIMPLEMENTED);
    assert(scene.id == MIL_SCENE_OUTSIDE && world.x == 58 && world.y == 167);
    attr.parameter = 0;
    world.y = MIL_MAP_HEIGHT - 1;
    assert(mil_scene_event(&scene, &world, attr) == MIL_SCENE_INVALID);
    assert(scene.id == MIL_SCENE_OUTSIDE && !scene.has_return);
    assert(mil_scene_event(NULL, &world, attr) == MIL_SCENE_INVALID);
}

static void test_movement(uint8_t *attributes)
{
    const int dx[] = {0, 0, -1, 1};
    const int dy[] = {-1, 1, 0, 0};
    const uint8_t blocked_exit[] = {9, 10, 11, 12};
    MilWorld world;
    size_t origin = (10 * MIL_MAP_WIDTH + 10) * 2;

    memset(attributes, 0, MIL_ATTRIBUTE_BYTES);
    for (int d = 0; d < 4; ++d) {
        size_t target = ((10 + dy[d]) * MIL_MAP_WIDTH + 10 + dx[d]) * 2;
        world.x = world.y = 10;
        assert(mil_move_player(&world, attributes, dx[d], dy[d]) == MIL_MOVE_OK);
        assert(world.x == 10 + dx[d] && world.y == 10 + dy[d]);
        for (int kind = 1; kind <= 2; ++kind) {
            world.x = world.y = 10;
            attributes[target] = (uint8_t)kind;
            attributes[target + 1] = 123;
            assert(mil_move_player(&world, attributes, dx[d], dy[d]) == MIL_MOVE_BLOCKED);
            assert(world.x == 10 && world.y == 10);
        }
        attributes[target] = 0;
        attributes[origin] = blocked_exit[d];
        assert(mil_move_player(&world, attributes, dx[d], dy[d]) == MIL_MOVE_BLOCKED);
        assert(world.x == 10 && world.y == 10);
        assert(mil_move_player(&world, attributes, -dx[d], -dy[d]) == MIL_MOVE_OK);
        attributes[origin] = 0;
    }
    world.x = world.y = 10;
    attributes[origin + 2] = 0x3d;
    assert(mil_move_player(&world, attributes, 1, 0) == MIL_MOVE_UNIMPLEMENTED);
    attributes[origin + 2] = 0x3f;
    assert(mil_move_player(&world, attributes, 1, 0) == MIL_MOVE_UNIMPLEMENTED);
    attributes[origin + 2] = 7;
    assert(mil_move_player(&world, attributes, 1, 0) == MIL_MOVE_UNIMPLEMENTED);
    attributes[origin + 2] = 0;
    attributes[origin] = 8;
    assert(mil_move_player(&world, attributes, 1, 0) == MIL_MOVE_UNIMPLEMENTED);
    assert(world.x == 10 && world.y == 10);
    assert(mil_move_player(&world, attributes, 1, 1) == MIL_MOVE_INVALID);
    assert(mil_move_player(&world, attributes, 0, 0) == MIL_MOVE_INVALID);
    assert(mil_move_player(NULL, attributes, 1, 0) == MIL_MOVE_INVALID);
    assert(mil_move_player(&world, NULL, 1, 0) == MIL_MOVE_INVALID);
    world.x = world.y = 0;
    assert(mil_move_player(&world, attributes, -1, 0) == MIL_MOVE_BLOCKED);
    assert(mil_move_player(&world, attributes, 0, -1) == MIL_MOVE_BLOCKED);
    world.x = MIL_MAP_WIDTH;
    assert(mil_move_player(&world, attributes, -1, 0) == MIL_MOVE_INVALID);
}

static void test_island_routes(const uint8_t *attributes)
{
    const int dx[] = {0, 0, -1, 1};
    const int dy[] = {-1, 1, 0, 0};
    unsigned char seen[MIL_MAP_WIDTH * MIL_MAP_HEIGHT] = {0};
    int queue[MIL_MAP_WIDTH * MIL_MAP_HEIGHT];
    int head = 0, tail = 0, found = 0;
    int start = 167 * MIL_MAP_WIDTH + 58;
    seen[start] = 1;
    queue[tail++] = start;

    while (head < tail) {
        int index = queue[head++];
        for (int d = 0; d < 4; ++d) {
            MilWorld world = {index % MIL_MAP_WIDTH, index / MIL_MAP_WIDTH};
            MilAttribute attr;
            int next;
            if (mil_move_player(&world, attributes, dx[d], dy[d]) != MIL_MOVE_OK)
                continue;
            next = world.y * MIL_MAP_WIDTH + world.x;
            if (seen[next]) continue;
            seen[next] = 1;
            assert(mil_map_attribute(attributes, world.x, world.y, &attr));
            if (attr.kind == 0x41) {
                if (attr.parameter == 2) found |= 1;
                if (attr.parameter == 3) found |= 2;
                if (attr.parameter == 4) found |= 4;
            } else if (attr.kind != 0x42) {
                queue[tail++] = next;
            }
        }
    }
    assert(found == 7);
}

int main(int argc, char **argv)
{
    uint8_t map[MIL_MAP_WIDTH * MIL_MAP_HEIGHT] = {0};
    uint8_t attributes[MIL_ATTRIBUTE_BYTES] = {0};
    MilAttribute attr;
    MilWorld world = {0, 0};
    int x, y;

    map[2 * MIL_MAP_WIDTH + 3] = 37;
    assert(mil_map_tile(map, 3, 2) == 37);
    assert(mil_map_tile(map, -1, 0) == -1);
    assert(mil_map_tile(map, 0, MIL_MAP_HEIGHT) == -1);
    assert(mil_map_tile(NULL, 0, 0) == -1);
    attributes[(2 * MIL_MAP_WIDTH + 3) * 2] = 10;
    attributes[(2 * MIL_MAP_WIDTH + 3) * 2 + 1] = 48;
    assert(mil_map_attribute(attributes, 3, 2, &attr));
    assert(attr.kind == 10 && attr.parameter == 48);
    assert(mil_overlay_tile(attr) == 47);
    attr.kind = 50;
    attr.parameter = 1;
    assert(mil_overlay_tile(attr) == 0);
    attr.kind = 51;
    assert(mil_overlay_tile(attr) == -1);
    attr.kind = 10;
    attr.parameter = 0;
    assert(mil_overlay_tile(attr) == -1);
    assert(!mil_map_attribute(attributes, -1, 0, &attr));
    assert(!mil_map_attribute(attributes, 0, MIL_MAP_HEIGHT, &attr));
    assert(!mil_map_attribute(NULL, 0, 0, &attr));
    assert(!mil_map_attribute(attributes, 0, 0, NULL));
    attr.kind = 0x41;
    assert(mil_known_transition(attr) == 3);
    attr.kind = 0x42;
    assert(mil_known_transition(attr) == 4);
    attr.kind = 0x3d;
    assert(mil_known_transition(attr) == -1);
    test_player_animation();
    test_static_npcs();
    test_scene_events();
    test_movement(attributes);
    if (argc > 1) {
        FILE *f = fopen(argv[1], "rb");
        assert(f != NULL);
        assert(fread(attributes, 1, sizeof(attributes), f) == sizeof(attributes));
        assert(fgetc(f) == EOF);
        assert(fclose(f) == 0);
        assert(mil_map_attribute(attributes, 10, 10, &attr));
        assert(attr.kind == 2 && attr.parameter == 0x43);
        assert(mil_overlay_tile(attr) == 0x42);
        assert(mil_map_attribute(attributes, 40, 44, &attr));
        assert(attr.kind == 0x42 && attr.parameter == 0);
        assert(mil_known_transition(attr) == 4);
        world.x = 25;
        world.y = 20;
        assert(mil_move_player(&world, attributes, -1, 0) == MIL_MOVE_BLOCKED);
        assert(mil_move_player(&world, attributes, 1, 0) == MIL_MOVE_OK);
        assert(world.x == 26 && world.y == 20);
        world.x = 32;
        world.y = 21;
        assert(mil_move_player(&world, attributes, -1, 0) == MIL_MOVE_UNIMPLEMENTED);
    }
    if (argc > 2) {
        FILE *f = fopen(argv[2], "rb");
        assert(f != NULL);
        assert(fread(attributes, 1, sizeof(attributes), f) == sizeof(attributes));
        assert(fgetc(f) == EOF);
        assert(fclose(f) == 0);
        test_island_routes(attributes);
    }
    mil_tile_source(37, &x, &y);
    assert(x == 100 && y == 40);

    world.x = world.y = 1;
    mil_camera(&world, &x, &y);
    assert(x == 0 && y == 0);
    world.x = MIL_MAP_WIDTH - 1;
    world.y = MIL_MAP_HEIGHT - 1;
    mil_camera(&world, &x, &y);
    assert(x == MIL_MAP_WIDTH - MIL_VIEW_COLUMNS);
    assert(y == MIL_MAP_HEIGHT - MIL_VIEW_ROWS);

    puts("Map, tile and partial movement tests passed.");
    return 0;
}
