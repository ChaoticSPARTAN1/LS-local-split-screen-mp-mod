// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op (split screen): what each local extra player's own Player is doing, for her fairy
// (coop_local_fairy_sense.h): its animation command, read as player 2's HUD reads it for the B button
// (coop_local_hud_game.h). Called from the hook's local frame (coop_hook.cpp) after CoopLocalGame::Frame. Reads only.
// Nothing unless LICHII_COOP_LOCAL_FAIRY=1 and LICHII_COOP_LOCAL_FAIRY_SENSE is not 0. Player 1's Player is never read
// here. Credit: ChaoticSPARTAN1.
#pragma once

#include <functional>
#include <string>

#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_fairy.h"
#include "coop_local_fairy_aim.h"
#include "coop_local_fairy_flight.h"
#include "coop_local_fairy_sense.h"
#include "coop_local_game.h"

namespace CoopLocalFairyGame {

inline void Frame(coop::host::GameMemory& memory, const std::function<void(const std::string&)>& log = {}) {
    static const bool on = CoopLocalFairy::TheSwitches().on && CoopLocalFairyFlight::TheSwitches().sense;
    if (!on) return;
    static CoopLocalFairySense::OwnerState said = CoopLocalFairySense::OwnerState::unknown;
    static int times = 0;
    for (const CoopLocalGame::SeatNow& seat : CoopLocalGame::Seats()) {
        if (seat.actor == 0) continue;
        coop::host::PlayerReader reader(memory);
        reader.set_actor(seat.actor);
        const auto anim = reader.read_animation();
        if (!anim) continue;   // (not read: her state goes stale and counts as unknown)
        CoopLocalFairySense::TheStates().Offer(seat.player, anim->name, CoopLocalFairyAim::NowMs());
        // (player 2 only, 60 times at most: what her fairy takes her owner to be doing, when it changes)
        const CoopLocalFairySense::OwnerState state = CoopLocalFairySense::StateOf(anim->name);
        if (log && seat.player == 1 && state != said && times < 60) {
            ++times;
            said = state;
            log(std::string("local co-op: fairy: player 2's own Player: ") + CoopLocalFairySense::StateText(state) +
                " (command " + anim->name + ")");
        }
    }
}

}  // namespace CoopLocalFairyGame
