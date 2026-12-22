// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-9, coop_local_pickup.h): who picked a thing up, from the game's actor list. The frame
// hook's local step (coop_local_hud_game.h Frame, from coop_hook.cpp LocalFrameOff) calls Step each frame; it walks
// the list every kEveryFrames frames, the way the online drops do (coop_drops.cpp Glue::Walk: the same list, the same
// offsets, the same "Link this near when it left the list" rule), and tells coop_local_pickup.h's Board. Reads only.
// Credit: ChaoticSPARTAN1.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <optional>
#include <limits>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_game.h"
#include "coop_local_pickup.h"
#include "coop_local_heart_fx.h"
#include "coop_puppet.h"

namespace CoopLocalPickupGame {

// The actor list (build e0f3ccfaf50065ae; coop_drops.cpp's constants, docs/objects.md).
inline constexpr std::uint64_t kManagerLists = 0x118, kListHead = 0x670, kListCount = 0x10;
inline constexpr std::uint64_t kNodeOwner = 0x10, kActorNode = 0x538, kActorName = 0x260;
inline constexpr std::size_t kMaxWalk = 8192;
inline constexpr int kEveryFrames = 2;   // (as the drops' CoopEvery::kTwoFramesUs)

class Walker {
public:
    void Step(coop::host::GameMemory& memory, std::uint64_t p2_actor, const std::function<void(const std::string&)>& log) {
        static const CoopLocalPickup::Mode mode = CoopLocalPickup::ModeFrom();
        static const bool heal_on = CoopLocalPickup::P2HealPickupsOn();
        if (mode != CoopLocalPickup::Mode::on && !heal_on) return;   // neither UI routing nor P2 heal pickups enabled
        if (p2_actor == 0) {   // (no player 2: nothing to route; the next one starts afresh)
            if (tracker_.Tracked() != 0 || had_) CoopLocalPickup::TheBoard().Clear();
            CoopLocalPickup::TheHealQueue().Clear();
            CoopLocalHeartFx::Glow().Clear();
            CoopLocalHeartFx::Probe().Clear();
            CoopLocalPickup::Tutorial() = {};
            tracker_.Reset(), known_.clear(), had_ = false, bottle_ = {};
            return;
        }
        if (n_++ % kEveryFrames != 0) return;
        std::vector<CoopLocalPickup::Thing> things;
        std::vector<CoopLocalPickup::Link> links;
        if (!Walk(memory, p2_actor, things, links)) {
            CoopLocalHeartFx::Glow().Clear();
            CoopLocalHeartFx::Probe().Clear();
            return;
        }
        coop::host::PlayerReader p1(memory);
        const std::string scene = p1.read_scene().value_or(std::string());
        const std::int64_t now = CoopLocalPickup::NowMs();
        CoopLocalPickup::Tutorial().Observe(things, links, now);
        had_ = true;
        const auto takes = tracker_.Walk(scene, things, links, now);
        CoopLocalHeartFx::Players actors{};
        if (heal_on && links.size() == 2 && !scene.empty()) {
            for (const auto& link : links) {
                if (link.seat == 0) actors.first = link.actor;
                if (link.seat == 1 && link.actor == p2_actor) actors.second = link.actor;
            }
        }
        if (scene != last_scene_) {
            CoopLocalHeartFx::Glow().Clear();
            CoopLocalHeartFx::Probe().Clear();
            last_scene_ = scene;
        }
        CoopLocalHeartFx::Probe().Observe(actors, things, now);
        const bool isolated = takes.size() == 1 && takes[0].seat == 1 && takes[0].isolated && takes[0].actor &&
                              CoopLocalPickup::HealQuartersFor(takes[0].what) == 4;
        const auto* contact = actors.Ready() && takes.empty()
            ? CoopLocalPickup::OnlyHeart(things, links[links[0].seat == 1 ? 0 : 1].pos,
                                         links[links[0].seat == 0 ? 0 : 1].pos)
            : nullptr;
        if (CoopLocalHeartFx::Glow().Observe(actors, contact, now) && log && std::getenv("LICHII_COOP_QA_POSITIONS"))
            log("local co-op: QA sole P2 heart contact at " + std::to_string(now) + " ms");
        if (isolated && log && std::getenv("LICHII_COOP_QA_POSITIONS")) {
            log("local co-op: QA isolated heart at " + std::to_string(now) + " ms");
        }
        for (const CoopLocalPickup::Take& t : takes) {
            if (t.seat >= 0 && heal_on) {
                if (const int q = CoopLocalPickup::HealQuartersFor(t.what); q > 0) {
                    CoopLocalPickup::TheHealQueue().Add(t.seat, q, t.isolated, t.actor);
                    if (log && said_ < 80) {
                        ++said_;
                        log("local co-op: player " + std::to_string(t.seat + 1) + " took " + t.what +
                            (t.isolated ? " (isolated contact)" : " (nearest player)"));
                    }
                }
            }
            if (mode != CoopLocalPickup::Mode::on || t.kind == CoopLocalPickup::Kind::heal) continue;
            CoopLocalPickup::TheBoard().Add(t);
            if (log && said_ < 80) {
                said_++;
                char line[240];
                std::snprintf(line, sizeof line, "local co-op: pickups: player %d took %s (%s), %.1f m from their Link",
                              t.seat + 1, t.what.c_str(), CoopLocalPickup::NameOf(t.kind), static_cast<double>(t.metres));
                log(line);
            }
        }
        if (mode != CoopLocalPickup::Mode::on) return;
        // (bottles: no actor needs to go; the Link's own command says who fills or empties one)
        coop::host::PlayerReader p2(memory);
        p2.set_actor(p2_actor);
        const auto a1 = p1.read_animation();
        const auto a2 = p2.read_animation();
        const std::array<const std::string*, 2> cmd{a1 ? &a1->name : nullptr, a2 ? &a2->name : nullptr};
        for (int seat = 0; seat < 2; seat++) {
            const bool on = cmd[seat] != nullptr && CoopLocalPickup::BottleCommand(*cmd[seat]);
            if (on) CoopLocalPickup::TheBoard().Add({seat, CoopLocalPickup::Kind::bottle, now, 0.0f, *cmd[seat]});
            if (on && !bottle_[seat] && log && said_ < 80) {
                said_++;
                log("local co-op: pickups: player " + std::to_string(seat + 1) + "'s Link plays " + *cmd[seat] +
                    " (a bottle): the count rows follow to their half");
            }
            bottle_[seat] = on;
        }
    }

private:
    std::string last_scene_;
    template <typename T>
    static std::optional<T> Get(coop::host::GameMemory& memory, std::uint64_t address) {
        if (address < 0x1000) return std::nullopt;
        T v{};
        if (!memory.read(address, std::span<std::uint8_t>(reinterpret_cast<std::uint8_t*>(&v), sizeof v))) return std::nullopt;
        return v;
    }
    // The actor's name; `name_ptr` (if given): the kActorName field it was read through (0 when unreadable).
    static std::string Name(coop::host::GameMemory& memory, std::uint64_t actor, std::uint64_t* name_ptr = nullptr) {
        const auto p = Get<std::uint64_t>(memory, actor + kActorName);
        if (name_ptr != nullptr) *name_ptr = p.value_or(0);
        std::array<char, 64> buf{};
        if (!p || !memory.read(*p, std::span<std::uint8_t>(reinterpret_cast<std::uint8_t*>(buf.data()), buf.size() - 1)))
            return "?";
        return std::string(buf.data(), strnlen(buf.data(), buf.size()));
    }
    static CoopLocalPickup::V3 Place(coop::host::GameMemory& memory, std::uint64_t actor) {
        CoopLocalPickup::V3 at{};
        for (std::size_t i = 0; i < 3; i++)
            at[i] = Get<float>(memory, actor + CoopPuppet::addr::kActorPosition + 4 * i)
                        .value_or(std::numeric_limits<float>::quiet_NaN());
        return at;
    }

    enum class What : std::uint8_t { other, pickup, player };
    struct Entry {
        What what = What::other;
        CoopLocalPickup::Kind kind = CoopLocalPickup::Kind::none;
        std::string name;
        std::uint64_t name_ptr = 0;   // (its kActorName field when its name was read: review 1, S3)
    };

    // The pickups on the list and every Link (player 1's: any Player that is not an extra player's). False when the
    // list changed under us (nothing is counted from such a walk).
    bool Walk(coop::host::GameMemory& memory, std::uint64_t p2_actor, std::vector<CoopLocalPickup::Thing>& things,
              std::vector<CoopLocalPickup::Link>& links) {
        const auto manager = Get<std::uint64_t>(memory, memory.main_base() + CoopPuppet::addr::kActorManagerPtr);
        const auto lists = manager && *manager != 0 ? Get<std::uint64_t>(memory, *manager + kManagerLists) : std::nullopt;
        if (!lists || *lists == 0) return false;
        const std::uint64_t head = *lists + kListHead;
        const auto count = Get<std::uint32_t>(memory, head + kListCount);
        if (!count) return false;
        std::unordered_map<std::uint64_t, int> seat_of{{p2_actor, 1}};
        for (const CoopLocalGame::SeatNow& s : CoopLocalGame::Seats())
            if (s.actor != 0) seat_of[s.actor] = s.player;
        std::unordered_map<std::uint64_t, Entry> known;
        std::size_t walked = 0;
        auto node = Get<std::uint64_t>(memory, head);
        while (node && *node != 0 && *node != head && walked < kMaxWalk) {
            walked++;
            const auto owner = Get<std::uint64_t>(memory, *node + kNodeOwner);
            if (owner && *owner + kActorNode == *node) {
                const std::uint64_t a = *owner;
                Entry e;
                bool cached = false;
                if (const auto it = known_.find(a); it != known_.end()) {
                    e = it->second;
                    // (a pickup's or a Player's address taken by another actor: its name says so; another actor's
                    // address taken by a pickup: its name pointer says so, or the name read every kRecheckWalks walks)
                    cached = e.what == What::other
                                 ? CoopLocalPickup::OtherStillHolds(a, walks_, e.name_ptr, Get<std::uint64_t>(memory, a + kActorName))
                                 : Name(memory, a) == e.name;
                }
                if (!cached) {
                    e = {};
                    e.name = Name(memory, a, &e.name_ptr);
                    if (e.name == "Player_Child" || e.name == "Player_Adult") {
                        e.what = What::player;
                    } else if ((e.kind = CoopLocalPickup::KindOf(e.name)) != CoopLocalPickup::Kind::none) {
                        e.what = What::pickup;
                    } else {
                        e.name.clear();
                    }
                }
                if (e.what == What::pickup) {
                    things.push_back({a, e.kind, Place(memory, a), e.name});
                } else if (e.what == What::player) {
                    const auto s = seat_of.find(a);
                    links.push_back({s != seat_of.end() ? s->second : 0, Place(memory, a), a});
                }
                known.emplace(a, std::move(e));
            }
            node = Get<std::uint64_t>(memory, *node);
        }
        walks_++;
        if (!node || walked != *count) return false;
        known_ = std::move(known);
        return true;
    }

    CoopLocalPickup::Tracker tracker_;
    std::unordered_map<std::uint64_t, Entry> known_;
    std::array<bool, 2> bottle_{};
    bool had_ = false;
    unsigned n_ = 0;
    unsigned walks_ = 0;   // (walks started: staggers the name cache's re-reads)
    int said_ = 0;
};

inline void Step(coop::host::GameMemory& memory, std::uint64_t p2_actor, const std::function<void(const std::string&)>& log = {}) {
    static Walker w;
    w.Step(memory, p2_actor, log);
}

}  // namespace CoopLocalPickupGame
