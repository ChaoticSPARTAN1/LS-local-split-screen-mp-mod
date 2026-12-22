// Tests for what Saria holds in her hands, round 3 (lichii/hook/coop_local_held.h): the grip of a copy in the wrong
// hand, the sword away for the hammer, the pieces her Player shows as hers. Credit: ChaoticSPARTAN1.
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_held.h"

namespace {

using namespace CoopLocalHeld;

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
V3 Apply(const V3& p, const M4& m) {
    return {p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12], p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13],
            p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14]};
}
bool Near(const M4& a, const M4& b, float e = 1e-4f) {
    for (std::size_t i = 0; i < 16; i++)
        if (std::fabs(a[i] - b[i]) > e) return false;
    return true;
}

TEST_CASE("held: every switch is on unless set to 0") {
    const Switches d = Env({});
    CHECK(d.regrip);
    CHECK(d.two_handed);
    CHECK(d.show);
    CHECK(d.carry);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_REGRIP", "0"}}).regrip);
    CHECK_FALSE(Env({{"LICHII_COOP_PUPPET_TWO_HANDED", "0"}}).two_handed);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HELD_SHOW", "0"}}).show);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HELD_CARRY", "0"}}).carry);
    CHECK(Env({{"LICHII_COOP_LOCAL_REGRIP", "1"}}).regrip);
}

TEST_CASE("held: which of her Player's pieces are seen as hers and carried to her hand") {
    const Switches on;
    Switches off;
    off.show = false, off.carry = false;
    for (const char* n : {"Weapon_Range_Hookshot", "Weapon_Range_Longshot"}) {
        CHECK(ShownByPlayer(on, n));
        CHECK(ShownByPlayer(off, n));   // (the hookshot was never hidden by design: gear's rule, not this switch)
        CHECK(CarriedToHer(on, n, true));
        CHECK_FALSE(CarriedToHer(on, n, false));   // (the hookshot follows gear's own carry switch)
    }
    for (const char* n : {"Item_Bomb", "Obj_Bomb", "Item_Bombchu", "Item_DekuNut", "Weapon_DekuNut"}) {
        CHECK(ShownByPlayer(on, n));
        CHECK_FALSE(ShownByPlayer(off, n));
        CHECK(CarriedToHer(on, n, false));
        CHECK_FALSE(CarriedToHer(off, n, true));
    }
    for (const char* n : {"Weapon_DekuStick", "Weapon_Sword_DekuStick"}) {
        CHECK_FALSE(ShownByPlayer(on, n));   // The puppet draws it. The original still handles contact.
        CHECK(CarriedToHer(on, n, false));
        CHECK(CarryTurns(on, CarryMode::move, n));
        CHECK_FALSE(ShownByPlayer(off, n));
        CHECK_FALSE(CarriedToHer(off, n, true));
    }
    for (const char* n : {"Obj_DekuStick", "Item_DekuStick", "Item_BombBag_Small", "Item_NutBag_Small", "Weapon_Sword_Master", "Weapon_Range_Bow", "Weapon_Hammer",
                          "Weapon_Shield_Hylian", "Item_Ocarina_Time"}) {
        CHECK_FALSE(ShownByPlayer(on, n));
        CHECK_FALSE(CarriedToHer(on, n, true));
    }
}

TEST_CASE("held: the hammer in hand puts her sword away, nothing else changes") {
    const Switches on;
    Switches off;
    off.two_handed = false;
    const std::vector<std::string> hammer{"Weapon_Hammer", "Weapon_Sword_Master"};
    CHECK(AwayForTwoHanded(on, "Weapon_Sword_Master", hammer));
    CHECK(AwayForTwoHanded(on, "Weapon_Sword_Kokiri", {"Weapon_Hammer"}));
    CHECK(AwayForTwoHanded(on, "Weapon_Shield_Hylian", hammer));
    CHECK(AwayForTwoHanded(on, "Weapon_Shield_Hylian", {"Weapon_Sword_Biggoron"}));
    CHECK_FALSE(AwayForTwoHanded(on, "Weapon_Sword_Biggoron", {"Weapon_Sword_Biggoron"}));
    CHECK_FALSE(AwayForTwoHanded(on, "Weapon_Hammer", hammer));
    CHECK_FALSE(AwayForTwoHanded(on, "Weapon_Sword_Master", {"Weapon_Sword_Master", "Weapon_Range_Bow"}));
    CHECK_FALSE(AwayForTwoHanded(on, "Weapon_Sword_Master", {}));
    CHECK_FALSE(AwayForTwoHanded(off, "Weapon_Sword_Master", hammer));
}

TEST_CASE("held: affine maths, the inverse undoes, the product is first then second") {
    const M4 a = Entry(30, 1.2f, 0.5f, 1.0f, -2.0f), b = Entry(-75, 0.9f, -3.0f, 0.25f, 4.0f);
    const auto ia = Inverse(a);
    REQUIRE(ia);
    CHECK(Near(Mul(a, *ia), Entry(0, 1, 0, 0, 0)));
    CHECK(Near(Mul(*ia, a), Entry(0, 1, 0, 0, 0)));
    const V3 p{0.3f, -0.7f, 1.1f};
    const V3 one = Apply(Apply(p, a), b), two = Apply(p, Mul(a, b));
    for (int i = 0; i < 3; i++) CHECK(one[static_cast<std::size_t>(i)] == doctest::Approx(two[static_cast<std::size_t>(i)]).epsilon(1e-5));
    M4 flat = a;
    flat[0] = flat[1] = flat[2] = 0;
    CHECK_FALSE(Inverse(flat));
}

TEST_CASE("held: the copy in her left hand goes to her right hand with her Player's grip (the hammer, round saa2)") {
    // her Player: right hand at (1, 1, 0) turned 20 degrees; its hammer on that bone with a small grip offset
    const M4 player_hand = Entry(20, 1.0f, 1.0f, 1.0f, 0.0f);
    const M4 grip = Entry(90, 1.0f, 0.0f, 0.05f, 0.02f);   // (the hammer in the hand bone's frame)
    const M4 player_piece = Mul(grip, player_hand);
    // her: right hand at (10.3, 1, 0), left hand at (9.8, 1, 0.2); her copy on the LEFT one (as the game bound it), scale 0.9
    const M4 her_right = Entry(-40, 0.9f, 10.3f, 1.0f, 0.0f), her_left = Entry(60, 0.9f, 9.8f, 1.0f, 0.2f);
    const std::vector<M4> copy{Mul(grip, her_left), Mul(Entry(0, 1, 0, 0.4f, 0), Mul(grip, her_left))};
    GripIn in;
    in.player_piece = PlaceOf(player_piece);
    in.player_hand = {PlaceOf(Entry(0, 1, 1.5f, 1, 0)), PlaceOf(player_hand)};
    in.player_have = {true, true};
    in.copy = PlaceOf(copy[0]);
    in.her_hand = {PlaceOf(her_left), PlaceOf(her_right)};
    in.her_have = {true, true};
    GripNo why = GripNo::ok;
    const auto plan = PlanGrip(in, &why);
    REQUIRE(plan);
    CHECK(plan->hand == 1);
    CHECK(plan->off == doctest::Approx(Dist(in.copy, in.her_hand[1])));
    const auto root = GripRoot(player_piece, player_hand, her_right);
    REQUIRE(root);
    CHECK(Near(*root, Mul(grip, her_right)));   // (her Player's grip, on her right hand)
    const auto moved = Regrip(copy, *root);
    REQUIRE(moved);
    REQUIRE(moved->size() == 2);
    CHECK(Near((*moved)[0], *root));
    CHECK(Near((*moved)[1], Mul(Entry(0, 1, 0, 0.4f, 0), *root)));   // (the copy's own shape is kept)
    CHECK(Dist(PlaceOf((*moved)[0]), PlaceOf(her_right)) < 0.1f);
}

TEST_CASE("held: a copy in the right hand, a piece away, or frames that do not match are left alone") {
    GripIn in;
    in.player_hand = {V3{0, 1, 0}, V3{0.5f, 1, 0}};
    in.player_have = {true, true};
    in.her_hand = {V3{10, 1, 0}, V3{10.5f, 1, 0}};
    in.her_have = {true, true};
    GripNo why = GripNo::ok;
    // her Player's piece on its right hand, her copy on her right hand: right already
    in.player_piece = V3{0.52f, 1, 0}, in.copy = V3{10.48f, 1, 0};
    CHECK_FALSE(PlanGrip(in, &why));
    CHECK(why == GripNo::right_hand);
    // her Player's piece on its back (no hand within reach)
    in.player_piece = V3{0.25f, 1.6f, -0.3f};
    CHECK_FALSE(PlanGrip(in, &why));
    CHECK(why == GripNo::not_in_hand);
    // her copy at neither of her hands (another frame, a parked puppet)
    in.player_piece = V3{0.5f, 1, 0}, in.copy = V3{3, 1, 0};
    CHECK_FALSE(PlanGrip(in, &why));
    CHECK(why == GripNo::not_at_other_hand);
    // a hand bone of hers not read
    in.copy = V3{10.0f, 1, 0};
    in.her_have = {true, false};
    CHECK_FALSE(PlanGrip(in, &why));
    CHECK(why == GripNo::not_at_other_hand);
    // both hands close together (the swing's end, round saa2 "CutHammerAfter"): right enough, left alone
    in.her_have = {true, true};
    in.her_hand = {V3{10.45f, 1, 0}, V3{10.5f, 1, 0}};
    in.copy = V3{10.45f, 1, 0};
    CHECK_FALSE(PlanGrip(in, &why));
    CHECK(why == GripNo::right_hand);
    CHECK(std::string(Text(GripNo::not_in_hand)).size() > 0);
}

TEST_CASE("held: a regrip never writes a flat or broken matrix") {
    M4 flat = Entry(0, 1, 0, 0, 0);
    flat[0] = flat[5] = flat[10] = 0;
    CHECK_FALSE(GripRoot(Entry(0, 1, 0, 0, 0), flat, Entry(0, 1, 0, 0, 0)));
    CHECK_FALSE(Regrip({}, Entry(0, 1, 0, 0, 0)));
    CHECK_FALSE(Regrip({flat}, Entry(0, 1, 0, 0, 0)));
    M4 nan = Entry(0, 1, 0, 0, 0);
    nan[13] = std::nanf("");
    CHECK_FALSE(GripRoot(nan, Entry(0, 1, 0, 0, 0), Entry(0, 1, 0, 0, 0)));
    // the entries' own 4th column is kept as it was
    M4 odd = Entry(10, 1, 1, 2, 3);
    odd[3] = 7.0f, odd[15] = 2.0f;
    const auto moved = Regrip({odd}, Entry(0, 1, 0, 0, 0));
    REQUIRE(moved);
    CHECK((*moved)[0][3] == 7.0f);
    CHECK((*moved)[0][15] == 2.0f);
}

TEST_CASE("RC2 held: the new switches are on unless set to 0") {
    const Switches d = Env({});
    CHECK(d.grip_memo);
    CHECK(d.hook_turn);
    CHECK(d.thrown_find);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_GRIP_MEMO", "0"}}).grip_memo);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HOOK_TURN", "0"}}).hook_turn);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_THROWN_FIND", "0"}}).thrown_find);
    CHECK(Env({{"LICHII_COOP_LOCAL_GRIP_MEMO", "1"}}).grip_memo);
}

// Her Player holds the hammer in its Weapon_R (hand 1); its root is `root_off` from that hand bone (trailing).
GripIn Hammer(float root_off, const V3& copy) {
    GripIn in;
    in.player_hand = {V3{0.3f, 1.0f, 0.0f}, V3{-0.3f, 1.0f, 0.0f}};
    in.player_have = {true, true};
    in.player_piece = {-0.3f + root_off, 1.0f, 0.0f};
    in.her_hand = {V3{0.28f, 0.95f, 0.0f}, V3{-0.28f, 0.95f, 0.0f}};
    in.her_have = {true, true};
    in.copy = copy;
    return in;
}

TEST_CASE("RC2 held H1b: the running frames saa5 left alone are regripped by the kept grip") {
    const V3 off_hand{-0.28f, 0.95f, 0.55f};   // (her copy 0.55 m off, at neither hand: saa5's "not at her other hand")
    Grip2No why = Grip2No::ok;
    // the root on its bone: a true grip (learn it), regripped from the bones
    auto p = PlanGrip2(Hammer(0.02f, off_hand), 1, {false, false}, true, &why);
    REQUIRE(p);
    CHECK(why == Grip2No::ok);
    CHECK(p->hand == 1);
    CHECK(p->from == GripFrom::bones);
    CHECK(p->learn);
    CHECK(p->off == doctest::Approx(0.55f).epsilon(0.01));
    // running: the root trails 0.25 m (not on a bone), the actor on Weapon_R, a grip kept: by the memo
    p = PlanGrip2(Hammer(0.25f, off_hand), 1, {false, true}, true, &why);
    REQUIRE(p);
    CHECK(p->hand == 1);
    CHECK(p->from == GripFrom::memo);
    CHECK_FALSE(p->learn);
    // no grip kept yet, or the memo off: round 3's answer
    CHECK_FALSE(PlanGrip2(Hammer(0.25f, off_hand), 1, {false, false}, true, &why));
    CHECK(why == Grip2No::not_in_hand);
    CHECK_FALSE(PlanGrip2(Hammer(0.25f, off_hand), 1, {false, true}, false, &why));
    CHECK(why == Grip2No::not_in_hand);
    // the actor on no bone: nothing
    CHECK_FALSE(PlanGrip2(Hammer(0.25f, off_hand), -1, {true, true}, true, &why));
    // a root between kLearn and kOnBone: the bones' hand, the kept grip when there is one
    p = PlanGrip2(Hammer(0.10f, off_hand), 1, {false, true}, true, &why);
    REQUIRE(p);
    CHECK(p->from == GripFrom::memo);
    p = PlanGrip2(Hammer(0.10f, off_hand), 1, {false, false}, true, &why);
    REQUIRE(p);
    CHECK(p->from == GripFrom::bones);
    CHECK_FALSE(p->learn);
    // her copy already in her right hand, or 1 m away (a bad read), or her hand not read
    CHECK_FALSE(PlanGrip2(Hammer(0.02f, V3{-0.28f, 0.95f, 0.05f}), 1, {}, true, &why));
    CHECK(why == Grip2No::right_hand);
    CHECK_FALSE(PlanGrip2(Hammer(0.02f, V3{-0.28f, 0.95f, 1.5f}), 1, {}, true, &why));
    CHECK(why == Grip2No::copy_too_far);
    GripIn no_hand = Hammer(0.02f, off_hand);
    no_hand.her_have[1] = false;
    CHECK_FALSE(PlanGrip2(no_hand, 1, {}, true, &why));
    CHECK(why == Grip2No::no_her_hand);
    CHECK(std::string(Text(Grip2No::copy_too_far)).find("1 m") != std::string::npos);
}

TEST_CASE("RC2 held H1b: a kept grip puts the copy where the true grip would, on her moved hand") {
    const M4 player_hand = Entry(30, 1.0f, -0.3f, 1.0f, 0.0f);
    const M4 grip_local = Entry(10, 1.0f, 0.0f, 0.12f, 0.03f);   // the hammer in its hand
    const M4 player_piece = Mul(grip_local, player_hand);
    const auto g = GripOf(player_piece, player_hand);
    REQUIRE(g);
    CHECK(Near(*g, grip_local));
    GripMemo memo;
    CHECK_FALSE(memo.Has("Weapon_Hammer", 1));
    memo.Learn("Weapon_Hammer", 1, *g);
    memo.Learn("Weapon_Hammer", 7, *g);   // (no such hand: ignored)
    CHECK(memo.Has("Weapon_Hammer", 1));
    CHECK_FALSE(memo.Has("Weapon_Hammer", 0));
    CHECK(memo.Size() == 1);
    // a later frame: her hand moved and turned; the kept grip gives the same root GripRoot gives from true bones
    const M4 her_hand = Entry(75, 1.0f, 2.0f, 0.9f, -1.0f);
    const auto a = OnHand(*memo.Get("Weapon_Hammer", 1), her_hand);
    const auto b = GripRoot(player_piece, player_hand, her_hand);
    REQUIRE(a);
    REQUIRE(b);
    CHECK(Near(*a, *b));
    // learning again replaces; many names keep the newest 16
    memo.Learn("Weapon_Hammer", 1, Entry(0, 1.0f, 0, 0, 0));
    CHECK(Near(*memo.Get("Weapon_Hammer", 1), Entry(0, 1.0f, 0, 0, 0)));
    for (int i = 0; i < 20; i++) memo.Learn("P" + std::to_string(i), 0, *g);
    CHECK(memo.Size() == 16);
    CHECK_FALSE(memo.Has("Weapon_Hammer", 1));
    CHECK(memo.Has("P19", 0));
    memo.Forget();
    CHECK(memo.Size() == 0);
    // a flat hand gives no grip
    CHECK_FALSE(GripOf(player_piece, M4{}));
}

TEST_CASE("RC2 held H1b: the actor's hand") {
    const std::array<V3, 2> hands{V3{0.3f, 1, 0}, V3{-0.3f, 1, 0}};
    CHECK(ActorHand(V3{-0.3f, 1, 0.01f}, hands, {true, true}) == 1);
    CHECK(ActorHand(V3{0.3f, 1.1f, 0}, hands, {true, true}) == 0);
    CHECK(ActorHand(V3{0, 1, 0}, hands, {true, true}) == -1);   // (0.3 m from both)
    CHECK(ActorHand(V3{-0.3f, 1, 0}, hands, {true, false}) == -1);
}

TEST_CASE("RC2 held H3b: hooks turn with her hand in gear's move carry, only hooks, never in actor / off") {
    const Switches on;
    Switches off;
    off.hook_turn = false;
    CHECK(CarryTurns(on, CarryMode::move, "Weapon_Range_Hookshot"));
    CHECK(CarryTurns(on, CarryMode::move, "Weapon_Range_Longshot"));
    CHECK_FALSE(CarryTurns(on, CarryMode::move, "Item_Bomb"));
    CHECK_FALSE(CarryTurns(off, CarryMode::move, "Weapon_Range_Hookshot"));
    CHECK_FALSE(CarryTurns(on, CarryMode::actor, "Weapon_Range_Hookshot"));
    CHECK_FALSE(CarryTurns(on, CarryMode::off, "Weapon_Range_Hookshot"));
    CHECK(CarryTurns(off, CarryMode::full, "Item_Bomb"));   // (gear's own full mode: everything, as before)
}

TEST_CASE("RC2 held H3c: bomb / nut actors, the animations that may hold one, and the pick") {
    CHECK(IsThrownActor("Item_Bomb"));
    CHECK(IsThrownActor("Item_Bombchu"));
    CHECK(IsThrownActor("Item_DekuNut"));
    CHECK_FALSE(IsThrownActor("Item_BombBag_Small"));
    CHECK_FALSE(IsThrownActor("Obj_BombFlower"));   // (not one of hers: a field object)
    CHECK_FALSE(IsThrownActor("Weapon_Hammer"));
    CHECK(AnimMayHold("DekuNutThrow"));
    CHECK(AnimMayHold("LiftBomb"));
    CHECK(AnimMayHold("CarryWait"));
    CHECK_FALSE(AnimMayHold("Wait"));
    CHECK_FALSE(AnimMayHold("Move"));
    CHECK_FALSE(AnimMayHold("CutS1"));
    CHECK_FALSE(AnimMayHold(""));
    const std::array<V3, 2> hands{V3{0.3f, 1, 0}, V3{-0.3f, 1, 0}};
    const std::vector<V3> at{V3{5, 0, 0}, V3{-0.3f, 1.2f, 0}, V3{0.3f, 1.05f, 0}};
    auto p = PickThrown(at, hands, {true, true});
    REQUIRE(p);
    CHECK(p->index == 2);
    CHECK(p->hand == 0);
    CHECK(p->d == doctest::Approx(0.05f));
    p = PickThrown(at, hands, {false, true});
    REQUIRE(p);
    CHECK(p->index == 1);
    CHECK(p->hand == 1);
    CHECK_FALSE(PickThrown({V3{5, 0, 0}}, hands, {true, true}));   // (thrown: far from both hands)
    CHECK_FALSE(PickThrown({}, hands, {true, true}));
    CHECK_FALSE(PickThrown(at, hands, {false, false}));
}

// --- review fixes (REVIEW.md B1 to B3) ---------------------------------------------------------------------------

TEST_CASE("RC2 review B1: with the memo off PlanGrip2 is round 3's PlanGrip over a grid of inputs") {
    // a grid: her Player's root off its hand, her copy at many places (her hands, her other hand, mid-stow, far),
    // which hands are read, the actor's hand, the kept grips
    const std::vector<float> roots{0.0f, 0.05f, 0.10f, 0.14f, 0.20f, 0.40f};
    const std::vector<V3> copies{V3{-0.28f, 0.95f, 0.0f},  V3{0.28f, 0.95f, 0.0f},   V3{0.28f, 0.95f, 0.12f},
                                 V3{-0.28f, 0.95f, 0.5f},  V3{0.0f, 0.95f, 0.0f},    V3{-0.28f, 0.95f, 0.55f},
                                 V3{0.28f, 1.05f, 0.05f},  V3{-0.28f, 0.95f, 0.95f}, V3{-0.28f, 0.95f, 1.5f}};
    int cases = 0, planned = 0;
    for (float r : roots)
        for (const V3& c : copies)
            for (int ph = 0; ph < 4; ph++)
                for (int hh = 0; hh < 4; hh++)
                    for (int ah = -1; ah <= 1; ah++)
                        for (int mm = 0; mm < 4; mm++) {
                            GripIn in = Hammer(r, c);
                            in.player_have = {(ph & 1) != 0, (ph & 2) != 0};
                            in.her_have = {(hh & 1) != 0, (hh & 2) != 0};
                            GripNo old = GripNo::ok;
                            Grip2No now = Grip2No::ok;
                            const auto a = PlanGrip(in, &old);
                            const auto b = PlanGrip2(in, ah, {(mm & 1) != 0, (mm & 2) != 0}, false, &now);
                            ++cases;
                            REQUIRE(a.has_value() == b.has_value());
                            CHECK(From(old) == now);
                            CHECK(std::string(Text(now, false)) == Text(old));
                            if (a) {
                                ++planned;
                                CHECK(a->hand == b->hand);
                                CHECK(a->off == b->off);
                                CHECK(b->from == GripFrom::bones);
                                CHECK_FALSE(b->learn);
                            }
                        }
    CHECK(cases == 6 * 9 * 4 * 4 * 3 * 4);
    CHECK(planned > 0);
}

TEST_CASE("RC2 review B1: a copy 0.5 m off, at neither hand, is refused with the memo off and taken with it on") {
    const V3 neither{-0.28f, 0.95f, 0.5f};
    Grip2No why = Grip2No::ok;
    CHECK_FALSE(PlanGrip2(Hammer(0.02f, neither), 1, {true, true}, false, &why));
    CHECK(why == Grip2No::not_at_other_hand);
    CHECK(std::string(Text(why, false)) == Text(GripNo::not_at_other_hand));
    // one of her hands not read: round 3 refuses (both read), whatever the copy
    GripIn one = Hammer(0.02f, V3{0.28f, 0.95f, 0.0f});
    one.her_have[0] = false;
    CHECK_FALSE(PlanGrip2(one, 1, {}, false, &why));
    CHECK(why == Grip2No::not_at_other_hand);
    // the memo on: the widening (from anywhere up to 1 m)
    const auto p = PlanGrip2(Hammer(0.02f, neither), 1, {}, true, &why);
    REQUIRE(p);
    CHECK(p->hand == 1);
    // and the round-3 case still works with the memo off: her copy at her other hand goes to the right one
    const auto q = PlanGrip2(Hammer(0.02f, V3{0.28f, 0.95f, 0.0f}), -1, {}, false, &why);
    REQUIRE(q);
    CHECK(why == Grip2No::ok);
    CHECK(q->hand == 1);
}

TEST_CASE("RC2 review B2: the pin, the hold animations, and the THROWN_PIN switch") {
    CHECK(Env({}).thrown_pin == doctest::Approx(kThrownPin));
    CHECK(Env({{"LICHII_COOP_LOCAL_THROWN_PIN", "0.08"}}).thrown_pin == doctest::Approx(0.08f));
    CHECK(Env({{"LICHII_COOP_LOCAL_THROWN_PIN", "5"}}).thrown_pin == doctest::Approx(0.15f));
    CHECK(Env({{"LICHII_COOP_LOCAL_THROWN_PIN", "0"}}).thrown_pin == doctest::Approx(0.04f));
    CHECK(Env({{"LICHII_COOP_LOCAL_THROWN_PIN", "x"}}).thrown_pin == doctest::Approx(kThrownPin));
    CHECK(AnimHolds("LiftBomb"));
    CHECK(AnimHolds("CarryWait"));
    CHECK(AnimHolds("HaveWalk"));
    CHECK_FALSE(AnimHolds("BombThrow"));
    CHECK_FALSE(AnimHolds("DekuNutThrow"));
    CHECK_FALSE(AnimHolds("PutDown"));
    CHECK_FALSE(AnimHolds("Wait"));
    const std::array<V3, 2> hands{V3{0.3f, 1, 0}, V3{-0.3f, 1, 0}};
    // pinned at a hand, or at the middle of both (a two-handed lift); 0.2 m off a hand: not pinned
    auto p = PickThrown({V3{0.3f, 1.05f, 0}}, hands, {true, true}, {}, kThrownPin);
    REQUIRE(p);
    CHECK(p->hand == 0);
    p = PickThrown({V3{0.0f, 1.08f, 0}}, hands, {true, true}, {}, kThrownPin);
    REQUIRE(p);
    CHECK(p->hand == 2);
    CHECK_FALSE(PickThrown({V3{0.0f, 1.08f, 0}}, hands, {true, false}, {}, kThrownPin));   // (no middle with one hand)
    CHECK_FALSE(PickThrown({V3{-0.3f, 1.2f, 0}}, hands, {true, true}, {}, kThrownPin));
    // a bomb on the ground at her feet: never pinned
    CHECK_FALSE(PickThrown({V3{0.1f, 0.0f, 0.3f}}, hands, {true, true}, {}, kThrownPin));
}

// One frame of the game and of Thrown, as coop_local_gear_game.cpp does it, for a thing in free flight: the game moves
// it by `v` from wherever it is; we pick, gate and maybe add the hand offset.
struct Flight {
    V3 p{};
    int carried = 0;
    float shifted = 0;
};
void FreeFrames(Flight& f, const V3& v, const std::string& anim, int frames, const std::array<V3, 2>& player_hands,
                const V3& offset, ThrownGate& gate, std::uint64_t actor = 0x100) {
    V3 wrote{1e9f, 1e9f, 1e9f};
    for (int i = 0; i < frames; i++) {
        f.p = {f.p[0] + v[0], f.p[1] + v[1], f.p[2] + v[2]};   // (the game: free flight)
        const auto pick = PickThrown({f.p}, player_hands, {true, true}, {}, kThrownPin);
        if (!pick) {
            gate.Forget();
            continue;
        }
        const bool fresh = Dist(f.p, wrote) > 1e-5f;
        if (gate.Step(actor, pick->d, fresh, AnimHolds(anim))) {
            f.p = {f.p[0] + offset[0], f.p[1] + offset[1], f.p[2] + offset[2]};
            wrote = f.p;
            ++f.carried;
            f.shifted += Dist(offset, V3{0, 0, 0});
        }
    }
}

TEST_CASE("RC2 review B2: a thing that moves by itself away from the hand is carried at most once, never in flight") {
    const std::array<V3, 2> hands{V3{0.3f, 1, 0}, V3{-0.3f, 1, 0}};
    const V3 offset{0.02f, -0.01f, 0.0f};   // (her hand minus her Player's: small, the worst case for the old rule)
    for (const char* anim : {"CarryWait", "LiftBomb", "BombThrow", "DekuNutThrow", "PutDown"})
        for (float speed : {0.3f, 0.05f, 0.04f}) {
            ThrownGate gate;
            Flight f;
            f.p = {0.3f - speed, 1.0f, 0.0f};   // (the first frame lands it on the hand: pinned)
            FreeFrames(f, V3{speed, 0, 0}, anim, 30, hands, offset, gate);
            CHECK(f.carried <= 1);
            CHECK(f.shifted <= Dist(offset, V3{0, 0, 0}) + 1e-6f);
            if (!AnimHolds(anim)) CHECK(f.carried == 0);   // (throw / put / nut frames: never moved)
        }
    // a slow drift away (1 cm a frame, under the grow step): let go once it is kThrownGrow past its nearest: at most 4
    ThrownGate gate;
    Flight f;
    f.p = {0.3f, 1.0f, 0.0f};
    FreeFrames(f, V3{0.01f, 0, 0}, "CarryWait", 30, hands, V3{0, 0, 0}, gate);
    CHECK(f.carried <= 4);
}

TEST_CASE("RC2 review B2: a thing the game pins at the hand every frame is carried every frame, and let go stays let go") {
    ThrownGate gate;
    // held: the game puts it on the hand each frame (fresh, d about 0)
    for (int i = 0; i < 10; i++) CHECK(gate.Step(0x200, 0.01f * static_cast<float>(i % 2), true, true));
    // a frame with our own place still there (not fresh): no second move
    CHECK_FALSE(gate.Step(0x200, 0.0f, false, true));
    // a throw frame: not carried; then it flies off (grows): let go
    CHECK_FALSE(gate.Step(0x200, 0.0f, true, false));
    CHECK_FALSE(gate.Step(0x200, 0.09f, true, true));
    CHECK(gate.Released());
    // back near the hand under a hold name (same actor): still let go
    CHECK_FALSE(gate.Step(0x200, 0.0f, true, true));
    // a new actor (the next bomb) starts again
    CHECK(gate.Step(0x300, 0.0f, true, true));
    CHECK_FALSE(gate.Released());
    gate.Forget();
    CHECK(gate.Step(0x200, 0.0f, true, true));
}

TEST_CASE("RC2 review B3: two players: a bomb nearer player 1's hands is never Saria's") {
    // her Player's hands (seat 2) and player 1's Link standing next to her
    const std::array<V3, 2> hers{V3{0.3f, 1, 0}, V3{-0.3f, 1, 0}};
    OtherHands p1;
    p1.hand = {V3{0.7f, 1, 0}, V3{0.5f, 1, 0.1f}};
    p1.have = {true, true};
    const std::vector<OtherHands> others{p1};
    // P1 holds a bomb in his Weapon_R (0.02 m), 0.18 m from her Weapon_L: wide reach would take it, the rule drops it
    const std::vector<V3> p1_bomb{V3{0.48f, 1, 0.1f}};
    CHECK(PickThrown(p1_bomb, hers, {true, true}));   // (round 3's rule, no others: taken)
    CHECK_FALSE(PickThrown(p1_bomb, hers, {true, true}, others));
    CHECK_FALSE(PickThrown(p1_bomb, hers, {true, true}, others, kThrownPin));
    // P1's bomb flying past her hand, 0.10 m from hers and 0.09 m from his: dropped
    OtherHands p1b;
    p1b.hand = {V3{0.49f, 1, 0}, V3{0.49f, 1, 0}};
    p1b.have = {true, true};
    CHECK_FALSE(PickThrown({V3{0.4f, 1, 0}}, hers, {true, true}, {p1b}, kThrownPin));
    // her own bomb pinned at her hand while P1 stands right by her: hers
    const std::vector<V3> both{V3{0.49f, 1, 0.1f}, V3{-0.3f, 1.03f, 0}};
    const auto p = PickThrown(both, hers, {true, true}, others, kThrownPin);
    REQUIRE(p);
    CHECK(p->index == 1);
    CHECK(p->hand == 1);
    // a third seat's Player too: each other Player counts
    OtherHands p3;
    p3.hand = {V3{-0.3f, 1.0f, 0.05f}, V3{-0.3f, 1.0f, 0.05f}};
    p3.have = {true, true};
    CHECK_FALSE(PickThrown({V3{-0.3f, 1.03f, 0.04f}}, hers, {true, true}, {p1, p3}, kThrownPin));
    // another Player with no hands read takes nothing away
    OtherHands none;
    CHECK(PickThrown({V3{-0.3f, 1.03f, 0}}, hers, {true, true}, {none}, kThrownPin));
}

}  // namespace

#include "coop_local_stick.h"
TEST_CASE("Saria joint stick burnout only accounts for the second debit once") {
    CoopLocalStick::Stock s;
    CHECK_FALSE(s.Step(1, 1000, 1000, 5, false));
    SUBCASE("both charged on one frame") {
        CHECK(s.Step(1, 1017, 1000, 3, false) == 4);
        CHECK_FALSE(s.Step(1, 1034, 1000, 3, false));
        CHECK_FALSE(s.Step(1, 1051, 1000, 4, false));
    }
    SUBCASE("separate frames") {
        CHECK_FALSE(s.Step(1, 1024, 1000, 4, false));
        CHECK(s.Step(1, 1050, 1000, 3, false) == 4);
    }
    SUBCASE("single use, normal refill") {
        CHECK_FALSE(s.Step(1, 1034, 1000, 4, false));
        CHECK_FALSE(s.Step(1, 1051, 1000, 5, false));
        CHECK_FALSE(s.Step(1, 1068, 1000, 4, false));
    }
    SUBCASE("Link also holding a stick") { CHECK_FALSE(s.Step(1, 1030, 1000, 3, true)); }
    SUBCASE("session change") { CHECK_FALSE(s.Step(2, 1030, 1000, 3, false)); }
    SUBCASE("no recent paired actors") { CHECK_FALSE(s.Step(1, 1420, 1000, 3, false)); }
    SUBCASE("last one") {
        CHECK_FALSE(s.Step(1, 2100, 2100, 1, false));
        CHECK_FALSE(s.Step(1, 2130, 2100, 0, false));
    }
}
