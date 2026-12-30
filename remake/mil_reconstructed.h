#ifndef MIL_RECONSTRUCTED_H
#define MIL_RECONSTRUCTED_H

#include <stddef.h>
#include <stdint.h>

enum {
    MIL_MAP_WIDTH = 180,
    MIL_MAP_HEIGHT = 180,
    MIL_ATTRIBUTE_BYTES = MIL_MAP_WIDTH * MIL_MAP_HEIGHT * 2,
    MIL_NPC_BLOCK_BYTES = 2170,
    MIL_NPC_LIMIT = 40,
    MIL_TILE_SIZE = 20,
    MIL_SHEET_COLUMNS = 16,
    MIL_VIEW_COLUMNS = 16,
    MIL_VIEW_ROWS = 10,
    MIL_SCREEN_WIDTH = MIL_VIEW_COLUMNS * MIL_TILE_SIZE,
    MIL_SCREEN_HEIGHT = MIL_VIEW_ROWS * MIL_TILE_SIZE
};

typedef struct {
    int x;
    int y;
} MilWorld;

typedef struct {
    uint8_t kind;
    uint8_t parameter;
} MilAttribute;

typedef enum {
    MIL_FACE_UP,
    MIL_FACE_DOWN,
    MIL_FACE_LEFT,
    MIL_FACE_RIGHT
} MilFacing;

typedef struct {
    MilFacing facing;
    unsigned step_frame;
    uint32_t last_step_ms;
    int walking;
} MilPlayerAnimation;

typedef struct {
    int x, y;
    unsigned direction, sprite_offset, script_offset;
    int active_sequence;
    int loop_flag;
    int kind;
    int behavior_param;
} MilNpc;

typedef enum {
    MIL_SCENE_OUTSIDE,
    MIL_SCENE_INTERIOR,
    MIL_SCENE_INTERIOR_04,
    MIL_SCENE_INTERIOR_05,
    MIL_SCENE_INTERIOR_06,
    MIL_SCENE_INTERIOR_36
} MilSceneId;

typedef struct {
    MilSceneId id;
    const char *map, *attributes, *tiles, *sprites;
    const char *npc_sprites, *dialog_text, *dialog_glyphs;
    size_t npc_offset;
} MilSceneAssets;

typedef struct {
    MilSceneId id;
    MilWorld return_position;
    int has_return;
} MilScene;

typedef enum {
    MIL_MOVE_OK,
    MIL_MOVE_BLOCKED,
    MIL_MOVE_UNIMPLEMENTED,
    MIL_MOVE_INVALID
} MilMoveResult;

typedef enum {
    MIL_SCENE_NO_EVENT,
    MIL_SCENE_CHANGED,
    MIL_SCENE_UNIMPLEMENTED,
    MIL_SCENE_INVALID
} MilSceneResult;

typedef enum {
    MIL_STATE_MAP,
    MIL_STATE_MENU
} MilGameState;

int mil_map_tile(const uint8_t *map, int x, int y);
int mil_map_attribute(const uint8_t *attributes, int x, int y, MilAttribute *out);
int mil_overlay_tile(MilAttribute attribute);
int mil_known_transition(MilAttribute attribute);
const MilSceneAssets *mil_scene_assets(MilSceneId id);
MilSceneResult mil_scene_event(MilScene *scene, MilWorld *world,
                               MilAttribute attribute);
void mil_tile_source(unsigned tile, int *x, int *y);
void mil_player_animate(MilPlayerAnimation *animation, MilFacing facing,
                        int moved, uint32_t now_ms);
int mil_player_sprite_x(const MilPlayerAnimation *animation, uint32_t now_ms);
int mil_read_static_npcs(const uint8_t *block, size_t size, MilNpc *out, size_t capacity);
MilMoveResult mil_move_player(MilWorld *world, const uint8_t *attributes,
                              int dx, int dy);
void mil_camera(const MilWorld *world, int *x, int *y);

#endif
