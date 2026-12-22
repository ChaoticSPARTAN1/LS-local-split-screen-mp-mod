// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the size of each player's minimap in their half (ChaoticSPARTAN1 2026-11-22: "the minimap is way too big"; ledger
// B118, RC3.0.1). Credit: ChaoticSPARTAN1.
//
// Both maps were drawn at the whole picture's size in each half (rc2-auto-7, HUD full size): player 1's is the game's
// own MapMenu_00 screen (its canvas fitted into his half, coop_local_hud_anchor.h P1FitFor), player 2's is the module's
// picture with her icons and marks (coop_local_minimap.h PictureBox). Now each is drawn at a share of that size,
// shrunk toward the bottom right corner of the player's half, so it stays in that corner with the same margins scaled,
// away from the other HUD pieces. Player 1's map's own pieces (the small keys of MapMenu_00) shrink with it, and the
// module's marks over his map and her icons and arrows on hers follow their map's box.
//
//   LICHII_COOP_LOCAL_MINIMAP_SCALE=<percent>   25 to 100, default 50 (100 = RC3.0's size). Outside 25..100 it is held at
//                                               the nearest end; anything not a number: the default. The kit's
//                                               coop-options.ini may carry the line (the module reads LICHII_COOP_ lines
//                                               there when the launcher did not set the name), so it changes without a
//                                               rebuild: close the game, edit the line, start again.
// Nothing here acts unless the views are split (both callers are split-only), so single player and the normal co-op
// launch are unchanged. Each player still hides or shows their own map: player 2 with her left stick
// (LICHII_COOP_LOCAL_P2MAP_TOGGLE), player 1 with the game's own map toggle.
//
// Standard C++ only, so the tests build it (tests/lichii/local_minimap_scale_test.cpp).
#pragma once

#include <cstdlib>
#include <string_view>

#include "coop_local_hud.h"

namespace CoopLocalMinimapScale {

inline constexpr int kDefaultPercent = 50;
inline constexpr int kLeastPercent = 25;
inline constexpr int kMostPercent = 100;

// The percent from the switch's text (nullptr: unset). A comment after the number (" # ..." or " ; ...", as a hand-edited
// coop-options.ini line may carry) is left out (review 1).
inline int PercentFrom(const char* v) {
    if (v == nullptr) return kDefaultPercent;
    std::string_view s(v);
    if (const std::size_t c = s.find_first_of("#;"); c != std::string_view::npos) s = s.substr(0, c);
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '%' || s.back() == '\r')) s.remove_suffix(1);
    if (s.empty() || s.size() > 6) return kDefaultPercent;
    int n = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return kDefaultPercent;
        n = n * 10 + (c - '0');
    }
    if (n < kLeastPercent) return kLeastPercent;
    if (n > kMostPercent) return kMostPercent;
    return n;
}
inline int Percent() {
    static const int p = PercentFrom(std::getenv("LICHII_COOP_LOCAL_MINIMAP_SCALE"));
    return p;
}
inline float Factor() { return static_cast<float>(Percent()) / 100.0f; }

// `b` shrunk by `f` (0 < f <= 1) toward its bottom right corner (the corner of the half the map's box is anchored to).
// f outside (0, 1]: `b` as it is.
inline CoopLocalHud::Box TowardBottomRight(const CoopLocalHud::Box& b, float f) {
    if (!(f > 0.0f) || !(f < 1.0f) || !(b.w > 0) || !(b.h > 0)) return b;
    return {b.x + b.w * (1.0f - f), b.y + b.h * (1.0f - f), b.w * f, b.h * f};
}

}  // namespace CoopLocalMinimapScale
