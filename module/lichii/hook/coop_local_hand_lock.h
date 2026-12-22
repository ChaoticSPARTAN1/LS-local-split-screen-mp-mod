// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: her copy of a held piece kept on her hand (the hand lock), and a per-frame measure of where her copy is
// drawn against her hand (the hand trace). Credit: ChaoticSPARTAN1.
//
// Ledger B062 (round saa6, adult): in P2's half (the camera behind her) the empty bottle seemed to hang by her shoulder
// at the end of the take-out swing (adult-it-BottleA-1-out-a.p2.png). NOT PROVEN, most likely a false positive: in the
// same clip frames P1's half (in front of her) shows the bottle held in her left hand, her left arm across her chest
// and hidden by her torso from behind (review 1, rc2-auto-1/evidence/review-same-frames-p1-vs-p2.png). The attach
// lines all say `d 0.000` (her copy's actor on her own Weapon_L); "hands L 0.300" is the gap between her Player's
// Weapon_L and hers (two bodies), not between her copy and her hand. Why the regrip left her copy on those frames
// is not known: it logs only when its reason changes.
// So both parts are OFF unless asked for:
//   - the TRACE (LICHII_COOP_LOCAL_HAND_TRACE=1, measure only, never writes): one line per frame the regrip reaches a
//     piece, while her Player plays a traced animation (LICHII_COOP_LOCAL_HAND_TRACE_ANIMS, default
//     "WeaponEquip,CutS1"), with the game time and the wall clock (to match clip frames and steps.txt): the regrip's
//     answer, her copy's root to her Weapon_L / Weapon_R, her Weapon_L to her Player's Weapon_L, her Player's piece to
//     its nearest hand, and what the lock did or would do. It settles whether there is anything to fix.
//   - the LOCK (LICHII_COOP_LOCAL_HAND_LOCK=1, opt-in): on a frame the regrip leaves her copy (any reason but "in the
//     right hand already" and the regrip's 1 m bad read; its own skipped writes), the copy is put where her Player's
//     piece is:
//       - on a HAND: her Player's piece's root or actor on (or trailing near) a hand bone, or the hand of the last
//         kKeepMs (real time) while her Player's piece is still within kKeepReach of that hand (a thrown boomerang or a
//         piece put away to her back is far from it: left, and the kept hand is dropped). Grip, best first: her own
//         copy's grip on that hand as the game itself drew it (learned on the frames the regrip found it in her hand),
//         her Player's grip of this frame (root on the bone), her Player's kept grip (coop_local_held.h GripMemo), the
//         hand bone itself (identity bind; LICHII_COOP_LOCAL_HAND_LOCK_IDENTITY=0: not used).
//       - on a STOW bone (Pod_A, Ph_ArmStrap; her Player's piece still or again at its belt during the take-out or put
//         away): her Player's grip on that bone of this frame, put on her same bone (LICHII_COOP_LOCAL_HAND_LOCK_STOW=0:
//         left as RC2).
//     RC2's "her copy is more than 1 m from her hand (a bad read, left alone)" is kept: the lock leaves that copy too
//     (LICHII_COOP_LOCAL_HAND_LOCK_FAR=1: put it anyway).
// Every write is checked: the new root within kGripReach of her bone, every entry of the copy within kSpan of its
// new root (a bad read is never written), all finite. Only floats of her own copy are written (its skeleton world
// array, its actor place and pending place), never her Player's piece, never another player's.
//
// Standard C++ only, tested in tests/lichii/local_hand_lock_test.cpp.
#pragma once

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_held.h"

namespace CoopLocalHandLock {

using M4 = CoopLocalHeld::M4;
using V3 = CoopLocalHeld::V3;

// (review 1 B2: the lock and the trace are OFF unless set; the lock's sub-switches only matter with the lock on)
struct Switches {
    bool on = false;        // LICHII_COOP_LOCAL_HAND_LOCK=1: on. Unset or 0: off (RC2's regrip alone, no new line)
    bool stow = true;       // LICHII_COOP_LOCAL_HAND_LOCK_STOW=0: a piece at her Player's belt is left as RC2
    bool identity = true;   // LICHII_COOP_LOCAL_HAND_LOCK_IDENTITY=0: no hand-bone grip before any grip is known
    bool far = false;       // LICHII_COOP_LOCAL_HAND_LOCK_FAR=1: the regrip's 1 m bad read is put too (else left, RC2)
    bool log = true;        // LICHII_COOP_LOCAL_HAND_LOCK_LOG=0: no lock lines (the trace has its own switch)
    bool trace = false;     // LICHII_COOP_LOCAL_HAND_TRACE=1: the per-frame measure (never writes; works lock on or off)
    std::string trace_anims = "WeaponEquip,CutS1";   // LICHII_COOP_LOCAL_HAND_TRACE_ANIMS: parts of animation names, or *
    int trace_most = 4000;  // LICHII_COOP_LOCAL_HAND_TRACE_MOST: trace lines in a session at most
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        const auto set = [&](const char* n) {   // (opt-in: set to anything but empty or 0)
            const char* v = get(n);
            return v != nullptr && v[0] != 0 && std::strcmp(v, "0") != 0;
        };
        Switches s;
        s.on = set("LICHII_COOP_LOCAL_HAND_LOCK");
        s.stow = !off("LICHII_COOP_LOCAL_HAND_LOCK_STOW");
        s.identity = !off("LICHII_COOP_LOCAL_HAND_LOCK_IDENTITY");
        s.far = set("LICHII_COOP_LOCAL_HAND_LOCK_FAR");
        s.log = !off("LICHII_COOP_LOCAL_HAND_LOCK_LOG");
        s.trace = set("LICHII_COOP_LOCAL_HAND_TRACE");
        if (const char* v = get("LICHII_COOP_LOCAL_HAND_TRACE_ANIMS"); v != nullptr && v[0] != 0) s.trace_anims = v;
        if (const char* v = get("LICHII_COOP_LOCAL_HAND_TRACE_MOST"); v != nullptr && v[0] != 0) {
            char* end = nullptr;
            const long n = std::strtol(v, &end, 10);
            if (end != v && n >= 0 && n <= 1000000) s.trace_most = static_cast<int>(n);
        }
        return s;
    }
};

// The trace's animations: `list` is comma-separated parts of names ("*": every animation).
inline bool TracedAnim(std::string_view list, std::string_view anim) {
    std::size_t at = 0;
    while (at <= list.size()) {
        const std::size_t comma = list.find(',', at);
        const std::string_view part = list.substr(at, comma == std::string_view::npos ? std::string_view::npos : comma - at);
        if (part == "*") return true;
        if (!part.empty() && anim.find(part) != std::string_view::npos) return true;
        if (comma == std::string_view::npos) break;
        at = comma + 1;
    }
    return false;
}
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// The bones, as coop_local_gear_game.cpp's kBones: 0 Weapon_L, 1 Weapon_R, 2 Pod_A, 3 Ph_ArmStrap.
inline constexpr std::size_t kBoneCount = 4;
inline constexpr int kFirstStow = 2;
inline bool IsHand(int b) { return b == 0 || b == 1; }

inline constexpr float kOnBone = CoopLocalHeld::kOnBone;   // 0.15: a root / actor this near a bone is on it
inline constexpr float kLearn = CoopLocalHeld::kLearn;     // 0.06: a root this near is a true grip
inline constexpr float kAt = 0.02f;                        // her copy this near its target: nothing written
inline constexpr float kGripReach = 0.30f;                 // a grip putting the root further from its bone: a bad grip
inline constexpr float kSpan = 0.60f;                      // an entry of her copy this far from its root: a bad read
inline constexpr std::uint64_t kKeepMs = 500;              // the last hand kept this long, in real time (review 1 B2)
inline constexpr float kKeepReach = 0.25f;                  // ... and only while her Player's piece is this near it

// One frame's reads. Bone entries are world entries of each body's own array (its own frame); true places are the
// bones' world places (coop_local_gear.h TruePlace) for comparing against an actor's place.
struct In {
    std::array<M4, kBoneCount> player_bone{};
    std::array<V3, kBoneCount> player_true{};
    std::array<bool, kBoneCount> player_have{};
    std::array<M4, kBoneCount> her_bone{};
    std::array<V3, kBoneCount> her_true{};
    std::array<bool, kBoneCount> her_have{};
    M4 player_root{};           // her Player's piece, entry 0 of its world array
    bool player_root_ok = false;
    V3 player_actor{};          // her Player's piece's actor place
    bool player_actor_ok = false;
    M4 copy_root{};             // her copy, entry 0
    std::uint64_t now_ms = 0;   // the game's clock of this frame (the kept hand runs out in real time)
    bool regrip_bad_read = false;   // the regrip said "more than 1 m from her hand (a bad read, left alone)"
};

enum class Anchor : std::uint8_t { none, hand_root, hand_actor, hand_trail, hand_kept, stow };
enum class GripFrom : std::uint8_t { her_kept, player_now, player_kept, identity, stow_now };
enum class No : std::uint8_t { ok, at_target, no_anchor, no_her_bone, no_grip, bad_grip, regrip_bad_read };

struct Plan {
    int bone = 0;
    Anchor anchor = Anchor::none;
    GripFrom from = GripFrom::her_kept;
    M4 root{};      // her copy's new entry 0 (her array's frame)
    float off = 0;  // her copy's root from that new root, before
};

// What is known of this piece's grips: her own copy's (learned from the game's drawing of it) and her Player's.
struct Kept {
    std::array<std::optional<M4>, 2> her{};      // her copy in her hand bone's frame, per hand
    std::array<std::optional<M4>, 2> player{};   // her Player's piece in its hand bone's frame, per hand (the caller
                                                 // copies coop_local_held.h's GripMemo in each frame)
    int last_hand = -1;                          // the hand of the last frame a hand was found, -1 none
    std::uint64_t last_hand_ms = 0;              // that frame's clock
};

inline float Dist(const V3& a, const V3& b) { return CoopLocalHeld::Dist(a, b); }
inline V3 PlaceOf(const M4& m) { return CoopLocalHeld::PlaceOf(m); }
inline bool Finite(const M4& m) { return CoopLocalHeld::Finite(m); }
inline bool Finite(const V3& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

// The nearest of `bones` (indices) to `p` within `reach`, -1 none.
inline int NearestOf(const V3& p, const std::array<V3, kBoneCount>& at, const std::array<bool, kBoneCount>& have,
                     std::initializer_list<int> bones, float reach, float* got = nullptr) {
    int best = -1;
    float d = reach;
    for (const int b : bones) {
        const auto i = static_cast<std::size_t>(b);
        if (!have[i]) continue;
        const float e = Dist(p, at[i]);
        if (std::isfinite(e) && e <= d) d = e, best = b;
    }
    if (got) *got = d;
    return best;
}

inline std::array<V3, kBoneCount> ArrayPlaces(const std::array<M4, kBoneCount>& m) {
    std::array<V3, kBoneCount> a{};
    for (std::size_t i = 0; i < kBoneCount; ++i) a[i] = PlaceOf(m[i]);
    return a;
}

// The hand her Player's piece is in THIS frame (no kept hand): its root on a hand bone (within kLearn), its actor on
// a hand (true places, within kOnBone), its root trailing a hand (within kOnBone). -1 none.
inline int LiveHand(const In& in, Anchor* how = nullptr) {
    const auto player_array = ArrayPlaces(in.player_bone);
    const auto say = [&](Anchor a, int h) {
        if (how) *how = a;
        return h;
    };
    if (in.player_root_ok)
        if (const int h = NearestOf(PlaceOf(in.player_root), player_array, in.player_have, {0, 1}, kLearn); h >= 0)
            return say(Anchor::hand_root, h);
    if (in.player_actor_ok)
        if (const int h = NearestOf(in.player_actor, in.player_true, in.player_have, {0, 1}, kOnBone); h >= 0)
            return say(Anchor::hand_actor, h);
    if (in.player_root_ok)
        if (const int h = NearestOf(PlaceOf(in.player_root), player_array, in.player_have, {0, 1}, kOnBone); h >= 0)
            return say(Anchor::hand_trail, h);
    return say(Anchor::none, -1);
}

// The kept hand still holds: found within kKeepMs (real time, not calls: a piece not reached for a while has run out),
// and her Player's piece (its root or its actor) still within kKeepReach of that hand of her Player's. A thrown
// boomerang or a piece put away to her back is further: not kept.
inline bool KeptHandHolds(const In& in, const Kept& kept) {
    if (!IsHand(kept.last_hand) || in.now_ms < kept.last_hand_ms || in.now_ms - kept.last_hand_ms > kKeepMs) return false;
    const auto h = static_cast<std::size_t>(kept.last_hand);
    if (!in.player_have[h]) return false;
    const bool root = in.player_root_ok && Dist(PlaceOf(in.player_root), PlaceOf(in.player_bone[h])) <= kKeepReach;
    const bool actor = in.player_actor_ok && Dist(in.player_actor, in.player_true[h]) <= kKeepReach;
    return root || actor;
}

// Where her Player's piece is held this frame: a hand (first), else a stow bone (with `stow`: its root on that bone,
// and its actor, when on a belt bone at all, on the same one), else the kept hand (KeptHandHolds).
inline Anchor FindAnchor(const In& in, const Kept& kept, bool stow, int* bone) {
    Anchor how = Anchor::none;
    *bone = LiveHand(in, &how);
    if (*bone >= 0) return how;
    if (stow && in.player_root_ok) {
        const int r = NearestOf(PlaceOf(in.player_root), ArrayPlaces(in.player_bone), in.player_have, {2, 3}, kOnBone);
        const int a = in.player_actor_ok ? NearestOf(in.player_actor, in.player_true, in.player_have, {2, 3}, kOnBone) : -1;
        if (r >= 0 && (a < 0 || a == r)) return *bone = r, Anchor::stow;
    }
    if (KeptHandHolds(in, kept)) return *bone = kept.last_hand, Anchor::hand_kept;
    *bone = -1;
    return Anchor::none;
}

// The identity grip (the piece's root on the bone, the bone's own turn): only the 3x3 and place of the bone are used.
inline M4 Identity() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; }

// The plan of one frame: where her copy goes, or why it is left. `sw` the switches; `kept` this piece's grips.
inline std::optional<Plan> PlanLock(const In& in, const Kept& kept, const Switches& sw, No* why = nullptr) {
    const auto no = [&](No w) -> std::optional<Plan> {
        if (why) *why = w;
        return std::nullopt;
    };
    if (in.regrip_bad_read && !sw.far) return no(No::regrip_bad_read);   // (RC2's guard kept, review 1 B2)
    if (!Finite(in.copy_root)) return no(No::bad_grip);
    Plan p;
    p.anchor = FindAnchor(in, kept, sw.stow, &p.bone);
    if (p.anchor == Anchor::none || p.bone < 0) return no(No::no_anchor);
    const auto b = static_cast<std::size_t>(p.bone);
    if (!in.her_have[b] || !Finite(in.her_bone[b])) return no(No::no_her_bone);
    std::optional<M4> grip;
    if (IsHand(p.bone)) {
        const auto h = static_cast<std::size_t>(p.bone);
        if (kept.her[h]) {
            grip = kept.her[h], p.from = GripFrom::her_kept;
        } else if (p.anchor == Anchor::hand_root && in.player_have[h]) {
            grip = CoopLocalHeld::GripOf(in.player_root, in.player_bone[h]), p.from = GripFrom::player_now;
        }
        if (!grip && kept.player[h]) grip = kept.player[h], p.from = GripFrom::player_kept;
        if (!grip && sw.identity) grip = Identity(), p.from = GripFrom::identity;
    } else if (in.player_have[b] && in.player_root_ok) {
        grip = CoopLocalHeld::GripOf(in.player_root, in.player_bone[b]), p.from = GripFrom::stow_now;
    }
    if (!grip) return no(No::no_grip);
    const auto root = CoopLocalHeld::OnHand(*grip, in.her_bone[b]);
    if (!root || !(Dist(PlaceOf(*root), PlaceOf(in.her_bone[b])) <= kGripReach)) return no(No::bad_grip);
    p.root = *root;
    p.off = Dist(PlaceOf(in.copy_root), PlaceOf(p.root));
    if (!std::isfinite(p.off)) return no(No::bad_grip);
    if (p.off <= kAt) return no(No::at_target);
    if (why) *why = No::ok;
    return p;
}

// Her copy's whole array moved with its root onto `root`; every entry checked (kSpan from the new root). A copy
// whose root cannot be inverted is written only when it is a single entry (then the root alone).
inline std::optional<std::vector<M4>> Place(const std::vector<M4>& copy, const M4& root) {
    if (copy.empty() || !Finite(root)) return std::nullopt;
    for (const M4& m : copy)
        if (!Finite(m)) return std::nullopt;
    std::optional<std::vector<M4>> out = CoopLocalHeld::Regrip(copy, root);
    if (!out && copy.size() == 1) {
        M4 m = root;
        m[3] = copy[0][3], m[7] = copy[0][7], m[11] = copy[0][11], m[15] = copy[0][15];
        out = std::vector<M4>{m};
    }
    if (!out) return std::nullopt;
    const V3 at = PlaceOf(root);
    for (const M4& m : *out)
        if (!Finite(m) || !(Dist(PlaceOf(m), at) <= kSpan)) return std::nullopt;
    return out;
}

// Her copy's actor place: her bone's true place plus the new root's step from that bone (both in her array's frame).
inline std::optional<V3> ActorPlace(const In& in, const Plan& p) {
    const auto b = static_cast<std::size_t>(p.bone);
    const V3 bone = PlaceOf(in.her_bone[b]), root = PlaceOf(p.root);
    const V3 at{in.her_true[b][0] + root[0] - bone[0], in.her_true[b][1] + root[1] - bone[1], in.her_true[b][2] + root[2] - bone[2]};
    if (!Finite(at) || !(Dist(at, in.her_true[b]) <= kGripReach)) return std::nullopt;
    return at;
}

// After a frame (before any write of ours): the kept hand (`hand_found`: LiveHand of this frame; a kept hand that no
// longer holds is dropped, so it never comes back) and her own copy's grip, learned while it sits on her hand where
// the game drew it (the regrip found it in the right hand: `in_her_hand`, its root within kLearn of that hand, and
// that hand the one her Player holds it in when known).
inline void AfterFrame(Kept& kept, const In& in, int hand_found, bool in_her_hand) {
    if (IsHand(hand_found)) {
        kept.last_hand = hand_found, kept.last_hand_ms = in.now_ms;
    } else if (IsHand(kept.last_hand) && !KeptHandHolds(in, kept)) {
        kept.last_hand = -1;
    }
    if (!in_her_hand) return;
    for (int h = 0; h < 2; ++h) {
        const auto i = static_cast<std::size_t>(h);
        if (!in.her_have[i] || !(Dist(PlaceOf(in.copy_root), PlaceOf(in.her_bone[i])) <= kLearn)) continue;
        if (IsHand(hand_found) && hand_found != h) continue;   // (only the hand her Player holds it in)
        if (const auto g = CoopLocalHeld::GripOf(in.copy_root, in.her_bone[i])) kept.her[i] = *g;
    }
}

// The kept grips of each (seat, piece name): a small table (pieces come and go; the oldest goes first).
class Memory {
public:
    Kept& Of(int seat, std::string_view name) {
        for (Row& r : rows_)
            if (r.seat == seat && r.name == name) return r.kept;
        if (rows_.size() >= 24) rows_.erase(rows_.begin());
        rows_.push_back(Row{seat, std::string(name), {}});
        return rows_.back().kept;
    }
    void ForgetSeat(int seat) {
        std::vector<Row> keep;
        for (Row& r : rows_)
            if (r.seat != seat) keep.push_back(std::move(r));
        rows_ = std::move(keep);
    }
    std::size_t Size() const { return rows_.size(); }

private:
    struct Row {
        int seat = 0;
        std::string name;
        Kept kept;
    };
    std::vector<Row> rows_;
};

inline const char* Text(Anchor a) {
    switch (a) {
    case Anchor::none: return "none";
    case Anchor::hand_root: return "her Player's piece on that hand";
    case Anchor::hand_actor: return "her Player's piece's actor on that hand";
    case Anchor::hand_trail: return "her Player's piece trailing that hand";
    case Anchor::hand_kept: return "the hand of the last frames";
    case Anchor::stow: return "her Player's piece at that belt bone";
    }
    return "";
}
inline const char* Text(GripFrom f) {
    switch (f) {
    case GripFrom::her_kept: return "her copy's own grip as the game drew it";
    case GripFrom::player_now: return "her Player's grip of this frame";
    case GripFrom::player_kept: return "her Player's kept grip";
    case GripFrom::identity: return "the hand bone itself (no grip known yet)";
    case GripFrom::stow_now: return "her Player's place on that bone";
    }
    return "";
}
inline const char* Text(No w) {
    switch (w) {
    case No::ok: return "ok";
    case No::at_target: return "already there";
    case No::no_anchor: return "her Player's piece is at no hand or belt bone (left)";
    case No::no_her_bone: return "her bone was not read (left)";
    case No::no_grip: return "no grip known (left)";
    case No::bad_grip: return "a bad read (left)";
    case No::regrip_bad_read: return "the regrip's 1 m bad read (left, as RC2)";
    }
    return "";
}

// What the lock and the regrip did with one seat's pieces (review 1 B3: the frames the regrip found her copy in her
// hand, or put it itself, are counted as well, so a round can tell "fixed" from "there was nothing to fix").
enum class Event : std::uint8_t { put, there, left, would_put, in_hand, regrip_put };
inline constexpr std::size_t kEvents = 6;
struct Counts {
    std::array<std::uint64_t, kEvents> n{};
    std::uint64_t line_ms = 0;
    bool fresh = false;   // something counted since the last line
    void Add(Event e) {
        ++n[static_cast<std::size_t>(e)];
        fresh = true;
    }
    std::uint64_t Of(Event e) const { return n[static_cast<std::size_t>(e)]; }
    // The line every 5 s while anything is counted ("" when not due). `player`: as shown (2 for player 2).
    std::string Line(int player, std::uint64_t now_ms) {
        if (!fresh || (line_ms != 0 && now_ms - line_ms < 5000)) return {};
        line_ms = now_ms == 0 ? 1 : now_ms, fresh = false;
        return "player " + std::to_string(player) + ": hand lock: " + std::to_string(Of(Event::put)) + " frames put, " +
               std::to_string(Of(Event::there)) + " already there, " + std::to_string(Of(Event::left)) + " left, " +
               std::to_string(Of(Event::would_put)) + " would be put (lock off), " + std::to_string(Of(Event::in_hand)) +
               " found in her hand by the regrip, " + std::to_string(Of(Event::regrip_put)) + " put by the regrip";
    }
};

// One frame's measure (the trace): her copy's root to her Weapon_L / Weapon_R (her array's frame), her Weapon_L to her
// Player's Weapon_L (true places: the two bodies' pose gap, the attach line's "hands L"), her Player's piece's root to
// its nearest hand bone (its array's frame). -1: not read.
struct Measure {
    float copy_l = -1, copy_r = -1, hands_l = -1, piece_hand = -1;
    int piece_hand_bone = -1;
};
inline Measure MeasureOf(const In& in) {
    Measure m;
    const bool copy_ok = Finite(in.copy_root);
    if (copy_ok && in.her_have[0]) m.copy_l = Dist(PlaceOf(in.copy_root), PlaceOf(in.her_bone[0]));
    if (copy_ok && in.her_have[1]) m.copy_r = Dist(PlaceOf(in.copy_root), PlaceOf(in.her_bone[1]));
    if (in.her_have[0] && in.player_have[0]) m.hands_l = Dist(in.her_true[0], in.player_true[0]);
    if (in.player_root_ok)
        for (int h = 0; h < 2; ++h) {
            const auto i = static_cast<std::size_t>(h);
            if (!in.player_have[i]) continue;
            const float d = Dist(PlaceOf(in.player_root), PlaceOf(in.player_bone[i]));
            if (std::isfinite(d) && (m.piece_hand < 0 || d < m.piece_hand)) m.piece_hand = d, m.piece_hand_bone = h;
        }
    return m;
}

// The wall clock, ms since 1970 (steps.txt and a clip's start are wall times).
inline std::uint64_t WallMs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

// The trace line. `seq`: this seat's trace count (a gap in `now_ms` with no line: a frame the regrip did not reach
// this piece). `wall_ms`: the wall clock (ms since 1970), to match a clip's frames and steps.txt's times.
struct TraceIn {
    int player = 0;   // as shown (2 for player 2)
    std::uint64_t seq = 0, now_ms = 0, wall_ms = 0;
    std::string_view piece, anim, regrip, lock;
    Measure m;
};
inline std::string TraceLine(const TraceIn& t) {
    static constexpr std::array<const char*, 2> kHand{"L", "R"};
    char text[600];
    std::snprintf(text, sizeof text,
                  "player %d hand trace #%llu t %llu wall %llu '%.*s' anim '%.*s' regrip %.*s copy-L %.3f copy-R %.3f "
                  "herL-playerL %.3f piece-hand %.3f %s lock %.*s",
                  t.player, static_cast<unsigned long long>(t.seq), static_cast<unsigned long long>(t.now_ms),
                  static_cast<unsigned long long>(t.wall_ms), static_cast<int>(t.piece.size()), t.piece.data(),
                  static_cast<int>(t.anim.size()), t.anim.data(), static_cast<int>(t.regrip.size()), t.regrip.data(),
                  static_cast<double>(t.m.copy_l), static_cast<double>(t.m.copy_r), static_cast<double>(t.m.hands_l),
                  static_cast<double>(t.m.piece_hand), IsHand(t.m.piece_hand_bone) ? kHand[static_cast<std::size_t>(t.m.piece_hand_bone)] : "-",
                  static_cast<int>(t.lock.size()), t.lock.data());
    return text;
}

}  // namespace CoopLocalHandLock
