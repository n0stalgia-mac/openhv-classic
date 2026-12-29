/* OpenHV Classic — GPLv3. 8-bit indexed blitter and Classic chrome.
   The Mac shell keeps one offscreen frame and calls hv_frame, which
   repaints dirty rectangles from a terrain cache. hv_render paints a
   full frame for the host tests. Inner loops write pixels directly. */
#include "hv_render.h"
#include "hv_map.h"
#include "hv_world.h"
#include "generated_assets.h"

#include <stdlib.h>
#include <string.h>

/* ASCII 32..90, 5x7. Bit 4 of each row is the leftmost pixel. */
static const uint8_t k_font[59][7] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04},
    {0x0A, 0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00},
    {0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A},
    {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04},
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03},
    {0x08, 0x14, 0x14, 0x08, 0x15, 0x12, 0x0D},
    {0x04, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00},
    {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02},
    {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08},
    {0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00},
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00},
    {0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08},
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x04},
    {0x01, 0x02, 0x04, 0x04, 0x08, 0x10, 0x10},
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E},
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F},
    {0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E},
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02},
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E},
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E},
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
    {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00},
    {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x08},
    {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02},
    {0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00, 0x00},
    {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08},
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04},
    {0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E},
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E},
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E},
    {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E},
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F},
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F},
    {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C},
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11},
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11},
    {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11},
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D},
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E},
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04},
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A},
    {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11},
    {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04},
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}
};

static const uint8_t k_yi_ramp[16] = {
    95, 94, 93, 92, 91, 90, 89, 88, 87, 86, 85, 84, 83, 82, 81, 80
};
static const uint8_t k_sc_ramp[16] = {
    15, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 2
};

enum {
    COL_WHITE = 1,
    COL_BLACK = 255,
    COL_STATUS = 66,
    COL_SIDE = 75,
    COL_SHADOW = 68,
    COL_HILITE = 79,
    COL_YELLOW = 106,
    COL_GREEN = 60,
    COL_RED = 12,
    COL_BACK = 64,
    COL_TAB = 74,
    COL_GOLD = 14,
    COL_IRON = 73,
    COL_YI = 92
};

static const char *k_tabs[HV_TAB_COUNT] = {"BLDG", "DEF", "VEH", "INF"};

int hv_remap_index(int owner, int index)
{
    int slot;
    if (index < 48 || index > 63) return index;
    slot = 63 - index;
    if (owner == HV_OWNER_YI) return k_yi_ramp[slot];
    if (owner == HV_OWNER_SC) return k_sc_ramp[slot];
    return index;
}

const uint8_t *hv_palette_rgb(void)
{
    return hv_pal_rgb;
}

static void fill_rect(uint8_t *pix, int pitch, int x, int y, int w, int h, int c,
                      int x0, int y0, int x1, int y1)
{
    int yy;
    if (w <= 0 || h <= 0) return;
    if (x < x0) {
        w -= x0 - x;
        x = x0;
    }
    if (y < y0) {
        h -= y0 - y;
        y = y0;
    }
    if (x + w > x1) w = x1 - x;
    if (y + h > y1) h = y1 - y;
    if (w <= 0 || h <= 0) return;
    for (yy = y; yy < y + h; yy++)
        memset(pix + yy * pitch + x, c, (size_t)w);
}

static void frame_rect(uint8_t *pix, int pitch, int x, int y, int w, int h, int c,
                       int x0, int y0, int x1, int y1)
{
    if (w <= 0 || h <= 0) return;
    fill_rect(pix, pitch, x, y, w, 1, c, x0, y0, x1, y1);
    fill_rect(pix, pitch, x, y + h - 1, w, 1, c, x0, y0, x1, y1);
    fill_rect(pix, pitch, x, y, 1, h, c, x0, y0, x1, y1);
    fill_rect(pix, pitch, x + w - 1, y, 1, h, c, x0, y0, x1, y1);
}

static void blit_span(uint8_t *dst, const uint8_t *src, int n, int owner)
{
    int x;
    for (x = 0; x < n; x++) {
        int c = src[x];
        if (c == 0) continue;
        if (owner >= 0) c = hv_remap_index(owner, c);
        dst[x] = (uint8_t)c;
    }
}

static void blit(uint8_t *pix, int pitch, const HVAnim *anim, int frame,
                 int dx, int dy, int owner, int x0, int y0, int x1, int y1)
{
    const uint8_t *src;
    int fw, fh, y;
    if (!anim || anim->w <= 0 || anim->h <= 0 || anim->frames <= 0) return;
    fw = anim->w;
    fh = anim->h;
    if (frame < 0) frame = 0;
    if (frame >= anim->frames) frame %= anim->frames;
    src = anim->pix + (frame * fw * fh);
    for (y = 0; y < fh; y++) {
        int sy = dy + y;
        int x_start = 0;
        int x_end = fw;
        if (sy < y0 || sy >= y1) continue;
        if (dx < x0) x_start = x0 - dx;
        if (dx + fw > x1) x_end = x1 - dx;
        if (x_start >= x_end) continue;
        blit_span(pix + sy * pitch + dx + x_start, src + y * fw + x_start,
                  x_end - x_start, owner);
    }
}

static const HVAnim *terrain_anim(int kind)
{
    switch (kind) {
    case HV_TILE_DIRT: return &hv_anim_dirt;
    case HV_TILE_SAND: return &hv_anim_sand;
    case HV_TILE_ROAD: return &hv_anim_road;
    case HV_TILE_CLIFF: return &hv_anim_cliff;
    case HV_TILE_ROCK: return &hv_anim_rock;
    case HV_TILE_CRATER: return &hv_anim_crater;
    case HV_TILE_WATER: return &hv_anim_water;
    default: return &hv_anim_grass;
    }
}

static const HVAnim *actor_anim(int type)
{
    switch (type) {
    case HV_TYPE_MBT: return &hv_anim_mbt;
    case HV_TYPE_BUGGY: return &hv_anim_buggy;
    case HV_TYPE_AATANK: return &hv_anim_aatank;
    case HV_TYPE_RIFLE: return &hv_anim_rifle;
    case HV_TYPE_BASE: return &hv_anim_base;
    case HV_TYPE_GEN: return &hv_anim_generator;
    case HV_TYPE_FACTORY: return &hv_anim_factory;
    case HV_TYPE_MINER: return &hv_anim_miner;
    default: return 0;
    }
}

static const char *type_name(int type)
{
    switch (type) {
    case HV_TYPE_MBT: return "MBT";
    case HV_TYPE_BUGGY: return "BUGGY";
    case HV_TYPE_AATANK: return "AA TANK";
    case HV_TYPE_RIFLE: return "RIFLE";
    case HV_TYPE_BASE: return "BASE";
    case HV_TYPE_GEN: return "GENERATOR";
    case HV_TYPE_FACTORY: return "FACTORY";
    case HV_TYPE_MINER: return "MINER";
    case HV_TYPE_TURRET: return "TURRET";
    case HV_TYPE_HAULER: return "HAULER";
    default: return "UNIT";
    }
}

static int mini_color(int kind)
{
    switch (kind) {
    case HV_TILE_DIRT: return 22;
    case HV_TILE_SAND: return 27;
    case HV_TILE_ROAD: return 70;
    case HV_TILE_CLIFF: return 67;
    case HV_TILE_ROCK: return 68;
    case HV_TILE_CRATER: return 21;
    case HV_TILE_WATER: return 88;
    default: return 58;
    }
}

static int frame_w(void) { return hv_ui.frame_w; }
static int frame_h(void) { return hv_ui.frame_h; }

static int draw_char(uint8_t *pix, int pitch, int x, int y, int ch, int col)
{
    const uint8_t *g;
    int row, bit;
    int x1 = frame_w();
    int y1 = frame_h();
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch < 32 || ch > 'Z') return x + 6;
    g = k_font[ch - 32];
    for (row = 0; row < 7; row++) {
        int yy = y + row;
        uint8_t bits;
        uint8_t *rowp;
        if (yy < 0 || yy >= y1) continue;
        bits = g[row];
        rowp = pix + yy * pitch;
        for (bit = 0; bit < 5; bit++) {
            int xx;
            if ((bits & (0x10 >> bit)) == 0) continue;
            xx = x + bit;
            if (xx < 0 || xx >= x1) continue;
            rowp[xx] = (uint8_t)col;
        }
    }
    return x + 6;
}

static int draw_text(uint8_t *pix, int pitch, int x, int y, const char *s, int col)
{
    while (s && *s) {
        x = draw_char(pix, pitch, x, y, (unsigned char)*s, col);
        s++;
    }
    return x;
}

static int draw_int(uint8_t *pix, int pitch, int x, int y, int n, int col)
{
    char buf[12];
    int i = 0;
    int neg = 0;
    if (n < 0) {
        neg = 1;
        n = -n;
    }
    if (n == 0) buf[i++] = '0';
    while (n > 0 && i < 10) {
        buf[i++] = (char)('0' + (n % 10));
        n /= 10;
    }
    if (neg) x = draw_char(pix, pitch, x, y, '-', col);
    while (i > 0) {
        i--;
        x = draw_char(pix, pitch, x, y, buf[i], col);
    }
    return x;
}

static void paint_tile(uint8_t *dst, int pitch, int ox, int oy,
                       int x0, int y0, int x1, int y1,
                       const HVWorld *w, int tx, int ty)
{
    int kind, var, res, frame, sx, sy;
    const HVAnim *anim;
    if (!hv_map_in(tx, ty)) return;
    kind = hv_map_kind_at(&w->map, tx, ty);
    var = hv_map_var_at(&w->map, tx, ty);
    res = hv_map_res_at(&w->map, tx, ty);
    anim = terrain_anim(kind);
    frame = var;
    sx = ox + tx * HV_TILE - w->cam_x;
    sy = oy + ty * HV_TILE - w->cam_y;
    if (kind == HV_TILE_WATER) frame = var + ((w->tick >> 3) & 1);
    blit(dst, pitch, anim, frame, sx, sy, -1, x0, y0, x1, y1);
    if (res == HV_RES_GOLD || res == HV_RES_IRON) {
        const HVAnim *ore = res == HV_RES_GOLD ? &hv_anim_gold : &hv_anim_iron;
        blit(dst, pitch, ore, hv_map_res_var_at(&w->map, tx, ty), sx, sy, -1,
             x0, y0, x1, y1);
    }
}

static void tile_range(const HVWorld *w, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = w->cam_x / HV_TILE;
    *y0 = w->cam_y / HV_TILE;
    *x1 = (w->cam_x + hv_ui.view_w + HV_TILE - 1) / HV_TILE;
    *y1 = (w->cam_y + hv_ui.view_h + HV_TILE - 1) / HV_TILE;
    if (*x0 < 0) *x0 = 0;
    if (*y0 < 0) *y0 = 0;
    if (*x1 > HV_MAP_W) *x1 = HV_MAP_W;
    if (*y1 > HV_MAP_H) *y1 = HV_MAP_H;
}

static void paint_terrain(uint8_t *dst, int pitch, int ox, int oy,
                          int x0, int y0, int x1, int y1, const HVWorld *w)
{
    int tx0, ty0, tx1, ty1, tx, ty;
    fill_rect(dst, pitch, x0, y0, x1 - x0, y1 - y0, COL_BACK, x0, y0, x1, y1);
    tile_range(w, &tx0, &ty0, &tx1, &ty1);
    for (ty = ty0; ty < ty1; ty++) {
        for (tx = tx0; tx < tx1; tx++)
            paint_tile(dst, pitch, ox, oy, x0, y0, x1, y1, w, tx, ty);
    }
}

static int actor_key(const HVActor *a)
{
    int bottom = (int)(a->py >> 16) + ((int)a->foot_h * HV_TILE) / 2;
    return bottom * 2 + (a->kind == HV_KIND_UNIT ? 1 : 0);
}

static void draw_proc(uint8_t *pix, int pitch, const HVWorld *w, const HVActor *a,
                      int cx, int cy)
{
    int x0 = hv_ui.view_x;
    int y0 = hv_ui.view_y;
    int x1 = x0 + hv_ui.view_w;
    int y1 = y0 + hv_ui.view_h;
    int body = a->owner == HV_OWNER_SC ? COL_RED : COL_YI;
    if (a->type == HV_TYPE_TURRET) {
        fill_rect(pix, pitch, cx - 8, cy - 8, 16, 16, COL_SHADOW, x0, y0, x1, y1);
        fill_rect(pix, pitch, cx - 3, cy - 3, 6, 6, body, x0, y0, x1, y1);
        fill_rect(pix, pitch, cx - 1, cy - 12, 3, 10, COL_BLACK, x0, y0, x1, y1);
        return;
    }
    fill_rect(pix, pitch, cx - 9, cy - 5, 18, 10, COL_GOLD, x0, y0, x1, y1);
    fill_rect(pix, pitch, cx - 8, cy - 4, 8, 6, body, x0, y0, x1, y1);
    if (w->haul_actor >= 0 && a == &w->actors[w->haul_actor] && w->haul_cargo > 0)
        fill_rect(pix, pitch, cx + 1, cy - 3, 6, 4, COL_YELLOW, x0, y0, x1, y1);
}

static void draw_one_actor(uint8_t *pix, int pitch, const HVWorld *w, const HVActor *a)
{
    const HVAnim *anim = actor_anim(a->type);
    int x0 = hv_ui.view_x;
    int y0 = hv_ui.view_y;
    int x1 = x0 + hv_ui.view_w;
    int y1 = y0 + hv_ui.view_h;
    int cx = x0 + (int)(a->px >> 16) - w->cam_x;
    int cy = y0 + (int)(a->py >> 16) - w->cam_y;
    int frame = 0;
    int dx, dy;
    if (!anim) {
        draw_proc(pix, pitch, w, a, cx, cy);
        return;
    }
    if (a->kind == HV_KIND_UNIT) frame = a->facing & 7;
    dx = cx - anim->w / 2;
    dy = cy - anim->h / 2;
    blit(pix, pitch, anim, frame, dx, dy, a->owner, x0, y0, x1, y1);
    if (a->kind == HV_KIND_UNIT && anim->frames >= 16)
        blit(pix, pitch, anim, 8 + (a->facing & 7), dx, dy, a->owner, x0, y0, x1, y1);
}

static void draw_bracket(uint8_t *pix, int pitch, int x, int y, int w, int h, int c)
{
    int arm = 6;
    int x0 = hv_ui.view_x;
    int y0 = hv_ui.view_y;
    int x1 = x0 + hv_ui.view_w;
    int y1 = y0 + hv_ui.view_h;
    if (arm > w) arm = w;
    if (arm > h) arm = h;
    fill_rect(pix, pitch, x, y, arm, 1, c, x0, y0, x1, y1);
    fill_rect(pix, pitch, x + w - arm, y, arm, 1, c, x0, y0, x1, y1);
    fill_rect(pix, pitch, x, y + h - 1, arm, 1, c, x0, y0, x1, y1);
    fill_rect(pix, pitch, x + w - arm, y + h - 1, arm, 1, c, x0, y0, x1, y1);
    fill_rect(pix, pitch, x, y, 1, arm, c, x0, y0, x1, y1);
    fill_rect(pix, pitch, x + w - 1, y, 1, arm, c, x0, y0, x1, y1);
    fill_rect(pix, pitch, x, y + h - arm, 1, arm, c, x0, y0, x1, y1);
    fill_rect(pix, pitch, x + w - 1, y + h - arm, 1, arm, c, x0, y0, x1, y1);
}

static void draw_bars(uint8_t *pix, int pitch, const HVWorld *w)
{
    int i;
    int x0 = hv_ui.view_x;
    int y0 = hv_ui.view_y;
    int x1 = x0 + hv_ui.view_w;
    int y1 = y0 + hv_ui.view_h;
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        int cx, cy, bw, bh, bx, by, inner, fill, col, pct;
        if (a->kind != HV_KIND_UNIT && !a->selected) continue;
        cx = x0 + (int)(a->px >> 16) - w->cam_x;
        cy = y0 + (int)(a->py >> 16) - w->cam_y;
        bw = a->kind == HV_KIND_BLDG ? (int)a->foot_w * HV_TILE : 24;
        bh = a->kind == HV_KIND_BLDG ? (int)a->foot_h * HV_TILE : 22;
        bx = cx - bw / 2;
        by = cy - bh / 2;
        if (bx > x1 || by > y1 || bx + bw < x0 || by + bh < y0) continue;
        if (a->selected)
            draw_bracket(pix, pitch, bx - 2, by - 2, bw + 4, bh + 4, COL_YELLOW);
        if (a->hp_max <= 0) continue;
        pct = a->hp * 100 / a->hp_max;
        if (pct > 50) col = COL_GREEN;
        else if (pct > 25) col = COL_YELLOW;
        else col = COL_RED;
        inner = 16;
        fill = inner * a->hp / a->hp_max;
        if (fill < 0) fill = 0;
        if (fill > inner) fill = inner;
        fill_rect(pix, pitch, cx - inner / 2 - 1, by - 6, inner + 2, 4, COL_BLACK,
                  x0, y0, x1, y1);
        fill_rect(pix, pitch, cx - inner / 2, by - 5, fill, 2, col, x0, y0, x1, y1);
    }
}

static void draw_marquee(uint8_t *pix, int pitch, const HVWorld *w)
{
    int x0, y0, x1, y1, t, x, y;
    int vx0 = hv_ui.view_x;
    int vy0 = hv_ui.view_y;
    int vx1 = vx0 + hv_ui.view_w;
    int vy1 = vy0 + hv_ui.view_h;
    if (!w->marquee || w->drag != HV_DRAG_VIEW) return;
    x0 = w->drag_x0;
    y0 = w->drag_y0;
    x1 = w->drag_x1;
    y1 = w->drag_y1;
    if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
    if (x0 < vx0) x0 = vx0;
    if (y0 < vy0) y0 = vy0;
    if (x1 >= vx1) x1 = vx1 - 1;
    if (y1 >= vy1) y1 = vy1 - 1;
    if (x1 < x0 || y1 < y0) return;
    for (x = x0; x <= x1; x++) {
        if (((x + y0) & 1) != 0)
            fill_rect(pix, pitch, x, y0, 1, 1, COL_WHITE, vx0, vy0, vx1, vy1);
        if (((x + y1) & 1) != 0)
            fill_rect(pix, pitch, x, y1, 1, 1, COL_WHITE, vx0, vy0, vx1, vy1);
    }
    for (y = y0; y <= y1; y++) {
        if (((x0 + y) & 1) != 0)
            fill_rect(pix, pitch, x0, y, 1, 1, COL_WHITE, vx0, vy0, vx1, vy1);
        if (((x1 + y) & 1) != 0)
            fill_rect(pix, pitch, x1, y, 1, 1, COL_WHITE, vx0, vy0, vx1, vy1);
    }
}

static int g_order[HV_MAX_ACTORS];

static void draw_all_actors(uint8_t *pix, int pitch, const HVWorld *w)
{
    int n = w->actor_count;
    int i, j;
    if (n > HV_MAX_ACTORS) n = HV_MAX_ACTORS;
    for (i = 0; i < n; i++) g_order[i] = i;
    for (i = 1; i < n; i++) {
        int key = g_order[i];
        int ks = actor_key(&w->actors[key]);
        j = i;
        while (j > 0 && actor_key(&w->actors[g_order[j - 1]]) > ks) {
            g_order[j] = g_order[j - 1];
            j--;
        }
        g_order[j] = key;
    }
    for (i = 0; i < n; i++)
        draw_one_actor(pix, pitch, w, &w->actors[g_order[i]]);
    draw_bars(pix, pitch, w);
    draw_marquee(pix, pitch, w);
}

static void draw_minimap(uint8_t *pix, int pitch, const HVWorld *w)
{
    int tx, ty, i;
    int mx, my, mw, mh;
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    int scale = hv_ui.mini_scale;
    fill_rect(pix, pitch, hv_ui.mini_x - 1, hv_ui.mini_y - 1,
              hv_ui.mini_size + 2, hv_ui.mini_size + 2, COL_BLACK, x0, y0, x1, y1);
    for (ty = 0; ty < HV_MAP_H; ty++) {
        for (tx = 0; tx < HV_MAP_W; tx++) {
            int c = mini_color(hv_map_kind_at(&w->map, tx, ty));
            int res = hv_map_res_at(&w->map, tx, ty);
            if (res == HV_RES_GOLD) c = COL_GOLD;
            else if (res == HV_RES_IRON) c = COL_IRON;
            fill_rect(pix, pitch, hv_ui.mini_x + tx * scale, hv_ui.mini_y + ty * scale,
                      scale, scale, c, x0, y0, x1, y1);
        }
    }
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        int c = a->owner == HV_OWNER_SC ? COL_RED : COL_YI;
        int ax = hv_ui.mini_x + (int)a->tile_x * scale;
        int ay = hv_ui.mini_y + (int)a->tile_y * scale;
        int aw = (int)a->foot_w * scale;
        int ah = (int)a->foot_h * scale;
        if (a->kind == HV_KIND_UNIT) {
            ax = hv_ui.mini_x + ((int)(a->px >> 16) * scale) / HV_TILE;
            ay = hv_ui.mini_y + ((int)(a->py >> 16) * scale) / HV_TILE;
            aw = 2;
            ah = 2;
        }
        fill_rect(pix, pitch, ax, ay, aw, ah, c, x0, y0, x1, y1);
    }
    mx = hv_ui.mini_x + w->cam_x * scale / HV_TILE;
    my = hv_ui.mini_y + w->cam_y * scale / HV_TILE;
    mw = hv_ui.view_w * scale / HV_TILE;
    mh = hv_ui.view_h * scale / HV_TILE;
    if (mw < 2) mw = 2;
    if (mh < 2) mh = 2;
    if (mx < hv_ui.mini_x) mx = hv_ui.mini_x;
    if (my < hv_ui.mini_y) my = hv_ui.mini_y;
    if (mx + mw > hv_ui.mini_x + hv_ui.mini_size) mw = hv_ui.mini_x + hv_ui.mini_size - mx;
    if (my + mh > hv_ui.mini_y + hv_ui.mini_size) mh = hv_ui.mini_y + hv_ui.mini_size - my;
    frame_rect(pix, pitch, mx, my, mw, mh, COL_WHITE, x0, y0, x1, y1);
}

static void draw_tab(uint8_t *pix, int pitch, int x, int y, int w, int h,
                     const char *label, int active)
{
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    fill_rect(pix, pitch, x, y, w, h, active ? COL_HILITE : COL_TAB, x0, y0, x1, y1);
    fill_rect(pix, pitch, x, y, w, 1, COL_WHITE, x0, y0, x1, y1);
    fill_rect(pix, pitch, x, y, 1, h, COL_WHITE, x0, y0, x1, y1);
    fill_rect(pix, pitch, x, y + h - 1, w, 1, COL_SHADOW, x0, y0, x1, y1);
    fill_rect(pix, pitch, x + w - 1, y, 1, h, COL_SHADOW, x0, y0, x1, y1);
    draw_text(pix, pitch, x + 4, y + (h - 7) / 2, label, COL_BLACK);
}

static const HVActor *first_selected(const HVWorld *w)
{
    int i;
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        if (a->kind == HV_KIND_UNIT && a->owner == HV_OWNER_YI &&
            a->type != HV_TYPE_HAULER && a->selected)
            return a;
    }
    return 0;
}

static int queue_count(const HVQueue *q, int type)
{
    int i, n = 0;
    for (i = 0; i < q->n; i++) {
        if (q->type[i] == type) n++;
    }
    return n;
}

static void draw_items(uint8_t *pix, int pitch, const HVWorld *w)
{
    int n = hv_prod_tab_count(w->tab);
    int i;
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    const HVQueue *q = &w->queue[w->tab];
    for (i = 0; i < n; i++) {
        int rx, ry, rw, rh, type, have, bar;
        const char *label;
        hv_ui_item_rect(i, n, &rx, &ry, &rw, &rh);
        type = hv_prod_type(w->tab, i);
        label = hv_prod_label(type);
        fill_rect(pix, pitch, rx, ry, rw, rh, COL_TAB, x0, y0, x1, y1);
        frame_rect(pix, pitch, rx, ry, rw, rh, COL_SHADOW, x0, y0, x1, y1);
        draw_text(pix, pitch, rx + 3, ry + 3, label, COL_BLACK);
        have = queue_count(q, type);
        if (have > 0) {
            int tx = draw_text(pix, pitch, rx + rw - 24, ry + 3, "X", COL_BLACK);
            draw_int(pix, pitch, tx, ry + 3, have, COL_BLACK);
        }
        if (q->n > 0 && q->type[0] == type && q->total > 0) {
            bar = (rw - 4) * q->progress / q->total;
            if (bar < 0) bar = 0;
            if (bar > rw - 4) bar = rw - 4;
            fill_rect(pix, pitch, rx + 2, ry + rh - 3, rw - 4, 2, COL_SHADOW,
                      x0, y0, x1, y1);
            fill_rect(pix, pitch, rx + 2, ry + rh - 3, bar, 2, COL_GREEN,
                      x0, y0, x1, y1);
        }
    }
}

static void draw_status(uint8_t *pix, int pitch, const HVWorld *w, int fps)
{
    int x, pcol;
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    fill_rect(pix, pitch, 0, 0, frame_w(), hv_ui.status_h, COL_STATUS, x0, y0, x1, y1);
    fill_rect(pix, pitch, 0, hv_ui.status_h - 1, frame_w(), 1, COL_BLACK, x0, y0, x1, y1);
    x = 4;
    x = draw_text(pix, pitch, x, 6, "OPENHV", COL_WHITE);
    x += 6;
    x = draw_text(pix, pitch, x, 6, "YURUKI", COL_YI);
    x += 6;
    x = draw_char(pix, pitch, x, 6, '$', COL_YELLOW);
    x = draw_int(pix, pitch, x, 6, w->credits, COL_YELLOW);
    x += 6;
    x = draw_text(pix, pitch, x, 6, "PWR ", COL_WHITE);
    pcol = w->power_out >= w->power_use ? COL_GREEN : COL_RED;
    x = draw_int(pix, pitch, x, 6, w->power_out, pcol);
    x = draw_char(pix, pitch, x, 6, '/', COL_WHITE);
    x = draw_int(pix, pitch, x, 6, w->power_use, pcol);
    x += 6;
    x = draw_text(pix, pitch, x, 6, "SEL ", COL_WHITE);
    x = draw_int(pix, pitch, x, 6, hv_world_selected_count(w), COL_WHITE);
    x += 6;
    x = draw_text(pix, pitch, x, 6, "T ", COL_WHITE);
    x = draw_int(pix, pitch, x, 6, w->tick, COL_WHITE);
    x += 6;
    x = draw_text(pix, pitch, x, 6, "M ", COL_WHITE);
    x = draw_int(pix, pitch, x, 6, hv_world_move_count(w), COL_WHITE);
    x += 6;
    x = draw_int(pix, pitch, x, 6, fps, COL_WHITE);
    draw_text(pix, pitch, x, 6, " FPS", COL_WHITE);
}

static int text_room(int y, int limit)
{
    return y + 8 < limit;
}

static void draw_side(uint8_t *pix, int pitch, const HVWorld *w)
{
    int x, y, n, pcol, limit, tab;
    const HVActor *sel;
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    fill_rect(pix, pitch, hv_ui.side_x, hv_ui.side_y, hv_ui.side_w, hv_ui.side_h,
              COL_SIDE, x0, y0, x1, y1);
    fill_rect(pix, pitch, hv_ui.side_x, hv_ui.side_y, 1, hv_ui.side_h, COL_SHADOW,
              x0, y0, x1, y1);
    fill_rect(pix, pitch, frame_w() - 1, hv_ui.side_y, 1, hv_ui.side_h, COL_HILITE,
              x0, y0, x1, y1);
    draw_minimap(pix, pitch, w);

    x = hv_ui.mini_x;
    y = hv_ui.mini_y + hv_ui.mini_size + 4;
    n = hv_prod_tab_count(w->tab);
    limit = hv_ui.tab_y - 2;
    if (n > 0) {
        int ix, iy, iw, ih;
        hv_ui_item_rect(n - 1, n, &ix, &iy, &iw, &ih);
        if (iy - 2 < limit) limit = iy - 2;
    }
    pcol = w->power_out >= w->power_use ? COL_GREEN : COL_RED;
    if (text_room(y, limit)) {
        draw_text(pix, pitch, x, y, "CREDITS", COL_BLACK);
        y += 10;
    }
    if (text_room(y, limit)) {
        draw_char(pix, pitch, x, y, '$', COL_BLACK);
        draw_int(pix, pitch, x + 6, y, w->credits, COL_BLACK);
        y += 10;
    }
    if (text_room(y, limit)) {
        draw_text(pix, pitch, x, y, "POWER", COL_BLACK);
        if (w->power_use > w->power_out)
            draw_text(pix, pitch, x + 36, y, "LOW", COL_RED);
        y += 10;
    }
    if (text_room(y, limit)) {
        int px = draw_int(pix, pitch, x, y, w->power_out, pcol);
        px = draw_char(pix, pitch, px, y, '/', COL_BLACK);
        draw_int(pix, pitch, px, y, w->power_use, pcol);
        y += 10;
    }
    if (text_room(y, limit)) {
        draw_text(pix, pitch, x, y, "SELECT", COL_BLACK);
        y += 10;
    }
    n = hv_world_selected_count(w);
    sel = first_selected(w);
    if (text_room(y, limit)) {
        if (n <= 0) draw_text(pix, pitch, x, y, "NONE", COL_BLACK);
        else if (n == 1 && sel) draw_text(pix, pitch, x, y, type_name(sel->type), COL_BLACK);
        else {
            int tx = draw_int(pix, pitch, x, y, n, COL_BLACK);
            draw_text(pix, pitch, tx + 4, y, "UNITS", COL_BLACK);
        }
        y += 10;
    }
    if (n == 1 && sel && text_room(y, limit)) {
        int hx = draw_text(pix, pitch, x, y, "HP ", COL_BLACK);
        hx = draw_int(pix, pitch, hx, y, sel->hp, COL_BLACK);
        hx = draw_char(pix, pitch, hx, y, '/', COL_BLACK);
        draw_int(pix, pitch, hx, y, sel->hp_max, COL_BLACK);
        y += 10;
    }
    if (w->place_type >= 0 && text_room(y, limit)) {
        draw_text(pix, pitch, x, y, "PLACE", COL_YELLOW);
        y += 10;
    }
    if (text_room(y, limit)) {
        draw_text(pix, pitch, x, y, "G CROSS  H BASE", COL_BLACK);
        y += 10;
    }
    (void)y;
    draw_items(pix, pitch, w);
    for (tab = 0; tab < HV_TAB_COUNT; tab++) {
        int rx, ry, rw, rh;
        hv_ui_tab_rect(tab, &rx, &ry, &rw, &rh);
        draw_tab(pix, pitch, rx, ry, rw, rh, k_tabs[tab], tab == w->tab);
    }
}

static void draw_full(uint8_t *pix, int pitch, const HVWorld *w, int fps)
{
    paint_terrain(pix, pitch, hv_ui.view_x, hv_ui.view_y,
                  hv_ui.view_x, hv_ui.view_y,
                  hv_ui.view_x + hv_ui.view_w, hv_ui.view_y + hv_ui.view_h, w);
    draw_all_actors(pix, pitch, w);
    draw_status(pix, pitch, w, fps);
    draw_side(pix, pitch, w);
}

void hv_render(const HVWorld *w, uint8_t *pix, int pitch, int fps)
{
    if (!w || !pix || pitch < hv_ui.frame_w) return;
    draw_full(pix, pitch, w, fps);
}

/* ---- incremental frame ------------------------------------------------- */

static uint8_t *g_cache;
static int g_cache_w, g_cache_h;
static int g_ready;
static int g_cam_x, g_cam_y;
static int g_tick;
static int g_phase;
static int g_ore;
static unsigned g_side_hash, g_mini_hash, g_stat_hash;
static const uint8_t *g_pix;
static int g_vw, g_vh;

typedef struct HVSnap {
    int32_t px, py;
    int16_t hp;
    uint8_t facing, selected, type, kind, owner, alive;
    int bx, by, bw, bh;
} HVSnap;

static HVSnap g_snap[HV_MAX_ACTORS];
static int g_snap_n;
static int g_mq;
static int g_mqx, g_mqy, g_mqw, g_mqh;

void hv_frame_reset(void)
{
    free(g_cache);
    g_cache = 0;
    g_cache_w = 0;
    g_cache_h = 0;
    g_ready = 0;
    g_pix = 0;
    g_snap_n = 0;
    g_mq = 0;
}

static int ensure_cache(void)
{
    int w = hv_ui.view_w;
    int h = hv_ui.view_h;
    if (w < 1 || h < 1) return 0;
    if (g_cache && g_cache_w == w && g_cache_h == h) return 1;
    free(g_cache);
    g_cache = (uint8_t *)malloc((size_t)w * (size_t)h);
    g_cache_w = w;
    g_cache_h = h;
    if (!g_cache) {
        g_cache_w = 0;
        g_cache_h = 0;
        return 0;
    }
    return 1;
}

static void build_cache(const HVWorld *w)
{
    if (!ensure_cache()) return;
    paint_terrain(g_cache, g_cache_w, 0, 0, 0, 0, g_cache_w, g_cache_h, w);
}

static void blit_cache(uint8_t *pix, int pitch)
{
    int y;
    if (!g_cache) return;
    for (y = 0; y < hv_ui.view_h; y++) {
        memcpy(pix + (hv_ui.view_y + y) * pitch + hv_ui.view_x,
               g_cache + y * g_cache_w, (size_t)hv_ui.view_w);
    }
}

static int rects_hit(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static void push_rect(int *n, int *rx, int *ry, int *rw, int *rh, int maxn,
                      int x, int y, int w, int h)
{
    int i;
    int bw = frame_w();
    int bh = frame_h();
    if (maxn <= 0 || w <= 0 || h <= 0) return;
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x >= bw || y >= bh) return;
    if (x + w > bw) w = bw - x;
    if (y + h > bh) h = bh - y;
    if (w <= 0 || h <= 0) return;
    for (i = 0; i < *n; i++) {
        if (!rects_hit(rx[i] - 1, ry[i] - 1, rw[i] + 2, rh[i] + 2, x, y, w, h))
            continue;
        if (x < rx[i]) {
            rw[i] += rx[i] - x;
            rx[i] = x;
        }
        if (y < ry[i]) {
            rh[i] += ry[i] - y;
            ry[i] = y;
        }
        if (x + w > rx[i] + rw[i]) rw[i] = x + w - rx[i];
        if (y + h > ry[i] + rh[i]) rh[i] = y + h - ry[i];
        return;
    }
    if (*n < maxn) {
        rx[*n] = x;
        ry[*n] = y;
        rw[*n] = w;
        rh[*n] = h;
        (*n)++;
        return;
    }
    for (i = 1; i < *n; i++) {
        int x2 = rx[i] + rw[i];
        int y2 = ry[i] + rh[i];
        if (rx[i] < rx[0]) {
            rw[0] += rx[0] - rx[i];
            rx[0] = rx[i];
        }
        if (ry[i] < ry[0]) {
            rh[0] += ry[0] - ry[i];
            ry[0] = ry[i];
        }
        if (x2 > rx[0] + rw[0]) rw[0] = x2 - rx[0];
        if (y2 > ry[0] + rh[0]) rh[0] = y2 - ry[0];
    }
    if (x < rx[0]) {
        rw[0] += rx[0] - x;
        rx[0] = x;
    }
    if (y < ry[0]) {
        rh[0] += ry[0] - y;
        ry[0] = y;
    }
    if (x + w > rx[0] + rw[0]) rw[0] = x + w - rx[0];
    if (y + h > ry[0] + rh[0]) rh[0] = y + h - ry[0];
    *n = 1;
}

static void actor_bbox(const HVWorld *w, const HVActor *a, int *x, int *y, int *bw, int *bh)
{
    const HVAnim *anim = actor_anim(a->type);
    int cx = hv_ui.view_x + (int)(a->px >> 16) - w->cam_x;
    int cy = hv_ui.view_y + (int)(a->py >> 16) - w->cam_y;
    int aw = anim ? anim->w : 24;
    int ah = anim ? anim->h : 24;
    int fw = (int)a->foot_w * HV_TILE;
    int fh = (int)a->foot_h * HV_TILE;
    if (aw < fw) aw = fw;
    if (ah < fh) ah = fh;
    aw += 16;
    ah += 20;
    *x = cx - aw / 2;
    *y = cy - ah / 2 - 8;
    *bw = aw;
    *bh = ah;
}

static void marquee_box(const HVWorld *w, int *x, int *y, int *bw, int *bh, int *on)
{
    int x0, y0, x1, y1, t;
    *on = w->marquee && w->drag == HV_DRAG_VIEW;
    if (!*on) {
        *x = *y = *bw = *bh = 0;
        return;
    }
    x0 = w->drag_x0;
    y0 = w->drag_y0;
    x1 = w->drag_x1;
    y1 = w->drag_y1;
    if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
    *x = x0;
    *y = y0;
    *bw = x1 - x0 + 1;
    *bh = y1 - y0 + 1;
}

static unsigned mix(unsigned h, unsigned v)
{
    h ^= v;
    h *= 16777619u;
    return h;
}

static unsigned hash_status(const HVWorld *w, int fps)
{
    unsigned h = 2166136261u;
    h = mix(h, (unsigned)w->tick);
    h = mix(h, (unsigned)fps);
    h = mix(h, (unsigned)w->credits);
    h = mix(h, (unsigned)w->power_out);
    h = mix(h, (unsigned)w->power_use);
    h = mix(h, (unsigned)hv_world_selected_count(w));
    h = mix(h, (unsigned)hv_world_move_count(w));
    return h;
}

static unsigned hash_side(const HVWorld *w)
{
    unsigned h = 2166136261u;
    int t, i;
    const HVActor *sel = first_selected(w);
    h = mix(h, (unsigned)w->credits);
    h = mix(h, (unsigned)w->power_out);
    h = mix(h, (unsigned)w->power_use);
    h = mix(h, (unsigned)hv_world_selected_count(w));
    h = mix(h, (unsigned)w->tab);
    h = mix(h, (unsigned)w->place_type);
    h = mix(h, (unsigned)w->haul_cargo);
    if (sel) {
        h = mix(h, sel->type);
        h = mix(h, (unsigned)sel->hp);
    }
    for (t = 0; t < HV_TAB_COUNT; t++) {
        const HVQueue *q = &w->queue[t];
        h = mix(h, q->n);
        h = mix(h, (unsigned)q->progress);
        h = mix(h, (unsigned)q->total);
        for (i = 0; i < q->n; i++) h = mix(h, q->type[i]);
    }
    return h;
}

static unsigned hash_mini(const HVWorld *w)
{
    unsigned h = 2166136261u;
    int i;
    h = mix(h, (unsigned)w->cam_x);
    h = mix(h, (unsigned)w->cam_y);
    h = mix(h, (unsigned)w->ore_seq);
    h = mix(h, (unsigned)hv_ui.view_w);
    h = mix(h, (unsigned)hv_ui.view_h);
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        h = mix(h, (unsigned)(a->px >> 16));
        h = mix(h, (unsigned)(a->py >> 16));
        h = mix(h, a->owner);
        h = mix(h, a->kind);
    }
    return h;
}

static int snap_changed(const HVSnap *s, const HVActor *a)
{
    if (!s->alive) return 1;
    if (s->px != a->px || s->py != a->py) return 1;
    if (s->hp != a->hp || s->facing != a->facing || s->selected != a->selected) return 1;
    if (s->type != a->type || s->kind != a->kind || s->owner != a->owner) return 1;
    return 0;
}

static void save_snaps(const HVWorld *w)
{
    int i, n = w->actor_count;
    if (n > HV_MAX_ACTORS) n = HV_MAX_ACTORS;
    for (i = 0; i < n; i++) {
        const HVActor *a = &w->actors[i];
        HVSnap *s = &g_snap[i];
        s->px = a->px;
        s->py = a->py;
        s->hp = a->hp;
        s->facing = a->facing;
        s->selected = a->selected;
        s->type = a->type;
        s->kind = a->kind;
        s->owner = a->owner;
        s->alive = 1;
        actor_bbox(w, a, &s->bx, &s->by, &s->bw, &s->bh);
    }
    for (; i < g_snap_n; i++) g_snap[i].alive = 0;
    g_snap_n = n;
    marquee_box(w, &g_mqx, &g_mqy, &g_mqw, &g_mqh, &g_mq);
}

static void restore_rect(uint8_t *pix, int pitch, int x, int y, int w, int h)
{
    int x0 = x;
    int y0 = y;
    int x1 = x + w;
    int y1 = y + h;
    int vx0 = hv_ui.view_x;
    int vy0 = hv_ui.view_y;
    int vx1 = vx0 + hv_ui.view_w;
    int vy1 = vy0 + hv_ui.view_h;
    int yy;
    if (x0 < vx0) x0 = vx0;
    if (y0 < vy0) y0 = vy0;
    if (x1 > vx1) x1 = vx1;
    if (y1 > vy1) y1 = vy1;
    if (x0 >= x1 || y0 >= y1 || !g_cache) return;
    for (yy = y0; yy < y1; yy++) {
        memcpy(pix + yy * pitch + x0,
               g_cache + (yy - vy0) * g_cache_w + (x0 - vx0),
               (size_t)(x1 - x0));
    }
}

static void refresh_tile(const HVWorld *w, int tx, int ty)
{
    int sx, sy;
    if (!g_cache) return;
    sx = tx * HV_TILE - w->cam_x;
    sy = ty * HV_TILE - w->cam_y;
    paint_tile(g_cache, g_cache_w, 0, 0, 0, 0, g_cache_w, g_cache_h, w, tx, ty);
    (void)sx;
    (void)sy;
}

int hv_frame(uint8_t *pix, int pitch, const HVWorld *w, int fps,
             int *rx, int *ry, int *rw, int *rh, int max_rects)
{
    int n = 0;
    int full;
    unsigned sh, mh, th;
    if (!w || !pix || !rx || !ry || !rw || !rh || max_rects <= 0) return 0;
    if (pitch < hv_ui.frame_w) return 0;

    full = !g_ready || g_pix != pix || w->tick < g_tick ||
           g_vw != hv_ui.view_w || g_vh != hv_ui.view_h || !g_cache;
    if (full) {
        build_cache(w);
        draw_full(pix, pitch, w, fps);
        g_ready = g_cache != 0;
        g_pix = pix;
        g_vw = hv_ui.view_w;
        g_vh = hv_ui.view_h;
        g_cam_x = w->cam_x;
        g_cam_y = w->cam_y;
        g_tick = w->tick;
        g_phase = w->tick >> 3;
        g_ore = w->ore_seq;
        g_stat_hash = hash_status(w, fps);
        g_side_hash = hash_side(w);
        g_mini_hash = hash_mini(w);
        save_snaps(w);
        push_rect(&n, rx, ry, rw, rh, max_rects, 0, 0, frame_w(), hv_ui.status_h);
        push_rect(&n, rx, ry, rw, rh, max_rects, hv_ui.view_x, hv_ui.view_y,
                  hv_ui.view_w, hv_ui.view_h);
        push_rect(&n, rx, ry, rw, rh, max_rects, hv_ui.side_x, hv_ui.side_y,
                  hv_ui.side_w, hv_ui.side_h);
        return n;
    }

    if (w->cam_x != g_cam_x || w->cam_y != g_cam_y) {
        build_cache(w);
        blit_cache(pix, pitch);
        draw_all_actors(pix, pitch, w);
        push_rect(&n, rx, ry, rw, rh, max_rects, hv_ui.view_x, hv_ui.view_y,
                  hv_ui.view_w, hv_ui.view_h);
        g_cam_x = w->cam_x;
        g_cam_y = w->cam_y;
        g_phase = w->tick >> 3;
        g_ore = w->ore_seq;
    } else {
        int vx[24], vy[24], vw[24], vh[24], vn = 0;
        int i, lim, phase, on, mx, my, mw, mh;
        phase = w->tick >> 3;
        if (phase != g_phase) {
            int tx0, ty0, tx1, ty1, tx, ty;
            tile_range(w, &tx0, &ty0, &tx1, &ty1);
            for (ty = ty0; ty < ty1; ty++) {
                for (tx = tx0; tx < tx1; tx++) {
                    if (hv_map_kind_at(&w->map, tx, ty) != HV_TILE_WATER) continue;
                    refresh_tile(w, tx, ty);
                    push_rect(&vn, vx, vy, vw, vh, 24,
                              hv_ui.view_x + tx * HV_TILE - w->cam_x,
                              hv_ui.view_y + ty * HV_TILE - w->cam_y,
                              HV_TILE, HV_TILE);
                }
            }
            g_phase = phase;
        }
        if (w->ore_seq != g_ore) {
            refresh_tile(w, w->ore_tx, w->ore_ty);
            push_rect(&vn, vx, vy, vw, vh, 24,
                      hv_ui.view_x + w->ore_tx * HV_TILE - w->cam_x,
                      hv_ui.view_y + w->ore_ty * HV_TILE - w->cam_y,
                      HV_TILE, HV_TILE);
            g_ore = w->ore_seq;
        }
        lim = w->actor_count > g_snap_n ? w->actor_count : g_snap_n;
        if (lim > HV_MAX_ACTORS) lim = HV_MAX_ACTORS;
        for (i = 0; i < lim; i++) {
            int alive = i < w->actor_count;
            if (!alive && !g_snap[i].alive) continue;
            if (!alive) {
                push_rect(&vn, vx, vy, vw, vh, 24,
                          g_snap[i].bx, g_snap[i].by, g_snap[i].bw, g_snap[i].bh);
                continue;
            }
            if (snap_changed(&g_snap[i], &w->actors[i])) {
                int bx, by, bw, bh;
                if (g_snap[i].alive)
                    push_rect(&vn, vx, vy, vw, vh, 24,
                              g_snap[i].bx, g_snap[i].by, g_snap[i].bw, g_snap[i].bh);
                actor_bbox(w, &w->actors[i], &bx, &by, &bw, &bh);
                push_rect(&vn, vx, vy, vw, vh, 24, bx, by, bw, bh);
            }
        }
        marquee_box(w, &mx, &my, &mw, &mh, &on);
        if (on != g_mq || (on && (mx != g_mqx || my != g_mqy || mw != g_mqw || mh != g_mqh))) {
            if (g_mq)
                push_rect(&vn, vx, vy, vw, vh, 24, g_mqx, g_mqy, g_mqw, g_mqh);
            if (on)
                push_rect(&vn, vx, vy, vw, vh, 24, mx, my, mw, mh);
        }
        if (vn > 0) {
            for (i = 0; i < vn; i++) {
                restore_rect(pix, pitch, vx[i], vy[i], vw[i], vh[i]);
                push_rect(&n, rx, ry, rw, rh, max_rects, vx[i], vy[i], vw[i], vh[i]);
            }
            draw_all_actors(pix, pitch, w);
        }
    }

    th = hash_status(w, fps);
    sh = hash_side(w);
    mh = hash_mini(w);
    if (th != g_stat_hash) {
        draw_status(pix, pitch, w, fps);
        push_rect(&n, rx, ry, rw, rh, max_rects, 0, 0, frame_w(), hv_ui.status_h);
        g_stat_hash = th;
    }
    if (sh != g_side_hash) {
        draw_side(pix, pitch, w);
        push_rect(&n, rx, ry, rw, rh, max_rects, hv_ui.side_x, hv_ui.side_y,
                  hv_ui.side_w, hv_ui.side_h);
        g_side_hash = sh;
        g_mini_hash = mh;
    } else if (mh != g_mini_hash) {
        draw_minimap(pix, pitch, w);
        push_rect(&n, rx, ry, rw, rh, max_rects, hv_ui.mini_x - 1, hv_ui.mini_y - 1,
                  hv_ui.mini_size + 2, hv_ui.mini_size + 2);
        g_mini_hash = mh;
    }
    g_tick = w->tick;
    save_snaps(w);
    return n;
}
