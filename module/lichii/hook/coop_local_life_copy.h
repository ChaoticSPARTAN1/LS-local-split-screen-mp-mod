// SPDX-License-Identifier: GPL-3.0-or-later
// Both live players can update the one PlayerStatus.Life flag. In Own Hearts,
// only the first actor's life belongs on the game's HUD and in the save.
#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <span>

#include "coop/host/game_flag_events.hpp"
#include "coop/host/game_flags.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_input.h"
#include "coop_local_moments.h"

namespace CoopLocalLifeCopy {
inline constexpr std::uint32_t kLife = 0x31ab5580;

// Published on the local frame. The applier can run on another game thread,
// so it must recheck the live actors and never use a cached life value.
inline std::atomic<std::uint64_t> owner{0};

struct Probe {
    const char* state = "inactive";
    int first = -1, second = -1;
};

inline bool NeedsCopy(const std::optional<CoopLocalMoments::Life>& first,
                      const std::optional<CoopLocalMoments::Life>& second) {
    return first && second && first->entry != second->entry && first->life > 0 && second->life > 0 &&
           first->most == second->most && first->life != second->life;
}

inline bool BeforeApply(coop::host::WritableGameMemory& memory, std::uint64_t manager,
                        const CoopLocalInput::Players& players, Probe* probe = nullptr) {
    const auto first = owner.load(std::memory_order_acquire);
    const auto second = players.ActorOf(1);
    if (!first || !second) return false;
    if (probe) probe->state = "first actor";
    if (players.Of(first) != 0 ||
        coop::host::PlayerReader(memory).find_player_actor() != first) return false;
    if (probe) probe->state = "second actor";
    coop::host::PlayerReader partner(memory);
    partner.set_actor(second);
    if (!partner.find_player_actor()) return false;
    static const auto loading = coop::host::flag_hash("Sequence_IsLoadingBanc");
    if (probe) probe->state = "loading";
    if (coop::host::GameFlags(memory).get_bool(loading).value_or(true)) return false;
    const auto read = [&memory](std::uint64_t at, void* out, std::size_t n) {
        return memory.read(at, std::span(static_cast<std::uint8_t*>(out), n));
    };
    const auto p1 = CoopLocalMoments::LifeOf(read, first);
    const auto p2 = CoopLocalMoments::LifeOf(read, second);
    if (probe) *probe = {"life", p1 ? p1->life : -1, p2 ? p2->life : -1};
    if (!NeedsCopy(p1, p2) || owner.load(std::memory_order_acquire) != first || players.ActorOf(1) != second)
        return false;
    if (probe) probe->state = "queue";
    return coop::host::replace_queued_int(memory, manager, kLife, p2->life, p1->life);
}
}  // namespace CoopLocalLifeCopy
