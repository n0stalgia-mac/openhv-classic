/* OpenHV Classic — GPLv3. Skirmish world, orders, economy, and input.
   Movement uses 32-bit fixed point. The 68k libgcc 64-bit divide is
   correct but far too slow to run once per unit per tick, and a key
   handler that pathfinds nine squads must return before the next
   frame. Steps are a scaled 32x32 multiply-divide. */
#include "hv_world.h"
#include "hv_map.h"
#include "hv_path.h"

#include <string.h>

HVUI hv_ui = {
    640, 480, 20,
    0, 20, 480, 440,
    480, 20, 160, 440,
    488, 30, 3, 144,
    392, 16,
    0
};

typedef struct HVProd {
    uint8_t type;
    uint8_t tab;
    uint8_t kind;
    uint8_t foot_w, foot_h;
    int16_t cost;
    int16_t time; /* ticks at full power, 30 Hz. cost/5. */
    int16_t power; /* positive produces, negative consumes */
    const char *label;
} HVProd;

/* Costs match upstream OpenHV Valued.Cost. Build duration is cost/5
   ticks (OpenRA derives time from cost; this stays visible at 30 Hz).
   Power matches buildings.yaml: generator +120, factory -120,
   base +120, turret -20. */
static const HVProd k_prod[] = {
    { HV_TYPE_GEN, HV_TAB_BLDG, HV_KIND_BLDG, 2, 2, 300, 60, 120, "GEN 300" },
    { HV_TYPE_FACTORY, HV_TAB_BLDG, HV_KIND_BLDG, 2, 2, 1000, 200, -120, "FACT 1000" },
    { HV_TYPE_TURRET, HV_TAB_DEF, HV_KIND_BLDG, 1, 1, 1000, 200, -20, "GUN 1000" },
    { HV_TYPE_MBT, HV_TAB_VEH, HV_KIND_UNIT, 1, 1, 1700, 340, 0, "MBT 1700" },
    { HV_TYPE_BUGGY, HV_TAB_VEH, HV_KIND_UNIT, 1, 1, 800, 160, 0, "BUGGY 800" },
    { HV_TYPE_AATANK, HV_TAB_VEH, HV_KIND_UNIT, 1, 1, 1000, 200, 0, "AA 1000" },
    { HV_TYPE_RIFLE, HV_TAB_INF, HV_KIND_UNIT, 1, 1, 200, 40, 0, "RIFLE 200" }
};

static const HVProd *prod_of(int type)
{
    int i;
    for (i = 0; i < (int)(sizeof k_prod / sizeof k_prod[0]); i++) {
        if (k_prod[i].type == type) return &k_prod[i];
    }
    return 0;
}

void hv_ui_init(int visible_w, int visible_h)
{
    int body;
    (void)visible_w;
    hv_ui.frame_w = HV_SCREEN_W;
    hv_ui.status_h = HV_STATUS_H;
    hv_ui.view_x = 0;
    hv_ui.view_y = HV_STATUS_H;
    hv_ui.view_w = HV_VIEW_W;
    hv_ui.side_x = HV_SIDE_X;
    hv_ui.side_y = HV_STATUS_H;
    hv_ui.side_w = HV_SIDE_W;
    hv_ui.mini_scale = HV_MINI_SCALE;
    hv_ui.mini_size = HV_MINI_SIZE;
    hv_ui.mini_x = HV_SIDE_X + 8;
    hv_ui.tab_h = 16;
    if (visible_h >= HV_SCREEN_H_FULL) {
        hv_ui.short_screen = 0;
        hv_ui.frame_h = HV_SCREEN_H_FULL;
        hv_ui.view_h = HV_VIEW_H_FULL;
        hv_ui.side_h = HV_VIEW_H_FULL;
        hv_ui.mini_y = 30;
        hv_ui.tab_y = 392;
        return;
    }
    /* A 640x480 desktop shows 460 rows under a 20 px menu bar.
       Status (20) + the full 440-row view is exactly 460, so the
       tactical map keeps its size and the window is that tall —
       the old 480-row window was what the menu bar clipped.
       Tabs anchor to the bottom of the sidebar with a 4 px margin. */
    hv_ui.short_screen = 1;
    if (visible_h < 360) visible_h = 360;
    if (visible_h > HV_SCREEN_H_FULL - 1) visible_h = HV_SCREEN_H_FULL - 1;
    hv_ui.frame_h = visible_h;
    body = visible_h - HV_STATUS_H;
    if (body < 300) body = 300;
    if (HV_STATUS_H + body > hv_ui.frame_h) body = hv_ui.frame_h - HV_STATUS_H;
    hv_ui.view_h = body;
    hv_ui.side_h = body;
    hv_ui.mini_y = HV_STATUS_H + 6;
    hv_ui.tab_y = hv_ui.side_y + hv_ui.side_h - 4 - hv_ui.tab_h * 2 - 2;
}

void hv_ui_tab_rect(int tab, int *x, int *y, int *w, int *h)
{
    int col = tab & 1;
    int row = (tab >> 1) & 1;
    *w = 70;
    *h = hv_ui.tab_h;
    *x = hv_ui.side_x + 8 + col * 76;
    *y = hv_ui.tab_y + row * (hv_ui.tab_h + 2);
}

void hv_ui_item_rect(int index, int n, int *x, int *y, int *w, int *h)
{
    int block;
    (void)n;
    *w = hv_ui.side_w - 16;
    *h = 14;
    *x = hv_ui.side_x + 8;
    block = 4 + (index + 1) * (*h + 2);
    *y = hv_ui.tab_y - block;
}

int hv_prod_tab_count(int tab)
{
    int i, n = 0;
    for (i = 0; i < (int)(sizeof k_prod / sizeof k_prod[0]); i++) {
        if (k_prod[i].tab == tab) n++;
    }
    return n;
}

int hv_prod_type(int tab, int index)
{
    int i, n = 0;
    for (i = 0; i < (int)(sizeof k_prod / sizeof k_prod[0]); i++) {
        if (k_prod[i].tab != tab) continue;
        if (n == index) return k_prod[i].type;
        n++;
    }
    return -1;
}

int hv_prod_cost_of(int type)
{
    const HVProd *p = prod_of(type);
    return p ? p->cost : 0;
}

const char *hv_prod_label(int type)
{
    const HVProd *p = prod_of(type);
    return p ? p->label : "";
}

/* 32-bit a*b/d. The product is 64 bits split across two words so the
   68k build never calls __muldi3 / __divdi3 on the movement hot path. */
static uint32_t udiv64_32(uint32_t hi, uint32_t lo, uint32_t den)
{
    uint32_t q = 0;
    uint32_t r;
    int i;
    if (den == 0) return 0;
    if (hi >= den) return 0xffffffffu;
    r = hi;
    for (i = 0; i < 32; i++) {
        uint32_t top = r >> 31;
        r = (r << 1) | (lo >> 31);
        lo <<= 1;
        q <<= 1;
        if (top || r >= den) {
            r -= den;
            q |= 1u;
        }
    }
    return q;
}

static int32_t muldiv32(int32_t a, int32_t b, int32_t den)
{
    uint32_t ua, ub, ah, al, bh, bl;
    uint32_t p0, p1, p2, p3, mid, lo, hi;
    int neg = 0;
    if (den == 0 || a == 0 || b == 0) return 0;
    if (a < 0) { neg ^= 1; a = -a; }
    if (b < 0) { neg ^= 1; b = -b; }
    if (den < 0) { neg ^= 1; den = -den; }
    ua = (uint32_t)a;
    ub = (uint32_t)b;
    ah = ua >> 16;
    al = ua & 0xffffu;
    bh = ub >> 16;
    bl = ub & 0xffffu;
    p0 = al * bl;
    p1 = al * bh;
    p2 = ah * bl;
    p3 = ah * bh;
    mid = (p0 >> 16) + (p1 & 0xffffu) + (p2 & 0xffffu);
    lo = (p0 & 0xffffu) | (mid << 16);
    hi = p3 + (p1 >> 16) + (p2 >> 16) + (mid >> 16);
    {
        uint32_t q = udiv64_32(hi, lo, (uint32_t)den);
        if (q > 0x7fffffffu) q = 0x7fffffffu;
        return neg ? -(int32_t)q : (int32_t)q;
    }
}

static int32_t hv_hyp32(int32_t adx, int32_t ady)
{
    int shift = 0;
    int i;
    int32_t v, r, s;
    if (adx < 0) adx = -adx;
    if (ady < 0) ady = -ady;
    if (adx == 0) return ady;
    if (ady == 0) return adx;
    while ((adx > 32767 || ady > 32767) && shift < 16) {
        adx >>= 1;
        ady >>= 1;
        shift++;
    }
    v = adx * adx + ady * ady;
    if (v < 1) v = 1;
    r = 1;
    s = v;
    while (s > 1) {
        s >>= 2;
        if (r > 0x3fffffff) break;
        r <<= 1;
    }
    for (i = 0; i < 8; i++) {
        if (r < 1) r = 1;
        r = (r + v / r) >> 1;
    }
    if (r < 1) r = 1;
    return r << shift;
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
    int maxx = HV_WORLD_W - hv_ui.view_w;
    int maxy = HV_WORLD_H - hv_ui.view_h;
    if (maxx < 0) maxx = 0;
    if (maxy < 0) maxy = 0;
    if (w->cam_x < 0) w->cam_x = 0;
    if (w->cam_y < 0) w->cam_y = 0;
    if (w->cam_x > maxx) w->cam_x = maxx;
    if (w->cam_y > maxy) w->cam_y = maxy;
}

void hv_world_center_tile(HVWorld *w, int tx, int ty)
{
    w->cam_x = tx * HV_TILE + HV_TILE / 2 - hv_ui.view_w / 2;
    w->cam_y = ty * HV_TILE + HV_TILE / 2 - hv_ui.view_h / 2;
    clamp_cam(w);
}

static void center_actor(HVWorld *w, const HVActor *a)
{
    w->cam_x = (int)(a->px >> 16) - hv_ui.view_w / 2;
    w->cam_y = (int)(a->py >> 16) - hv_ui.view_h / 2;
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
    for (r = 1; r <= 6; r++) {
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

/* A* stays off the key handler. Nine searches at -O0 froze the Mac
   for the whole observation window, so G looked like it did nothing.
   Each tick paths at most this many units, then steps them. */
#define HV_PATHS_PER_TICK 4

static int g_paths_budget;

static void compute_path(HVWorld *w, HVActor *a)
{
    int cx = tile_of(a->px);
    int cy = tile_of(a->py);
    int reached = 0;
    if (cx == a->dest_x && cy == a->dest_y) {
        a->order = HV_ORDER_IDLE;
        a->path_len = 0;
        return;
    }
    a->path_i = 0;
    a->path_len = (int16_t)hv_astar(w->map.block, HV_MAP_W, HV_MAP_H,
                                   cx, cy, a->dest_x, a->dest_y,
                                   a->path_x, a->path_y, HV_MAX_PATH,
                                   HV_ASTAR_BUDGET, &reached);
    (void)reached;
    if (a->path_len <= 0) a->order = HV_ORDER_IDLE;
}

static void issue_move(HVWorld *w, HVActor *a, int tx, int ty)
{
    int cx, cy, gx, gy;
    if (!a || a->kind != HV_KIND_UNIT) return;
    cx = tile_of(a->px);
    cy = tile_of(a->py);
    if (!find_passable(&w->map, tx, ty, &gx, &gy)) {
        a->order = HV_ORDER_IDLE;
        a->path_len = 0;
        return;
    }
    a->dest_x = (int16_t)gx;
    a->dest_y = (int16_t)gy;
    a->repaths = 0;
    a->path_i = 0;
    a->path_len = 0;
    if (cx == gx && cy == gy) {
        a->order = HV_ORDER_IDLE;
        return;
    }
    a->order = HV_ORDER_MOVE;
}

static void tick_actor(HVWorld *w, HVActor *a)
{
    int32_t tx, ty, dx, dy, adx, ady, dist, step;
    int desired;
    if (a->kind != HV_KIND_UNIT || a->order != HV_ORDER_MOVE) return;
    if (a->path_i < 0) a->path_i = 0;
    if (a->path_i >= a->path_len) {
        int cx = tile_of(a->px);
        int cy = tile_of(a->py);
        if (cx == a->dest_x && cy == a->dest_y) {
            a->order = HV_ORDER_IDLE;
            a->path_len = 0;
            return;
        }
        if (g_paths_budget <= 0) return;
        if (a->repaths >= 5) {
            a->order = HV_ORDER_IDLE;
            return;
        }
        g_paths_budget--;
        a->repaths++;
        compute_path(w, a);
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
        return;
    }
    dist = hv_hyp32(adx, ady);
    if (dist < 1) dist = 1;
    a->px += muldiv32(dx, step, dist);
    a->py += muldiv32(dy, step, dist);
}

static int player_building(const HVActor *a)
{
    return a->kind == HV_KIND_BLDG && a->owner == HV_OWNER_YI;
}

static int power_of(int type)
{
    const HVProd *p = prod_of(type);
    if (p) return p->power;
    if (type == HV_TYPE_BASE) return 120;
    return 0;
}

static void recalc_power(HVWorld *w)
{
    int i, out = 0, use = 0;
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        int p;
        if (!player_building(a)) continue;
        p = power_of(a->type);
        if (p >= 0) out += p;
        else use -= p;
    }
    w->power_out = out;
    w->power_use = use;
}

static int power_low(const HVWorld *w)
{
    return w->power_use > 0 && w->power_out < w->power_use;
}

static int have_factory(const HVWorld *w)
{
    int i;
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        if (player_building(a) && a->type == HV_TYPE_FACTORY) return 1;
    }
    return 0;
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

static int gap_x(int ax, int aw, int bx, int bw)
{
    if (ax + aw <= bx) return bx - (ax + aw);
    if (bx + bw <= ax) return ax - (bx + bw);
    return 0;
}

int hv_world_can_place(const HVWorld *w, int type, int tx, int ty)
{
    const HVProd *p = prod_of(type);
    int x, y, i, near = 0;
    if (!p || p->kind != HV_KIND_BLDG) return 0;
    for (y = ty; y < ty + p->foot_h; y++) {
        for (x = tx; x < tx + p->foot_w; x++) {
            if (!hv_map_passable(&w->map, x, y)) return 0;
        }
    }
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        int dx, dy;
        if (!player_building(a)) continue;
        dx = gap_x(tx, p->foot_w, a->tile_x, a->foot_w);
        dy = gap_x(ty, p->foot_h, a->tile_y, a->foot_h);
        if (dx <= HV_BUILD_RANGE && dy <= HV_BUILD_RANGE) near = 1;
    }
    return near;
}

static int find_exit(const HVWorld *w, int tx, int ty, int fw, int fh, int *ox, int *oy)
{
    int r, dx, dy;
    /* South of the footprint first. The ring below starts at the
       north-west corner, and a rifle spawned there is covered by the
       factory sprite (the building's base is further down the screen). */
    for (dx = 0; dx < fw; dx++) {
        if (hv_map_passable(&w->map, tx + dx, ty + fh)) {
            *ox = tx + dx;
            *oy = ty + fh;
            return 1;
        }
    }
    for (r = 0; r <= 4; r++) {
        for (dy = -1; dy <= fh; dy++) {
            for (dx = -1; dx <= fw; dx++) {
                int x, y;
                if (r > 0 && dx > -r && dx < fw + r - 1 && dy > -r && dy < fh + r - 1)
                    continue;
                x = tx + dx;
                y = ty + dy;
                if (x >= tx && x < tx + fw && y >= ty && y < ty + fh) continue;
                if (hv_map_passable(&w->map, x, y)) {
                    *ox = x;
                    *oy = y;
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void spawn_unit_at_factory(HVWorld *w, int type)
{
    int i, ox, oy, hp;
    const HVProd *p = prod_of(type);
    for (i = 0; i < w->actor_count; i++) {
        HVActor *f = &w->actors[i];
        HVActor *u;
        if (!player_building(f) || f->type != HV_TYPE_FACTORY) continue;
        if (!find_exit(w, f->tile_x, f->tile_y, f->foot_w, f->foot_h, &ox, &oy))
            return;
        hp = type == HV_TYPE_MBT ? 320 : type == HV_TYPE_RIFLE ? 80 : 160;
        u = spawn(w, HV_KIND_UNIT, type, HV_OWNER_YI, ox, oy, 1, 1, hp, HV_FACE_S);
        if (u && p) {
            int gx = ox;
            int gy = oy + 2;
            if (!hv_map_passable(&w->map, gx, gy)) gy = oy;
            issue_move(w, u, gx, gy);
        }
        return;
    }
}

static void finish_place(HVWorld *w, int tx, int ty)
{
    const HVProd *p;
    int hp;
    HVQueue *q;
    if (w->place_type < 0) return;
    p = prod_of(w->place_type);
    if (!p) {
        w->place_type = -1;
        return;
    }
    if (!hv_world_can_place(w, w->place_type, tx, ty)) return;
    hp = w->place_type == HV_TYPE_GEN ? 400 : w->place_type == HV_TYPE_FACTORY ? 500 : 350;
    spawn(w, HV_KIND_BLDG, w->place_type, HV_OWNER_YI, tx, ty, p->foot_w, p->foot_h, hp, 0);
    q = &w->queue[p->tab];
    if (q->n > 0 && q->type[0] == w->place_type) {
        int i;
        for (i = 1; i < q->n; i++) q->type[i - 1] = q->type[i];
        q->n--;
        q->progress = 0;
        q->total = 0;
        if (q->n > 0) {
            const HVProd *n = prod_of(q->type[0]);
            if (n) q->total = n->time;
        }
    }
    w->place_type = -1;
    recalc_power(w);
}

int hv_world_enqueue(HVWorld *w, int type)
{
    const HVProd *p = prod_of(type);
    HVQueue *q;
    if (!w || !p) return 0;
    if (p->kind == HV_KIND_UNIT && !have_factory(w)) return 0;
    q = &w->queue[p->tab];
    if (q->n >= HV_QMAX) return 0;
    if (w->credits < p->cost) return 0;
    w->credits -= p->cost;
    q->type[q->n++] = (uint8_t)type;
    if (q->n == 1) {
        q->progress = 0;
        q->total = p->time;
    }
    return 1;
}

static void tick_queues(HVWorld *w)
{
    int t;
    int low = power_low(w);
    for (t = 0; t < HV_TAB_COUNT; t++) {
        HVQueue *q = &w->queue[t];
        const HVProd *p;
        if (q->n <= 0) continue;
        p = prod_of(q->type[0]);
        if (!p) continue;
        if (p->kind == HV_KIND_BLDG && w->place_type >= 0) continue;
        if (p->kind == HV_KIND_UNIT && !have_factory(w)) continue;
        if (q->total <= 0) q->total = p->time;
        /* Low power holds the line on odd ticks: production takes twice
           as long, matching the classic slowed build rate. */
        if (low && (w->tick & 1)) continue;
        if (q->progress < q->total) q->progress++;
        if (q->progress < q->total) continue;
        if (p->kind == HV_KIND_BLDG) {
            w->place_type = p->type;
            w->place_w = p->foot_w;
            w->place_h = p->foot_h;
            continue;
        }
        {
            int i;
            spawn_unit_at_factory(w, p->type);
            for (i = 1; i < q->n; i++) q->type[i - 1] = q->type[i];
            q->n--;
            q->progress = 0;
            q->total = 0;
            if (q->n > 0) {
                const HVProd *n = prod_of(q->type[0]);
                if (n) q->total = n->time;
            }
        }
    }
}

static int find_ore_cell(const HVWorld *w, int from_x, int from_y, int *ox, int *oy)
{
    int best = 0x7fffffff;
    int bx = -1, by = -1;
    int y, x;
    for (y = 0; y < HV_MAP_H; y++) {
        for (x = 0; x < HV_MAP_W; x++) {
            int d, dx, dy;
            if (hv_map_ore_at(&w->map, x, y) <= 0) continue;
            if (!hv_map_passable(&w->map, x, y)) continue;
            dx = x - from_x;
            dy = y - from_y;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            d = dx > dy ? dx : dy;
            if (d < best) {
                best = d;
                bx = x;
                by = y;
            }
        }
    }
    if (bx < 0) return 0;
    *ox = bx;
    *oy = by;
    return 1;
}

static void tick_haul(HVWorld *w)
{
    HVActor *a;
    int taken, res = 0;
    if (w->haul_actor < 0 || w->haul_actor >= w->actor_count) return;
    a = &w->actors[w->haul_actor];
    if (a->type != HV_TYPE_HAULER) return;
    if (a->order == HV_ORDER_MOVE) return;

    if (w->haul_phase == HV_HAUL_TO_ORE) {
        w->haul_phase = HV_HAUL_LOADING;
        w->haul_wait = 10;
        return;
    }
    if (w->haul_phase == HV_HAUL_LOADING) {
        if (w->haul_wait > 0) {
            w->haul_wait--;
            return;
        }
        taken = hv_map_take_ore(&w->map, w->haul_tx, w->haul_ty, HV_HAUL_LOAD, &res);
        if (taken <= 0) {
            if (!find_ore_cell(w, tile_of(a->px), tile_of(a->py), &w->haul_tx, &w->haul_ty))
                return;
            w->haul_phase = HV_HAUL_TO_ORE;
            issue_move(w, a, w->haul_tx, w->haul_ty);
            return;
        }
        w->haul_cargo = taken;
        w->ore_seq++;
        w->ore_tx = w->haul_tx;
        w->ore_ty = w->haul_ty;
        w->haul_phase = HV_HAUL_TO_BASE;
        if (w->base_actor >= 0)
            issue_move(w, a, w->actors[w->base_actor].tile_x,
                       w->actors[w->base_actor].tile_y);
        return;
    }
    /* Arrived at the refinery / base. */
    if (w->haul_cargo > 0) w->credits += w->haul_cargo;
    w->haul_cargo = 0;
    if (!find_ore_cell(w, tile_of(a->px), tile_of(a->py), &w->haul_tx, &w->haul_ty))
        return;
    w->haul_phase = HV_HAUL_TO_ORE;
    issue_move(w, a, w->haul_tx, w->haul_ty);
}

void hv_world_tick(HVWorld *w)
{
    int i;
    w->tick++;
    g_paths_budget = HV_PATHS_PER_TICK;
    for (i = 0; i < w->actor_count; i++)
        tick_actor(w, &w->actors[i]);
    tick_haul(w);
    tick_queues(w);
}

static int controllable(const HVActor *a)
{
    return a->kind == HV_KIND_UNIT && a->owner == HV_OWNER_YI &&
           a->type != HV_TYPE_HAULER;
}

static int any_selected(const HVWorld *w)
{
    int i;
    for (i = 0; i < w->actor_count; i++) {
        if (controllable(&w->actors[i]) && w->actors[i].selected) return 1;
    }
    return 0;
}

static void select_all_player(HVWorld *w)
{
    int i;
    for (i = 0; i < w->actor_count; i++) {
        HVActor *a = &w->actors[i];
        a->selected = controllable(a) ? 1 : 0;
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
        if (!controllable(a) || !a->selected) continue;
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

/* Chebyshev ring around the base, nearest first. Keyboard placement
   has no cursor, so the first pad can_place accepts wins. */
static int place_near_base(HVWorld *w)
{
    int r, dx, dy;
    int bx, by;
    const HVActor *b;
    if (!w || w->place_type < 0) return 0;
    if (w->base_actor < 0 || w->base_actor >= w->actor_count) return 0;
    b = &w->actors[w->base_actor];
    bx = b->tile_x;
    by = b->tile_y;
    for (r = 0; r <= HV_BUILD_RANGE + 4; r++) {
        for (dy = -r; dy <= r; dy++) {
            for (dx = -r; dx <= r; dx++) {
                int adx = dx < 0 ? -dx : dx;
                int ady = dy < 0 ? -dy : dy;
                if (adx != r && ady != r) continue;
                if (!hv_world_can_place(w, w->place_type, bx + dx, by + dy))
                    continue;
                finish_place(w, bx + dx, by + dy);
                return 1;
            }
        }
    }
    return 0;
}

static void select_next(HVWorld *w)
{
    int i, cur = -1, next = -1, first = -1;
    for (i = 0; i < w->actor_count; i++) {
        HVActor *a = &w->actors[i];
        if (!controllable(a)) continue;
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
    case HV_KEY_QUEUE_GEN:
        hv_world_enqueue(w, HV_TYPE_GEN);
        break;
    case HV_KEY_QUEUE_FACT:
        hv_world_enqueue(w, HV_TYPE_FACTORY);
        break;
    case HV_KEY_QUEUE_TURRET:
        hv_world_enqueue(w, HV_TYPE_TURRET);
        break;
    case HV_KEY_QUEUE_VEH:
        hv_world_enqueue(w, HV_TYPE_MBT);
        break;
    case HV_KEY_QUEUE_INF:
        hv_world_enqueue(w, HV_TYPE_RIFLE);
        break;
    case HV_KEY_PLACE:
        place_near_base(w);
        break;
    default:
        break;
    }
    clamp_cam(w);
}

static int in_view(int x, int y)
{
    return x >= hv_ui.view_x && y >= hv_ui.view_y &&
           x < hv_ui.view_x + hv_ui.view_w && y < hv_ui.view_y + hv_ui.view_h;
}

static int in_mini(int x, int y)
{
    return x >= hv_ui.mini_x && y >= hv_ui.mini_y &&
           x < hv_ui.mini_x + hv_ui.mini_size && y < hv_ui.mini_y + hv_ui.mini_size;
}

static int in_rect(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && y >= ry && x < rx + rw && y < ry + rh;
}

static int hit_unit(const HVWorld *w, int x, int y)
{
    int i;
    for (i = w->actor_count - 1; i >= 0; i--) {
        const HVActor *a = &w->actors[i];
        int sx, sy, dx, dy;
        if (!controllable(a)) continue;
        sx = hv_ui.view_x + (int)(a->px >> 16) - w->cam_x;
        sy = hv_ui.view_y + (int)(a->py >> 16) - w->cam_y;
        dx = x - sx;
        dy = y - sy;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (dx <= 18 && dy <= 16) return i;
    }
    return -1;
}

static int click_sidebar(HVWorld *w, int x, int y)
{
    int tab, n, i;
    int rx, ry, rw, rh;
    if (x < hv_ui.side_x || y < hv_ui.side_y) return 0;
    if (x >= hv_ui.side_x + hv_ui.side_w || y >= hv_ui.side_y + hv_ui.side_h) return 0;
    for (tab = 0; tab < HV_TAB_COUNT; tab++) {
        hv_ui_tab_rect(tab, &rx, &ry, &rw, &rh);
        if (in_rect(x, y, rx, ry, rw, rh)) {
            w->tab = tab;
            return 1;
        }
    }
    n = hv_prod_tab_count(w->tab);
    for (i = 0; i < n; i++) {
        int type;
        hv_ui_item_rect(i, n, &rx, &ry, &rw, &rh);
        if (!in_rect(x, y, rx, ry, rw, rh)) continue;
        type = hv_prod_type(w->tab, i);
        if (type >= 0) hv_world_enqueue(w, type);
        return 1;
    }
    return 1;
}

static void click_view(HVWorld *w, int x, int y, int shift)
{
    int hit, i;
    int wx, wy;
    wx = w->cam_x + (x - hv_ui.view_x);
    wy = w->cam_y + (y - hv_ui.view_y);
    if (w->place_type >= 0 && wx >= 0 && wy >= 0) {
        finish_place(w, wx / HV_TILE, wy / HV_TILE);
        return;
    }
    hit = hit_unit(w, x, y);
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
    if (wx < 0 || wy < 0) return;
    order_selected(w, wx / HV_TILE, wy / HV_TILE);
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
        if (!controllable(a)) {
            if (!shift) a->selected = 0;
            continue;
        }
        sx = hv_ui.view_x + (int)(a->px >> 16) - w->cam_x;
        sy = hv_ui.view_y + (int)(a->py >> 16) - w->cam_y;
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
    if (click_sidebar(w, x, y)) return;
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
        int tx = (x - hv_ui.mini_x) / hv_ui.mini_scale;
        int ty = (y - hv_ui.mini_y) / hv_ui.mini_scale;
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
        if (controllable(&w->actors[i]) && w->actors[i].selected) n++;
    }
    return n;
}

int hv_world_player_units(const HVWorld *w)
{
    int i, n = 0;
    for (i = 0; i < w->actor_count; i++) {
        if (controllable(&w->actors[i])) n++;
    }
    return n;
}

int hv_world_move_count(const HVWorld *w)
{
    int i, n = 0;
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        if (a->kind == HV_KIND_UNIT && a->order == HV_ORDER_MOVE) n++;
    }
    return n;
}

void hv_world_init(HVWorld *w)
{
    int i, picked;
    int htx, hty;
    memset(w, 0, sizeof *w);
    hv_map_init(&w->map);
    w->credits = 7500;
    w->base_actor = -1;
    w->enemy_actor = -1;
    w->place_type = -1;
    w->haul_actor = -1;
    w->tab = HV_TAB_BLDG;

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

    spawn(w, HV_KIND_UNIT, HV_TYPE_MBT, HV_OWNER_YI, 19, 31, 1, 1, 320, HV_FACE_N);
    spawn(w, HV_KIND_UNIT, HV_TYPE_MBT, HV_OWNER_YI, 20, 31, 1, 1, 320, HV_FACE_N);
    spawn(w, HV_KIND_UNIT, HV_TYPE_MBT, HV_OWNER_YI, 21, 31, 1, 1, 320, HV_FACE_NE);
    spawn(w, HV_KIND_UNIT, HV_TYPE_BUGGY, HV_OWNER_YI, 19, 33, 1, 1, 140, HV_FACE_E);
    spawn(w, HV_KIND_UNIT, HV_TYPE_BUGGY, HV_OWNER_YI, 20, 34, 1, 1, 140, HV_FACE_S);
    spawn(w, HV_KIND_UNIT, HV_TYPE_AATANK, HV_OWNER_YI, 22, 31, 1, 1, 200, HV_FACE_W);
    spawn(w, HV_KIND_UNIT, HV_TYPE_AATANK, HV_OWNER_YI, 22, 33, 1, 1, 200, HV_FACE_SE);
    spawn(w, HV_KIND_UNIT, HV_TYPE_RIFLE, HV_OWNER_YI, 18, 34, 1, 1, 80, HV_FACE_N);
    spawn(w, HV_KIND_UNIT, HV_TYPE_RIFLE, HV_OWNER_YI, 21, 34, 1, 1, 80, HV_FACE_E);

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

    for (i = 0; i < w->actor_count; i++) {
        HVActor *a = &w->actors[i];
        if (a->owner == HV_OWNER_SC && a->type == HV_TYPE_MBT)
            issue_move(w, a, a->tile_x - 4, a->tile_y + 4);
    }

    /* MINER2 tanker. Starts on the gold beside the Yuruki drill. */
    htx = 10;
    hty = 30;
    if (hv_map_ore_at(&w->map, htx, hty) > 0 && hv_map_passable(&w->map, htx, hty)) {
        HVActor *h = spawn(w, HV_KIND_UNIT, HV_TYPE_HAULER, HV_OWNER_YI,
                           htx, hty, 1, 1, 200, HV_FACE_E);
        if (h) {
            w->haul_actor = (int)(h - w->actors);
            w->haul_phase = HV_HAUL_LOADING;
            w->haul_tx = htx;
            w->haul_ty = hty;
            w->haul_wait = 8;
            w->haul_cargo = 0;
        }
    }
    recalc_power(w);
}
