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
void hv_map_block_rect(HVMap *m, int x, int y, int w, int h);
int hv_map_count_res(const HVMap *m, int res);
int hv_map_terrain_blocks(int kind);

#endif /* HV_MAP_INCLUDED */
