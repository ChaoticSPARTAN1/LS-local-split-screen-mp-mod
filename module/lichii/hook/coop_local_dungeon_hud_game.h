// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-8): what player 2's dungeon HUD shows (coop_local_dungeon_hud.h), read on the calc
// thread with the rest of her HUD (coop_local_hud_game.h Frame, ten times a second). Reads only. Credit: ChaoticSPARTAN1.
#pragma once

#include <cmath>
#include <cstdint>
#include <functional>
#include <string>

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_dungeon_hud.h"

namespace CoopLocalDungeonHudGame {

// `p2_actor`: player 2's Link (non-zero). `flags`: the game's flag tables (the caller's).
inline void Frame(coop::host::GameMemory& memory, coop::host::GameFlags& flags, std::uint64_t p2_actor,
                  const std::function<void(const std::string&)>& log = {}) {
    using namespace CoopLocalDungeonHud;
    static const bool on = On();
    if (!on) return;
    if (p2_actor == 0) {
        TheBoard().Clear();
        return;
    }
    Sample s;
    coop::host::PlayerReader p2(memory);
    p2.set_actor(p2_actor);
    if (const auto scene = p2.read_scene()) s.scene = *scene;
    if (const auto pos = p2.read_position()) s.p2_y = (*pos)[1];
    coop::host::PlayerReader p1(memory);
    if (const auto pos = p1.read_position()) s.p1_y = (*pos)[1];
    s.dungeon = DungeonOf(s.scene);
    if (!s.dungeon.empty()) {
        s.keys = flags.get_int(KeysHash(s.dungeon)).value_or(-1);
        s.boss = flags.get_bool(BossKeyHash(s.dungeon)).value_or(false);
    }
    TheBoard().Set(s);
    // (said when the dungeon or its keys change, 30 times at most)
    static std::string said_dungeon = "-";
    static int said_keys = -2;
    static bool said_boss = false;
    static int times = 0;
    if (log && times < 30 && (s.dungeon != said_dungeon || s.keys != said_keys || s.boss != said_boss)) {
        times++;
        said_dungeon = s.dungeon, said_keys = s.keys, said_boss = s.boss;
        log(s.dungeon.empty()
                ? "local co-op: dungeon HUD: scene '" + s.scene + "' is no dungeon: no key counter or floor label for player 2"
                : "local co-op: dungeon HUD: " + s.dungeon + ": small keys " +
                      (s.keys < 0 ? std::string("not read") : std::to_string(s.keys)) + ", boss key " +
                      (s.boss ? "owned" : "not owned") + " (shared: one save)");
    }
}

}  // namespace CoopLocalDungeonHudGame
