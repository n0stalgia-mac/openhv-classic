/* Host-only counters. The 68k and PPC builds leave these at zero. */
#ifndef HV_PROF_H
#define HV_PROF_H

#ifdef HV_PROF
#include <time.h>
extern int hv_prof_blits;
extern int hv_prof_actor_draws;
extern int hv_prof_bar_passes;
extern int hv_prof_span_px;
extern int hv_prof_restore_px;
extern int hv_prof_paths;
extern int hv_prof_expanded;
extern clock_t hv_prof_path_clk;
extern clock_t hv_prof_tick_clk;
#define HV_PROF_INC(v) do { (v)++; } while (0)
#define HV_PROF_ADD(v, n) do { (v) += (n); } while (0)
#else
#define HV_PROF_INC(v) do { } while (0)
#define HV_PROF_ADD(v, n) do { (void)(n); } while (0)
#endif

#endif
