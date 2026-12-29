/* OpenHV Classic — GPLv3. Actors, orders, camera, input. */
#ifndef HV_WORLD_INCLUDED
#define HV_WORLD_INCLUDED

#include "hv_types.h"

void hv_world_init(HVWorld *w);
void hv_world_tick(HVWorld *w);
void hv_world_key(HVWorld *w, int key);
void hv_world_mouse_down(HVWorld *w, int x, int y, int shift);
void hv_world_mouse_move(HVWorld *w, int x, int y);
void hv_world_mouse_up(HVWorld *w, int x, int y, int shift);
void hv_world_center_tile(HVWorld *w, int tx, int ty);
int hv_world_selected_count(const HVWorld *w);
int hv_world_player_units(const HVWorld *w);

#endif /* HV_WORLD_INCLUDED */
