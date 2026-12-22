/* SPDX-License-Identifier: GPL-3.0-or-later
   Co-op split screen: each view in its own part of the picture (oot-remake-multiplayer, PLAN-local-splitscreen.md
   "Game-side split"; our patch 0026). nx2/coop_local_views.py puts C after the gameplay view build's ratio load and
   after the uniform-buffer fill's projection-row loads (where nx2/oot_jitter.py adds the upscalers' jitter); the C asks
   host/coop_bridge.c, which asks the module's optional exports below on the game's thread. A module without them: the
   game as shipped. The same file is in Hookshot's host/ through our patch and in our repository (hookshot/src). Plain C. */
#ifndef HOS_COOP_LOCAL_VIEWS_H
#define HOS_COOP_LOCAL_VIEWS_H
#include <stdint.h>

/* The gameplay view's camera ratio, about to go into `projection` (+0xb0): the module may change *ratio (the view's
   own shape, for the projection and culling). */
typedef void (*hos_coop_local_view_ratio_fn)(uint64_t projection, uint64_t camera, float *ratio);

/* A view's projection rows as the uniform buffers will get them (row 0, row 1, the w row; any may be 0 at a site that
   has not loaded it). site 0: the view-projection block (all three), 1: the second block's row 0, 2: its row 1. The
   module may change r0 / r1 in place (the view into its rect). */
typedef void (*hos_coop_local_view_rows_fn)(uint64_t view, float *r0, float *r1, const float *r3, int site);

/* (for the renderer: AMD FSR 4 must not take the shift for jitter) The clip-space centre the module puts the scene's
   view at, x then y; 0 0 when none. The module's optional export hos_coop_local_view_shift, found by the renderer
   itself (gpu/vk/vk_coop.cpp, as the drawing exports; patch 0027 for gpu/vk/vk_temporal.cpp). */
typedef void (*hos_coop_local_view_shift_fn)(float out[2]);

#endif
