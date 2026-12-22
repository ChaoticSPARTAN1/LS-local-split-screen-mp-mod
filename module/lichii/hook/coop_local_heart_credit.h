// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "coop_local_heart_fx.h"
#include "coop_local_moments.h"

namespace CoopLocalHeartCredit {
using CoopLocalHeartFx::Players;

// The native pouch can address a four-quarter ground recovery to the
// default Player. Route the existing message once, before Life::update.
// Keep the disappearance checks for hosts without this callback.
class Route {
public:
    void Allow(Players players, int tutorial, std::int64_t now) {
        std::lock_guard lock(mu_);
        players_ = players;
        tutorial_ = tutorial;
        at_ = now;
    }

    std::uint64_t Target(std::uint64_t component, std::int64_t now,
                         CoopLocalHeartFx::TutorialProbe& probe, const CoopLocalMoments::Read& read) {
        Players players;
        int seat;
        {
            std::lock_guard lock(mu_);
            if (!players_.Ready() || now < at_ || now - at_ > 200) return 0;
            players = players_;
            seat = tutorial_;
        }
        if (!component || !read) return 0;
        if (seat == -1) {
            const auto contact = probe.Sample(now, read, players);
            if (contact.hearts.size() != 1) return 0;
            seat = contact.seat;
        }
        if (seat != 0 && seat != 1) return 0;
        const auto a = CoopLocalMoments::LifeOf(read, players.first);
        const auto b = CoopLocalMoments::LifeOf(read, players.second);
        if (!a || !b || a->life <= 0 || b->life <= 0 || a->most != b->most ||
            a->entry == b->entry || a->component == b->component) return 0;
        const auto& from = seat ? *a : *b;
        const auto& to = seat ? *b : *a;
        if (component != from.component) return 0;
        // Both Life components must still belong to these players. Do not
        // mix two recoveries or interfere with a pending damage update.
        for (const auto& life : {*a, *b}) {
            std::uint64_t owner{};
            std::int32_t queued{}, pending{};
            if (!read(life.component + 0x18, &owner, sizeof owner) ||
                owner != (life.component == a->component ? players.first : players.second) ||
                !read(life.component + 0x30, &queued, sizeof queued) || queued ||
                !read(life.component + 0x18d8, &pending, sizeof pending) || pending) return 0;
        }
        return to.component;
    }

private:
    std::mutex mu_;
    Players players_{};
    int tutorial_ = -1;
    std::int64_t at_ = 0;
};

inline Route& Native() {
    static Route route;
    return route;
}
}  // namespace CoopLocalHeartCredit
