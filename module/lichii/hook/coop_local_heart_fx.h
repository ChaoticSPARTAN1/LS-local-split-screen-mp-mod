// SPDX-License-Identifier: GPL-3.0-or-later
// The recovery pickup is awarded to its collector. If the game emits its
// Player glow on the first Link, use the recipient's equivalent ELink user.
// Never change an actor, a shared handle, a game flag or a sound emitter.
#pragma once

#include "coop_local_pickup.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string_view>

namespace CoopLocalHeartFx {

struct Players {
    std::uint64_t first = 0;
    std::uint64_t second = 0;
    bool operator==(const Players&) const = default;
    bool Ready() const { return first && second && first != second; }
};

// The pickup walker runs every other frame. A running player can reach a
// heart between scans, before the first-acquisition movie brings both players
// together. Sample live feet at the request and confirm the removed actor later.
struct Contact {
    int seat = -1;
    std::vector<std::uint64_t> hearts{};
};

class TutorialProbe {
public:
    void Observe(Players players, const std::vector<CoopLocalPickup::Thing>& things, std::int64_t now) {
        std::lock_guard lock(mutex_);
        players_ = players;
        at_ = now;
        hearts_.clear();
        if (!players.Ready()) return;
        for (const auto& thing : things)
            if (thing.address && thing.kind == CoopLocalPickup::Kind::heal && thing.name == "Obj_Heart")
                hearts_.emplace_back(thing.address, thing.pos);
    }
    void Clear() { Observe({}, {}, 0); }

    template <typename Read>
    Contact Sample(std::int64_t now, const Read& read, Players expected = {}) {
        std::lock_guard lock(mutex_);
        if (expected.Ready() && players_ != expected) return {};
        if (!at_ || now < at_ || now - at_ > 200 || hearts_.empty()) return {};
        CoopLocalPickup::V3 feet[2]{};
        if (!read(players_.first + 0x31c, feet[0].data(), sizeof feet[0]) ||
            !read(players_.second + 0x31c, feet[1].data(), sizeof feet[1])) return {};
        Contact contact;
        for (const auto& [address, pos] : hearts_) {
            for (int i = 0; i < 2; ++i) {
                if (!CoopLocalPickup::Isolated(pos, feet[i], feet[1 - i])) continue;
                if (contact.seat >= 0 && contact.seat != i) return {};
                contact.seat = i;
                contact.hearts.push_back(address);
            }
        }
        return contact;
    }

private:
    std::mutex mutex_;
    Players players_{};
    std::int64_t at_ = 0;
    std::vector<std::pair<std::uint64_t, CoopLocalPickup::V3>> hearts_;
};

inline TutorialProbe& Probe() {
    static TutorialProbe probe;
    return probe;
}

class Route {
public:
    // Calc thread. Authorize only two live players in ordinary play. The
    // game raises its event flag before bottle/spell animations start.
    void Allow(Players players, std::uint64_t base, std::string_view a, std::string_view b) {
        std::lock_guard lock(mutex_);
        const auto normal = [](std::string_view anim) { return anim == "Wait" || anim == "Move"; };
        if (!base || !normal(a) || !normal(b)) players = {};
        if (players_ != players || !players.Ready()) Reset();
        players_ = players;
        base_ = base;
    }

    // The native glow fires on the game thread before the list loses the
    // heart. Cache the sole contact, never an award or a delayed heal.
    bool Observe(Players players, const CoopLocalPickup::Thing* heart, std::int64_t now) {
        std::lock_guard lock(mutex_);
        if (!heart || !players.Ready() || players_ != players || !heart->address ||
            heart->kind != CoopLocalPickup::Kind::heal || heart->name != "Obj_Heart") {
            Reset();
            return false;
        }
        const bool fresh = heart_ != heart->address;
        if (fresh) pending_.store(true);
        heart_ = heart->address;
        at_ = now;
        pos_ = heart->pos;
        return fresh;
    }
    void Clear() { Allow({}, 0, {}, {}); }
    bool Pending() const { return pending_.load(); }

    // The first recovery tutorial is requested on a different thread. Check
    // its collector again before using the game's item-centred presentation.
    template <typename Read>
    bool TutorialForSecond(std::int64_t now, const Read& read) {
        std::lock_guard lock(mutex_);
        if (!Pending() || !at_ || now < at_ || now - at_ > 200) return false;
        CoopLocalPickup::V3 first{}, second{};
        return read(players_.first + 0x31c, first.data(), sizeof first) &&
               read(players_.second + 0x31c, second.data(), sizeof second) &&
               CoopLocalPickup::Isolated(pos_, second, first);
    }

    static bool Key(std::string_view key) { return key == "Healing_HP"; }

    // Re-read both bindings at the instant of the emission. Even when the
    // actor addresses are unchanged an XLink resource can be rebuilding.
    template <typename Read>
    std::uint64_t Recipient(std::uint64_t user, std::string_view key, std::int64_t now, const Read& read) {
        if (!user || !Pending() || !Key(key)) return 0;
        std::lock_guard lock(mutex_);
        if (!Pending() || !at_ || now < at_ || now - at_ > 120) {
            at_ = 0;
            pending_.store(false);
            return 0;
        }
        const auto ptr = [&](std::uint64_t address) {
            std::uint64_t result{};
            return read(address, &result, sizeof result) ? result : std::uint64_t{};
        };
        const auto effect = [&](std::uint64_t actor) {
            const auto parts = ptr(actor + 0x270);
            const auto xlink = parts ? ptr(parts + 0x68) : 0;
            const auto fx = xlink ? ptr(xlink + 0x70) : 0;
            std::uint32_t flags{};
            return fx && read(fx + 0x18, &flags, sizeof flags) && (flags & 0x1000u) ? fx : std::uint64_t{};
        };
        const auto first = effect(players_.first);
        const auto second = effect(players_.second);
        if (user != first && user != second) return 0;
        at_ = 0;
        pending_.store(false);
        if (!first || !second || first == second || user != first) return 0;
        std::uint64_t event{};
        const auto events = ptr(base_ + 0x4e94840);   // Game::StepAway, before any drink exceptions
        CoopLocalPickup::V3 a{}, b{};
        if (!events || !read(events + 104, &event, sizeof event) || event ||
            !read(players_.first + 0x31c, a.data(), sizeof a) ||
            !read(players_.second + 0x31c, b.data(), sizeof b) ||
            !CoopLocalPickup::Isolated(pos_, b, a)) return 0;
        const auto resource = ptr(first + 0x58);
        return resource && ptr(second + 0x58) == resource ? second : 0;
    }

private:
    std::atomic<bool> pending_{false};
    std::mutex mutex_;
    void Reset() { pending_.store(false); heart_ = 0; at_ = 0; }
    Players players_;
    std::uint64_t base_ = 0, heart_ = 0;
    CoopLocalPickup::V3 pos_{};
    std::int64_t at_ = 0;
};

inline Route& Glow() {
    static Route route;
    return route;
}

}  // namespace CoopLocalHeartFx
