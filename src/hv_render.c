/* OpenHV Classic — GPLv3. 8-bit indexed blitter and Classic chrome.
   The Mac shell keeps one offscreen frame and calls hv_frame, which
   repaints dirty rectangles from a terrain cache. hv_render paints a
   full frame for the host tests. Inner loops write pixels directly. */
#include "hv_render.h"
#include "hv_map.h"
#include "hv_world.h"
#include "hv_prof.h"
#include "generated_assets.h"

#include <stdlib.h>
#include <string.h>

#ifdef HV_PROF
int hv_prof_blits;
int hv_prof_actor_draws;
int hv_prof_bar_passes;
int hv_prof_span_px;
int hv_prof_restore_px;
#endif

/* noinline keeps the 68030's 256-byte instruction cache on the copy.
   GCC must not rewrite the byte loops as memcpy: that is a call per run. */
#if defined(__GNUC__) && !defined(__clang__)
#define HV_NOINLINE __attribute__((noinline))
#define HV_BYTELOOP __attribute__((noinline, optimize("no-tree-loop-distribute-patterns")))
#else
#define HV_NOINLINE __attribute__((noinline))
#define HV_BYTELOOP __attribute__((noinline))
#endif

/* y and pitch both fit in 16 bits (rowBytes is masked to 14). A 32-bit
   multiply is a libgcc call on this compiler and evicts the blitter. */
static int mul_pitch(int y, int pitch)
{
#if defined(__m68k__)
    unsigned r;
    if (y <= 0 || pitch <= 0) return 0;
    __asm__("mulu.w %2, %0" : "=d"(r) : "0"((unsigned)y), "d"((unsigned)pitch));
    return (int)r;
#else
    if (y <= 0 || pitch <= 0) return 0;
    return y * pitch;
#endif
}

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

HV_BYTELOOP
static void fill_rect(uint8_t *pix, int pitch, int x, int y, int w, int h, int c,
                      int x0, int y0, int x1, int y1)
{
    int yy;
    uint8_t *row;
    uint8_t b;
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
    row = pix + mul_pitch(y, pitch) + x;
    b = (uint8_t)c;
    for (yy = 0; yy < h; yy++) {
        int n = w;
        uint8_t *d = row;
        while (n--) *d++ = b;
        row += pitch;
    }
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

/* Faction ramps indexed by palette index minus 48. Sixteen bytes stay
   in the 68030 data cache; a 256-byte table would evict the sprite. */
static uint8_t g_ramp_yi[16];
static uint8_t g_ramp_sc[16];
static int g_ramp_ready;

static void prep_ramp(void)
{
    int i;
    if (g_ramp_ready) return;
    for (i = 0; i < 16; i++) {
        g_ramp_yi[i] = k_yi_ramp[15 - i];
        g_ramp_sc[i] = k_sc_ramp[15 - i];
    }
    g_ramp_ready = 1;
}

/* One solid run of opaque pixels. Faction colours are baked into a
   side copy of the sheet, so a run is a plain copy: no per-pixel
   test and no 16-byte ramp lookup on the IIx. */
typedef struct HVRun {
    uint8_t x, n;
} HVRun;

typedef struct HVRow {
    uint16_t off;
    uint8_t nruns;
} HVRow;

typedef struct HVSpanSet {
    const HVAnim *anim;
    const HVRow *rows;
    uint16_t ramp_bits;
    uint8_t *alt[2];
    /* Body+turret already composited, 8 facings. Shared run table:
       recolouring never turns an opaque pixel clear. */
    uint8_t *stack[2];
    const HVRow *stack_rows;
} HVSpanSet;

static HVRun g_runs[4096];
static int g_run_n;
static HVRow g_rows[3072];
static int g_row_n;
static HVSpanSet g_spans[24];
static int g_span_n;

static int pix_ramp(unsigned c)
{
    return c >= 48u && c <= 63u;
}

HV_NOINLINE
static const HVSpanSet *spans_for(const HVAnim *anim)
{
    int i, f, y, rows;
    int run_save, row_save;
    HVRow *base;
    for (i = 0; i < g_span_n; i++) {
        if (g_spans[i].anim == anim) return &g_spans[i];
    }
    if (!anim || anim->w < 1 || anim->h < 1 || anim->frames < 1) return 0;
    if (anim->w > 255 || anim->frames > 16) return 0;
    rows = anim->frames * anim->h;
    if (g_span_n >= 24 || g_row_n + rows > 3072) return 0;
    run_save = g_run_n;
    row_save = g_row_n;
    base = g_rows + g_row_n;
    g_spans[g_span_n].anim = anim;
    g_spans[g_span_n].rows = base;
    g_spans[g_span_n].ramp_bits = 0;
    g_spans[g_span_n].alt[0] = 0;
    g_spans[g_span_n].alt[1] = 0;
    g_spans[g_span_n].stack[0] = 0;
    g_spans[g_span_n].stack[1] = 0;
    g_spans[g_span_n].stack_rows = 0;
    for (f = 0; f < anim->frames; f++) {
        const uint8_t *src = anim->pix + f * anim->w * anim->h;
        for (y = 0; y < anim->h; y++) {
            const uint8_t *row = src + y * anim->w;
            int x = 0;
            int count = 0;
            HVRow *dst = &base[f * anim->h + y];
            dst->off = (uint16_t)g_run_n;
            while (x < anim->w) {
                int start, n;
                while (x < anim->w && row[x] == 0) x++;
                if (x >= anim->w) break;
                if (g_run_n >= (int)(sizeof g_runs / sizeof g_runs[0])) {
                    g_run_n = run_save;
                    g_row_n = row_save;
                    return 0;
                }
                start = x;
                n = 0;
                while (x < anim->w && row[x] && n < 255) {
                    if (pix_ramp(row[x]))
                        g_spans[g_span_n].ramp_bits =
                            (uint16_t)(g_spans[g_span_n].ramp_bits | (uint16_t)(1u << f));
                    x++;
                    n++;
                }
                g_runs[g_run_n].x = (uint8_t)start;
                g_runs[g_run_n].n = (uint8_t)n;
                g_run_n++;
                count++;
            }
            dst->nruns = (uint8_t)count;
        }
    }
    g_row_n += rows;
    return &g_spans[g_span_n++];
}

/* No run table (sheet wider than the cache). Still skips clear pixels. */
static void blit_span(uint8_t *dst, const uint8_t *src, int n, const uint8_t *ramp)
{
    while (n > 0) {
        uint8_t c = *src++;
        if (c) {
            if (ramp) {
                unsigned slot = (unsigned)c - 48u;
                if (slot < 16u) c = ramp[slot];
            }
            *dst = c;
        }
        dst++;
        n--;
    }
}

/* Faction sheet, same geometry as the source so the run table still
   applies. Built once; the marching squad then copies longs. */
static uint8_t *ensure_alt(HVSpanSet *sp, int owner)
{
    int idx, n, i;
    const uint8_t *ramp;
    const HVAnim *a;
    uint8_t *dst;
    if (owner == HV_OWNER_YI) idx = 0;
    else if (owner == HV_OWNER_SC) idx = 1;
    else return 0;
    if (sp->alt[idx]) return sp->alt[idx];
    a = sp->anim;
    n = (int)a->w * (int)a->h * (int)a->frames;
    if (n <= 0) return 0;
    dst = (uint8_t *)malloc((size_t)n);
    if (!dst) return 0;
    prep_ramp();
    ramp = idx ? g_ramp_sc : g_ramp_yi;
    for (i = 0; i < n; i++) {
        unsigned c = a->pix[i];
        if (c >= 48u && c <= 63u) c = ramp[c - 48u];
        dst[i] = (uint8_t)c;
    }
    sp->alt[idx] = dst;
    return dst;
}

/* One opaque run table for a composed sheet. Rolls the cursors back
   if the static run store is full, so a miss just uses two blits. */
static int append_opaque_runs(const uint8_t *pix, int fw, int fh, HVRow *rows)
{
    int y;
    for (y = 0; y < fh; y++) {
        const uint8_t *row = pix + y * fw;
        int x = 0;
        int count = 0;
        rows[y].off = (uint16_t)g_run_n;
        while (x < fw) {
            int start, n;
            while (x < fw && row[x] == 0) x++;
            if (x >= fw) break;
            if (g_run_n >= (int)(sizeof g_runs / sizeof g_runs[0])) return 0;
            start = x;
            n = 0;
            while (x < fw && row[x] && n < 255) {
                x++;
                n++;
            }
            g_runs[g_run_n].x = (uint8_t)start;
            g_runs[g_run_n].n = (uint8_t)n;
            g_run_n++;
            count++;
        }
        rows[y].nruns = (uint8_t)count;
    }
    return 1;
}

/* Vehicles ship as body frames 0..7 plus turret frames 8..15. Drawing
   both is two passes over blit(). The squad walks with one sheet. */
static uint8_t *ensure_stack(HVSpanSet *sp, int owner)
{
    int idx, fw, fh, f, pixels, i;
    uint8_t *src, *dst;
    const HVAnim *a;
    if (owner == HV_OWNER_YI) idx = 0;
    else if (owner == HV_OWNER_SC) idx = 1;
    else return 0;
    a = sp->anim;
    if (!a || a->frames < 16 || a->w < 1 || a->h < 1) return 0;
    if (sp->stack[idx]) return sp->stack[idx];
    src = ensure_alt(sp, owner);
    if (!src) return 0;
    fw = a->w;
    fh = a->h;
    pixels = fw * fh;
    dst = (uint8_t *)malloc((size_t)pixels * 8u);
    if (!dst) return 0;
    for (f = 0; f < 8; f++) {
        const uint8_t *body = src + f * pixels;
        const uint8_t *tur = src + (f + 8) * pixels;
        uint8_t *out = dst + f * pixels;
        for (i = 0; i < pixels; i++)
            out[i] = tur[i] ? tur[i] : body[i];
    }
    if (!sp->stack_rows) {
        int need = 8 * fh;
        int row_save = g_row_n;
        int run_save = g_run_n;
        HVRow *base;
        if (g_row_n + need > (int)(sizeof g_rows / sizeof g_rows[0])) {
            free(dst);
            return 0;
        }
        base = g_rows + g_row_n;
        for (f = 0; f < 8; f++) {
            if (!append_opaque_runs(dst + f * pixels, fw, fh, base + f * fh)) {
                g_row_n = row_save;
                g_run_n = run_save;
                free(dst);
                return 0;
            }
        }
        g_row_n += need;
        sp->stack_rows = base;
    }
    sp->stack[idx] = dst;
    return dst;
}

/* Inlined into blit_runs. A call per run would evict the 256-byte
   instruction cache, so this stays a byte dbra and not a second
   function. Faction pixels are already remapped, so there is no
   table lookup. */
#if defined(__m68k__)
__attribute__((always_inline)) static inline void copy_span(uint8_t *d, const uint8_t *s, int n)
{
    __asm__ volatile(
        "subq.w #1,%2\n\t"
        "1: move.b (%1)+,(%0)+\n\t"
        "dbra %2,1b\n\t"
        : "+a"(d), "+a"(s), "+d"(n)
        :
        : "cc", "memory");
}
#else
__attribute__((always_inline)) static inline void copy_span(uint8_t *d, const uint8_t *s, int n)
{
    do {
        *d++ = *s++;
    } while (--n);
}
#endif

/* Rows is the frame's first row. left/right are exclusive sprite columns. */
HV_BYTELOOP
static void blit_runs(uint8_t *dst, const uint8_t *src, const HVRow *rows,
                      int fw, int fh, int y, int dy, int y1, int pitch,
                      int left, int right)
{
    for (; y < fh; y++) {
        int i, nrun;
        const HVRun *run;
        if (dy + y >= y1) break;
        nrun = rows->nruns;
        run = g_runs + rows->off;
        for (i = 0; i < nrun; i++) {
            int a = run[i].x;
            int n = run[i].n;
            if (a < left) {
                n -= left - a;
                a = left;
            }
            if (a + n > right) n = right - a;
            if (n <= 0) continue;
#ifdef HV_PROF
            hv_prof_span_px += n;
#endif
            copy_span(dst + a, src + a, n);
        }
        dst += pitch;
        src += fw;
        rows++;
    }
}

static void blit(uint8_t *pix, int pitch, const HVAnim *anim, int frame,
                 int dx, int dy, int owner, int x0, int y0, int x1, int y1)
{
    const uint8_t *src;
    const uint8_t *ramp = 0;
    HVSpanSet *spans;
    const HVRow *row = 0;
    int fw, fh, y, left, right, sheet;
    if (!anim || anim->w <= 0 || anim->h <= 0 || anim->frames <= 0) return;
#ifdef HV_PROF
    hv_prof_blits++;
#endif
    fw = anim->w;
    fh = anim->h;
    if (frame < 0) frame = 0;
    while (frame >= anim->frames) frame -= anim->frames;
    spans = (HVSpanSet *)spans_for(anim);
    if (spans) row = spans->rows + frame * fh;
    sheet = mul_pitch(mul_pitch(frame, fw), fh);
    src = anim->pix + sheet;
    if (spans && spans->ramp_bits &&
        (owner == HV_OWNER_YI || owner == HV_OWNER_SC)) {
        uint8_t *alt = ensure_alt(spans, owner);
        if (alt) {
            src = alt + sheet;
            row = spans->rows + frame * fh;
        } else {
            /* No baked sheet: per-pixel remap, and the merged runs
               would copy raw ramp indices. */
            prep_ramp();
            ramp = owner == HV_OWNER_YI ? g_ramp_yi : g_ramp_sc;
            row = 0;
        }
    }
    y = 0;
    if (dy < y0) y = y0 - dy;
    if (y < 0) y = 0;
    if (y >= fh || dy + y >= y1) return;
    left = x0 - dx;
    right = x1 - dx;
    if (left < 0) left = 0;
    if (right > fw) right = fw;
    if (left >= right) return;
    if (row) {
        blit_runs(pix + mul_pitch(dy + y, pitch) + dx, src + mul_pitch(y, fw), row + y,
                  fw, fh, y, dy, y1, pitch, left, right);
        return;
    }
    {
        uint8_t *dst_row = pix + mul_pitch(dy + y, pitch) + dx;
        const uint8_t *src_row = src + mul_pitch(y, fw);
        for (; y < fh; y++) {
            if (dy + y >= y1) break;
            blit_span(dst_row + left, src_row + left, right - left, ramp);
            dst_row += pitch;
            src_row += fw;
        }
    }
}

/* One blit of a precomposed body+turret facing. 0 if the sheet is
   unavailable, in which case the caller draws the two layers. */
static int blit_unit(uint8_t *pix, int pitch, const HVAnim *anim, int facing,
                     int dx, int dy, int owner, int x0, int y0, int x1, int y1)
{
    HVSpanSet *spans;
    uint8_t *sheet;
    const HVRow *row;
    int fw, fh, frame, y, left, right;
    if (!anim || anim->frames < 16) return 0;
    spans = (HVSpanSet *)spans_for(anim);
    if (!spans) return 0;
    sheet = ensure_stack(spans, owner);
    if (!sheet || !spans->stack_rows) return 0;
    fw = anim->w;
    fh = anim->h;
    frame = facing & 7;
#ifdef HV_PROF
    hv_prof_blits++;
#endif
    y = 0;
    if (dy < y0) y = y0 - dy;
    if (y < 0) y = 0;
    if (y >= fh || dy + y >= y1) return 1;
    left = x0 - dx;
    right = x1 - dx;
    if (left < 0) left = 0;
    if (right > fw) right = fw;
    if (left >= right) return 1;
    row = spans->stack_rows + frame * fh + y;
    blit_runs(pix + mul_pitch(dy + y, pitch) + dx,
              sheet + frame * fw * fh + y * fw,
              row, fw, fh, y, dy, y1, pitch, left, right);
    return 1;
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

/* Actor blits clip to this rectangle. The full view is the default;
   a dirty-rect pass narrows it so a building is not repainted whole
   when a unit walks across one corner. */
static int g_clip_x0, g_clip_y0, g_clip_x1, g_clip_y1;

static void set_clip(int x0, int y0, int x1, int y1)
{
    g_clip_x0 = x0;
    g_clip_y0 = y0;
    g_clip_x1 = x1;
    g_clip_y1 = y1;
}

static void clip_view(void)
{
    set_clip(hv_ui.view_x, hv_ui.view_y,
             hv_ui.view_x + hv_ui.view_w, hv_ui.view_y + hv_ui.view_h);
}

static void clip_bounds(int *x0, int *y0, int *x1, int *y1)
{
    if (g_clip_x1 <= g_clip_x0 || g_clip_y1 <= g_clip_y0) clip_view();
    *x0 = g_clip_x0;
    *y0 = g_clip_y0;
    *x1 = g_clip_x1;
    *y1 = g_clip_y1;
}

static int draw_char(uint8_t *pix, int pitch, int x, int y, int ch, int col)
{
    const uint8_t *g;
    int row, bit;
    int x1 = frame_w();
    int y1 = frame_h();
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch < 32 || ch > 'Z') return x + 6;
    g = k_font[ch - 32];
    {
        uint8_t *rowp = 0;
        for (row = 0; row < 7; row++) {
            int yy = y + row;
            uint8_t bits;
            if (yy < 0) continue;
            if (yy >= y1) break;
            if (!rowp) rowp = pix + mul_pitch(yy, pitch);
            bits = g[row];
            for (bit = 0; bit < 5; bit++) {
                int xx;
                if ((bits & (0x10 >> bit)) == 0) continue;
                xx = x + bit;
                if (xx < 0 || xx >= x1) continue;
                rowp[xx] = (uint8_t)col;
            }
            rowp += pitch;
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
    int bottom = (int)(a->py >> 16) + (((int)a->foot_h * HV_TILE) >> 1);
    return bottom * 2 + (a->kind == HV_KIND_UNIT ? 1 : 0);
}

static void draw_proc(uint8_t *pix, int pitch, const HVWorld *w, const HVActor *a,
                      int cx, int cy)
{
    int x0, y0, x1, y1;
    clip_bounds(&x0, &y0, &x1, &y1);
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
    int x0, y0, x1, y1, cx, cy, frame, dx, dy;
    /* The clip is only a scissor. Positions stay in view space, or a
       dirty rectangle would slide every sprite to its own corner. */
    clip_bounds(&x0, &y0, &x1, &y1);
#ifdef HV_PROF
    hv_prof_actor_draws++;
#endif
    cx = hv_ui.view_x + (int)(a->px >> 16) - w->cam_x;
    cy = hv_ui.view_y + (int)(a->py >> 16) - w->cam_y;
    frame = 0;
    if (!anim) {
        draw_proc(pix, pitch, w, a, cx, cy);
        return;
    }
    if (a->kind == HV_KIND_UNIT) frame = a->facing & 7;
    dx = cx - (anim->w >> 1);
    dy = cy - (anim->h >> 1);
    if (a->kind == HV_KIND_UNIT && anim->frames >= 16 &&
        blit_unit(pix, pitch, anim, frame, dx, dy, a->owner, x0, y0, x1, y1))
        return;
    blit(pix, pitch, anim, frame, dx, dy, a->owner, x0, y0, x1, y1);
    if (a->kind == HV_KIND_UNIT && anim->frames >= 16)
        blit(pix, pitch, anim, 8 + (a->facing & 7), dx, dy, a->owner, x0, y0, x1, y1);
}

/* One-pixel strokes. Kept as their own functions so the 256-byte
   instruction cache holds the stroke while nine brackets are drawn.
   fill_rect's clip prologue was most of that cost. */
HV_BYTELOOP
static void seg_h(uint8_t *pix, int pitch, int x, int y, int n, int c,
                  int x0, int y0, int x1, int y1)
{
    uint8_t *d;
    uint8_t b;
    if (n <= 0 || y < y0 || y >= y1) return;
    if (x < x0) {
        n -= x0 - x;
        x = x0;
    }
    if (n <= 0 || x >= x1) return;
    if (x + n > x1) n = x1 - x;
    d = pix + mul_pitch(y, pitch) + x;
    b = (uint8_t)c;
    do {
        *d++ = b;
    } while (--n);
}

HV_BYTELOOP
static void seg_v(uint8_t *pix, int pitch, int x, int y, int n, int c,
                  int x0, int y0, int x1, int y1)
{
    uint8_t *d;
    uint8_t b;
    if (n <= 0 || x < x0 || x >= x1) return;
    if (y < y0) {
        n -= y0 - y;
        y = y0;
    }
    if (n <= 0 || y >= y1) return;
    if (y + n > y1) n = y1 - y;
    d = pix + mul_pitch(y, pitch) + x;
    b = (uint8_t)c;
    do {
        *d = b;
        d += pitch;
    } while (--n);
}

HV_NOINLINE
static void draw_bracket(uint8_t *pix, int pitch, int x, int y, int w, int h, int c)
{
    int arm = 6;
    int x0, y0, x1, y1;
    clip_bounds(&x0, &y0, &x1, &y1);
    if (arm > w) arm = w;
    if (arm > h) arm = h;
    seg_h(pix, pitch, x, y, arm, c, x0, y0, x1, y1);
    seg_h(pix, pitch, x + w - arm, y, arm, c, x0, y0, x1, y1);
    seg_h(pix, pitch, x, y + h - 1, arm, c, x0, y0, x1, y1);
    seg_h(pix, pitch, x + w - arm, y + h - 1, arm, c, x0, y0, x1, y1);
    seg_v(pix, pitch, x, y, arm, c, x0, y0, x1, y1);
    seg_v(pix, pitch, x + w - 1, y, arm, c, x0, y0, x1, y1);
    seg_v(pix, pitch, x, y + h - arm, arm, c, x0, y0, x1, y1);
    seg_v(pix, pitch, x + w - 1, y + h - arm, arm, c, x0, y0, x1, y1);
}

static void draw_bars(uint8_t *pix, int pitch, const HVWorld *w)
{
    int i;
    int x0, y0, x1, y1;
    clip_bounds(&x0, &y0, &x1, &y1);
    for (i = 0; i < w->actor_count; i++) {
        const HVActor *a = &w->actors[i];
        int cx, cy, bw, bh, bx, by, inner, fill, col;
        if (a->kind != HV_KIND_UNIT && !a->selected) continue;
        cx = hv_ui.view_x + (int)(a->px >> 16) - w->cam_x;
        cy = hv_ui.view_y + (int)(a->py >> 16) - w->cam_y;
        bw = a->kind == HV_KIND_BLDG ? (int)a->foot_w * HV_TILE : 24;
        bh = a->kind == HV_KIND_BLDG ? (int)a->foot_h * HV_TILE : 22;
        bx = cx - (bw >> 1);
        by = cy - (bh >> 1);
        /* Bracket and HP bar extend past the body. Skipping on the body
           alone lets a later rectangle repaint the bar over a selection
           mark that an earlier rectangle already drew. */
        if (bx - 2 >= x1 || by - 6 >= y1 || bx + bw + 2 <= x0 || by + bh + 2 <= y0)
            continue;
        if (a->selected)
            draw_bracket(pix, pitch, bx - 2, by - 2, bw + 4, bh + 4, COL_YELLOW);
        if (a->hp_max <= 0) continue;
        /* hp/max > 1/2 and > 1/4, without a 68k software divide. */
        if (a->hp * 2 > a->hp_max) col = COL_GREEN;
        else if (a->hp * 4 > a->hp_max) col = COL_YELLOW;
        else col = COL_RED;
        inner = 16;
        /* Undamaged units are the squad-walk case. Skip the libgcc divide. */
        if (a->hp >= a->hp_max) fill = inner;
        else fill = inner * a->hp / a->hp_max;
        if (fill < 0) fill = 0;
        if (fill > inner) fill = inner;
        fill_rect(pix, pitch, cx - (inner >> 1) - 1, by - 6, inner + 2, 4, COL_BLACK,
                  x0, y0, x1, y1);
        fill_rect(pix, pitch, cx - (inner >> 1), by - 5, fill, 2, col, x0, y0, x1, y1);
    }
}

static void draw_marquee(uint8_t *pix, int pitch, const HVWorld *w)
{
    int x0, y0, x1, y1, t, x, y;
    int vx0, vy0, vx1, vy1;
    clip_bounds(&vx0, &vy0, &vx1, &vy1);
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

static void sort_actors(const HVWorld *w)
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
}

static void draw_all_actors(uint8_t *pix, int pitch, const HVWorld *w)
{
    int n = w->actor_count;
    int i;
    if (n > HV_MAX_ACTORS) n = HV_MAX_ACTORS;
    clip_view();
    sort_actors(w);
    for (i = 0; i < n; i++)
        draw_one_actor(pix, pitch, w, &w->actors[g_order[i]]);
    draw_bars(pix, pitch, w);
    draw_marquee(pix, pitch, w);
}

/* Terrain and ore, without actor dots or the camera rectangle.
   Rebuilt when the deposit overlay changes, not when a unit moves. */
static uint8_t *g_mini;
static int g_mini_sz;
static int g_mini_ore;

typedef struct HVDot {
    int x, y, w, h;
    int on;
} HVDot;

static HVDot g_dot[HV_MAX_ACTORS];
static int g_dot_n;
static int g_camr_x, g_camr_y, g_camr_w, g_camr_h, g_camr_on;

static int mini_cell(const HVWorld *w, int tx, int ty)
{
    int c = mini_color(hv_map_kind_at(&w->map, tx, ty));
    int res = hv_map_res_at(&w->map, tx, ty);
    if (res == HV_RES_GOLD) return COL_GOLD;
    if (res == HV_RES_IRON) return COL_IRON;
    return c;
}

static void mini_stamp(uint8_t *dst, int pitch, int x, int y, int w, int h, int c)
{
    int row, col;
    if (w <= 0 || h <= 0) return;
    for (row = 0; row < h; row++) {
        uint8_t *p = dst + (y + row) * pitch + x;
        for (col = 0; col < w; col++) p[col] = (uint8_t)c;
    }
}

static void mini_rebuild(const HVWorld *w)
{
    int tx, ty;
    int scale = hv_ui.mini_scale;
    int sz = hv_ui.mini_size;
    for (ty = 0; ty < HV_MAP_H; ty++) {
        for (tx = 0; tx < HV_MAP_W; tx++)
            mini_stamp(g_mini, sz, tx * scale, ty * scale, scale, scale,
                       mini_cell(w, tx, ty));
    }
}

static void mini_patch_ore(const HVWorld *w)
{
    int scale = hv_ui.mini_scale;
    int tx = w->ore_tx;
    int ty = w->ore_ty;
    if (!hv_map_in(tx, ty)) return;
    mini_stamp(g_mini, hv_ui.mini_size, tx * scale, ty * scale, scale, scale,
               mini_cell(w, tx, ty));
}

static int mini_ensure(const HVWorld *w)
{
    int sz = hv_ui.mini_size;
    if (sz < 1) return 0;
    if (!g_mini || g_mini_sz != sz) {
        free(g_mini);
        g_mini = (uint8_t *)malloc((size_t)sz * (size_t)sz);
        g_mini_sz = g_mini ? sz : 0;
        g_mini_ore = -1;
        if (!g_mini) return 0;
    }
    if (g_mini_ore < 0 || (w->ore_seq != g_mini_ore && w->ore_seq != g_mini_ore + 1))
        mini_rebuild(w);
    else if (w->ore_seq != g_mini_ore)
        mini_patch_ore(w);
    g_mini_ore = w->ore_seq;
    return 1;
}

/* (world_px * 3) / 20, exact on 0..1023. The minimap scale is 3 and
   a tile is 20, so a dot update is a 16-bit mulu instead of __divsi3. */
static int mini_axis(int world_px)
{
    unsigned p, r;
    if (world_px <= 0) return 0;
    p = (unsigned)world_px;
    if (p > 1023u) return (int)((p * 3u) / 20u);
#if defined(__m68k__)
    __asm__("mulu.w %2, %0" : "=d"(r) : "0"(p), "d"(9831));
#else
    r = p * 9831u;
#endif
    return (int)(r >> 16);
}

static void dot_of(const HVWorld *w, const HVActor *a, HVDot *d)
{
    int scale = hv_ui.mini_scale;
    (void)w;
    d->on = 1;
    if (a->kind == HV_KIND_UNIT) {
        if (scale == 3) {
            d->x = hv_ui.mini_x + mini_axis((int)(a->px >> 16));
            d->y = hv_ui.mini_y + mini_axis((int)(a->py >> 16));
        } else {
            d->x = hv_ui.mini_x + ((int)(a->px >> 16) * scale) / HV_TILE;
            d->y = hv_ui.mini_y + ((int)(a->py >> 16) * scale) / HV_TILE;
        }
        d->w = 2;
        d->h = 2;
        return;
    }
    d->x = hv_ui.mini_x + (int)a->tile_x * scale;
    d->y = hv_ui.mini_y + (int)a->tile_y * scale;
    d->w = (int)a->foot_w * scale;
    d->h = (int)a->foot_h * scale;
}

static void cam_rect(const HVWorld *w, int *x, int *y, int *rw, int *rh)
{
    int scale = hv_ui.mini_scale;
    int mx = hv_ui.mini_x + (scale == 3 ? mini_axis(w->cam_x) : w->cam_x * scale / HV_TILE);
    int my = hv_ui.mini_y + (scale == 3 ? mini_axis(w->cam_y) : w->cam_y * scale / HV_TILE);
    int mw = scale == 3 ? mini_axis(hv_ui.view_w) : hv_ui.view_w * scale / HV_TILE;
    int mh = scale == 3 ? mini_axis(hv_ui.view_h) : hv_ui.view_h * scale / HV_TILE;
    if (mw < 2) mw = 2;
    if (mh < 2) mh = 2;
    if (mx < hv_ui.mini_x) mx = hv_ui.mini_x;
    if (my < hv_ui.mini_y) my = hv_ui.mini_y;
    if (mx + mw > hv_ui.mini_x + hv_ui.mini_size)
        mw = hv_ui.mini_x + hv_ui.mini_size - mx;
    if (my + mh > hv_ui.mini_y + hv_ui.mini_size)
        mh = hv_ui.mini_y + hv_ui.mini_size - my;
    *x = mx;
    *y = my;
    *rw = mw;
    *rh = mh;
}

static void mini_blit_clean(uint8_t *pix, int pitch)
{
    int y;
    int sz = hv_ui.mini_size;
    for (y = 0; y < sz; y++)
        memcpy(pix + (hv_ui.mini_y + y) * pitch + hv_ui.mini_x,
               g_mini + y * sz, (size_t)sz);
}

static void mini_restore(uint8_t *pix, int pitch, int x, int y, int w, int h)
{
    int row;
    int x0 = x;
    int y0 = y;
    int x1 = x + w;
    int y1 = y + h;
    int mx0 = hv_ui.mini_x;
    int my0 = hv_ui.mini_y;
    int mx1 = mx0 + hv_ui.mini_size;
    int my1 = my0 + hv_ui.mini_size;
    if (!g_mini) return;
    if (x0 < mx0) x0 = mx0;
    if (y0 < my0) y0 = my0;
    if (x1 > mx1) x1 = mx1;
    if (y1 > my1) y1 = my1;
    if (x0 >= x1 || y0 >= y1) return;
    for (row = y0; row < y1; row++)
        memcpy(pix + row * pitch + x0,
               g_mini + (row - my0) * hv_ui.mini_size + (x0 - mx0),
               (size_t)(x1 - x0));
}

HV_BYTELOOP
static void plot_solid(uint8_t *pix, int pitch, int x, int y, int w, int h, int c)
{
    int x1 = frame_w();
    int y1 = frame_h();
    uint8_t b, *row;
    if (w <= 0 || h <= 0) return;
    if (x < 0 || y < 0 || x + w > x1 || y + h > y1) {
        fill_rect(pix, pitch, x, y, w, h, c, 0, 0, x1, y1);
        return;
    }
    b = (uint8_t)c;
    row = pix + mul_pitch(y, pitch) + x;
    while (h--) {
        int n = w;
        uint8_t *p = row;
        while (n--) *p++ = b;
        row += pitch;
    }
}

static void paint_dots(uint8_t *pix, int pitch, const HVWorld *w)
{
    int i, n = w->actor_count;
    if (n > HV_MAX_ACTORS) n = HV_MAX_ACTORS;
    for (i = 0; i < n; i++) {
        HVDot d;
        int c = w->actors[i].owner == HV_OWNER_SC ? COL_RED : COL_YI;
        dot_of(w, &w->actors[i], &d);
        plot_solid(pix, pitch, d.x, d.y, d.w, d.h, c);
    }
}

static void paint_cam(uint8_t *pix, int pitch, const HVWorld *w)
{
    int x, y, wdt, h;
    cam_rect(w, &x, &y, &wdt, &h);
    frame_rect(pix, pitch, x, y, wdt, h, COL_WHITE, 0, 0, frame_w(), frame_h());
}

static void remember_mini(const HVWorld *w)
{
    int i, n = w->actor_count;
    if (n > HV_MAX_ACTORS) n = HV_MAX_ACTORS;
    for (i = 0; i < n; i++) dot_of(w, &w->actors[i], &g_dot[i]);
    for (; i < g_dot_n; i++) g_dot[i].on = 0;
    g_dot_n = n;
    cam_rect(w, &g_camr_x, &g_camr_y, &g_camr_w, &g_camr_h);
    g_camr_on = 1;
}

static void draw_minimap(uint8_t *pix, int pitch, const HVWorld *w)
{
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    fill_rect(pix, pitch, hv_ui.mini_x - 1, hv_ui.mini_y - 1,
              hv_ui.mini_size + 2, hv_ui.mini_size + 2, COL_BLACK, x0, y0, x1, y1);
    if (!mini_ensure(w)) return;
    mini_blit_clean(pix, pitch);
    paint_dots(pix, pitch, w);
    paint_cam(pix, pitch, w);
    remember_mini(w);
}

/* 2px trough along the bottom of a tab, inset from the bevel. */
static void tab_bar_rect(int x, int y, int w, int h, int *bx, int *by, int *bw)
{
    *bx = x + 2;
    *by = y + h - 3;
    *bw = w - 4;
    if (*bw < 0) *bw = 0;
}

static void fill_tab_bar(uint8_t *pix, int pitch, int x, int y, int w,
                         int progress, int total)
{
    int bar;
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    if (w <= 0 || total <= 0) return;
    bar = w * progress / total;
    if (bar < 0) bar = 0;
    if (bar > w) bar = w;
    fill_rect(pix, pitch, x, y, w, 2, COL_SHADOW, x0, y0, x1, y1);
    if (bar > 0)
        fill_rect(pix, pitch, x, y, bar, 2, COL_GREEN, x0, y0, x1, y1);
}

static void draw_tab(uint8_t *pix, int pitch, int x, int y, int w, int h,
                     const char *label, int active, int count,
                     int progress, int total)
{
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    int bx, by, bw;
    fill_rect(pix, pitch, x, y, w, h, active ? COL_HILITE : COL_TAB, x0, y0, x1, y1);
    fill_rect(pix, pitch, x, y, w, 1, COL_WHITE, x0, y0, x1, y1);
    fill_rect(pix, pitch, x, y, 1, h, COL_WHITE, x0, y0, x1, y1);
    fill_rect(pix, pitch, x, y + h - 1, w, 1, COL_SHADOW, x0, y0, x1, y1);
    fill_rect(pix, pitch, x + w - 1, y, 1, h, COL_SHADOW, x0, y0, x1, y1);
    draw_text(pix, pitch, x + 4, y + (h - 7) / 2, label, COL_BLACK);
    /* The list under the tabs follows the active tab only. A count and
       a bar on the button itself stay visible while BLDG is showing. */
    if (count > 0) {
        int n = count;
        if (n > 9) n = 9;
        fill_rect(pix, pitch, x + w - 12, y + 3, 8, 9, COL_YELLOW, x0, y0, x1, y1);
        draw_char(pix, pitch, x + w - 10, y + 4, '0' + n, COL_BLACK);
    }
    if (count > 0 && total > 0) {
        tab_bar_rect(x, y, w, h, &bx, &by, &bw);
        fill_tab_bar(pix, pitch, bx, by, bw, progress, total);
    }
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

/* The active queue's 2px bar. Progress ticks every sim step, so this
   is the only sidebar paint on those frames. */
static int paint_queue_bar(uint8_t *pix, int pitch, const HVWorld *w,
                           int *ox, int *oy, int *ow, int *oh)
{
    int n = hv_prod_tab_count(w->tab);
    int i;
    const HVQueue *q = &w->queue[w->tab];
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    *ox = *oy = *ow = *oh = 0;
    if (q->n <= 0 || q->total <= 0) return 0;
    for (i = 0; i < n; i++) {
        int rx, ry, rw, rh, bar;
        if (hv_prod_type(w->tab, i) != q->type[0]) continue;
        hv_ui_item_rect(i, n, &rx, &ry, &rw, &rh);
        bar = (rw - 4) * q->progress / q->total;
        if (bar < 0) bar = 0;
        if (bar > rw - 4) bar = rw - 4;
        fill_rect(pix, pitch, rx + 2, ry + rh - 3, rw - 4, 2, COL_SHADOW,
                  x0, y0, x1, y1);
        fill_rect(pix, pitch, rx + 2, ry + rh - 3, bar, 2, COL_GREEN,
                  x0, y0, x1, y1);
        *ox = rx + 2;
        *oy = ry + rh - 3;
        *ow = rw - 4;
        *oh = 2;
        return 1;
    }
    return 0;
}

/* Progress on every tab button, including the ones that are not open. */
static void push_rect(int *n, int *rx, int *ry, int *rw, int *rh, int maxn,
                      int x, int y, int w, int h);

static void paint_tab_bars(uint8_t *pix, int pitch, const HVWorld *w,
                           int *n, int *rx, int *ry, int *rw, int *rh, int maxn)
{
    int tab;
    for (tab = 0; tab < HV_TAB_COUNT; tab++) {
        const HVQueue *q = &w->queue[tab];
        int x, y, w, h, bx, by, bw;
        if (q->n <= 0 || q->total <= 0) continue;
        hv_ui_tab_rect(tab, &x, &y, &w, &h);
        tab_bar_rect(x, y, w, h, &bx, &by, &bw);
        fill_tab_bar(pix, pitch, bx, by, bw, q->progress, q->total);
        push_rect(n, rx, ry, rw, rh, maxn, bx, by, bw, 2);
    }
}

/* Fixed columns so a changing tick repaints five digits, not the
   whole 640-wide strip. Width is 6px per glyph. */
enum {
    SF_CRED = 0,
    SF_POUT,
    SF_PUSE,
    SF_SEL,
    SF_TICK,
    SF_MOVE,
    SF_FPS,
    SF_COUNT
};

static const int k_sf_x[SF_COUNT] = {94, 154, 178, 226, 256, 304, 322};
static const int k_sf_digits[SF_COUNT] = {5, 3, 3, 2, 5, 2, 3};
static int g_sf[SF_COUNT];
static int g_sf_ok;
static int g_sf_low;

static HVDiag g_diag;
static int g_diag_gen;
static int g_diag_drawn;

void hv_frame_set_diag(const HVDiag *diag)
{
    if (!diag) {
        g_diag_gen = 0;
        return;
    }
    g_diag = *diag;
    g_diag_gen++;
}

static int status_value(const HVWorld *w, int fps, int field)
{
    switch (field) {
    case SF_CRED: return w->credits;
    case SF_POUT: return w->power_out;
    case SF_PUSE: return w->power_use;
    case SF_SEL: return hv_world_selected_count(w);
    case SF_TICK: return w->tick;
    case SF_MOVE: return hv_world_move_count(w);
    default:
        if (fps < 0) fps = 0;
        if (fps > 999) fps = 999;
        return fps;
    }
}

static int status_color(const HVWorld *w, int field)
{
    if (field == SF_CRED) return COL_YELLOW;
    if (field == SF_POUT || field == SF_PUSE)
        return w->power_out >= w->power_use ? COL_GREEN : COL_RED;
    return COL_WHITE;
}

static void paint_digits(uint8_t *pix, int pitch, int x, int y, int n, int digits, int col)
{
    char buf[8];
    int i, lead = 1;
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    if (digits < 1) return;
    if (digits > 7) digits = 7;
    if (n < 0) n = 0;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + (n % 10));
        n /= 10;
    }
    fill_rect(pix, pitch, x, y, digits * 6, 7, COL_STATUS, x0, y0, x1, y1);
    for (i = 0; i < digits; i++) {
        if (lead && buf[i] == '0' && i + 1 < digits) {
            x += 6;
            continue;
        }
        lead = 0;
        x = draw_char(pix, pitch, x, y, buf[i], col);
    }
}

static void paint_diag(uint8_t *pix, int pitch)
{
    int x = 400;
    int y = 6;
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    char mark;
    fill_rect(pix, pitch, 396, 4, frame_w() - 398, 12, COL_STATUS, x0, y0, x1, y1);
    if (g_diag_gen == 0) return;
    x = draw_char(pix, pitch, x, y, 'F', COL_WHITE);
    x = draw_int(pix, pitch, x, y, g_diag.frames, COL_WHITE);
    x += 4;
    x = draw_char(pix, pitch, x, y, 'C', COL_WHITE);
    x = draw_int(pix, pitch, x, y, g_diag.copies, COL_WHITE);
    x += 4;
    x = draw_char(pix, pitch, x, y, 'P', COL_WHITE);
    x = draw_int(pix, pitch, x, y, g_diag.pixels, COL_WHITE);
    x += 4;
    x = draw_char(pix, pitch, x, y, 'D', COL_WHITE);
    x = draw_int(pix, pitch, x, y, g_diag.draw_ticks, COL_WHITE);
    x += 4;
    x = draw_char(pix, pitch, x, y, 'B', COL_WHITE);
    x = draw_int(pix, pitch, x, y, g_diag.copy_ticks, COL_WHITE);
    x += 4;
    x = draw_char(pix, pitch, x, y, 'W', COL_WHITE);
    x = draw_int(pix, pitch, x, y, g_diag.wait_ticks, COL_WHITE);
    x += 4;
    x = draw_int(pix, pitch, x, y, g_diag.depth_src, COL_WHITE);
    mark = (g_diag.seed_match && g_diag.depth_src == g_diag.depth_dst) ? '=' : '!';
    x = draw_char(pix, pitch, x, y, mark, COL_WHITE);
    draw_int(pix, pitch, x, y, g_diag.depth_dst, COL_WHITE);
}

static void remember_status(const HVWorld *w, int fps)
{
    int i;
    for (i = 0; i < SF_COUNT; i++) g_sf[i] = status_value(w, fps, i);
    g_sf_low = w->power_use > w->power_out;
    g_sf_ok = 1;
    g_diag_drawn = g_diag_gen;
}

static void draw_status(uint8_t *pix, int pitch, const HVWorld *w, int fps)
{
    int i;
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    fill_rect(pix, pitch, 0, 0, frame_w(), hv_ui.status_h, COL_STATUS, x0, y0, x1, y1);
    fill_rect(pix, pitch, 0, hv_ui.status_h - 1, frame_w(), 1, COL_BLACK, x0, y0, x1, y1);
    draw_text(pix, pitch, 4, 6, "OPENHV", COL_WHITE);
    draw_text(pix, pitch, 46, 6, "YURUKI", COL_YI);
    draw_char(pix, pitch, 88, 6, '$', COL_YELLOW);
    draw_text(pix, pitch, 130, 6, "PWR ", COL_WHITE);
    draw_char(pix, pitch, 172, 6, '/', COL_WHITE);
    draw_text(pix, pitch, 202, 6, "SEL ", COL_WHITE);
    draw_text(pix, pitch, 244, 6, "T ", COL_WHITE);
    draw_text(pix, pitch, 292, 6, "M ", COL_WHITE);
    draw_text(pix, pitch, 340, 6, " FPS", COL_WHITE);
    for (i = 0; i < SF_COUNT; i++)
        paint_digits(pix, pitch, k_sf_x[i], 6, status_value(w, fps, i),
                     k_sf_digits[i], status_color(w, i));
    paint_diag(pix, pitch);
    remember_status(w, fps);
}

static int text_room(int y, int limit)
{
    return y + 8 < limit;
}

/* Screen position of the "$7500" line. Matches the walk in draw_side. */
static int side_credit_pos(const HVWorld *w, int *x, int *y)
{
    int n, limit, yy;
    *x = hv_ui.mini_x;
    yy = hv_ui.mini_y + hv_ui.mini_size + 4;
    n = hv_prod_tab_count(w->tab);
    limit = hv_ui.tab_y - 2;
    if (n > 0) {
        int ix, iy, iw, ih;
        hv_ui_item_rect(n - 1, n, &ix, &iy, &iw, &ih);
        if (iy - 2 < limit) limit = iy - 2;
    }
    if (!text_room(yy, limit)) return 0;
    yy += 10;
    if (!text_room(yy, limit)) return 0;
    *y = yy;
    return 1;
}

static int paint_side_credits(uint8_t *pix, int pitch, const HVWorld *w,
                              int *ox, int *oy, int *ow, int *oh)
{
    int x, y;
    int x0 = 0, y0 = 0, x1 = frame_w(), y1 = frame_h();
    if (!side_credit_pos(w, &x, &y)) return 0;
    /* '$' plus six digits. The rest of the line is the sidebar fill. */
    fill_rect(pix, pitch, x, y, 48, 7, COL_SIDE, x0, y0, x1, y1);
    draw_char(pix, pitch, x, y, '$', COL_BLACK);
    draw_int(pix, pitch, x + 6, y, w->credits, COL_BLACK);
    *ox = x;
    *oy = y;
    *ow = 48;
    *oh = 7;
    return 1;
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
        const HVQueue *q = &w->queue[tab];
        hv_ui_tab_rect(tab, &rx, &ry, &rw, &rh);
        draw_tab(pix, pitch, rx, ry, rw, rh, k_tabs[tab], tab == w->tab,
                 q->n, q->progress, q->total);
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
static unsigned g_side_hash, g_prog_hash;
static int g_side_credits;
static int g_cargo_vis;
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
    free(g_mini);
    g_mini = 0;
    g_mini_sz = 0;
    g_mini_ore = -1;
    g_dot_n = 0;
    g_camr_on = 0;
    g_sf_ok = 0;
    g_cargo_vis = -1;
    g_side_credits = -1;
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

static void paint_strip(const HVWorld *w, int x0, int y0, int x1, int y1)
{
    int tx0, ty0, tx1, ty1, tx, ty;
    if (!g_cache || x0 >= x1 || y0 >= y1) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_cache_w) x1 = g_cache_w;
    if (y1 > g_cache_h) y1 = g_cache_h;
    if (x0 >= x1 || y0 >= y1) return;
    fill_rect(g_cache, g_cache_w, x0, y0, x1 - x0, y1 - y0, COL_BACK,
              x0, y0, x1, y1);
    tx0 = (w->cam_x + x0) / HV_TILE;
    ty0 = (w->cam_y + y0) / HV_TILE;
    tx1 = (w->cam_x + x1 + HV_TILE - 1) / HV_TILE;
    ty1 = (w->cam_y + y1 + HV_TILE - 1) / HV_TILE;
    if (tx0 < 0) tx0 = 0;
    if (ty0 < 0) ty0 = 0;
    if (tx1 > HV_MAP_W) tx1 = HV_MAP_W;
    if (ty1 > HV_MAP_H) ty1 = HV_MAP_H;
    for (ty = ty0; ty < ty1; ty++) {
        for (tx = tx0; tx < tx1; tx++)
            paint_tile(g_cache, g_cache_w, 0, 0, x0, y0, x1, y1, w, tx, ty);
    }
}

/* new[y][x] shows the world pixel that used to sit at old[y+dy][x+dx]. */
static int shift_cache(int dx, int dy)
{
    int vw, vh, y, y0, y1, step, copy_w, dest_x, src_x;
    if (!g_cache) return 0;
    vw = g_cache_w;
    vh = g_cache_h;
    if (dx <= -vw || dx >= vw || dy <= -vh || dy >= vh) return 0;
    if (dx >= 0) {
        dest_x = 0;
        src_x = dx;
        copy_w = vw - dx;
    } else {
        dest_x = -dx;
        src_x = 0;
        copy_w = vw + dx;
    }
    if (copy_w <= 0) return 0;
    if (dy >= 0) {
        y0 = vh - dy - 1;
        y1 = -1;
        step = -1;
    } else {
        y0 = -dy;
        y1 = vh;
        step = 1;
    }
    for (y = y0; y != y1; y += step)
        memmove(g_cache + y * vw + dest_x,
                g_cache + (y + dy) * vw + src_x, (size_t)copy_w);
    return 1;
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

/* 0 status, 1 tactical view, 2 minimap, 3 the rest of the sidebar.
   Merging across these spans the whole window. */
static int region_of(int x, int y, int w, int h)
{
    int cx = x + (w > 1 ? w / 2 : 0);
    int cy = y + (h > 1 ? h / 2 : 0);
    if (cy < hv_ui.status_h) return 0;
    if (cx >= hv_ui.mini_x && cx < hv_ui.mini_x + hv_ui.mini_size &&
        cy >= hv_ui.mini_y && cy < hv_ui.mini_y + hv_ui.mini_size)
        return 2;
    if (cx >= hv_ui.side_x) return 3;
    return 1;
}

static int union_waste(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
    int x1 = ax < bx ? ax : bx;
    int y1 = ay < by ? ay : by;
    int x2 = ax + aw > bx + bw ? ax + aw : bx + bw;
    int y2 = ay + ah > by + bh ? ay + ah : by + bh;
    return (x2 - x1) * (y2 - y1) - aw * ah - bw * bh;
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
        if (region_of(rx[i], ry[i], rw[i], rh[i]) != region_of(x, y, w, h))
            continue;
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
    /* Full list: grow the same-region rect that adds the least empty
       space. Folding every rect into one bbox repaints the window. */
    {
        int best = 0x7fffffff;
        int bi = 0;
        int rr = region_of(x, y, w, h);
        for (i = 0; i < *n; i++) {
            int cost = union_waste(rx[i], ry[i], rw[i], rh[i], x, y, w, h);
            if (region_of(rx[i], ry[i], rw[i], rh[i]) != rr) cost += 100000000;
            if (cost < best) {
                best = cost;
                bi = i;
            }
        }
        if (x < rx[bi]) {
            rw[bi] += rx[bi] - x;
            rx[bi] = x;
        }
        if (y < ry[bi]) {
            rh[bi] += ry[bi] - y;
            ry[bi] = y;
        }
        if (x + w > rx[bi] + rw[bi]) rw[bi] = x + w - rx[bi];
        if (y + h > ry[bi] + rh[bi]) rh[bi] = y + h - ry[bi];
    }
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
    int left, top, right, bottom;
    int bx, by, boxw, boxh;
    if (aw < fw) aw = fw;
    if (ah < fh) ah = fh;
    left = cx - (aw >> 1);
    top = cy - (ah >> 1);
    right = left + aw;
    bottom = top + ah;
    /* Selection corners and the HP bar, matching draw_bars. */
    boxw = a->kind == HV_KIND_BLDG ? fw : 24;
    boxh = a->kind == HV_KIND_BLDG ? fh : 22;
    bx = cx - (boxw >> 1) - 2;
    by = cy - (boxh >> 1) - 6;
    if (bx < left) left = bx;
    if (by < top) top = by;
    if (bx + boxw + 4 > right) right = bx + boxw + 4;
    if (by + boxh + 8 > bottom) bottom = by + boxh + 8;
    *x = left;
    *y = top;
    *bw = right - left;
    *bh = bottom - top;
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

static unsigned hash_side(const HVWorld *w)
{
    unsigned h = 2166136261u;
    int t, i;
    const HVActor *sel = first_selected(w);
    h = mix(h, (unsigned)w->power_out);
    h = mix(h, (unsigned)w->power_use);
    h = mix(h, (unsigned)hv_world_selected_count(w));
    h = mix(h, (unsigned)w->tab);
    h = mix(h, (unsigned)w->place_type);
    /* Credits are a single line. Cargo is drawn on the hauler, not here.
       Neither one should repaint the whole sidebar. */
    if (sel) {
        h = mix(h, sel->type);
        h = mix(h, (unsigned)sel->hp);
    }
    for (t = 0; t < HV_TAB_COUNT; t++) {
        const HVQueue *q = &w->queue[t];
        h = mix(h, q->n);
        h = mix(h, (unsigned)q->total);
        for (i = 0; i < q->n; i++) h = mix(h, q->type[i]);
    }
    return h;
}

static unsigned hash_prog(const HVWorld *w)
{
    unsigned h = 2166136261u;
    int t;
    h = mix(h, (unsigned)w->tab);
    for (t = 0; t < HV_TAB_COUNT; t++) {
        h = mix(h, (unsigned)w->queue[t].progress);
        h = mix(h, (unsigned)w->queue[t].total);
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

/* One call copies every row of a dirty rectangle. A call per row
   threw away the 256-byte instruction cache on the squad blob. */
static void copy_rows(uint8_t *d, int dp, const uint8_t *s, int sp, int n, int rows)
{
    if (n <= 0 || rows <= 0) return;
#if defined(__m68k__)
    while (rows--) {
        uint8_t *dd = d;
        const uint8_t *ss = s;
        int c = n;
        if (c >= 8 && ((((unsigned)dd) | ((unsigned)ss)) & 1u) == 0) {
            if (((((unsigned)dd) | ((unsigned)ss)) & 2u) == 2u) {
                __asm__ volatile("move.w (%1)+,(%0)+" : "+a"(dd), "+a"(ss) : : "memory");
                c -= 2;
            }
            if (c >= 4 && ((((unsigned)dd) | ((unsigned)ss)) & 3u) == 0) {
                int blocks = c >> 2;
                c &= 3;
                __asm__ volatile(
                    "subq.w #1,%2\n\t"
                    "1: move.l (%1)+,(%0)+\n\t"
                    "dbra %2,1b\n\t"
                    : "+a"(dd), "+a"(ss), "+d"(blocks)
                    :
                    : "cc", "memory");
            }
        }
        if (c > 0) {
            __asm__ volatile(
                "subq.w #1,%2\n\t"
                "1: move.b (%1)+,(%0)+\n\t"
                "dbra %2,1b\n\t"
                : "+a"(dd), "+a"(ss), "+d"(c)
                :
                : "cc", "memory");
        }
        d += dp;
        s += sp;
    }
#else
    while (rows--) {
        memcpy(d, s, (size_t)n);
        d += dp;
        s += sp;
    }
#endif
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
    if (x0 < vx0) x0 = vx0;
    if (y0 < vy0) y0 = vy0;
    if (x1 > vx1) x1 = vx1;
    if (y1 > vy1) y1 = vy1;
    if (x0 >= x1 || y0 >= y1 || !g_cache) return;
    {
        int rows = y1 - y0;
        int n = x1 - x0;
#ifdef HV_PROF
        hv_prof_restore_px += rows * n;
#endif
        copy_rows(pix + mul_pitch(y0, pitch) + x0, pitch,
                  g_cache + mul_pitch(y0 - vy0, g_cache_w) + (x0 - vx0),
                  g_cache_w, n, rows);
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

static int refresh_water(const HVWorld *w, int *x, int *y, int *wdt, int *hgt)
{
    int tx0, ty0, tx1, ty1, tx, ty, any = 0;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    tile_range(w, &tx0, &ty0, &tx1, &ty1);
    for (ty = ty0; ty < ty1; ty++) {
        for (tx = tx0; tx < tx1; tx++) {
            int sx, sy;
            if (hv_map_kind_at(&w->map, tx, ty) != HV_TILE_WATER) continue;
            refresh_tile(w, tx, ty);
            sx = hv_ui.view_x + tx * HV_TILE - w->cam_x;
            sy = hv_ui.view_y + ty * HV_TILE - w->cam_y;
            if (!any) {
                x0 = sx;
                y0 = sy;
                x1 = sx + HV_TILE;
                y1 = sy + HV_TILE;
                any = 1;
            } else {
                if (sx < x0) x0 = sx;
                if (sy < y0) y0 = sy;
                if (sx + HV_TILE > x1) x1 = sx + HV_TILE;
                if (sy + HV_TILE > y1) y1 = sy + HV_TILE;
            }
        }
    }
    if (!any) return 0;
    *x = x0;
    *y = y0;
    *wdt = x1 - x0;
    *hgt = y1 - y0;
    return 1;
}

static int box_hit(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
    return aw > 0 && ah > 0 && bw > 0 && bh > 0 &&
           ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static int clip_rect_to_view(int *x0, int *y0, int *x1, int *y1)
{
    int vx0 = hv_ui.view_x;
    int vy0 = hv_ui.view_y;
    int vx1 = vx0 + hv_ui.view_w;
    int vy1 = vy0 + hv_ui.view_h;
    if (*x0 < vx0) *x0 = vx0;
    if (*y0 < vy0) *y0 = vy0;
    if (*x1 > vx1) *x1 = vx1;
    if (*y1 > vy1) *y1 = vy1;
    return *x0 < *x1 && *y0 < *y1;
}

static void draw_actors_for_rects(uint8_t *pix, int pitch, const HVWorld *w,
                                  const int *rx, const int *ry,
                                  const int *rw, const int *rh, int nrect)
{
    int r, nact = w->actor_count;
    int abx[HV_MAX_ACTORS], aby[HV_MAX_ACTORS];
    int abw[HV_MAX_ACTORS], abh[HV_MAX_ACTORS];
    if (nact > HV_MAX_ACTORS) nact = HV_MAX_ACTORS;
    sort_actors(w);
    for (r = 0; r < nact; r++)
        actor_bbox(w, &w->actors[g_order[r]], &abx[r], &aby[r], &abw[r], &abh[r]);
    /* Sprites first, then bars. A later rectangle must not paint a
       sprite over a selection mark already drawn into the overlap. */
    for (r = 0; r < nrect; r++) {
        int i;
        int x0 = rx[r];
        int y0 = ry[r];
        int x1 = x0 + rw[r];
        int y1 = y0 + rh[r];
        if (!clip_rect_to_view(&x0, &y0, &x1, &y1)) continue;
        set_clip(x0, y0, x1, y1);
        for (i = 0; i < nact; i++) {
            if (!box_hit(abx[i], aby[i], abw[i], abh[i], x0, y0, x1 - x0, y1 - y0))
                continue;
            draw_one_actor(pix, pitch, w, &w->actors[g_order[i]]);
        }
    }
    for (r = 0; r < nrect; r++) {
        int x0 = rx[r];
        int y0 = ry[r];
        int x1 = x0 + rw[r];
        int y1 = y0 + rh[r];
        if (!clip_rect_to_view(&x0, &y0, &x1, &y1)) continue;
        set_clip(x0, y0, x1, y1);
#ifdef HV_PROF
        hv_prof_bar_passes++;
#endif
        draw_bars(pix, pitch, w);
        draw_marquee(pix, pitch, w);
    }
    clip_view();
}

static int dots_moved(const HVWorld *w)
{
    int i, n = w->actor_count;
    if (n > HV_MAX_ACTORS) n = HV_MAX_ACTORS;
    if (n != g_dot_n) return 1;
    for (i = 0; i < n; i++) {
        HVDot d;
        dot_of(w, &w->actors[i], &d);
        if (!g_dot[i].on || d.x != g_dot[i].x || d.y != g_dot[i].y ||
            d.w != g_dot[i].w || d.h != g_dot[i].h)
            return 1;
    }
    return 0;
}

static int dot_same(const HVDot *a, const HVDot *b)
{
    return a->on && b->on && a->x == b->x && a->y == b->y &&
           a->w == b->w && a->h == b->h;
}

/* Terrain stays in g_mini. Only a dot, ore cell, or camera rectangle
   that actually moved is restored and marked dirty. Painting every
   building footprint on each step was a CopyBits of the whole minimap
   once the 24-slot list overflowed. */
static void mini_sync(uint8_t *pix, int pitch, const HVWorld *w,
                      int *n, int *rx, int *ry, int *rw, int *rh, int maxn)
{
    int i, actors, cam_moved, moved, ore_changed;
    int nx, ny, nw, nh;
    int ore_tx, ore_ty, scale;
    HVDot nd;
    if (!w) return;
    ore_changed = g_mini && g_mini_ore >= 0 && w->ore_seq != g_mini_ore;
    ore_tx = w->ore_tx;
    ore_ty = w->ore_ty;
    scale = hv_ui.mini_scale;
    if (!mini_ensure(w)) return;
    cam_rect(w, &nx, &ny, &nw, &nh);
    cam_moved = !g_camr_on || nx != g_camr_x || ny != g_camr_y ||
                nw != g_camr_w || nh != g_camr_h;
    moved = dots_moved(w);
    if (!moved && !cam_moved && !ore_changed) return;
    if (ore_changed && hv_map_in(ore_tx, ore_ty)) {
        int ox = hv_ui.mini_x + ore_tx * scale;
        int oy = hv_ui.mini_y + ore_ty * scale;
        mini_restore(pix, pitch, ox, oy, scale, scale);
        push_rect(n, rx, ry, rw, rh, maxn, ox, oy, scale, scale);
    }
    actors = w->actor_count;
    if (actors > HV_MAX_ACTORS) actors = HV_MAX_ACTORS;
    for (i = 0; i < g_dot_n && i < HV_MAX_ACTORS; i++) {
        int changed = i >= actors;
        if (!g_dot[i].on) continue;
        if (!changed) {
            dot_of(w, &w->actors[i], &nd);
            changed = !dot_same(&g_dot[i], &nd);
        }
        if (!changed) continue;
        mini_restore(pix, pitch, g_dot[i].x, g_dot[i].y, g_dot[i].w, g_dot[i].h);
        push_rect(n, rx, ry, rw, rh, maxn,
                  g_dot[i].x, g_dot[i].y, g_dot[i].w, g_dot[i].h);
    }
    if (cam_moved && g_camr_on) {
        mini_restore(pix, pitch, g_camr_x, g_camr_y, g_camr_w, g_camr_h);
        push_rect(n, rx, ry, rw, rh, maxn, g_camr_x, g_camr_y, g_camr_w, g_camr_h);
    }
    paint_dots(pix, pitch, w);
    paint_cam(pix, pitch, w);
    for (i = 0; i < actors; i++) {
        dot_of(w, &w->actors[i], &nd);
        if (i < g_dot_n && dot_same(&g_dot[i], &nd)) continue;
        push_rect(n, rx, ry, rw, rh, maxn, nd.x, nd.y, nd.w, nd.h);
    }
    if (cam_moved)
        push_rect(n, rx, ry, rw, rh, maxn, nx, ny, nw, nh);
    remember_mini(w);
}

static void patch_status(uint8_t *pix, int pitch, const HVWorld *w, int fps,
                         int *n, int *rx, int *ry, int *rw, int *rh, int maxn)
{
    int i;
    int low = w->power_use > w->power_out;
    if (!g_sf_ok) {
        draw_status(pix, pitch, w, fps);
        push_rect(n, rx, ry, rw, rh, maxn, 0, 0, frame_w(), hv_ui.status_h);
        return;
    }
    for (i = 0; i < SF_COUNT; i++) {
        int v = status_value(w, fps, i);
        int flip = (i == SF_POUT || i == SF_PUSE) && low != g_sf_low;
        if (v == g_sf[i] && !flip) continue;
        paint_digits(pix, pitch, k_sf_x[i], 6, v, k_sf_digits[i], status_color(w, i));
        g_sf[i] = v;
        push_rect(n, rx, ry, rw, rh, maxn, k_sf_x[i], 6, k_sf_digits[i] * 6, 7);
    }
    g_sf_low = low;
    if (g_diag_gen != g_diag_drawn) {
        paint_diag(pix, pitch);
        g_diag_drawn = g_diag_gen;
        push_rect(n, rx, ry, rw, rh, maxn, 396, 4, frame_w() - 398, 12);
    }
}

static int panel_cap(int region)
{
    if (region == 0) return 2;
    if (region == 1) return 4;
    if (region == 2) return 3;
    return 2;
}

static void drop_rect(int *n, int *rx, int *ry, int *rw, int *rh, int i)
{
    int last = *n - 1;
    rx[i] = rx[last];
    ry[i] = ry[last];
    rw[i] = rw[last];
    rh[i] = rh[last];
    *n = last;
}

static void grow_rect(int *rx, int *ry, int *rw, int *rh, int dst, int src)
{
    int x1 = rx[dst];
    int y1 = ry[dst];
    int x2 = x1 + rw[dst];
    int y2 = y1 + rh[dst];
    if (rx[src] < x1) x1 = rx[src];
    if (ry[src] < y1) y1 = ry[src];
    if (rx[src] + rw[src] > x2) x2 = rx[src] + rw[src];
    if (ry[src] + rh[src] > y2) y2 = ry[src] + rh[src];
    rx[dst] = x1;
    ry[dst] = y1;
    rw[dst] = x2 - x1;
    rh[dst] = y2 - y1;
}

/* Keep each panel to a handful of rectangles so CopyBits stays a few
   traps, without unioning the status strip with the map. */
static void tighten_rects(int *n, int *rx, int *ry, int *rw, int *rh, int maxn)
{
    int guard = 0;
    if (maxn < 1) maxn = 1;
    while (*n > 1 && guard++ < 80) {
        int i, j, bi = -1, bj = -1;
        int best = 0x7fffffff;
        int over = 0;
        int counts[4] = {0, 0, 0, 0};
        for (i = 0; i < *n; i++) {
            int r = region_of(rx[i], ry[i], rw[i], rh[i]);
            if (r < 0 || r > 3) r = 1;
            counts[r]++;
            if (counts[r] > panel_cap(r)) over = 1;
        }
        if (*n <= maxn && !over) break;
        for (i = 0; i < *n; i++) {
            int ri = region_of(rx[i], ry[i], rw[i], rh[i]);
            for (j = i + 1; j < *n; j++) {
                int rj = region_of(rx[j], ry[j], rw[j], rh[j]);
                int waste;
                if (ri != rj) continue;
                if (over && counts[ri] <= panel_cap(ri)) continue;
                waste = union_waste(rx[i], ry[i], rw[i], rh[i],
                                    rx[j], ry[j], rw[j], rh[j]);
                if (waste < best) {
                    best = waste;
                    bi = i;
                    bj = j;
                }
            }
        }
        if (bi < 0) break;
        grow_rect(rx, ry, rw, rh, bi, bj);
        drop_rect(n, rx, ry, rw, rh, bj);
    }
}

/* A squad mate's box often misses the previous one by a pixel, so the
   list keeps several rects that all cover the same sprites. Fold a
   pair when the union adds only a little empty ground. Each merge
   drops one entry, so restarting the scan still finishes. */
#define HV_MERGE_WASTE 512

static void coalesce_rects(int *n, int *rx, int *ry, int *rw, int *rh)
{
    int i = 0;
    while (i < *n) {
        int j, merged = 0;
        for (j = 0; j < *n; j++) {
            if (j == i) continue;
            if (region_of(rx[i], ry[i], rw[i], rh[i]) !=
                region_of(rx[j], ry[j], rw[j], rh[j]))
                continue;
            if (union_waste(rx[i], ry[i], rw[i], rh[i],
                            rx[j], ry[j], rw[j], rh[j]) > HV_MERGE_WASTE)
                continue;
            grow_rect(rx, ry, rw, rh, i, j);
            drop_rect(n, rx, ry, rw, rh, j);
            merged = 1;
            break;
        }
        if (!merged) i++;
        else i = 0;
    }
}

int hv_frame(uint8_t *pix, int pitch, const HVWorld *w, int fps,
             int *rx, int *ry, int *rw, int *rh, int max_rects)
{
    int n = 0;
    int full;
    unsigned sh, ph;
    if (!w || !pix || !rx || !ry || !rw || !rh || max_rects <= 0) return 0;
    if (pitch < hv_ui.frame_w) return 0;
    clip_view();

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
        g_side_hash = hash_side(w);
        g_prog_hash = hash_prog(w);
        g_side_credits = w->credits;
        g_cargo_vis = w->haul_cargo;
        save_snaps(w);
        push_rect(&n, rx, ry, rw, rh, max_rects, 0, 0, frame_w(), hv_ui.status_h);
        push_rect(&n, rx, ry, rw, rh, max_rects, hv_ui.view_x, hv_ui.view_y,
                  hv_ui.view_w, hv_ui.view_h);
        push_rect(&n, rx, ry, rw, rh, max_rects, hv_ui.side_x, hv_ui.side_y,
                  hv_ui.side_w, hv_ui.side_h);
        tighten_rects(&n, rx, ry, rw, rh, max_rects);
        return n;
    }

    if (w->cam_x != g_cam_x || w->cam_y != g_cam_y) {
        int dx = w->cam_x - g_cam_x;
        int dy = w->cam_y - g_cam_y;
        int phase = w->tick >> 3;
        if (!shift_cache(dx, dy))
            build_cache(w);
        else {
            if (dy > 0)
                paint_strip(w, 0, g_cache_h - dy, g_cache_w, g_cache_h);
            if (dy < 0)
                paint_strip(w, 0, 0, g_cache_w, -dy);
            if (dx > 0)
                paint_strip(w, g_cache_w - dx, 0, g_cache_w, g_cache_h);
            if (dx < 0)
                paint_strip(w, 0, 0, -dx, g_cache_h);
            if (phase != g_phase) {
                int wx, wy, ww, wh;
                refresh_water(w, &wx, &wy, &ww, &wh);
            }
            if (w->ore_seq != g_ore)
                refresh_tile(w, w->ore_tx, w->ore_ty);
        }
        blit_cache(pix, pitch);
        draw_all_actors(pix, pitch, w);
        push_rect(&n, rx, ry, rw, rh, max_rects, hv_ui.view_x, hv_ui.view_y,
                  hv_ui.view_w, hv_ui.view_h);
        g_cam_x = w->cam_x;
        g_cam_y = w->cam_y;
        g_phase = phase;
        g_ore = w->ore_seq;
    } else {
        int vx[40], vy[40], vw[40], vh[40], vn = 0;
        int i, lim, phase, on, mx, my, mw, mh;
        phase = w->tick >> 3;
        if (phase != g_phase) {
            int wx, wy, ww, wh;
            if (refresh_water(w, &wx, &wy, &ww, &wh))
                push_rect(&vn, vx, vy, vw, vh, 40, wx, wy, ww, wh);
            g_phase = phase;
        }
        if (w->ore_seq != g_ore) {
            refresh_tile(w, w->ore_tx, w->ore_ty);
            push_rect(&vn, vx, vy, vw, vh, 40,
                      hv_ui.view_x + w->ore_tx * HV_TILE - w->cam_x,
                      hv_ui.view_y + w->ore_ty * HV_TILE - w->cam_y,
                      HV_TILE, HV_TILE);
            g_ore = w->ore_seq;
        }
        if (w->haul_cargo != g_cargo_vis &&
            w->haul_actor >= 0 && w->haul_actor < w->actor_count) {
            int bx, by, bw, bh;
            if (g_snap[w->haul_actor].alive)
                push_rect(&vn, vx, vy, vw, vh, 40,
                          g_snap[w->haul_actor].bx, g_snap[w->haul_actor].by,
                          g_snap[w->haul_actor].bw, g_snap[w->haul_actor].bh);
            actor_bbox(w, &w->actors[w->haul_actor], &bx, &by, &bw, &bh);
            push_rect(&vn, vx, vy, vw, vh, 40, bx, by, bw, bh);
        }
        g_cargo_vis = w->haul_cargo;
        lim = w->actor_count > g_snap_n ? w->actor_count : g_snap_n;
        if (lim > HV_MAX_ACTORS) lim = HV_MAX_ACTORS;
        for (i = 0; i < lim; i++) {
            int alive = i < w->actor_count;
            if (!alive && !g_snap[i].alive) continue;
            if (!alive) {
                push_rect(&vn, vx, vy, vw, vh, 40,
                          g_snap[i].bx, g_snap[i].by, g_snap[i].bw, g_snap[i].bh);
                continue;
            }
            if (snap_changed(&g_snap[i], &w->actors[i])) {
                int bx, by, bw, bh;
                if (g_snap[i].alive)
                    push_rect(&vn, vx, vy, vw, vh, 40,
                              g_snap[i].bx, g_snap[i].by, g_snap[i].bw, g_snap[i].bh);
                actor_bbox(w, &w->actors[i], &bx, &by, &bw, &bh);
                push_rect(&vn, vx, vy, vw, vh, 40, bx, by, bw, bh);
            }
        }
        marquee_box(w, &mx, &my, &mw, &mh, &on);
        if (on != g_mq || (on && (mx != g_mqx || my != g_mqy || mw != g_mqw || mh != g_mqh))) {
            if (g_mq)
                push_rect(&vn, vx, vy, vw, vh, 40, g_mqx, g_mqy, g_mqw, g_mqh);
            if (on)
                push_rect(&vn, vx, vy, vw, vh, 40, mx, my, mw, mh);
        }
        if (vn > 0) {
            coalesce_rects(&vn, vx, vy, vw, vh);
            for (i = 0; i < vn; i++)
                restore_rect(pix, pitch, vx[i], vy[i], vw[i], vh[i]);
            draw_actors_for_rects(pix, pitch, w, vx, vy, vw, vh, vn);
            for (i = 0; i < vn; i++)
                push_rect(&n, rx, ry, rw, rh, max_rects, vx[i], vy[i], vw[i], vh[i]);
        }
    }

    patch_status(pix, pitch, w, fps, &n, rx, ry, rw, rh, max_rects);
    sh = hash_side(w);
    ph = hash_prog(w);
    if (sh != g_side_hash) {
        draw_side(pix, pitch, w);
        push_rect(&n, rx, ry, rw, rh, max_rects, hv_ui.side_x, hv_ui.side_y,
                  hv_ui.side_w, hv_ui.side_h);
        g_side_hash = sh;
        g_prog_hash = ph;
        g_side_credits = w->credits;
    } else {
        if (w->credits != g_side_credits) {
            int bx, by, bw, bh;
            if (paint_side_credits(pix, pitch, w, &bx, &by, &bw, &bh))
                push_rect(&n, rx, ry, rw, rh, max_rects, bx, by, bw, bh);
            g_side_credits = w->credits;
        }
        if (ph != g_prog_hash) {
            int bx, by, bw, bh;
            if (paint_queue_bar(pix, pitch, w, &bx, &by, &bw, &bh))
                push_rect(&n, rx, ry, rw, rh, max_rects, bx, by, bw, bh);
            paint_tab_bars(pix, pitch, w, &n, rx, ry, rw, rh, max_rects);
            g_prog_hash = ph;
        }
        mini_sync(pix, pitch, w, &n, rx, ry, rw, rh, max_rects);
    }
    g_tick = w->tick;
    save_snaps(w);
    tighten_rects(&n, rx, ry, rw, rh, max_rects);
    return n;
}
