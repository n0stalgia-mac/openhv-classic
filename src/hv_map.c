/* OpenHV Classic — GPLv3. 48x48 planet map. */
#include "hv_map.h"

#include <string.h>

int hv_map_in(int x, int y)
{
    return x >= 0 && y >= 0 && x < HV_MAP_W && y < HV_MAP_H;
}

int hv_map_terrain_blocks(int kind)
{
    return kind == HV_TILE_CLIFF || kind == HV_TILE_ROCK || kind == HV_TILE_WATER;
}

static int idx(int x, int y)
{
    return y * HV_MAP_W + x;
}

static void set_tile(HVMap *m, int x, int y, int kind, int var, int blocked)
{
    int i;
    if (!hv_map_in(x, y)) return;
    i = idx(x, y);
    m->kind[i] = (uint8_t)kind;
    m->var[i] = (uint8_t)var;
    m->block[i] = blocked ? 1 : 0;
}

static void set_res(HVMap *m, int x, int y, int res, int var)
{
    int i;
    if (!hv_map_in(x, y)) return;
    i = idx(x, y);
    if (hv_map_terrain_blocks(m->kind[i])) return;
    m->res[i] = (uint8_t)res;
    m->res_var[i] = (uint8_t)var;
    {
        int density = (var % 3) + 1;
        int base = res == HV_RES_GOLD ? HV_GOLD_CELL : HV_IRON_CELL;
        m->ore[i] = (uint16_t)(base * density);
    }
}

static void disk(HVMap *m, int cx, int cy, int r2, int kind, int var, int blocked)
{
    int y, x;
    for (y = cy - 8; y <= cy + 8; y++) {
        for (x = cx - 8; x <= cx + 8; x++) {
            int dx = x - cx;
            int dy = y - cy;
            if (dx * dx + dy * dy <= r2)
                set_tile(m, x, y, kind, var, blocked);
        }
    }
}

static void hroad(HVMap *m, int x0, int x1, int y)
{
    int x;
    if (x0 > x1) {
        int t = x0;
        x0 = x1;
        x1 = t;
    }
    for (x = x0; x <= x1; x++)
        set_tile(m, x, y, HV_TILE_ROAD, 0, 0);
}

static void vroad(HVMap *m, int x, int y0, int y1)
{
    int y;
    if (y0 > y1) {
        int t = y0;
        y0 = y1;
        y1 = t;
    }
    for (y = y0; y <= y1; y++)
        set_tile(m, x, y, HV_TILE_ROAD, 1, 0);
}

void hv_map_init(HVMap *m)
{
    int x, y;
    memset(m, 0, sizeof *m);
    for (y = 0; y < HV_MAP_H; y++) {
        for (x = 0; x < HV_MAP_W; x++) {
            int v = (x * 3 + y * 5) & 3;
            set_tile(m, x, y, HV_TILE_GRASS, v, 0);
        }
    }

    /* Northwest dirt basin. */
    for (y = 4; y <= 16; y++) {
        for (x = 2; x <= 16; x++) {
            int dx = x - 9;
            int dy = y - 10;
            if (dx * dx + dy * dy < 28)
                set_tile(m, x, y, HV_TILE_DIRT, ((x + y) & 1), 0);
        }
    }

    /* Crater lake in the south-east, sand rim, water core. */
    disk(m, HV_LAKE_X, HV_LAKE_Y, 22, HV_TILE_SAND, 0, 0);
    disk(m, HV_LAKE_X, HV_LAKE_Y, 14, HV_TILE_CRATER, 0, 0);
    disk(m, HV_LAKE_X, HV_LAKE_Y, 8, HV_TILE_WATER, 0, 1);
    disk(m, HV_LAKE_X, HV_LAKE_Y, 5, HV_TILE_WATER, 1, 1);
    set_tile(m, HV_LAKE_X, HV_LAKE_Y, HV_TILE_WATER, 0, 1);

    /* Rocky ridge with a gap, and a north-south ridge the road cuts. */
    for (x = 6; x <= 21; x++) {
        if (x == 14 || x == 15) continue;
        set_tile(m, x, 18, HV_TILE_CLIFF, x & 1, 1);
        set_tile(m, x, 19, HV_TILE_CLIFF, 2, 1);
    }
    for (y = 20; y <= 36; y++) {
        if (y == 26 || y == 27) continue;
        set_tile(m, 30, y, HV_TILE_CLIFF, y & 1, 1);
    }

    /* Keep both starting pads as clear grass. Roads are painted after. */
    for (y = 29; y <= 36; y++) {
        for (x = 8; x <= 23; x++)
            set_tile(m, x, y, HV_TILE_GRASS, (x + y) & 3, 0);
    }
    for (y = 6; y <= 18; y++) {
        for (x = 31; x <= 42; x++)
            set_tile(m, x, y, HV_TILE_GRASS, (x * 2 + y) & 3, 0);
    }

    /* Road network through the central crossroads. */
    vroad(m, HV_CROSS_X, 14, 34);
    hroad(m, 16, 36, HV_CROSS_Y);
    hroad(m, 19, HV_CROSS_X, 32);
    vroad(m, 34, 13, HV_CROSS_Y);
    set_tile(m, HV_CROSS_X, HV_CROSS_Y, HV_TILE_ROAD, 2, 0);
    set_tile(m, HV_CROSS_X, 32, HV_TILE_ROAD, 2, 0);
    set_tile(m, 34, HV_CROSS_Y, HV_TILE_ROAD, 2, 0);

    /* Boulders on open grass only. */
    {
        static const int rocks[][2] = {
            {6, 26}, {8, 23}, {12, 16}, {27, 28}, {36, 24},
            {42, 14}, {5, 36}, {27, 12}, {18, 8}, {44, 36}
        };
        int n = (int)(sizeof rocks / sizeof rocks[0]);
        int i;
        for (i = 0; i < n; i++) {
            int rx = rocks[i][0];
            int ry = rocks[i][1];
            int k;
            if (!hv_map_in(rx, ry)) continue;
            k = m->kind[idx(rx, ry)];
            if (k == HV_TILE_GRASS || k == HV_TILE_DIRT || k == HV_TILE_SAND)
                set_tile(m, rx, ry, HV_TILE_ROCK, i & 1, 1);
        }
    }

    /* Gold beside the Yuruki miner, iron by the crossroads and Synapol. */
    for (y = 30; y <= 35; y++) {
        for (x = 8; x <= 13; x++) {
            if (x >= 11 && x <= 12 && y >= 31 && y <= 33) continue;
            set_res(m, x, y, HV_RES_GOLD, (x + y) % 3);
        }
    }
    for (y = 20; y <= 24; y++) {
        for (x = 21; x <= 26; x++) {
            if (x == HV_CROSS_X && y == HV_CROSS_Y) continue;
            if (m->kind[idx(x, y)] == HV_TILE_ROAD) continue;
            set_res(m, x, y, HV_RES_IRON, (x + y) % 3);
        }
    }
    for (y = 14; y <= 18; y++) {
        for (x = 38; x <= 42; x++)
            set_res(m, x, y, HV_RES_IRON, (x * 3 + y) % 3);
    }

    /* The rally tile is always the road crossing, never a rock. */
    set_tile(m, HV_CROSS_X, HV_CROSS_Y, HV_TILE_ROAD, 2, 0);
    m->res[idx(HV_CROSS_X, HV_CROSS_Y)] = HV_RES_NONE;
}

int hv_map_passable(const HVMap *m, int x, int y)
{
    if (!hv_map_in(x, y)) return 0;
    return m->block[idx(x, y)] == 0;
}

int hv_map_kind_at(const HVMap *m, int x, int y)
{
    if (!hv_map_in(x, y)) return HV_TILE_CLIFF;
    return m->kind[idx(x, y)];
}

int hv_map_var_at(const HVMap *m, int x, int y)
{
    if (!hv_map_in(x, y)) return 0;
    return m->var[idx(x, y)];
}

int hv_map_res_at(const HVMap *m, int x, int y)
{
    if (!hv_map_in(x, y)) return HV_RES_NONE;
    return m->res[idx(x, y)];
}

int hv_map_res_var_at(const HVMap *m, int x, int y)
{
    if (!hv_map_in(x, y)) return 0;
    return m->res_var[idx(x, y)];
}

int hv_map_ore_at(const HVMap *m, int x, int y)
{
    if (!hv_map_in(x, y)) return 0;
    return m->ore[idx(x, y)];
}

int hv_map_take_ore(HVMap *m, int x, int y, int n, int *res_out)
{
    int i, have, take;
    if (!hv_map_in(x, y) || n <= 0) return 0;
    i = idx(x, y);
    have = m->ore[i];
    if (have <= 0) return 0;
    if (res_out) *res_out = m->res[i];
    take = have < n ? have : n;
    m->ore[i] = (uint16_t)(have - take);
    if (m->ore[i] == 0) {
        m->res[i] = HV_RES_NONE;
        m->res_var[i] = 0;
    }
    return take;
}

int hv_map_ore_total(const HVMap *m, int res)
{
    int i, n = 0;
    for (i = 0; i < HV_MAP_W * HV_MAP_H; i++) {
        if (m->res[i] == res) n += m->ore[i];
    }
    return n;
}

void hv_map_block_rect(HVMap *m, int x, int y, int w, int h)
{
    int yy, xx;
    for (yy = y; yy < y + h; yy++) {
        for (xx = x; xx < x + w; xx++) {
            if (!hv_map_in(xx, yy)) continue;
            m->block[idx(xx, yy)] = 1;
        }
    }
}

int hv_map_count_res(const HVMap *m, int res)
{
    int i, n = 0;
    for (i = 0; i < HV_MAP_W * HV_MAP_H; i++) {
        if (m->res[i] == res) n++;
    }
    return n;
}
