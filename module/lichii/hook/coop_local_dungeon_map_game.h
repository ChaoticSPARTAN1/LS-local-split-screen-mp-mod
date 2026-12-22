// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2-b023): what player 2's dungeon minimap and her marker over player 1's need from the game, read
// on the calc thread with the rest of her HUD (coop_local_hud_game.h Frame, ten times a second). Reads only. Credit:
// ChaoticSPARTAN1. See coop_local_dungeon_map.h.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_dungeon_map.h"
#include "coop_local_map_marks.h"
#include "coop_local_p1map_seen.h"

namespace CoopLocalDungeonMapGame {

// `p2_actor`: player 2's Link (non-zero). `flags`: the game's flag tables (the caller's). `adult`: the age (one game).
inline void Frame(coop::host::GameMemory& memory, coop::host::GameFlags& flags, std::uint64_t p2_actor, bool adult,
                  const std::function<void(const std::string&)>& log = {}) {
    using namespace CoopLocalDungeonMap;
    static const bool on = On();
    static const bool need_map = NeedFrom() == Need::map;
    static const bool p1_on = P1On(P1ModeFrom(), CoopLocalMapMarks::P1On());
    if ((!on && !p1_on) || p2_actor == 0) {
        HasMapNow().store(-1, std::memory_order_relaxed);
        return;
    }
    // The team's map of her dungeon, for LICHII_COOP_LOCAL_P2_DMAP_NEED=map (said when it changes, 12 times at most).
    if (on && need_map) {
        coop::host::PlayerReader p2(memory);
        p2.set_actor(p2_actor);
        const std::string dungeon = CoopLocalDungeonHud::DungeonOf(p2.read_scene().value_or(""));
        int has = -1;
        if (!dungeon.empty())
            if (const auto got = flags.get_bool(MapHash(dungeon))) has = *got ? 1 : 0;
        static int said = -2, times = 0;
        if (log && has != said && times < 12) {
            times++, said = has;
            log("local co-op: dungeon minimap: the team's map of " + (dungeon.empty() ? std::string("(no dungeon)") : dungeon) +
                (has < 0 ? ": not read" : has ? ": owned" : ": not owned"));
        }
        HasMapNow().store(has, std::memory_order_relaxed);
    }
    // Her marker over his dungeon minimap without rc2ui-hud2-b's own reads (LICHII_COOP_LOCAL_P1DMAP_MARKS=1 alone): his
    // place and his event flag, as coop_local_hud_game.h reads them for LICHII_COOP_LOCAL_P1MAP_MARKS.
    static const bool marks_read = CoopLocalMapMarks::On() || CoopLocalMapMarks::P1On();
    if (p1_on && !CoopLocalMapMarks::P1On()) {
        coop::host::PlayerReader p1(memory);
        CoopLocalP1MapSeen::The().Event(p1.read_event_running());
        if (!marks_read) {
            const auto pos = p1.read_position();
            const auto scene = p1.read_scene();
            if (pos && scene) {
                CoopLocalMinimap::Place place;
                place.pos = {(*pos)[0], (*pos)[1], (*pos)[2]};
                if (const auto q = p1.read_rotation()) place.rot = std::array<float, 4>{(*q)[0], (*q)[1], (*q)[2], (*q)[3]};
                place.scene = *scene;
                place.adult = adult;
                CoopLocalMapMarks::TheP1Board().Set(place);
            } else {
                CoopLocalMapMarks::TheP1Board().Clear();
            }
        }
    }
}

}  // namespace CoopLocalDungeonMapGame
