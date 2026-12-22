// SPDX-License-Identifier: GPL-3.0-or-later
// Test only: `place2 X Y Z` in LICHII_COOP_TEST_COMMANDS puts player 2's Player (local split's second Player, whom
// Saria's puppet follows) at world x, y (height), z in this scene, the way `place` moves player 1's Link
// (CoopBoss::MoveLink: write +0x31c, then the actor's own set-matrix call).
// Why (bug ledger #4, sak12): the kid item cells walk player 2 a few metres each; by DekuNut she had walked into the
// Kokiri river ('SwimWait'), so Bomb, BottleA, the Ocarina and the quick-swap pick were shot while she swam and no
// item could be taken out. A round puts her on dry ground before each cell with this step.
// Off-switch: LICHII_COOP_TEST_PLACE2=0 (the line is then refused with a log line). It works only where test commands
// do (LICHII_COOP_TEST_COMMANDS set), so the normal launches never see it.
// This file is pure (no emulator code): the seat pick, the point check, the switch and the log words. The game side
// is coop_test_place2_game.h. Credit: ChaoticSPARTAN1.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>

namespace CoopTestPlace2 {

// The switch's value as the environment gives it (nullptr: unset). On unless it is exactly "0".
inline bool OnFrom(const char* value) {
    return value == nullptr || std::string_view(value) != "0";
}

// A seat as CoopLocalGame::Seats() gives it: `player` 1 is player 2 (the first extra), `actor` 0 while it is made.
struct Seat {
    int player = 0;
    std::uint64_t actor = 0;
};

enum class Why {
    ok,          // `actor` is the one to move
    off,         // LICHII_COOP_TEST_PLACE2=0
    bad_point,   // not a finite point, or absurdly far (a typo)
    no_main,     // the game's main is not known yet
    no_seat,     // no player 2 asked for (nobody joined)
    not_made,    // player 2 is asked for but its Player is not made yet (or is being remade)
    gone,        // its actor is no longer in play (state is not "present")
    not_written, // the write of its place failed
};

inline std::string_view Text(Why w) {
    switch (w) {
    case Why::ok: return "moved";
    case Why::off: return "off (LICHII_COOP_TEST_PLACE2=0)";
    case Why::bad_point: return "not a usable point";
    case Why::no_main: return "the game's main is not known yet";
    case Why::no_seat: return "there is no player 2 (nobody joined)";
    case Why::not_made: return "player 2's Player is not made yet";
    case Why::gone: return "player 2's Player is not in play";
    case Why::not_written: return "its place could not be written";
    }
    return "?";
}

// World units are metres here; scenes span a few hundred. Anything past this is a typo, not a place.
inline constexpr float kFarthest = 100000.0f;

inline bool UsablePoint(float x, float y, float z) {
    for (const float v : {x, y, z})
        if (!std::isfinite(v) || std::fabs(v) > kFarthest) return false;
    return true;
}

struct Pick {
    Why why = Why::no_seat;
    std::uint64_t actor = 0;
};

// Which actor `place2` moves: extra seat `extra` (1 = player 2) of `seats`.
inline Pick ActorOf(std::span<const Seat> seats, int extra = 1) {
    for (const Seat& s : seats) {
        if (s.player != extra) continue;
        if (s.actor == 0) return {Why::not_made, 0};
        return {Why::ok, s.actor};
    }
    return {Why::no_seat, 0};
}

// The ask, before the game side queues it (present thread).
inline Why Check(bool on, std::uint64_t main, float x, float y, float z) {
    if (!on) return Why::off;
    if (!UsablePoint(x, y, z)) return Why::bad_point;
    if (main == 0) return Why::no_main;
    return Why::ok;
}

// The calc thread's step, after the seat pick: whether the actor is in play (its state word as read, or none when
// the read failed) and whether the write went in.
inline constexpr std::uint32_t kStatePresent = 4;  // CoopPuppet::addr::kStatePresent
inline Why AfterPick(const Pick& pick, bool state_read, std::uint32_t state) {
    if (pick.why != Why::ok) return pick.why;
    if (!state_read || state != kStatePresent) return Why::gone;
    return Why::ok;
}

// The log line written when it is done or refused. "coop: test P2 place", never "coop: test place..": the rounds' own
// `place` step (warp-test wt-steps.sh) greps "coop: test place" and must not take this line for its own.
inline std::string Line(Why w, float x, float y, float z) {
    char at[96];
    std::snprintf(at, sizeof at, "%.2f %.2f %.2f", static_cast<double>(x), static_cast<double>(y),
                  static_cast<double>(z));
    return std::string("coop: test P2 place ") + at + ": " + std::string(Text(w));
}

}  // namespace CoopTestPlace2
