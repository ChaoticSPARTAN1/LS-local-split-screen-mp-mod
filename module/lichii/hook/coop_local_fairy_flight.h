// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op (split screen): how a local Saria's own fairy flies. Credit: ChaoticSPARTAN1.
//
// coop_local_fairy.h gives player 2's Saria a fairy held by her shoulder (the online follower). Here that fairy
// behaves as a partner fairy does, for her owner only:
//   - Rest: while her owner stands, she circles slowly at head height.
//   - Lead: while her owner moves, she flies a little ahead of her, the way she is going, at head height. How far
//     ahead grows with how long her owner has kept moving, so in the stop and go at an edge she stays by her.
//   - Wait: while her owner is in the air or climbing (her feet go up or down fast: a jump, a fall off a ledge, a
//     ladder) she does not lead: she keeps a small circle over her owner's head and comes down or up with her, and
//     leads again a moment after her owner is on her feet. There is NO floor read (the module cannot cast the game's
//     rays, coop_local_split.h), so she cannot know an edge before her owner is over it: while her owner RUNS at an
//     edge she is still up to `lead` ahead, at her owner's head height, for the steps before her owner stops or drops.
//   - Target: while her OWNER holds the Z-target button and something to target is in front of her, she flies to it
//     and circles over it; when the button is let go, or the thing is gone or too far, she flies back.
// Player 1's Navi is the game's own Npc_Navi and is not touched or read here; nothing here looks at player 1's pad.
//
// Her target is chosen HERE, from her owner's own pad and place, never from the game's lock-on: the game keeps ONE
// lock-on for the whole scene (its cursor is one global, [[main+0x4e24b28]+0xbf4], read by the node
// QueryAttentionSystemLockOnCursorInfo at main+0x29b85d0; Navi's own nodes ask the same scene-wide service for "the
// player" and the lock-on, main+0x2a6eef0 and main+0x2a29770), so the game's lock-on cannot say whose it is.
//
// She has no talk and no hints: her actor is a plain stand-in with no AI (coop_fairy.h). Navi's stay player 1's.
//
// Switches, read once, all only with LICHII_COOP_LOCAL_FAIRY=1 (coop_local_fairy.h):
//   LICHII_COOP_LOCAL_FAIRY_FLIGHT   unset or "navi": rest and lead as above; "0" or "shoulder": held by her shoulder
//                                    as before (the online follower alone).
//   LICHII_COOP_LOCAL_FAIRY_TARGET   unset or "1": the target flight; "0": she never leaves her owner.
//   LICHII_COOP_LOCAL_FAIRY_PROBE    "1": a log line when the game's own lock-on cursor comes, goes or moves, with
//                                    player 2's Z button (reads only; to see in a round whose lock-on the game's is).
// (fix round 2, coop_local_fairy_sense.h)
//   LICHII_COOP_LOCAL_FAIRY_PICK     unset: her target is taken as the game takes one as far as that can be read
//                                    here: in front of her, not more than a storey above or below her feet, the
//                                    nearest by distance, angle and height; of those, what is in her own picture
//                                    first, and when nothing of them is in her picture (she faces her camera, or
//                                    stands side-on to it) the best by her facing alone, as the game's own Z looks
//                                    from the player (review 2, B3). It is let go when it leaves that.
//                                    "old": the nearest by name in a 60 degree cone, as before.
//                                    "facing": the rules but for her own picture (should the round show that the
//                                    angle of view taken for her picture is wrong).
//                                    "picture": only what is in her own picture, nothing else (fix round 2 as it
//                                    was first written: her Z takes nothing while she faces her camera).
//   LICHII_COOP_LOCAL_FAIRY_SENSE    unset: her owner's own animation command and camera are used (swimming: a
//                                    small circle higher over her; hanging, climbing, jumping: wait; at rest never
//                                    between her owner's camera and face; always in her owner's picture). "0": off.
//   LICHII_COOP_LOCAL_FAIRY_FLOOR    unset: she leads only over floor a local player has stood on and that is
//                                    level with her owner's feet (the floor memory). "0": she leads as before.
//   LICHII_COOP_LOCAL_FAIRY_SWIM_LIFT  metres over her owner's head while she swims (0 to 3; 0.45).
// (fix round 3, after rounds fx1 / fx2r)
//   LICHII_COOP_LOCAL_FAIRY_HOLD     unset: a look at the actors keeps the 64 NEAREST things and her held target
//                                    (not the first 64 in the actor list's order), a held target missing from up
//                                    to 3 lists in a row is kept, and one within the near circle is not let go for
//                                    being out of her picture (her camera has not come round). "old": as round 2.
//   LICHII_COOP_LOCAL_FAIRY_REPICK   unset: a press that took nothing picks again from each of its first 3 lists.
//                                    "0": one pick from the first list, as round 2.
//   LICHII_COOP_LOCAL_FAIRY_PROBE_P1 (with the probe) unset: the game's cursor is read at both places its node reads,
//                                    the words said at each press of player 1's Z, and the thing in front of player 1
//                                    (the same rules, his place and facing) given to the Navi watch, so that Navi
//                                    going to player 1's target is shown positively. "0": as round 2. Reads only.
//
// Plain logic only (no game, no emulator): tests/lichii/local_fairy_flight_test.cpp. The game side (her owner's pad,
// the actors around her) is in coop_fairy.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "coop_local_fairy.h"
#include "coop_local_fairy_drawn.h"   // (rc2r1-aimfairy: by her shoulder while her owner aims)
#include "coop_local_fairy_sense.h"
#include "coop_puppet.h"

namespace CoopLocalFairyFlight {

using Vec3 = CoopPuppet::Vec3;
using Mat3 = CoopPuppet::Mat3;

struct Switches {
    bool navi = true;     // LICHII_COOP_LOCAL_FAIRY_FLIGHT
    bool target = true;   // LICHII_COOP_LOCAL_FAIRY_TARGET
    bool probe = false;   // LICHII_COOP_LOCAL_FAIRY_PROBE
    bool pick = true;     // LICHII_COOP_LOCAL_FAIRY_PICK ("old": off)
    bool pick_view = true;   // ("facing" or "old": her own picture is not asked)
    bool pick_strict = false;   // ("picture": nothing outside her own picture is ever taken)
    bool sense = true;    // LICHII_COOP_LOCAL_FAIRY_SENSE ("0": off)
    bool floor = true;    // LICHII_COOP_LOCAL_FAIRY_FLOOR ("0": off)
    // (fix round 3, after rounds fx1 / fx2r)
    bool hold = true;     // LICHII_COOP_LOCAL_FAIRY_HOLD ("old": the lock as in fix round 2)
    bool repick = true;   // LICHII_COOP_LOCAL_FAIRY_REPICK ("0": one pick per press, from the first list only)
    bool probe_p1 = true; // LICHII_COOP_LOCAL_FAIRY_PROBE_P1 ("0": the probe reads player 1 as in fix round 2)

    // (fix round 3) The three switches of round 3, on a parsed set.
    Switches& Parse3(std::string_view hold_v, std::string_view repick_v, std::string_view probe_p1_v) {
        hold = hold_v != "old" && hold_v != "0";
        repick = repick_v != "0";
        probe_p1 = probe && probe_p1_v != "0";
        return *this;
    }

    static Switches Parse(std::string_view flight, std::string_view target, std::string_view probe,
                          std::string_view pick = {}, std::string_view sense = {}, std::string_view floor = {}) {
        Switches s;
        s.navi = !(flight == "0" || flight == "shoulder");
        s.target = target != "0";
        s.probe = !probe.empty() && probe != "0";
        s.pick = !(pick == "old" || pick == "0");
        s.pick_view = s.pick && pick != "facing";
        s.pick_strict = s.pick && pick == "picture";
        s.sense = sense != "0";
        s.floor = floor != "0";
        return s;
    }
    // Whether anything here changes where she is.
    constexpr bool Any() const { return navi || target; }
};

inline const Switches& TheSwitches() {
    static const Switches s = [] {
        const auto env = [](const char* name) {
            const char* v = std::getenv(name);
            return std::string(v != nullptr ? v : "");
        };
        Switches s = Switches::Parse(env("LICHII_COOP_LOCAL_FAIRY_FLIGHT"), env("LICHII_COOP_LOCAL_FAIRY_TARGET"),
                                     env("LICHII_COOP_LOCAL_FAIRY_PROBE"), env("LICHII_COOP_LOCAL_FAIRY_PICK"),
                                     env("LICHII_COOP_LOCAL_FAIRY_SENSE"), env("LICHII_COOP_LOCAL_FAIRY_FLOOR"));
        return s.Parse3(env("LICHII_COOP_LOCAL_FAIRY_HOLD"), env("LICHII_COOP_LOCAL_FAIRY_REPICK"),
                        env("LICHII_COOP_LOCAL_FAIRY_PROBE_P1"));
    }();
    return s;
}

// The Z-target button on a pad as hos_coop_pad_read gives it: ZL, as CoopLocalCam2::kButtonZl (player 2's camera
// recentres on the same bit).
inline constexpr std::uint64_t kButtonZ = 1ull << 8;

// --- What she may fly to ------------------------------------------------------------------------------------------

enum class Kind : std::uint8_t { none, enemy, person, sign };

constexpr bool StartsWith(std::string_view s, std::string_view head) {
    return s.size() >= head.size() && s.substr(0, head.size()) == head;
}
constexpr bool Contains(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }

// By the actor's name (the game's own actor names, Pack/Actor): enemies, people and signs. Our own list of what a
// player targets; the game's own rule (its attention data) is not read.
constexpr Kind KindOf(std::string_view name) {
    if (StartsWith(name, "Enemy_")) {
        return Contains(name, "_Dictionary") ? Kind::none : Kind::enemy;   // (the museum's display copies)
    }
    if (StartsWith(name, "Npc_")) {
        for (const std::string_view own : {"Npc_Navi", "Npc_Equipment", "Npc_Invisible", "Npc_Fairy", "Npc_EventStarter",
                                           "Npc_Narrator"}) {
            if (StartsWith(name, own)) return Kind::none;   // (each player's own helpers, and the Kokiri's fairies)
        }
        return Kind::person;
    }
    if (StartsWith(name, "Land_") || StartsWith(name, "Obj_")) {
        for (const std::string_view sign : {"Signboard", "SignBoard", "SignStone", "ShopSign", "DoorSign", "FishSign"}) {
            if (Contains(name, sign)) return Kind::sign;
        }
    }
    if (Contains(name, "GossipStone") && !Contains(name, "Generator")) return Kind::sign;
    return Kind::none;
}

constexpr const char* KindText(Kind k) {
    return k == Kind::enemy ? "enemy" : k == Kind::person ? "person" : k == Kind::sign ? "sign" : "none";
}

struct Candidate {
    std::uint64_t id = 0;   // the actor
    Vec3 at{};              // its place (its feet)
    Kind kind = Kind::none;
    std::string name;
};

// What the calc thread saw for one local player: the Z button now, and (while it is held) the things around her.
// `serial` goes up with every look at the actors, so the lock knows a list is newer than the press.
// `presses` goes up each time Z goes down, so a let-go and a new press between two frames of the present thread
// still count as a new press.
struct Scan {
    bool z = false;
    std::uint32_t serial = 0;
    std::vector<Candidate> seen;
    std::uint32_t presses = 0;
    bool exact = false;   // true: seen[0] is the exact locked target from CoopLocalAttention (skip legacy re-filtering)
};

// When the calc thread looks at the actors: at once when Z goes down, then every `period_ms` while it is held.
class ScanClock {
public:
    explicit ScanClock(std::uint64_t period_ms = 150) : period_ms_(period_ms) {}
    bool Due(bool z, std::uint64_t now_ms) {
        if (z && !z_was_) ++presses_;
        const bool due = z && (!z_was_ || now_ms - std::min(now_ms, last_ms_) >= period_ms_);
        z_was_ = z;
        if (due) last_ms_ = now_ms;
        return due;
    }
    // Times Z went down so far (Scan::presses).
    std::uint32_t presses() const { return presses_; }

private:
    std::uint64_t period_ms_;
    std::uint64_t last_ms_ = 0;
    std::uint32_t presses_ = 0;
    bool z_was_ = false;
};

// What a look that is due has to walk the game's actors for (the calc thread). A press picks once, from one of its
// first looks; after those only her held target is looked for (where it is now, whether it is still there), and
// with no target nothing is: so a held Z costs at most kFull whole walks, not one every period.
class LookPlan {
public:
    enum class What : std::uint8_t { all, one, none };
    struct Out {
        What what = What::all;
        std::uint64_t id = 0;
    };
    static constexpr int kFull = 3;
    // `presses`: ScanClock::presses now; `held`: her target as the present thread last said it (0: none).
    Out Next(std::uint32_t presses, std::uint64_t held) {
        if (presses != presses_) {
            presses_ = presses;
            looks_ = 0;
        }
        if (looks_ < kFull) {
            ++looks_;
            return Out{What::all, 0};
        }
        return held != 0 ? Out{What::one, held} : Out{What::none, 0};
    }

private:
    std::uint32_t presses_ = 0;
    int looks_ = 0;
};

// How long the looks take (the probe's line): a line every `every` looks, "" else.
class LookTimes {
public:
    explicit LookTimes(int every = 20) : every_(every) {}
    std::string Add(std::uint64_t micros, bool whole) {
        ++n_;
        whole_ += whole ? 1 : 0;
        sum_ += micros;
        worst_ = std::max(worst_, micros);
        if (n_ < every_) return {};
        char buf[160];
        std::snprintf(buf, sizeof(buf),
                      "local co-op: fairy probe: %d looks at the actors (%d whole walks): mean %llu us, worst %llu us", n_,
                      whole_, static_cast<unsigned long long>(sum_ / static_cast<std::uint64_t>(n_)),
                      static_cast<unsigned long long>(worst_));
        n_ = whole_ = 0;
        sum_ = worst_ = 0;
        return buf;
    }

private:
    int every_;
    int n_ = 0, whole_ = 0;
    std::uint64_t sum_ = 0, worst_ = 0;
};

// From the calc thread (the fairies' Director's turn) to the present thread (CoopFairy::Publish). Any thread.
class ScanShelf {
public:
    void Offer(int player, Scan scan) {
        std::lock_guard lock(mutex_);
        scans_[player] = std::move(scan);
    }
    Scan Take(int player) const {
        std::lock_guard lock(mutex_);
        const auto it = scans_.find(player);
        return it != scans_.end() ? it->second : Scan{};
    }
    void Clear() {
        std::lock_guard lock(mutex_);
        scans_.clear();
    }

private:
    mutable std::mutex mutex_;
    std::map<int, Scan> scans_;
};
inline ScanShelf& TheScans() {
    static ScanShelf shelf;
    return shelf;
}

inline float Distance(const Vec3& a, const Vec3& b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}
// The way an actor faces, from its rotation rows (its own z axis; coop_fairy.cpp's Goal turns offsets the same way).
inline Vec3 Forward(const Mat3& rows) { return Vec3{rows[2], rows[5], rows[8]}; }

struct LockSettings {
    float range = 12.0f;      // units (about metres): how far a new target may be
    float keep = 16.0f;       // a held target farther than this is let go
    float near = 2.5f;        // within this, any direction will do
    float cone_cos = 0.5f;    // else within 60 degrees of the way she faces
    float turn_cost = 1.5f;   // a target to the side counts as up to this much farther (x its distance)
    float skip = 6.0f;        // a held target this far from where it was one look ago is another thing at its address
    // (fix round 2) The rules of LICHII_COOP_LOCAL_FAIRY_PICK (`rules` false: none of them, as before).
    bool rules = true;
    float up = 2.2f;          // a new target's feet at most this far above her feet (a thing on a roof is not hers)
    float down = 3.0f;        // or this far below
    float height_cost = 1.0f; // a target above or below counts as this much farther per unit
    float slack = 1.5f;       // a HELD target may be up x slack above, down x slack below, before it is let go
    int unseen_looks = 12;    // a held target out of her picture for this many looks in a row is let go (about 2 s)
    float middle = 0.8f;      // the point of a thing that must be in her picture: this far above its feet
    // (review 2, B3) When nothing that passes the rules is in her picture: the best by her facing alone (false: none).
    bool fallback = true;
    // (fix round 3, LICHII_COOP_LOCAL_FAIRY_HOLD; the defaults here are fix round 2's, the Pilot sets round 3's)
    int miss_looks = 0;       // a held target missing from this many lists in a row is let go (0: from one list)
    bool near_kept = false;   // a held target within `near` of her is never let go for being out of her picture
    // (fix round 3, LICHII_COOP_LOCAL_FAIRY_REPICK) A press with nothing taken picks again from each new list, up to
    // this many lists after the press (1: from the first list only, as before).
    int pick_looks = 1;
};

// (fix round 3) Round fx2r, the Market: player 2's lock on a soldier 2.1 m from her let go after 17 and 6 frames and a
// third press took nothing. A look at the actors stopped at 64 things in the actor list's ORDER (the Market has
// 372 actors and many people), so a target near her could be left out of a list once the list's order changed, and a
// target missing from ONE list was let go [inferred: the probe's new line says how many things a look found]. Now a
// look walks the whole list and keeps the `most` NEAREST to her, and always her held target (`held`, 0: none).
// Returns how many there were before (for the probe's line).
inline std::size_t KeepNearest(std::vector<Candidate>& seen, const Vec3& at, std::size_t most, std::uint64_t held = 0) {
    const std::size_t found = seen.size();
    if (seen.size() <= most) return found;
    std::optional<Candidate> kept;
    if (held != 0) {
        const auto it = std::find_if(seen.begin(), seen.end(), [&](const Candidate& c) { return c.id == held; });
        if (it != seen.end()) kept = *it;
    }
    const auto nearer = [&](const Candidate& a, const Candidate& b) {
        const float da = Distance(a.at, at), db = Distance(b.at, at);
        // (a NaN place goes last)
        if (!(da == da)) return false;
        if (!(db == db)) return true;
        return da < db;
    };
    std::nth_element(seen.begin(), seen.begin() + static_cast<std::ptrdiff_t>(most - 1), seen.end(), nearer);
    seen.resize(most);
    if (kept && std::none_of(seen.begin(), seen.end(), [&](const Candidate& c) { return c.id == kept->id; })) {
        seen.back() = *kept;
    }
    return found;
}

// Whether a point of the world is in her owner's own picture (coop_local_fairy_sense.h View); empty: not known, and
// then nothing is asked of it.
using InView = std::function<bool(const Vec3&)>;
inline Vec3 MiddleOf(const Candidate& c, const LockSettings& s) { return Vec3{c.at[0], c.at[1] + s.middle, c.at[2]}; }

// The best new target for an owner at `at` facing `forward`: the nearest in front, a little bias to straight ahead.
// Null: none.
// (fix round 2, `s.rules`) As the game's own lock-on as far as it can be read here: not a thing a storey above or
// below her (the Kokiri on the shop's roof, round ff1), and height counts against a thing as distance and angle do.
// What is in her own picture (`in_view`, when her camera is known) is taken before anything that is not.
// (review 2, B3) When nothing that passes those rules is in her picture, the best by her facing alone is taken
// (`s.fallback`; `*by_facing` then says so): her camera does not swing behind her until she HAS a target, so with
// her camera in front of her or side-on the thing she faces is never in her picture at the press. The height rule
// holds for it all the same. A wall between her and a thing on her own level is NOT seen here (the module cannot
// cast the game's rays).
inline const Candidate* Best(const std::vector<Candidate>& seen, const Vec3& at, const Vec3& forward,
                             const LockSettings& s = {}, const InView& in_view = {}, bool* by_facing = nullptr,
                             const CoopLocalFairySense::View* view = nullptr) {
    const float flen = std::sqrt(forward[0] * forward[0] + forward[2] * forward[2]);
    const auto pick_screen = [&]() -> const Candidate* {
        if (view == nullptr) return nullptr;
        const double cam_fx = view->target[0] - view->eye[0];
        const double cam_fz = view->target[2] - view->eye[2];
        const double cam_flen = std::hypot(cam_fx, cam_fz);
        const double asp = (std::isfinite(view->aspect) && view->aspect > 0.0) ? view->aspect : 1.0;
        const double sx = asp > 1.0 ? std::min(asp, 2.5) : 1.0;
        const double sy = asp < 1.0 ? std::min(1.0 / asp, 2.5) : 1.0;
        const Candidate* best = nullptr;
        float best_score = 0.0f;
        for (const Candidate& c : seen) {
            if (c.kind == Kind::none) continue;
            const float d = Distance(c.at, at);
            if (!(d <= s.range)) continue;   // (also drops a NaN place)
            const float dy = c.at[1] - at[1];
            if (dy > s.up || dy < -s.down) continue;
            const Vec3 mid = MiddleOf(c, s);
            double depth = 0.0;
            const auto proj = view->At(mid, &depth);
            if (!proj || !(depth >= 0.3)) continue;
            const double u = (*proj)[0], v = (*proj)[1];
            if (u < -0.1 || u > 1.1 || v < -0.1 || v > 1.1) continue;
            // Aim from the center (0.5, 0.5) of player 2's screen in isotropic pixel-space units, with a gentle
            // distance tie-breaker and a penalty for targets sitting behind Saria near the camera lens.
            const double du = (u - 0.5) * sx;
            const double dv = (v - 0.5) * sy;
            const float center = static_cast<float>(std::hypot(du, dv));
            float behind_pen = 0.0f;
            if (cam_flen > 1.0e-3) {
                const double along = ((c.at[0] - at[0]) * cam_fx + (c.at[2] - at[2]) * cam_fz) / cam_flen;
                if (along < -0.35) behind_pen = 0.35f;
            }
            const float score = center + 0.012f * d + 0.015f * std::fabs(dy) + behind_pen;
            if (best == nullptr || score < best_score) {
                best = &c;
                best_score = score;
            }
        }
        return best;
    };
    const auto pick = [&](bool ask_view) {
        const Candidate* best = nullptr;
        float best_score = 0.0f;
        for (const Candidate& c : seen) {
            if (c.kind == Kind::none) continue;
            const float d = Distance(c.at, at);
            if (!(d <= s.range)) continue;   // (also drops a NaN place)
            const float dx = c.at[0] - at[0], dz = c.at[2] - at[2];
            const float flat = std::sqrt(dx * dx + dz * dz);
            float cosine = 1.0f;
            if (flat > 1.0e-3f && flen > 1.0e-3f) cosine = (dx * forward[0] + dz * forward[2]) / (flat * flen);
            if (d > s.near && cosine < s.cone_cos) continue;
            const float dy = c.at[1] - at[1];
            if (s.rules && (dy > s.up || dy < -s.down)) continue;
            if (ask_view && d > s.near && !in_view(MiddleOf(c, s))) continue;
            const float score =
                d * (1.0f + s.turn_cost * (1.0f - cosine) * 0.5f) + (s.rules ? s.height_cost * std::fabs(dy) : 0.0f);
            if (best == nullptr || score < best_score) {
                best = &c;
                best_score = score;
            }
        }
        return best;
    };
    if (by_facing != nullptr) *by_facing = false;
    if (s.rules && view != nullptr) {
        if (const Candidate* best = pick_screen()) return best;
        if (s.fallback) {
            const Candidate* best = pick(false);
            if (best != nullptr && by_facing != nullptr) *by_facing = true;
            return best;
        }
        return nullptr;
    }
    const bool ask_view = s.rules && static_cast<bool>(in_view);
    const Candidate* best = pick(ask_view);
    if (best == nullptr && ask_view && s.fallback) {
        best = pick(false);
        if (best != nullptr && by_facing != nullptr) *by_facing = true;
    }
    return best;
}

// One owner's Z-target, hold style: a target is taken when Z goes down and kept while it stays down. (The game's
// own "switch" style, press again to let go, is not read; said in BUILD-READY.md.)
class Lock {
public:
    explicit Lock(LockSettings settings = {}) : settings_(settings) {}

    // Each frame. Returns her target now, or none.
    // `in_view` (fix round 2): her owner's own picture, when known: what is in it is taken first, and a held target
    // that stays out of it is let go (as the game's lock-on breaks), as one that is far above or below her is.
    // (review 2, B3) A target taken by her facing alone was not in her picture at the press: it is not let go for
    // being out of her picture before it has once been in it (her camera turns to it; with her camera's turn
    // switched off it is held as the game holds one, until Z is let go, it is gone, too far or a storey apart).
    std::optional<Candidate> Step(const Scan& scan, const Vec3& at, const Vec3& forward, const InView& in_view = {},
                                  const CoopLocalFairySense::View* view = nullptr) {
        if (scan.exact) {
            held_ = scan.z;
            waiting_ = false;
            unseen_ = 0;
            by_facing_ = false;
            press_view_.reset();
            seen_serial_ = scan.serial;
            presses_ = scan.presses;
            if (!scan.z || scan.seen.empty()) {
                if (target_) let_go_ = scan.z ? LetGo::missing : LetGo::none;
                target_.reset();
                return std::nullopt;
            }
            target_ = scan.seen.front();
            let_go_ = LetGo::none;
            return target_;
        }
        if (!scan.z) {
            if (held_) let_go_ = LetGo::none;
            held_ = false;
            waiting_ = false;
            unseen_ = 0;
            by_facing_ = false;
            target_.reset();
            press_view_.reset();
            seen_serial_ = scan.serial;
            presses_ = scan.presses;
            return std::nullopt;
        }
        // Z went down (also: let go and pressed again since the last frame): a list made at the press or after it
        // picks (the calc thread looks at once).
        if (!held_ || scan.presses != presses_) {
            held_ = true;
            waiting_ = true;
            picks_ = 0;
            missed_ = 0;
            let_go_ = LetGo::none;
            unseen_ = 0;
            by_facing_ = false;
            target_.reset();
            if (view != nullptr) press_view_ = *view;
            else press_view_.reset();
            press_serial_ = seen_serial_;
            presses_ = scan.presses;
        }
        if (scan.serial != seen_serial_) {
            seen_serial_ = scan.serial;
            if (target_) {
                const auto it = std::find_if(scan.seen.begin(), scan.seen.end(),
                                             [&](const Candidate& c) { return c.id == target_->id; });
                if (it == scan.seen.end() && missed_ + 1 <= settings_.miss_looks) {
                    // (fix round 3) missing from this list only: kept where it was, for a few lists (a read that
                    // failed, a list that came without it); a thing that is really gone is let go after them
                    ++missed_;
                } else if (it == scan.seen.end() || !(Distance(it->at, at) <= settings_.keep) ||
                           it->name != target_->name || it->kind != target_->kind ||
                           !(Distance(it->at, target_->at) <= settings_.skip)) {
                    // gone (beaten, unloaded), too far, or its address is another actor's now: let go until Z is
                    // pressed again
                    target_.reset();
                    let_go_ = it == scan.seen.end() ? LetGo::missing : LetGo::moved;
                } else {
                    missed_ = 0;
                    target_ = *it;     // where it is now
                    if (settings_.rules) {
                        const float dy = it->at[1] - at[1];
                        // (fix round 3) right by her, her camera may not show it (it swings round first): kept
                        const bool close = settings_.near_kept && Distance(it->at, at) <= settings_.near;
                        const bool seen_now = close || !in_view || in_view(MiddleOf(*it, settings_));
                        seen_once_ = seen_once_ || seen_now;
                        unseen_ = (!seen_now && seen_once_) ? unseen_ + 1 : 0;
                        if (dy > settings_.up * settings_.slack || dy < -settings_.down * settings_.slack ||
                            unseen_ > settings_.unseen_looks) {
                            let_go_ = unseen_ > settings_.unseen_looks ? LetGo::unseen : LetGo::storey;
                            target_.reset();   // the lock breaks: a storey apart now, or out of her picture too long
                        }
                    }
                }
            } else if (waiting_ && scan.serial != press_serial_) {
                // One pick per press, as a Z press with nothing in front is just a recentre. (fix round 3: from each
                // of the press's first `pick_looks` lists until one gives a target: a list made before the things
                // round her were read, or a press seen a list late, no longer leaves the whole press with nothing.)
                ++picks_;
                waiting_ = picks_ < std::max(settings_.pick_looks, 1);
                bool by_facing = false;
                const CoopLocalFairySense::View* pick_v = press_view_ ? &*press_view_ : view;
                if (const Candidate* best = Best(scan.seen, at, forward, settings_, in_view, &by_facing, pick_v)) {
                    target_ = *best;
                    by_facing_ = by_facing;
                    seen_once_ = !by_facing;
                    waiting_ = false;
                    missed_ = 0;
                    let_go_ = LetGo::none;
                    press_view_.reset();
                }
            }
        }
        return target_;
    }

    bool held() const { return held_; }
    // Her target now was taken by her facing alone: nothing that passed the rules was in her picture at the press.
    bool by_facing() const { return target_.has_value() && by_facing_; }
    // (fix round 3) Why the last target was let go while Z stayed down (none: it was not, or Z was let go).
    enum class LetGo : std::uint8_t { none, missing, moved, storey, unseen };
    LetGo let_go() const { return let_go_; }
    static constexpr const char* LetGoText(LetGo w) {
        return w == LetGo::missing ? "it was not in the look at the actors"
               : w == LetGo::moved ? "it is too far, or its address is another thing's now"
               : w == LetGo::storey ? "a storey above or below her"
               : w == LetGo::unseen ? "out of her picture too long"
                                    : "Z let go";
    }

private:
    LockSettings settings_;
    LetGo let_go_ = LetGo::none;
    int picks_ = 0;
    int missed_ = 0;
    bool held_ = false;
    bool waiting_ = false;
    bool by_facing_ = false;
    bool seen_once_ = true;   // her target has been in her picture since it was taken
    int unseen_ = 0;
    std::uint32_t seen_serial_ = 0;
    std::uint32_t press_serial_ = 0;
    std::uint32_t presses_ = 0;
    std::optional<CoopLocalFairySense::View> press_view_;
    std::optional<Candidate> target_;
};

// --- How she flies ------------------------------------------------------------------------------------------------

struct FlightSettings {
    float head = 1.15f;          // her owner's head, above her feet (a child); x adult_scale for an adult
    float adult_scale = 1.45f;   // as CoopFairy::Settings::adult_scale
    float orbit = 0.45f;         // rest: the circle round the head, units
    float orbit_hz = 0.22f;
    float bob = 0.07f;
    float bob_hz = 0.7f;
    float moving = 0.8f;         // units/s: faster than this her owner "moves" (slower than half of it: stands)
    float lead = 1.1f;           // lead: this far ahead at lead_speed or more
    float lead_speed = 4.0f;
    float lead_ramp_s = 0.6f;    // lead: her owner has kept moving this long before she is the whole `lead` ahead
    float air = 2.5f;            // units/s up or down: faster than this her owner is in the air or climbing
    float air_hold_s = 0.3f;     // wait: and for this long after
    float wait_circle = 0.2f;    // wait: the circle over her owner's head
    float arrived = 0.12f;       // this near where she should be, a way back from a target is over
    float back_s = 3.0f;         // and after this long by her owner at the latest
    float weave = 0.15f;         // lead: side to side
    float weave_hz = 0.9f;
    float cruise = 9.0f;         // units/s at most by her owner
    float dash = 16.0f;          // units/s at most to a target and back
    float rate = 6.0f;           // 1/s: how fast she closes on where she should be
    float jump = 5.0f;           // her owner moved this far in one step: a respawn, a warp, a new place
    float lost = 30.0f;          // farther than this from where she should be: she is put there
    float hover_enemy = 1.1f;    // target: above its feet
    float hover_person = 1.6f;
    float hover_sign = 1.3f;
    float circle = 0.22f;        // target: the circle over it
    float circle_hz = 1.2f;
    // (fix round 2, coop_local_fairy_sense.h)
    float swim_lift = 0.45f;     // swim: this far over her owner's head height (her owner's place is under the water)
    float swim_circle = 0.3f;    // swim: the circle
    float face_half = 0.96f;     // rest: radians each side of the way to her owner's camera that she keeps out of
    float view_margin = 0.06f;   // by her owner she stays this far (a fraction of the picture) inside her owner's picture
    float view_near = 0.9f;      // and this far from her owner's camera
};

// LICHII_COOP_LOCAL_FAIRY_SWIM_LIFT (0 to 3 metres).
inline FlightSettings FlightSettingsFor(std::string_view swim_lift) {
    FlightSettings s;
    if (!swim_lift.empty()) {
        const double d = std::atof(std::string(swim_lift).c_str());
        if (d >= 0.0 && d <= 3.0) s.swim_lift = static_cast<float>(d);
    }
    return s;
}
inline const FlightSettings& TheFlightSettings() {
    static const FlightSettings s = [] {
        const char* v = std::getenv("LICHII_COOP_LOCAL_FAIRY_SWIM_LIFT");
        return FlightSettingsFor(v != nullptr ? v : "");
    }();
    return s;
}

enum class Mode : std::uint8_t { shoulder, rest, lead, target, wait, swim, drawn };   // (drawn: rc2r1-aimfairy)
constexpr const char* ModeText(Mode m) {
    return m == Mode::shoulder ? "shoulder"
           : m == Mode::rest   ? "rest"
           : m == Mode::lead   ? "lead"
           : m == Mode::wait   ? "wait"
           : m == Mode::swim   ? "swim"
           : m == Mode::drawn  ? "drawn"
                               : "target";
}

using CoopLocalFairySense::FloorMemory;
using CoopLocalFairySense::OwnerState;
using CoopLocalFairySense::View;

// What else is known of a local player this frame (coop_local_fairy_sense.h): all of it may be missing.
struct Sense {
    OwnerState state = OwnerState::unknown;
    std::optional<View> view;   // her own camera
    bool aiming = false;        // (rc2r1-aimfairy) her owner aims (the aim side's board, split only)
};

struct FlightIn {
    Vec3 owner{};                      // her owner's feet
    bool adult = false;
    Vec3 shoulder{};                   // where the online follower holds her (CoopFairy::Follower)
    std::optional<Candidate> target;   // her owner's Z-target
    bool navi = true;                  // Switches::navi (false: the shoulder, but for a target)
    std::uint64_t now_ms = 0;
    std::uint8_t number = 0;           // a little out of step per fairy
    // (fix round 2) What her owner is doing, her owner's own camera, and the floor memory; unknown / null: as before.
    OwnerState state = OwnerState::unknown;
    const View* view = nullptr;
    const FloorMemory* floor = nullptr;
    // (rc2r1-aimfairy, coop_local_fairy_drawn.h) Her owner aims and the switch is on: she flies to the game's drawn
    // place in her owner's frame (`rows`, her owner's turn), on her other side with `drawn_mirror`.
    bool drawn = false;
    bool drawn_mirror = false;
    Mat3 rows{};
};
struct FlightOut {
    Vec3 at{};
    Mode mode = Mode::shoulder;
};

class Flight {
public:
    explicit Flight(FlightSettings settings = {}) : s_(settings) {}

    // She is parked or not there: the next Step starts at her owner's shoulder.
    void Reset() { started_ = false; }

    FlightOut Step(const FlightIn& in) {
        constexpr float kTwoPi = 6.28318530718f;
        if (!std::isfinite(in.owner[0] + in.owner[1] + in.owner[2]) ||
            !std::isfinite(in.shoulder[0] + in.shoulder[1] + in.shoulder[2])) {
            // No place for her owner this frame: she is left where the follower holds her and starts anew after it
            // (a place that is not a number must not get into her speeds).
            Reset();
            return FlightOut{in.shoulder, Mode::shoulder};
        }
        const float t = static_cast<float>(in.now_ms % 3600000ULL) / 1000.0f;
        const float phase = static_cast<float>(in.number) * 1.7f;
        float dt = 0.0f;
        if (started_ && in.now_ms > ms_) dt = std::min(static_cast<float>(in.now_ms - ms_) / 1000.0f, 0.25f);
        const bool jumped = started_ && Distance(in.owner, owner_) > s_.jump;
        // By her owner she is carried along with her owner's own step, so she keeps her place ahead at any speed;
        // not on the way back from a target (then she flies).
        Vec3 carried{};
        const bool placed = !started_ || jumped;   // this step she is put by her shoulder and flies from the next
        if (placed) {
            started_ = true;
            at_ = in.shoulder;
            vx_ = vz_ = vy_ = 0.0f;
            leading_ = false;
            returning_ = false;
            moving_s_ = air_left_ = back_left_ = 0.0f;
        } else if (Distance(at_, owner_) <= s_.jump) {
            for (int i = 0; i < 3; ++i) carried[i] = in.owner[i] - owner_[i];
        }
        if (!placed && dt > 0.0f) {
            // Her owner's speed over the ground, smoothed (the place is read once a frame and steps a little).
            const float k = 1.0f - std::exp(-8.0f * dt);
            vx_ += ((in.owner[0] - owner_[0]) / dt - vx_) * k;
            vz_ += ((in.owner[2] - owner_[2]) / dt - vz_) * k;
            vy_ += ((in.owner[1] - owner_[1]) / dt - vy_) * k;
        }
        owner_ = in.owner;
        ms_ = in.now_ms;
        const float speed = std::sqrt(vx_ * vx_ + vz_ * vz_);
        leading_ = leading_ ? speed > s_.moving * 0.5f : speed > s_.moving;
        moving_s_ = leading_ ? moving_s_ + dt : 0.0f;
        // In the air or climbing: her owner's feet go up or down fast; held a moment after (a landing, a ladder's top).
        // (fix round 2) Also while her owner's own command says so (hanging from an edge, a ladder, a jump, a fall).
        air_left_ = (std::fabs(vy_) > s_.air || in.state == OwnerState::hold) ? s_.air_hold_s
                                                                             : std::max(0.0f, air_left_ - dt);
        swimming_ = in.state == OwnerState::swim;
        placed_ = placed;

        FlightOut out;
        Vec3 goal = in.shoulder;
        const float head = s_.head * (in.adult ? s_.adult_scale : 1.0f);
        // (fix round 2, N2) A target whose place is not a number is no target.
        if (in.target && std::isfinite(in.target->at[0] + in.target->at[1] + in.target->at[2])) {
            out.mode = Mode::target;
            const Kind k = in.target->kind;
            const float hover = k == Kind::person ? s_.hover_person : k == Kind::sign ? s_.hover_sign : s_.hover_enemy;
            goal = in.target->at;
            goal[0] += s_.circle * std::cos(kTwoPi * s_.circle_hz * t + phase);
            goal[1] += hover + s_.bob * std::sin(kTwoPi * s_.bob_hz * t + phase);
            goal[2] += s_.circle * std::sin(kTwoPi * s_.circle_hz * t + phase);
        } else if (!in.navi) {
            out.mode = Mode::shoulder;
        } else if (in.drawn && CoopLocalFairyDrawn::Usable(in.rows)) {
            // (rc2r1-aimfairy) Her owner aims: where Navi is while Link aims (NaviParam DrawnOffset), by her shoulder,
            // not in front of her (her rest circle there sat in her line of fire, by her reticle: B093).
            out.mode = Mode::drawn;
            goal = CoopLocalFairyDrawn::Place(in.owner, in.rows, in.adult, in.drawn_mirror,
                                              s_.bob * std::sin(kTwoPi * s_.bob_hz * t + phase));
        } else if (swimming_) {
            // Her owner swims: her owner's place is under the water, so head height is at the surface. A small circle
            // well over it, no lead (round ff1: no fairy in her half while she swam).
            out.mode = Mode::swim;
            goal = in.owner;
            goal[0] += s_.swim_circle * std::cos(kTwoPi * s_.orbit_hz * t + phase);
            goal[1] += head + s_.swim_lift + s_.bob * std::sin(kTwoPi * s_.bob_hz * t + phase);
            goal[2] += s_.swim_circle * std::sin(kTwoPi * s_.orbit_hz * t + phase);
        } else if (air_left_ > 0.0f) {
            out.mode = Mode::wait;
            goal = in.owner;
            goal[0] += s_.wait_circle * std::cos(kTwoPi * s_.orbit_hz * t + phase);
            goal[1] += head + s_.bob * std::sin(kTwoPi * s_.bob_hz * t + phase);
            goal[2] += s_.wait_circle * std::sin(kTwoPi * s_.orbit_hz * t + phase);
        } else if (leading_) {
            out.mode = Mode::lead;
            const float ramp = s_.lead_ramp_s > 0.0f ? std::min(moving_s_ / s_.lead_ramp_s, 1.0f) : 1.0f;
            float ahead = s_.lead * std::min(speed / s_.lead_speed, 1.0f) * ramp;
            const float dx = vx_ / speed, dz = vz_ / speed;   // (speed > 0 while leading)
            // (fix round 2) Only over floor that is known and level with her owner's feet: she waits at an edge.
            // (Within her rest circle she is by her owner anyway.)
            if (in.floor != nullptr) ahead = std::min(ahead, std::max(in.floor->Clear(in.owner, dx, dz, ahead), s_.orbit));
            const float side = s_.weave * std::sin(kTwoPi * s_.weave_hz * t + phase);
            goal = in.owner;
            goal[0] += dx * ahead - dz * side;
            goal[1] += head + s_.bob * std::sin(kTwoPi * s_.bob_hz * t + phase);
            goal[2] += dz * ahead + dx * side;
        } else {
            out.mode = Mode::rest;
            goal = in.owner;
            float angle = kTwoPi * s_.orbit_hz * t + phase;
            if (in.view != nullptr) {
                // (fix round 2) Never between her owner's own camera and her owner's face.
                const Vec3 crown{in.owner[0], in.owner[1] + head, in.owner[2]};
                const Vec3 eye{static_cast<float>(in.view->eye[0]), static_cast<float>(in.view->eye[1]),
                               static_cast<float>(in.view->eye[2])};
                angle = CoopLocalFairySense::ClearOfFace(angle, crown, eye, s_.face_half);
            }
            goal[0] += s_.orbit * std::cos(angle);
            goal[1] += head + s_.bob * std::sin(kTwoPi * s_.bob_hz * t + phase);
            goal[2] += s_.orbit * std::sin(angle);
        }
        if (in.view != nullptr && out.mode != Mode::target && out.mode != Mode::shoulder && out.mode != Mode::drawn) {
            // (fix round 2) By her owner she is in her owner's own picture (her camera may be pulled in close).
            const Vec3 crown{in.owner[0], in.owner[1] + head, in.owner[2]};
            goal = CoopLocalFairySense::KeepInView(*in.view, crown, goal, s_.view_margin, s_.view_near);
        }
        if (out.mode == Mode::target) {
            returning_ = true;
            back_left_ = s_.back_s;
        } else {
            back_left_ = std::max(0.0f, back_left_ - dt);
            for (int i = 0; i < 3; ++i) at_[i] += carried[i];
        }
        const float away = Distance(goal, at_);
        if (out.mode == Mode::shoulder && !returning_) {
            at_ = goal;   // by her shoulder she is exactly where the follower holds her (the follower as it was)
        } else if (!(away <= s_.lost)) {
            at_ = goal;   // (also a NaN)
        } else if (!placed && away > 0.0f && dt > 0.0f) {
            // Fast to a target and on the way back from one (still far from her owner), else her cruise.
            const bool far = out.mode == Mode::target || Distance(at_, in.owner) > s_.jump;
            const float most = (far ? s_.dash : s_.cruise) * dt;
            const float step = std::min(away * (1.0f - std::exp(-s_.rate * dt)), most);
            for (int i = 0; i < 3; ++i) at_[i] += (goal[i] - at_[i]) * (step / away);
        }
        if (out.mode != Mode::target && returning_ && (Distance(goal, at_) <= s_.arrived || back_left_ <= 0.0f)) {
            returning_ = false;   // back by her owner
        }
        out.at = at_;
        return out;
    }

    // (fix round 2) After a Step: her owner stands or walks on a floor (not in the air, not swimming); this step she
    // was put by her owner anew (the first step, a warp, a new place).
    bool grounded() const { return started_ && air_left_ <= 0.0f && !swimming_; }
    bool placed() const { return placed_; }

private:
    FlightSettings s_;
    bool started_ = false;
    bool swimming_ = false;
    bool placed_ = false;
    bool leading_ = false;
    bool returning_ = false;   // she left for a target and is not back yet
    Vec3 at_{};
    Vec3 owner_{};
    float vx_ = 0.0f, vz_ = 0.0f, vy_ = 0.0f;
    float moving_s_ = 0.0f;    // how long her owner has kept moving
    float air_left_ = 0.0f;    // > 0: her owner is in the air or climbing, or was a moment ago
    float back_left_ = 0.0f;   // the longest a way back may still take
    std::uint64_t ms_ = 0;
};

// --- Both, for every local Saria's fairy of a frame (the present thread) ------------------------------------------

class Pilot {
public:
    explicit Pilot(Switches switches, FlightSettings flight = {}, LockSettings lock = {})
        : switches_(switches), flight_settings_(flight), lock_settings_(lock) {
        lock_settings_.rules = lock_settings_.rules && switches_.pick;
        lock_settings_.fallback = lock_settings_.fallback && !switches_.pick_strict;
        // (fix round 3) LICHII_COOP_LOCAL_FAIRY_HOLD and _REPICK
        if (switches_.hold) {
            lock_settings_.miss_looks = std::max(lock_settings_.miss_looks, 3);
            lock_settings_.near_kept = true;
        }
        if (switches_.repick) lock_settings_.pick_looks = std::max(lock_settings_.pick_looks, LookPlan::kFull);
    }

    // `puppets`: the fairies' planner's input of this frame (her owner's place and turn, by number); `fairies`: the
    // follower's result, whose local fairies (numbers) that are not parked are moved to where they fly. `scan(k)`:
    // local player k's Scan. A fairy of any other number is never touched. Returns the log lines of this frame (a
    // target taken or let go).
    template <typename ScanOf>
    std::vector<std::string> Fly(const CoopPuppet::Input& puppets, CoopPuppet::Input& fairies,
                                 CoopLocalFairy::Numbers numbers, ScanOf&& scan, std::uint64_t now_ms) {
        return Fly(puppets, fairies, numbers, scan, now_ms, [](int) { return Sense{}; });
    }
    // (fix round 2) `sense(k)`: what else is known of local player k this frame (coop_local_fairy_sense.h).
    template <typename ScanOf, typename SenseOf>
    std::vector<std::string> Fly(const CoopPuppet::Input& puppets, CoopPuppet::Input& fairies,
                                 CoopLocalFairy::Numbers numbers, ScanOf&& scan, std::uint64_t now_ms, SenseOf&& sense) {
        std::vector<std::string> lines;
        aims_.clear();
        if (!switches_.Any()) return lines;
        std::map<std::uint8_t, One> kept;
        for (CoopPuppet::Target& f : fairies.targets) {
            if (!numbers.Has(f.number)) continue;
            const auto owner = std::find_if(puppets.targets.begin(), puppets.targets.end(),
                                            [&](const CoopPuppet::Target& p) { return p.number == f.number; });
            if (owner == puppets.targets.end()) continue;
            One one = Take(f.number);
            const int player = static_cast<int>(f.number) - static_cast<int>(numbers.first) + 1;
            if (f.show == CoopPuppet::Show::hide ||
                !std::isfinite(owner->position[0] + owner->position[1] + owner->position[2])) {
                // Parked with her owner (a cutscene, a talk, a pause, a load), or her owner has no place this frame:
                // no target, and she starts by her shoulder when she is shown again.
                one.flight.Reset();
                one.lock = Lock(lock_settings_);
                Say(lines, one, player, std::nullopt);
                kept.emplace(f.number, std::move(one));
                continue;
            }
            const Sense known = switches_.sense ? sense(player) : Sense{};
            InView in_view;
            const CoopLocalFairySense::View* pick_view = nullptr;
            // (a tenth of her picture past its edges still counts: the angle of view is a measured guess, and a thing
            // half in her picture is in it)
            if (known.view && switches_.pick_view) {
                in_view = [v = *known.view](const Vec3& p) { return v.Sees(p, -0.1); };
                pick_view = &*known.view;
            }
            std::optional<Candidate> target;
            if (switches_.target)
                target = one.lock.Step(scan(player), owner->position, Forward(owner->rotation), in_view, pick_view);
            FlightIn in;
            in.state = known.state;
            in.view = known.view ? &*known.view : nullptr;
            in.floor = switches_.floor && switches_.navi ? &floor_ : nullptr;
            in.owner = owner->position;
            in.adult = !owner->child;
            in.shoulder = f.position;
            in.target = target;
            in.navi = switches_.navi;
            in.now_ms = now_ms;
            in.number = f.number;
            in.drawn = drawn_.on && known.aiming;   // (rc2r1-aimfairy)
            in.drawn_mirror = drawn_.mirror;
            in.rows = owner->rotation;
            const FlightOut out = one.flight.Step(in);
            if (one.flight.placed()) floor_.Forget();   // a new place: what was known of the floor is of the old one
            if (switches_.floor && known.state != OwnerState::hold && one.flight.grounded()) floor_.Note(owner->position);
            f.position = out.at;
            one.mode = out.mode;
            one.at = out.at;
            one.owner = owner->position;
            one.state = known.state;
            // (by her owner only: over a target she is where the target is)
            one.seen = known.view && out.mode != Mode::target ? std::optional<bool>(known.view->Sees(out.at)) : std::nullopt;
            Say(lines, one, player, target, one.lock.by_facing(), switches_.hold ? one.lock.let_go() : Lock::LetGo::none);
            SayDrawn(lines, one, player, in, known, now_ms);   // (rc2r1-aimfairy)
            aims_[player] = target;
            kept.emplace(f.number, std::move(one));
        }
        ones_ = std::move(kept);   // (a fairy that is gone forgets its state)
        return lines;
    }

    // The local fairies flown by the last Fly (shown, not parked), by local player, each with her owner's target or
    // none: for her owner's camera and marker (coop_local_fairy_aim.h).
    const std::map<int, std::optional<Candidate>>& Aims() const { return aims_; }

    // (fix round 2) A floor a local player stands on (player 1's feet, from the glue): her fairy may lead over it.
    void NoteFloor(const Vec3& feet) {
        if (switches_.floor) floor_.Note(feet);
    }
    const FloorMemory& Floor() const { return floor_; }
    // (rc2r1-aimfairy) The drawn place's switches (TheSwitches() unless a test sets them).
    void SetDrawn(CoopLocalFairyDrawn::Switches s) { drawn_ = s; }

    // (fix round 2) One line per flown local fairy, for the probe's log once a second: her mode, where she and her
    // owner are, what her owner does, and whether she is in her owner's own picture ("NOT IN HER PICTURE" in capitals
    // for tools/flight-check.sh in-picture).
    std::vector<std::string> Status(CoopLocalFairy::Numbers numbers) const {
        std::vector<std::string> lines;
        for (const auto& [number, one] : ones_) {
            const int player = static_cast<int>(number) - static_cast<int>(numbers.first) + 1;
            if (aims_.find(player) == aims_.end()) continue;   // parked
            char buf[256];
            std::snprintf(buf, sizeof(buf),
                          "local co-op: fairy probe: player %d's fairy: %s at (%.2f, %.2f, %.2f), her owner (%s) at "
                          "(%.2f, %.2f, %.2f), %.2f from her, %s, %zu floor cells",
                          player + 1, ModeText(one.mode), static_cast<double>(one.at[0]), static_cast<double>(one.at[1]),
                          static_cast<double>(one.at[2]), CoopLocalFairySense::StateText(one.state),
                          static_cast<double>(one.owner[0]), static_cast<double>(one.owner[1]),
                          static_cast<double>(one.owner[2]), static_cast<double>(Distance(one.at, one.owner)),
                          one.mode == Mode::target ? "at her owner's target"
                          : !one.seen              ? "her camera not known"
                          : *one.seen              ? "in her picture"
                                                   : "NOT IN HER PICTURE",
                          floor_.size());
            lines.emplace_back(buf);
        }
        return lines;
    }

    // Her mode last frame (tests, the debug line); shoulder for a number with no fairy.
    Mode ModeOf(std::uint8_t number) const {
        const auto it = ones_.find(number);
        return it != ones_.end() ? it->second.mode : Mode::shoulder;
    }

private:
    struct One {
        Flight flight;
        Lock lock;
        Mode mode = Mode::shoulder;
        std::uint64_t said = 0;   // the target last said (0: none)
        Vec3 at{}, owner{};       // (the status line) where she and her owner were last frame
        OwnerState state = OwnerState::unknown;
        std::optional<bool> seen; // in her owner's own picture
        CoopLocalFairyDrawn::AimClock aim{};   // (rc2r1-aimfairy) her owner's aim, for its lines
    };
    One Take(std::uint8_t number) {
        const auto it = ones_.find(number);
        if (it != ones_.end()) return std::move(it->second);
        return One{Flight(flight_settings_), Lock(lock_settings_), Mode::shoulder, 0, {}, {}, OwnerState::unknown, {}, {}};
    }
    static void Say(std::vector<std::string>& lines, One& one, int player, const std::optional<Candidate>& target,
                    bool by_facing = false, Lock::LetGo why = Lock::LetGo::none) {
        const std::uint64_t id = target ? target->id : 0;
        if (id == one.said) return;
        one.said = id;
        const std::string who = "local co-op: fairy: player " + std::to_string(player + 1) + "'s fairy ";
        if (!target) {
            // (fix round 3) with Z still down: which rule let it go (the round's lock step reads it)
            lines.push_back(who + "flies back to her (Z let go, or her target is gone)" +
                            (why != Lock::LetGo::none ? std::string(": LET GO WITH Z HELD, ") + Lock::LetGoText(why)
                                                      : std::string()));
            return;
        }
        char place[96];
        std::snprintf(place, sizeof(place), " %#llx at (%.1f, %.1f, %.1f)", static_cast<unsigned long long>(id),
                      static_cast<double>(target->at[0]), static_cast<double>(target->at[1]),
                      static_cast<double>(target->at[2]));
        lines.push_back(who + "flies to her Z-target, the " + KindText(target->kind) + " " + target->name + place +
                        (by_facing ? ", taken by her facing (nothing she faces was in her picture)" : ""));
    }

    // (rc2r1-aimfairy) A line at her owner's aim's start and end, and one kSettleMs into it: where her fairy is in her
    // owner's frame and in her owner's picture (against the reticle), so a round reads the fix without a still.
    void SayDrawn(std::vector<std::string>& lines, One& one, int player, const FlightIn& in, const Sense& known,
                  std::uint64_t now_ms) {
        namespace D = CoopLocalFairyDrawn;
        const D::AimClock::Now now = one.aim.Step(in.drawn, now_ms);
        if (!drawn_.log || now == D::AimClock::Now::none || !drawn_said_.Take()) return;
        std::optional<std::array<double, 2>> picture;
        double eye = 0.0;
        if (known.view) {
            double depth = 0.0;
            picture = known.view->At(one.at, &depth);
            const CoopLocalFairySense::Vec3d& e = known.view->eye;
            eye = std::sqrt((one.at[0] - e[0]) * (one.at[0] - e[0]) + (one.at[1] - e[1]) * (one.at[1] - e[1]) +
                            (one.at[2] - e[2]) * (one.at[2] - e[2]));
            if (!(depth > 0.0)) picture.reset();
        }
        lines.push_back(D::FairyLine(now, player, in.adult, in.drawn_mirror, D::LocalOf(in.owner, in.rows, one.at),
                                     picture, eye));
    }

    Switches switches_;
    FlightSettings flight_settings_;
    LockSettings lock_settings_;
    CoopLocalFairyDrawn::Switches drawn_ = CoopLocalFairyDrawn::TheSwitches();   // (rc2r1-aimfairy)
    CoopLocalFairyDrawn::Budget drawn_said_;
    std::map<std::uint8_t, One> ones_;
    std::map<int, std::optional<Candidate>> aims_;
    FloorMemory floor_;
};

// --- The probe's line (LICHII_COOP_LOCAL_FAIRY_PROBE=1) -----------------------------------------------------------

// The game's own lock-on cursor: one for the whole scene. [[main + kCursorPtr] + kCursorAt]: three floats, the first
// a NaN (0x7fc00000) while there is none (main+0x29b85d0 reads it so).
namespace addr {
inline constexpr std::uint64_t kCursorPtr = 0x4e24b28;
inline constexpr std::uint64_t kCursorAt = 0xbf4;
// (fix round 3) The same node reads a SECOND place right after it, +0xc00 (main+0x29b8658: `ldr w19, [x8, #3072]`,
// its own NaN test, its own output; scratch/re/d_829d85d0.txt of fairy-full). Fix round 2 read only the first, and
// no round ever saw it set. Which of the two is the lock-on and which the attention cursor is NOT known.
inline constexpr std::uint64_t kCursorAt2 = 0xc00;
inline constexpr std::uint64_t kActorRotation = 0x328;   // as CoopPuppet::addr::kActorRotation (rows)
}  // namespace addr

// (fix round 3) The six words at +0xbf4 (two places of three floats). `both` off: the first place only, as before.
// Its `slot`: 1 the first place, 2 the second, 0 none.
struct CursorRead {
    std::optional<Vec3> at;
    int slot = 0;
};
inline CursorRead CursorOf(const std::array<std::uint32_t, 6>& raw, bool both) {
    for (int k = 0; k < (both ? 2 : 1); ++k) {
        const std::size_t o = static_cast<std::size_t>(k) * 3;
        if (raw[o] == 0x7fc00000u) continue;
        Vec3 c{};
        std::memcpy(c.data(), raw.data() + o, sizeof(c));
        if (std::isfinite(c[0] + c[1] + c[2])) return CursorRead{c, k + 1};
    }
    return {};
}
// The probe's line at each press of player 1's Z: the two places' words as read, so a round can tell "no object",
// "both NaN" and "a place set" apart.
// (rc2-linkz) `frame`: the hold's frame (FirstZl::Out::frame). 1, the press: "player 1's Z down", as round 3's zp1
// step reads it; later: "player 1's Z held N frames" (read after the game had time to make its lock-on).
inline std::string CursorWordsLine(std::uint64_t object, const std::optional<std::array<std::uint32_t, 6>>& raw,
                                   std::uint32_t frame = 1) {
    char when[48];
    if (frame <= 1) {
        std::snprintf(when, sizeof(when), "player 1's Z down");
    } else {
        std::snprintf(when, sizeof(when), "player 1's Z held %u frames", frame);
    }
    char buf[240];
    if (object == 0 || !raw) {
        std::snprintf(buf, sizeof(buf), "local co-op: fairy probe: %s: the game's cursor object %#llx%s", when,
                      static_cast<unsigned long long>(object), object == 0 ? " (none)" : ", its words not read");
        return buf;
    }
    const auto& r = *raw;
    std::snprintf(buf, sizeof(buf),
                  "local co-op: fairy probe: %s: the game's cursor object %#llx, +0xbf4 %08x %08x %08x, "
                  "+0xc00 %08x %08x %08x",
                  when, static_cast<unsigned long long>(object), r[0], r[1], r[2], r[3], r[4], r[5]);
    return buf;
}
// (fix round 3) The probe's line when the thing in front of player 1 (the module's own pick, his place and facing,
// the same rules as hers) changes while his Z is held. `around`: things of any kind the look found round him.
inline std::string FirstThingLine(const std::optional<Candidate>& thing, const Vec3& p1, std::size_t around) {
    char buf[260];
    if (!thing) {
        std::snprintf(buf, sizeof(buf),
                      "local co-op: fairy probe: player 1's Z: nothing he could target in front of him (%zu things round "
                      "him): the game's lock-on has nothing to take here, place him before an enemy, a person or a sign",
                      around);
    } else {
        std::snprintf(buf, sizeof(buf),
                      "local co-op: fairy probe: player 1's Z: the thing in front of him is the %s %s %#llx at (%.1f, "
                      "%.1f, %.1f), %.1f m from him (the module's own pick)",
                      KindText(thing->kind), thing->name.c_str(), static_cast<unsigned long long>(thing->id),
                      static_cast<double>(thing->at[0]), static_cast<double>(thing->at[1]),
                      static_cast<double>(thing->at[2]), static_cast<double>(Distance(thing->at, p1)));
    }
    return buf;
}

// ZL in the game's own controller words (coop_local_fairy_aim.h, read from the Player's pad read): bit 2. The probe
// reads player 1's with it, for its lines only.
// (rc2-linkz) The words are the game library's controller base: +0x8 the buttons PRESSED THIS FRAME, +0xc released
// this frame, +0x10 repeated, +0x114 the buttons HELD, then the pointer (+0x118) and the two sticks (+0x120, +0x128)
// (coop_local_pad.h: "+0x8 pressed this frame, the word the menus test"; the sticks there are this same block).
// Round 3 (sak9, sak10) read player 1's ZL from +0x8 as if it were held: his Z was "held" on the press frame only, so
// the Navi watch counted every 5 s hold as 1 frame, and the cursor's words were read on that press frame alone, before
// the game had made any lock-on. A test-tool artefact, not a game fact. LICHII_COOP_LOCAL_FAIRY_PROBE_P1Z=old: +0x8 as
// before (to compare).
inline constexpr std::uint32_t kPadZl = 1u << 2;
inline constexpr std::uint64_t kPadPressed = 0x8;
inline constexpr std::uint64_t kPadHeld = 0x114;

// (rc2-linkz) Player 1's ZL for the probe, each calc frame, from both words (nullopt: not read this frame). Held: the
// held word's bit, or the pressed word's (so the press frame counts should the held word come a frame later). `old`:
// the pressed word alone, as round 3 read it. Each hold is counted (frames with the held word, frames with the pressed
// word) and said once when it ends: a hold the game saw as a press only (the held word never set) says so in capitals,
// for the round (then the game itself saw a tap, and no lock-on can be asked of it). `words`: read the game's cursor
// words now: at the press, and again kLateWords frames into the hold (the game makes its lock-on after the press
// frame, if at all).
class FirstZl {
public:
    static constexpr std::uint32_t kLateWords = 20;
    struct Out {
        bool held = false;         // player 1's Z is down this frame
        bool known = false;        // both words were read this frame
        bool words = false;        // read the cursor's words this frame
        std::uint32_t frame = 0;   // frames of this hold so far, this one included (0: Z up)
        std::string line;          // a hold ended: its count ("" else)
    };
    Out Step(std::optional<std::uint32_t> pressed_word, std::optional<std::uint32_t> held_word, bool old = false) {
        Out o;
        o.known = pressed_word.has_value() && held_word.has_value();
        const bool pressed = o.known && (*pressed_word & kPadZl) != 0;
        const bool held_bit = o.known && (*held_word & kPadZl) != 0;
        o.held = old ? pressed : (held_bit || pressed);
        if (!o.held) {
            o.line = End(o.known);
            return o;
        }
        ++frames_;
        held_frames_ += held_bit ? 1 : 0;
        pressed_frames_ += pressed ? 1 : 0;
        o.frame = frames_;
        o.words = frames_ == 1 || frames_ == kLateWords;
        return o;
    }

private:
    std::string End(bool known) {
        if (frames_ == 0) return {};
        char buf[360];
        std::snprintf(buf, sizeof(buf),
                      "local co-op: fairy probe: player 1's ZL was down %u frames: the held word (+0x114) in %u, the "
                      "pressed word (+0x8) in %u%s%s",
                      frames_, held_frames_, pressed_frames_,
                      held_frames_ == 0 && pressed_frames_ > 0
                          ? ": ONLY A PRESS REACHED THE GAME (the held word never set: the game saw a tap, not a hold)"
                          : "",
                      known ? "" : " (the words could not be read: the count ends here)");
        frames_ = held_frames_ = pressed_frames_ = 0;
        return buf;
    }
    std::uint32_t frames_ = 0, held_frames_ = 0, pressed_frames_ = 0;
};

// A line when the cursor comes or goes, moves more than a unit, or a player's Z changes; "" else. `z1`: player 1's
// Z (none: not read). A cursor that COMES while only player 2 holds Z is the case the Z guard is for: the line then
// says so in capitals, for the round's log check (flight-check.sh probe-owner).
class ProbeSaid {
public:
    std::string Line(const std::optional<Vec3>& cursor, bool z2, const std::optional<Vec3>& p2,
                     const std::optional<bool>& z1 = std::nullopt) {
        const bool moved = cursor && last_ && Distance(*cursor, *last_) > 1.0f;
        if (started_ && cursor.has_value() == last_.has_value() && !moved && z2 == z2_ && z1 == z1_) return {};
        const bool came = started_ && cursor && !last_;
        started_ = true;
        last_ = cursor;
        z2_ = z2;
        z1_ = z1;
        char buf[224];
        if (cursor) {
            std::snprintf(buf, sizeof(buf), "the game's lock-on cursor %s (%.1f, %.1f, %.1f)", came ? "comes at" : "is at",
                          static_cast<double>((*cursor)[0]), static_cast<double>((*cursor)[1]),
                          static_cast<double>((*cursor)[2]));
        } else {
            std::snprintf(buf, sizeof(buf), "the game has no lock-on cursor");
        }
        std::string line = std::string("local co-op: fairy probe: ") + buf + ", player 2's Z " + (z2 ? "held" : "up");
        if (z1) line += std::string(", player 1's Z ") + (*z1 ? "held" : "up");
        if (came && z2 && z1 && !*z1) line += ": TAKEN ON PLAYER 2'S Z (the game's lock-on is not player 1's alone)";
        if (p2) {
            std::snprintf(buf, sizeof(buf), ", player 2 at (%.1f, %.1f, %.1f)", static_cast<double>((*p2)[0]),
                          static_cast<double>((*p2)[1]), static_cast<double>((*p2)[2]));
            line += buf;
            if (cursor) {
                std::snprintf(buf, sizeof(buf), ", %.1f from the cursor", static_cast<double>(Distance(*cursor, *p2)));
                line += buf;
            }
        }
        return line;
    }

private:
    bool started_ = false;
    std::optional<Vec3> last_;
    bool z2_ = false;
    std::optional<bool> z1_;
};

}  // namespace CoopLocalFairyFlight
