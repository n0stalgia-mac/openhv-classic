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
    expect(w.power_out == 240 && w.power_use == 120, "starting power");
    expect(hv_world_player_units(&w) == 9, "nine yuruki units");
    expect(hv_world_selected_count(&w) == 2, "two mbt selected");
    expect(!hv_map_passable(&w.map, HV_BASE_TX, HV_BASE_TY), "base footprint blocked");
    for (i = 0; i < w.actor_count; i++) {
        if (w.actors[i].kind == HV_KIND_BLDG) bld++;
        else if (w.actors[i].owner == HV_OWNER_YI) yi++;
        else if (w.actors[i].owner == HV_OWNER_SC) sc++;
    }
    expect(bld == 8, "eight buildings");
    expect(yi == 10 && sc == 5, "squads plus hauler");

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
    hv_world_mouse_move(&w, HV_VIEW_X + HV_VIEW_W - 2, HV_VIEW_Y + hv_ui.view_h - 2);
    hv_world_mouse_up(&w, HV_VIEW_X + HV_VIEW_W - 2, HV_VIEW_Y + hv_ui.view_h - 2, 0);
    expect(w.marquee == 0, "marquee cleared");
    expect(hv_world_selected_count(&w) == hv_world_player_units(&w), "marquee selects squad");

    hv_world_mouse_down(&w, hv_ui.mini_x + HV_CROSS_X * hv_ui.mini_scale + 1,
                        hv_ui.mini_y + HV_CROSS_Y * hv_ui.mini_scale + 1, 0);
    hv_world_mouse_up(&w, hv_ui.mini_x + HV_CROSS_X * hv_ui.mini_scale + 1,
                      hv_ui.mini_y + HV_CROSS_Y * hv_ui.mini_scale + 1, 0);
    expect(w.cam_x == HV_CROSS_X * HV_TILE + HV_TILE / 2 - hv_ui.view_w / 2, "minimap x");
    expect(w.cam_y == HV_CROSS_Y * HV_TILE + HV_TILE / 2 - hv_ui.view_h / 2, "minimap y");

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
    pix = (uint8_t *)malloc((size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H_FULL);
    expect(pix != 0, "framebuffer");
    if (!pix) return;
    memset(pix, 0xA5, (size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H_FULL);
    hv_world_init(&w);
    hv_render(&w, pix, HV_SCREEN_W, 30);
    expect(pix[2 * HV_SCREEN_W + 2] != 0xA5, "status painted");
    expect(pix[40 * HV_SCREEN_W + 40] != 0xA5, "view painted");
    expect(pix[40 * HV_SCREEN_W + 500] != 0xA5, "minimap painted");
    expect(pix[200 * HV_SCREEN_W + 500] != 0xA5, "sidebar painted");
    for (y = hv_ui.view_y; y < hv_ui.view_y + hv_ui.view_h; y++) {
        for (x = hv_ui.view_x; x < hv_ui.view_x + hv_ui.view_w; x++) {
            int c = pix[y * HV_SCREEN_W + x];
            if (c != 0xA5) changed++;
            if (c >= 80 && c <= 95) blues++;
        }
    }
    expect(changed > 1000, "view has terrain");
    expect(blues > 20, "yuruki blue on screen");

    hv_world_key(&w, HV_KEY_ENEMY);
    memset(pix, 0xA5, (size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H_FULL);
    hv_render(&w, pix, HV_SCREEN_W, 30);
    for (y = hv_ui.view_y; y < hv_ui.view_y + hv_ui.view_h; y++) {
        for (x = hv_ui.view_x; x < hv_ui.view_x + hv_ui.view_w; x++) {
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

static int cheb_px(int32_t ax, int32_t ay, int32_t bx, int32_t by)
{
    int dx = (int)((ax - bx) >> 16);
    int dy = (int)((ay - by) >> 16);
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    return dx > dy ? dx : dy;
}

static void test_move_all(void)
{
    HVWorld w;
    int32_t px0[HV_MAX_ACTORS], py0[HV_MAX_ACTORS];
    int i, orders, moved40, arrived, t;
    char msg[80];
    hv_ui_init(640, 800);
    hv_world_init(&w);
    for (i = 0; i < w.actor_count; i++) {
        px0[i] = w.actors[i].px;
        py0[i] = w.actors[i].py;
    }
    hv_world_key(&w, HV_KEY_ALL);
    hv_world_key(&w, HV_KEY_GO);
    orders = 0;
    for (i = 0; i < w.actor_count; i++) {
        HVActor *a = &w.actors[i];
        if (a->kind == HV_KIND_UNIT && a->owner == HV_OWNER_YI &&
            a->type != HV_TYPE_HAULER && a->order == HV_ORDER_MOVE)
            orders++;
    }
    expect(orders == 9, "select-all G orders all nine");
    moved40 = 0;
    arrived = -1;
    for (t = 1; t <= 200; t++) {
        int near = 0, far = 0, step = 0;
        hv_world_tick(&w);
        for (i = 0; i < w.actor_count; i++) {
            HVActor *a = &w.actors[i];
            int tx, ty, dx, dy;
            if (a->kind != HV_KIND_UNIT || a->owner != HV_OWNER_YI) continue;
            if (a->type == HV_TYPE_HAULER) continue;
            if (cheb_px(a->px, a->py, px0[i], py0[i]) > 40) step++;
            tx = (int)(a->px >> 16) / HV_TILE;
            ty = (int)(a->py >> 16) / HV_TILE;
            dx = tx - HV_CROSS_X;
            dy = ty - HV_CROSS_Y;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            if (dx <= 3 && dy <= 3) near++;
            else far++;
        }
        if (t == 40) moved40 = step;
        if (arrived < 0 && far == 0 && near == 9) arrived = t;
    }
    expect(moved40 == 9, "all nine have moved by tick 40");
    sprintf(msg, "nine reach the crossroads (tick %d)", arrived);
    expect(arrived >= 80 && arrived <= 180, msg);
}

static int find_place(const HVWorld *w, int type, int *ox, int *oy)
{
    int y, x;
    for (y = 0; y < HV_MAP_H; y++) {
        for (x = 0; x < HV_MAP_W; x++) {
            if (hv_world_can_place(w, type, x, y)) {
                *ox = x;
                *oy = y;
                return 1;
            }
        }
    }
    return 0;
}

static void click_tile(HVWorld *w, int tx, int ty)
{
    int sx, sy;
    hv_world_center_tile(w, tx, ty);
    sx = hv_ui.view_x + tx * HV_TILE + HV_TILE / 2 - w->cam_x;
    sy = hv_ui.view_y + ty * HV_TILE + HV_TILE / 2 - w->cam_y;
    hv_world_mouse_down(w, sx, sy, 0);
    hv_world_mouse_up(w, sx, sy, 0);
}

static void test_economy(void)
{
    HVWorld w;
    int credits, ore, gold, i, tx, ty, units, rx, ry, rw, rh;
    int rifle_at;

    hv_ui_init(640, 800);
    hv_world_init(&w);
    credits = w.credits;
    ore = hv_map_ore_at(&w.map, 10, 30);
    gold = hv_map_ore_total(&w.map, HV_RES_GOLD);
    expect(w.haul_actor >= 0, "hauler spawned");
    expect(ore >= HV_HAUL_LOAD, "gold under the hauler");
    for (i = 0; i < 300; i++) hv_world_tick(&w);
    expect(w.credits >= credits + HV_HAUL_LOAD, "hauler delivers credits");
    expect(hv_map_ore_total(&w.map, HV_RES_GOLD) < gold, "gold deposit shrinks");

    hv_world_init(&w);
    expect(hv_world_enqueue(&w, HV_TYPE_RIFLE) == 1, "queue rifle");
    expect(w.credits == 7500 - 200, "rifle cost deducted");
    expect(w.queue[HV_TAB_INF].n == 1, "infantry queue holds rifle");
    expect(w.queue[HV_TAB_INF].total == 40, "rifle build time");
    for (i = 0; i < 20; i++) hv_world_tick(&w);
    expect(w.queue[HV_TAB_INF].progress == 20, "rifle build progress");
    units = hv_world_player_units(&w);
    for (; i < 40; i++) hv_world_tick(&w);
    expect(hv_world_player_units(&w) == units + 1, "rifle exits the factory");
    expect(w.queue[HV_TAB_INF].n == 0, "rifle queue clears");
    expect(w.actors[w.actor_count - 1].type == HV_TYPE_RIFLE, "new actor is a rifle");
    expect(w.actors[w.actor_count - 1].tile_x < 14 ||
           w.actors[w.actor_count - 1].tile_x >= 16 ||
           w.actors[w.actor_count - 1].tile_y < 33 ||
           w.actors[w.actor_count - 1].tile_y >= 35,
           "rifle is outside the factory");

    hv_world_init(&w);
    hv_ui_tab_rect(HV_TAB_INF, &rx, &ry, &rw, &rh);
    hv_world_mouse_down(&w, rx + 2, ry + 2, 0);
    hv_world_mouse_up(&w, rx + 2, ry + 2, 0);
    expect(w.tab == HV_TAB_INF, "inf tab click");
    hv_ui_item_rect(0, hv_prod_tab_count(HV_TAB_BLDG), &rx, &ry, &rw, &rh);
    w.tab = HV_TAB_BLDG;
    hv_world_mouse_down(&w, rx + 2, ry + 2, 0);
    hv_world_mouse_up(&w, rx + 2, ry + 2, 0);
    expect(w.credits == 7500 - 300, "sidebar queues a generator");
    expect(w.queue[HV_TAB_BLDG].n == 1, "building queue holds generator");
    for (i = 0; i < 80 && w.place_type < 0; i++) hv_world_tick(&w);
    expect(w.place_type == HV_TYPE_GEN, "generator waits for placement");
    expect(!hv_world_can_place(&w, HV_TYPE_GEN, HV_LAKE_X, HV_LAKE_Y), "lake rejects a building");
    expect(!hv_world_can_place(&w, HV_TYPE_GEN, 0, 0), "far ground rejects a building");
    expect(find_place(&w, HV_TYPE_GEN, &tx, &ty), "a valid pad exists");
    click_tile(&w, tx, ty);
    expect(w.place_type < 0, "generator placed");
    expect(!hv_map_passable(&w.map, tx, ty), "pad is now blocked");
    expect(w.power_out == 360, "generator adds 120 power");

    hv_world_init(&w);
    for (i = 0; i < 7; i++) {
        expect(hv_world_enqueue(&w, HV_TYPE_TURRET) == 1, "queue turret");
        for (units = 0; units < 250 && w.place_type < 0; units++) hv_world_tick(&w);
        expect(w.place_type == HV_TYPE_TURRET, "turret ready to place");
        expect(find_place(&w, HV_TYPE_TURRET, &tx, &ty), "turret pad");
        click_tile(&w, tx, ty);
        expect(w.place_type < 0, "turret placed");
    }
    expect(w.power_use > w.power_out, "seven turrets overload the grid");
    units = hv_world_player_units(&w);
    expect(hv_world_enqueue(&w, HV_TYPE_RIFLE) == 1, "queue rifle on low power");
    rifle_at = -1;
    for (i = 1; i <= 120; i++) {
        hv_world_tick(&w);
        if (rifle_at < 0 && hv_world_player_units(&w) > units) rifle_at = i;
    }
    expect(rifle_at > 50, "low power slows production");
    expect(rifle_at > 0 && rifle_at <= 100, "low power still finishes");

    hv_world_init(&w);
    expect(hv_world_enqueue(&w, HV_TYPE_BUGGY) == 1, "queue buggy");
    expect(w.credits == 7500 - 800, "buggy cost deducted");
    units = hv_world_player_units(&w);
    for (i = 0; i < 160; i++) hv_world_tick(&w);
    expect(hv_world_player_units(&w) == units + 1, "buggy exits the factory");
    expect(w.actors[w.actor_count - 1].type == HV_TYPE_BUGGY, "new actor is a buggy");
}

static void test_layout(void)
{
    HVWorld w;
    int tab, x, y, rw, rh;
    uint8_t *pix;
    hv_ui_init(640, 460);
    expect(hv_ui.short_screen == 1, "460-tall desktop is short");
    expect(hv_ui.frame_w == 640 && hv_ui.frame_h == 460, "frame is 640x460");
    expect(hv_ui.view_y + hv_ui.view_h == hv_ui.frame_h, "view fills under the status");
    expect(hv_ui.side_y + hv_ui.side_h == hv_ui.frame_h, "sidebar fills the frame");
    expect(hv_ui.view_w + hv_ui.side_w == hv_ui.frame_w, "view and sidebar tile the width");
    for (tab = 0; tab < HV_TAB_COUNT; tab++) {
        hv_ui_tab_rect(tab, &x, &y, &rw, &rh);
        expect(x >= hv_ui.side_x && x + rw <= hv_ui.side_x + hv_ui.side_w, "tab inside sidebar");
        expect(y >= hv_ui.side_y && y + rh <= hv_ui.frame_h, "tab inside the frame");
    }
    hv_world_init(&w);
    expect(hv_world_player_units(&w) == 9, "short layout still has the squad");
    hv_world_key(&w, HV_KEY_ALL);
    expect(hv_world_selected_count(&w) == 9, "select all on the short layout");

    pix = (uint8_t *)malloc((size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H_FULL);
    expect(pix != 0, "short framebuffer");
    if (pix) {
        memset(pix, 0xA5, (size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H_FULL);
        hv_render(&w, pix, HV_SCREEN_W, 0);
        expect(pix[(hv_ui.frame_h - 1) * HV_SCREEN_W + 8] != 0xA5, "bottom row painted");
        hv_ui_tab_rect(HV_TAB_INF, &x, &y, &rw, &rh);
        expect(pix[(y + 2) * HV_SCREEN_W + (x + 2)] != 0xA5, "infantry tab painted");
        free(pix);
    }

    hv_ui_init(640, 800);
    expect(hv_ui.short_screen == 0, "tall desktop keeps the full frame");
    expect(hv_ui.frame_h == 480 && hv_ui.view_h == 440, "full view is 440 rows");
    expect(hv_ui.tab_y == 392, "full layout tabs stay put");
}

static void test_frame(void)
{
    HVWorld w;
    uint8_t *a, *b;
    int n, rx[8], ry[8], rw[8], rh[8], i;
    size_t bytes = (size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H_FULL;
    hv_ui_init(640, 800);
    hv_frame_reset();
    a = (uint8_t *)malloc(bytes);
    b = (uint8_t *)malloc(bytes);
    expect(a && b, "two framebuffers");
    if (!a || !b) {
        free(a);
        free(b);
        return;
    }
    memset(a, 0xA5, bytes);
    memset(b, 0xA5, bytes);
    hv_world_init(&w);
    n = hv_frame(b, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 8);
    hv_render(&w, a, HV_SCREEN_W, 12);
    expect(n > 0, "first frame is dirty");
    expect(memcmp(a, b, bytes) == 0, "first frame matches a full paint");
    n = hv_frame(b, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 8);
    expect(n == 0, "unchanged frame copies nothing");
    for (i = 0; i < 8; i++) hv_world_tick(&w);
    n = hv_frame(b, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 8);
    hv_render(&w, a, HV_SCREEN_W, 12);
    expect(n > 0, "a tick dirties the frame");
    expect(memcmp(a, b, bytes) == 0, "dirty redraw matches a full paint");
    hv_world_key(&w, HV_KEY_RIGHT);
    n = hv_frame(b, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 8);
    hv_render(&w, a, HV_SCREEN_W, 12);
    expect(n > 0, "scroll dirties the view");
    expect(memcmp(a, b, bytes) == 0, "scrolled frame matches a full paint");
    free(a);
    free(b);
    hv_frame_reset();
}

static char g_detail[192];

static int band_area(const int *rx, const int *ry, const int *rw, const int *rh,
                     int n, int bx, int by, int bw, int bh)
{
    int i, area = 0;
    int bx1 = bx + bw;
    int by1 = by + bh;
    for (i = 0; i < n; i++) {
        int x0 = rx[i] > bx ? rx[i] : bx;
        int y0 = ry[i] > by ? ry[i] : by;
        int x1 = rx[i] + rw[i];
        int y1 = ry[i] + rh[i];
        if (x1 > bx1) x1 = bx1;
        if (y1 > by1) y1 = by1;
        if (x0 < x1 && y0 < y1) area += (x1 - x0) * (y1 - y0);
    }
    return area;
}

static int full_side(const int *rw, const int *rh, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        if (rw[i] >= hv_ui.side_w && rh[i] >= hv_ui.side_h / 2) return 1;
    }
    return 0;
}

/* Report the first pixel that disagrees so a dirty-rect miss is locatable. */
static void expect_match(const uint8_t *full, const uint8_t *inc, const char *what)
{
    int x, y;
    if (memcmp(full, inc, (size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H_FULL) == 0) {
        g_pass++;
        return;
    }
    for (y = 0; y < HV_SCREEN_H_FULL; y++) {
        for (x = 0; x < HV_SCREEN_W; x++) {
            if (full[y * HV_SCREEN_W + x] == inc[y * HV_SCREEN_W + x]) continue;
            snprintf(g_detail, sizeof g_detail,
                     "%s pixel %d,%d full %u inc %u", what, x, y,
                     full[y * HV_SCREEN_W + x], inc[y * HV_SCREEN_W + x]);
            expect(0, g_detail);
            return;
        }
    }
    expect(0, what);
}

static void test_keys(void)
{
    HVWorld w;
    int i;

    hv_ui_init(640, 460);
    hv_world_init(&w);
    hv_world_key(&w, HV_KEY_PLACE);
    expect(w.place_type < 0, "place with nothing ready is a no-op");
    expect(w.power_out == 240, "place no-op keeps starting power");

    hv_world_key(&w, HV_KEY_QUEUE_GEN);
    expect(w.credits == 7200, "Z deducts the generator cost");
    expect(w.queue[HV_TAB_BLDG].n == 1, "Z queues one building");
    expect(w.queue[HV_TAB_BLDG].type[0] == HV_TYPE_GEN, "Z queues a generator");
    for (i = 0; i < 80 && w.place_type < 0; i++) hv_world_tick(&w);
    expect(w.place_type == HV_TYPE_GEN, "generator is ready to place");
    expect(i <= 60, "generator finishes inside its build time");
    hv_world_key(&w, HV_KEY_PLACE);
    expect(w.place_type < 0, "P places the generator");
    expect(w.power_out == 360, "placed generator adds 120 power");

    hv_world_init(&w);
    hv_world_key(&w, HV_KEY_QUEUE_FACT);
    expect(w.credits == 6500, "F deducts the factory cost");
    expect(w.queue[HV_TAB_BLDG].n == 1 &&
           w.queue[HV_TAB_BLDG].type[0] == HV_TYPE_FACTORY, "F queues a factory");

    hv_world_init(&w);
    hv_world_key(&w, HV_KEY_QUEUE_TURRET);
    expect(w.credits == 6500, "T deducts the turret cost");
    expect(w.queue[HV_TAB_DEF].n == 1 &&
           w.queue[HV_TAB_DEF].type[0] == HV_TYPE_TURRET, "T queues a turret");

    hv_world_init(&w);
    hv_world_key(&w, HV_KEY_QUEUE_VEH);
    expect(w.credits == 7500 - 1700, "V deducts the MBT cost");
    expect(w.queue[HV_TAB_VEH].n == 1 &&
           w.queue[HV_TAB_VEH].type[0] == HV_TYPE_MBT, "V queues an MBT");

    hv_world_init(&w);
    hv_world_key(&w, HV_KEY_QUEUE_INF);
    expect(w.credits == 7300, "I deducts the rifle cost");
    expect(w.queue[HV_TAB_INF].n == 1 &&
           w.queue[HV_TAB_INF].type[0] == HV_TYPE_RIFLE, "I queues a rifle");

    hv_world_init(&w);
    hv_world_key(&w, HV_KEY_ALL);
    expect(hv_world_selected_count(&w) == 9, "1 still selects the squad");
    hv_world_key(&w, HV_KEY_GO);
    {
        int orders = 0;
        for (i = 0; i < w.actor_count; i++) {
            HVActor *a = &w.actors[i];
            if (a->kind == HV_KIND_UNIT && a->owner == HV_OWNER_YI &&
                a->type != HV_TYPE_HAULER && a->order == HV_ORDER_MOVE)
                orders++;
        }
        expect(orders == 9, "G still orders the squad");
    }
}

static void drain_gold(HVWorld *w)
{
    int x, y;
    for (y = 0; y < HV_MAP_H; y++) {
        for (x = 0; x < HV_MAP_W; x++) {
            if (hv_map_res_at(&w->map, x, y) == HV_RES_GOLD)
                hv_map_take_ore(&w->map, x, y, 100000, 0);
        }
    }
}

static void test_iron(void)
{
    HVWorld w;
    int i, iron, credits, got = 0;
    hv_world_init(&w);
    drain_gold(&w);
    iron = hv_map_ore_total(&w.map, HV_RES_IRON);
    credits = w.credits;
    expect(hv_map_ore_total(&w.map, HV_RES_GOLD) == 0, "gold field is empty");
    expect(iron > 0, "iron field remains");
    for (i = 0; i < 2500; i++) {
        hv_world_tick(&w);
        if (w.credits > credits && hv_map_ore_total(&w.map, HV_RES_IRON) < iron) {
            got = i + 1;
            break;
        }
    }
    snprintf(g_detail, sizeof g_detail,
             "hauler banks iron by tick 2500 (got %d credits %d iron %d)",
             got, w.credits, hv_map_ore_total(&w.map, HV_RES_IRON));
    expect(got > 0, g_detail);
}

static void test_frame_budget(void)
{
    HVWorld w;
    uint8_t *full, *inc;
    int rx[32], ry[32], rw[32], rh[32];
    int i, n, frames = 0;
    int view_sum = 0, stat_sum = 0, mini_sum = 0;
    int view_max = 0, water_max = 0, base_phase_max = 0;
    int bar_checked = 0;
    long view_px;
    size_t bytes = (size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H_FULL;
    HVDiag diag;

    hv_ui_init(640, 460);
    hv_frame_reset();
    hv_frame_set_diag(0);
    full = (uint8_t *)malloc(bytes);
    inc = (uint8_t *)malloc(bytes);
    expect(full && inc, "budget framebuffers");
    if (!full || !inc) {
        free(full);
        free(inc);
        return;
    }
    memset(full, 0xA5, bytes);
    memset(inc, 0xA5, bytes);
    hv_world_init(&w);
    hv_world_key(&w, HV_KEY_ALL);
    hv_world_key(&w, HV_KEY_GO);
    n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 32);
    hv_render(&w, full, HV_SCREEN_W, 12);
    expect(n > 0 && n <= 32, "opening frame fits 32 rects");
    expect_match(full, inc, "opening frame");

    hv_world_key(&w, HV_KEY_QUEUE_GEN);
    for (i = 0; i < 40; i++) {
        int va, sa, ma;
        hv_world_tick(&w);
        hv_world_tick(&w);
        n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 32);
        hv_render(&w, full, HV_SCREEN_W, 12);
        snprintf(g_detail, sizeof g_detail, "play frame %d rects %d", i, n);
        expect(n > 0 && n <= 32, g_detail);
        snprintf(g_detail, sizeof g_detail, "play frame %d", i);
        expect_match(full, inc, g_detail);
        va = band_area(rx, ry, rw, rh, n, hv_ui.view_x, hv_ui.view_y,
                       hv_ui.view_w, hv_ui.view_h);
        sa = band_area(rx, ry, rw, rh, n, 0, 0, hv_ui.frame_w, hv_ui.status_h);
        ma = band_area(rx, ry, rw, rh, n, hv_ui.mini_x, hv_ui.mini_y,
                       hv_ui.mini_size, hv_ui.mini_size);
        view_sum += va;
        stat_sum += sa;
        mini_sum += ma;
        if (va > view_max) view_max = va;
        frames++;
        if ((w.tick >> 3) != ((w.tick - 2) >> 3) && va > base_phase_max)
            base_phase_max = va;
        /* Cargo has settled and the generator bar is the only sidebar
           chrome that changes. A full sidebar blit would be 160x440. */
        if (w.tick >= 16 && w.tick <= 40 && w.haul_cargo > 0 && !full_side(rw, rh, n))
            bar_checked = 1;
    }
    view_px = (long)hv_ui.view_w * (long)hv_ui.view_h;
    snprintf(g_detail, sizeof g_detail,
             "mean view %d status %d mini %d max view %d phase %d full %ld",
             frames ? view_sum / frames : -1,
             frames ? stat_sum / frames : -1,
             frames ? mini_sum / frames : -1,
             view_max, base_phase_max, view_px);
    printf("budget %s\n", g_detail);
    expect(frames == 40, "forty play frames");
    expect(view_sum / frames < 100000, g_detail);
    expect(stat_sum / frames < 1500, g_detail);
    expect(mini_sum / frames < 8000, g_detail);
    expect(base_phase_max < 100000, "water off-camera does not fill the view");
    expect(bar_checked, "queue progress does not redraw the sidebar");

    memset(&diag, 0, sizeof diag);
    diag.frames = 11;
    diag.copies = 6;
    diag.pixels = 900;
    diag.draw_ticks = 20;
    diag.copy_ticks = 4;
    diag.wait_ticks = 8;
    diag.depth_src = 8;
    diag.depth_dst = 8;
    diag.seed_match = 1;
    hv_frame_set_diag(&diag);
    n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 32);
    hv_render(&w, full, HV_SCREEN_W, 12);
    expect(n > 0, "diag dirties the status strip");
    expect_match(full, inc, "diag counters");
    diag.seed_match = 0;
    hv_frame_set_diag(&diag);
    n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 32);
    hv_render(&w, full, HV_SCREEN_W, 12);
    expect_match(full, inc, "seed mismatch mark");
    hv_frame_set_diag(0);

    hv_world_center_tile(&w, HV_LAKE_X, HV_LAKE_Y);
    n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 32);
    hv_render(&w, full, HV_SCREEN_W, 12);
    expect_match(full, inc, "lake scroll");
    water_max = 0;
    for (i = 0; i < 16; i++) {
        int va;
        hv_world_tick(&w);
        hv_world_tick(&w);
        n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 32);
        hv_render(&w, full, HV_SCREEN_W, 12);
        snprintf(g_detail, sizeof g_detail, "lake frame %d", i);
        expect_match(full, inc, g_detail);
        expect(n <= 32, "lake frame rect cap");
        va = band_area(rx, ry, rw, rh, n, hv_ui.view_x, hv_ui.view_y,
                       hv_ui.view_w, hv_ui.view_h);
        if (va > water_max) water_max = va;
    }
    snprintf(g_detail, sizeof g_detail, "lake view dirty max %d of %ld",
             water_max, view_px);
    printf("budget %s\n", g_detail);
    expect(water_max < 100000, g_detail);

    free(full);
    free(inc);
    hv_frame_reset();
    hv_frame_set_diag(0);
}

/* The budget loop stops while the squad is still leaving the base.
   The slow second is later, when the nine boxes overlap on the road. */
static void test_march_bunch(void)
{
    HVWorld w;
    uint8_t *full, *inc;
    int rx[32], ry[32], rw[32], rh[32];
    int i, n, frames = 0, moving = 0;
    int view_sum = 0, view_max = 0;
    long view_px;
    size_t bytes = (size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H_FULL;

    hv_ui_init(640, 460);
    hv_frame_reset();
    full = (uint8_t *)malloc(bytes);
    inc = (uint8_t *)malloc(bytes);
    expect(full && inc, "march framebuffers");
    if (!full || !inc) {
        free(full);
        free(inc);
        return;
    }
    memset(full, 0xA5, bytes);
    memset(inc, 0xA5, bytes);
    hv_world_init(&w);
    hv_world_key(&w, HV_KEY_ALL);
    hv_world_key(&w, HV_KEY_GO);
    n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 32);
    hv_render(&w, full, HV_SCREEN_W, 12);
    expect_match(full, inc, "march opening");
    for (i = 0; i < 90; i++) hv_world_tick(&w);
    for (i = 0; i < 40; i++) {
        int va, k;
        hv_world_tick(&w);
        hv_world_tick(&w);
        n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 32);
        hv_render(&w, full, HV_SCREEN_W, 12);
        snprintf(g_detail, sizeof g_detail, "bunch frame %d tick %d", i, w.tick);
        expect(n > 0 && n <= 32, g_detail);
        expect_match(full, inc, g_detail);
        va = band_area(rx, ry, rw, rh, n, hv_ui.view_x, hv_ui.view_y,
                       hv_ui.view_w, hv_ui.view_h);
        view_sum += va;
        if (va > view_max) view_max = va;
        frames++;
        for (k = 0; k < w.actor_count; k++) {
            if (w.actors[k].owner == HV_OWNER_YI && w.actors[k].kind == HV_KIND_UNIT &&
                w.actors[k].type != HV_TYPE_HAULER && w.actors[k].order == HV_ORDER_MOVE)
                moving++;
        }
    }
    view_px = (long)hv_ui.view_w * (long)hv_ui.view_h;
    snprintf(g_detail, sizeof g_detail,
             "bunch mean view %d max %d moving-samples %d of %ld",
             frames ? view_sum / frames : -1, view_max, moving, view_px);
    printf("budget %s\n", g_detail);
    expect(frames == 40, "forty bunch frames");
    expect(moving > 0, "squad still moving in the bunch window");
    expect(view_sum / frames < 20000, g_detail);
    expect(view_max < 40000, g_detail);
    free(full);
    free(inc);
    hv_frame_reset();
}

static int count_type(const HVWorld *w, int type)
{
    int i, n = 0;
    for (i = 0; i < w->actor_count; i++) {
        if (w->actors[i].kind == HV_KIND_UNIT && w->actors[i].type == type &&
            w->actors[i].owner == HV_OWNER_YI)
            n++;
    }
    return n;
}

static int in_view_px(const HVWorld *w, const HVActor *a)
{
    int sx = hv_ui.view_x + (int)(a->px >> 16) - w->cam_x;
    int sy = hv_ui.view_y + (int)(a->py >> 16) - w->cam_y;
    return sx >= hv_ui.view_x && sy >= hv_ui.view_y &&
           sx < hv_ui.view_x + hv_ui.view_w && sy < hv_ui.view_y + hv_ui.view_h;
}

/* I and V must queue on the closed tabs and the new units must come
   out of the starting factory inside the opening view. */
static void test_queue_visible(void)
{
    HVWorld w;
    uint8_t *full, *inc;
    int x, y, rw, rh, i, n, tick;
    int rifles, mbts, sx, sy;
    int rx[32], ry[32], rww[32], rhh[32];
    const HVActor *spawned;
    size_t bytes = (size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H_FULL;

    hv_ui_init(640, 460);
    hv_frame_reset();
    hv_world_init(&w);
    expect(w.tab == HV_TAB_BLDG, "production keys leave the building tab selected");
    rifles = count_type(&w, HV_TYPE_RIFLE);
    mbts = count_type(&w, HV_TYPE_MBT);

    full = (uint8_t *)malloc(bytes);
    inc = (uint8_t *)malloc(bytes);
    expect(full && inc, "queue framebuffers");
    if (!full || !inc) {
        free(full);
        free(inc);
        return;
    }
    memset(full, 0, bytes);
    hv_render(&w, full, HV_SCREEN_W, 12);
    hv_ui_tab_rect(HV_TAB_INF, &x, &y, &rw, &rh);
    expect(full[(y + 3) * HV_SCREEN_W + (x + rw - 12)] != 106,
           "infantry tab starts without a badge");
    hv_ui_tab_rect(HV_TAB_VEH, &x, &y, &rw, &rh);
    expect(full[(y + 3) * HV_SCREEN_W + (x + rw - 12)] != 106,
           "vehicle tab starts without a badge");

    hv_world_key(&w, HV_KEY_QUEUE_INF);
    hv_world_key(&w, HV_KEY_QUEUE_VEH);
    expect(w.tab == HV_TAB_BLDG, "I and V keep the building list up");
    expect(w.queue[HV_TAB_INF].n == 1 && w.queue[HV_TAB_INF].type[0] == HV_TYPE_RIFLE,
           "I queues a rifle while the building tab is open");
    expect(w.queue[HV_TAB_VEH].n == 1 && w.queue[HV_TAB_VEH].type[0] == HV_TYPE_MBT,
           "V queues an MBT while the building tab is open");

    hv_frame_reset();
    memset(full, 0, bytes);
    memset(inc, 0, bytes);
    n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rww, rhh, 32);
    hv_render(&w, full, HV_SCREEN_W, 12);
    expect(n > 0, "queuing dirties the frame");
    expect_match(full, inc, "queue badges match a full paint");
    hv_ui_tab_rect(HV_TAB_INF, &x, &y, &rw, &rh);
    expect(full[(y + 3) * HV_SCREEN_W + (x + rw - 12)] == 106,
           "infantry tab shows a queue count");
    {
        int digit = 0, dy, dx;
        for (dy = 0; dy < 9 && !digit; dy++) {
            for (dx = 0; dx < 8; dx++) {
                if (full[(y + 3 + dy) * HV_SCREEN_W + (x + rw - 12 + dx)] == 255)
                    digit = 1;
            }
        }
        expect(digit, "infantry badge draws a digit");
    }
    hv_ui_tab_rect(HV_TAB_VEH, &x, &y, &rw, &rh);
    expect(full[(y + 3) * HV_SCREEN_W + (x + rw - 12)] == 106,
           "vehicle tab shows a queue count");

    for (tick = 0; tick < 45; tick++) {
        hv_world_tick(&w);
        n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rww, rhh, 32);
        hv_render(&w, full, HV_SCREEN_W, 12);
        snprintf(g_detail, sizeof g_detail, "queue frame %d rects %d", tick, n);
        expect(n > 0 && n <= 32, g_detail);
        snprintf(g_detail, sizeof g_detail, "queue frame %d", tick);
        expect_match(full, inc, g_detail);
        if (tick == 9) {
            hv_ui_tab_rect(HV_TAB_INF, &x, &y, &rw, &rh);
            expect(full[(y + 3) * HV_SCREEN_W + (x + rw - 12)] == 106,
                   "infantry badge stays up while the rifle builds");
            expect(full[(y + rh - 3) * HV_SCREEN_W + (x + 2)] == 60,
                   "infantry tab shows build progress");
            hv_ui_tab_rect(HV_TAB_VEH, &x, &y, &rw, &rh);
            expect(full[(y + rh - 3) * HV_SCREEN_W + (x + 2)] == 60,
                   "vehicle tab shows build progress beside the building list");
        }
    }
    expect(count_type(&w, HV_TYPE_RIFLE) == rifles + 1, "rifle leaves the factory");
    spawned = 0;
    for (i = 0; i < w.actor_count; i++) {
        if (w.actors[i].type == HV_TYPE_RIFLE && w.actors[i].owner == HV_OWNER_YI)
            spawned = &w.actors[i];
    }
    expect(spawned != 0 && in_view_px(&w, spawned), "new rifle is inside the opening view");
    if (spawned) {
        const HVActor *fac = 0;
        int ramp_n = 0;
        int fx, fy;
        sx = hv_ui.view_x + (int)(spawned->px >> 16) - w.cam_x;
        sy = hv_ui.view_y + (int)(spawned->py >> 16) - w.cam_y;
        snprintf(g_detail, sizeof g_detail, "rifle screen %d,%d tile %d,%d",
                 sx, sy, spawned->tile_x, spawned->tile_y);
        expect(sx > hv_ui.view_x + 8 && sy > hv_ui.view_y + 8, g_detail);
        for (i = 0; i < w.actor_count; i++) {
            if (w.actors[i].type == HV_TYPE_FACTORY && w.actors[i].owner == HV_OWNER_YI)
                fac = &w.actors[i];
        }
        expect(fac != 0, "factory still stands");
        if (fac) {
            int foot_bottom = hv_ui.view_y + (int)(fac->py >> 16) +
                              ((int)fac->foot_h * HV_TILE) / 2 - w.cam_y;
            expect(spawned->tile_y >= fac->tile_y + fac->foot_h,
                   "rifle spawns south of the factory");
            snprintf(g_detail, sizeof g_detail,
                     "rifle centre %d factory foot bottom %d", sy, foot_bottom);
            expect(sy + 4 >= foot_bottom, g_detail);
        }
        for (fy = sy - 10; fy < sy + 10; fy++) {
            if (fy < 0 || fy >= HV_SCREEN_H_FULL) continue;
            for (fx = sx - 10; fx < sx + 10; fx++) {
                unsigned p;
                if (fx < 0 || fx >= HV_SCREEN_W) continue;
                p = full[fy * HV_SCREEN_W + fx];
                if (p >= 80 && p <= 95) ramp_n++;
            }
        }
        snprintf(g_detail, sizeof g_detail, "rifle faction pixels %d", ramp_n);
        expect(ramp_n >= 12, g_detail);
    }

    for (; tick < 340; tick++) hv_world_tick(&w);
    expect(count_type(&w, HV_TYPE_MBT) == mbts + 1, "MBT leaves the factory");
    spawned = 0;
    for (i = w.actor_count - 1; i >= 0; i--) {
        if (w.actors[i].type == HV_TYPE_MBT && w.actors[i].owner == HV_OWNER_YI) {
            spawned = &w.actors[i];
            break;
        }
    }
    expect(spawned != 0 && in_view_px(&w, spawned), "new MBT is inside the opening view");
    hv_frame_reset();
    n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rww, rhh, 32);
    hv_render(&w, full, HV_SCREEN_W, 12);
    expect(n > 0, "MBT spawn frame draws");
    expect_match(full, inc, "MBT spawn matches a full paint");

    free(full);
    free(inc);
    hv_frame_reset();
}

/* Run-length copies must match a masked full paint when the destination
   is odd and when the view edge cuts through a solid run. */
static void test_clipped_blit(void)
{
    HVWorld w;
    uint8_t *full, *inc;
    int rx[32], ry[32], rw[32], rh[32];
    int i, n;
    size_t bytes = (size_t)HV_SCREEN_W * (size_t)HV_SCREEN_H_FULL;

    hv_ui_init(640, 460);
    hv_frame_reset();
    full = (uint8_t *)malloc(bytes);
    inc = (uint8_t *)malloc(bytes);
    expect(full && inc, "clip framebuffers");
    if (!full || !inc) {
        free(full);
        free(inc);
        return;
    }
    memset(full, 0xA5, bytes);
    memset(inc, 0xA5, bytes);
    hv_world_init(&w);
    n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 32);
    hv_render(&w, full, HV_SCREEN_W, 12);
    expect(n > 0, "clip opening frame draws");
    expect_match(full, inc, "clip opening frame");

    for (i = 0; i < w.actor_count; i++) {
        w.actors[i].px += 1 << 16;
        w.actors[i].py += 1 << 16;
    }
    n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 32);
    hv_render(&w, full, HV_SCREEN_W, 12);
    expect(n > 0 && n <= 32, "odd step stays in the rect cap");
    expect_match(full, inc, "odd one-pixel step");

    w.actors[0].px = (w.cam_x + 3) << 16;
    w.actors[0].py = (w.cam_y + 2) << 16;
    n = hv_frame(inc, HV_SCREEN_W, &w, 12, rx, ry, rw, rh, 32);
    hv_render(&w, full, HV_SCREEN_W, 12);
    expect(n > 0 && n <= 32, "edge cut stays in the rect cap");
    expect_match(full, inc, "sprite cut by the view edge");

    free(full);
    free(inc);
    hv_frame_reset();
}

int main(void)
{
    hv_ui_init(640, 800);
    test_map();
    test_path();
    test_remap();
    test_world();
    test_move_all();
    test_economy();
    test_layout();
    test_render();
    test_frame();
    test_keys();
    test_iron();
    test_frame_budget();
    test_march_bunch();
    test_queue_visible();
    test_clipped_blit();
    if (g_fail) {
        fprintf(stderr, "%d failed, %d passed\n", g_fail, g_pass);
        return 1;
    }
    printf("%d passed\n", g_pass);
    return 0;
}
