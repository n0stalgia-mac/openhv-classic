/* OpenHV Classic — GPLv3. Indexed 8-bit software renderer. */
#ifndef HV_RENDER_H
#define HV_RENDER_H

#include "hv_types.h"

/* pix is a row-major 8-bit buffer, pitch bytes per row, at least
   hv_ui.frame_w by hv_ui.frame_h. Index 0 is transparent. */
void hv_render(const HVWorld *w, uint8_t *pix, int pitch, int fps);

/* Incremental frame. Draws into a persistent buffer and appends the
   screen rectangles that changed. Returns how many rectangles were
   written (0 when nothing changed). Call hv_frame_reset after the
   buffer is discarded or the window is uncovered. */
int hv_frame(uint8_t *pix, int pitch, const HVWorld *w, int fps,
             int *rx, int *ry, int *rw, int *rh, int max_rects);
void hv_frame_reset(void);

/* Player-colour remap. Indices 48..63 (OpenHV green ramp, bright to
   dark stored as 63..48) become the faction ramp. Other indices,
   including 0 and 255, pass through. */
int hv_remap_index(int owner, int index);

const uint8_t *hv_palette_rgb(void);

#endif
