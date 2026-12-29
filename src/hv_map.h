/* OpenHV Classic — GPLv3. Tile map queries. */
#ifndef HV_MAP_INCLUDED
#define HV_MAP_INCLUDED

#include "hv_types.h"

void hv_map_init(HVMap *m);
int hv_map_in(int x, int y);
int hv_map_passable(const HVMap *m, int x, int y);
int hv_map_kind_at(const HVMap *m, int x, int y);
int hv_map_var_at(const HVMap *m, int x, int y);
int hv_map_res_at(const HVMap *m, int x, int y);
int hv_map_res_var_at(const HVMap *m, int x, int y);
int hv_map_ore_at(const HVMap *m, int x, int y);
/* Remove up to n ore. Returns the amount taken and writes the resource
   type that was there. Clears the deposit overlay when the cell empties. */
int hv_map_take_ore(HVMap *m, int x, int y, int n, int *res_out);
int hv_map_ore_total(const HVMap *m, int res);
void hv_map_block_rect(HVMap *m, int x, int y, int w, int h);
int hv_map_count_res(const HVMap *m, int res);
int hv_map_terrain_blocks(int kind);

#endif /* HV_MAP_INCLUDED */
