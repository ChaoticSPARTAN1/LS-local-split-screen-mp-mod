// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2r1-drink, coop_local_drink_half.h): the command each seat's Link plays, for the drink keeper.
// Called from the hook's local frame (coop_hook.cpp LocalFrameOff) after CoopLocalGame::Frame; the keeper steps in the
// next frame's StepAway with these. The pad router also uses this read to preserve native ladder and vine controls.
// No reads without local seats or when both features are off.
// Credit: ChaoticSPARTAN1.
#pragma once

#include <span>
#include <string>

#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_drink_half.h"
#include "coop_local_cam2_tunnel.h"
#include "coop_local_game.h"
#include "coop_local_docommand.h"

namespace CoopLocalDrinkHalfGame {

inline void Frame(coop::host::GameMemory& memory, bool in_game) {
    CoopLocalDrinkHalf::Commands& c = CoopLocalDrinkHalf::TheCommands();
    for (std::string& a : c.anim) a.clear();
    auto* game = CoopLocalGame::Installed();
    static CoopLocalCam2Tunnel::Passage passage;
    if (!game) return;
    auto& pads = game->Pads();
    if (!in_game || !CoopLocalGame::HasSeats() || (!CoopLocalDrinkHalf::The().Switch().on && !pads.Switch().turn && !game->Alt())) {
        passage = {};
        CoopLocalCam2Tunnel::crawling_actor.store(0, std::memory_order_relaxed);
        for (int k = 0; k < CoopLocalDrinkHalf::kSeats; ++k) pads.ObserveClimb(k, 0, {});
        return;
    }
    std::array<std::uint64_t, CoopLocalDrinkHalf::kSeats> actors{};
    coop::host::PlayerReader p1(memory);   // (no actor set: player 1's Link)
    if (const auto a = p1.read_animation()) c.anim[0] = a->name;
    if (CoopLocalPad::Router::Climbing(c.anim[0])) actors[0] = p1.find_player_actor().value_or(0);
    for (const CoopLocalGame::SeatNow& s : CoopLocalGame::Seats()) {
        if (s.player < 1 || s.player >= CoopLocalDrinkHalf::kSeats || s.actor == 0) continue;
        coop::host::PlayerReader r(memory);
        actors[static_cast<std::size_t>(s.player)] = s.actor;
        r.set_actor(s.actor);
        if (const auto a = r.read_animation()) c.anim[static_cast<std::size_t>(s.player)] = a->name;
    }
    const auto read = [&memory](std::uint64_t at, void* out, std::size_t n) {
        return memory.read(at, std::span(static_cast<std::uint8_t*>(out), n));
    };
    const bool offered = CoopLocalDoCommand::ReadCommand(actors[1], read) == 14; // Crawl
    std::uint64_t buttons = 0;
    if (offered || passage.AtMouth()) {
        std::int32_t stick[4]{};
        game->ReadPad(1, &buttons, stick);
    }
    const bool inside = passage.Step(actors[1], c.anim[1], offered, (buttons & 1u) != 0);
    CoopLocalCam2Tunnel::crawling_actor.store(inside ? actors[1] : 0, std::memory_order_relaxed);
    for (int k = 0; k < CoopLocalDrinkHalf::kSeats; ++k) {
        const auto i = static_cast<std::size_t>(k);
        pads.ObserveClimb(k, actors[i], c.anim[i]);
    }
}

}  // namespace CoopLocalDrinkHalfGame
