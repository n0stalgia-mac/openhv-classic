/* OpenHV Classic — GPLv3. 8-directional A* on a blocked grid. */
#ifndef HV_PATH_H
#define HV_PATH_H

#include <stdint.h>

/* blocked is row-major, non-zero = impassable. mw and mh must be 1..48.
   Writes up to max_path waypoints, not including the start tile.
   *reached is 1 when the goal itself was expanded.
   Returns the waypoint count, or 0 when no step is possible.
   Expands at most budget nodes (use HV_ASTAR_BUDGET). A short budget
   still returns a partial path toward the goal. */
int hv_astar(const uint8_t *blocked, int mw, int mh,
             int x0, int y0, int x1, int y1,
             uint8_t *ox, uint8_t *oy, int max_path,
             int budget, int *reached);

#endif
