// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: either player uses the pause screen and the menus (ChaoticSPARTAN1: "both pause, and either player can use
// menus").
//
// Patch 0024 gives player 2's buttons to the menus' opener (site 2, coop_local_pad.h): player 2's Start opens the
// pause. But the pause screen's own reads (moving, A, B, Start to close) take controller 0 at places 0024 does not
// reach, so the pause player 2 opened only listened to player 1 (rounds M6 and M6b: stuck open).
// So, while a menu or the pause screen is open, player 2's pad is merged into player 1's at the source: the Npad No.1
// word Hookshot gives the game (hos_coop_pad, player 1's pad filter): its buttons ORed in, and each of its sticks used
// where player 1's rests. The game then sees either player's presses as controller 0's, in every menu read.
//
// "A menu is open" is either of:
// - the HUD site saw a keep-whole canvas in the last frames (CoopLocalSplit::MenuWatch, the moments' own menu), or
// - the world is frozen: no gameplay view was built for kFrozenMs while a Link is in play (the pause screen, the
//   map and item screens and loads stop the gameplay camera; a talk or a cutscene does not merge: a talk belongs to
//   its talker).
// The frozen world also counts as a menu for the moments (the whole picture), since the canvas watch alone missed the
// pause with alternate frames (round M6).
//
// Off-switches (read once): LICHII_COOP_LOCAL_PAUSE_MERGE=0 (player 2's pad never reaches player 1's), and
// LICHII_COOP_LOCAL_FROZEN=0 (only the canvas watch says "menu", for the merge and the moments alike).
//
// Standard C++ only, so the tests build it.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>

namespace CoopLocalMenuMerge {

struct Switches {
    bool merge = true;    // LICHII_COOP_LOCAL_PAUSE_MERGE=0: off
    bool frozen = true;   // LICHII_COOP_LOCAL_FROZEN=0: off

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        Switches s;
        s.merge = !off("LICHII_COOP_LOCAL_PAUSE_MERGE");
        s.frozen = !off("LICHII_COOP_LOCAL_FROZEN");
        return s;
    }
};

// No gameplay view built for this long (the game builds one or two a frame while it plays) = frozen.
inline constexpr std::int64_t kFrozenMs = 250;
inline bool Frozen(std::int64_t now_ms, std::int64_t last_view_ms, bool in_game) {
    return in_game && last_view_ms > 0 && now_ms - last_view_ms >= kFrozenMs;
}

// Whether player 2's pad goes into player 1's this frame.
inline bool MergeNow(const Switches& s, bool extra_players, bool menu_canvas, bool frozen, bool event) {
    return s.merge && extra_players && (menu_canvas || (s.frozen && frozen && !event));
}

// A stick at rest (Switch stick units, -32767..32767): under this on both axes.
inline constexpr std::int32_t kStickRest = 4096;
inline bool Rests(std::int32_t x, std::int32_t y) {
    return x > -kStickRest && x < kStickRest && y > -kStickRest && y < kStickRest;
}

// Player 1's pad word and sticks (left x, y, right x, y) with another player's merged in: the buttons ORed, and each
// stick taken from the other player where player 1's rests.
inline std::uint64_t Merge(std::uint64_t p1, std::int32_t p1_stick[4], std::uint64_t other, const std::int32_t other_stick[4]) {
    for (int s = 0; s < 4; s += 2) {
        if (Rests(p1_stick[s], p1_stick[s + 1]) && !Rests(other_stick[s], other_stick[s + 1])) {
            p1_stick[s] = other_stick[s];
            p1_stick[s + 1] = other_stick[s + 1];
        }
    }
    return p1 | other;
}

}  // namespace CoopLocalMenuMerge
