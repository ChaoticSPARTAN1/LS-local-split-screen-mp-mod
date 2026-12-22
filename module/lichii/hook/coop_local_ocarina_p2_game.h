// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the game's side of coop_local_ocarina_p2.h (whose Ocarina player 1's Link plays), and one log line
// with player 1's age for the round tools (a kid round must have a kid player 1). Called from the hook's local frame
// (coop_hook.cpp LocalFrameOff) after CoopLocalGame::Frame. Reads only. Credit: ChaoticSPARTAN1.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_game.h"
#include "coop_local_ocarina_p2.h"
#include "coop_local_ocarina_self_game.h"

namespace CoopLocalOcarinaP2Game {

inline void Frame(coop::host::GameMemory& memory, bool in_game, bool adult,
                  const std::function<void(const std::string&)>& log = {}) {
    // (coop_local_ocarina_self.h: a local Saria's own Ocarina in her half; LICHII_COOP_LOCAL_OCARINA_SELF=0: off)
    CoopLocalOcarinaSelfGame::Frame(memory, in_game, log);
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    CoopLocalOcarinaP2::Live& live = CoopLocalOcarinaP2::The();
    const bool seats = game != nullptr && CoopLocalGame::HasSeats();
    // (round tools: player 1's age, said when it changes while a second player is in play)
    static int said_age = -1;
    if (seats && in_game && (adult ? 1 : 0) != said_age) {
        said_age = adult ? 1 : 0;
        if (log) log(std::string("local co-op: player 1 plays as the ") + (adult ? "adult" : "kid"));
    } else if (!seats) {
        said_age = -1;
    }
    if (live.Switch().mode == CoopLocalOcarinaP2::Mode::off) return;
    CoopLocalOcarinaP2::Live::In in;
    std::optional<std::string> anim;
    if (seats && in_game) {
        for (const CoopLocalGame::SeatNow& s : CoopLocalGame::Seats())
            if (s.player >= 1 && s.player <= CoopLocalInput::kMostExtra && s.actor != 0) {
                in.in_play[static_cast<std::size_t>(s.player - 1)] = true;
                std::int32_t st[4] = {};
                std::uint64_t b = 0;
                if (game->ReadPad(s.player, &b, st)) in.extra[static_cast<std::size_t>(s.player - 1)] = b;
                in.local = true;
            }
        if (in.local) {
            coop::host::PlayerReader reader(memory);   // (no actor set: player 1's Link)
            if (const auto a = reader.read_animation()) anim = a->name;
        }
    }
    if (anim) in.p1_anim = std::string_view(*anim);
    const CoopLocalOcarinaP2::Live::Out o = live.Step(in);
    static int said = 0;
    for (const std::string& note : o.notes)
        if (log && said < 200) said++, log("local co-op: " + note);
}

}  // namespace CoopLocalOcarinaP2Game
