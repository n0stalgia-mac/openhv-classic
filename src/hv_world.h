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
int hv_world_move_count(const HVWorld *w);

/* Production. type is an HV_TYPE_*. Returns 1 when the item was queued. */
int hv_world_enqueue(HVWorld *w, int type);
int hv_world_can_place(const HVWorld *w, int type, int tx, int ty);
int hv_prod_tab_count(int tab);
int hv_prod_type(int tab, int index);
int hv_prod_cost_of(int type);
const char *hv_prod_label(int type);
void hv_ui_tab_rect(int tab, int *x, int *y, int *w, int *h);
void hv_ui_item_rect(int index, int n, int *x, int *y, int *w, int *h);

#endif /* HV_WORLD_INCLUDED */
