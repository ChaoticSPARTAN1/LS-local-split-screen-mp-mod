// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's magic bar at the place and size the game's own HUD gives it (ledger B090).
//
// RC2 put her bar 8 grid units under her heart pictures (whose square has margin round the heart), 7 thick (the base
// texture's 21 pixels at 2160 lines, but the game stretches it), 169 a level, starting 18.5 left of the first heart's
// middle. On the real hardware (ChaoticSPARTAN1's photo 2, coop_local_hud.h's 1280 x 720 grid, the heart step as the ruler:
// 24 px of the photo = 26 units):
// - thickness: the game's own pane, PaMpGauge_00 P_GaugeBase_00 / P_Gauge_01, is 768 x 32 of the 3840-wide layout,
//   so 32 / 3 = 10.7 units; the photo has 10 px = 10.8;
// - length: that pane is the double meter [inferred: two levels of OOTRR's 240 MP, docs/mods.md], so one level is
//   384 / 3 = 128; the photo's one-level bar is 117 px = 127 units, eight fill segments 14.6 px apart (at 10.7
//   thick the module's segment is 10.7 x 64 / 43 = 15.9 units = 14.7 px);
// - place: the bar's middle 23 units under the hearts' middle (photo: 21.3 px), and its left end 11 units left of the
//   first heart's middle (photo: 10 px).
// LICHII_COOP_LOCAL_P2MP_PLACE=0: RC2's place and size. LICHII_COOP_LOCAL_P2MP_BELOW=<grid units, 10 to 40>: another
// distance from the hearts' middle (to match player 1's game bar in a round's still without a rebuild; default 23).
// Player 1's half is the game's own HUD and is not touched.
// Nothing here acts unless player 2's HUD is drawn, which is only in local split with player 2 in play.
//
// Standard C++ only, so the tests build it. Credit: ChaoticSPARTAN1.
#pragma once

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>

namespace CoopLocalMpBar {

inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_P2MP_PLACE")) {
    return !(value != nullptr && std::strcmp(value, "0") == 0);
}
// Read once (the draw thread asks every frame).
inline bool Enabled() {
    static const bool on = On();
    return on;
}

inline constexpr float kBelowDefault = 23.0f;   // the bar's middle under the (last row of) hearts' middle [photo 2]
// The distance under the hearts, from LICHII_COOP_LOCAL_P2MP_BELOW (a number from 10 to 40), else kBelowDefault.
inline float BelowFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P2MP_BELOW")) {
    if (value == nullptr || *value == 0) return kBelowDefault;
    char* end = nullptr;
    const float v = std::strtof(value, &end);
    return end != nullptr && *end == 0 && v >= 10.0f && v <= 40.0f ? v : kBelowDefault;
}
inline float Below() {
    static const float below = BelowFrom();
    return below;
}

inline constexpr float kThick = 32.0f / 3.0f;     // P_GaugeBase_00 / P_Gauge_01's height (layout units / 3)
inline constexpr float kLevelW = 384.0f / 3.0f;   // half of the 768-wide pane: one level of two
inline constexpr float kLeft = 11.0f;             // its left end left of the first heart's middle [photo 2]

// A rectangle in the HUD's 1280 x 720 grid, y down.
struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};

// The bar for `levels` (1 = one level of magic, 2 = the double meter), under hearts whose first one's middle is at
// `heart_x` and whose last row's middle is at `row_mid`; its middle `below` under that.
inline Rect Place(float heart_x, float row_mid, float levels, float below = Below()) {
    return {heart_x - kLeft, row_mid + below - kThick / 2, kLevelW * levels, kThick};
}

// ---- The round's probe (B090) -------------------------------------------------------------------------------------
// What her bar is drawn as, for the log, once per MPMax she has (at most 8 lines). Levels as coop_local_hud.h Place:
// 240 MP a level, OOTRR's (docs/mods.md) [guess for the game's own meter: the round's still of player 1's game bar
// at MPMax 240 decides; if his bar is twice or half hers, the level is not 240].
inline float Levels(int mp_max) { return std::clamp(mp_max / 240.0f, 0.25f, 2.0f); }
inline std::string Says(int mp_max, bool on, float below) {
    const float levels = Levels(mp_max);
    char text[384];
    if (on) {
        const Rect r = Place(0, 0, levels, below);
        std::snprintf(text, sizeof text,
                      "local co-op: player 2's magic bar (rc2hud-25): MPMax %d = %.2f level(s), drawn %.1f x %.1f grid "
                      "units, its middle %.1f under her last row of hearts' middle, left end %.1f left of her first "
                      "heart's middle (the hardware's place)",
                      mp_max, levels, r.w, r.h, below, kLeft);
    } else {
        std::snprintf(text, sizeof text,
                      "local co-op: player 2's magic bar (rc2hud-25): MPMax %d = %.2f level(s), RC2's place and size "
                      "(LICHII_COOP_LOCAL_P2MP_PLACE=0)",
                      mp_max, levels);
    }
    return text;
}
inline std::optional<std::string> Probe(int mp_max, bool on = Enabled(), float below = Below()) {
    static int said = 0, times = 0;
    if (mp_max <= 0 || mp_max == said || times >= 8) return std::nullopt;
    said = mp_max, times++;
    return Says(mp_max, on, below);
}

}  // namespace CoopLocalMpBar
