// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: how many times one session may say player 2's "HUD reads" line ("local co-op: player 2's HUD reads:
// life 12/12, ..."; coop_local_hud_game.h). Credit: ChaoticSPARTAN1.
//
// RC2 says it 12 times at most (round M8). The round tools read her hearts from that line: hurt and knockback, her
// death and her respawn (bug #5 of the RC2 bug list: the hurt cells never had a reading after the first changes). A
// round that hurts her several times needs every change in the log. The line is said only when what her HUD shows
// changes, so a higher number costs nothing while nothing changes.
//
// LICHII_COOP_LOCAL_HUD_SAY=<n> (1 to 100000): say it n times at most. Unset, empty or anything else: 12, as before.
//
// LICHII_COOP_LOCAL_HUD_SAY_P1=1: also say player 1's life ("local co-op: player 1's life reads: 12/12", quarter
// hearts, from his own Player's Life component) each time it changes, at most the same number of times. The round
// tool's hurt and death cells read it: player 1 stands away from Saria's bombs, so his hearts must not change
// (own-hearts rule), and the death cell stops before a stray blast could bring a Game Over. Unset, "0" or anything
// but "1": never said (RC2).
// Read once. Standard C++ only: tests/lichii/local_hud_say_test.cpp.
#pragma once

#include <charconv>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace CoopLocalHudSay {

inline constexpr int kDefault = 12;   // RC2's number (round M8)
inline constexpr int kMost = 100000;

// `value`: the switch's text (nullptr: unset).
inline int Parse(const char* value) {
    if (value == nullptr || *value == '\0') return kDefault;
    const std::string_view text(value);
    int n = 0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), n);
    if (ec != std::errc{} || end != text.data() + text.size() || n < 1 || n > kMost) return kDefault;
    return n;
}

inline int Most() {
    static const int most = Parse(std::getenv("LICHII_COOP_LOCAL_HUD_SAY"));
    return most;
}

// LICHII_COOP_LOCAL_HUD_SAY_P1's text (nullptr: unset): on only for "1".
inline bool ParseP1(const char* value) { return value != nullptr && std::string_view(value) == "1"; }

inline bool P1On() {
    static const bool on = ParseP1(std::getenv("LICHII_COOP_LOCAL_HUD_SAY_P1"));
    return on;
}

// Player 1's life line, said when the reading changes. `life`: (quarters, most) or nothing when unread (nothing is
// said then, and the last reading stays). `most`: how many lines a session may have.
class P1Life {
public:
    std::optional<std::string> Step(const std::optional<std::pair<int, int>>& life, int most) {
        if (!life || times_ >= most || (said_ && *said_ == *life)) return std::nullopt;
        ++times_;
        said_ = life;
        return "local co-op: player 1's life reads: " + std::to_string(life->first) + "/" + std::to_string(life->second);
    }

private:
    std::optional<std::pair<int, int>> said_;
    int times_ = 0;
};

}  // namespace CoopLocalHudSay
