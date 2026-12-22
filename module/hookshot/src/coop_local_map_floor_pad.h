// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-27, B035b): the pad thread's part of the Map page's floor (lichii/hook/
// coop_local_map_floor.h): who opened the menu, whether the Map page shows our dungeon, the page's floors (the HUD
// screen's +0x1368, patch 0018's screen), and the d-pad presses that move it to player 2's floor, ORed into player 1's
// pad word after her pad is merged in (hos_coop_pad, coop_local_menu_merge.h). Only included by coop_hookshot.cpp.
// Credit: ChaoticSPARTAN1.
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

#include "common/logging.h"
#include "coop_local_game.h"
#include "coop_local_input.h"
#include "coop_local_map_floor.h"
#include "coop_map_page.h"
#include "coop_runtime.h"

namespace CoopLocalMapFloorPad {

static_assert(CoopLocalMapFloor::kSeats == CoopLocalInput::kMostExtra + 1);

// hos_coop_pad's thread. `own`: player 1's buttons before the merge; `merged`: what the game gets now. Returns
// `merged` with this frame's floor presses. Nothing unless the calc thread's sample has a player 2 in play.
inline std::uint64_t OnPad(const CoopLocalGame::Game& game, std::uint64_t own, std::uint64_t merged) {
    using namespace CoopLocalMapFloor;
    static const Mode mode = TheMode();
    if (mode == Mode::off) return merged;
    const auto sample = TheBoard().Get();
    if (!sample || !sample->p2) return merged;
    static std::mutex m;
    static Opener opener;
    static PageWatch watch;
    static Planner planner;
    static int said = 0, said_show = 0;
    static bool was_shown = false;
    std::lock_guard lock(m);
    const std::int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now().time_since_epoch()).count();
    const auto menu = CoopMapPage::MenuState();
    const bool map_page = menu && menu->map_page;
    std::array<std::optional<std::uint64_t>, kSeats> pads{};
    pads[0] = own;
    for (int k = 1; k < kSeats; k++) {
        std::uint64_t b = 0;
        std::int32_t s[4] = {};
        if (game.ReadPad(k, &b, s)) pads[static_cast<std::size_t>(k)] = b;
    }
    opener.Step((menu && menu->menu_open) || map_page || game.MergeOn(), now, pads);
    In in;
    in.now_ms = now;
    in.mode = mode;
    in.shown = watch.Update(map_page, (merged & kY) != 0) && map_page;
    if (in.shown) {
        in.owner = opener.Owner(game.Pads().MenuOwner());
        std::int32_t f[3] = {};
        if (menu->hud_screen != 0 && CoopRuntime::Read(menu->hud_screen + CoopMapPage::kHudFloors, f, sizeof f))
            in.game = GameFloorsFrom(f);
        in.floors = sample->floors;
        in.p1_y = sample->p1_y;
        in.p2_y = sample->p2_y;
        in.players_dpad = (merged & (kUp | kDown)) != 0;
    }
    const Out out = planner.Step(in);
    if (in.shown && !was_shown) said_show = 0;   // (a cap per page show, so a long one-launch matrix keeps its lines)
    was_shown = in.shown;
    if (out.log && said_show < kLinesPerShow && said < kLinesPerRun) {
        said++, said_show++;
        LOG_INFO(Core, "coop: local co-op: map floor: {} ({})", *out.log, sample->scene);
    }
    // (review 1, B2: once a menu we pressed in has closed, read player 1's minimap floor: D-B035b M2c)
    static CloseCheck after_close;
    if (out.buttons != 0) after_close.Arm();
    if (after_close.Armed()) {
        std::optional<GameFloors> now_floors;
        std::int32_t c[3] = {};
        if (menu && menu->hud_screen != 0 && CoopRuntime::Read(menu->hud_screen + CoopMapPage::kHudFloors, c, sizeof c))
            now_floors = GameFloorsFrom(c);
        const auto p1 = sample->floors ? FloorOf(*sample->floors, sample->p1_y) : std::nullopt;
        const auto line = after_close.Step((menu && menu->menu_open) || map_page, now, now_floors, p1);
        if (line && said < kLinesPerRun) {
            said++;
            LOG_INFO(Core, "coop: local co-op: map floor: {} ({})", *line, sample->scene);
        }
    }
    return merged | out.buttons;
}

}  // namespace CoopLocalMapFloorPad
