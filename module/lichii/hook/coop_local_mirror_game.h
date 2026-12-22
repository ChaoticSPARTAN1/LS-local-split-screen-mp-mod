// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, the second copy of the game's shared screens (coop_local_mirror.h): the calls the frame site and the
// HUD site make (coop_local_game.cpp). Credit: ChaoticSPARTAN1. Stream rc2hud-10-b.
#pragma once

#include <cstdint>

#include "coop_local_mirror.h"
#include "coop_local_route.h"

namespace CoopLocalMirrorGame {

inline const CoopLocalMirror::Config& TheConfig() {
    static const CoopLocalMirror::Config c = CoopLocalMirror::Config::From();
    return c;
}

// The calc thread, each frame, after the route's step (coop_local_route_game.h Step): which half each shared screen's
// original is in, for the draw side. `split`: the views are split this frame; `p2_in_play`: player 2 has a Link.
// Nothing while every copy is off (LICHII_COOP_LOCAL_MIRROR=0).
inline void Step(bool split, bool p2_in_play, std::int64_t now_ms) {
    const CoopLocalMirror::Config& c = TheConfig();
    if (!c.Any()) return;
    CoopLocalMirror::Plan p;
    p.split = split, p.seats = p2_in_play ? 2 : 1, p.ms = now_ms;
    const CoopLocalRoute::Live& route = CoopLocalRoute::The();
    for (int i = 0; i < CoopLocalMirror::kCount; i++)
        p.original[static_cast<std::size_t>(i)] =
            CoopLocalMirror::OriginalSeat(route.TheConfig(), route.TheOwners(), CoopLocalMirror::kSpecs[static_cast<std::size_t>(i)].vtable, p.seats);
    CoopLocalMirror::TheBoard().Set(p);
}

// The HUD site (the canvas thread): any canvas set up; the shared screens' ones are noted (one guest read per canvas).
inline void Note(std::uint64_t canvas, const CoopLocalHud::ReadFn& read) {
    if (TheConfig().Any()) CoopLocalMirror::TheWatch().Note(canvas, read);
}

}  // namespace CoopLocalMirrorGame
