// SPDX-License-Identifier: GPL-3.0-or-later
// Local split screen. Keep the pair together across doors and scripted events within a scene.
// A map load has its own entrance. Never carry a position across it.
#pragma once

#include "coop_local_spawn.h"
#include "coop_local_heart_fx.h"
#include "coop_local_item_event.h"
#include "coop_local_voidout.h"

#include <mutex>
#include <string_view>
#include <utility>

namespace CoopLocalTransition {

using CoopLocalSpawn::Vec3;
using Pair = std::array<Vec3, 2>;
using Actors = std::array<std::uint64_t, 2>;
using Animations = std::array<std::string_view, 2>;

// Native animation commands distinguish standing still from hanging still.
// A jump apex and a slow ladder climb can both pass a vertical-speed test.
inline bool Suspended(std::string_view command) {
    return command.starts_with("CliffHold") || command.starts_with("Climb") ||
           command.starts_with("Ladder") || command.starts_with("Jump") ||
           command.starts_with("Fall") || command == "HandClamber" || command == "FootClamber";
}

inline bool Enabled() {
    static const bool on = [] {
        const char* value = std::getenv("LICHII_COOP_LOCAL_TRANSITION_FOLLOW");
        return !value || std::strcmp(value, "0") != 0;
    }();
    return on;
}

enum class Mode { selective, broad };

inline Mode ConfiguredMode() {
    const char* value = std::getenv("LICHII_COOP_LOCAL_BROAD_FOLLOW");
    return value && std::strcmp(value, "1") == 0 ? Mode::broad : Mode::selective;
}

inline bool Door(std::string_view name) {
    return name.find("OpenShutter") != name.npos || name.find("OpenDoor") != name.npos ||
           name.find("DoorOpen") != name.npos || name.find("BancChange") != name.npos ||
           name.starts_with("SceneChange") || name.starts_with("Warp") || CoopLocalItemEvent::DungeonPassage(name);
}

// A fall or a fire reset has a safe destination only after the native recovery.
inline bool Recovery(std::string_view name) {
    return CoopLocalVoidOut::KindOf(name) == CoopLocalVoidOut::Kind::fall || CoopLocalVoidOut::SendBack(name) ||
           name == "ReturnFromAbyss" || name.ends_with("_ReturnFromAbyss");
}

// Positive matches only. Unknown requests and private actions keep their existing handling.
inline bool Shared(std::string_view name) {
    if (CoopLocalItemEvent::Auxiliary(name)) return false;
    if (Door(name) || Recovery(name) || CoopLocalItemEvent::Cinematic(name) || CoopLocalItemEvent::StoryTrigger(name))
        return true;
    // System demos include personal songs and bottle use. The two movement
    // sequences below perform the actual ocarina warp and arrival fade.
    if (name.starts_with("Dm_SY_"))
        return name == "Dm_SY_Ocarina_move" || name == "Dm_SY_Ocarina_move_Ed";
    if (name.find("GameOver") != name.npos || name.starts_with("Npc_") ||
        name.starts_with("Talk_") || name.starts_with("SubEvent_")) return false;
    for (const auto prefix : {"Dm_", "Demo_", "Boss_", "FlowchartEvent", "Opening", "Ending", "SceneChange", "Goto"})
        if (name.starts_with(prefix)) return true;
    if (name.ends_with("_FireWall") || name.ends_with("_FireBarrier") || name.ends_with("_WallOfFire")) return true;
    for (const auto tag : {"_Meet_", "_Gimmick_", "_StopInFront", "_Arrive", "_Cutscene", "_BossIntro", "_Enter",
                           "_OpenGate"})
        if (name.find(tag) != name.npos) return true;
    return false;
}

// Only relax recognized room puzzles and presentations. A story trigger can
// itself contain "_Gimmick_" (for example the Shadow Temple departure).
inline bool Cutaway(std::string_view name) {
    if (Door(name) || Recovery(name) || CoopLocalItemEvent::StoryTrigger(name)) return false;
    if (CoopLocalItemEvent::Cinematic(name)) return true;
    if (name.find("_Gimmick_") == name.npos) return false;
    for (const auto tag : {"Boss", "Warp", "FireWall", "FireBarrier", "WallOfFire", "ShutIn",
                           "Cutscene", "OpenGate", "Enter", "Departure"})
        if (name.find(tag) != name.npos) return false;
    return !name.starts_with("Dm_") && !name.starts_with("Demo_");
}

// Only the game's accepted request counts. Its link words can name a player directly.
// Never dereference a link word. Some area triggers name only a scenery actor.
struct Request {
    std::string name;
    CoopLocalVoidOut::Links links{};
    std::int64_t at = 0;
    std::uint64_t eye_shooter = 0;
    CoopLocalHeartFx::Contact heart{};
};

class Inbox {
public:
    void Accepted(const char* name, const CoopLocalVoidOut::Links& links, std::int64_t now,
                  CoopLocalHeartFx::Contact heart = {}) {
        if (CoopLocalItemEvent::Auxiliary(name)) return;
        std::lock_guard lock(mu_);
        // The parent and its demo can both arrive before the next local frame.
        // The demo often contains only the canonical Link; the accepted parent
        // identifies who entered the trigger.
        if (!next_.name.empty() && now >= next_.at && now - next_.at <= 1000 &&
            CoopLocalItemEvent::ChildOf(next_.name, name)) return;
        next_ = Request{name, links, now, 0, std::move(heart)};
    }
    Request Take(std::int64_t now) {
        std::lock_guard lock(mu_);
        auto r = std::exchange(next_, Request{});
        return now >= r.at && now - r.at <= 1000 ? r : Request{};
    }
private:
    std::mutex mu_;
    Request next_;
};

inline Inbox& Requests() {
    static Inbox inbox;
    return inbox;
}

inline float Distance(const Vec3& a, const Vec3& b) {
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

inline constexpr std::string_view kEyeSwitch = "InsideTheDekuTree_Gimmick_FallingLadder";

// The eye above the ladder sends an anonymous request. Match its actual
// placement against the unambiguous native seed release, never a held aim.
inline bool HitEye(const Request& req, std::string_view scene, std::uint64_t released,
                   Vec3 eye, Vec3 target, Vec3 feet) {
    if (req.name != kEyeSwitch || scene != "InsideTheDekuTree" || req.at <= 0 ||
        !released || released > static_cast<std::uint64_t>(req.at)) return false;
    constexpr Vec3 center{-35.6f, 114.3f, 10.7f};
    const auto elapsed = static_cast<std::uint64_t>(req.at) - released;
    const float range = Distance(feet, center);
    // The replay traversed 13.6 m in under 430 ms. Allow for the muzzle
    // offset and a few frames between the contact and event acceptance.
    if (!(range <= 22.f && elapsed <= 800 && elapsed + 80 >= range * 12.f &&
          elapsed <= range * 40.f + 180 && Distance(eye, feet) <= 5.f)) return false;
    const float len = Distance(eye, target);
    if (!(len > .01f)) return false;
    float along = 0;
    for (int i = 0; i < 3; ++i)
        along += (target[i] - eye[i]) * (center[i] - eye[i]) / len;
    if (!(along > 0)) return false;
    Vec3 hit{};
    for (int i = 0; i < 3; ++i)
        hit[i] = eye[i] + (target[i] - eye[i]) * along / len;
    return Distance(hit, center) <= .78f;
}

struct Move {
    Actors actors;
    int leader;
    Vec3 anchor;
    Vec3 destination;
};

// A P2 abyss request cannot use the game's shared reload. Remember where
// this particular actor was walking before the drop. Only a confirmed fall
// can hold this point through deletion and recreation of the extra actor.
class FallReturn {
public:
    void Reset() { *this = {}; }
    void Observe(Actors actors, Vec3 pos, std::string_view animation, std::int64_t ms) {
        if (pending_) return;
        if (actors != pair_) Reset();
        pair_ = actors;
        if (!actors[0] || !actors[1] || actors[0] == actors[1] || !std::isfinite(Distance(pos, pos))) {
            Reset();
            return;
        }
        const bool walking = animation == "Wait" || animation == "Move" || animation == "Brake" ||
                             animation == "LockOnWait" || animation == "LockOnMove" || animation == "ShieldGuard";
        // A running jump can briefly touch the top of a boulder or the lip of
        // a bridge. Keep the previous approach until a new surface supports
        // continuous walking long enough to supersede it.
        if (!walking || ms < last_walk_ || ms - last_walk_ > 150 || Distance(pos, previous_) > .9f ||
            std::abs(pos[1] - previous_[1]) > .12f) {
            trail_.Clear();
            walk_since_ = ms;
        }
        last_walk_ = ms;
        previous_ = pos;
        if (!walking) return;
        if (safe_ && (ms < last_ms_ || ms - last_ms_ > 6000 || Distance(pos, *safe_) > 14.f)) safe_.reset();
        trail_.Note(ms * 0.001, pos, {}, true);
        if (ms - walk_since_ < 500) return;
        if (const auto ground = trail_.LastGroundedPos(); ground && Distance(*ground, pos) < .3f) {
            safe_ = trail_.PickBehind(1, pos, {}).value_or(*ground);
            last_ms_ = ms;
        }
    }
    void Begin(CoopLocalVoidOut::Kind kind, Actors actors, Vec3 pos, std::int64_t ms) {
        if (kind != CoopLocalVoidOut::Kind::fall || pair_ != actors || !safe_ ||
            ms < last_ms_ || ms - last_ms_ > 6000 ||
            !(std::hypot(pos[0] - (*safe_)[0], pos[2] - (*safe_)[2]) <= 14.f) ||
            !(pos[1] + 0.5f < (*safe_)[1] || Distance(*safe_, pos) > .6f)) {
            Reset();
            return;
        }
        pending_ = true;
    }
    std::optional<Vec3> SpawnAt(std::uint64_t first) const {
        return pending_ && first == pair_[0] ? safe_ : std::nullopt;
    }
    std::optional<Vec3> SpawnAt() const { return SpawnAt(pair_[0]); }
    bool Settling() const { return pending_ && arriving_ != 0; }
    std::optional<Move> Arrive(Actors actors, Vec3 pos, std::string_view anim, std::int64_t ms) {
        const auto safe = SpawnAt(actors[0]);
        if (!safe || !actors[1] || actors[0] == actors[1] || !(Distance(*safe, pos) <= 1.35f) ||
            (arriving_ && (actors[1] != arriving_ || ms < arrival_ms_ || ms - arrival_ms_ > 1600))) {
            Reset();
            return {};
        }
        // Recreated actors briefly report their spawn coordinates before
        // gravity applies. Verify that this actor actually stayed on the ledge.
        if (!arriving_) {
            arriving_ = actors[1];
            arrival_ms_ = ms;
        }
        if (Suspended(anim) || std::abs(pos[1] - (*safe)[1]) > .20f) {
            settled_ms_ = 0;
            return {};
        }
        if (!settled_ms_) settled_ms_ = ms;
        if (ms - settled_ms_ < 240) return {};
        Reset();
        return Move{actors, 1, pos, *safe};
    }
private:
    CoopLocalSpawn::Trail trail_;
    Actors pair_{};
    bool pending_ = false;
    std::int64_t last_ms_ = 0;
    std::int64_t walk_since_ = 0, last_walk_ = 0;
    std::uint64_t arriving_ = 0;
    std::int64_t arrival_ms_ = 0, settled_ms_ = 0;
    Vec3 previous_{};
    std::optional<Vec3> safe_;
};

// The native game can walk either actor through the shutter, even when the other opened it.
// Check both ends of the event. Never fight a scripted walk by writing each frame.
class Follow {
public:
    explicit Follow(Mode mode = Mode::selective) : mode_(mode) {}

    void Reset() {
        actors_ = {};
        history_ = {};
        count_ = next_ = 0;
        door_ = {};
        for (auto& path : trail_) path.Clear();
        suspended_ = false;
        leader_ = -1;
        began_ = false;
        settle_ = waited_ = 0;
        exit_ = -1;
    }

    void Observe(const Actors& actors, const Pair& pos, const std::array<bool, 2>& door, double now,
                 Animations anim = {}) {
        if (actors_ != actors) Reset();
        actors_ = actors;
        history_[next_] = pos;
        next_ = (next_ + 1) % history_.size();
        count_ = std::min(history_.size(), count_ + 1);
        suspended_ = Suspended(anim[1]);
        for (int i = 0; i < 2; ++i) {
            door_[i] = door[i] ? 12 : std::max(0, door_[i] - 1);
            const bool suspended = Suspended(anim[i]);
            if (count_ > 1) {
                const auto& prev = history_[(next_ + history_.size() - 2) % history_.size()][i];
                if (Distance(prev, pos[i]) > 1.0f || (!suspended && std::abs(prev[1] - pos[i][1]) > 0.10f))
                    trail_[i].Clear();
            }
            trail_[i].Note(now, pos[i], {}, count_ > 1 && !suspended);
        }
    }

    int Begin(const Request& req, int talker, int collector = -1) {
        leader_ = -1;
        if (!count_ || !Shared(req.name) || talker > 1) return talker;
        // The native shutter can select the actor nearest the handle even when
        // the other player pressed Open. Do not delete either actor mid-script.
        const auto& last = history_[(next_ + history_.size() - 1) % history_.size()];
        close_shutter_ = req.name.find("OpenShutter") != req.name.npos && Distance(last[0], last[1]) <= 1.35f;
        cutaway_ = mode_ == Mode::selective && Cutaway(req.name);
        if (close_shutter_ || cutaway_) start_ = last;
        recovery_ = Recovery(req.name);
        tutorial_ = CoopLocalItemEvent::Cinematic(req.name);
        const bool chest = CoopLocalItemEvent::Chest(req.name);
        settle_ = waited_ = 0;
        exit_ = -1;
        const int named = CoopLocalVoidOut::AskerOf(req.links, actors_[0], {actors_[1], 0, 0});
        // Native abyss resets put P1 at the game's return point. A fire return can
        // move the triggering actor instead, so keep P2 present for her event.
        if (recovery_ && !CoopLocalVoidOut::FireReturn(req.name)) leader_ = 0;
        else if (named >= 0) leader_ = named;
        else if (req.name == kEyeSwitch && req.eye_shooter && req.eye_shooter == actors_[1]) leader_ = 1;
        else if (CoopLocalItemEvent::Shop(req.name) || req.name == "Dm_SY_GetInEvent") leader_ = talker;
        else if (tutorial_ && !chest && (collector == 0 || collector == 1)) leader_ = collector;
        else if ((!tutorial_ || chest) && (door_[0] > 0) != (door_[1] > 0)) leader_ = door_[1] > 0 ? 1 : 0;
        else {
            // Walking into an automatic trigger requires no button. Prefer an unambiguous
            // moving player there. Use the actual interact press for a manual door.
            const auto& first = history_[count_ == history_.size() ? next_ : 0];
            const float d0 = Distance(first[0], last[0]), d1 = Distance(first[1], last[1]);
            leader_ = talker;
            if (!chest && req.name.find("Open") == req.name.npos && d0 < 3.0f && d1 < 3.0f) {
                if (d0 > 0.25f && d1 < 0.10f) leader_ = 0;
                if (d1 > 0.25f && d0 < 0.10f) leader_ = 1;
            }
        }
        began_ = false;
        return leader_;
    }

    std::optional<Move> Step(const Actors& actors, const Pair& pos, bool event, Animations anim = {}) {
        if (actors != actors_) Reset();
        if (leader_ < 0) return {};
        const int leader = leader_;
        const float gap = Distance(pos[0], pos[1]);
        if (event) {
            if (began_) return {};
            began_ = true;
            if (close_shutter_ || cutaway_) return {};
            start_ = pos;
            // Keep both actors apart until the pickup resolves and the tutorial is over.
            if (tutorial_ || recovery_) return {};
            if (leader == 0 || gap <= 1.35f) return {}; // the usual P2 hide and rejoin for P1's scenes
            if (suspended_ || Suspended(anim[1])) return {};
            const auto ground = trail_[1].LastGroundedPos();
            if (!ground || Distance(*ground, pos[1]) > 1.35f || std::abs((*ground)[1] - pos[1][1]) > 0.30f)
                return {}; // never move P1 to an unverified or airborne start
            const auto dest = trail_[1].PickBehind(1, pos[1], std::nullopt).value_or(*ground);
            return Move{actors_, 1, pos[1], dest};
        }
        if (!began_ || ++waited_ > 45 || gap <= 1.35f) {
            Reset();
            return {};
        }
        if (exit_ < 0 && cutaway_) {
            // Compare each player with their own last pre-event position once,
            // before ordinary movement can look like a scripted relocation.
            // A long-standing gap alone is no reason to pull them together.
            const float d0 = Distance(pos[0], start_[0]), d1 = Distance(pos[1], start_[1]);
            if (d0 > 2.5f && d1 <= 1.35f) exit_ = 0;
            else if (d1 > 2.5f && d0 <= 1.35f) exit_ = 1;
            else if (tutorial_ && anim[leader].starts_with("CliffHold")) exit_ = leader;
            else {
                Reset();
                return {};
            }
        }
        if (exit_ < 0 && close_shutter_) {
            // Moving up to the latch does not count as a crossing. Wait for one
            // actor to reach the far side while the other stays at the entrance.
            const float d0 = Distance(pos[0], start_[0]), d1 = Distance(pos[1], start_[1]);
            if (d0 > 1.35f && d1 <= 1.35f) exit_ = 0;
            else if (d1 > 1.35f && d0 <= 1.35f) exit_ = 1;
            else return {};
        }
        // A script may move native P1 to the exit and leave its actual starter at the entrance.
        if (exit_ < 0 && recovery_) {
            // Never use a stationary trigger in the hazard as the safe return point.
            // A load or actor replacement discards both positions above.
            if (Distance(pos[leader], start_[leader]) > 1.0f) exit_ = leader;
            else if (Distance(pos[0], start_[0]) > 1.0f) exit_ = 0;
            else return {};
        }
        if (exit_ < 0)
            exit_ = !tutorial_ && leader == 1 && Distance(pos[1], start_[1]) < 1.0f &&
                    Distance(pos[0], start_[1]) > 1.35f && Distance(pos[0], start_[0]) > 1.0f ? 0 : leader;
        const auto at = pos[exit_];
        if (Suspended(anim[exit_])) {
            // A ledge grab can last indefinitely. Use a proven adjacent foothold
            // only on this side of the transition, never back inside a hazard.
            // Otherwise keep the reunion pending until the actor lands. A scene
            // change, a new event or actor replacement still cancels this work.
            settle_ = waited_ = 0;
            const auto ground = trail_[exit_].LastGroundedPos();
            if (!recovery_ && anim[exit_].starts_with("CliffHold") && ground && (*ground)[1] > at[1] + 0.2f &&
                Distance(*ground, at) <= 1.65f && Distance(at, start_[exit_]) <= 0.25f) {
                const Move move{actors, exit_, at, *ground};
                Reset();
                return move;
            }
            return {};
        }
        if (waited_ > 1 && std::abs(at[1] - last_[1]) <= 0.035f && Distance(at, last_) < 0.6f) ++settle_;
        else settle_ = 0;
        last_ = at;
        if (settle_ < 6) return {};
        const Move move{actors, exit_, at, at};
        Reset();
        return move;
    }

    bool Active() const { return leader_ >= 0; }
    bool KeepShutterPair() const { return Active() && close_shutter_; }
    bool KeepCutawayPair() const { return Active() && cutaway_; }

private:
    Mode mode_;
    Actors actors_{};
    std::array<Pair, 12> history_{};
    std::size_t next_ = 0, count_ = 0;
    std::array<int, 2> door_{};
    std::array<CoopLocalSpawn::Trail, 2> trail_;
    int leader_ = -1;
    bool began_ = false, recovery_ = false, tutorial_ = false, suspended_ = false;
    bool close_shutter_ = false, cutaway_ = false;
    int exit_ = -1, settle_ = 0, waited_ = 0;
    Vec3 last_{};
    Pair start_{};
};

}  // namespace CoopLocalTransition
