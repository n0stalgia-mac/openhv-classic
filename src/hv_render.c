/* OpenHV Classic — GPLv3. 8-bit indexed blitter and Classic chrome. */
#include "hv_render.h"
#include "hv_map.h"
#include "generated_assets.h"

/* ASCII 32..90, 5x7. Bit 4 of each row is the leftmost pixel. */
static const uint8_t k_font[59][7] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, /*   */
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}, /* ! */
    {0x0A, 0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00}, /* " */
    {0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A}, /* # */
    {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04}, /* $ */
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}, /* % */
    {0x08, 0x14, 0x14, 0x08, 0x15, 0x12, 0x0D}, /* & */
    {0x04, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00}, /* ' */
    {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}, /* ( */
    {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}, /* ) */
    {0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00}, /* * */
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}, /* + */
    {0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08}, /* , */
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}, /* - */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x04}, /* . */
    {0x01, 0x02, 0x04, 0x04, 0x08, 0x10, 0x10}, /* / */
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, /* 0 */
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}, /* 1 */
    {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F}, /* 2 */
    {0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E}, /* 3 */
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, /* 4 */
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}, /* 5 */
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, /* 6 */
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, /* 7 */
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, /* 8 */
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}, /* 9 */
    {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00}, /* : */
    {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x08}, /* ; */
    {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}, /* < */
    {0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00, 0x00}, /* = */
    {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}, /* > */
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}, /* ? */
    {0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E}, /* @ */
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, /* A */
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, /* B */
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, /* C */
    {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E}, /* D */
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, /* E */
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}, /* F */
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, /* G */
    {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, /* H */
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, /* I */
    {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}, /* J */
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, /* K */
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}, /* L */
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, /* M */
    {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}, /* N */
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, /* O */
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}, /* P */
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, /* Q */
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}, /* R */
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, /* S */
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, /* T */
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, /* U */
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}, /* V */
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}, /* W */
    {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}, /* X */
    {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}, /* Y */
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}  /* Z */
};

/* Green ramp 63..48 (bright to dark) retargeted onto palette ramps.
   Yuruki: blue/cyan 95..80. Synapol: red/orange 15..2, with the two
   extra green steps pinned to the bright and dark ends of that ramp. */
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
    COL_IRON = 73
};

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

static void fill_rect(uint8_t *pix, int pitch, int x, int y, int w, int h, int c)
{
    int yy, xx;
    if (w <= 0 || h <= 0) return;
    for (yy = y; yy < y + h; yy++) {
        uint8_t *row;
        if ((unsigned)yy >= (unsigned)HV_SCREEN_H) continue;
        row = pix + yy * pitch;
        for (xx = x; xx < x + w; xx++) {
            if ((unsigned)xx >= (unsigned)HV_SCREEN_W) continue;
            row[xx] = (uint8_t)c;
        }
    }
}

static void frame_rect(uint8_t *pix, int pitch, int x, int y, int w, int h, int c)
{
    if (w <= 0 || h <= 0) return;
    fill_rect(pix, pitch, x, y, w, 1, c);
    fill_rect(pix, pitch, x, y + h - 1, w, 1, c);
    fill_rect(pix, pitch, x, y, 1, h, c);
    fill_rect(pix, pitch, x + w - 1, y, 1, h, c);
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
                 int dx, int dy, int owner,
                 int x0, int y0, int x1, int y1)
{
    const uint8_t *src;
    int fw, fh, y, row_bytes;
    if (!anim || anim->w <= 0 || anim->h <= 0 || anim->frames <= 0) return;
    fw = anim->w;
    fh = anim->h;
    if (frame < 0) frame = 0;
    if (frame >= anim->frames) frame %= anim->frames;
    src = anim->pix + (frame * fw * fh);
    row_bytes = fw;
    if (dx >= x0 && dy >= y0 && dx + fw <= x1 && dy + fh <= y1) {
        for (y = 0; y < fh; y++)
            blit_span(pix + (dy + y) * pitch + dx, src + y * row_bytes, fw, owner);
        return;
    }
    for (y = 0; y < fh; y++) {
        int sy = dy + y;
        int x_start = 0;
        int x_end = fw;
        int sx0;
        if (sy < y0 || sy >= y1) continue;
        if (dx < x0) x_start = x0 - dx;
        if (dx + fw > x1) x_end = x1 - dx;
        if (x_start >= x_end) continue;
        sx0 = dx + x_start;
        blit_span(pix + sy * pitch + sx0, src + y * row_bytes + x_start,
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
    default: return &hv_anim_mbt;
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

static int draw_char(uint8_t *pix, int pitch, int x, int y, int ch, int col)
{
    const uint8_t *g;
    int row, bit;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch < 32 || ch > 'Z') return x + 6;
    g = k_font[ch - 32];
    for (row = 0; row < 7; row++) {
        uint8_t bits = g[row];
        for (bit = 0; bit < 5; bit++) {
            if (bits & (0x10 >> bit))
                fill_rect(pix, pitch, x + bit, y + row, 1, 1, col);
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
        draw_char(pix, pitch, x, y, buf[i], col);
        x += 6;
    }
    return x;
}

static void draw_terrain(uint8_t *pix, int pitch, const HVWorld *w)
{
    int x0 = w->cam_x / HV_TILE;
    int y0 = w->cam_y / HV_TILE;
    int x1 = (w->cam_x + HV_VIEW_W + HV_TILE - 1) / HV_TILE;
    int y1 = (w->cam_y + HV_VIEW_H + HV_TILE - 1) / HV_TILE;
    int tx, ty;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > HV_MAP_W) x1 = HV_MAP_W;
    if (y1 > HV_MAP_H) y1 = HV_MAP_H;
    for (ty = y0; ty < y1; ty++) {
        for (tx = x0; tx < x1; tx++) {
            int kind = hv_map_kind_at(&w->map, tx, ty);
            int var = hv_map_var_at(&w->map, tx, ty);
            int res = hv_map_res_at(&w->map, tx, ty);
            const HVAnim *anim = terrain_anim(kind);
            int frame = var;
            int sx = HV_VIEW_X + tx * HV_TILE - w->cam_x;
            int sy = HV_VIEW_Y + ty * HV_TILE - w->cam_y;
            if (kind == HV_TILE_WATER)
                frame = var + ((w->tick >> 3) & 1);
            blit(pix, pitch, anim, frame, sx, sy, -1,
                 HV_VIEW_X, HV_VIEW_Y, HV_VIEW_X + HV_VIEW_W, HV_VIEW_Y + HV_VIEW_H);
            if (res == HV_RES_GOLD || res == HV_RES_IRON) {
                const HVAnim *ore = res == HV_RES_GOLD ? &hv_anim_gold : &hv_anim_iron;
                blit(pix, pitch, ore, hv_map_res_var_at(&w->map, tx, ty), sx, sy, -1,
                     HV_VIEW_X, HV_VIEW_Y, HV_VIEW_X + HV_VIEW_W, HV_VIEW_Y + HV_VIEW_H);
            }
        }
    }
}

static int actor_key(const HVActor *a)
{
    int bottom = (int)(a->py >> 16) + ((int)a->foot_h * HV_TILE) / 2;
    return bottom * 2 + (a->kind == HV_KIND_UNIT ? 1 : 0);
}

static void draw_one_actor(uint8_t *pix, int pitch, const HVWorld *w, const HVActor *a)
{
    const HVAnim *anim = actor_anim(a->type);
    int cx = HV_VIEW_X + (int)(a->px >> 16) - w->cam_x;
    int cy = HV_VIEW_Y + (int)(a->py >> 16) - w->cam_y;
    int frame = 0;
    int dx, dy;
    if (a->kind == HV_KIND_UNIT) frame = a->facing & 7;
    dx = cx - anim->w / 2;
    dy = cy - anim->h / 2;
    blit(pix, pitch, anim, frame, dx, dy, a->owner,
         HV_VIEW_X, HV_VIEW_Y, HV_VIEW_X + HV_VIEW_W, HV_VIEW_Y + HV_VIEW_H);
    if (a->kind == HV_KIND_UNIT && anim->frames >= 16) {
        blit(pix, pitch, anim, 8 + (a->facing & 7), dx, dy, a->owner,
             HV_VIEW_X, HV_VIEW_Y, HV_VIEW_X + HV_VIEW_W, HV_VIEW_Y + HV_VIEW_H);
    }
}

static void draw_bracket(uint8_t *pix, int pitch, int x, int y, int w, int h, int c)
{
    int arm = 6;
    if (arm > w) arm = w;
    if (arm > h) arm = h;
    fill_rect(pix, pitch, x, y, arm, 1, c);
    fill_rect(pix, pitch, x + w - arm, y, arm, 1, c);
    fill_rect(pix, pitch, x, y + h - 1, arm, 1, c);
    fill_rect(pix, pitch, x + w - arm, y + h - 1, arm, 1, c);
    fill_rect(pix, pitch, x, y, 1, arm, c);
    fill_rect(pix, pitch, x + w - 1, y, 1, arm, c);
    fill_rect(pix, pitch, x, y + h - arm, 1, arm, c);
    fill_rect(pix, pitch, x + w - 1, y + h - arm, 1, arm, c);
}

static void draw_bars(uint8_t *pix, int pitch, const HVWorld *w)
{
    int i;
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        int cx, cy, bw, bh, bx, by, inner, fill, col, pct;
        if (a->kind != HV_KIND_UNIT && !a->selected) continue;
        cx = HV_VIEW_X + (int)(a->px >> 16) - w->cam_x;
        cy = HV_VIEW_Y + (int)(a->py >> 16) - w->cam_y;
        bw = a->kind == HV_KIND_BLDG ? (int)a->foot_w * HV_TILE : 24;
        bh = a->kind == HV_KIND_BLDG ? (int)a->foot_h * HV_TILE : 22;
        bx = cx - bw / 2;
        by = cy - bh / 2;
        if (bx > HV_VIEW_X + HV_VIEW_W || by > HV_VIEW_Y + HV_VIEW_H) continue;
        if (bx + bw < HV_VIEW_X || by + bh < HV_VIEW_Y) continue;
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
        fill_rect(pix, pitch, cx - inner / 2 - 1, by - 6, inner + 2, 4, COL_BLACK);
        fill_rect(pix, pitch, cx - inner / 2, by - 5, fill, 2, col);
    }
}

static void draw_marquee(uint8_t *pix, int pitch, const HVWorld *w)
{
    int x0, y0, x1, y1, t, x, y;
    if (!w->marquee || w->drag != HV_DRAG_VIEW) return;
    x0 = w->drag_x0;
    y0 = w->drag_y0;
    x1 = w->drag_x1;
    y1 = w->drag_y1;
    if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
    if (x0 < HV_VIEW_X) x0 = HV_VIEW_X;
    if (y0 < HV_VIEW_Y) y0 = HV_VIEW_Y;
    if (x1 >= HV_VIEW_X + HV_VIEW_W) x1 = HV_VIEW_X + HV_VIEW_W - 1;
    if (y1 >= HV_VIEW_Y + HV_VIEW_H) y1 = HV_VIEW_Y + HV_VIEW_H - 1;
    if (x1 < x0 || y1 < y0) return;
    for (x = x0; x <= x1; x++) {
        if ((x + y0) & 1) fill_rect(pix, pitch, x, y0, 1, 1, COL_WHITE);
        if ((x + y1) & 1) fill_rect(pix, pitch, x, y1, 1, 1, COL_WHITE);
    }
    for (y = y0; y <= y1; y++) {
        if ((x0 + y) & 1) fill_rect(pix, pitch, x0, y, 1, 1, COL_WHITE);
        if ((x1 + y) & 1) fill_rect(pix, pitch, x1, y, 1, 1, COL_WHITE);
    }
}

static void draw_minimap(uint8_t *pix, int pitch, const HVWorld *w)
{
    int tx, ty, i;
    int mx, my, mw, mh;
    fill_rect(pix, pitch, HV_MINI_X - 1, HV_MINI_Y - 1, HV_MINI_SIZE + 2, HV_MINI_SIZE + 2, COL_BLACK);
    for (ty = 0; ty < HV_MAP_H; ty++) {
        for (tx = 0; tx < HV_MAP_W; tx++) {
            int c = mini_color(hv_map_kind_at(&w->map, tx, ty));
            int res = hv_map_res_at(&w->map, tx, ty);
            if (res == HV_RES_GOLD) c = COL_GOLD;
            else if (res == HV_RES_IRON) c = COL_IRON;
            fill_rect(pix, pitch, HV_MINI_X + tx * HV_MINI_SCALE,
                      HV_MINI_Y + ty * HV_MINI_SCALE, HV_MINI_SCALE, HV_MINI_SCALE, c);
        }
    }
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        int c = a->owner == HV_OWNER_SC ? COL_RED : 92;
        int ax = HV_MINI_X + (int)a->tile_x * HV_MINI_SCALE;
        int ay = HV_MINI_Y + (int)a->tile_y * HV_MINI_SCALE;
        int aw = (int)a->foot_w * HV_MINI_SCALE;
        int ah = (int)a->foot_h * HV_MINI_SCALE;
        if (a->kind == HV_KIND_UNIT) {
            ax = HV_MINI_X + ((int)(a->px >> 16) * HV_MINI_SCALE) / HV_TILE;
            ay = HV_MINI_Y + ((int)(a->py >> 16) * HV_MINI_SCALE) / HV_TILE;
            aw = 2;
            ah = 2;
        }
        fill_rect(pix, pitch, ax, ay, aw, ah, c);
    }
    mx = HV_MINI_X + w->cam_x * HV_MINI_SCALE / HV_TILE;
    my = HV_MINI_Y + w->cam_y * HV_MINI_SCALE / HV_TILE;
    mw = HV_VIEW_W * HV_MINI_SCALE / HV_TILE;
    mh = HV_VIEW_H * HV_MINI_SCALE / HV_TILE;
    if (mx < HV_MINI_X) mx = HV_MINI_X;
    if (my < HV_MINI_Y) my = HV_MINI_Y;
    if (mx + mw > HV_MINI_X + HV_MINI_SIZE) mw = HV_MINI_X + HV_MINI_SIZE - mx;
    if (my + mh > HV_MINI_Y + HV_MINI_SIZE) mh = HV_MINI_Y + HV_MINI_SIZE - my;
    frame_rect(pix, pitch, mx, my, mw, mh, COL_WHITE);
}

static void draw_tab(uint8_t *pix, int pitch, int x, int y, int w, int h, const char *label)
{
    fill_rect(pix, pitch, x, y, w, h, COL_TAB);
    fill_rect(pix, pitch, x, y, w, 1, COL_HILITE);
    fill_rect(pix, pitch, x, y, 1, h, COL_HILITE);
    fill_rect(pix, pitch, x, y + h - 1, w, 1, COL_SHADOW);
    fill_rect(pix, pitch, x + w - 1, y, 1, h, COL_SHADOW);
    draw_text(pix, pitch, x + 4, y + 4, label, COL_BLACK);
}

static int count_selected(const HVWorld *w)
{
    int i, n = 0;
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        if (a->kind == HV_KIND_UNIT && a->owner == HV_OWNER_YI && a->selected) n++;
    }
    return n;
}

static const HVActor *first_selected(const HVWorld *w)
{
    int i;
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        if (a->kind == HV_KIND_UNIT && a->owner == HV_OWNER_YI && a->selected) return a;
    }
    return 0;
}

static void draw_chrome(uint8_t *pix, int pitch, const HVWorld *w, int fps)
{
    int x, n, pcol;
    const HVActor *sel;
    fill_rect(pix, pitch, 0, 0, HV_SCREEN_W, HV_STATUS_H, COL_STATUS);
    fill_rect(pix, pitch, 0, HV_STATUS_H - 1, HV_SCREEN_W, 1, COL_BLACK);
    x = 6;
    x = draw_text(pix, pitch, x, 6, "OPENHV", COL_WHITE);
    x += 8;
    x = draw_text(pix, pitch, x, 6, "YURUKI", 92);
    x += 8;
    x = draw_char(pix, pitch, x, 6, '$', COL_YELLOW);
    x = draw_int(pix, pitch, x, 6, w->credits, COL_YELLOW);
    x += 8;
    x = draw_text(pix, pitch, x, 6, "PWR ", COL_WHITE);
    pcol = w->power_out >= w->power_use ? COL_GREEN : COL_RED;
    x = draw_int(pix, pitch, x, 6, w->power_out, pcol);
    x = draw_char(pix, pitch, x, 6, '/', COL_WHITE);
    x = draw_int(pix, pitch, x, 6, w->power_use, pcol);
    x += 8;
    x = draw_text(pix, pitch, x, 6, "SEL ", COL_WHITE);
    x = draw_int(pix, pitch, x, 6, count_selected(w), COL_WHITE);
    x += 8;
    x = draw_int(pix, pitch, x, 6, fps, COL_WHITE);
    draw_text(pix, pitch, x, 6, " FPS", COL_WHITE);

    fill_rect(pix, pitch, HV_SIDE_X, HV_SIDE_Y, HV_SIDE_W, HV_SIDE_H, COL_SIDE);
    fill_rect(pix, pitch, HV_SIDE_X, HV_SIDE_Y, 1, HV_SIDE_H, COL_SHADOW);
    fill_rect(pix, pitch, HV_SCREEN_W - 1, HV_SIDE_Y, 1, HV_SIDE_H, COL_HILITE);
    draw_minimap(pix, pitch, w);

    x = HV_MINI_X;
    draw_text(pix, pitch, x, 180, "CREDITS", COL_BLACK);
    draw_char(pix, pitch, x, 190, '$', COL_BLACK);
    draw_int(pix, pitch, x + 6, 190, w->credits, COL_BLACK);
    draw_text(pix, pitch, x, 206, "POWER", COL_BLACK);
    x = draw_int(pix, pitch, HV_MINI_X, 216, w->power_out, pcol);
    x = draw_char(pix, pitch, x, 216, '/', COL_BLACK);
    draw_int(pix, pitch, x, 216, w->power_use, pcol);

    draw_text(pix, pitch, HV_MINI_X, 232, "SELECT", COL_BLACK);
    n = count_selected(w);
    sel = first_selected(w);
    if (n <= 0) {
        draw_text(pix, pitch, HV_MINI_X, 244, "NONE", COL_BLACK);
    } else if (n == 1 && sel) {
        int hx;
        draw_text(pix, pitch, HV_MINI_X, 244, type_name(sel->type), COL_BLACK);
        hx = draw_text(pix, pitch, HV_MINI_X, 256, "HP ", COL_BLACK);
        hx = draw_int(pix, pitch, hx, 256, sel->hp, COL_BLACK);
        hx = draw_char(pix, pitch, hx, 256, '/', COL_BLACK);
        draw_int(pix, pitch, hx, 256, sel->hp_max, COL_BLACK);
    } else {
        x = draw_int(pix, pitch, HV_MINI_X, 244, n, COL_BLACK);
        draw_text(pix, pitch, x + 4, 244, "UNITS", COL_BLACK);
    }

    draw_text(pix, pitch, HV_MINI_X, 278, "ORDERS", COL_BLACK);
    draw_text(pix, pitch, HV_MINI_X, 290, "G CROSSROADS", COL_BLACK);
    draw_text(pix, pitch, HV_MINI_X, 300, "H BASE", COL_BLACK);
    draw_text(pix, pitch, HV_MINI_X, 310, "E ENEMY", COL_BLACK);

    draw_tab(pix, pitch, 488, 392, 70, 18, "BLDG");
    draw_tab(pix, pitch, 562, 392, 70, 18, "DEF");
    draw_tab(pix, pitch, 488, 414, 70, 18, "VEH");
    draw_tab(pix, pitch, 562, 414, 70, 18, "INF");
}

void hv_render(const HVWorld *w, uint8_t *pix, int pitch, int fps)
{
    int order[HV_MAX_ACTORS];
    int n, i, j;
    if (!w || !pix || pitch < HV_SCREEN_W) return;
    fill_rect(pix, pitch, 0, HV_VIEW_Y, HV_VIEW_W, HV_VIEW_H, COL_BACK);
    draw_terrain(pix, pitch, w);
    n = w->actor_count;
    if (n > HV_MAX_ACTORS) n = HV_MAX_ACTORS;
    for (i = 0; i < n; i++) order[i] = i;
    for (i = 1; i < n; i++) {
        int key = order[i];
        int ks = actor_key(&w->actors[key]);
        j = i;
        while (j > 0 && actor_key(&w->actors[order[j - 1]]) > ks) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = key;
    }
    for (i = 0; i < n; i++)
        draw_one_actor(pix, pitch, w, &w->actors[order[i]]);
    draw_bars(pix, pitch, w);
    draw_marquee(pix, pitch, w);
    draw_chrome(pix, pitch, w, fps);
}
