/* OpenHV Classic — GPLv3. See COPYING. Shared sim constants. */
#ifndef HV_TYPES_H
#define HV_TYPES_H

#include <stdint.h>

#define HV_SCREEN_W 640
#define HV_SCREEN_H 480
#define HV_STATUS_H 20
#define HV_VIEW_X 0
#define HV_VIEW_Y 20
#define HV_VIEW_W 480
#define HV_VIEW_H 440
#define HV_SIDE_X 480
#define HV_SIDE_Y 20
#define HV_SIDE_W 160
#define HV_SIDE_H 440
#define HV_MINI_X 488
#define HV_MINI_Y 30
#define HV_MINI_SCALE 3
#define HV_MINI_SIZE (48 * HV_MINI_SCALE)

#define HV_MAP_W 48
#define HV_MAP_H 48
#define HV_TILE 20
#define HV_WORLD_W (HV_MAP_W * HV_TILE)
#define HV_WORLD_H (HV_MAP_H * HV_TILE)

#define HV_MAX_ACTORS 40
#define HV_MAX_PATH 80
#define HV_ASTAR_BUDGET 1024
/* 2 pixels per 30 Hz tick, in 16.16 fixed point. */
#define HV_SPEED (2 << 16)
#define HV_SCROLL 32

#define HV_CROSS_X 24
#define HV_CROSS_Y 22
#define HV_LAKE_X 40
#define HV_LAKE_Y 30
#define HV_BASE_TX 14
#define HV_BASE_TY 30
#define HV_ENEMY_TX 33
#define HV_ENEMY_TY 8

#define HV_OWNER_YI 0
#define HV_OWNER_SC 1

enum {
    HV_KIND_UNIT = 0,
    HV_KIND_BLDG = 1
};

enum {
    HV_TYPE_MBT = 0,
    HV_TYPE_BUGGY,
    HV_TYPE_AATANK,
    HV_TYPE_RIFLE,
    HV_TYPE_BASE,
    HV_TYPE_GEN,
    HV_TYPE_FACTORY,
    HV_TYPE_MINER,
    HV_TYPE_COUNT
};

enum {
    HV_TILE_GRASS = 0,
    HV_TILE_DIRT,
    HV_TILE_SAND,
    HV_TILE_ROAD,
    HV_TILE_CLIFF,
    HV_TILE_ROCK,
    HV_TILE_CRATER,
    HV_TILE_WATER
};

enum {
    HV_RES_NONE = 0,
    HV_RES_GOLD = 1,
    HV_RES_IRON = 2
};

enum {
    HV_ORDER_IDLE = 0,
    HV_ORDER_MOVE = 1
};

/* OpenHV vehicle sheets: 0 N, then counter-clockwise. */
enum {
    HV_FACE_N = 0,
    HV_FACE_NW,
    HV_FACE_W,
    HV_FACE_SW,
    HV_FACE_S,
    HV_FACE_SE,
    HV_FACE_E,
    HV_FACE_NE
};

enum {
    HV_KEY_LEFT = 1,
    HV_KEY_RIGHT,
    HV_KEY_UP,
    HV_KEY_DOWN,
    HV_KEY_ALL,
    HV_KEY_NEXT,
    HV_KEY_GO,
    HV_KEY_BASE,
    HV_KEY_ENEMY,
    HV_KEY_QUIT
};

enum {
    HV_DRAG_NONE = 0,
    HV_DRAG_VIEW = 1,
    HV_DRAG_MINI = 2
};

typedef struct HVActor {
    uint8_t kind;
    uint8_t type;
    uint8_t owner;
    uint8_t facing;
    uint8_t order;
    uint8_t selected;
    uint8_t sel_latch;
    uint8_t repaths;
    uint8_t foot_w;
    uint8_t foot_h;
    int16_t tile_x;
    int16_t tile_y;
    int16_t hp;
    int16_t hp_max;
    int16_t dest_x;
    int16_t dest_y;
    int16_t path_len;
    int16_t path_i;
    int32_t px; /* 16.16 world pixel, sprite centre */
    int32_t py;
    uint8_t path_x[HV_MAX_PATH];
    uint8_t path_y[HV_MAX_PATH];
} HVActor;

typedef struct HVMap {
    uint8_t kind[HV_MAP_W * HV_MAP_H];
    uint8_t var[HV_MAP_W * HV_MAP_H];
    uint8_t res[HV_MAP_W * HV_MAP_H];
    uint8_t res_var[HV_MAP_W * HV_MAP_H];
    uint8_t block[HV_MAP_W * HV_MAP_H];
} HVMap;

typedef struct HVWorld {
    HVMap map;
    HVActor actors[HV_MAX_ACTORS];
    int actor_count;
    int credits;
    int power_out;
    int power_use;
    int cam_x;
    int cam_y;
    int tick;
    int quit;
    int drag;
    int drag_x0, drag_y0, drag_x1, drag_y1;
    int marquee;
    int base_actor;
    int enemy_actor;
} HVWorld;

#endif /* HV_TYPES_H */
