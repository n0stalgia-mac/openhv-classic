/* OpenHV Classic — GPLv3. A* with corner-cutting prevention.
   Scratch buffers are static so the 68020 stack stays small. */
#include "hv_path.h"

#include <string.h>

#define HV_PATH_MAX_DIM 48

static int16_t g_gscore[HV_PATH_MAX_DIM * HV_PATH_MAX_DIM];
static int16_t g_parent[HV_PATH_MAX_DIM * HV_PATH_MAX_DIM];
static uint8_t g_closed[HV_PATH_MAX_DIM * HV_PATH_MAX_DIM];
static int16_t g_chain[HV_PATH_MAX_DIM * HV_PATH_MAX_DIM];

typedef struct HVHeapItem {
    int16_t f;
    int16_t g;
    int16_t idx;
} HVHeapItem;

static HVHeapItem g_heap[4096];
static int g_heap_n;

static void heap_push(int f, int g, int idx)
{
    int i;
    if (g_heap_n >= (int)(sizeof g_heap / sizeof g_heap[0])) return;
    i = g_heap_n++;
    while (i > 0) {
        int p = (i - 1) >> 1;
        if (g_heap[p].f <= f) break;
        g_heap[i] = g_heap[p];
        i = p;
    }
    g_heap[i].f = (int16_t)f;
    g_heap[i].g = (int16_t)g;
    g_heap[i].idx = (int16_t)idx;
}

static int heap_pop(HVHeapItem *out)
{
    int i;
    HVHeapItem last;
    if (g_heap_n <= 0) return 0;
    *out = g_heap[0];
    last = g_heap[--g_heap_n];
    i = 0;
    for (;;) {
        int l = i * 2 + 1;
        int r = l + 1;
        int s = i;
        if (l < g_heap_n && g_heap[l].f < last.f) s = l;
        if (r < g_heap_n && g_heap[r].f < (s == i ? last.f : g_heap[s].f)) s = r;
        if (s == i) break;
        g_heap[i] = g_heap[s];
        i = s;
    }
    if (g_heap_n > 0) g_heap[i] = last;
    return 1;
}

static int heuristic(int x, int y, int gx, int gy)
{
    int dx = x > gx ? x - gx : gx - x;
    int dy = y > gy ? y - gy : gy - y;
    int mn = dx < dy ? dx : dy;
    int mx = dx < dy ? dy : dx;
    return 14 * mn + 10 * (mx - mn);
}

int hv_astar(const uint8_t *blocked, int mw, int mh,
             int x0, int y0, int x1, int y1,
             uint8_t *ox, uint8_t *oy, int max_path,
             int budget, int *reached)
{
    static const int dxs[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static const int dys[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    static const int costs[8] = {10, 10, 10, 10, 14, 14, 14, 14};
    int start, goal, expansions, best, best_h, cells;
    HVHeapItem item;

    if (reached) *reached = 0;
    if (!blocked || !ox || !oy || max_path <= 0) return 0;
    if (mw < 1 || mh < 1 || mw > HV_PATH_MAX_DIM || mh > HV_PATH_MAX_DIM) return 0;
    if (x0 < 0 || y0 < 0 || x1 < 0 || y1 < 0) return 0;
    if (x0 >= mw || y0 >= mh || x1 >= mw || y1 >= mh) return 0;
    if (x0 == x1 && y0 == y1) return 0;
    start = y0 * mw + x0;
    goal = y1 * mw + x1;
    if (blocked[start] || blocked[goal]) return 0;
    if (budget <= 0) budget = 1024;

    cells = HV_PATH_MAX_DIM * HV_PATH_MAX_DIM;
    memset(g_gscore, 0xff, sizeof g_gscore);
    memset(g_parent, 0xff, sizeof g_parent);
    memset(g_closed, 0, (size_t)cells);
    g_heap_n = 0;
    (void)cells;

    g_gscore[start] = 0;
    g_parent[start] = -1;
    heap_push(heuristic(x0, y0, x1, y1), 0, start);
    best = start;
    best_h = heuristic(x0, y0, x1, y1);
    expansions = 0;

    while (heap_pop(&item)) {
        int cur = item.idx;
        int cx, cy, k, h;
        if (cur < 0) continue;
        if (g_closed[cur]) continue;
        if (g_gscore[cur] != item.g) continue;
        g_closed[cur] = 1;
        expansions++;
        cx = cur % mw;
        cy = cur / mw;
        h = heuristic(cx, cy, x1, y1);
        if (h < best_h) {
            best_h = h;
            best = cur;
        }
        if (cur == goal) {
            best = goal;
            if (reached) *reached = 1;
            break;
        }
        if (expansions >= budget) break;
        for (k = 0; k < 8; k++) {
            int nx = cx + dxs[k];
            int ny = cy + dys[k];
            int ni, ng;
            if (nx < 0 || ny < 0 || nx >= mw || ny >= mh) continue;
            ni = ny * mw + nx;
            if (blocked[ni]) continue;
            /* Diagonal steps may not clip a blocked orthogonal corner. */
            if (dxs[k] != 0 && dys[k] != 0) {
                if (blocked[cy * mw + nx] || blocked[ny * mw + cx]) continue;
            }
            if (g_closed[ni]) continue;
            ng = (int)g_gscore[cur] + costs[k];
            if (g_gscore[ni] >= 0 && ng >= g_gscore[ni]) continue;
            g_gscore[ni] = (int16_t)ng;
            g_parent[ni] = (int16_t)cur;
            heap_push(ng + heuristic(nx, ny, x1, y1), ng, ni);
        }
    }

    if (best == start) return 0;

    {
        int n = 0;
        int cur = best;
        int guard = mw * mh + 2;
        while (cur != start && cur >= 0 && n < mw * mh && guard-- > 0) {
            g_chain[n++] = (int16_t)cur;
            cur = g_parent[cur];
        }
        if (n > max_path) {
            /* Keep the steps that leave the start, drop the far tail. */
            int drop = n - max_path;
            int i;
            for (i = 0; i < max_path; i++)
                g_chain[i] = g_chain[i + drop];
            /* After the shift, g_chain[0] is no longer the goal end.
               The walk stored goal first, so index 0 was the goal and
               index n-1 was the first step. Dropping `drop` from the
               front (goal side) leaves the first steps. Wait: we stored
               goal at [0] and first step at [n-1]. To keep the first
               steps we must drop the goal side, which is the low indices.
               drop = n - max_path, shift left by drop removes the goal
               side and leaves the start side. Yes. */
            n = max_path;
            if (reached) *reached = 0;
        }
        {
            int i;
            for (i = 0; i < n; i++) {
                int c = g_chain[n - 1 - i];
                ox[i] = (uint8_t)(c % mw);
                oy[i] = (uint8_t)(c / mw);
            }
        }
        return n;
    }
}
