/* OpenHV Classic — GPLv3. Skirmish world, orders, and input. */
#include "hv_world.h"
#include "hv_map.h"
#include "hv_path.h"

#include <string.h>

static int32_t hv_hyp(int32_t adx, int32_t ady)
{
    int64_t v, x;
    int i;
    if (adx < 0) adx = -adx;
    if (ady < 0) ady = -ady;
    if (adx == 0) return ady;
    if (ady == 0) return adx;
    v = (int64_t)adx * (int64_t)adx + (int64_t)ady * (int64_t)ady;
    x = 1;
    {
        int64_t s = v;
        while (s > 1) {
            s >>= 2;
            x <<= 1;
        }
    }
    for (i = 0; i < 12; i++) {
        if (x < 1) x = 1;
        x = (x + v / x) >> 1;
    }
    if (x < 1) x = 1;
    return (int32_t)x;
}

static int facing_from_delta(int dx, int dy)
{
    int ax = dx < 0 ? -dx : dx;
    int ay = dy < 0 ? -dy : dy;
    if (ax < 2 && ay < 2) return -1;
    if (ay * 2 < ax) return dx >= 0 ? HV_FACE_E : HV_FACE_W;
    if (ax * 2 < ay) return dy >= 0 ? HV_FACE_S : HV_FACE_N;
    if (dx >= 0 && dy < 0) return HV_FACE_NE;
    if (dx < 0 && dy < 0) return HV_FACE_NW;
    if (dx < 0) return HV_FACE_SW;
    return HV_FACE_SE;
}

static int turn_step(int facing, int desired)
{
    int d = (desired - facing) & 7;
    if (d == 0) return facing & 7;
    if (d <= 4) return (facing + 1) & 7;
    return (facing + 7) & 7;
}

static void clamp_cam(HVWorld *w)
{
    int maxx = HV_WORLD_W - HV_VIEW_W;
    int maxy = HV_WORLD_H - HV_VIEW_H;
    if (maxx < 0) maxx = 0;
    if (maxy < 0) maxy = 0;
    if (w->cam_x < 0) w->cam_x = 0;
    if (w->cam_y < 0) w->cam_y = 0;
    if (w->cam_x > maxx) w->cam_x = maxx;
    if (w->cam_y > maxy) w->cam_y = maxy;
}

void hv_world_center_tile(HVWorld *w, int tx, int ty)
{
    w->cam_x = tx * HV_TILE + HV_TILE / 2 - HV_VIEW_W / 2;
    w->cam_y = ty * HV_TILE + HV_TILE / 2 - HV_VIEW_H / 2;
    clamp_cam(w);
}

static void center_actor(HVWorld *w, const HVActor *a)
{
    w->cam_x = (int)(a->px >> 16) - HV_VIEW_W / 2;
    w->cam_y = (int)(a->py >> 16) - HV_VIEW_H / 2;
    clamp_cam(w);
}

static int tile_of(int32_t p)
{
    int t = (int)(p >> 16) / HV_TILE;
    if (t < 0) return 0;
    if (t >= HV_MAP_W) return HV_MAP_W - 1;
    return t;
}

static int find_passable(const HVMap *m, int tx, int ty, int *ox, int *oy)
{
    int r, dx, dy;
    if (hv_map_passable(m, tx, ty)) {
        *ox = tx;
        *oy = ty;
        return 1;
    }
    for (r = 1; r <= 4; r++) {
        for (dy = -r; dy <= r; dy++) {
            for (dx = -r; dx <= r; dx++) {
                if (dx > -r && dx < r && dy > -r && dy < r) continue;
                if (hv_map_passable(m, tx + dx, ty + dy)) {
                    *ox = tx + dx;
                    *oy = ty + dy;
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void issue_move(HVWorld *w, HVActor *a, int tx, int ty)
{
    int cx, cy, gx, gy, reached = 0;
    if (!a || a->kind != HV_KIND_UNIT) return;
    cx = tile_of(a->px);
    cy = tile_of(a->py);
    if (!find_passable(&w->map, tx, ty, &gx, &gy)) {
        a->order = HV_ORDER_IDLE;
        return;
    }
    a->dest_x = (int16_t)gx;
    a->dest_y = (int16_t)gy;
    a->repaths = 0;
    a->path_i = 0;
    a->path_len = (int16_t)hv_astar(w->map.block, HV_MAP_W, HV_MAP_H,
                                   cx, cy, gx, gy,
                                   a->path_x, a->path_y, HV_MAX_PATH,
                                   HV_ASTAR_BUDGET, &reached);
    (void)reached;
    a->order = a->path_len > 0 ? (uint8_t)HV_ORDER_MOVE : (uint8_t)HV_ORDER_IDLE;
}

static void try_repath(HVWorld *w, HVActor *a)
{
    int cx = tile_of(a->px);
    int cy = tile_of(a->py);
    int reached = 0;
    if (cx == a->dest_x && cy == a->dest_y) {
        a->order = HV_ORDER_IDLE;
        return;
    }
    if (a->repaths >= 4) {
        a->order = HV_ORDER_IDLE;
        return;
    }
    a->repaths++;
    a->path_i = 0;
    a->path_len = (int16_t)hv_astar(w->map.block, HV_MAP_W, HV_MAP_H,
                                   cx, cy, a->dest_x, a->dest_y,
                                   a->path_x, a->path_y, HV_MAX_PATH,
                                   HV_ASTAR_BUDGET, &reached);
    (void)reached;
    if (a->path_len <= 0) a->order = HV_ORDER_IDLE;
}

static void tick_actor(HVWorld *w, HVActor *a)
{
    int32_t tx, ty, dx, dy, adx, ady, dist, step;
    int desired;
    if (a->kind != HV_KIND_UNIT || a->order != HV_ORDER_MOVE) return;
    if (a->path_i >= a->path_len) {
        try_repath(w, a);
        if (a->order != HV_ORDER_MOVE) return;
    }
    tx = ((int32_t)a->path_x[a->path_i] * HV_TILE + HV_TILE / 2) << 16;
    ty = ((int32_t)a->path_y[a->path_i] * HV_TILE + HV_TILE / 2) << 16;
    dx = tx - a->px;
    dy = ty - a->py;
    adx = dx < 0 ? -dx : dx;
    ady = dy < 0 ? -dy : dy;
    desired = facing_from_delta((int)(dx >> 16), (int)(dy >> 16));
    if (desired >= 0) a->facing = (uint8_t)turn_step(a->facing, desired);
    step = HV_SPEED;
    if (adx <= step && ady <= step) {
        a->px = tx;
        a->py = ty;
        a->path_i++;
        if (a->path_i >= a->path_len) try_repath(w, a);
        return;
    }
    dist = hv_hyp(adx, ady);
    if (dist < 1) dist = 1;
    a->px += (int32_t)(((int64_t)dx * step) / dist);
    a->py += (int32_t)(((int64_t)dy * step) / dist);
}

void hv_world_tick(HVWorld *w)
{
    int i;
    w->tick++;
    for (i = 0; i < w->actor_count; i++)
        tick_actor(w, &w->actors[i]);
}

static HVActor *spawn(HVWorld *w, int kind, int type, int owner,
                      int tx, int ty, int fw, int fh, int hp, int facing)
{
    HVActor *a;
    if (w->actor_count >= HV_MAX_ACTORS) return 0;
    a = &w->actors[w->actor_count++];
    memset(a, 0, sizeof *a);
    a->kind = (uint8_t)kind;
    a->type = (uint8_t)type;
    a->owner = (uint8_t)owner;
    a->facing = (uint8_t)(facing & 7);
    a->foot_w = (uint8_t)fw;
    a->foot_h = (uint8_t)fh;
    a->tile_x = (int16_t)tx;
    a->tile_y = (int16_t)ty;
    a->hp = a->hp_max = (int16_t)hp;
    a->px = ((int32_t)tx * HV_TILE + (fw * HV_TILE) / 2) << 16;
    a->py = ((int32_t)ty * HV_TILE + (fh * HV_TILE) / 2) << 16;
    a->dest_x = (int16_t)tx;
    a->dest_y = (int16_t)ty;
    if (kind == HV_KIND_BLDG)
        hv_map_block_rect(&w->map, tx, ty, fw, fh);
    return a;
}

static int any_selected(const HVWorld *w)
{
    int i;
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        if (a->kind == HV_KIND_UNIT && a->owner == HV_OWNER_YI && a->selected)
            return 1;
    }
    return 0;
}

static void select_all_player(HVWorld *w)
{
    int i;
    for (i = 0; i < w->actor_count; i++) {
        HVActor *a = &w->actors[i];
        a->selected = (a->kind == HV_KIND_UNIT && a->owner == HV_OWNER_YI) ? 1 : 0;
    }
}

static void order_selected(HVWorld *w, int tx, int ty)
{
    static const int off[8][2] = {
        {0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}
    };
    int i, n = 0;
    for (i = 0; i < w->actor_count; i++) {
        HVActor *a = &w->actors[i];
        int gx, gy;
        if (a->kind != HV_KIND_UNIT || a->owner != HV_OWNER_YI || !a->selected)
            continue;
        gx = tx + off[n & 7][0];
        gy = ty + off[n & 7][1];
        n++;
        if (!hv_map_passable(&w->map, gx, gy)) {
            gx = tx;
            gy = ty;
        }
        issue_move(w, a, gx, gy);
    }
}

static void select_next(HVWorld *w)
{
    int i, cur = -1, next = -1, first = -1;
    for (i = 0; i < w->actor_count; i++) {
        HVActor *a = &w->actors[i];
        if (a->kind != HV_KIND_UNIT || a->owner != HV_OWNER_YI) continue;
        if (first < 0) first = i;
        if (a->selected && cur < 0) cur = i;
        else if (cur >= 0 && next < 0) next = i;
    }
    if (first < 0) return;
    if (next < 0) next = first;
    for (i = 0; i < w->actor_count; i++) w->actors[i].selected = 0;
    w->actors[next].selected = 1;
    center_actor(w, &w->actors[next]);
}

void hv_world_key(HVWorld *w, int key)
{
    switch (key) {
    case HV_KEY_LEFT: w->cam_x -= HV_SCROLL; break;
    case HV_KEY_RIGHT: w->cam_x += HV_SCROLL; break;
    case HV_KEY_UP: w->cam_y -= HV_SCROLL; break;
    case HV_KEY_DOWN: w->cam_y += HV_SCROLL; break;
    case HV_KEY_ALL: select_all_player(w); break;
    case HV_KEY_NEXT: select_next(w); break;
    case HV_KEY_GO:
        if (!any_selected(w)) select_all_player(w);
        order_selected(w, HV_CROSS_X, HV_CROSS_Y);
        break;
    case HV_KEY_BASE:
        if (w->base_actor >= 0 && w->base_actor < w->actor_count)
            center_actor(w, &w->actors[w->base_actor]);
        break;
    case HV_KEY_ENEMY:
        if (w->enemy_actor >= 0 && w->enemy_actor < w->actor_count)
            center_actor(w, &w->actors[w->enemy_actor]);
        break;
    case HV_KEY_QUIT:
        w->quit = 1;
        break;
    default:
        break;
    }
    clamp_cam(w);
}

static int in_view(int x, int y)
{
    return x >= HV_VIEW_X && y >= HV_VIEW_Y &&
           x < HV_VIEW_X + HV_VIEW_W && y < HV_VIEW_Y + HV_VIEW_H;
}

static int in_mini(int x, int y)
{
    return x >= HV_MINI_X && y >= HV_MINI_Y &&
           x < HV_MINI_X + HV_MINI_SIZE && y < HV_MINI_Y + HV_MINI_SIZE;
}

static int hit_unit(const HVWorld *w, int x, int y)
{
    int i;
    for (i = w->actor_count - 1; i >= 0; i--) {
        const HVActor *a = &w->actors[i];
        int sx, sy, dx, dy;
        if (a->kind != HV_KIND_UNIT || a->owner != HV_OWNER_YI) continue;
        sx = HV_VIEW_X + (int)(a->px >> 16) - w->cam_x;
        sy = HV_VIEW_Y + (int)(a->py >> 16) - w->cam_y;
        dx = x - sx;
        dy = y - sy;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (dx <= 18 && dy <= 16) return i;
    }
    return -1;
}

static void click_view(HVWorld *w, int x, int y, int shift)
{
    int hit = hit_unit(w, x, y);
    int i;
    if (hit >= 0) {
        if (shift) {
            w->actors[hit].selected = w->actors[hit].selected ? 0 : 1;
        } else {
            for (i = 0; i < w->actor_count; i++) w->actors[i].selected = 0;
            w->actors[hit].selected = 1;
        }
        return;
    }
    if (!any_selected(w)) return;
    {
        int wx = w->cam_x + (x - HV_VIEW_X);
        int wy = w->cam_y + (y - HV_VIEW_Y);
        if (wx < 0 || wy < 0) return;
        order_selected(w, wx / HV_TILE, wy / HV_TILE);
    }
}

static void apply_marquee(HVWorld *w, int shift)
{
    int x0 = w->drag_x0, y0 = w->drag_y0, x1 = w->drag_x1, y1 = w->drag_y1;
    int i, t;
    if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
    for (i = 0; i < w->actor_count; i++) {
        HVActor *a = &w->actors[i];
        int sx, sy, inside;
        if (a->kind != HV_KIND_UNIT || a->owner != HV_OWNER_YI) {
            if (!shift) a->selected = 0;
            continue;
        }
        sx = HV_VIEW_X + (int)(a->px >> 16) - w->cam_x;
        sy = HV_VIEW_Y + (int)(a->py >> 16) - w->cam_y;
        inside = sx >= x0 && sx <= x1 && sy >= y0 && sy <= y1;
        if (shift) a->selected = (a->sel_latch || inside) ? 1 : 0;
        else a->selected = inside ? 1 : 0;
    }
}

void hv_world_mouse_down(HVWorld *w, int x, int y, int shift)
{
    int i;
    (void)shift;
    if (in_mini(x, y)) {
        w->drag = HV_DRAG_MINI;
        hv_world_mouse_move(w, x, y);
        return;
    }
    if (!in_view(x, y)) return;
    w->drag = HV_DRAG_VIEW;
    w->drag_x0 = w->drag_x1 = x;
    w->drag_y0 = w->drag_y1 = y;
    w->marquee = 0;
    for (i = 0; i < w->actor_count; i++)
        w->actors[i].sel_latch = w->actors[i].selected;
}

void hv_world_mouse_move(HVWorld *w, int x, int y)
{
    if (w->drag == HV_DRAG_MINI) {
        int tx = (x - HV_MINI_X) / HV_MINI_SCALE;
        int ty = (y - HV_MINI_Y) / HV_MINI_SCALE;
        if (tx < 0) tx = 0;
        if (ty < 0) ty = 0;
        if (tx >= HV_MAP_W) tx = HV_MAP_W - 1;
        if (ty >= HV_MAP_H) ty = HV_MAP_H - 1;
        hv_world_center_tile(w, tx, ty);
        return;
    }
    if (w->drag != HV_DRAG_VIEW) return;
    w->drag_x1 = x;
    w->drag_y1 = y;
    {
        int dx = x - w->drag_x0;
        int dy = y - w->drag_y0;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (dx > 4 || dy > 4) w->marquee = 1;
    }
}

void hv_world_mouse_up(HVWorld *w, int x, int y, int shift)
{
    if (w->drag == HV_DRAG_VIEW) {
        w->drag_x1 = x;
        w->drag_y1 = y;
        if (w->marquee) apply_marquee(w, shift);
        else click_view(w, w->drag_x0, w->drag_y0, shift);
    }
    w->drag = HV_DRAG_NONE;
    w->marquee = 0;
}

int hv_world_selected_count(const HVWorld *w)
{
    int i, n = 0;
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        if (a->kind == HV_KIND_UNIT && a->owner == HV_OWNER_YI && a->selected)
            n++;
    }
    return n;
}

int hv_world_player_units(const HVWorld *w)
{
    int i, n = 0;
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        if (a->kind == HV_KIND_UNIT && a->owner == HV_OWNER_YI) n++;
    }
    return n;
}

void hv_world_init(HVWorld *w)
{
    int i, picked;
    memset(w, 0, sizeof *w);
    hv_map_init(&w->map);
    w->credits = 7500;
    w->power_out = 100;
    w->power_use = 40;
    w->base_actor = -1;
    w->enemy_actor = -1;

    spawn(w, HV_KIND_BLDG, HV_TYPE_BASE, HV_OWNER_YI, HV_BASE_TX, HV_BASE_TY, 3, 3, 800, 0);
    w->base_actor = w->actor_count - 1;
    spawn(w, HV_KIND_BLDG, HV_TYPE_GEN, HV_OWNER_YI, 17, 30, 2, 3, 400, 0);
    spawn(w, HV_KIND_BLDG, HV_TYPE_FACTORY, HV_OWNER_YI, 14, 33, 2, 2, 500, 0);
    spawn(w, HV_KIND_BLDG, HV_TYPE_MINER, HV_OWNER_YI, 11, 31, 2, 3, 350, 0);

    spawn(w, HV_KIND_BLDG, HV_TYPE_BASE, HV_OWNER_SC, HV_ENEMY_TX, HV_ENEMY_TY, 3, 3, 800, 0);
    w->enemy_actor = w->actor_count - 1;
    spawn(w, HV_KIND_BLDG, HV_TYPE_GEN, HV_OWNER_SC, 36, 8, 2, 3, 400, 0);
    spawn(w, HV_KIND_BLDG, HV_TYPE_FACTORY, HV_OWNER_SC, 33, 11, 2, 2, 500, 0);
    spawn(w, HV_KIND_BLDG, HV_TYPE_MINER, HV_OWNER_SC, 38, 14, 2, 3, 350, 0);

    /* Yuruki squad. The first two MBTs start selected. */
    spawn(w, HV_KIND_UNIT, HV_TYPE_MBT, HV_OWNER_YI, 19, 31, 1, 1, 320, HV_FACE_N);
    spawn(w, HV_KIND_UNIT, HV_TYPE_MBT, HV_OWNER_YI, 20, 31, 1, 1, 320, HV_FACE_N);
    spawn(w, HV_KIND_UNIT, HV_TYPE_MBT, HV_OWNER_YI, 21, 31, 1, 1, 320, HV_FACE_NE);
    spawn(w, HV_KIND_UNIT, HV_TYPE_BUGGY, HV_OWNER_YI, 19, 33, 1, 1, 140, HV_FACE_E);
    spawn(w, HV_KIND_UNIT, HV_TYPE_BUGGY, HV_OWNER_YI, 20, 34, 1, 1, 140, HV_FACE_S);
    spawn(w, HV_KIND_UNIT, HV_TYPE_AATANK, HV_OWNER_YI, 22, 31, 1, 1, 200, HV_FACE_W);
    spawn(w, HV_KIND_UNIT, HV_TYPE_AATANK, HV_OWNER_YI, 22, 33, 1, 1, 200, HV_FACE_SE);
    spawn(w, HV_KIND_UNIT, HV_TYPE_RIFLE, HV_OWNER_YI, 18, 34, 1, 1, 80, HV_FACE_N);
    spawn(w, HV_KIND_UNIT, HV_TYPE_RIFLE, HV_OWNER_YI, 21, 34, 1, 1, 80, HV_FACE_E);

    /* Synapol outpost patrol. */
    spawn(w, HV_KIND_UNIT, HV_TYPE_MBT, HV_OWNER_SC, 30, 12, 1, 1, 320, HV_FACE_S);
    spawn(w, HV_KIND_UNIT, HV_TYPE_MBT, HV_OWNER_SC, 31, 14, 1, 1, 320, HV_FACE_SW);
    spawn(w, HV_KIND_UNIT, HV_TYPE_BUGGY, HV_OWNER_SC, 28, 16, 1, 1, 140, HV_FACE_S);
    spawn(w, HV_KIND_UNIT, HV_TYPE_AATANK, HV_OWNER_SC, 36, 16, 1, 1, 200, HV_FACE_W);
    spawn(w, HV_KIND_UNIT, HV_TYPE_RIFLE, HV_OWNER_SC, 32, 18, 1, 1, 80, HV_FACE_W);

    picked = 0;
    for (i = 0; i < w->actor_count && picked < 2; i++) {
        if (w->actors[i].kind == HV_KIND_UNIT &&
            w->actors[i].owner == HV_OWNER_YI &&
            w->actors[i].type == HV_TYPE_MBT) {
            w->actors[i].selected = 1;
            picked++;
        }
    }
    if (w->base_actor >= 0)
        center_actor(w, &w->actors[w->base_actor]);

    /* Two enemy tanks already have a patrol order so the outpost is alive. */
    for (i = 0; i < w->actor_count; i++) {
        HVActor *a = &w->actors[i];
        if (a->owner == HV_OWNER_SC && a->type == HV_TYPE_MBT) {
            issue_move(w, a, a->tile_x - 4, a->tile_y + 4);
        }
    }
}
