/* OpenHV Classic — GPLv3. Indexed 8-bit software renderer. */
#ifndef HV_RENDER_H
#define HV_RENDER_H

#include "hv_types.h"

/* pix is a row-major 8-bit buffer, pitch bytes per row, at least
   HV_SCREEN_W by HV_SCREEN_H. Index 0 is transparent and is not used
   as a drawn colour except where a panel explicitly wants white-key. */
void hv_render(const HVWorld *w, uint8_t *pix, int pitch, int fps);

/* Player-colour remap. Indices 48..63 (OpenHV green ramp, bright to
   dark stored as 63..48) become the faction ramp. Other indices,
   including 0 and 255, pass through. */
int hv_remap_index(int owner, int index);

const uint8_t *hv_palette_rgb(void);

#endif
