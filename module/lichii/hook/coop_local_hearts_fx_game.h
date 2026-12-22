// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's hearts as the game draws its own (coop_local_hearts_fx.h): the calc thread's reads.
// Called from coop_local_hud_game.h Frame (ten times a second while player 2's Link is in play). Reads only.
// Credit: ChaoticSPARTAN1.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_hearts_fx.h"
#include "coop_local_hud.h"

namespace CoopLocalHeartsFx {

inline constexpr std::uint32_t kIsDefenseUP = 0x56bbe07c;   // PlayerStatus.IsDefenseUP (docs/items.md)
inline constexpr std::uint32_t kLifeFlag = 0x31ab5580;      // PlayerStatus.Life (docs/items.md), a copy

inline void Sample(coop::host::GameMemory& memory, coop::host::GameFlags& flags, const CoopLocalHud::ReadFn& read,
                   std::uint64_t p2_actor, const std::function<void(const std::string&)>& log) {
    static const bool on = AllOn();
    if (!on || p2_actor == 0) return;
    const Parts& parts = Now();
    const bool defense = flags.get_bool(kIsDefenseUP).value_or(false);
    TheBoard().SetDefense(defense);
    const auto p2 = CoopLocalHud::LifeOf(read, p2_actor);
    static BornWatch watch;
    if (parts.born)
        if (const auto born = watch.Step(p2_actor, p2 ? p2->second : -1)) {
            TheBoard().Born(*born);
            if (log)
                log("local co-op: hearts: player 2's Link has a new heart container (" + std::to_string(*born + 1) +
                    " hearts): its \"Born\" animation plays when her half is drawn again");
        }
    // (B021) Both Links' life and the game's flag copy, said when they change (60 lines at most).
    coop::host::PlayerReader p1r(memory);
    const auto a1 = p1r.find_player_actor();
    // (find_player_actor gives the manager's first Link: if that is player 2's own Link, it is not player 1's, so his
    //  life is "not read" rather than hers twice)
    const auto p1 = a1 && *a1 != p2_actor ? CoopLocalHud::LifeOf(read, *a1) : std::nullopt;
    const auto flag = flags.get_int(kLifeFlag);
    struct Said {
        int f = -2, l1 = -2, m1 = -2, l2 = -2, m2 = -2;
        bool d = false;
        bool operator==(const Said&) const = default;
    };
    const Said now{flag ? *flag : -1, p1 ? p1->first : -1, p1 ? p1->second : -1, p2 ? p2->first : -1,
                   p2 ? p2->second : -1, defense};
    static Said said;
    static int times = 0;
    if (log && !(now == said) && times < 60) {
        times++;
        said = now;
        const auto q = [](const std::optional<std::pair<int, int>>& l) {
            return l ? std::to_string(l->first) + "/" + std::to_string(l->second) : std::string("not read");
        };
        log("local co-op: hearts: player 1's Link " + q(p1) + ", player 2's Link " + q(p2) +
            " (quarters); the game's PlayerStatus.Life flag " + (flag ? std::to_string(*flag) : std::string("not read")) +
            " follows " +
            Follows(flag, p1 ? std::optional<int>(p1->first) : std::nullopt,
                    p2 ? std::optional<int>(p2->first) : std::nullopt) +
            "; double defence " + (defense ? "on" : "off") + "; player 2 low life " +
            (p2 && Critical(p2->first, p2->second) ? "yes" : "no"));
    }
}

}  // namespace CoopLocalHeartsFx
