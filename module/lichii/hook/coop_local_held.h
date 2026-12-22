// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: what Saria holds in her hands, round 3 (Coop-v3/SARIA-ITEMS.md, items 3 to 5). Credit: ChaoticSPARTAN1.
//
// Round saa2 found three things the gear stream (coop_local_gear.h) left:
//   H1 the hammer sat 0.556 m off her hand. Her puppet's copy of it is bound to her Weapon_L (the debug `slots` line:
//      bind 'Weapon_L'), her Player's to its Weapon_R. The game picks the bone for her actor; nothing of ours binds
//      it. Fix (LICHII_COOP_LOCAL_REGRIP=0: off): after the pose write, a copy in hand whose Player's piece is in
//      the OTHER hand is put in that hand: each of its skeleton's world matrices is taken through
//      (her Player's piece in its hand bone's frame) onto HER same hand bone, the grip her Player's piece has. Only
//      for a copy that sits at her other hand (the frames check out) and a Player's piece that sits on its bone.
//   H2 the sword in her hand during the hammer swing. The hammer is two-handed (Link puts the sword away for it); her
//      puppet's sword followed her Player's drawn bits. While a two-handed piece (the hammer) is wanted in hand, the
//      sword slot is wanted away (Director::Hold). LICHII_COOP_PUPPET_TWO_HANDED=0: off.
//   H3 the hookshot / longshot, bombs and nuts in no still. The hookshot is her Player's own piece, carried to her
//      hand (gear F7, "d 0.000"), but its model was hidden: `model mask 0x80` (our reason bit) in the carry line, so
//      the probe's numbers said "in hand" for a piece nobody could see. Bombs and nuts are her Player's own too (no
//      copy on her puppet) and were hidden with her Player's pieces. Fix (LICHII_COOP_LOCAL_HELD_SHOW=0: off): the
//      pieces her puppet has no copy of are never hidden, and our bit is taken off them while they are present (a
//      piece actor the game used again may still carry it). Bombs and nuts are also carried to her hand like the
//      hookshot (LICHII_COOP_LOCAL_HELD_CARRY=0: off). The probe says `hidden 1` for a carried piece that is not
//      drawn (attach-report.py's `free` form), so the metric can no longer pass an invisible piece.
//
// RC2 (stream rc2-holds, Coop-v3/ROUND3.md items 3 to 5, rounds saa5 / sak9):
//   H1b the hammer still 0.599 m off her hand (attach median, 46 readings). Each FLAG frame of saa5 is a frame the
//      regrip left alone: "her Player's piece is not on a hand bone" (anim Move / Brake) or "her copy is not at her
//      other hand". While her Player runs, its piece's skeleton root sits more than kOnBone from its hand bone (the
//      piece's world matrices trail the hand by about a frame) although its actor sits on the bone (src d 0.000).
//      Fix (LICHII_COOP_LOCAL_GRIP_MEMO=0: off): the grip (the piece in its hand bone's frame) is learned on frames
//      where the root sits within kLearn of the bone, kept per piece and hand (GripMemo), and used on the frames
//      the bones do not show it; the hand then comes from the piece's actor (on its bone). Her copy is put in that
//      hand wherever it is (up to kFarCopy), not only from her other hand.
//   H3b the hookshot drawn turned away from her hand (attach: ang up to 90.6 deg, `LockOnTurn` with her hands
//      0.15 to 0.24 m off her Player's): it was carried by place alone. Hooks are now carried with her hand's turn
//      (gear's `full` carry for the hookshot / longshot only; LICHII_COOP_LOCAL_HOOK_TURN=0: place alone again).
//   H3c bombs, bombchus and nuts are never in her Player's hand slots or armor links (saa5 / sak9 HeldList): they
//      are actors of their own (Item_Bomb, Item_Bombchu, Item_DekuNut, coop_projectiles.cpp). While her Player's
//      animation may hold one (AnimMayHold), the actor list is walked for the nearest such actor within kHandReach
//      of her Player's hand bones; it is carried to her hand, our hide bit kept off, and named in the probe
//      (LICHII_COOP_LOCAL_THROWN_FIND=0: off). NOTE: in saa5 / sak9 no bomb was ever taken out (her Player's anim
//      stayed Wait / Move / CutS1, no Lift); that part is the round's (BUILD-READY.md).
//   Review fixes (rc2-holds REVIEW.md): B1 with LICHII_COOP_LOCAL_GRIP_MEMO=0 PlanGrip2 IS round 3's PlanGrip (copy at
//      her other hand, both her hands read, no 1 m widening) and her Player's piece is read without its place, as in
//      round 3. B2 only a thing pinned at her Player's hand (kThrownPin, LICHII_COOP_LOCAL_THROWN_PIN) is taken; it
//      is carried only on hold animations (AnimHolds) on frames the game moved it, never again once let go
//      (ThrownGate), so a thrown bomb or nut is never moved in flight. B3 a thing as near or nearer to another
//      Player's hands (player 1's Link, another seat's Player) is never hers (PickThrown `others`).
//
// Standard C++ only, tested in tests/lichii/local_held_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace CoopLocalHeld {

using M4 = std::array<float, 16>;   // a skeleton world entry: rows, p' = p * M, the place in [12..14]
using V3 = std::array<float, 3>;

struct Switches {
    bool regrip = true;       // H1  LICHII_COOP_LOCAL_REGRIP=0
    bool two_handed = true;   // H2  LICHII_COOP_PUPPET_TWO_HANDED=0
    bool show = true;         // H3  LICHII_COOP_LOCAL_HELD_SHOW=0
    bool carry = true;        // H3  LICHII_COOP_LOCAL_HELD_CARRY=0 (bombs and nuts; the hookshot keeps gear's own switch)
    bool grip_memo = true;    // H1b LICHII_COOP_LOCAL_GRIP_MEMO=0
    bool hook_turn = true;    // H3b LICHII_COOP_LOCAL_HOOK_TURN=0
    bool thrown_find = true;  // H3c LICHII_COOP_LOCAL_THROWN_FIND=0
    float thrown_pin = 0.12f; // H3c LICHII_COOP_LOCAL_THROWN_PIN=<metres> 0.04..0.15 (review B2; kThrownPin)
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        Switches s;
        s.regrip = !off("LICHII_COOP_LOCAL_REGRIP");
        s.two_handed = !off("LICHII_COOP_PUPPET_TWO_HANDED");
        s.show = !off("LICHII_COOP_LOCAL_HELD_SHOW");
        s.carry = !off("LICHII_COOP_LOCAL_HELD_CARRY");
        s.grip_memo = !off("LICHII_COOP_LOCAL_GRIP_MEMO");
        s.hook_turn = !off("LICHII_COOP_LOCAL_HOOK_TURN");
        s.thrown_find = !off("LICHII_COOP_LOCAL_THROWN_FIND");
        if (const char* v = get("LICHII_COOP_LOCAL_THROWN_PIN"); v != nullptr && *v != 0) {
            char* end = nullptr;
            const float m = std::strtof(v, &end);
            if (end != v && std::isfinite(m)) s.thrown_pin = std::clamp(m, 0.04f, 0.15f);
        }
        return s;
    }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

inline bool Has(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }

// The hookshot and longshot (never worn on a puppet, issue 232; CoopPuppet::GearIsUnsafe's names).
inline bool IsHook(std::string_view name) { return Has(name, "Hookshot") || Has(name, "Longshot"); }
// Move the original stick for contact with torches and webs. Only the puppet's
// copy draws reliably. The hidden Player can suppress a bound model even with
// its own hide mask clear and all its draw units open.
inline bool IsStick(std::string_view name) {
    return name == "Weapon_DekuStick" || name == "Weapon_Sword_DekuStick";
}
// A bomb, a bombchu or a Deku nut her Player holds (its bags are not pieces in a hand).
inline bool IsThrown(std::string_view name) {
    if (Has(name, "Bag")) return false;
    return Has(name, "Bomb") || Has(name, "Nut");
}
// H3: her Player's own piece is what is seen of it (her puppet has no copy): never hidden.
inline bool ShownByPlayer(const Switches& sw, std::string_view name) {
    return IsHook(name) || (sw.show && IsThrown(name));
}
// H3: her Player's own piece carried to her hand after the pose (the hookshot by gear's switch, the rest by ours).
inline bool CarriedToHer(const Switches& sw, std::string_view name, bool hook_carry_on) {
    return IsHook(name) ? hook_carry_on : sw.carry && (IsStick(name) || IsThrown(name));
}

// H2: a piece that takes both hands (Megaton Hammer, Biggoron's Sword, Giant's Knife).
inline bool TwoHanded(std::string_view name) {
    return Has(name, "Hammer") || Has(name, "Biggoron") || Has(name, "Giant");
}
inline bool IsSword(std::string_view name) { return name.starts_with("Weapon_Sword_"); }
inline bool IsShield(std::string_view name) { return name.starts_with("Weapon_Shield_"); }
// Director::Hold: whether a slot's piece is wanted away because a two-handed piece is wanted in hand. `in_hand` the
// pieces wanted in hand this frame (by their drawn bits).
inline bool AwayForTwoHanded(const Switches& sw, std::string_view piece, const std::vector<std::string>& in_hand) {
    if (!sw.two_handed || TwoHanded(piece) || (!IsSword(piece) && !IsShield(piece))) return false;
    for (const std::string& n : in_hand)
        if (TwoHanded(n)) return true;
    return false;
}

// --- H1: the grip ---------------------------------------------------------------------------------------------------
// Affine maths on world entries: the 3x3 in [0..2], [4..6], [8..10], the place in [12..14]; [3], [7], [11], [15] are
// left as the target entry has them.
inline V3 PlaceOf(const M4& m) { return {m[12], m[13], m[14]}; }
inline float Dist(const V3& a, const V3& b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
inline bool Finite(const M4& m) {
    for (float v : m)
        if (!std::isfinite(v)) return false;
    return true;
}
// a * b (first a, then b), affine.
inline M4 Mul(const M4& a, const M4& b) {
    M4 c{};
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) c[r * 4 + k] = a[r * 4] * b[k] + a[r * 4 + 1] * b[4 + k] + a[r * 4 + 2] * b[8 + k];
    for (int k = 0; k < 3; k++) c[12 + k] = a[12] * b[k] + a[13] * b[4 + k] + a[14] * b[8 + k] + b[12 + k];
    c[3] = c[7] = c[11] = 0.0f, c[15] = 1.0f;
    return c;
}
// The inverse of an affine entry (none: flat).
inline std::optional<M4> Inverse(const M4& m) {
    const float a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (!std::isfinite(det) || std::fabs(det) < 1e-12f) return std::nullopt;
    const float k = 1.0f / det;
    M4 r{};
    r[0] = (e * i - f * h) * k, r[1] = (c * h - b * i) * k, r[2] = (b * f - c * e) * k;
    r[4] = (f * g - d * i) * k, r[5] = (a * i - c * g) * k, r[6] = (c * d - a * f) * k;
    r[8] = (d * h - e * g) * k, r[9] = (b * g - a * h) * k, r[10] = (a * e - b * d) * k;
    for (int col = 0; col < 3; col++) r[12 + col] = -(m[12] * r[col] + m[13] * r[4 + col] + m[14] * r[8 + col]);
    r[15] = 1.0f;
    return r;
}

// A copy in hand is in the wrong hand: her Player's piece sits on its hand bone `hand` (within kOnBone), her copy is
// not on HER `hand` (further than kOff) but on her other hand bone (within kOnBone). Each body's places are in its
// own array's frame (a piece's array is kept in its owner's frame), so only distances inside one body are compared.
inline constexpr float kOnBone = 0.15f;
inline constexpr float kOff = 0.10f;
struct GripIn {
    V3 player_piece{};              // her Player's piece, entry 0 of its world array
    std::array<V3, 2> player_hand{};   // her Player's Weapon_L, Weapon_R
    std::array<bool, 2> player_have{};
    V3 copy{};                      // her copy, entry 0
    std::array<V3, 2> her_hand{};
    std::array<bool, 2> her_have{};
};
enum class GripNo : std::uint8_t { ok, not_in_hand, right_hand, not_at_other_hand };
struct GripPlan {
    int hand = 0;   // 0 Weapon_L, 1 Weapon_R: the hand her Player holds it in, and the one her copy goes to
    float off = 0;  // her copy from that hand of hers, before
};
inline std::optional<GripPlan> PlanGrip(const GripIn& in, GripNo* why = nullptr) {
    const auto no = [&](GripNo w) -> std::optional<GripPlan> {
        if (why) *why = w;
        return std::nullopt;
    };
    int hand = -1;
    float best = kOnBone;
    for (int h = 0; h < 2; h++)
        if (in.player_have[static_cast<std::size_t>(h)]) {
            const float d = Dist(in.player_piece, in.player_hand[static_cast<std::size_t>(h)]);
            if (d <= best) best = d, hand = h;
        }
    if (hand < 0) return no(GripNo::not_in_hand);
    const auto x = static_cast<std::size_t>(hand), other = static_cast<std::size_t>(1 - hand);
    if (!in.her_have[x] || !in.her_have[other]) return no(GripNo::not_at_other_hand);
    const float off = Dist(in.copy, in.her_hand[x]);
    if (off <= kOff) return no(GripNo::right_hand);
    if (Dist(in.copy, in.her_hand[other]) > kOnBone) return no(GripNo::not_at_other_hand);
    if (why) *why = GripNo::ok;
    return GripPlan{hand, off};
}
inline const char* Text(GripNo w) {
    switch (w) {
    case GripNo::ok: return "ok";
    case GripNo::not_in_hand: return "her Player's piece is not on a hand bone";
    case GripNo::right_hand: return "her copy is in the right hand already";
    case GripNo::not_at_other_hand: return "her copy is not at her other hand (left alone)";
    }
    return "";
}
// The copy's new root entry: her Player's piece in its hand bone's frame, put on her hand bone.
inline std::optional<M4> GripRoot(const M4& player_piece, const M4& player_hand, const M4& her_hand) {
    const auto inv = Inverse(player_hand);
    if (!inv) return std::nullopt;
    const M4 r = Mul(Mul(player_piece, *inv), her_hand);
    return Finite(r) ? std::optional<M4>(r) : std::nullopt;
}
// Every entry of the copy's array moved with its root: m * inverse(old root) * new root (the copy keeps its own shape).
inline std::optional<std::vector<M4>> Regrip(const std::vector<M4>& copy, const M4& new_root) {
    if (copy.empty()) return std::nullopt;
    const auto inv = Inverse(copy[0]);
    if (!inv) return std::nullopt;
    const M4 step = Mul(*inv, new_root);
    std::vector<M4> out(copy.size());
    for (std::size_t i = 0; i < copy.size(); i++) {
        M4 m = Mul(copy[i], step);
        m[3] = copy[i][3], m[7] = copy[i][7], m[11] = copy[i][11], m[15] = copy[i][15];
        if (!Finite(m)) return std::nullopt;
        out[i] = m;
    }
    return out;
}

// --- RC2 H1b: the grip memo ------------------------------------------------------------------------------------------
inline constexpr float kLearn = 0.06f;    // a root this near its hand bone is a true grip (learned)
inline constexpr float kFarCopy = 1.0f;   // her copy further from her hand than this: a bad read, left alone

// The piece in its hand bone's frame (none: a flat hand entry).
inline std::optional<M4> GripOf(const M4& player_piece, const M4& player_hand) {
    const auto inv = Inverse(player_hand);
    if (!inv) return std::nullopt;
    const M4 g = Mul(player_piece, *inv);
    return Finite(g) ? std::optional<M4>(g) : std::nullopt;
}
// That grip on her hand bone: the copy's new root.
inline std::optional<M4> OnHand(const M4& grip, const M4& her_hand) {
    const M4 r = Mul(grip, her_hand);
    return Finite(r) ? std::optional<M4>(r) : std::nullopt;
}

// The last true grip of each (piece name, hand): a held piece is rigid in its hand.
class GripMemo {
public:
    void Learn(std::string_view name, int hand, const M4& grip) {
        if (hand < 0 || hand > 1 || !Finite(grip)) return;
        for (Kept& k : kept_)
            if (k.name == name && k.hand == hand) {
                k.grip = grip;
                return;
            }
        if (kept_.size() >= 16) kept_.erase(kept_.begin());
        kept_.push_back(Kept{std::string(name), hand, grip});
    }
    std::optional<M4> Get(std::string_view name, int hand) const {
        for (const Kept& k : kept_)
            if (k.name == name && k.hand == hand) return k.grip;
        return std::nullopt;
    }
    bool Has(std::string_view name, int hand) const { return Get(name, hand).has_value(); }
    void Forget() { kept_.clear(); }
    std::size_t Size() const { return kept_.size(); }

private:
    struct Kept {
        std::string name;
        int hand = 0;
        M4 grip{};
    };
    std::vector<Kept> kept_;
};

enum class GripFrom : std::uint8_t { bones, memo };
enum class Grip2No : std::uint8_t { ok, not_in_hand, right_hand, no_her_hand, copy_too_far, not_at_other_hand };
struct Grip2Plan {
    int hand = 0;
    float off = 0;          // her copy from that hand of hers, before
    GripFrom from = GripFrom::bones;
    bool learn = false;     // the bones show a true grip this frame: learn it
};
// round 3's answer in PlanGrip2's form (the memo off: exactly PlanGrip).
inline Grip2No From(GripNo w) {
    switch (w) {
    case GripNo::ok: return Grip2No::ok;
    case GripNo::not_in_hand: return Grip2No::not_in_hand;
    case GripNo::right_hand: return Grip2No::right_hand;
    case GripNo::not_at_other_hand: return Grip2No::not_at_other_hand;
    }
    return Grip2No::not_in_hand;
}
// `actor_hand`: the hand bone her Player's piece's ACTOR sits on (within kOnBone), -1 none. `memo`: a grip is kept
// for (this piece, hand h). `memo_on`: the switch. With it off this is round 3's PlanGrip, unchanged (review B1):
// only a copy at her OTHER hand, both of her hands read, no kept grip, no 1 m widening.
inline std::optional<Grip2Plan> PlanGrip2(const GripIn& in, int actor_hand, const std::array<bool, 2>& memo, bool memo_on,
                                          Grip2No* why = nullptr) {
    const auto no = [&](Grip2No w) -> std::optional<Grip2Plan> {
        if (why) *why = w;
        return std::nullopt;
    };
    if (!memo_on) {
        GripNo old = GripNo::ok;
        const auto r = PlanGrip(in, &old);
        if (why) *why = From(old);
        if (!r) return std::nullopt;
        Grip2Plan p;
        p.hand = r->hand, p.off = r->off, p.from = GripFrom::bones, p.learn = false;
        return p;
    }
    int hand = -1;
    float best = kOnBone;
    for (int h = 0; h < 2; h++)
        if (in.player_have[static_cast<std::size_t>(h)]) {
            const float d = Dist(in.player_piece, in.player_hand[static_cast<std::size_t>(h)]);
            if (d <= best) best = d, hand = h;
        }
    Grip2Plan p;
    if (hand >= 0) {
        p.hand = hand, p.from = GripFrom::bones, p.learn = best <= kLearn;
        // (a root between kLearn and kOnBone: trailing; the kept grip is the better one when there is one)
        if (!p.learn && memo[static_cast<std::size_t>(hand)]) p.from = GripFrom::memo;
    } else if ((actor_hand == 0 || actor_hand == 1) && memo[static_cast<std::size_t>(actor_hand)]) {
        p.hand = actor_hand, p.from = GripFrom::memo;
    } else {
        return no(Grip2No::not_in_hand);
    }
    const auto x = static_cast<std::size_t>(p.hand);
    if (!in.her_have[x]) return no(Grip2No::no_her_hand);
    p.off = Dist(in.copy, in.her_hand[x]);
    if (p.off <= kOff) return no(Grip2No::right_hand);
    if (!(p.off <= kFarCopy)) return no(Grip2No::copy_too_far);
    if (why) *why = Grip2No::ok;
    return p;
}
inline const char* Text(Grip2No w) {
    switch (w) {
    case Grip2No::ok: return "ok";
    case Grip2No::not_in_hand: return "her Player's piece is not on a hand bone (and no grip is kept for it)";
    case Grip2No::right_hand: return "her copy is in the right hand already";
    case Grip2No::no_her_hand: return "her hand bone was not read";
    case Grip2No::copy_too_far: return "her copy is more than 1 m from her hand (a bad read, left alone)";
    case Grip2No::not_at_other_hand: return Text(GripNo::not_at_other_hand);
    }
    return "";
}
// The log text: with the memo off, round 3's own words (no new lines with the switch at 0).
inline const char* Text(Grip2No w, bool memo_on) {
    if (memo_on) return Text(w);
    switch (w) {
    case Grip2No::ok: return Text(GripNo::ok);
    case Grip2No::not_in_hand: return Text(GripNo::not_in_hand);
    case Grip2No::right_hand: return Text(GripNo::right_hand);
    default: return Text(GripNo::not_at_other_hand);
    }
}
// The hand bone a piece's actor sits on (true places), -1 none.
inline int ActorHand(const V3& actor, const std::array<V3, 2>& hand, const std::array<bool, 2>& have) {
    int best = -1;
    float d = kOnBone;
    for (int h = 0; h < 2; h++)
        if (have[static_cast<std::size_t>(h)]) {
            const float e = Dist(actor, hand[static_cast<std::size_t>(h)]);
            if (e <= d) d = e, best = h;
        }
    return best;
}

// --- RC2 H3b: the hookshot turned with her hand -----------------------------------------------------------------------
// Whether a carried piece goes with her hand's turn: always in gear's `full` mode, and for a hook in `move` mode
// with this switch (never in gear's `actor` or off modes).
enum class CarryMode : std::uint8_t { off, actor, move, full };
inline bool CarryTurns(const Switches& sw, CarryMode gear, std::string_view name) {
    // The stick tip needs the same rotation as the grip, including when hooks are disabled.
    return (sw.carry && IsStick(name)) || gear == CarryMode::full || (gear == CarryMode::move && sw.hook_turn && IsHook(name));
}

// --- RC2 H3c: bombs and nuts are actors of their own ------------------------------------------------------------------
// An actor of a thing her Player lifts or throws from its hand (coop_projectiles.cpp's names).
inline bool IsThrownActor(std::string_view name) { return name.starts_with("Item_") && IsThrown(name); }
// Her Player's animation may have such a thing in its hand: the actor list is walked only then.
inline bool AnimMayHold(std::string_view anim) {
    for (std::string_view w : {"Lift", "Carry", "Throw", "Bomb", "Nut", "Put", "Have"})
        if (Has(anim, w)) return true;
    return false;
}
inline constexpr float kThrownReach = 0.60f;   // (coop_local_gear.h kHandReach: the widest reach, tests only)
// Review B2: only a thing PINNED at her Player's hand is hers to carry: within this of a hand bone (or of the middle
// of both hands, a two-handed lift). LICHII_COOP_LOCAL_THROWN_PIN=<metres> (0.04 to 0.15).
inline constexpr float kThrownPin = 0.12f;
inline constexpr float kThrownGrow = 0.03f;   // its distance from the hand grew more than this in a frame: let go
// Her Player's animation HOLDS the thing (it is carried only then; Throw / Put / Nut frames: shown, never moved).
inline bool AnimHolds(std::string_view anim) {
    for (std::string_view w : {"Lift", "Carry", "Have"})
        if (Has(anim, w)) return true;
    return false;
}
// Another Player's hands (player 1's Link, another seat's Player): a thing nearer to them is never hers (review B3).
struct OtherHands {
    std::array<V3, 2> hand{};
    std::array<bool, 2> have{};
};
// The grip points of a pair of hands: 0 Weapon_L, 1 Weapon_R, 2 the middle of both (only with both read).
inline std::optional<V3> GripPoint(const std::array<V3, 2>& hand, const std::array<bool, 2>& have, int k) {
    if (k == 0 || k == 1) return have[static_cast<std::size_t>(k)] ? std::optional<V3>(hand[static_cast<std::size_t>(k)]) : std::nullopt;
    if (k == 2 && have[0] && have[1])
        return V3{(hand[0][0] + hand[1][0]) * 0.5f, (hand[0][1] + hand[1][1]) * 0.5f, (hand[0][2] + hand[1][2]) * 0.5f};
    return std::nullopt;
}
// The nearest distance from `p` to a pair of hands' grip points (infinity: none read).
inline float NearestGrip(const V3& p, const std::array<V3, 2>& hand, const std::array<bool, 2>& have) {
    float best = std::numeric_limits<float>::infinity();
    for (int k = 0; k < 3; k++)
        if (const auto g = GripPoint(hand, have, k)) {
            const float d = Dist(p, *g);
            if (std::isfinite(d) && d < best) best = d;
        }
    return best;
}
// Of the thrown actors at `at`, the nearest to one of her Player's grip points within `reach`: its index and grip
// point (0, 1, or 2 the middle). An actor as near or nearer to any of `others`' grip points is not hers (dropped).
struct ThrownPick {
    std::size_t index = 0;
    int hand = 0;   // 0 Weapon_L, 1 Weapon_R, 2 both hands (their middle)
    float d = 0;
};
inline std::optional<ThrownPick> PickThrown(const std::vector<V3>& at, const std::array<V3, 2>& hand,
                                            const std::array<bool, 2>& have, const std::vector<OtherHands>& others = {},
                                            float reach = kThrownReach) {
    std::optional<ThrownPick> best;
    for (std::size_t i = 0; i < at.size(); i++) {
        std::optional<ThrownPick> mine;
        for (int k = 0; k < 3; k++) {
            const auto g = GripPoint(hand, have, k);
            if (!g) continue;
            const float d = Dist(at[i], *g);
            if (!std::isfinite(d) || d > reach) continue;
            if (!mine || d < mine->d) mine = ThrownPick{i, k, d};
        }
        if (!mine) continue;
        bool theirs = false;
        for (const OtherHands& o : others)
            if (NearestGrip(at[i], o.hand, o.have) <= mine->d) theirs = true;
        if (theirs) continue;
        if (!best || mine->d < best->d) best = mine;
    }
    return best;
}
// Review B2: whether the picked thing is carried this frame. A thing is carried only while her Player's animation
// holds it, only on a frame the game moved it (never our own place again), and never again once it is let go: the
// first game-moved frame its distance from the hand is more than kThrownGrow past the nearest it has been (a throw,
// a put down, a slow drift too). A new actor starts again; Forget when nothing is picked.
class ThrownGate {
public:
    bool Step(std::uint64_t actor, float d, bool fresh, bool holds) {
        if (actor != actor_) {
            actor_ = actor, released_ = false, min_d_ = d;
        } else if (fresh) {
            if (d > min_d_ + kThrownGrow) released_ = true;
            if (d < min_d_) min_d_ = d;
        }
        return !released_ && fresh && holds;
    }
    void Forget() { actor_ = 0, released_ = false, min_d_ = 0; }
    bool Released() const { return released_; }

private:
    std::uint64_t actor_ = 0;
    bool released_ = false;
    float min_d_ = 0;
};

}  // namespace CoopLocalHeld
