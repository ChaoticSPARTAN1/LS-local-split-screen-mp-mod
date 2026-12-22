// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-1): the calc thread's part of player 1's d-pad row (coop_local_p1_dpad.h). Reads only.
// Called from CoopLocalHud::Frame (coop_local_hud_game.h) at the HUD's pace, while player 2 is in, with his row
// switched on: whether his HUD is away (his own Link's event flag and command, the B rules player 2's HUD uses:
// CoopLocalHud::BOf), and his own Link's max life (his Life component, CoopLocalHud::LifeOf; review S1). (The probe of
// the game's own row runs at the HUD site: coop_local_p1_dpad_probe.h, Game::HudFit.)
// Credit: ChaoticSPARTAN1.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_hud.h"
#include "coop_local_p1_dpad.h"

namespace CoopLocalP1Dpad {

inline void Frame(coop::host::GameMemory& memory) {
    static const bool on = ModeFrom() != Mode::off;
    if (!on) return;
    const CoopLocalHud::ReadFn read = [&memory](std::uint64_t a, void* out, std::size_t n) {
        return memory.read(a, std::span<std::uint8_t>(static_cast<std::uint8_t*>(out), n));
    };
    coop::host::PlayerReader p1(memory);   // (no actor set: player 1's Link)
    if (const auto actor = p1.find_player_actor())
        if (const auto life = CoopLocalHud::LifeOf(read, *actor)) HisLife().Set(life->second);
    const std::optional<bool> event = p1.read_event_running();
    if (!event) return;   // (not read: Status().EventNow() goes stale, his row waits)
    const auto anim = p1.read_animation();
    const CoopLocalHud::BLook b = CoopLocalHud::BOf(*event, anim ? std::optional<std::string_view>(anim->name) : std::nullopt);
    Status().Event(b == CoopLocalHud::BLook::hidden);
}

}  // namespace CoopLocalP1Dpad
