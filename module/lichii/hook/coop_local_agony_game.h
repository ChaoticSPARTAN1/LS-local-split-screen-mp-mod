// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the Stone of Agony indicator per player (coop_local_agony.h), the game's side. Called from the hook's
// local frame (coop_hook.cpp LocalFrameOff) after player 2's HUD is sampled. Reads the stone (IsGet), each Player's own
// stone piece and its AS command, and the game's one value (AgonyStoneResponse); writes that value only to keep player
// 1's half on his own state (CoopLocalAgony::P1Keeper, through the game's own Enum queue, as the quick swap's item
// write does). Nothing without player 2 in the game, or with LICHII_COOP_LOCAL_AGONY=0.
// Credit: ChaoticSPARTAN1 (stream rc2hud-4).
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"

#include "coop_local_agony.h"
#include "coop_local_hud_game.h"

namespace CoopLocalAgonyGame {

struct Seen {
    std::optional<CoopLocalAgony::Piece> piece;
    std::optional<std::string> command;   // its AS command (nothing: none playing, or not readable)
    std::optional<CoopLocalAgony::Response> response;
};

inline Seen Look(coop::host::GameMemory& memory, std::uint64_t player) {
    Seen s;
    if (player == 0) return s;
    const CoopLocalAgony::ReadFn read = [&memory](std::uint64_t a, void* out, std::size_t n) {
        return memory.read(a, std::span<std::uint8_t>(static_cast<std::uint8_t*>(out), n));
    };
    s.piece = CoopLocalAgony::FindStone(read, player);
    if (!s.piece) return s;
    coop::host::PlayerReader r(memory);   // (any actor's AS controller: the same walk as a Player's)
    r.set_actor(s.piece->actor);
    const auto anim = r.read_animation();
    if (anim) s.command = anim->name;
    s.response = CoopLocalAgony::ResponseOf(s.command);   // (nothing read: unknown, so nothing is written for it)
    return s;
}

inline std::string Text(const Seen& s) {
    if (!s.piece) return "no stone piece";
    return s.piece->name + " in " + (s.piece->armor ? "armor link " : "hand slot ") + std::to_string(s.piece->index) +
           (s.command ? ", AS '" + *s.command + "'" : std::string(", AS not read"));
}

inline void Frame(coop::host::WritableGameMemory& memory, const std::function<void(const std::string&)>& log = {}) {
    static const CoopLocalAgony::Mode mode = CoopLocalAgony::ModeFrom();
    static CoopLocalAgony::P1Keeper keeper;
    if (mode == CoopLocalAgony::Mode::off) return;
    const std::uint64_t p2 = CoopLocalHud::P2Actor();
    if (p2 == 0) {   // (solo play: nothing read, nothing written)
        CoopLocalAgony::TheBoard().Clear();
        keeper = {};   // (a wait from before she left never counts when she rejoins)
        return;
    }
    coop::host::GameFlags flags(memory);
    const bool owned = flags.get_bool(CoopLocalAgony::hash::kIsGet).value_or(false);
    CoopLocalAgony::Shared shared;
    shared.owned = owned;
    Seen his, hers;
    std::optional<std::uint32_t> game;
    if (owned) {
        coop::host::PlayerReader p1(memory);
        const std::uint64_t p1_actor = p1.find_player_actor().value_or(0);
        if (p1_actor != p2) his = Look(memory, p1_actor);   // (the lookup's fallback can be hers: then his is unknown)
        hers = Look(memory, p2);
        shared.p2 = hers.response;
        game = flags.get_enum(CoopLocalAgony::hash::kResponse);
    }
    CoopLocalAgony::TheBoard().Set(shared);
    const std::int64_t now_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const std::optional<std::uint32_t> fix = keeper.Step(mode, owned, his.response, game, now_ms);
    bool set = false;
    if (fix) set = coop::host::GameFlags::set_enum(memory, CoopLocalAgony::hash::kResponse, *fix);
    // Said when anything changes (60 lines at most) and at every write (40 at most).
    static std::string said;
    static int times = 0, fixes = 0;
    if (!log) return;
    const std::optional<CoopLocalAgony::Response> shown = game ? CoopLocalAgony::FromHash(*game) : std::nullopt;
    const std::string now = !owned ? std::string("not had (IsGet.Item_AgonyStone)")
                                   : std::string("player 1 ") + CoopLocalAgony::NameOf(his.response) + " (" + Text(his) +
                                         "), player 2 " + CoopLocalAgony::NameOf(hers.response) + " (" + Text(hers) +
                                         "), the game's value " + (shown ? CoopLocalAgony::NameOf(*shown) : "unknown");
    if (now != said && times < 60) {
        times++;
        said = now;
        log("local co-op: Stone of Agony: " + now + (owned && !hers.piece ? ": player 2's Player wears no stone piece, so her "
                                                                             "half shows no indicator" : ""));
    }
    if (fix && fixes < 40) {
        fixes++;
        log(std::string("local co-op: Stone of Agony: the game's value ") + (shown ? CoopLocalAgony::NameOf(*shown) : "?") +
            " is player 2's, not player 1's: set to " + CoopLocalAgony::NameOf(his.response) + " for his half" +
            (set ? "" : " (NOT set: the game's queue refused it, tried again later)") +
            " (LICHII_COOP_LOCAL_AGONY=p2: left alone)");
    }
}

}  // namespace CoopLocalAgonyGame
