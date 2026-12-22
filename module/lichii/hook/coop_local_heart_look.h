// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's hearts with the game's own empty-heart look (bug #11, stream rc2-auto-11, 2026-11-21).
// Credit: ChaoticSPARTAN1.
//
// Why: player 2's hearts used the HUD pack's heart-0..4.png, whose empty part is the heart's shape filled flat dark
// red-black. The game's empty heart (player 1's, round saa6) has a light-to-dark grey inside, a thin brown rim, and,
// while health is low, an orange outline round every heart that fades in and out. On dark ground player 2's empty
// hearts were near invisible, and at low health the two halves did not match. The HUD pack now also has
// heart-game-0..4.png (the game's look) and heart-ring.png (the outline) (tools/puppet_pack/hud_hearts.py); player 2's
// hearts use them (hookshot/src/coop_local_heart_draw.h). A pack without them: the old pictures, no outline.
//
// LICHII_COOP_LOCAL_P2_HEART_LOOK=0: the old pictures and no outline, as before.
// LICHII_COOP_LOCAL_P2_HEART_RING=0: the game's look but no low-health outline.
// LICHII_COOP_LOCAL_P2_HEART_PULSE_MS: the outline's loop length (default 1000 = the game's 60 frames, 200 to 5000).
// Player 2's HUD is drawn only while the views are split, so the normal co-op launch is unchanged.
//
// Standard C++ only, so the tests build it.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace CoopLocalHeartLook {

inline bool Off(const char* value) { return value != nullptr && std::strcmp(value, "0") == 0; }
inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_HEART_LOOK")) { return !Off(value); }
inline bool RingOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_HEART_RING")) { return !Off(value); }

inline constexpr int kPulseMs = 1000, kPulseMinMs = 200, kPulseMaxMs = 5000;
inline int PulseMs(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_HEART_PULSE_MS")) {
    if (value == nullptr || *value == '\0') return kPulseMs;
    char* end = nullptr;
    const long v = std::strtol(value, &end, 10);
    if (end == value || *end != '\0') return kPulseMs;
    return static_cast<int>(std::clamp<long>(v, kPulseMinMs, kPulseMaxMs));
}

// The HUD pack's files (hud_hearts.py GAME_NAMES, RING_NAME).
inline constexpr std::array<const char*, 5> kGameHeartFiles{"heart-game-0.png", "heart-game-1.png", "heart-game-2.png",
                                                             "heart-game-3.png", "heart-game-4.png"};
inline constexpr const char* kRingFile = "heart-ring.png";
inline const char* GameHeartFile(int quarters) { return kGameHeartFiles[static_cast<std::size_t>(std::clamp(quarters, 0, 4))]; }

// ---- The six pictures, all or nothing (fix round 1, review B2) ----------------------------------------------------
// Picture i: 0..4 heart-game-<i>.png, 5 heart-ring.png. With the outline off the ring is not made (5 pictures).
// They are made once, together, and used only when every one of them was made: a row of hearts never mixes the old
// and the new looks, and a picture budget that runs out (or one broken PNG) gives the old pictures for every heart.
inline constexpr int kPictures = 6;
inline int Count(bool ring_on) { return ring_on ? kPictures : kPictures - 1; }
inline const char* File(int i) { return i >= 0 && i < 5 ? kGameHeartFiles[static_cast<std::size_t>(i)] : kRingFile; }

// Why the game's look is (not) used: said once each in the log.
enum class Why : unsigned { Game, Off, NoFolder, NoFile, NoRoom, NotMade, Count };
inline const char* WhyText(Why w) {
    switch (w) {
    case Why::Game: return "the game's look (heart-game-*.png; low-health outline heart-ring.png)";
    case Why::Off: return "the old pictures (LICHII_COOP_LOCAL_P2_HEART_LOOK=0)";
    case Why::NoFolder: return "the old pictures (no HUD pack folder)";
    case Why::NoFile: return "the old pictures (the HUD pack has no readable heart-game-*.png or heart-ring.png: make the HUD pack again)";
    case Why::NoRoom: return "the old pictures (no room left in the picture budget for the game's six heart pictures)";
    case Why::NotMade: return "the old pictures (the overlay did not make a heart-game picture)";
    default: return "?";
    }
}

struct Pictures {
    Why why = Why::NotMade;
    std::array<int, 5> heart{};   // heart-game-0..4 ids (all 0 unless why == Game)
    int ring = 0;                 // heart-ring id (0: the outline is off)
    bool Game() const { return why == Why::Game; }
    int Heart(int quarters) const { return heart[static_cast<std::size_t>(std::clamp(quarters, 0, 4))]; }
};

// Whether the budget has room for `n` optional pictures (CoopDrawBudget: optional ones keep `reserve` places free).
inline bool Room(int cap, int reserve, int used, int n) { return n >= 0 && used + n <= cap - reserve; }

// `make(i)` makes picture i (its id, 0: not made); in order, stopping at the first 0. Every one made: the game's
// look; else nothing is used (ids already made stay unused: the overlay has no way to drop a picture).
template <class MakeFn>
inline Pictures Resolve(MakeFn&& make, bool ring_on) {
    Pictures out;
    std::array<int, kPictures> ids{};
    const int n = Count(ring_on);
    for (int i = 0; i < n; i++) {
        ids[static_cast<std::size_t>(i)] = make(i);
        if (ids[static_cast<std::size_t>(i)] == 0) return out;   // why = NotMade, every id 0
    }
    for (int i = 0; i < 5; i++) out.heart[static_cast<std::size_t>(i)] = ids[static_cast<std::size_t>(i)];
    out.ring = ring_on ? ids[5] : 0;
    out.why = Why::Game;
    return out;
}

// True the first time `state` is passed with this `said` (one bit per state, any thread): each state is logged once,
// however the states follow each other.
inline bool FirstTime(std::atomic<std::uint32_t>& said, unsigned state) {
    const std::uint32_t bit = std::uint32_t{1} << (state & 31u);
    return (said.fetch_or(bit, std::memory_order_relaxed) & bit) == 0;
}

// Whether health is low enough for the outline, in quarter hearts. [guess] The original game's rule (its critical
// health check): at most 1 heart with up to 5 heart containers, 1.5 with up to 10, 2 with up to 15, else 2.75; never at
// 0. It agrees with what was seen: player 1 at 1 of 3 hearts shows the outline (saa6), ChaoticSPARTAN1's photo at 3.25 of 7 does
// not.
inline int LowLimit(int max_quarters) {
    if (max_quarters <= 20) return 4;
    if (max_quarters <= 40) return 6;
    if (max_quarters <= 60) return 8;
    return 11;
}
inline bool LowHealth(int life_quarters, int max_quarters) {
    if (life_quarters <= 0 || max_quarters <= 0) return false;
    return life_quarters <= LowLimit(max_quarters);
}

// The outline's strength (0 to 1) at `ms`: the game's own "Pinch" animation (PaHeartGaugeChildGauge_00, P_Pinch_00's
// alpha, review S1): 0 at frame 0, 0.85 at frame 10, 0 at frame 30, rest to 60, looped; flat keys (the layout's
// Hermite curve with slopes 0 is a smoothstep). [guess] 60 frames = 1 s. heart-ring.png's colour was fitted to the
// brightest outline pixels seen (154,73,48), i.e. the outline at its peak, so the curve is scaled to 1 at the peak:
// the picture is drawn whole at frame 10. `period_ms` stretches the 60 frames (clamped 200..5000).
inline constexpr float kPinchFrames = 60.0f, kPinchUpTo = 10.0f, kPinchDownTo = 30.0f, kPinchPeak = 0.85f;
inline float Smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
inline float PinchAlpha(float frame) {   // the game's curve, 0..0.85
    if (frame < 0.0f) return 0.0f;
    if (frame < kPinchUpTo) return kPinchPeak * Smooth(frame / kPinchUpTo);
    if (frame < kPinchDownTo) return kPinchPeak * (1.0f - Smooth((frame - kPinchUpTo) / (kPinchDownTo - kPinchUpTo)));
    return 0.0f;
}
inline float Pulse(std::uint64_t ms, int period_ms) {
    const int period = std::clamp(period_ms, kPulseMinMs, kPulseMaxMs);
    const double phase = static_cast<double>(ms % static_cast<std::uint64_t>(period)) / period;
    return std::clamp(PinchAlpha(static_cast<float>(phase * kPinchFrames)) / kPinchPeak, 0.0f, 1.0f);
}

// The draw tint (r | g << 8 | b << 16 | a << 24, as CoopDraw::Rgba) that draws the outline picture at strength k over
// a heart piece drawn with `piece` (review S3: the piece's colour and alpha carry over, so a dimmed HUD dims it too).
inline std::uint32_t RingTint(float k, std::uint32_t piece = 0xFFFFFFFFu) {
    const float pa = static_cast<float>(piece >> 24) / 255.0f;
    const int a = static_cast<int>(std::lround(255.0f * std::clamp(k, 0.0f, 1.0f) * pa));
    return (piece & 0x00FFFFFFu) | static_cast<std::uint32_t>(a) << 24;
}

}  // namespace CoopLocalHeartLook
