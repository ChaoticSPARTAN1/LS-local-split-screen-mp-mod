// Tests for the hand lock and the hand trace (lichii/hook/coop_local_hand_lock.h), ledger B062 (saa6: the adult
// bottle seen "by her shoulder" from behind; not proven, both parts opt-in). Credit: ChaoticSPARTAN1.
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_hand_lock.h"

namespace {

using namespace CoopLocalHandLock;

Switches Env(const std::map<std::string, std::string>& env) {
    return Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

// A world entry: a turn about y by `deg`, a scale, a place.
M4 Entry(float deg, float scale, float x, float y, float z) {
    const float r = deg * 3.14159265f / 180.0f, c = std::cos(r) * scale, s = std::sin(r) * scale;
    return {c, 0, -s, 0, 0, scale, 0, 0, s, 0, c, 0, x, y, z, 1};
}
float Near(const V3& a, const V3& b) { return Dist(a, b); }
bool Same(const M4& a, const M4& b, float eps = 1e-4f) {
    for (std::size_t i = 0; i < 16; ++i)
        if (std::fabs(a[i] - b[i]) > eps) return false;
    return true;
}

// The saa6 scene, adult: her Player (array frame = true frame + (10, 0, 0)) and Saria (array frame = true frame,
// a slightly bigger body). Bones 0 Weapon_L, 1 Weapon_R, 2 Pod_A, 3 Ph_ArmStrap.
struct Scene {
    In in;
    V3 player_origin{10, 0, 0};
    Scene() {
        const std::array<V3, 4> player_true{V3{-0.25f, 0.85f, 0.05f}, V3{0.25f, 0.85f, 0.05f}, V3{-0.15f, 0.95f, -0.12f},
                                            V3{0.10f, 1.35f, -0.10f}};
        const std::array<V3, 4> her_true{V3{-0.27f, 0.88f, 0.06f}, V3{0.27f, 0.88f, 0.06f}, V3{-0.16f, 0.98f, -0.13f},
                                         V3{0.11f, 1.40f, -0.11f}};
        for (std::size_t b = 0; b < 4; ++b) {
            in.player_true[b] = player_true[b];
            in.player_bone[b] = Entry(30.0f * static_cast<float>(b), 1.0f, player_true[b][0] + player_origin[0],
                                      player_true[b][1] + player_origin[1], player_true[b][2] + player_origin[2]);
            in.player_have[b] = true;
            in.her_true[b] = her_true[b];
            in.her_bone[b] = Entry(30.0f * static_cast<float>(b) + 5.0f, 1.04f, her_true[b][0], her_true[b][1], her_true[b][2]);
            in.her_have[b] = true;
        }
    }
    // Her Player's piece held with `grip` on bone b (root and actor on it).
    void PlayerHolds(int b, const M4& grip) {
        const auto r = CoopLocalHeld::OnHand(grip, in.player_bone[static_cast<std::size_t>(b)]);
        REQUIRE(r);
        in.player_root = *r, in.player_root_ok = true;
        const V3 p = PlaceOf(*r);
        in.player_actor = {p[0] - player_origin[0], p[1] - player_origin[1], p[2] - player_origin[2]};
        in.player_actor_ok = true;
    }
    // Her Player's piece somewhere off every bone (the take-out frames of saa6).
    void PlayerLoose() {
        in.player_root = Entry(0, 1, 10.0f, 1.6f, 0.4f), in.player_root_ok = true;
        in.player_actor = {0.0f, 1.6f, 0.4f}, in.player_actor_ok = true;
    }
    // Her copy's root at her right shoulder (where adult-it-BottleA-1-out-a.p2.png seemed to show it).
    void CopyAtShoulder() { in.copy_root = Entry(0, 1.04f, 0.18f, 1.38f, 0.02f); }
};

const M4 kGrip = Entry(20.0f, 1.0f, 0.0f, -0.03f, 0.02f);   // a bottle's grip in its hand's frame
const Switches kOn = [] {   // (the lock asked for: LICHII_COOP_LOCAL_HAND_LOCK=1)
    Switches w;
    w.on = true;
    return w;
}();

// Her Player's piece moved by `step` (its root and its actor alike).
void Shift(In& in, const V3& step) {
    in.player_root[12] += step[0], in.player_root[13] += step[1], in.player_root[14] += step[2];
    in.player_actor = {in.player_actor[0] + step[0], in.player_actor[1] + step[1], in.player_actor[2] + step[2]};
}

}  // namespace

TEST_CASE("hand lock: switches, each its own, the lock and the trace OFF unless set") {
    const Switches d = Env({});
    CHECK_FALSE(d.on);
    CHECK_FALSE(d.trace);
    CHECK_FALSE(d.far);
    CHECK(d.stow);
    CHECK(d.identity);
    CHECK(d.log);
    CHECK(d.trace_anims == "WeaponEquip,CutS1");
    CHECK(d.trace_most == 4000);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAND_LOCK", "1"}}).on);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HAND_LOCK", "0"}}).on);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HAND_LOCK", ""}}).on);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HAND_LOCK", "1"}}).trace);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAND_TRACE", "1"}}).trace);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HAND_TRACE", "1"}}).on);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAND_LOCK_FAR", "1"}}).far);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HAND_LOCK_STOW", "0"}}).stow);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HAND_LOCK_IDENTITY", "0"}}).identity);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HAND_LOCK_LOG", "0"}}).log);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAND_TRACE_ANIMS", "*"}}).trace_anims == "*");
    CHECK(Env({{"LICHII_COOP_LOCAL_HAND_TRACE_MOST", "50"}}).trace_most == 50);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAND_TRACE_MOST", "x"}}).trace_most == 4000);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAND_TRACE_MOST", "-3"}}).trace_most == 4000);
}

TEST_CASE("hand lock: a piece trailing just past its hand within kKeepMs goes to her kept hand, her own grip first") {
    Scene s;
    Kept kept;
    // the frames before: her Player held it in Weapon_L and her copy sat there as the game drew it
    s.in.now_ms = 1000;
    s.PlayerHolds(0, kGrip);
    const M4 her_grip = Entry(25.0f, 1.0f, 0.0f, -0.035f, 0.02f);
    s.in.copy_root = *CoopLocalHeld::OnHand(her_grip, s.in.her_bone[0]);
    AfterFrame(kept, s.in, LiveHand(s.in), true);
    REQUIRE(kept.her[0]);
    CHECK_FALSE(kept.her[1]);
    CHECK(kept.last_hand == 0);
    CHECK(kept.last_hand_ms == 1000);
    // 100 ms on: her Player's piece trails 0.20 m off its hand (past kOnBone), her copy left at her shoulder
    s.in.now_ms = 1100;
    Shift(s.in, {0.20f, 0.0f, 0.0f});
    s.CopyAtShoulder();
    CHECK(LiveHand(s.in) == -1);
    AfterFrame(kept, s.in, LiveHand(s.in), false);
    CHECK(kept.last_hand == 0);
    No why = No::ok;
    const auto p = PlanLock(s.in, kept, kOn, &why);
    REQUIRE(p);
    CHECK(why == No::ok);
    CHECK(p->bone == 0);
    CHECK(p->anchor == Anchor::hand_kept);
    CHECK(p->from == GripFrom::her_kept);
    CHECK(p->off > 0.4f);
    CHECK(Same(p->root, *CoopLocalHeld::OnHand(her_grip, s.in.her_bone[0])));
    CHECK(Near(PlaceOf(p->root), PlaceOf(s.in.her_bone[0])) < 0.05f);
    // the actor follows in true places (her array's frame is the true frame here)
    const auto at = ActorPlace(s.in, *p);
    REQUIRE(at);
    CHECK(Near(*at, PlaceOf(p->root)) < 1e-4f);
}

TEST_CASE("hand lock: the kept hand runs out in real time, not in calls (review 1 B2)") {
    Scene s;
    Kept kept;
    s.in.now_ms = 5000;
    s.PlayerHolds(1, kGrip);
    AfterFrame(kept, s.in, LiveHand(s.in), false);
    Shift(s.in, {0.0f, 0.20f, 0.0f});   // (trailing past kOnBone, within kKeepReach)
    s.CopyAtShoulder();
    s.in.now_ms = 5000 + kKeepMs;
    CHECK(PlanLock(s.in, kept, kOn));
    // ONE call later, but past kKeepMs: the piece was not reached for a while, the kept hand is gone
    s.in.now_ms = 5000 + kKeepMs + 1;
    No why = No::ok;
    CHECK_FALSE(PlanLock(s.in, kept, kOn, &why));
    CHECK(why == No::no_anchor);
    AfterFrame(kept, s.in, LiveHand(s.in), false);
    CHECK(kept.last_hand == -1);
    // a clock that went back (another session) never keeps it either
    kept.last_hand = 1, kept.last_hand_ms = 9000;
    s.in.now_ms = 8000;
    CHECK_FALSE(KeptHandHolds(s.in, kept));
}

TEST_CASE("hand lock: the boomerang thrown and back, her copy is left in flight and the kept hand dropped") {
    Scene s;
    Kept kept;
    // held in Weapon_R (her copy where the game drew it, in her hand)
    s.in.now_ms = 100;
    s.PlayerHolds(1, kGrip);
    s.in.copy_root = *CoopLocalHeld::OnHand(kGrip, s.in.her_bone[1]);
    AfterFrame(kept, s.in, LiveHand(s.in), true);
    REQUIRE(kept.last_hand == 1);
    // thrown: 50 ms later her Player's piece is 3 m out, her copy far from her hand too (as the game drew it)
    s.in.now_ms = 150;
    Shift(s.in, {0.0f, 0.2f, 3.0f});
    s.in.copy_root = Entry(0, 1.04f, 0.3f, 1.1f, 2.5f);
    CHECK(LiveHand(s.in) == -1);
    CHECK_FALSE(KeptHandHolds(s.in, kept));
    AfterFrame(kept, s.in, LiveHand(s.in), false);
    CHECK(kept.last_hand == -1);
    No why = No::ok;
    CHECK_FALSE(PlanLock(s.in, kept, kOn, &why));
    CHECK(why == No::no_anchor);
    // coming back past her other hand's belt side, still 0.4 m out: left
    s.in.now_ms = 900;
    s.PlayerHolds(1, kGrip);
    Shift(s.in, {0.0f, 0.0f, 0.40f});
    AfterFrame(kept, s.in, LiveHand(s.in), false);
    CHECK_FALSE(PlanLock(s.in, kept, kOn, &why));
    CHECK(why == No::no_anchor);
    // caught: on her Player's hand again, her copy still out: put in her hand
    s.in.now_ms = 950;
    s.PlayerHolds(1, kGrip);
    AfterFrame(kept, s.in, LiveHand(s.in), false);
    const auto p = PlanLock(s.in, kept, kOn, &why);
    REQUIRE(p);
    CHECK(p->bone == 1);
    CHECK(p->anchor == Anchor::hand_root);
}

TEST_CASE("hand lock: a bow, slingshot or hammer put away to her back (no bone of ours) is left, even right after") {
    for (const V3 back : {V3{0.05f, 1.30f, -0.30f}, V3{-0.10f, 1.10f, -0.28f}}) {
        Scene s;
        Kept kept;
        s.in.now_ms = 2000;
        s.PlayerHolds(0, kGrip);
        AfterFrame(kept, s.in, LiveHand(s.in), false);
        REQUIRE(kept.last_hand == 0);
        // 30 ms later (well within kKeepMs) her Player's piece is on its back: off every bone of ours, and
        // further than kKeepReach from the hand it was in
        s.in.now_ms = 2030;
        s.in.player_root = Entry(0, 1, back[0] + s.player_origin[0], back[1], back[2]);
        s.in.player_actor = back;
        s.CopyAtShoulder();
        CHECK(LiveHand(s.in) == -1);
        CHECK(Near(back, s.in.player_true[0]) > kKeepReach);
        No why = No::ok;
        CHECK_FALSE(PlanLock(s.in, kept, kOn, &why));
        CHECK(why == No::no_anchor);
        AfterFrame(kept, s.in, LiveHand(s.in), false);
        CHECK(kept.last_hand == -1);
        // and with the belt off too
        Switches no_stow = kOn;
        no_stow.stow = false;
        CHECK_FALSE(PlanLock(s.in, kept, no_stow, &why));
    }
}

TEST_CASE("hand lock: the regrip's 1 m bad read is left as RC2, put only with _FAR=1 when the copy reads whole") {
    Scene s;
    Kept kept;
    s.PlayerHolds(0, kGrip);
    std::vector<M4> copy{Entry(0, 1.04f, 1.5f, 2.2f, -0.9f), Entry(0, 1.04f, 1.5f, 2.3f, -0.9f)};
    s.in.copy_root = copy[0];
    s.in.regrip_bad_read = true;
    No why = No::ok;
    CHECK_FALSE(PlanLock(s.in, kept, kOn, &why));
    CHECK(why == No::regrip_bad_read);
    Switches far = kOn;
    far.far = true;
    const auto p = PlanLock(s.in, kept, far);
    REQUIRE(p);
    CHECK(p->off > 1.0f);
    const auto moved = Place(copy, p->root);
    REQUIRE(moved);
    REQUIRE(moved->size() == 2);
    CHECK(Same((*moved)[0], p->root, 1e-3f));
    CHECK(Near(PlaceOf((*moved)[1]), PlaceOf(p->root)) == doctest::Approx(0.1f).epsilon(0.02));
}

TEST_CASE("hand lock: first take-out, nothing kept, her Player's root on its hand: its grip of this frame") {
    Scene s;
    Kept kept;
    s.PlayerHolds(0, kGrip);
    s.CopyAtShoulder();
    const auto p = PlanLock(s.in, kept, kOn);
    REQUIRE(p);
    CHECK(p->anchor == Anchor::hand_root);
    CHECK(p->from == GripFrom::player_now);
    CHECK(Same(p->root, *CoopLocalHeld::OnHand(kGrip, s.in.her_bone[0])));
}

TEST_CASE("hand lock: a copy whose entries are scattered is a bad read, never written") {
    Scene s;
    std::vector<M4> copy{Entry(0, 1.0f, 0.0f, 1.0f, 0.0f), Entry(0, 1.0f, 3.0f, 1.0f, 0.0f)};
    CHECK_FALSE(Place(copy, s.in.her_bone[0]));
    std::vector<M4> nan{Entry(0, 1.0f, NAN, 1.0f, 0.0f)};
    CHECK_FALSE(Place(nan, s.in.her_bone[0]));
    CHECK_FALSE(Place({}, s.in.her_bone[0]));
    // one flat entry: the root alone is written (its own last column kept)
    std::vector<M4> flat{M4{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1}};
    const auto one = Place(flat, s.in.her_bone[1]);
    REQUIRE(one);
    CHECK(Same((*one)[0], s.in.her_bone[1]));
}

TEST_CASE("hand lock: her Player's piece still at its belt during the take-out: her copy at her same belt bone") {
    Scene s;
    Kept kept;
    const M4 belt = Entry(-40.0f, 1.0f, 0.02f, 0.01f, -0.03f);
    s.PlayerHolds(2, belt);
    s.CopyAtShoulder();
    const auto p = PlanLock(s.in, kept, kOn);
    REQUIRE(p);
    CHECK(p->bone == 2);
    CHECK(p->anchor == Anchor::stow);
    CHECK(p->from == GripFrom::stow_now);
    CHECK(Same(p->root, *CoopLocalHeld::OnHand(belt, s.in.her_bone[2]), 1e-3f));
    No why = No::ok;
    CHECK_FALSE(PlanLock(s.in, kept, Env({{"LICHII_COOP_LOCAL_HAND_LOCK", "1"}, {"LICHII_COOP_LOCAL_HAND_LOCK_STOW", "0"}}), &why));
    CHECK(why == No::no_anchor);
}

TEST_CASE("hand lock: a piece at the belt whose actor is at the other belt bone is not taken as stowed") {
    Scene s;
    Kept kept;
    s.PlayerHolds(2, Entry(0, 1, 0, 0, 0));
    s.in.player_actor = s.in.player_true[3];
    No why = No::ok;
    s.CopyAtShoulder();
    CHECK_FALSE(PlanLock(s.in, kept, kOn, &why));
    CHECK(why == No::no_anchor);
}

TEST_CASE("hand lock: actor on a hand, no grip known: the hand bone itself, or left with identity off") {
    Scene s;
    Kept kept;
    s.in.player_root_ok = false;
    s.in.player_actor = s.in.player_true[1], s.in.player_actor_ok = true;
    s.CopyAtShoulder();
    const auto p = PlanLock(s.in, kept, kOn);
    REQUIRE(p);
    CHECK(p->anchor == Anchor::hand_actor);
    CHECK(p->bone == 1);
    CHECK(p->from == GripFrom::identity);
    CHECK(Same(p->root, s.in.her_bone[1]));
    No why = No::ok;
    CHECK_FALSE(PlanLock(s.in, kept, Env({{"LICHII_COOP_LOCAL_HAND_LOCK", "1"}, {"LICHII_COOP_LOCAL_HAND_LOCK_IDENTITY", "0"}}), &why));
    CHECK(why == No::no_grip);
    // her Player's kept grip (coop_local_held.h GripMemo) before the identity
    kept.player[1] = kGrip;
    const auto q = PlanLock(s.in, kept, kOn);
    REQUIRE(q);
    CHECK(q->from == GripFrom::player_kept);
    CHECK(Same(q->root, *CoopLocalHeld::OnHand(kGrip, s.in.her_bone[1])));
}

TEST_CASE("hand lock: her copy's own grip is preferred to her Player's (the game's bind for her body)") {
    Scene s;
    Kept kept;
    const M4 her_grip = Entry(-10.0f, 1.0f, 0.01f, -0.02f, 0.0f);
    kept.her[0] = her_grip;
    kept.player[0] = kGrip;
    s.PlayerHolds(0, kGrip);
    s.CopyAtShoulder();
    const auto p = PlanLock(s.in, kept, kOn);
    REQUIRE(p);
    CHECK(p->from == GripFrom::her_kept);
    CHECK(Same(p->root, *CoopLocalHeld::OnHand(her_grip, s.in.her_bone[0])));
}

TEST_CASE("hand lock: a trailing root near a hand is that hand, before any belt bone") {
    Scene s;
    Kept kept;
    s.PlayerHolds(0, kGrip);
    // root 0.10 m from Weapon_L (trailing), actor off every bone
    s.in.player_root[12] += 0.10f;
    s.in.player_actor = {5, 5, 5};
    Anchor how = Anchor::none;
    CHECK(LiveHand(s.in, &how) == 0);
    CHECK(how == Anchor::hand_trail);
    s.CopyAtShoulder();
    const auto p = PlanLock(s.in, kept, kOn);
    REQUIRE(p);
    CHECK(p->anchor == Anchor::hand_trail);
    CHECK(p->from == GripFrom::identity);   // (a trailing root gives no grip of this frame)
}

TEST_CASE("hand lock: a copy already at its target is not written") {
    Scene s;
    Kept kept;
    s.PlayerHolds(0, kGrip);
    s.in.copy_root = *CoopLocalHeld::OnHand(kGrip, s.in.her_bone[0]);
    s.in.copy_root[13] += 0.01f;
    No why = No::ok;
    CHECK_FALSE(PlanLock(s.in, kept, kOn, &why));
    CHECK(why == No::at_target);
}

TEST_CASE("hand lock: a grip putting the root far from its bone is a bad grip, and her unread bone leaves it") {
    Scene s;
    Kept kept;
    kept.her[0] = Entry(0, 1, 0.0f, 0.5f, 0.0f);
    s.PlayerHolds(0, kGrip);
    s.CopyAtShoulder();
    No why = No::ok;
    CHECK_FALSE(PlanLock(s.in, kept, kOn, &why));
    CHECK(why == No::bad_grip);
    kept.her[0].reset();
    s.in.her_have[0] = false;
    CHECK_FALSE(PlanLock(s.in, kept, kOn, &why));
    CHECK(why == No::no_her_bone);
    s.in.her_have[0] = true;
    s.in.copy_root[12] = NAN;
    CHECK_FALSE(PlanLock(s.in, kept, kOn, &why));
    CHECK(why == No::bad_grip);
}

TEST_CASE("hand lock: her own grip is learned only in the hand her Player holds it in, and only near") {
    Scene s;
    Kept kept;
    s.PlayerHolds(1, kGrip);
    // her copy near her Weapon_L while her Player holds it in Weapon_R (the hammer case): nothing learned
    s.in.copy_root = *CoopLocalHeld::OnHand(kGrip, s.in.her_bone[0]);
    AfterFrame(kept, s.in, LiveHand(s.in), true);
    CHECK_FALSE(kept.her[0]);
    CHECK_FALSE(kept.her[1]);
    // near her Weapon_R but not told it is in her hand: nothing
    s.in.copy_root = *CoopLocalHeld::OnHand(kGrip, s.in.her_bone[1]);
    AfterFrame(kept, s.in, LiveHand(s.in), false);
    CHECK_FALSE(kept.her[1]);
    // in her hand: learned
    AfterFrame(kept, s.in, LiveHand(s.in), true);
    REQUIRE(kept.her[1]);
    CHECK(Same(*CoopLocalHeld::OnHand(*kept.her[1], s.in.her_bone[1]), s.in.copy_root, 1e-3f));
    // too far from the hand (0.08 m > kLearn): the grip is not changed
    const M4 before = *kept.her[1];
    s.in.copy_root[12] += 0.08f;
    AfterFrame(kept, s.in, LiveHand(s.in), true);
    CHECK(Same(*kept.her[1], before));
}

TEST_CASE("hand lock: the actor place is her bone's true place plus the step, in another array frame") {
    Scene s;
    Kept kept;
    for (std::size_t b = 0; b < 4; ++b) {   // (her array kept against an origin 3 m off)
        s.in.her_bone[b][12] += 3.0f;
    }
    s.PlayerHolds(0, kGrip);
    s.in.copy_root = Entry(0, 1, 3.4f, 1.4f, 0.0f);
    const auto p = PlanLock(s.in, kept, kOn);
    REQUIRE(p);
    const auto at = ActorPlace(s.in, *p);
    REQUIRE(at);
    const V3 step{PlaceOf(p->root)[0] - PlaceOf(s.in.her_bone[0])[0], PlaceOf(p->root)[1] - PlaceOf(s.in.her_bone[0])[1],
                  PlaceOf(p->root)[2] - PlaceOf(s.in.her_bone[0])[2]};
    CHECK((*at)[0] == doctest::Approx(s.in.her_true[0][0] + step[0]));
    CHECK((*at)[1] == doctest::Approx(s.in.her_true[0][1] + step[1]));
    CHECK((*at)[2] == doctest::Approx(s.in.her_true[0][2] + step[2]));
    CHECK(Near(*at, s.in.her_true[0]) < kGripReach);
}

TEST_CASE("hand lock: the memory keeps each seat's pieces apart, forgets a seat, and stays small") {
    Memory m;
    m.Of(1, "Weapon_Bottle@adult").last_hand = 0;
    m.Of(2, "Weapon_Bottle@adult").last_hand = 1;
    CHECK(m.Of(1, "Weapon_Bottle@adult").last_hand == 0);
    CHECK(m.Of(2, "Weapon_Bottle@adult").last_hand == 1);
    CHECK(m.Of(1, "Weapon_Bottle@kid").last_hand == -1);
    CHECK(m.Size() == 3);
    m.ForgetSeat(1);
    CHECK(m.Size() == 1);
    CHECK(m.Of(2, "Weapon_Bottle@adult").last_hand == 1);
    for (int i = 0; i < 40; ++i) m.Of(3, "piece" + std::to_string(i));
    CHECK(m.Size() <= 24);
}

TEST_CASE("hand lock: every reason has words") {
    for (No w : {No::ok, No::at_target, No::no_anchor, No::no_her_bone, No::no_grip, No::bad_grip, No::regrip_bad_read})
        CHECK(std::string(Text(w)).size() > 1);
    for (Anchor a : {Anchor::none, Anchor::hand_root, Anchor::hand_actor, Anchor::hand_trail, Anchor::hand_kept, Anchor::stow})
        CHECK(std::string(Text(a)).size() > 1);
    for (GripFrom f : {GripFrom::her_kept, GripFrom::player_now, GripFrom::player_kept, GripFrom::identity, GripFrom::stow_now})
        CHECK(std::string(Text(f)).size() > 1);
}

TEST_CASE("hand trace: the traced animations, by part of the name, or every one") {
    CHECK(TracedAnim("WeaponEquip,CutS1", "WeaponEquipOn"));
    CHECK(TracedAnim("WeaponEquip,CutS1", "WeaponEquipOff"));
    CHECK(TracedAnim("WeaponEquip,CutS1", "CutS1"));
    CHECK_FALSE(TracedAnim("WeaponEquip,CutS1", "Wait"));
    CHECK_FALSE(TracedAnim("WeaponEquip,CutS1", ""));
    CHECK(TracedAnim("*", "Wait"));
    CHECK(TracedAnim("Wait,*", "Run"));
    CHECK_FALSE(TracedAnim("", "Run"));
    CHECK_FALSE(TracedAnim(",,", "Run"));
    CHECK(TracedAnim(",Run,", "RunFast"));
}

TEST_CASE("hand trace: the measure is her copy to each hand, the two bodies' Weapon_L gap and her Player's piece to its hand") {
    Scene s;
    s.PlayerHolds(0, kGrip);
    s.in.copy_root = *CoopLocalHeld::OnHand(kGrip, s.in.her_bone[0]);
    const Measure m = MeasureOf(s.in);
    CHECK(m.copy_l == doctest::Approx(Near(PlaceOf(s.in.copy_root), PlaceOf(s.in.her_bone[0]))));
    CHECK(m.copy_l < 0.06f);
    CHECK(m.copy_r > 0.4f);
    // "hands L": the two bodies (the attach line's number), never her copy's gap
    CHECK(m.hands_l == doctest::Approx(Near(s.in.her_true[0], s.in.player_true[0])));
    CHECK(m.piece_hand_bone == 0);
    CHECK(m.piece_hand < 0.06f);
    s.CopyAtShoulder();
    CHECK(MeasureOf(s.in).copy_l > 0.4f);
    s.in.her_have[0] = false, s.in.player_root_ok = false;
    const Measure n = MeasureOf(s.in);
    CHECK(n.copy_l < 0);
    CHECK(n.hands_l < 0);
    CHECK(n.piece_hand < 0);
    CHECK(n.piece_hand_bone == -1);
}

TEST_CASE("hand trace: one line with both clocks, the regrip's answer, the measure and the lock's answer") {
    TraceIn t;
    t.player = 2, t.seq = 7, t.now_ms = 123456, t.wall_ms = 1763740781084ull;
    t.piece = "Weapon_Bottle", t.anim = "CutS1", t.regrip = "in-hand", t.lock = "- (in her hand)";
    t.m.copy_l = 0.032f, t.m.copy_r = 0.41f, t.m.hands_l = 0.3f, t.m.piece_hand = 0.041f, t.m.piece_hand_bone = 0;
    const std::string line = TraceLine(t);
    CHECK(line ==
          "player 2 hand trace #7 t 123456 wall 1763740781084 'Weapon_Bottle' anim 'CutS1' regrip in-hand copy-L 0.032 "
          "copy-R 0.410 herL-playerL 0.300 piece-hand 0.041 L lock - (in her hand)");
    t.m = Measure{};
    CHECK(TraceLine(t).find("copy-L -1.000 copy-R -1.000 herL-playerL -1.000 piece-hand -1.000 - lock") != std::string::npos);
    CHECK(WallMs() > 1700000000000ull);
}

TEST_CASE("hand lock: the counts take the regrip's in-hand and put frames too, one line per 5 s (review 1 B3)") {
    Counts c;
    CHECK(c.Line(2, 0).empty());   // (nothing counted)
    c.Add(Event::in_hand);
    c.Add(Event::in_hand);
    c.Add(Event::regrip_put);
    c.Add(Event::would_put);
    c.Add(Event::left);
    const std::string first = c.Line(2, 1000);
    CHECK(first == "player 2: hand lock: 0 frames put, 0 already there, 1 left, 1 would be put (lock off), 2 found in her "
                   "hand by the regrip, 1 put by the regrip");
    c.Add(Event::put);
    CHECK(c.Line(2, 5999).empty());   // (not yet 5 s)
    CHECK(c.Line(2, 6000).find("1 frames put") != std::string::npos);
    CHECK(c.Line(2, 20000).empty());   // (nothing new)
    c.Add(Event::there);
    CHECK(c.Line(2, 20001).find("1 already there") != std::string::npos);
    CHECK(c.Of(Event::in_hand) == 2);
}
