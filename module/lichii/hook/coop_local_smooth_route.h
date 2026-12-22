// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (smooth-flicker): which route "Smooth" runs on. Credit: ChaoticSPARTAN1.
//
// Far objects (a torch, the cliff behind the cave mouth) dropped out of single frames of player 1's half on the Smooth
// route only (Coop-v3/OCC-FLICKER.md: 141 of 1200 frames on "split by poc", 0 of 1201 on "split by alt", same launch,
// same spot; not the occlusion counts). The squeezed route ("poc") draws each view squeezed into its half of the WHOLE
// picture and leans on a set of renderer repairs that only it needs (the effects' matrix copies, sparkles, exposure,
// occlusion, the keep). The stamped route ("alt") draws each view unsqueezed at its part's own size and needs none.
// With this switch Smooth uses the stamped route too whenever the renderer says it can take it; the renderer then
// stretches each view (no FSR 4 context, no jitter). The squeezed route stays the fall-back (not ready, a loss).
//
// LICHII_COOP_LOCAL_SMOOTH_ROUTE: unset, empty or "alt": on. "poc" or "0": off (Smooth squeezed, as before).
// Needs the renderer's half (RX_VK_SPLIT_SMOOTH_ALT, on unless =0): Smooth is stamped only while the renderer's report
// carries smooth_views 1 (hos_coop_local_views2.h). An older renderer (that byte was reserved, 0) or =0: nothing is
// stamped while Smooth is chosen, also after FSR 4 was used in the session, and Smooth stays squeezed, as before.
// Smooth never takes the Native route (coop_local_viewmgr.h PickRoute): Full and Automatic give it the stamped route.
// Standard C++ only, so the tests build it.
#pragma once

#include <cstdlib>
#include <string_view>

namespace CoopLocalSmoothRoute {

inline bool From(const char* word) {
    if (word == nullptr) return true;
    const std::string_view w(word);
    return !(w == "poc" || w == "0");
}
inline bool FromEnv() { return From(std::getenv("LICHII_COOP_LOCAL_SMOOTH_ROUTE")); }

}  // namespace CoopLocalSmoothRoute
