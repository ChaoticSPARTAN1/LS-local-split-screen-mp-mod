// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-27, B035b): the calc thread's sample for the Map page's floor (coop_local_map_floor.h):
// the scene, both Links' feet and the dungeon's floors (the HUD pack's floors.txt, read once here, not on the pad
// thread). Called at the end of the hook's local frame (coop_hook.cpp LocalFrameOff), which runs only while extra
// local players are in play (and once more when they leave). Reads only. Credit: ChaoticSPARTAN1.
#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>

#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_hud.h"
#include "coop_local_game.h"
#include "coop_local_map_floor.h"

namespace CoopLocalMapFloorGame {

using Log = std::function<void(const std::string&)>;

// floors.txt in the HUD pack's folder (CoopHud::Folder), read once; an empty table without it (nothing is done then).
inline const CoopLocalMapFloor::Table& TheTable(const Log& log) {
    static const CoopLocalMapFloor::Table table = [&log] {
        const auto dir = CoopHud::Folder();
        if (!dir) {
            if (log) log("local co-op: map floor: no HUD pack folder: the Map page keeps the game's floor for player 2");
            return CoopLocalMapFloor::Table{};
        }
        std::ifstream in(*dir / "floors.txt", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        int bad = 0;
        CoopLocalMapFloor::Table t = CoopLocalMapFloor::ParseFloors(text, &bad);
        if (log)
            log(t.empty() ? "local co-op: map floor: the HUD pack has no usable floors.txt (make it with the HUD pack's "
                            "hud_keys): the Map page keeps the game's floor for player 2"
                          : "local co-op: map floor: floors.txt: " + std::to_string(t.size()) + " dungeons (" +
                                std::to_string(bad) + " lines not read); LICHII_COOP_LOCAL_P2_MAP_FLOOR=" +
                                CoopLocalMapFloor::NameOf(CoopLocalMapFloor::TheMode()));
        return t;
    }();
    return table;
}

// `scene` / `p1`: player 1's (the frame's full read). Ten times a second at most.
inline void Frame(coop::host::GameMemory& memory, const std::optional<std::string>& scene,
                  const std::optional<coop::host::Vec3>& p1, const Log& log = {}) {
    using namespace CoopLocalMapFloor;
    static const Mode mode = TheMode();
    if (mode == Mode::off) return;
    std::uint64_t p2_actor = 0;
    for (const CoopLocalGame::SeatNow& s : CoopLocalGame::Seats())
        if (s.player == 1) p2_actor = s.actor;
    if (p2_actor == 0) {
        TheBoard().Clear();
        return;
    }
    static std::chrono::steady_clock::time_point next{};
    const auto now = std::chrono::steady_clock::now();
    if (now < next) return;
    next = now + std::chrono::milliseconds(100);
    Sample s;
    s.p2 = true;
    s.scene = scene.value_or(std::string());
    s.floors = Find(TheTable(log), s.scene);
    if (p1) s.p1_y = (*p1)[1];
    coop::host::PlayerReader p2(memory);
    p2.set_actor(p2_actor);
    if (const auto pos = p2.read_position()) s.p2_y = (*pos)[1];
    TheBoard().Set(s);
}

}  // namespace CoopLocalMapFloorGame
