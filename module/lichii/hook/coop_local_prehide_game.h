// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: an extra player's own Link kept out of sight until they can be seen as who they play
// (coop_local_prehide.h, rc2-auto-14): the game side. Credit: ChaoticSPARTAN1.
//
// Calc thread only: the Director's frame (coop_puppet.cpp), right after CoopLocalSaria::CaveFrame, so in a frame where
// that one draws a Link again (her puppet is being made again) this one takes it out of sight before anything is
// drawn. It writes only what CoopLocalSaria::SetModelHidden writes (co-op's own reason bit and the game's dirty bit)
// and only on a seat's own present Player and the pieces it wears: never player 1, never a puppet, never the hookshot
// or another piece her Player shows as hers (CoopLocalSaria::PiecesOfActor leaves those out).
//
// A GUESS, and the line that decides it: the hide is written in the Director's frame that first sees the Player present
// (state 4). Whether the game can draw a Player in the one frame between its becoming present and that Director frame
// is not known from the code. The first "prehide:" line of a Player therefore says how many Director frames it was seen
// being made, in how many of them its model could already be read, its last state before present, and how many frames
// it was present before the hide. If a 60 fps clip of the join shows one frame of Link and that line says "its model
// there in 0", an earlier write has nothing to write to; with a count above 0 a later patch can hide it while it is
// being made (not done here: a Player being made is only read, never written).
#pragma once

#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "coop_character.h"
#include "coop_colors.h"
#include "coop_local_input.h"
#include "coop_local_prehide.h"
#include "coop_local_saria.h"
#include "coop_puppet.h"

namespace CoopLocalPrehide {

// Each extra player's own Player as the Director has it this frame (index k - 1; 0: none).
using Players = std::array<std::uint64_t, CoopLocalInput::kMostExtra>;

// What the Director saw of a seat's Player before it was hidden (the probe of this file's head; read only).
struct Seen {
    std::uint64_t actor = 0;
    std::uint32_t made_frames = 0;      // Director frames it was being made (its actor known, not present yet)
    std::uint32_t model_frames = 0;     // of those, the frames its model could be read
    std::uint32_t last_state = 0;       // its state in the last of them
    std::uint32_t present_frames = 0;   // Director frames it was present before this one
    std::string Text() const {
        return "seen being made for " + std::to_string(made_frames) + " frames (its model there in " +
               std::to_string(model_frames) + ", last state " + std::to_string(last_state) + "), present for " +
               std::to_string(present_frames) + " frames before this";
    }
};

// One seat's frame: the plan (seat.Frame) and its writes. `gear_on_her`: CoopLocalSaria's switch (false: her Player's
// own pieces stay drawn while she is live, so they are given back at the hand-over). `seen`: the probe, for the line.
inline Step FrameSeat(CoopPuppet::Guest& guest, const Switches& sw, bool gear_on_her, Seat& seat, int player,
                      const Facts& facts, std::uint64_t now_ms, const std::function<void(const std::string&)>& log,
                      const Seen* seen = nullptr) {
    const Step s = seat.Frame(sw, facts, now_ms);
    const auto say = [&](const std::string& line) {
        if (log && sw.log) log("prehide: player " + std::to_string(player + 1) + "'s Link " + line);
    };
    const auto hex = [](std::uint64_t v) {
        char b[24];
        std::snprintf(b, sizeof b, "0x%llx", static_cast<unsigned long long>(v));
        return std::string(b);
    };
    const auto pieces = [&](bool hidden) {
        std::size_t count = 0;
        for (const std::uint64_t piece : CoopLocalSaria::PiecesOfActor(guest, facts.actor)) {
            if (CoopLocalSaria::SetModelHidden(guest, CoopColors::ModelOf(guest, piece), hidden)) ++count;
        }
        return count;
    };
    switch (s.act) {
    case Act::hide: {
        const std::uint64_t model = CoopColors::ModelOf(guest, facts.actor);
        const auto before = CoopLocalSaria::SetModelHidden(guest, model, true);
        const std::size_t worn = pieces(true);
        if (s.began) {
            say(hex(facts.actor) + " is not drawn yet: " + std::string(Text(s.why)) + " (model " + hex(model) +
                ", mask " + (before ? hex(*before) : std::string("not read")) + ", " + std::to_string(worn) +
                " worn pieces with it" + (seen != nullptr && seen->actor == facts.actor ? "; " + seen->Text() : std::string()) +
                ")");
        } else if (s.changed) {
            say(hex(facts.actor) + " stays out of sight: " + std::string(Text(s.why)));
        }
        break;
    }
    case Act::show:
        CoopLocalSaria::SetModelHidden(guest, CoopColors::ModelOf(guest, facts.actor), false);
        pieces(false);
        say(hex(facts.actor) + " is drawn after " + std::to_string(s.held_ms) + " ms out of sight" +
            (s.gave_up ? ": her Saria was not made within " + std::to_string(sw.max_ms) +
                             " ms of play (it is drawn until she was live once)"
                       : facts.saria ? ": her Saria is not live yet (LICHII_COOP_LOCAL_P2_PREHIDE_MAKE=0)"
                                     : ": they play Link"));
        break;
    case Act::hand_over:
        if (!gear_on_her) pieces(false);   // (LICHII_COOP_LOCAL_P2_SARIA_GEAR=source: her Player's pieces stay drawn)
        say(hex(facts.actor) + " was out of sight for " + std::to_string(s.held_ms) +
            " ms until her Saria was live: never drawn");
        break;
    case Act::none:
        break;
    }
    return s;
}

// The seats' memory (calc thread; one Director runs local split's Saria, SetLocalSaria).
inline std::array<Seat, CoopLocalInput::kMostExtra>& TheSeats() {
    static std::array<Seat, CoopLocalInput::kMostExtra> seats;
    return seats;
}
inline std::array<Seen, CoopLocalInput::kMostExtra>& TheSeen() {
    static std::array<Seen, CoopLocalInput::kMostExtra> seen;
    return seen;
}

// Whether coop_local_saria.cpp's CaveFrame hides this Player this frame: its own condition (her puppet live, its
// target's source this Player, and the Player one of `players`, the local Players that were live and present when the
// Director stepped its slots). A Player that became live in this very frame is not in `players` yet: not hidden there,
// so it is hidden here.
inline bool Covered(const std::vector<CoopLocalSaria::Driven>& driven, const std::vector<std::uint64_t>& players,
                    int player, std::uint64_t actor) {
    if (actor == 0 || std::find(players.begin(), players.end(), actor) == players.end()) return false;
    for (const CoopLocalSaria::Driven& d : driven) {
        if (CoopLocalSaria::PlayerOf(d.number) == player && d.live && d.source == actor) return true;
    }
    return false;
}

// After CoopLocalSaria::CaveFrame, with its `driven` and `players` lists. `own`: each extra player's own Player (a
// native slot of the Director that is live), whatever it plays. `making`: the same seats' Players the Director is
// still making (their actor known, not live yet): read only, for the probe.
inline void CaveFrame(CoopPuppet::Guest& guest, const std::vector<CoopLocalSaria::Driven>& driven, const Players& own,
                      const std::vector<std::uint64_t>& players, std::uint64_t now_ms,
                      const std::function<void(const std::string&)>& log, const Players& making = {}) {
    const Switches& sw = TheSwitches();
    if (!sw.on) return;   // (off: as before this file)
    const CoopLocalSaria::Switches& saria = CoopLocalSaria::TheSwitches();
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        const std::size_t i = static_cast<std::size_t>(k - 1);
        Seen& seen = TheSeen()[i];
        if (const std::uint64_t m = making[i]; m != 0 && m != own[i]) {
            if (seen.actor != m) seen = Seen{m, 0, 0, 0, 0};
            ++seen.made_frames;
            guest.Read(m + CoopPuppet::addr::kActorState, &seen.last_state, sizeof seen.last_state);
            if (CoopColors::ModelOf(guest, m) != 0) ++seen.model_frames;
        }
        Facts f;
        f.actor = own[i];
        std::uint32_t state = 0;
        if (f.actor != 0 && (!guest.Read(f.actor + CoopPuppet::addr::kActorState, &state, sizeof state) ||
                             state != CoopPuppet::addr::kStatePresent)) {
            f.actor = 0;   // (being made or deleted: never written)
        }
        if (f.actor != 0 && seen.actor != f.actor) seen = Seen{f.actor, 0, 0, 0, 0};
        const auto pick = CoopCharacter::Of(k);
        f.picking = CoopCharacter::Picking(k);
        f.chosen = pick.has_value();
        f.saria = CoopLocalSaria::PlaysSaria(saria, k, pick);
        f.show_link = !saria.hide_link;
        f.covered = Covered(driven, players, k, f.actor);
        FrameSeat(guest, sw, saria.gear_on_her, TheSeats()[i], k, f, now_ms, log, &seen);
        if (f.actor != 0 && seen.present_frames < 0xFFFFFFFFu) ++seen.present_frames;
    }
}

}  // namespace CoopLocalPrehide
