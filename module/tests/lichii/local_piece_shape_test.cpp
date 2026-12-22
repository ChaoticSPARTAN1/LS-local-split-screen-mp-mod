// Tests for ledger bug #2, adult Saria's Megaton Hammer in its held pose (lichii/hook/coop_local_piece_shape.h).
// Reference numbers: romfs Item_Hammer bfres (bind, Pose_Common) and adult Link's Pose_Hammer / Wait_Hammer hand
// (Player_Adult_03 / _04 animations, frame 0), worked out with the bfres readers in Coop/saria-tools. Credit: ChaoticSPARTAN1.
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_piece_shape.h"

namespace {

using namespace CoopLocalPieceShape;

Switches Env(const std::map<std::string, std::string>& env) {
    return Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}
V3 Apply(const V3& p, const M4& m) {
    return {p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12], p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13],
            p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14]};
}
bool Near(const V3& a, const V3& b, float e) {
    return std::fabs(a[0] - b[0]) <= e && std::fabs(a[1] - b[1]) <= e && std::fabs(a[2] - b[2]) <= e;
}
bool NearM(const M4& a, const M4& b, float e = 1e-4f) {
    for (std::size_t i = 0; i < 16; i++)
        if (std::fabs(a[i] - b[i]) > e) return false;
    return true;
}
M4 Identity() { return FromTrs(Quat{0, 0, 0, 1}, V3{0, 0, 0}, 1.0f); }
// Adult Link's Weapon_R in his model's space (romfs, frame 0; the hand bone's world quaternion and place).
M4 PoseHammerHand() { return FromTrs(Quat{-0.362309f, -0.888890f, 0.211239f, 0.184351f}, V3{0.398817f, 0.856404f, 0.116041f}, 1.0f); }
M4 WaitHammerHand() { return FromTrs(Quat{-0.423168f, -0.874489f, 0.062162f, -0.228767f}, V3{0.090300f, 0.942842f, 0.421850f}, 1.0f); }
// The hammer's mesh in Skl_Root's frame (romfs Item_Hammer, its only rigid bone): pommel near z -0.85, the head
// z 0 to 0.9 (its middle 0.45).
constexpr V3 kPommel{0, 0, -0.85f}, kHead{0, 0, 0.45f};
// A piece's world array with its root on `hand` (the grip the game gives a held piece: the hand bone itself) and its
// Skl_Root at `shape`.
std::vector<M4> Piece(const M4& hand, const M4& shape) { return {hand, CoopLocalHeld::Mul(shape, hand)}; }

TEST_CASE("hammer shape: the switch is auto unless set, and 0, player, game") {
    CHECK(Env({}).mode == Mode::automatic);
    CHECK(Env({}).log);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAMMER_SHAPE", "0"}}).mode == Mode::off);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAMMER_SHAPE", "off"}}).mode == Mode::off);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAMMER_SHAPE", "player"}}).mode == Mode::player);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAMMER_SHAPE", "game"}}).mode == Mode::game);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAMMER_SHAPE", "auto"}}).mode == Mode::automatic);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAMMER_SHAPE", ""}}).mode == Mode::automatic);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HAMMER_SHAPE_LOG", "0"}}).log);
    CHECK(Env({{"LICHII_COOP_LOCAL_HAMMER_SHAPE_LOG", "1"}}).log);
}

TEST_CASE("hammer shape: only the hammer") {
    CHECK(Applies("Weapon_Hammer"));
    CHECK_FALSE(Applies("Weapon_Range_Bow"));
    CHECK_FALSE(Applies("Weapon_Bottle"));
    CHECK_FALSE(Applies("Weapon_Sword_Master"));
    const std::vector<M4> bow = Piece(PoseHammerHand(), HammerBind());
    const Result r = Shape(Switches{}, "Weapon_Range_Bow", bow, {});
    CHECK_FALSE(r.changed);
    CHECK(r.from == From::none);
}

TEST_CASE("hammer shape: the game's euler and the rows form match the romfs quaternion") {
    // Pose_Common's Skl_Root turn as a quaternion (the romfs euler worked out with saria-tools/skel.py's euler_q)
    const Quat q = EulerXyz(kHeldEuler[0], kHeldEuler[1], kHeldEuler[2]);
    CHECK(q[0] == doctest::Approx(-0.469363).epsilon(1e-4));
    CHECK(q[1] == doctest::Approx(0.655419).epsilon(1e-4));
    CHECK(q[2] == doctest::Approx(-0.207444).epsilon(1e-4));
    CHECK(q[3] == doctest::Approx(0.554158).epsilon(1e-4));
    // the rows form turns a point as the quaternion does: identity turn, a place
    CHECK(Near(Apply(V3{1, 2, 3}, FromTrs(Quat{0, 0, 0, 1}, V3{0.5f, 0, 0}, 1.0f)), V3{1.5f, 2, 3}, 1e-6f));
    // 90 degrees about y takes +z to +x (column vectors, right handed)
    const float h = std::sqrt(0.5f);
    CHECK(Near(Apply(V3{0, 0, 1}, FromTrs(Quat{0, h, 0, h}, V3{0, 0, 0}, 1.0f)), V3{1, 0, 0}, 1e-5f));
    const Look held = LookOf(HammerHeld()), bind = LookOf(HammerBind());
    CHECK(held.place == doctest::Approx(0.064f).epsilon(1e-3));
    CHECK(held.scale == doctest::Approx(0.8f).epsilon(1e-4));
    CHECK(held.turn > 90.0f);
    CHECK(bind.place == doctest::Approx(0.555f).epsilon(1e-3));
    CHECK(bind.turn < 0.1f);
    CHECK(bind.scale == doctest::Approx(1.0f));
}

TEST_CASE("hammer shape: the picture with adult Link's Pose_Hammer hand, held pose against the bind (saa6)") {
    // held (Pose_Common): upright at the left side, the head up at chest height, the pommel near the ground
    const std::vector<M4> held = Piece(PoseHammerHand(), HammerHeld());
    const V3 head = Apply(kHead, held[1]), pommel = Apply(kPommel, held[1]);
    CHECK(Near(head, V3{0.2431f, 1.1384f, 0.2520f}, 0.002f));
    CHECK(Near(pommel, V3{0.5883f, 0.2039f, -0.0466f}, 0.003f));
    CHECK(head[1] - PoseHammerHand()[13] > 0.25f);    // the head well above the hand
    CHECK(pommel[1] < 0.3f);                          // the pommel down by the feet
    // the bind (what saa6 / saa7 show): flat, the head low and 0.7 m out, the hand near the pommel
    const std::vector<M4> flat = Piece(PoseHammerHand(), HammerBind());
    const V3 fhead = Apply(kHead, flat[1]), fpommel = Apply(kPommel, flat[1]);
    CHECK(Near(fhead, V3{-0.0844f, 0.6132f, -0.7310f}, 0.003f));
    CHECK(Near(fpommel, V3{0.5407f, 0.9278f, 0.3647f}, 0.003f));
    CHECK(fhead[1] < PoseHammerHand()[13]);           // the head below the hand
    const V3 hand{PoseHammerHand()[12], PoseHammerHand()[13], PoseHammerHand()[14]};
    CHECK(CoopLocalHeld::Dist(hand, fpommel) < CoopLocalHeld::Dist(hand, fhead));   // grip near the pommel
    CHECK(CoopLocalHeld::Dist(hand, head) < CoopLocalHeld::Dist(hand, pommel));     // held: grip under the head
}

TEST_CASE("hammer shape: Wait_Hammer, the same: head up with the held pose, at the legs with the bind") {
    const V3 head = Apply(kHead, Piece(WaitHammerHand(), HammerHeld())[1]);
    const V3 fhead = Apply(kHead, Piece(WaitHammerHand(), HammerBind())[1]);
    CHECK(Near(head, V3{-0.1058f, 1.2276f, 0.3697f}, 0.003f));
    CHECK(Near(fhead, V3{0.4395f, 0.6390f, -0.4702f}, 0.003f));
}

TEST_CASE("hammer shape: auto, her Player's piece posed: her copy takes its shape on her own root") {
    // her copy as saa6 drew it: root on her hand (the regrip's place is later), Skl_Root at the bind; her hand turned and
    // scaled (she is drawn bigger) and elsewhere, so only the shape may come over, never his place
    const M4 her_hand = FromTrs(Quat{0.1f, -0.7f, 0.2f, 0.68f}, V3{3.0f, 1.0f, -2.0f}, 1.06f);
    const std::vector<M4> copy = Piece(her_hand, HammerBind());
    const std::vector<M4> his = Piece(PoseHammerHand(), HammerHeld());
    const Result r = Shape(Switches{}, "Weapon_Hammer", copy, his);
    REQUIRE(r.changed);
    CHECK(r.from == From::player);
    CHECK(r.player == Source::posed);
    REQUIRE(r.entries.size() == 2);
    CHECK(NearM(r.entries[0], copy[0], 0.0f));   // her root untouched
    CHECK(NearM(r.entries[1], CoopLocalHeld::Mul(HammerHeld(), her_hand), 2e-4f));
    REQUIRE(r.before);
    REQUIRE(r.after);
    CHECK(LookOf(*r.before).place == doctest::Approx(0.555f).epsilon(1e-3));
    CHECK(LookOf(*r.after).place == doctest::Approx(0.064f).epsilon(1e-2));
}

TEST_CASE("hammer shape: auto, her Player's piece at its bind or not read: the game's Pose_Common") {
    const M4 her_hand = PoseHammerHand();
    const std::vector<M4> copy = Piece(her_hand, HammerBind());
    for (const std::vector<M4>& his : {Piece(PoseHammerHand(), HammerBind()), std::vector<M4>{},
                                       std::vector<M4>{PoseHammerHand()}}) {   // (bind / no array / another count)
        const Result r = Shape(Switches{}, "Weapon_Hammer", copy, his);
        REQUIRE(r.changed);
        CHECK(r.from == From::game);
        CHECK(r.player == (his.size() == 2 ? Source::bind : Source::unread));
        CHECK(NearM(r.entries[1], CoopLocalHeld::Mul(HammerHeld(), her_hand), 2e-4f));
    }
    // a bad number in his array: not read
    std::vector<M4> bad = Piece(PoseHammerHand(), HammerHeld());
    bad[1][5] = std::nanf("");
    const Result r = Shape(Switches{}, "Weapon_Hammer", copy, bad);
    CHECK(r.player == Source::unread);
    CHECK(r.from == From::game);
}

TEST_CASE("hammer shape: player mode never uses the game's values, game mode never her Player's") {
    const std::vector<M4> copy = Piece(PoseHammerHand(), HammerBind());
    Switches player;
    player.mode = Mode::player;
    CHECK_FALSE(Shape(player, "Weapon_Hammer", copy, {}).changed);
    CHECK(Shape(player, "Weapon_Hammer", copy, {}).from == From::none);
    // (player mode follows his piece even at its bind: here that is her copy's own shape, so nothing to write)
    const Result pb = Shape(player, "Weapon_Hammer", copy, Piece(WaitHammerHand(), HammerBind()));
    CHECK(pb.from == From::player);
    CHECK_FALSE(pb.changed);
    // game mode: a posed piece of his, turned some other way, is not used
    const M4 odd = FromTrs(EulerXyz(0.3f, 0.2f, 0.1f), V3{0, 0.1f, 0}, 0.8f);
    Switches game;
    game.mode = Mode::game;
    const Result g = Shape(game, "Weapon_Hammer", copy, Piece(PoseHammerHand(), odd));
    REQUIRE(g.changed);
    CHECK(g.from == From::game);
    CHECK(NearM(g.entries[1], CoopLocalHeld::Mul(HammerHeld(), copy[0]), 2e-4f));
}

TEST_CASE("hammer shape: off is RC2 exactly, and a copy already posed is not written") {
    const std::vector<M4> copy = Piece(PoseHammerHand(), HammerBind());
    Switches off;
    off.mode = Mode::off;
    const Result o = Shape(off, "Weapon_Hammer", copy, Piece(PoseHammerHand(), HammerHeld()));
    CHECK_FALSE(o.changed);
    CHECK(o.from == From::none);
    CHECK_FALSE(o.before);
    // posed already (the game gave her copy its pose after all): unchanged, both ways
    const std::vector<M4> posed = Piece(WaitHammerHand(), HammerHeld());
    const Result a = Shape(Switches{}, "Weapon_Hammer", posed, Piece(PoseHammerHand(), HammerHeld()));
    CHECK_FALSE(a.changed);
    CHECK(a.from == From::player);
    const Result b = Shape(Switches{}, "Weapon_Hammer", posed, {});
    CHECK_FALSE(b.changed);
    CHECK(b.from == From::game);
    // and once written, the next frame finds it in shape (no write every frame on top of its own)
    const Result first = Shape(Switches{}, "Weapon_Hammer", copy, {});
    REQUIRE(first.changed);
    CHECK_FALSE(Shape(Switches{}, "Weapon_Hammer", first.entries, {}).changed);
}

TEST_CASE("hammer shape: one entry, a flat root or a bad number: left as it is") {
    CHECK_FALSE(Shape(Switches{}, "Weapon_Hammer", {PoseHammerHand()}, {}).changed);
    std::vector<M4> flat = Piece(PoseHammerHand(), HammerBind());
    flat[0] = M4{};   // (all zero: no inverse)
    CHECK_FALSE(Shape(Switches{}, "Weapon_Hammer", flat, {}).changed);
    std::vector<M4> nan = Piece(PoseHammerHand(), HammerBind());
    nan[1][0] = std::nanf("");
    const Result r = Shape(Switches{}, "Weapon_Hammer", nan, {});
    CHECK_FALSE(r.changed);
    CHECK(r.entries.size() == 2);
}

TEST_CASE("hammer shape: the regrip after it moves the new shape as it is (the grip from her Player stays)") {
    // the shape is written first; the regrip (coop_local_held.h Regrip) then moves every entry with the root
    const std::vector<M4> copy = Piece(FromTrs(Quat{0, 0, 0, 1}, V3{0.3f, 0.9f, 0}, 1.0f), HammerBind());
    const Result r = Shape(Switches{}, "Weapon_Hammer", copy, {});
    REQUIRE(r.changed);
    const M4 new_root = PoseHammerHand();
    const auto moved = CoopLocalHeld::Regrip(r.entries, new_root);
    REQUIRE(moved);
    CHECK(NearM((*moved)[0], new_root, 2e-5f));
    CHECK(Near(Apply(kHead, (*moved)[1]), V3{0.2431f, 1.1384f, 0.2520f}, 0.003f));
    CHECK(Identity()[15] == 1.0f);
}

}  // namespace
