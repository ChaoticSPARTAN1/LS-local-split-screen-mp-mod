// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: each player's own item pick, the game's side (coop_local_quickswap.h SeatItems). Called from the
// hook's local frame (coop_hook.cpp LocalFrameOff) after CoopLocalGame::Frame and before player 2's HUD is sampled.
// It reads the game's item value (PlayerStatus.AssignableItem.Child / .Adult, by age) and, when the item button
// goes to another player, sets it to that player's pick through the game's own Enum queue (as the pause menu and
// the test command `assign` do). OFF unless LICHII_COOP_LOCAL_ITEM_PER_SEAT=1 (items are shared, ChaoticSPARTAN1's decision
// 8): without it nothing is read or written here. The value is then written with the world running, also while an
// item is in use: unproven until round Q2's mid-use hand-overs.
// Credit: ChaoticSPARTAN1.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"

#include "coop_local_game.h"
#include "coop_local_hud.h"
#include "coop_local_quickswap.h"
#include "coop_local_shot_aim.h"

namespace CoopLocalQuickSwapGame {

inline std::string_view EnumNameOf(std::uint32_t value) {
    for (const CoopLocalHud::ItemIconRow& r : CoopLocalHud::kItemIcons)
        if (coop::protocol::flag_hash(r.value) == value) return r.value;
    return {};
}

inline void Frame(coop::host::WritableGameMemory& memory, bool adult,
                  const std::function<void(const std::string&)>& log = {}) {
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (game == nullptr) return;
    CoopLocalQuickSwap::Live& qs = game->QuickSwap();
    if (!qs.Switch().per_seat) return;
    const std::uint32_t flag = adult ? CoopLocalHud::hash::kItemAdult : CoopLocalHud::hash::kItemChild;
    // (solo play: one cheap call that returns at once; the flag is read only with a second player in play, and once
    // more on the frame the last one left, to put player 1's pick back)
    static bool was_local = false;
    const bool local = qs.Local();
    std::optional<std::uint32_t> live;
    if (local || was_local) live = coop::host::GameFlags(memory).get_enum(flag);
    was_local = local;
    const CoopLocalQuickSwap::SeatItems::Out out = qs.Items(adult, live);
    bool set = true;
    if (out.write) set = coop::host::GameFlags::set_enum(memory, flag, *out.write);
    // Write OoT's built-in per-Player AssignableItem override (PlayerComponent+0x7dc) for P2..P4 so P1 and P2 never
    // overwrite each other's Bow / Fire / Ice / Light Arrow / Slingshot / Hookshot / Longshot / Boomerang mid-draw.
    if (CoopLocalShotAim::TheSwitches().assign_ov) {
        const CoopLocalShotAim::ReadFn r = [&memory](std::uint64_t a, void* buf, std::size_t n) {
            return memory.read(a, std::span<std::uint8_t>(static_cast<std::uint8_t*>(buf), n));
        };
        const CoopLocalShotAim::WriteFn w = [&memory](std::uint64_t a, const void* buf, std::size_t n) {
            return memory.write(a, std::span<const std::uint8_t>(static_cast<const std::uint8_t*>(buf), n));
        };
        for (const CoopLocalGame::SeatNow& seat : game->Seats()) {
            if (seat.player < 1 || seat.actor == 0) continue;
            std::int32_t idx = -1;
            if (local) {
                if (const auto pick = qs.ItemOf(seat.player)) {
                    idx = CoopLocalShotAim::AssignableIndexOf(EnumNameOf(*pick));
                }
            }
            CoopLocalShotAim::WriteAssignOverride(r, w, seat.actor, idx);
        }
    }
    static int said = 0;
    if (log && !out.note.empty() && said < 200) {
        said++;
        log("local co-op: items: " + out.note + " ('" + CoopLocalHud::ItemIcon(live.value_or(0)) + "' -> " +
            (out.write ? "'" + CoopLocalHud::ItemIcon(*out.write) + "'" + (set ? "" : ", NOT set") : "kept") + ")");
    }
}

}  // namespace CoopLocalQuickSwapGame
