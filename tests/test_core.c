/* OpenHV Classic — GPLv3. Host checks for map, path, orders, and blit. */
#include "hv_map.h"
#include "hv_path.h"
#include "hv_render.h"
#include "hv_world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail;
static int g_pass;

static void expect(int cond, const char *msg)
{
    if (cond) {
        g_pass++;
        return;
    }
    fprintf(stderr, "FAIL %s\n", msg);
    g_fail++;
}

static void test_map(void)
{
    HVMap map;
    hv_map_init(&map);
    expect(hv_map_in(0, 0), "origin in map");
    expect(!hv_map_in(-1, 0), "negative x out");
    expect(!hv_map_in(HV_MAP_W, 0), "width out");
    expect(hv_map_passable(&map, HV_CROSS_X, HV_CROSS_Y), "crossroads open");
    expect(hv_map_kind_at(&map, HV_CROSS_X, HV_CROSS_Y) == HV_TILE_ROAD, "crossroads road");
    expect(!hv_map_passable(&map, HV_LAKE_X, HV_LAKE_Y), "lake blocked");
    expect(hv_map_kind_at(&map, HV_LAKE_X, HV_LAKE_Y) == HV_TILE_WATER, "lake water");
    expect(hv_map_kind_at(&map, -1, 0) == HV_TILE_CLIFF, "oob is cliff");
    expect(!hv_map_passable(&map, -1, 0), "oob blocked");
    expect(hv_map_terrain_blocks(HV_TILE_WATER), "water blocks");
    expect(hv_map_terrain_blocks(HV_TILE_CLIFF), "cliff blocks");
    expect(!hv_map_terrain_blocks(HV_TILE_GRASS), "grass open");
    expect(hv_map_count_res(&map, HV_RES_GOLD) > 8, "gold deposits");
    expect(hv_map_count_res(&map, HV_RES_IRON) > 8, "iron deposits");
    expect(hv_map_res_at(&map, HV_CROSS_X, HV_CROSS_Y) == HV_RES_NONE, "rally has no ore");
    hv_map_block_rect(&map, 2, 2, 2, 2);
    expect(!hv_map_passable(&map, 2, 2), "block rect");
    expect(!hv_map_passable(&map, 3, 3), "block rect far");
    expect(hv_map_passable(&map, 4, 4) || hv_map_kind_at(&map, 4, 4) != HV_TILE_GRASS
           || hv_map_passable(&map, 1, 1), "block stays local");
}

static void test_path(void)
{
    uint8_t blocked[16 * 16];
    uint8_t ox[32], oy[32];
    int reached = 0;
    int n, i;
    memset(blocked, 0, sizeof blocked);
    n = hv_astar(blocked, 16, 16, 1, 1, 6, 1, ox, oy, 32, HV_ASTAR_BUDGET, &reached);
    expect(n > 0, "open path steps");
    expect(reached == 1, "open path reaches");
    expect(ox[n - 1] == 6 && oy[n - 1] == 1, "open path ends on goal");
    expect(!(ox[0] == 1 && oy[0] == 1), "path omits the start tile");

    memset(blocked, 0, sizeof blocked);
    for (i = 0; i < 16; i++) {
        if (i != 4) blocked[i * 16 + 3] = 1;
    }
    reached = 0;
    n = hv_astar(blocked, 16, 16, 1, 1, 6, 1, ox, oy, 32, HV_ASTAR_BUDGET, &reached);
    expect(n > 0 && reached == 1, "path through a gap");
    for (i = 0; i < n; i++) {
        if (ox[i] == 3) expect(oy[i] == 4, "gap cell only");
    }

    memset(blocked, 0, sizeof blocked);
    blocked[1] = 1;
    blocked[4] = 1;
    reached = 1;
    n = hv_astar(blocked, 4, 4, 0, 0, 1, 1, ox, oy, 32, HV_ASTAR_BUDGET, &reached);
    expect(!(n == 1 && ox[0] == 1 && oy[0] == 1), "no corner cut");

    memset(blocked, 0, sizeof blocked);
    blocked[5] = 1;
    n = hv_astar(blocked, 8, 8, 0, 0, 5, 0, ox, oy, 32, HV_ASTAR_BUDGET, &reached);
    expect(n == 0, "blocked goal");
    n = hv_astar(blocked, 8, 8, 2, 2, 2, 2, ox, oy, 32, HV_ASTAR_BUDGET, &reached);
    expect(n == 0, "already there");
    n = hv_astar(0, 8, 8, 0, 0, 1, 0, ox, oy, 32, HV_ASTAR_BUDGET, &reached);
    expect(n == 0, "null grid");
    n = hv_astar(blocked, 8, 8, 0, 0, 7, 0, ox, oy, 32, 1, &reached);
    expect(n == 0, "tiny budget stays put");
}

static void test_remap(void)
{
    const uint8_t *pal = hv_palette_rgb();
    int seen[256];
    int i;
    expect(pal[0] == 255 && pal[1] == 255 && pal[2] == 255, "index 0 white key");
    expect(pal[255 * 3] == 0 && pal[255 * 3 + 1] == 0 && pal[255 * 3 + 2] == 0, "index 255 black");
    expect(pal[63 * 3 + 1] > pal[63 * 3], "bright green ramp");
    expect(pal[95 * 3 + 2] > pal[95 * 3 + 0], "bright blue ramp");
    expect(pal[15 * 3] > pal[15 * 3 + 2], "bright red ramp");

    expect(hv_remap_index(HV_OWNER_YI, 0) == 0, "yi keeps clear");
    expect(hv_remap_index(HV_OWNER_SC, 255) == 255, "sc keeps black");
    expect(hv_remap_index(HV_OWNER_YI, 30) == 30, "yi keeps other");
    expect(hv_remap_index(HV_OWNER_YI, 47) == 47, "below ramp");
    expect(hv_remap_index(HV_OWNER_SC, 64) == 64, "above ramp");
    expect(hv_remap_index(-1, 63) == 63, "terrain owner");
    expect(hv_remap_index(HV_OWNER_YI, 63) == 95, "yi bright");
    expect(hv_remap_index(HV_OWNER_YI, 48) == 80, "yi dark");
    expect(hv_remap_index(HV_OWNER_SC, 63) == 15, "sc bright");
    expect(hv_remap_index(HV_OWNER_SC, 62) == 15, "sc next bright");
    expect(hv_remap_index(HV_OWNER_SC, 48) == 2, "sc dark");
    expect(hv_remap_index(HV_OWNER_YI, 63) != hv_remap_index(HV_OWNER_SC, 63), "factions differ");

    memset(seen, 0, sizeof seen);
    for (i = 48; i <= 63; i++) {
        int c = hv_remap_index(HV_OWNER_YI, i);
        expect(c >= 80 && c <= 95, "yi inside blue ramp");
        expect(!seen[c], "yi ramp unique");
        seen[c] = 1;
    }
    for (i = 48; i <= 63; i++) {
        int c = hv_remap_index(HV_OWNER_SC, i);
        expect(c >= 2 && c <= 15, "sc inside red ramp");
    }
}

static void test_world(void)
{
    HVWorld w;
    int i, yi = 0, sc = 0, bld = 0, moved = 0;
    int cam_x, cam_y, base_x, base_y;
    int32_t px_before[HV_MAX_ACTORS];
    int32_t py_before[HV_MAX_ACTORS];
    const HVActor *hit = 0;

    hv_world_init(&w);
    expect(w.credits == 7500, "starting credits");
    expect(w.power_out == 100 && w.power_use == 40, "starting power");
    expect(hv_world_player_units(&w) == 9, "nine yuruki units");
    expect(hv_world_selected_count(&w) == 2, "two mbt selected");
    expect(!hv_map_passable(&w.map, HV_BASE_TX, HV_BASE_TY), "base footprint blocked");
    for (i = 0; i < w.actor_count; i++) {
        if (w.actors[i].kind == HV_KIND_BLDG) bld++;
        else if (w.actors[i].owner == HV_OWNER_YI) yi++;
        else if (w.actors[i].owner == HV_OWNER_SC) sc++;
    }
    expect(bld == 8, "eight buildings");
    expect(yi == 9 && sc == 5, "both squads");

    cam_x = w.cam_x;
    cam_y = w.cam_y;
    hv_world_key(&w, HV_KEY_RIGHT);
    expect(w.cam_x == cam_x + HV_SCROLL, "scroll right");
    hv_world_key(&w, HV_KEY_LEFT);
    expect(w.cam_x == cam_x, "scroll left");
    hv_world_key(&w, HV_KEY_DOWN);
    expect(w.cam_y == cam_y + HV_SCROLL, "scroll down");
    hv_world_key(&w, HV_KEY_UP);
    expect(w.cam_y == cam_y, "scroll up");

    hv_world_key(&w, HV_KEY_ALL);
    expect(hv_world_selected_count(&w) == 9, "select all");
    hv_world_key(&w, HV_KEY_NEXT);
    expect(hv_world_selected_count(&w) == 1, "cycle to one");

    hv_world_key(&w, HV_KEY_BASE);
    base_x = w.cam_x;
    base_y = w.cam_y;
    hv_world_key(&w, HV_KEY_ENEMY);
    expect(w.cam_x != base_x || w.cam_y != base_y, "enemy camera");
    hv_world_key(&w, HV_KEY_BASE);
    expect(w.cam_x == base_x && w.cam_y == base_y, "base camera restored");

    hv_world_init(&w);
    for (i = 0; i < w.actor_count; i++) {
        if (w.actors[i].kind == HV_KIND_UNIT && w.actors[i].owner == HV_OWNER_YI) {
            hit = &w.actors[i];
            break;
        }
    }
    expect(hit != 0, "a player unit exists");
    if (hit) {
        int sx = HV_VIEW_X + (int)(hit->px >> 16) - w.cam_x;
        int sy = HV_VIEW_Y + (int)(hit->py >> 16) - w.cam_y;
        hv_world_mouse_down(&w, sx, sy, 0);
        hv_world_mouse_up(&w, sx, sy, 0);
        expect(hv_world_selected_count(&w) == 1, "click selects one");
        expect(w.actors[hit - w.actors].selected == 1, "clicked unit selected");
    }

    hv_world_mouse_down(&w, HV_VIEW_X + 2, HV_VIEW_Y + 2, 0);
    hv_world_mouse_move(&w, HV_VIEW_X + HV_VIEW_W - 2, HV_VIEW_Y + HV_VIEW_H - 2);
    hv_world_mouse_up(&w, HV_VIEW_X + HV_VIEW_W - 2, HV_VIEW_Y + HV_VIEW_H - 2, 0);
    expect(w.marquee == 0, "marquee cleared");
    expect(hv_world_selected_count(&w) == hv_world_player_units(&w), "marquee selects squad");

    hv_world_mouse_down(&w, HV_MINI_X + HV_CROSS_X * HV_MINI_SCALE + 1,
                        HV_MINI_Y + HV_CROSS_Y * HV_MINI_SCALE + 1, 0);
    hv_world_mouse_up(&w, HV_MINI_X + HV_CROSS_X * HV_MINI_SCALE + 1,
                      HV_MINI_Y + HV_CROSS_Y * HV_MINI_SCALE + 1, 0);
    expect(w.cam_x == HV_CROSS_X * HV_TILE + HV_TILE / 2 - HV_VIEW_W / 2, "minimap x");
    expect(w.cam_y == HV_CROSS_Y * HV_TILE + HV_TILE / 2 - HV_VIEW_H / 2, "minimap y");

    hv_world_init(&w);
    for (i = 0; i < w.actor_count; i++) {
        px_before[i] = w.actors[i].px;
        py_before[i] = w.actors[i].py;
    }
    hv_world_key(&w, HV_KEY_GO);
    for (i = 0; i < 50; i++) hv_world_tick(&w);
    for (i = 0; i < w.actor_count; i++) {
        HVActor *a = &w.actors[i];
        if (a->kind == HV_KIND_UNIT && a->owner == HV_OWNER_YI &&
            (a->px != px_before[i] || a->py != py_before[i]))
            moved++;
    }
    expect(moved >= 2, "selected tanks move");

    hv_world_key(&w, HV_KEY_QUIT);
    expect(w.quit == 1, "quit");
}

static void test_render(void)
{
    HVWorld w;
    uint8_t *pix;
    int x, y, blues = 0, reds = 0, changed = 0;
    pix = (uint8_t *)malloc((size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H);
    expect(pix != 0, "framebuffer");
    if (!pix) return;
    memset(pix, 0xA5, (size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H);
    hv_world_init(&w);
    hv_render(&w, pix, HV_SCREEN_W, 30);
    expect(pix[2 * HV_SCREEN_W + 2] != 0xA5, "status painted");
    expect(pix[40 * HV_SCREEN_W + 40] != 0xA5, "view painted");
    expect(pix[40 * HV_SCREEN_W + 500] != 0xA5, "minimap painted");
    expect(pix[200 * HV_SCREEN_W + 500] != 0xA5, "sidebar painted");
    for (y = HV_VIEW_Y; y < HV_VIEW_Y + HV_VIEW_H; y++) {
        for (x = HV_VIEW_X; x < HV_VIEW_X + HV_VIEW_W; x++) {
            int c = pix[y * HV_SCREEN_W + x];
            if (c != 0xA5) changed++;
            if (c >= 80 && c <= 95) blues++;
        }
    }
    expect(changed > 1000, "view has terrain");
    expect(blues > 20, "yuruki blue on screen");

    hv_world_key(&w, HV_KEY_ENEMY);
    memset(pix, 0xA5, (size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H);
    hv_render(&w, pix, HV_SCREEN_W, 30);
    for (y = HV_VIEW_Y; y < HV_VIEW_Y + HV_VIEW_H; y++) {
        for (x = HV_VIEW_X; x < HV_VIEW_X + HV_VIEW_W; x++) {
            int c = pix[y * HV_SCREEN_W + x];
            if (c >= 2 && c <= 15) reds++;
        }
    }
    expect(reds > 20, "synapol red on screen");
    hv_render(0, pix, HV_SCREEN_W, 0);
    hv_render(&w, 0, HV_SCREEN_W, 0);
    hv_render(&w, pix, 4, 0);
    free(pix);
}

int main(void)
{
    test_map();
    test_path();
    test_remap();
    test_world();
    test_render();
    if (g_fail) {
        fprintf(stderr, "%d failed, %d passed\n", g_fail, g_pass);
        return 1;
    }
    printf("%d passed\n", g_pass);
    return 0;
}
