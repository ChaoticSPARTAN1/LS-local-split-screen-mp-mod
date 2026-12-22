// Tests for ledger B108's measure: each hand in its own body's frame (lichii/hook/coop_local_bodyframe.h).
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <map>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_bodyframe.h"

namespace {

using namespace CoopLocalBodyFrame;

// A world entry (rows, p' = p * M): a turn about the up axis (y) by `yaw`, then about the body's x by `roll`,
// scaled by `s`, at `at`.
M4 Entry(float yaw, float roll, const V3& at, float s = 1.0f) {
    const float cy = std::cos(yaw), sy = std::sin(yaw), cr = std::cos(roll), sr = std::sin(roll);
    // rows of Rx(roll) * Ry(yaw) in the row convention: local x, y, z axes in the world
    const float rx[9] = {1, 0, 0, 0, cr, sr, 0, -sr, cr};
    const float ry[9] = {cy, 0, -sy, 0, 1, 0, sy, 0, cy};
    float m[9]{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k) m[i * 3 + j] += rx[i * 3 + k] * ry[k * 3 + j];
    M4 out{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) out[static_cast<std::size_t>(i * 4 + j)] = m[i * 3 + j] * s;
    out[12] = at[0], out[13] = at[1], out[14] = at[2], out[15] = 1.0f;
    return out;
}
// The world entry of a bone at body offset `off` (and turn `roll` about its x) under a root `root` (yaw `yaw` at `at`).
M4 Under(float yaw, const V3& at, const V3& off, float roll, float root_scale = 1.0f) {
    const M4 root = Entry(yaw, 0.0f, at, root_scale);
    V3 p{at};
    const auto r = TurnOf(root);
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k) p[static_cast<std::size_t>(k)] += off[static_cast<std::size_t>(i)] * (*r)[static_cast<std::size_t>(i * 3 + k)];
    // the bone's turn: its local turn (roll about x) times the root's
    const M4 local = Entry(0.0f, roll, V3{0, 0, 0});
    M4 out{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k)
                out[static_cast<std::size_t>(i * 4 + j)] += local[static_cast<std::size_t>(i * 4 + k)] * (*r)[static_cast<std::size_t>(k * 3 + j)];
    out[12] = p[0], out[13] = p[1], out[14] = p[2], out[15] = 1.0f;
    return out;
}

}  // namespace

TEST_CASE("B108 body frame: a whole-body yaw drops out (a spin frame behind is no gap)") {
    const V3 hand{0.7f, 1.3f, 0.1f};   // (an arm held out level)
    const M4 his_root = Entry(0.0f, 0.0f, V3{5, 0, 5});
    const M4 his_hand = Under(0.0f, V3{5, 0, 5}, hand, 0.4f);
    // her body 30 degrees behind in the spin (one frame), elsewhere in the world, drawn bigger: same pose
    const M4 her_root = Entry(-0.52f, 0.0f, V3{-3, 1, 2}, 1.175f);
    const M4 her_hand = Under(-0.52f, V3{-3, 1, 2}, hand, 0.4f, 1.175f);
    const auto g = GapOf(his_root, his_hand, her_root, her_hand);
    REQUIRE(g.has_value());
    CHECK(g->place == doctest::Approx(0.0f).epsilon(1e-4));
    CHECK(g->turn < 0.5f);
}

TEST_CASE("B108 body frame: a hand held elsewhere or turned is a gap") {
    const M4 root = Entry(0.3f, 0.0f, V3{0, 0, 0});
    const M4 his = Under(0.3f, V3{0, 0, 0}, V3{0.7f, 1.3f, 0.1f}, 0.0f);
    const M4 her_up = Under(0.3f, V3{0, 0, 0}, V3{0.3f, 1.9f, 0.1f}, 0.0f);    // (over her head)
    const M4 her_flat = Under(0.3f, V3{0, 0, 0}, V3{0.7f, 1.3f, 0.1f}, 1.5708f);   // (turned 90 degrees: flat)
    const auto up = GapOf(root, his, root, her_up), flat = GapOf(root, his, root, her_flat);
    REQUIRE(up.has_value());
    REQUIRE(flat.has_value());
    CHECK(up->place == doctest::Approx(std::sqrt(0.16f + 0.36f)).epsilon(1e-3));
    CHECK(flat->place < 1e-4f);
    CHECK(flat->turn == doctest::Approx(90.0f).epsilon(1e-2));
}

TEST_CASE("B108 verdict: same as at rest, or DIFFERS, or no rest yet") {
    const Gap rest{0.05f, 12.0f};
    CHECK(std::string(Verdict(Gap{0.10f, 25.0f}, rest)) == "same");
    CHECK(std::string(Verdict(Gap{0.20f, 12.0f}, rest)) == "DIFFERS");
    CHECK(std::string(Verdict(Gap{0.05f, 40.0f}, rest)) == "DIFFERS");
    CHECK(std::string(Verdict(Gap{0.05f, 12.0f}, std::nullopt)) == "no-rest-yet");
}

TEST_CASE("B108 animations: listed parts, star, rest frames") {
    const std::string list = "ChargeAttack,ChargeWait,BoomerangThrow";
    CHECK(Wanted(list, "ChargeAttack"));
    CHECK(Wanted(list, "ChargeWait"));
    CHECK(Wanted(list, "BoomerangThrow"));
    CHECK_FALSE(Wanted(list, "Wait"));
    CHECK_FALSE(Wanted(list, ""));
    CHECK(Wanted("*", "Wait"));
    CHECK_FALSE(Wanted("", "Wait"));
    CHECK_FALSE(Wanted(",,", "Wait"));
    CHECK(Rest("Wait"));
    CHECK(Rest("LockOnWait"));
    CHECK_FALSE(Rest("ChargeWait"));
    CHECK_FALSE(Rest("ChargeAttack"));
}

TEST_CASE("B108 bad reads give no gap") {
    M4 flat{};
    const M4 root = Entry(0.0f, 0.0f, V3{0, 0, 0});
    CHECK_FALSE(GapOf(flat, root, root, root).has_value());
    M4 bad = root;
    bad[12] = std::nanf("");
    CHECK_FALSE(GapOf(root, bad, root, root).has_value());
}

TEST_CASE("B108 memory and lines") {
    Memory m;
    CHECK_FALSE(m.RestOf(1).has_value());
    m.Rest(1, Gap{0.03f, 4.0f});
    m.Rest(5, Gap{9.0f, 9.0f});   // (no such hand: ignored)
    REQUIRE(m.RestOf(1).has_value());
    CHECK_FALSE(m.RestOf(0).has_value());
    CHECK_FALSE(m.RestOf(2).has_value());
    const std::string line = Line(1, true, "ChargeAttack", {Gap{0.02f, 3.0f}, Gap{0.40f, 80.0f}}, {std::nullopt, m.RestOf(1)});
    CHECK(line.rfind("coop: local co-op: B108 body frame: P2 adult anim 'ChargeAttack' R gap 0.400 m 80.0 deg (rest 0.030 m 4.0 deg) DIFFERS; L gap 0.020 m 3.0 deg (rest -) no-rest-yet", 0) == 0);
    const std::string none = Line(1, false, "Wait", {std::nullopt, std::nullopt}, {std::nullopt, std::nullopt});
    CHECK(none == "coop: local co-op: B108 body frame: P2 kid anim 'Wait' R -; L -");
    unsigned n = 0;
    for (int i = 0; i < 1000; ++i) n += m.Take() ? 1u : 0u;
    CHECK(n == kMostLines);
}

TEST_CASE("B108 switches: off unless set, the list from the environment") {
    std::map<std::string, std::string> env;
    const auto get = [&](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    };
    CHECK_FALSE(Switches::FromEnv(get).on);
    env["LICHII_COOP_LOCAL_BODYFRAME"] = "0";
    CHECK_FALSE(Switches::FromEnv(get).on);
    env["LICHII_COOP_LOCAL_BODYFRAME"] = "1";
    CHECK(Switches::FromEnv(get).on);
    CHECK(Switches::FromEnv(get).anims == "ChargeAttack,ChargeWait,BoomerangThrow");
    env["LICHII_COOP_LOCAL_BODYFRAME_ANIMS"] = "*";
    CHECK(Switches::FromEnv(get).anims == "*");
}
