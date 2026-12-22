// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, the routing of the game's prompt and message screens (coop_local_route.h): the calls the frame site and
// the HUD site make (coop_local_game.cpp). Credit: ChaoticSPARTAN1. Stream rc2hud-10.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "coop_local_docommand.h"
#include "coop_local_route.h"

namespace CoopLocalRouteGame {

// (rc2hud-10-d) The latch's clock: ms of a steady clock.
inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The calc thread, each frame, before the HUD canvases' step: whose screens they are now, and the log.
// `split`: the views are split this frame (the log's lines are only said then, so a launch that never splits says
// nothing). `in_play(k)`: extra player k (1..) has a Link now. `talker`: who pressed a button last
// (CoopLocalPad::TalkerNow).
inline void Step(bool split, bool event, int talker, const std::function<bool(int)>& in_play,
                 const std::function<void(const std::string&)>& say) {
    CoopLocalRoute::Live& route = CoopLocalRoute::The();
    if (!route.TheConfig().on) {   // (said once, and only once split, so the off run's log proves the switch took)
        static bool said = false;
        if (say && split && !said)
            said = true, say(std::string("route: off (") + CoopLocalRoute::kMaster + "=0): the game's prompt and message screens "
                             "as before (player 1's half), the action prompt the game's own");
        return;
    }
    CoopLocalRoute::In in;
    in.event = event, in.talker = talker;
    for (int k = 1; k < CoopLocalRoute::kSeats; k++) in.in_play[static_cast<std::size_t>(k)] = in_play && in_play(k);
    route.Step(in);
    route.Expire(NowMs());   // (rc2hud-10-d: a held screen the route was not asked for in a while lets go)
    if (!say || !split) return;
    for (const std::string& line : route.Lines()) say(line);
}

// The HUD site's fit_of (only while the views are split, after the quick swap's rule: while a carousel is fitted into
// a half, a screen that is not one of hudfit's own counts as a part of it, as before): a routed screen's fit; none:
// the older rules.
// (rc2hud-10-d) `canvas`: the canvas being fitted (HudCanvases::Fitting()), `read`: guest reads. With them, a screen
// routed to its owner keeps the owner it came up with while the game's screen is up (coop_local_route_latch.h); 0 /
// no read: no latch (RC2.1). Only a latched screen's base fields are read (one 8-byte, one 5-byte, one 2-byte read).
inline std::optional<CoopLocalSplit::Fit> FitFor(std::uint64_t vtable, const CoopLocalLayout::Rect* views, int count,
                                                 int whole_w, int whole_h, CoopLocalHud::FitMode mode, bool anchors,
                                                 std::uint64_t canvas = 0, const CoopLocalRouteLatch::ReadFn& read = {}) {
    CoopLocalRoute::Live& route = CoopLocalRoute::The();
    if (read && canvas > CoopLocalSplit::kCanvasScreen && route.Latches(vtable))
        route.Latch(vtable, CoopLocalRouteLatch::ReadBase(read, canvas - CoopLocalSplit::kCanvasScreen, vtable), NowMs());
    return route.FitFor(vtable, views, count, whole_w, whole_h, mode,
                                        CoopLocalDoCommand::TheBoard().HidesGame(vtable), anchors);
}

}  // namespace CoopLocalRouteGame
