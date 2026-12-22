// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op (split screen): Saria's own fairy. Credit: ChaoticSPARTAN1.
//
// Online, every other player's puppet has a fairy (coop_fairy.h): the fairies' planner plans from the session's
// remote players. A local extra player is not one of those, so in split screen player 2's Saria had no fairy at all
// (only player 1's own Navi, who follows player 1). Here the Saria seats' puppet targets of this frame
// (coop_local_saria.h, numbers CoopLocalSaria::NumberFor(k)) are handed to the fairies' follower as well, so each
// local Saria gets a fairy by her shoulder: made, shown, parked and deleted with her puppet, as a remote player's.
//
// Off unless LICHII_COOP_LOCAL_FAIRY=1 (Switches). With it off nothing here runs and CoopFairy::Publish is not
// called on a frame with no session, exactly as before.
//
// Plain logic only (no game, no emulator): tests/lichii/local_fairy_test.cpp.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "coop_puppet.h"

namespace CoopLocalFairy {

struct Switches {
    // LICHII_COOP_LOCAL_FAIRY: "1" on; unset, "" or "0" off.
    bool on = false;
    // LICHII_COOP_LOCAL_FAIRY_ACTOR: the actor of a local Saria's fairy. "" (the default): the fairies' own actor
    // (CoopFairy::Settings::actor, Dm_Npc_Navi: proven online). "CoopFairy_Saria": the puppet pack's fairy in the
    // Kokiri fairies' colour (in the pack since saria.py's add_fairy; not seen in a game yet).
    std::string actor;

    static Switches Parse(std::string_view on_text, std::string_view actor_text) {
        Switches s;
        s.on = !on_text.empty() && on_text != "0";
        s.actor = std::string(actor_text);
        return s;
    }
};

// The Director numbers of the local Saria seats' puppets: `count` numbers from `first`
// (CoopLocalSaria::NumberFor(1), CoopLocalInput::kMostExtra). None: count 0.
struct Numbers {
    std::uint8_t first = 0;
    std::uint8_t count = 0;
    constexpr bool Has(std::uint8_t n) const {
        return count != 0 && n >= first && static_cast<unsigned>(n) < static_cast<unsigned>(first) + count;
    }
};

// What the fairies' follower reads of a puppet target by age, never by the puppet's actor name: her actor is
// CoopSaria_Child while a setting keeps the child actor for an adult (PlannerSettings::saria_adult), and the
// follower scales the shoulder offset for a name with "_Adult" in it (CoopFairy::Follower::Goal).
inline constexpr std::string_view kChildMark = "LocalSaria_Child";
inline constexpr std::string_view kAdultMark = "LocalSaria_Adult";

// The local Saria targets of the puppets' input of this frame, cut down to what a fairy follows: the number, where
// she is and how she is turned, shown or not (and why), and her age as kChildMark / kAdultMark. Nothing else of the
// puppet goes to the fairies' Director (no gear, no sounds, no source Player, no close-up form).
inline std::vector<CoopPuppet::Target> Pick(const CoopPuppet::Input& puppets, Numbers numbers) {
    std::vector<CoopPuppet::Target> out;
    if (puppets.main_base == 0) return out;
    for (const CoopPuppet::Target& p : puppets.targets) {
        if (!numbers.Has(p.number)) continue;
        if (p.form != CoopPuppet::Target::Form::director) continue;   // (a pause close-up copy is no one to follow)
        CoopPuppet::Target t;
        t.number = p.number;
        t.actor = std::string(p.child ? kChildMark : kAdultMark);
        t.position = p.position;
        t.rotation = p.rotation;
        t.show = p.show;
        t.why = p.why;
        t.child = p.child;
        out.push_back(std::move(t));
    }
    return out;
}

// Into the fairies' planner's input (the remote players' puppets, as CoopFairy::Publish planned them): the picked
// local ones, unless that input has no game (main_base 0) or already holds a target of the same number. Returns
// how many were added.
inline int Add(CoopPuppet::Input& into, const std::vector<CoopPuppet::Target>& picked) {
    if (into.main_base == 0) return 0;
    int added = 0;
    for (const CoopPuppet::Target& t : picked) {
        bool there = false;
        for (const CoopPuppet::Target& have : into.targets) there = there || have.number == t.number;
        if (there) continue;
        into.targets.push_back(t);
        ++added;
    }
    return added;
}

// After the follower: a local Saria's fairy takes `actor` (Switches::actor); "" leaves the follower's own. The
// remote players' fairies are never touched. Returns how many were given it.
inline int Dress(CoopPuppet::Input& fairies, Numbers numbers, std::string_view actor) {
    if (actor.empty()) return 0;
    int dressed = 0;
    for (CoopPuppet::Target& f : fairies.targets) {
        if (!numbers.Has(f.number)) continue;
        f.actor = std::string(actor);
        ++dressed;
    }
    return dressed;
}

// One log line when the count of local fairies shown changes; "" while it is the same.
class Said {
public:
    std::string Line(const CoopPuppet::Input& fairies, Numbers numbers) {
        int all = 0, shown = 0;
        std::string actor;
        for (const CoopPuppet::Target& f : fairies.targets) {
            if (!numbers.Has(f.number)) continue;
            ++all;
            if (f.show != CoopPuppet::Show::hide) ++shown;
            actor = f.actor;
        }
        if (all == all_ && shown == shown_) return {};
        all_ = all;
        shown_ = shown;
        if (all == 0) return "local co-op: fairy: no local Saria in play, her fairy goes";
        return "local co-op: fairy: " + std::to_string(all) + " local Saria fairy target(s), " + std::to_string(shown) +
               " shown (actor " + actor + ", LICHII_COOP_LOCAL_FAIRY=0 turns it off)";
    }

private:
    int all_ = 0;
    int shown_ = 0;
};

// From CoopPuppet::Publish to CoopFairy::Publish of the same frame (both the present thread; the lock is for a
// reader elsewhere). Offer replaces what was there, so a frame with no local Saria leaves it empty.
class Shelf {
public:
    void Offer(std::vector<CoopPuppet::Target> picked) {
        std::lock_guard lock(mutex_);
        picked_ = std::move(picked);
    }
    std::vector<CoopPuppet::Target> Take() const {
        std::lock_guard lock(mutex_);
        return picked_;
    }

private:
    mutable std::mutex mutex_;
    std::vector<CoopPuppet::Target> picked_;
};

// The switches of this run (the environment, read once) and the one shelf. Any thread.
inline const Switches& TheSwitches() {
    static const Switches s = [] {
        const char* on = std::getenv("LICHII_COOP_LOCAL_FAIRY");
        const char* actor = std::getenv("LICHII_COOP_LOCAL_FAIRY_ACTOR");
        return Switches::Parse(on != nullptr ? on : "", actor != nullptr ? actor : "");
    }();
    return s;
}
inline Shelf& TheShelf() {
    static Shelf shelf;
    return shelf;
}

}  // namespace CoopLocalFairy
