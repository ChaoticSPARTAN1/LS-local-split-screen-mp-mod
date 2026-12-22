// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the extra local players across "Title Screen" and any other time the game has no player 1 Player
// (file select, a load). Credit: ChaoticSPARTAN1.
//
// The RC1 hang (Coop-v3/RC1-RESULTS.md R14, rounds/rc1r1/log-at-hang.txt): pause > Title Screen with player 2 in,
// then Continue > Load, stayed on the black loading screen. What the log shows:
//   - On the title, local co-op still believed a Link was in play: the first Link's place is read from the GameUI
//     copy first (PlayerReader::read_position), and its valid bit stays set after the game leaves play. So the seat's
//     targets were still published, and the Director kept asking for player 2's Player_Child and Saria ("P17: create
//     refused; trying again each second", the same for P20) all through the title and the file select.
//   - Mid-load, before the game had made player 1's own Player, one of those asks was taken: "P17 Player_Child
//     spawned ... at (-14.14, 111.82, 26.78)" (player 1's old place + 1 m) and "P20 CoopSaria_Child spawned". From then
//     on every look said "the game's player 0x0": the game never made its own player 1 Player with a second one
//     already standing in the new scene, and the load never ended.
//   - No new-scene hold came either: the file was saved in the same scene (Link's house), so CoopLocalMoments' hold
//     (a scene name change) never began.
//
// Gate (pure, calc thread, each frame): the game's own player 1 Player (PlayerReader::find_player_actor, present,
// state 4) is the one fact that cannot be stale. While it is missing for kAbsentFrames frames in a row, the extra
// local players (their Players and their Sarias) are left out of the Director's targets, so nothing of ours is made
// in the title, the file select or the load. After an absence of kPassageFrames or more (the title, a file select, a
// load: a "passage"), they stay held until player 1's Player has been there `settle` frames in a row and stands still,
// so player 2 comes back beside player 1's new place, never a stale one: the clean rejoin. While the game's load flag
// (Sequence_IsLoadingBanc) is set the settle does not count (player 1's Player is frozen on a black loading screen, so
// it would look still): the release comes `settle` frames after the load ends. A short blip (fewer than
// kAbsentFrames) holds nothing.
// Second guard (the Director, coop_puppet.cpp): a local player's Player_Child / Player_Adult is never created while
// the game's own player is not found.
//
// Off-switch (ChaoticSPARTAN1's batch rule), read once: LICHII_COOP_LOCAL_TITLE_GATE=0 turns both off (as RC1).
// LICHII_COOP_LOCAL_TITLE_SETTLE=<1 to 600>: the settle frames after a passage (default 30).
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>

namespace CoopLocalTitle {

inline constexpr int kAbsentFrames = 3;     // player 1's Player missing this long: hold
inline constexpr int kPassageFrames = 30;   // missing this long: a passage (title, file select, load): settle after
inline constexpr float kStillStep = 1.0f;   // metres a frame: player 1 stands still

struct Switches {
    bool on = true;
    int settle = 30;

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        Switches s;
        if (const char* v = get("LICHII_COOP_LOCAL_TITLE_GATE"); v != nullptr && std::strcmp(v, "0") == 0) s.on = false;
        if (const char* v = get("LICHII_COOP_LOCAL_TITLE_SETTLE"); v != nullptr && *v != '\0') {
            char* end = nullptr;
            const long n = std::strtol(v, &end, 10);
            if (end != v && *end == '\0' && n >= 1 && n <= 600) s.settle = static_cast<int>(n);
        }
        return s;
    }
};

inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

struct In {
    bool known = false;               // the game's memory was read this frame (false: tests with none, nothing held)
    std::uint64_t first = 0;          // the game's own player 1 Player (present), 0 none
    std::optional<std::array<float, 3>> place;   // player 1's place (for "stands still")
    bool loading = false;             // Sequence_IsLoadingBanc: the game is still loading (a black screen freezes
                                      // player 1's Player, so it would count as still): a passage keeps holding
};

struct Out {
    bool hold = false;            // leave the extra local players out of the Director's targets
    bool passage_began = false;   // this frame the absence became a passage (said once)
    bool released = false;        // this frame a passage ended: the extra players are made again
    bool operator==(const Out&) const = default;
};

class Gate {
public:
    explicit Gate(Switches s = {}) : s_(s) {}

    Out Step(const In& in) {
        Out o;
        if (!s_.on || !in.known) {
            absent_ = 0, passage_ = false, still_ = 0, last_.reset();
            return o;
        }
        if (in.first == 0) {
            absent_++;
            still_ = 0, last_.reset();
            if (absent_ == kPassageFrames && !passage_) passage_ = true, o.passage_began = true;
            o.hold = absent_ >= kAbsentFrames || passage_;
            return o;
        }
        absent_ = 0;
        if (!passage_) return o;
        if (in.loading) {   // (still loading: not settled, whatever the place says; as CoopLocalMoments' hold)
            still_ = 0, last_.reset();
            o.hold = true;
            return o;
        }
        if (in.place && last_) {
            const float dx = (*in.place)[0] - (*last_)[0], dy = (*in.place)[1] - (*last_)[1],
                        dz = (*in.place)[2] - (*last_)[2];
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            still_ = std::isfinite(d) && d <= kStillStep ? still_ + 1 : 0;
        } else {
            still_ = 0;
        }
        last_ = in.place;
        if (still_ >= s_.settle) {
            passage_ = false, still_ = 0, last_.reset();
            o.released = true;
            return o;
        }
        o.hold = true;
        return o;
    }
    bool Passage() const { return passage_; }

private:
    Switches s_;
    int absent_ = 0;
    bool passage_ = false;
    int still_ = 0;
    std::optional<std::array<float, 3>> last_;
};

// The Director's guard: whether a create of `actor_is_player` (Player_Child / Player_Adult) for a local player waits
// because the game's own player is not found.
inline constexpr bool CreateWaits(bool on, bool local_number, bool actor_is_player, std::uint64_t game_player) {
    return on && local_number && actor_is_player && game_player == 0;
}

// Drops the targets whose number is in `numbers` (the held local players' and their Sarias'). Any container of
// anything with a `number`.
template <typename Targets, typename Numbers>
inline std::size_t DropHeld(Targets& targets, const Numbers& numbers) {
    std::size_t dropped = 0;
    for (auto it = targets.begin(); it != targets.end();) {
        bool held = false;
        for (const auto n : numbers)
            if (it->number == n) held = true;
        if (held) it = targets.erase(it), dropped++;
        else ++it;
    }
    return dropped;
}

}  // namespace CoopLocalTitle
