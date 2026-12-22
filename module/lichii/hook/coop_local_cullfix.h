// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (cullfix): two causes of a wrong camera in a half, found on video (round MV1) and in the code.
//
// 1. The frozen-world blip (MV1 bug B). The world counts as frozen (a menu: the whole picture) when no gameplay view was
//    built for 250 ms (coop_local_menu_merge.h Frozen). The game's own hitches (0.5-1.7 s with no frame) end with one
//    calc-thread step that sees that gap, then a view build 28-36 ms later: the picture went whole for one frame and
//    back, and the renderer showed a whole P1 frame, a wrong camera and a stale half for about 3 updates. Now a frozen
//    world counts only once it has stayed frozen for HoldMs of wall time over at least kHoldSteps calc steps in a row.
//    The pause screen, the map and loads freeze the world for far longer, and a plus / minus press is whole at once
//    anyway (Game::See's press window), so only a load or a pause opened without a press goes whole ~120 ms later.
//    Off: LICHII_COOP_LOCAL_FROZEN_HOLD=0 (a frozen world counts at once, as before); a number is the hold in ms.
//
// 2. The half by eye (culling-static rank 4). ViewRows puts a view build into player 2's half when its eye is within
//    0.5 m of either of player 2's last two eyes. With the two cameras closer than that (players side by side, or after
//    an event puts player 2 beside player 1) player 1's builds went to player 2's half too: the left half froze and the
//    right one flickered between two cameras. Now player 1's last two eyes (the game's own eye on the builds hos_coop_view
//    did not answer) are kept too, and a build is player 2's only when its eye is nearer player 2's eyes than player 1's.
//    Off: LICHII_COOP_LOCAL_EXACT_HALF=0 (0.5 m of player 2's eyes, as before).
//
// Both are on by default; they only act with split by alternate frames (Game::Alt), so normal co-op is unchanged.
// Standard C++ only, so the tests build it. Credit: ChaoticSPARTAN1.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>

#include "coop_local_split.h"

namespace CoopLocalCullFix {

inline constexpr std::int64_t kHoldMs = 120;   // (the default hold: a hitch's blip lasts one or two calc steps, ~30 ms)
inline constexpr int kHoldSteps = 3;

struct Switches {
    std::int64_t hold_ms = kHoldMs;   // (0: off)
    bool exact_half = true;
    static Switches From(const char* hold, const char* exact) {
        Switches s;
        if (hold != nullptr && *hold) {
            char* end = nullptr;
            const long v = std::strtol(hold, &end, 10);
            if (end != hold && v >= 0 && v <= 5000) s.hold_ms = v;
        }
        if (exact != nullptr && std::strcmp(exact, "0") == 0) s.exact_half = false;
        return s;
    }
    static Switches FromEnv() {
        return From(std::getenv("LICHII_COOP_LOCAL_FROZEN_HOLD"), std::getenv("LICHII_COOP_LOCAL_EXACT_HALF"));
    }
};

// The calc thread, each step: whether the frozen world counts now. Lets go at once (the first step that is not frozen).
class FrozenHold {
public:
    bool Step(bool frozen, std::int64_t now_ms, std::int64_t hold_ms) {
        held_ = false;
        if (!frozen) {
            if (steps_ > 0 && !counted_) held_ = true, held_ms_ = now_ms - since_ms_;   // (a blip that never counted)
            steps_ = 0, counted_ = false;
            return false;
        }
        if (steps_++ == 0) since_ms_ = now_ms;
        if (hold_ms <= 0) return counted_ = true;
        counted_ = counted_ || (steps_ >= kHoldSteps && now_ms - since_ms_ >= hold_ms);
        return counted_;
    }
    // The last Step ended a frozen run that never counted (a hitch's blip, kept split), and how long it was.
    bool HeldBlip() const { return held_; }
    std::int64_t HeldMs() const { return held_ms_; }

private:
    int steps_ = 0;
    bool counted_ = false, held_ = false;
    std::int64_t since_ms_ = 0, held_ms_ = 0;
};

// The nearest of the first n eyes to e (squared metres; infinity when none or not finite).
inline double Nearest2(const CoopLocalSplit::Vec3& e, const std::array<CoopLocalSplit::Vec3, 2>& eyes, int n) {
    double best = std::numeric_limits<double>::infinity();
    for (int i = 0; i < n && i < 2; i++) {
        const double dx = e[0] - eyes[static_cast<std::size_t>(i)][0], dy = e[1] - eyes[static_cast<std::size_t>(i)][1],
                     dz = e[2] - eyes[static_cast<std::size_t>(i)][2];
        const double d = dx * dx + dy * dy + dz * dz;
        if (std::isfinite(d) && d < best) best = d;
    }
    return best;
}

// Whether a view build with eye e is player 2's: within `within` m of player 2's last eyes, and (exact) nearer them than
// player 1's last eyes. A tie is player 1's (both halves would show the same picture then).
inline bool IsP2(const CoopLocalSplit::Vec3& e, const std::array<CoopLocalSplit::Vec3, 2>& p2, int n2,
                 const std::array<CoopLocalSplit::Vec3, 2>& p1, int n1, bool exact, double within = 0.5) {
    const double d2 = Nearest2(e, p2, n2);
    if (!(d2 < within * within)) return false;
    if (!exact || n1 <= 0) return true;
    return d2 < Nearest2(e, p1, n1);
}

}  // namespace CoopLocalCullFix
