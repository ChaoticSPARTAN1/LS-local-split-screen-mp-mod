// Tests for round polish5 (credit ChaoticSPARTAN1): where an extra local player is made (coop_local_spawn.h), player
// 2's camera starting again after a jump (coop_local_cam2.h), and player 2's B-button sword (coop_local_hud.h).
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_away.h"
#include "coop_local_cam2.h"
#include "coop_local_hud.h"
#include "coop_local_spawn.h"
#include "coop_local_transition.h"

namespace {

constexpr double kPi = 3.14159265358979323846;

CoopLocalSpawn::Switches SpawnWith(const char* side) {
    return CoopLocalSpawn::Switches::FromEnv([side](const char* n) -> const char* {
        return std::strcmp(n, "LICHII_COOP_LOCAL_SPAWN_SIDE") == 0 ? side : nullptr;
    });
}
CoopLocalCam2::Switches CamWith(const std::map<std::string, std::string>& env) {
    return CoopLocalCam2::Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}
// How far point p is from the ground line through a and b (x, z only).
double FromLine(const std::array<double, 3>& a, const std::array<double, 3>& b, const std::array<double, 3>& p) {
    const double dx = b[0] - a[0], dz = b[2] - a[2];
    const double len = std::hypot(dx, dz);
    return std::fabs(dx * (p[2] - a[2]) - dz * (p[0] - a[0])) / len;
}
// Along player 1's camera (forward), and across it, from player 1 to p, for a camera yaw.
std::pair<double, double> AlongAcross(double yaw, const CoopLocalSpawn::Vec3& p1, const CoopLocalSpawn::Vec3& p) {
    const double fx = -std::sin(yaw), fz = -std::cos(yaw);   // (yaw: the eye's direction from the target)
    const double dx = p[0] - p1[0], dz = p[2] - p1[2];
    return {dx * fx + dz * fz, std::fabs(dx * -fz + dz * fx)};
}

}  // namespace

TEST_CASE("polish5 spawn: the side switch, 1.5 m unless 0, off or out of range") {
    CHECK(SpawnWith(nullptr).side == doctest::Approx(1.5));
    CHECK(SpawnWith(nullptr).On());
    CHECK_FALSE(SpawnWith("0").On());
    CHECK_FALSE(SpawnWith("off").On());
    CHECK(SpawnWith("2").side == doctest::Approx(2.0));
    CHECK(SpawnWith("0.2").side == doctest::Approx(1.5));
    CHECK(SpawnWith("9").side == doctest::Approx(1.5));
}

TEST_CASE("polish5 spawn: the camera yaw counts only right after a gameplay view build") {
    using CoopLocalSpawn::FreshYaw;
    CHECK(FreshYaw(0.5, 1000, 1200).value_or(9) == doctest::Approx(0.5));
    CHECK_FALSE(FreshYaw(0.5, 1000, 1000 + CoopLocalSpawn::kFreshMs + 1));   // (a load: no build, the old scene's yaw)
    CHECK_FALSE(FreshYaw(std::nullopt, 1000, 1100));
    CHECK_FALSE(FreshYaw(0.5, 0, 1100));   // (no build ever)
    CoopLocalSpawn::Yaw y;
    CHECK_FALSE(y.Get());
    y.Note(std::nan(""));
    CHECK_FALSE(y.Get());
    y.Note(-1.25);
    CHECK(y.Get().value_or(9) == doctest::Approx(-1.25));
}

TEST_CASE("polish5 spawn: M12a's load, player 2 beside player 1 as its camera looks, not ahead of it") {
    // KokiriForest_Adult in M12a: player 1 at (-125.64, 114.54, -38.36), the game camera looking along +x (yaw -90 deg).
    const CoopLocalSpawn::Vec3 p1{-125.64f, 114.54f, -38.36f};
    const CoopLocalSpawn::Vec3 old_beside{1.0f, 0.0f, 0.0f};
    const double yaw = -kPi / 2;
    // Before: 1 m straight ahead of player 1 in its own view.
    const CoopLocalSpawn::Vec3 before = CoopLocalSpawn::Place(1, p1, old_beside, std::nullopt, SpawnWith(nullptr));
    CHECK(before[0] == doctest::Approx(-124.64f));
    const auto [along0, across0] = AlongAcross(yaw, p1, before);
    CHECK(along0 == doctest::Approx(1.0).epsilon(1e-4));
    CHECK(across0 == doctest::Approx(0.0).epsilon(1e-4));
    // Now: 1.5 m to the side, 0.3 m towards the camera, at player 1's height.
    const CoopLocalSpawn::Vec3 now = CoopLocalSpawn::Place(1, p1, old_beside, yaw, SpawnWith(nullptr));
    const auto [along, across] = AlongAcross(yaw, p1, now);
    CHECK(across == doctest::Approx(1.5).epsilon(1e-4));
    CHECK(along == doctest::Approx(-0.3).epsilon(1e-4));
    CHECK(now[1] == doctest::Approx(p1[1]));
    // The switch off: as before.
    const CoopLocalSpawn::Vec3 off = CoopLocalSpawn::Place(1, p1, old_beside, yaw, SpawnWith("0"));
    CHECK(off[0] == doctest::Approx(before[0]));
    CHECK(off[2] == doctest::Approx(before[2]));
}

TEST_CASE("polish5 spawn: right for player 2, left for player 3, further right for player 4, for any yaw") {
    const CoopLocalSpawn::Switches s = SpawnWith(nullptr);
    for (const double yaw : {0.0, 0.7, -kPi / 2, 2.9}) {
        const auto o2 = CoopLocalSpawn::Offset(1, yaw, s), o3 = CoopLocalSpawn::Offset(2, yaw, s),
                   o4 = CoopLocalSpawn::Offset(3, yaw, s);
        REQUIRE(o2);
        REQUIRE(o3);
        REQUIRE(o4);
        const CoopLocalSpawn::Vec3 r = CoopLocalSpawn::RightOf(yaw);
        const auto across = [&r](const CoopLocalSpawn::Vec3& o) { return o[0] * r[0] + o[2] * r[2]; };
        CHECK(across(*o2) == doctest::Approx(1.5).epsilon(1e-4));
        CHECK(across(*o3) == doctest::Approx(-1.5).epsilon(1e-4));
        CHECK(across(*o4) == doctest::Approx(3.0).epsilon(1e-4));
        CHECK((*o2)[1] == 0.0f);
    }
    // (yaw 0: the eye at +z, looking down -z: right is +x, the camera +z)
    const auto o = CoopLocalSpawn::Offset(1, 0.0, s);
    REQUIRE(o);
    CHECK((*o)[0] == doctest::Approx(1.5));
    CHECK((*o)[2] == doctest::Approx(0.3));
    CHECK_FALSE(CoopLocalSpawn::Offset(0, 0.0, s));
    CHECK_FALSE(CoopLocalSpawn::Offset(4, 0.0, s));
    CHECK_FALSE(CoopLocalSpawn::Offset(1, std::nullopt, s));
}

TEST_CASE("polish5 spawn: player 2's first camera no longer looks through player 1") {
    const double yaw = -kPi / 2;
    const CoopLocalSpawn::Vec3 p1{-125.64f, 114.54f, -38.36f};
    const auto first_look = [yaw](const CoopLocalSpawn::Vec3& p2) {
        CoopLocalCam2::Driver d(CamWith({}));
        CoopLocalCam2::In in;
        in.feet = CoopLocalCam2::Vec3{p2[0], p2[1], p2[2]};
        in.adult = true;
        in.game_yaw = yaw;
        const auto out = d.Step(in);
        REQUIRE(out.look);
        CHECK(out.restarted);
        return *out.look;
    };
    const std::array<double, 3> p1d{p1[0], p1[1], p1[2]};
    // Before: player 1 on the line from player 2's eye to player 2, between them (M12a: eye at x -126.92).
    const CoopLocalSpawn::Vec3 before = CoopLocalSpawn::Place(1, p1, {1.0f, 0.0f, 0.0f}, std::nullopt);
    const auto lb = first_look(before);
    CHECK(FromLine(lb.eye, lb.target, p1d) < 0.05);
    CHECK(lb.eye[0] < p1[0]);
    // Now: player 1 well off that line.
    const CoopLocalSpawn::Vec3 now = CoopLocalSpawn::Place(1, p1, {1.0f, 0.0f, 0.0f}, yaw, SpawnWith(nullptr));
    const auto ln = first_look(now);
    CHECK(FromLine(ln.eye, ln.target, p1d) > 1.4);
    // ... and the eye at the normal adult distance (4.0 m) from player 2's target.
    const double d = std::hypot(ln.eye[0] - ln.target[0], ln.eye[1] - ln.target[1], ln.eye[2] - ln.target[2]);
    CHECK(d == doctest::Approx(4.0));
}

TEST_CASE("polish5 camera: a jump of its Link starts player 2's camera again, a walk does not") {
    CoopLocalCam2::Driver d(CamWith({}));
    CoopLocalCam2::In in;
    in.feet = CoopLocalCam2::Vec3{0, 0, 0};
    in.game_yaw = 0.0;
    CHECK(d.Step(in).restarted);   // (the first frame is a start)
    in.sticks = std::array<std::int32_t, 4>{0, 0, 32767, 0};   // (its right stick turns it away)
    for (int i = 0; i < 20; i++) CHECK_FALSE(d.Step(in).restarted);
    in.sticks.reset();
    in.feet = CoopLocalCam2::Vec3{0.1, 0, 0};   // (a walk)
    const auto walked = d.Step(in);
    CHECK_FALSE(walked.restarted);
    REQUIRE(walked.look);
    const double turned = std::atan2(walked.look->eye[0] - walked.look->target[0], walked.look->eye[2] - walked.look->target[2]);
    CHECK(std::fabs(turned) > 0.3);
    in.game_yaw = 1.0;
    in.feet = CoopLocalCam2::Vec3{40, -3, 12};   // (a void-out respawn: the same Link far away)
    const auto jumped = d.Step(in);
    CHECK(jumped.restarted);
    REQUIRE(jumped.look);
    CHECK(jumped.look->target[0] == doctest::Approx(40.0));   // (no spring across the jump)
    CHECK(std::atan2(jumped.look->eye[0] - jumped.look->target[0], jumped.look->eye[2] - jumped.look->target[2]) ==
          doctest::Approx(1.0));   // (behind it as player 1's camera looks)
    // A Link gone (a load) and back: a start too.
    in.feet.reset();
    CHECK_FALSE(d.Step(in).look);
    in.feet = CoopLocalCam2::Vec3{40, -3, 12};
    CHECK(d.Step(in).restarted);
}

TEST_CASE("polish5 camera: the restart switch off keeps the old spring across a jump") {
    CHECK(CamWith({}).restart);
    CHECK_FALSE(CamWith({{"LICHII_COOP_LOCAL_CAM2_RESTART", "0"}}).restart);
    CoopLocalCam2::Driver d(CamWith({{"LICHII_COOP_LOCAL_CAM2_RESTART", "0"}}));
    CoopLocalCam2::In in;
    in.feet = CoopLocalCam2::Vec3{0, 0, 0};
    in.game_yaw = 0.0;
    d.Step(in);
    in.feet = CoopLocalCam2::Vec3{40, 0, 0};
    const auto o = d.Step(in);
    CHECK_FALSE(o.restarted);
    REQUIRE(o.look);
    CHECK(o.look->target[0] < 20.0);   // (the spring is still on its way)
}

TEST_CASE("polish5 hud: the B button's sword is one of the pack's five swords") {
    using CoopLocalHud::SwordIcon;
    for (const char* s : {"Weapon_Sword_Kokiri", "Weapon_Sword_Master", "Weapon_Sword_Giant", "Weapon_Sword_BrokenGiant",
                          "Weapon_Sword_Biggoron"})
        CHECK(SwordIcon(s) == s);
    CHECK(SwordIcon("Weapon_Sword_DekuStick").empty());   // (the held stick's actor: no B icon in the pack)
    CHECK(SwordIcon("Weapon_Sword_").empty());
    CHECK(SwordIcon("").empty());
}

TEST_CASE("polish5 hud: an empty sword read says why, the save's own EquipWeapon") {
    using namespace CoopLocalHud;
    const auto sample = [](std::optional<std::string> weapon) {
        Reads r;
        r.read = [](std::uint64_t, void*, std::size_t) { return false; };
        r.get_string64 = [weapon](std::uint32_t h) -> std::optional<std::string> {
            return h == hash::kEquipWeapon ? weapon : std::nullopt;
        };
        return Sample(r, 0, false);
    };
    const Stats none = sample(std::string());   // (the saves of M10a-M13a: EquipWeapon "")
    CHECK(none.sword.empty());
    REQUIRE(none.weapon);
    CHECK(SwordText(none) == "none (no sword equipped in this save)");
    const Stats unread = sample(std::nullopt);
    CHECK_FALSE(unread.weapon);
    CHECK(SwordText(unread) == "none (EquipWeapon not read)");
    const Stats kokiri = sample(std::string("Weapon_Sword_Kokiri"));   // (M8's save)
    CHECK(kokiri.sword == "Weapon_Sword_Kokiri");
    CHECK(SwordText(kokiri) == "Weapon_Sword_Kokiri");
    const Stats stick = sample(std::string("Weapon_Sword_DekuStick"));
    CHECK(stick.sword.empty());
    CHECK(SwordText(stick) == "none (EquipWeapon 'Weapon_Sword_DekuStick' has no B icon)");
    CHECK_FALSE(none == kokiri);
}

TEST_CASE("safe spawn: Link's House doorway replay spawns Saria behind Link on walked floor, never inside doorframe wall") {
    using namespace CoopLocalSpawn;
    Trail trail;
    // Exact Link walk from ChaoticSPARTAN1's playtest log before Dm_Kokiri_0045: (-44.35, 118.38, 15.39) -> (-41.58, 118.40, 13.87)
    const int steps = 16;
    for (int i = 0; i <= steps; i++) {
        const float u = static_cast<float>(i) / static_cast<float>(steps);
        const Vec3 p{-44.35f + u * (-41.58f - -44.35f), 118.38f + u * 0.02f, 15.39f + u * (13.87f - 15.39f)};
        trail.Note(1.0 + 0.05 * i, p, "KokiriForest_Child", true);
    }
    // Cutscene starts (Dm_Kokiri_0045): grounded_context = false, trail must be preserved!
    const Vec3 link_door{-41.58f, 118.40f, 13.87f};
    trail.Note(3.0, link_door, "KokiriForest_Child", false);
    CHECK(trail.Size() > 0);
    // Link faces east (+X): back vector is (-1, 0, 0).
    const Vec3 saria = PlaceSafe(1, link_door, {1.0f, 0.0f, 0.0f}, trail, Vec3{-1.0f, 0.0f, 0.0f}, std::nullopt);
    // Must be directly behind Link (~0.85 m west/northwest along walked doorway), NOT +1.5 m south into the wall (+Z)!
    const float d = std::hypot(saria[0] - link_door[0], saria[2] - link_door[2]);
    CHECK(d >= 0.60f);
    CHECK(d <= 1.40f);
    CHECK(saria[0] < link_door[0]);   // behind Link (west), not into wall
    CHECK(std::fabs(saria[2] - link_door[2]) < 0.75f);   // stays inside open doorway (old bug was +1.47 m -> 15.34!)
    CHECK(std::fabs(saria[1] - link_door[1]) < 0.10f);
}

TEST_CASE("safe spawn: fresh scene load or teleport with no trail falls back to P1 exact spot (never blind offset)") {
    using namespace CoopLocalSpawn;
    Trail trail;
    const Vec3 p1{-122.5f, 98.5f, 62.0f};
    const Vec3 s = PlaceSafe(1, p1, {1.0f, 0.0f, 0.0f}, trail, Vec3{-1.0f, 0.0f, 0.0f}, 0.0);
    CHECK(s == p1);

    // Scene change clears trail -> exact P1 fallback.
    for (int i = 0; i < 10; i++) trail.Note(0.1 * i, {float(i) * 0.3f, 0.0f, 0.0f}, "SceneA", true);
    CHECK(trail.Size() > 0);
    trail.Note(2.0, p1, "SceneB", true);
    CHECK(PlaceSafe(1, p1, {1.0f, 0.0f, 0.0f}, trail, Vec3{-1.0f, 0.0f, 0.0f}, 0.0) == p1);

    // Off-switch LICHII_COOP_LOCAL_SPAWN_SAFE=0 restores legacy Place() offset.
    const Switches legacy = Switches::FromEnv([](const char* n) -> const char* {
        return std::strcmp(n, "LICHII_COOP_LOCAL_SPAWN_SAFE") == 0 ? "0" : nullptr;
    });
    CHECK_FALSE(legacy.safe);
    const Vec3 old = PlaceSafe(1, p1, {1.0f, 0.0f, 0.0f}, trail, std::nullopt, std::nullopt, legacy);
    CHECK(old[0] == doctest::Approx(p1[0] + 1.0f));
}

TEST_CASE("safe spawn: StuckGuard catches vertical ejection and wedged stick push, never false-triggers on normal play") {
    using CoopLocalSpawn::StuckGuard;
    using CoopLocalSpawn::Vec3;
    StuckGuard g;
    const Vec3 s0{10.0f, 5.0f, 20.0f};
    // Initial spawn frame
    CHECK(g.Step(10.0, 0x100, s0, true, false, true) == StuckGuard::Why::none);
    // Vertical ejection (+0.68 m like Link's bed) within 0.35 s while idle -> rescued once!
    CHECK(g.Step(10.1, 0x100, {10.0f, 5.68f, 20.0f}, true, false, true) == StuckGuard::Why::ejected);
    CHECK(g.Step(10.2, 0x100, {10.0f, 5.90f, 20.0f}, true, false, true) == StuckGuard::Why::none);   // at most once

    // New actor: wedged in wall while pushing stick for 0.8 s with <0.25 m movement -> rescued!
    CHECK(g.Step(20.0, 0x200, s0, false, true, true) == StuckGuard::Why::none);
    StuckGuard::Why w = StuckGuard::Why::none;
    for (int i = 1; i <= 10 && w == StuckGuard::Why::none; i++)
        w = g.Step(20.0 + 0.1 * i, 0x200, {10.05f, 5.02f, 20.04f}, false, true, true);
    CHECK(w == StuckGuard::Why::wedged);

    // Normal walking away (>0.25 m) never false-triggers.
    CHECK(g.Step(30.0, 0x300, s0, false, true, true) == StuckGuard::Why::none);
    for (int i = 1; i <= 15; i++)
        CHECK(g.Step(30.0 + 0.1 * i, 0x300, {10.0f + 0.3f * i, 5.0f, 20.0f}, false, true, true) ==
              StuckGuard::Why::none);
}

TEST_CASE("safe spawn: CoopLocalAway cutscene settle waits N frames and resets on chained cutscenes") {
    CoopLocalAway::Seat s(true, 10);
    CHECK(s.Step(1.0, {false, true}).hidden);
    // 5 non-cutscene frames -> still hidden (settling)
    for (int i = 0; i < 5; i++) {
        const auto o = s.Step(1.1 + 0.02 * i, {false, false});
        CHECK(o.hidden);
        CHECK_FALSE(o.arrive);
    }
    // Chained cutscene starts -> resets settle counter!
    CHECK(s.Step(1.3, {false, true}).hidden);
    for (int i = 0; i < 10; i++) {
        const auto o = s.Step(1.4 + 0.02 * i, {false, false});
        CHECK(o.hidden);
        CHECK_FALSE(o.arrive);
    }
    // 11th frame after cutscene end -> arrives cleanly!
    const auto arrived = s.Step(1.7, {false, false});
    CHECK_FALSE(arrived.hidden);
    CHECK(arrived.arrive);
}

namespace {
namespace T = CoopLocalTransition;
constexpr T::Actors kPair{0x100, 0x200};

T::Pair Approach(T::Follow& f, bool door = true) {
    T::Pair pos{{{10, 0, 0}, {0, 0, 0}}};
    for (int i = 0; i < 24; ++i) {
        pos[1][2] = i * 0.1f;
        f.Observe(kPair, pos, {false, door}, 0.02 * i);
    }
    return pos;
}
}  // namespace

TEST_CASE("local transition: P2 opens a shutter, P1 follows before the cinematic and after the scripted walk") {
    T::Follow f;
    auto pos = Approach(f);
    CHECK(f.Begin({"Common_Dungeon_OpenShutterMoveToPlusZ"}, 0) == 1);
    const auto enter = f.Step(kPair, pos, true);
    REQUIRE(enter);
    CHECK(enter->leader == 1);
    CHECK(enter->destination[2] < pos[1][2]);
    CHECK(T::Distance(enter->destination, pos[1]) < 1.35f);
    pos[0] = enter->destination;
    pos[1][2] += 4.0f;
    CHECK_FALSE(f.Step(kPair, pos, true));
    for (int i = 0; i < 6; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
    const auto leave = f.Step(kPair, pos, false);
    REQUIRE(leave);
    CHECK(leave->leader == 1);
    CHECK(leave->destination == pos[1]);
    CHECK_FALSE(f.Step(kPair, pos, false));
}

TEST_CASE("local transition: the nearby shutter must not lose the native actor chosen to open it") {
    constexpr auto shutter = "Common_Dungeon_OpenShutterWithLockMoveToPlusZ_FocusDeku";
    // The first two attempts left Link still while the script positioned
    // Saria at the latch despite Link pressing Open. Replay both pad orders.
    for (int user : {0, 1}) {
        for (const auto& observed : {T::Pair{{{-9.11f, 109.31f, 9.24f}, {-9.52f, 109.28f, 9.41f}}},
                                     T::Pair{{{-9.17f, 109.32f, 8.95f}, {-9.35f, 109.29f, 9.35f}}}}) {
            for (const bool crossed : {false, true}) {
                T::Follow f;
                auto pos = observed;
                if (user == 1) std::swap(pos[0], pos[1]);
                f.Observe(kPair, pos, {user == 0, user == 1}, 0.0);
                CHECK(f.Begin({shutter}, user) == user);
                REQUIRE(f.KeepShutterPair());
                pos[1 - user] = {-10.20f, 109.34f, 8.99f};
                CHECK_FALSE(f.Step(kPair, pos, true));
                CHECK(f.KeepShutterPair());
                if (crossed) {
                    pos[1 - user] = {-13.02f, 109.27f, 8.95f};
                    for (int i = 0; i < 6; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
                    const auto leave = f.Step(kPair, pos, false);
                    REQUIRE(leave);
                    CHECK(leave->leader == 1 - user);
                    CHECK(leave->destination == pos[1 - user]);
                } else {
                    for (int i = 0; i < 60; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
                }
                CHECK_FALSE(f.KeepShutterPair());
            }
        }
    }
    T::Follow far;
    far.Observe(kPair, {{{-9.97f, 109.32f, 9.19f}, {-6.63f, 109.52f, 10.11f}}}, {true, false}, 0.0);
    CHECK(far.Begin({shutter}, 0) == 0);
    CHECK_FALSE(far.KeepShutterPair());
}

TEST_CASE("local transition: P2 initiates but the native script walks only P1 through the door") {
    T::Follow f;
    auto pos = Approach(f);
    CHECK(f.Begin({"Common_Dungeon_OpenShutterMoveToPlusZ"}, 1) == 1);
    REQUIRE(f.Step(kPair, pos, true));
    pos[0] = pos[1];
    pos[0][2] += 4.0f;
    for (int i = 0; i < 6; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
    const auto leave = f.Step(kPair, pos, false);
    REQUIRE(leave);
    CHECK(leave->leader == 0);
    CHECK(leave->destination == pos[0]);
}

TEST_CASE("local transition: named actor overrides motion, prompts and incidental button presses") {
    T::Follow f;
    auto pos = Approach(f);
    CHECK(f.Begin({"Common_Dungeon_OpenShutterMoveToPlusZ", {0x100}}, 1) == 0);
    CHECK_FALSE(f.Step(kPair, pos, true));
    for (int i = 0; i < 6; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
    const auto leave = f.Step(kPair, pos, false);
    REQUIRE(leave);
    CHECK(leave->leader == 0);
}

TEST_CASE("local transition: automatic story and area triggers use movement and discard old positions at load") {
    for (const auto name : {"KokiriForest_Meet_DekuTree_MeetDekuTree_01", "Dm_SY_BancChangeGo", "Dungeon_FireWall"}) {
        T::Follow f;
        const auto pos = Approach(f, false);
        CHECK(f.Begin({name}, 0) == 1);
        REQUIRE(f.Step(kPair, pos, true));
        CHECK_FALSE(f.Step({0x100, 0x300}, pos, false));
        CHECK_FALSE(f.Active());
    }
}

TEST_CASE("local transition: broad follow remembers who hit the ladder eye while Link faced away") {
    T::Follow f(T::Mode::broad);
    const T::Pair pos{{{-53.84f,111.96f,13.04f}, {-50.11f,111.43f,11.79f}}};
    for (int i = 0; i < 24; ++i) f.Observe(kPair, pos, {}, i * .02);
    T::Request request{"InsideTheDekuTree_Gimmick_FallingLadder", {}, 1350};
    const T::Vec3 eye{-53.28332f,112.481575f,11.814846f}, target{-48.135002f,112.97271f,11.448541f};
    constexpr auto scene = "InsideTheDekuTree";
    REQUIRE(T::HitEye(request, scene, 1000, eye, target, pos[1]));
    CHECK_FALSE(T::HitEye(request, scene, 1000, eye, {-55,113,12}, pos[1]));
    CHECK_FALSE(T::HitEye(request, scene, 1000, eye, {-48,110,12}, pos[1]));
    CHECK_FALSE(T::HitEye(request, scene, 1000, eye, eye, pos[1]));
    CHECK_FALSE(T::HitEye(request, scene, 400, eye, target, pos[1]));
    CHECK_FALSE(T::HitEye(request, scene, 1340, eye, target, pos[1]));
    CHECK_FALSE(T::HitEye(request, scene, 1360, eye, target, pos[1]));
    CHECK_FALSE(T::HitEye(request, "KokiriForest_Child", 1000, eye, target, pos[1]));
    CHECK(f.Begin(request, 0) == 0);
    request.eye_shooter = 0x300;
    CHECK(f.Begin(request, 0) == 0);
    request.eye_shooter = kPair[1];
    CHECK(f.Begin(request, 0) == 1);
    const auto move = f.Step(kPair, pos, true);
    REQUIRE(move);
    CHECK(move->leader == 1);
    request.links = {kPair[0]};
    CHECK(f.Begin(request, 0) == 0);
    request.links = {};
    request.name = "InsideTheDekuTree_Gimmick_Other";
    CHECK_FALSE(T::HitEye(request, scene, 1000, eye, target, pos[1]));
    CHECK(f.Begin(request, 0) == 0);
}

TEST_CASE("local transition: falls and fire resets never pull the partner into danger") {
    for (const auto name : {"DmF_SY_FallDown", "Dungeon_FireReset", "OutOfNoEscapeArea"}) {
        T::Follow f;
        auto pos = Approach(f);
        CHECK(f.Begin({name, {0x200}}, 1) == (CoopLocalVoidOut::FireReturn(name) ? 1 : 0));
        CHECK_FALSE(f.Step(kPair, pos, true));
        pos[0] = {12, 3, 5};
        for (int i = 0; i < 6; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
        const auto leave = f.Step(kPair, pos, false);
        REQUIRE(leave);
        CHECK(leave->destination == pos[0]);
    }
}

TEST_CASE("local transition: a named P2 fire return passes the void gate and both follow the recovered actor") {
    namespace V = CoopLocalVoidOut;
    V::Gate gate;
    gate.SetActors(kPair[0], {kPair[1], 0, 0});
    gate.Publish({true, 1, true, true, 1, true});
    for (const auto name : {"FireReset", "ReturnFromFire", "Dungeon_ReturnFromFire"}) {
        const auto d = gate.OnRequest(name, {kPair[1]}, 1010);
        CHECK(d.verdict == V::Verdict::pass);
        CHECK(d.asker == 1);
        T::Follow f;
        auto pos = Approach(f, false);
        CHECK(f.Begin({name, {kPair[1]}}, 0) == 1);
        CHECK_FALSE(f.Step(kPair, pos, true));
        for (int i = 0; i < 9; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
        pos[1] = {20, 14, 4};
        for (int i = 0; i < 6; ++i) {
            pos[1][1] -= 0.3f;
            CHECK_FALSE(f.Step(kPair, pos, false));
        }
        for (int i = 0; i < 5; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
        const auto move = f.Step(kPair, pos, false);
        REQUIRE(move);
        CHECK(move->leader == 1);
        CHECK(move->destination == pos[1]);
    }
    CHECK(gate.OnRequest("DmF_SY_FallDown", {kPair[1]}, 1011).verdict == V::Verdict::refuse);
    CHECK_FALSE(T::Shared("Dungeon_FireWall_Smoke"));
    CHECK_FALSE(T::Shared("Dungeon_FireResetSmoke"));
    CHECK_FALSE(T::Shared("Dungeon_ReturnFromFire_Effect"));
}

TEST_CASE("local transition: confirmed P2 fall returns both players to the initiator's approach") {
    namespace V = CoopLocalVoidOut;
    V::Gate gate;
    gate.SetActors(kPair[0], {kPair[1], 0, 0});
    gate.Publish({true, 1, true, true, 1, true});
    T::FallReturn r;
    for (int i = 0; i <= 28; ++i) r.Observe(kPair, {0.1f * i, 100, 0}, "Move", 1000 + i * 20);
    r.Observe(kPair, {3.4f, 99, 0}, "Fall", 1700);
    const T::Vec3 pit{5, 75, 0};
    CHECK_FALSE(r.SpawnAt());
    SUBCASE("P1 and unproven falls stay native") {
        CHECK(gate.OnRequest("DmF_SY_FallDown", {kPair[0]}, 2010).verdict == V::Verdict::pass);
        CHECK(gate.TakeRefusal(1) == V::Kind::none);
        r.Begin(V::Kind::none, kPair, pit, 2150);
        CHECK_FALSE(r.SpawnAt());
        return;
    }
    SUBCASE("game over cannot turn into a fall") {
        CHECK(gate.OnRequest("DmF_SY_GameOver", {kPair[1]}, 2010).verdict == V::Verdict::refuse);
        const auto kind = gate.TakeRefusal(1);
        CHECK(kind == V::Kind::game_over);
        r.Begin(kind, kPair, pit, 2150);
        CHECK_FALSE(r.SpawnAt());
        return;
    }
    CHECK(gate.OnRequest("DmF_SY_FallDown", {kPair[1]}, 2010).verdict == V::Verdict::refuse);
    const auto kind = gate.TakeRefusal(1);
    CHECK(kind == V::Kind::fall);
    CHECK(gate.TakeRefusal(1) == V::Kind::none);
    SUBCASE("a new actor must arrive where P2 actually walked") {
        r.Begin(kind, kPair, pit, 2150);
        const auto safe = r.SpawnAt(kPair[0]);
        REQUIRE(safe);
        CHECK_FALSE(r.SpawnAt(0x700));
        CHECK((*safe)[0] >= 1.4f);
        CHECK((*safe)[0] <= 2.2f);
        CHECK((*safe)[1] == 100);
        CHECK((*safe)[2] == 0);
        const T::Actors fresh{kPair[0], 0x400};
        r.Observe(fresh, pit, "Fall", 2300);
        CHECK_FALSE(r.Arrive(fresh, *safe, "Wait", 2300));
        CHECK(r.Settling());
        CHECK_FALSE(r.Arrive(fresh, *safe, "Wait", 2539));
        const auto move = r.Arrive(fresh, *safe, "Wait", 2540);
        REQUIRE(move);
        CHECK(move->leader == 1);
        CHECK(move->actors == fresh);
        CHECK(move->destination == *safe);
        CHECK_FALSE(r.Arrive(fresh, *safe, "Wait", 2600));
        CHECK_FALSE(r.SpawnAt());
    }
    SUBCASE("failed recreation cannot pull P1 into the abyss") {
        r.Begin(kind, kPair, pit, 2150);
        CHECK_FALSE(r.Arrive({kPair[0], 0x400}, pit, "Fall", 2300));
        CHECK_FALSE(r.SpawnAt());
    }
    SUBCASE("never reuse an approach after an actor change, a long fall or a large warp") {
        auto stale = r;
        stale.Begin(kind, kPair, pit, 7800);
        CHECK_FALSE(stale.SpawnAt());
        auto distant = r;
        distant.Begin(kind, kPair, {19, 75, 0}, 2150);
        CHECK_FALSE(distant.SpawnAt());
        r.Begin(kind, {kPair[0], 0x300}, pit, 2150);
        CHECK_FALSE(r.SpawnAt());
    }
    SUBCASE("no local return from a ladder, dangling ledge, steep descent or unknown command") {
        for (const auto anim : {"LadderWait", "CliffHold", "Fall", "Jump", "", "Move"}) {
            r.Reset();
            for (int i = 0; i <= 28; ++i)
                r.Observe(kPair, {0.1f * i, std::string_view(anim) == "Move" ? 100 - i * .2f : 100.f, 0},
                          anim, 1000 + i * 20);
            r.Begin(kind, kPair, pit, 2150);
            CHECK_FALSE(r.SpawnAt());
        }
    }
}

TEST_CASE("local transition: an airborne starter cannot take the other player into the air") {
    T::Follow f;
    auto pos = Approach(f);
    pos[1][1] += 1.0f;
    f.Observe(kPair, pos, {}, 0.5);
    CHECK(f.Begin({"Demo_Adventure", {0x200}}, 0) == 1);
    CHECK_FALSE(f.Step(kPair, pos, true));
    for (int i = 0; i < 50; ++i) {
        pos[1][1] -= 0.3f;
        CHECK_FALSE(f.Step(kPair, pos, false));
    }
    CHECK_FALSE(f.Active());
}

TEST_CASE("local transition: a motionless ladder, ledge or jump apex is not a floor") {
    for (const auto command : {"LadderWait", "LadderUp", "ClimbWait", "CliffHoldBack", "JumpNearCriff", "Fall"}) {
        T::Follow f;
        auto pos = Approach(f);
        const T::Animations suspended{"Wait", command};
        for (int frame = 0; frame < 24; ++frame)
            f.Observe(kPair, pos, {}, 0.5 + frame * 0.02, suspended);
        CHECK(f.Begin({"Demo_Adventure", {kPair[1]}}, 0) == 1);
        CHECK_FALSE(f.Step(kPair, pos, true, {"Wait", "EvtWait"}));
        for (int frame = 0; frame < 120; ++frame) CHECK_FALSE(f.Step(kPair, pos, false, suspended));
        REQUIRE(f.Active());
        pos[1] = {1, 2, 3};
        // A hanging follower cannot prevent a move to the grounded starter.
        for (int frame = 0; frame < 6; ++frame) CHECK_FALSE(f.Step(kPair, pos, false, {"LadderWait", "Wait"}));
        const auto move = f.Step(kPair, pos, false, {"LadderWait", "Wait"});
        REQUIRE(move);
        CHECK(move->leader == 1);
        CHECK(move->destination == pos[1]);
    }
}

TEST_CASE("local transition: a hanging collector can reunite at the ledge they just left") {
    for (int k : {0, 1}) {
        T::Follow f;
        auto pos = Approach(f, false);
        const T::Animations hanging = k ? T::Animations{"Wait", "CliffHoldBack"} : T::Animations{"CliffHold", "Wait"};
        for (int i = 0; i < 4; ++i) {
            pos[k][1] -= 0.3f;
            f.Observe(kPair, pos, {}, 0.5 + i * 0.02, hanging);
        }
        CHECK(f.Begin({"Dm_SY_Get", {kPair[k]}}, k) == k);
        CHECK_FALSE(f.Step(kPair, pos, true));
        const auto move = f.Step(kPair, pos, false, hanging);
        REQUIRE(move);
        CHECK(move->anchor == pos[k]);
        CHECK(move->destination[1] == 0.0f);
        CHECK(move->leader == k);
    }
}

TEST_CASE("local transition: a brief post-jump landing on the Crater boulder cannot replace the approach") {
    for (const T::Vec3 bank : {T::Vec3{-30.38f, 120.82f, 19.36f}, T::Vec3{-36.65f, 117.85f, -7.8f}}) {
        T::FallReturn r;
        for (int i = 0; i <= 40; ++i) r.Observe(kPair, bank, "Wait", 1000 + i * 20);
        r.Observe(kPair, {bank[0] + .7f, bank[1] + .6f, bank[2]}, "Jump", 2000);
        for (int i = 0; i < 23; ++i)
            r.Observe(kPair, {bank[0] + 1.8f + .09f * i, bank[1] + .6f, bank[2]}, "Move", 2420 + i * 20);
        const T::Vec3 pit{bank[0] + 8.f, 106.3f, bank[2]};
        r.Observe(kPair, pit, "Fall", 3550);
        r.Begin(CoopLocalVoidOut::Kind::fall, kPair, pit, 3600);
        REQUIRE(r.SpawnAt() == bank);
        const T::Actors returned{kPair[0], 0x400};
        CHECK_FALSE(r.Arrive(returned, bank, "Wait", 8600));
        CHECK_FALSE(r.Arrive(returned, bank, "Fall", 8760));
        CHECK_FALSE(r.Arrive(returned, pit, "Fall", 8900));
        CHECK_FALSE(r.Settling());
        CHECK_FALSE(r.SpawnAt());
    }
}

TEST_CASE("local transition: fire recovery cannot reuse a ledge and pending holds expire on a new actor") {
    T::Follow f;
    auto pos = Approach(f, false);
    CHECK(f.Begin({"FireReset", {kPair[1]}}, 0) == 1);
    CHECK_FALSE(f.Step(kPair, pos, true));
    pos[1][1] -= 1.2f;
    for (int frame = 0; frame < 90; ++frame)
        CHECK_FALSE(f.Step(kPair, pos, false, {"Wait", "CliffHoldBack"}));
    CHECK(f.Active());
    CHECK_FALSE(f.Step({0x100, 0x300}, pos, false));
    CHECK_FALSE(f.Active());
}

TEST_CASE("local transition: ignore stale requests, dialogue, items, game over and unknown requests") {
    T::Inbox inbox;
    inbox.Accepted("Dm_SY_BancChangeGo", {}, 12);
    CHECK(inbox.Take(1013).name.empty());
    inbox.Accepted("Dm_SY_BancChangeGo", {}, 1100);
    CHECK(inbox.Take(1150).name == "Dm_SY_BancChangeGo");
    CHECK(inbox.Take(1151).name.empty());
    for (const auto name : {"Talk_Deku_01", "Dm_SY_GetOther", "Obj_Rupee_Blue", "Npc_Kokiri_Mido", "DmF_SY_GameOver",
                            "Delayed_GameOver", "Signboard", "Unknown", ""}) {
        T::Follow f;
        const auto pos = Approach(f);
        CHECK(f.Begin({name, {0x200}}, 0) == 0);
        CHECK_FALSE(f.Step(kPair, pos, true));
        CHECK_FALSE(f.Active());
    }
}

TEST_CASE("local transition: identify actual system demos without promoting personal actions or auxiliary requests") {
    for (const auto name : {"Dm_SY_Ocarina", "Dm_SY_Ocarina_SariaSong", "Dm_SY_Ocarina_SunSong",
                            "Dm_SY_DrinkBottle", "Dm_SY_DrinkPoe", "Dm_SY_InsertBottle", "Dm_SY_MessageBottle",
                            "Dm_SY_Get_WithoutPlayer", "Dm_SY_TreasureBox", "TreasureBox_Appear",
                            "GerudoFortress_Adult_CheckRestrictedDoor", "Npc_Gerudo_004_GerudoTrainingGround_FinishTalk_AfterWarp",
                            "Dm_Awake_Fire_Effect", "Dm_FireTemple_BossIn_Env", "Dm_SY_BancChangeGo_Effect"})
        CHECK_FALSE(T::Shared(name));
    for (const auto name : {"Dm_SY_Ocarina_move", "Dm_SY_Ocarina_move_Ed", "Dm_SY_BancChange_EscapeDungeon",
                            "Common_Dungeon_OpenDungeonDoorSingleChainLockMove", "Common_Dungeon_OpenDungeonDoorSingleMove",
                            "Common_Dungeon_WarpFromBossArea", "InsideTheDekuTree_BossArea_Warp", "SageOfSpirit_MiddleBossStart",
                            "Common_Dungeon_OpenDungeonDoorSingleMoveToPlusZ", "DeathMountainTrail_ToGoronCity",
                            "EscapeFromCrumblingGanonCastle_EscapeComplete", "Talk_Deku_01_Attacked"})
        CHECK(T::Shared(name));
    CHECK_FALSE(T::Shared("Talk_Deku_01"));
    T::Inbox inbox;
    inbox.Accepted("Dm_FireTemple_BossIn", {0x200}, 12);
    inbox.Accepted("Dm_FireTemple_BossIn_Effect", {}, 13);
    inbox.Accepted("Dm_FireTemple_BossIn_Env", {}, 14);
    CHECK(inbox.Take(15).links[0] == 0x200);
}

TEST_CASE("local transition: the outer story trigger remembers who entered before a nested demo runs") {
    for (const auto name : {"InsideTheDekuTree_BossArea_ShutIn", "Get_StoneOfFire_AppearBoss",
                            "ForestTemple_SageOfForest_PhantomGanonAppearance", "EscapeFromCrumblingGanonCastle_2F_FallDown",
                            "Market_Child_Field_ChildToAdult", "Market_Adult_Field_AdultToChild"}) {
        CAPTURE(name);
        T::Follow f;
        const auto pos = Approach(f);
        CHECK(f.Begin({name, {0x200}}, 0) == 1);
        const auto move = f.Step(kPair, pos, true);
        REQUIRE(move);
        CHECK(move->leader == 1);
    }
    CHECK_FALSE(CoopLocalItemEvent::StoryTrigger("Window_InsideTheDekuTree_BossArea_ShutIn"));
    CHECK_FALSE(CoopLocalItemEvent::StoryTrigger("Get_StoneOfFire_AppearBoss_Effect"));
    CHECK_FALSE(CoopLocalItemEvent::StoryTrigger("Dm_SY_DrinkBottle"));
    T::Inbox inbox;
    inbox.Accepted("ForestTemple_SageOfForest_PhantomGanonAppearance", {0x200}, 50);
    inbox.Accepted("Dm_ForestTemple_BossIn", {0x100}, 52);
    auto request = inbox.Take(55);
    CHECK(request.name == "ForestTemple_SageOfForest_PhantomGanonAppearance");
    CHECK(request.links[0] == 0x200);
    inbox.Accepted("InsideTheDekuTree_BossArea_ShutIn", {0x200}, 60);
    inbox.Accepted("Dm_Kokiri_0070", {0x100}, 62);
    CHECK(inbox.Take(65).name == "Dm_Kokiri_0070");
    inbox.Accepted("InsideTheDekuTree_BossArea_ShutIn", {0x200}, 70);
    inbox.Accepted("Dm_Deku_0003", {0x100}, 1071);
    CHECK(inbox.Take(1072).name == "Dm_Deku_0003");
}

TEST_CASE("local transition: room puzzles and item presentations let each player keep their position") {
    for (const auto name : {"InsideTheDekuTree_Gimmick_RoomD_PlatformUp", "InsideTheDekuTree_Gimmick_FallingLadder",
                            "InsideTheDekuTree_Gimmick_CandleAndSpiderWeb", "InsideTheDekuTree_Gimmick_RoomF_EyeSwitch",
                            "InsideTheDekuTree_Gimmick_RoomG_WaterLevelDrop", "InsideTheDekuTree_Gimmick_RoomH_CandleStick",
                            "InsideTheDekuTree_GetCompass", "Dm_SY_Get", "Dm_SY_GetInEvent", "Dm_SY_TreasureboxSmall",
                            "Dm_SY_ShopGet"}) {
        CAPTURE(name);
        for (int seat : {0, 1}) {
            T::Follow f;
            auto pos = Approach(f, false);
            CHECK(f.Begin({name, {kPair[seat]}}, 1 - seat) == seat);
            REQUIRE(f.KeepCutawayPair());
            for (int i = 0; i < 90; ++i) CHECK_FALSE(f.Step(kPair, pos, true));
            pos[seat][2] += 0.8f;  // lining up with the chest
            CHECK_FALSE(f.Step(kPair, pos, false));
            CHECK_FALSE(f.Active());
            CHECK_FALSE(f.KeepCutawayPair());
            pos[seat][2] += 4.f;  // movement after control returns is private
            for (int i = 0; i < 10; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
        }
    }
}

TEST_CASE("local transition: a puzzle script that actually moves one player waits for their landing") {
    for (int seat : {0, 1}) {
        T::Follow f;
        auto pos = Approach(f, false);
        CHECK(f.Begin({"InsideTheDekuTree_Gimmick_RoomD_PlatformUp", {kPair[1 - seat]}}, 0) == 1 - seat);
        pos[seat][2] += 4.f;  // moved before the first event frame
        CHECK_FALSE(f.Step(kPair, pos, true));
        T::Animations anim{};
        anim[seat] = "Jump";
        for (int i = 0; i < 10; ++i) CHECK_FALSE(f.Step(kPair, pos, false, anim));
        for (int i = 0; i < 6; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
        const auto move = f.Step(kPair, pos, false);
        REQUIRE(move);
        CHECK(move->leader == seat);
        CHECK(move->destination == pos[seat]);
    }
    for (const auto name : {"ShadowTemple_Gimmick_Departure", "Dungeon_Gimmick_OpenShutter",
                            "Dungeon_Gimmick_FireWall", "InsideTheDekuTree_BossArea_ShutIn"}) {
        T::Follow f;
        const auto pos = Approach(f, false);
        CHECK(f.Begin({name, {kPair[1]}}, 0) == 1);
        CHECK_FALSE(f.KeepCutawayPair());
        REQUIRE(f.Step(kPair, pos, true));
    }
}

TEST_CASE("local transition: broad follow retains both actors until the partner joins the collector") {
    for (int seat : {0, 1}) {
        T::Follow f(T::Mode::broad);
        const auto pos = Approach(f);
        CHECK(f.Begin({"Dm_SY_Get"}, 1 - seat, seat) == seat);
        for (int i = 0; i < 90; ++i) CHECK_FALSE(f.Step(kPair, pos, true));
        for (int i = 0; i < 6; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
        const auto leave = f.Step(kPair, pos, false);
        REQUIRE(leave);
        CHECK(leave->actors == kPair);
        CHECK(leave->leader == seat);
        CHECK(leave->destination == pos[seat]);
        CHECK_FALSE(f.Step(kPair, pos, false));
    }
    T::Follow f;
    const auto pos = Approach(f, false);
    CHECK(f.Begin({"Dm_SY_Get"}, 0) == 1);
    CHECK_FALSE(f.Step(kPair, pos, true));
    CHECK_FALSE(f.Step({0x100, 0x300}, pos, false));
    CHECK_FALSE(f.Active());
}

TEST_CASE("local transition: a scripted house exit uses OpenForEvent even when its name does not say door") {
    T::Follow f;
    const T::Pair pos{{{10, 0, 0}, {0, 0, 0}}};
    for (int i = 0; i < 12; ++i) f.Observe(kPair, pos, {false, true}, 0.02 * i);
    CHECK(f.Begin({"Dm_Kokiri_0045"}, 0) == 1);
    const auto move = f.Step(kPair, pos, true);
    REQUIRE(move);
    CHECK(move->leader == 1);
    CHECK(move->destination == pos[1]);
}

TEST_CASE("local transition: broad follow joins the player at the chest after its presentation") {
    CHECK_FALSE(T::Shared("Forest_NearTreasureBox"));
    CHECK_FALSE(CoopLocalItemEvent::Chest("InsideTheDekuTree_Gimmick_FallingLadder"));
    CHECK_FALSE(T::Shared("Dungeon_AppearTreasureBox_06"));
    for (const auto name : {"KokiriForest_TreasureBox_NaviChatOff", "Dungeon_TreasureBox_NaviChatOff",
                            "TreasureBox_Open", "Room_OpenTreasureBox", "Dm_SY_Treasurebox", "Dm_SY_TreasureboxSmall",
                            "Get_StoneOfForest_GetSword", "InsideTheDekuTree_GetSlingShot", "ForesetTemple_GetBossKey",
                            "InsideJabuJabuBelly_TreasureBoxWithRuto09", "SageOfSpirit_NaboorIsTakenAway",
                            "WaterTemple_Room07_LongHook_FocusOnGimmick"}) {
        T::Follow f(T::Mode::broad);
        const auto pos = Approach(f);
        CHECK(f.Begin({name}, 0, 0) == 1);
        CHECK_FALSE(f.Step(kPair, pos, true));
        for (int i = 0; i < 6; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
        const auto move = f.Step(kPair, pos, false);
        REQUIRE(move);
        CHECK(move->leader == 1);
        CHECK(move->destination == pos[1]);
    }
}

TEST_CASE("local transition: broad follow joins the customer after the full shop transaction") {
    for (int buyer : {0, 1}) {
        T::Follow f(T::Mode::broad);
        const auto pos = Approach(f);
        CHECK(f.Begin({"Dm_SY_ShopGet"}, buyer, 1 - buyer) == buyer);
        CHECK(f.Begin({"Dm_SY_GetInEvent"}, buyer, 1 - buyer) == buyer);
        CHECK(f.Begin({"Npc_Kokiri_001_Shop_Child_DC0_TT"}, buyer, 1 - buyer) == buyer);
        for (int frame = 0; frame < 180; ++frame) CHECK_FALSE(f.Step(kPair, pos, true));
        for (int i = 0; i < 6; ++i) CHECK_FALSE(f.Step(kPair, pos, false));
        const auto move = f.Step(kPair, pos, false);
        REQUIRE(move);
        CHECK(move->leader == buyer);
        CHECK(move->actors == kPair);
        CHECK(move->destination == pos[buyer]);
    }
    CHECK_FALSE(T::Shared("Npc_Kokiri_011_Child_D_T"));
    CHECK_FALSE(T::Shared("Npc_Kokiri_001_Shop_Child_Conversation"));
}
