// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the rupee counter pops up when the count changes, as the game's own does, instead of staying on screen
// (stream rc2ui-hud2, 2026-11-21). Credit: ChaoticSPARTAN1.
//
// What the game does: no rupee counter at rest. ChaoticSPARTAN1's photo of the real Switch 2 HUD (single player) shows hearts,
// the d-pad row, the item button and the minimap only; the game's PlayerStatus_00 layout has no rupees. Its
// NumDisplay_00 screen (N_InOut_00, FlushIn / FlushOut) slides in at the top right when a count changes and slides out
// again (hudfit, integration/pending/hudfit.md: its panes sum to 1199, 926 of the +-1920 x +-1080 layout).
// What the module did (hudfit): player 2's counter at the bottom left of her half and player 1's at the bottom left of
// his, drawn ALL the time. That is the counter ChaoticSPARTAN1 saw "stick around forever".
//
// Now (LICHII_COOP_LOCAL_RUPEES_POP, on unless "0"):
//  - player 2's counter shows when the (shared) count changes, stays kHoldMs after the last change, then fades out in
//    kFadeMs. Never at rest, never for the first count read (joining, a load), never while the count cannot be read,
//    and never for a change across a gap of more than kGapMs in the HUD's draws (review S2: a load, a rejoin).
//  - (review B2) not drawn in a half whose player has a quick swap carousel up (coop_local_hud2_gate.h); its timer
//    runs on under it.
//  - it goes where the game's NumDisplay_00 is: the top right of her HUD box, left of her B button (kNumX, kNumY)
//    [guess from the layout's pane sum: not seen in a still yet]. LICHII_COOP_LOCAL_RUPEES_POP_AT=bottom: hudfit's
//    place (bottom left of her half) instead.
//  - player 1's half is the game's own HUD, so the game's own NumDisplay_00 pops up there: the module draws no counter
//    in his half. LICHII_COOP_LOCAL_P1_RUPEES=1: the module's pop-up in his half as well (at the same place in his
//    half), for when a still shows the game's own does not come.
// LICHII_COOP_LOCAL_RUPEES_POP=0: both counters always on, as before (LICHII_COOP_LOCAL_P1_RUPEES=0 still drops his).
//
// Standard C++ only, so the tests build it (tests/lichii/local_hud2_test.cpp).
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <string>

#include "coop_local_hud.h"

namespace CoopLocalRupeePop {

using CoopLocalHud::Box;

// ---- Switches (read once by the callers) --------------------------------------------------------------------------
inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_RUPEES_POP")) { return !CoopLocalHud::Off(value); }
enum class At : std::uint8_t { top, bottom };
inline At AtFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_RUPEES_POP_AT")) {
    return value != nullptr && std::strcmp(value, "bottom") == 0 ? At::bottom : At::top;
}
// Whether the module draws a counter in player 1's half. Pop-ups on: only with LICHII_COOP_LOCAL_P1_RUPEES=1 (the game
// has its own there). Pop-ups off: as before (on unless "0").
inline bool P1Module(bool pop_on, const char* value = std::getenv("LICHII_COOP_LOCAL_P1_RUPEES")) {
    if (!pop_on) return !CoopLocalHud::Off(value);
    return value != nullptr && std::strcmp(value, "1") == 0;
}

// ---- The rule ------------------------------------------------------------------------------------------------------
inline constexpr std::int64_t kHoldMs = 3000;   // shown this long after the last change [guess: the game's own timing]
inline constexpr std::int64_t kFadeMs = 300;    // then faded out over this
// (review S2) No step for longer than this (the split went whole, a load, player 2 left and came back): the next count
// read is a first one again, so a count changed meanwhile (a save loaded, a rejoin) pops nothing.
inline constexpr std::int64_t kGapMs = 1000;

// One counter's pop-up. Step it with each count read (-1: not read) and the time; it says how opaque the counter is.
class Pop {
public:
    float Step(int count, std::int64_t now_ms) {
        if (stepped_ && (now_ms - stepped_at_ > kGapMs || now_ms < stepped_at_)) Reset();
        stepped_ = true, stepped_at_ = now_ms;
        if (count >= 0) {
            if (!has_) {
                has_ = true, last_ = count;   // (the first count read: no pop-up)
            } else if (count != last_) {
                last_ = count, until_ = now_ms + kHoldMs;
            }
        }
        return Alpha(now_ms);
    }
    float Alpha(std::int64_t now_ms) const {
        if (until_ == kNever) return 0.0f;
        if (now_ms <= until_) return 1.0f;
        if (now_ms >= until_ + kFadeMs) return 0.0f;
        return 1.0f - static_cast<float>(now_ms - until_) / static_cast<float>(kFadeMs);
    }
    int Count() const { return last_; }
    // A new game or a new player 2: the next count read is a first one again.
    void Reset() { has_ = false, last_ = -1, until_ = kNever, stepped_ = false; }

private:
    static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::min() / 2;
    bool has_ = false;
    int last_ = -1;
    std::int64_t until_ = kNever;
    bool stepped_ = false;          // (review S2: the time of the last step, for the gap rule)
    std::int64_t stepped_at_ = 0;
};

// ---- Where it goes -------------------------------------------------------------------------------------------------
// The game's NumDisplay_00 middle in the HUD grid (1280 x 720, CoopLocalHud): (1920 + 1199) / 3, (1080 - 926) / 3.
inline constexpr float kNumX = 1040.0f, kNumY = 51.0f;

struct Shown {
    CoopLocalHud::Piece icon;   // Art::Rupee, its tint's alpha the pop-up's
    CoopLocalHud::Text text;
    float alpha = 0.0f;
};
inline std::uint32_t WithAlpha(std::uint32_t tint, float alpha) {
    const float a = std::clamp(alpha, 0.0f, 1.0f) * static_cast<float>((tint >> 24) & 0xFFu);
    return (tint & 0x00FFFFFFu) | (static_cast<std::uint32_t>(a + 0.5f) << 24);
}
// The counter in `box` (top: the HUD box, the game's NumDisplay_00 place; bottom: hudfit's low box, its bottom left).
// None at alpha 0, for no count or an unusable box.
inline std::optional<Shown> Place(const Box& box, int count, float alpha, At at) {
    if (!(alpha > 0.0f) || count < 0 || !(box.w > 0) || !(box.h > 0)) return std::nullopt;
    using namespace CoopLocalHud;
    const float u = box.h / kGridH;
    const auto px = [&](float gx, float gy) { return std::pair<float, float>{box.x + gx * u, box.y + gy * u}; };
    float ix, iy, tx;
    if (at == At::top) {
        ix = kNumX - kRupeePx - 3.0f, iy = kNumY - kRupeePx * 0.5f, tx = kNumX + 3.0f;
    } else {
        ix = kRupeeX, iy = kGridH - kRupeeBottom - kRupeePx, tx = kRupeeX + kRupeePx + 6.0f;
    }
    Shown s;
    s.alpha = std::min(alpha, 1.0f);
    const auto [x0, y0] = px(ix, iy);
    s.icon = {Art::Rupee, {}, Box{x0, y0, kRupeePx * u, kRupeePx * u}, WithAlpha(0xFFFFFFFFu, s.alpha)};
    const auto [x1, y1] = px(tx, iy + (kRupeePx - kRupeeTextPx) * 0.5f);
    s.text = {x1, y1, kRupeeTextPx * u, std::to_string(std::min(count, 9999))};
    return s;
}

// Player 1's view from player 2's (the rest of the window beside or above hers, as CoopLocalHud::P2View splits it).
inline std::optional<Box> P1ViewFrom(const Box& p2, float w, float h) {
    if (!(w > 0) || !(h > 0) || !(p2.w > 0) || !(p2.h > 0)) return std::nullopt;
    if (p2.x >= 1.0f && p2.y < 1.0f) return Box{0, 0, p2.x, h};   // side by side: his is on the left
    if (p2.y >= 1.0f && p2.x < 1.0f) return Box{0, 0, w, p2.y};   // stacked: his is on top
    return std::nullopt;
}

}  // namespace CoopLocalRupeePop
