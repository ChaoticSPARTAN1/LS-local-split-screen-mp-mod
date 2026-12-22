// SPDX-License-Identifier: GPL-3.0-or-later
// RC3.0.2 unit tests: view + 8 save/restore, live-view-yaw PadTurn, P2 FollowCam full ROM & Y-axis,
// AimCam Y-axis / X-stick / ground clearance, and controls audit fixes. Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>

#include "coop_local_aim.h"
#include "coop_local_cam2.h"
#include "coop_local_input.h"
#include "coop_local_join.h"
#include "coop_local_ocarina_self.h"
#include "coop_local_pad.h"
#include "coop_local_pause_saria.h"
#include "coop_local_split.h"
#include "coop_local_view_restore.h"

namespace {

struct FakeMem {
    std::unordered_map<std::uint64_t, std::uint8_t> bytes;
    template <typename T>
    void Put(std::uint64_t addr, const T& val) {
        const auto* p = reinterpret_cast<const std::uint8_t*>(&val);
        for (std::size_t i = 0; i < sizeof(T); ++i) bytes[addr + i] = p[i];
    }
    template <typename T>
    T Get(std::uint64_t addr) const {
        T val{};
        auto* p = reinterpret_cast<std::uint8_t*>(&val);
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            const auto it = bytes.find(addr + i);
            p[i] = it == bytes.end() ? 0 : it->second;
        }
        return val;
    }
    CoopLocalViewRestore::ReadFn Reader() const {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            auto* dst = static_cast<std::uint8_t*>(out);
            for (std::size_t i = 0; i < n; ++i) {
                const auto it = bytes.find(a + i);
                if (it == bytes.end()) return false;
                dst[i] = it->second;
            }
            return true;
        };
    }
    CoopLocalViewRestore::WriteFn Writer() {
        return [this](std::uint64_t a, const void* in, std::size_t n) {
            const auto* src = static_cast<const std::uint8_t*>(in);
            for (std::size_t i = 0; i < n; ++i) bytes[a + i] = src[i];
            return true;
        };
    }
};

CoopLocalViewRestore::Switches VrEnv(const std::map<std::string, std::string>& env) {
    return CoopLocalViewRestore::Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

CoopLocalCam2::Switches CamEnv(const std::map<std::string, std::string>& env) {
    return CoopLocalCam2::Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

}  // namespace

TEST_CASE("view restore: saves P1 matrix before P2 overwrite and restores it before next calc frame") {
    namespace VR = CoopLocalViewRestore;
    constexpr std::uint64_t kMain = 0x80020000ULL;
    constexpr std::uint64_t kSingleton = 0x100000ULL;
    constexpr std::uint64_t kMgr = 0x100100ULL;
    constexpr std::uint64_t kCams = 0x100200ULL;
    constexpr std::uint64_t kCam = 0x100300ULL;
    constexpr std::uint64_t kView = 0x100400ULL;

    FakeMem mem;
    mem.Put(kMain + VR::kCameraMgrSingletonOff, kSingleton);
    mem.Put(kSingleton, kMgr);
    mem.Put(kMgr + 32, std::uint32_t{1});
    mem.Put(kMgr + 40, kCams);
    mem.Put(kCams, kCam);
    mem.Put(kCam + 120, kView);
    mem.Put(kView, kMain + VR::kLookAtVtableOff);

    const double p1_eye[3] = {0.0, 2.0, 4.0}, p1_tgt[3] = {0.0, 1.0, 0.0};
    const double p2_eye[3] = {4.0, 2.0, 0.0}, p2_tgt[3] = {0.0, 1.0, 0.0};
    VR::Mat34 p1_mat{}, p2_mat{};
    REQUIRE(VR::BuildViewMatrix(p1_eye, p1_tgt, p1_mat));
    REQUIRE(VR::BuildViewMatrix(p2_eye, p2_tgt, p2_mat));
    mem.Put(kView + VR::kViewMatOff, p1_mat);

    // Default is read-only (live_turn=true, restore=false); opt-in LICHII_COOP_LOCAL_VIEW_RESTORE=1 enables write restore.
    VR::Guard ro(VrEnv({}));
    CHECK_FALSE(ro.Switch().restore);
    CHECK(ro.Switch().live_turn);
    CHECK_FALSE(ro.SaveBeforeOverwrite(mem.Reader(), kMain, p2_eye, p2_tgt));
    CHECK(ro.LastWrittenYaws().p2.has_value());

    VR::Guard guard(VrEnv({{"LICHII_COOP_LOCAL_VIEW_RESTORE", "1"}}));
    REQUIRE(guard.SaveBeforeOverwrite(mem.Reader(), kMain, p2_eye, p2_tgt));
    // Simulate oot_coop_view overwriting view + 8 with P2's matrix.
    mem.Put(kView + VR::kViewMatOff, p2_mat);
    const auto live_p2 = guard.ReadLiveYaw(mem.Reader(), kMain);
    REQUIRE(live_p2.has_value());
    CHECK(*live_p2 == doctest::Approx(CoopLocalSplit::kPi / 2.0).epsilon(1e-4));

    // At HOS_COOP_SITE_FRAME, RestoreIfPending puts P1's exact matrix back.
    REQUIRE(guard.RestoreIfPending(mem.Reader(), mem.Writer(), kMain));
    const VR::Mat34 after = mem.Get<VR::Mat34>(kView + VR::kViewMatOff);
    CHECK(VR::MatchesMat(after, p1_mat, 1e-6f));
    const auto live_p1 = guard.ReadLiveYaw(mem.Reader(), kMain);
    REQUIRE(live_p1.has_value());
    CHECK(*live_p1 == doctest::Approx(0.0).epsilon(1e-4));

    // Compare-before-write: if game already wrote a fresh matrix, never clobber it.
    REQUIRE(guard.SaveBeforeOverwrite(mem.Reader(), kMain, p2_eye, p2_tgt));
    const double fresh_eye[3] = {0.0, 2.0, -4.0};
    VR::Mat34 fresh_mat{};
    REQUIRE(VR::BuildViewMatrix(fresh_eye, p1_tgt, fresh_mat));
    mem.Put(kView + VR::kViewMatOff, fresh_mat);
    CHECK_FALSE(guard.RestoreIfPending(mem.Reader(), mem.Writer(), kMain));
    CHECK(VR::MatchesMat(mem.Get<VR::Mat34>(kView + VR::kViewMatOff), fresh_mat, 1e-6f));
    CHECK(guard.Snapshot().skipped_changed == 1);

    // Off-switch disables live_turn; verify fallback chain *(main+0x4e919e0) -> +0x248 -> +0x8.
    VR::Guard off(VrEnv({{"LICHII_COOP_LOCAL_VIEW_RESTORE", "0"}, {"LICHII_COOP_LOCAL_LIVE_TURN", "0"}}));
    CHECK_FALSE(off.SaveBeforeOverwrite(mem.Reader(), kMain, p2_eye, p2_tgt));
    CHECK_FALSE(off.ReadLiveYaw(mem.Reader(), kMain).has_value());

    FakeMem fb;
    constexpr std::uint64_t kFbObj = 0x200000ULL, kFbHolder = 0x200100ULL, kFbView = 0x200200ULL;
    fb.Put(kMain + VR::kCameraMgrFallbackOff, kFbObj);
    fb.Put(kFbObj + 0x248, kFbHolder);
    fb.Put(kFbHolder + 0x8, kFbView);
    fb.Put(kFbView, kMain + VR::kLookAtVtableOff);
    CHECK(VR::ResolveGameplayView(fb.Reader(), kMain) == kFbView);
}

TEST_CASE("live turn: P2 and P1 sticks match their own camera on both restored and unrestored frames") {
    constexpr std::uint64_t kCompP1 = 0x2000ULL, kCompP2 = 0x3000ULL;
    constexpr std::uint64_t kActorP1 = 0x4000ULL, kActorP2 = 0x5000ULL;
    FakeMem mem;
    mem.Put(kCompP1 + CoopLocalPad::addr::kComponentActor, kActorP1);
    mem.Put(kCompP2 + CoopLocalPad::addr::kComponentActor, kActorP2);

    CoopLocalInput::Players players;
    players.Set(1, kActorP2);

    CoopLocalPad::Router router;
    const double p1_yaw = 0.0;
    const double p2_yaw = CoopLocalSplit::kPi / 2.0;   // P2 camera rotated +90 deg relative to P1
    router.SetTurn(1, CoopLocalSplit::TurnFor(p2_yaw, p1_yaw, 1));
    router.SetCameraYaws(1, p2_yaw, p1_yaw, 1, true);

    // Case 1: view + 8 restored to P1 (live_yaw = 0.0).
    // P2 holds forward (0, 1) -> rotated by +90 deg -> (-1, 0); P1 untouched (0, 1).
    float a2[2] = {0.0f, 1.0f}, b2[2] = {0.0f, 0.0f};
    bool p1_fix = false, p2_diff = false;
    router.TurnLive(kCompP2, a2, b2, players, mem.Reader(), p1_yaw, &p1_fix, &p2_diff);
    CHECK(a2[0] == doctest::Approx(-1.0f).epsilon(1e-4));
    CHECK(a2[1] == doctest::Approx(0.0f).epsilon(1e-4));
    CHECK_FALSE(p2_diff);

    float a1[2] = {0.0f, 1.0f}, b1[2] = {0.0f, 0.0f};
    router.TurnLive(kCompP1, a1, b1, players, mem.Reader(), p1_yaw, &p1_fix, &p2_diff);
    CHECK(a1[0] == doctest::Approx(0.0f).epsilon(1e-4));
    CHECK(a1[1] == doctest::Approx(1.0f).epsilon(1e-4));
    CHECK_FALSE(p1_fix);

    // Case 2: view + 8 briefly still holds P2 (live_yaw = +pi/2).
    // P2 gets 0 rotation (no double-rotation!), P1 gets -pi/2 compensation (no pull toward P2!).
    a2[0] = 0.0f, a2[1] = 1.0f;
    router.TurnLive(kCompP2, a2, b2, players, mem.Reader(), p2_yaw, &p1_fix, &p2_diff);
    CHECK(a2[0] == doctest::Approx(0.0f).epsilon(1e-4));
    CHECK(a2[1] == doctest::Approx(1.0f).epsilon(1e-4));
    CHECK(p2_diff);

    a1[0] = 0.0f, a1[1] = 1.0f;
    router.TurnLive(kCompP1, a1, b1, players, mem.Reader(), p2_yaw, &p1_fix, &p2_diff);
    CHECK(a1[0] == doctest::Approx(1.0f).epsilon(1e-4));
    CHECK(a1[1] == doctest::Approx(0.0f).epsilon(1e-4));
    CHECK(p1_fix);
}

TEST_CASE("live turn: ladder input stays vertical across both cameras and only for the climbing actor") {
    constexpr std::uint64_t c1 = 0x2000, c2 = 0x3000, p1 = 0x4000, p2 = 0x5000;
    FakeMem mem;
    mem.Put(c1 + CoopLocalPad::addr::kComponentActor, p1);
    mem.Put(c2 + CoopLocalPad::addr::kComponentActor, p2);
    CoopLocalInput::Players players;
    players.Set(1, p2);
    CoopLocalPad::Router router;
    constexpr double opposite = CoopLocalSplit::kPi;
    router.SetTurn(1, CoopLocalSplit::TurnFor(opposite, 0., 1));
    router.SetCameraYaws(1, opposite, 0., 1, true);
    const auto check = [&](std::uint64_t component, std::optional<double> live, float sign) {
        for (const float held : {-1.f, 1.f}) {
            float stick[2] = {0.f, held}, look[2] = {.3f, -.4f};
            router.TurnLive(component, stick, look, players, mem.Reader(), live);
            CHECK(std::fabs(stick[0]) < .0001f);
            CHECK(stick[1] == doctest::Approx(sign * held));
            CHECK(look[0] == .3f);
            CHECK(look[1] == -.4f);
        }
    };
    router.ObserveClimb(1, p2, "LadderUpReadySt");
    check(c2, 0., 1.f);
    check(c2, opposite, 1.f);
    check(c2, std::nullopt, 1.f);
    check(c1, opposite, -1.f);
    router.ObserveClimb(0, p1, "LadderDown");
    router.ObserveClimb(1, p2, "LadderWait");
    for (double live : {0., opposite}) {
        check(c1, live, 1.f);
        check(c2, live, 1.f);
    }
    router.ObserveClimb(0, p1, "Run");
    check(c1, opposite, -1.f);
    for (const char* cmd : {"LadderLand", "LadderJump", "Walk", ""}) {
        router.ObserveClimb(1, p2, cmd);
        check(c2, 0., -1.f);
    }
    router.ObserveClimb(1, p2, "LadderUp");
    players.Set(1, p2 + 1);
    mem.Put(c2 + CoopLocalPad::addr::kComponentActor, p2 + 1);
    check(c2, 0., -1.f);
}

TEST_CASE("live turn: vines keep vertical and lateral input independent of each player's view") {
    constexpr std::uint64_t c1 = 0x2000, c2 = 0x3000, p1 = 0x4000, p2 = 0x5000;
    FakeMem mem;
    mem.Put(c1 + CoopLocalPad::addr::kComponentActor, p1);
    mem.Put(c2 + CoopLocalPad::addr::kComponentActor, p2);
    CoopLocalInput::Players players;
    players.Set(1, p2);
    CoopLocalPad::Router router;
    // Both P2 views exhibited a reversed climb near the map chest while P1 turned away.
    for (double saria : {2.2019, -2.5313}) {
        const double link = saria > 0. ? -1.1559 : -.1942;
        router.SetTurn(1, CoopLocalSplit::TurnFor(saria, link, 1));
        router.SetCameraYaws(1, saria, link, 1, true);
        for (const char* cmd : {"ClimbSt", "ClimbWait", "ClimbMove", "ClimbEd"}) {
            router.ObserveClimb(0, p1, cmd);
            router.ObserveClimb(1, p2, cmd);
            for (auto component : {c1, c2}) {
                for (double live : {link, saria}) {
                    for (float x : {-1.f, 0.f, 1.f}) {
                        for (float y : {-1.f, 0.f, 1.f}) {
                            float stick[] = {x, y}, look[] = {.4f, -.8f};
                            router.TurnLive(component, stick, look, players, mem.Reader(), live);
                            CHECK(stick[0] == x);
                            CHECK(stick[1] == y);
                            CHECK(look[0] == .4f);
                            CHECK(look[1] == -.8f);
                        }
                    }
                }
            }
        }
        for (const char* cmd : {"ClimbJump", "ClimbDrop", "Walk", ""}) {
            router.ObserveClimb(1, p2, cmd);
            float stick[] = {0.f, 1.f}, look[2] = {};
            router.TurnLive(c2, stick, look, players, mem.Reader(), link);
            CHECK(stick[1] < 0.f);
        }
    }
}

TEST_CASE("follow cam full ROM: right stick UP looks up to -80 deg without ground clipping, DOWN looks down to +85 deg") {
    CoopLocalCam2::Driver d(CamEnv({}));
    CoopLocalCam2::In in;
    in.feet = CoopLocalCam2::Vec3{0.0, 0.0, 0.0};
    in.game_yaw = 0.0;
    in.dt = 0.05;

    // Push right stick UP (+32767) -> pitch decreases toward -80 deg (camera looks UP at sky).
    in.sticks = std::array<std::int32_t, 4>{0, 0, 0, 32767};
    CoopLocalCam2::Out up;
    for (int i = 0; i < 40; ++i) up = d.Step(in);
    REQUIRE(up.look);
    CHECK(d.Pitch() == doctest::Approx(-80.0 * CoopLocalSplit::kPi / 180.0).epsilon(1e-2));
    CHECK(up.look->target[1] > up.look->eye[1]);        // looking UP
    CHECK(up.look->eye[1] > 0.65);                      // safely above ground due to radius pull-in + target lift!

    // Push right stick DOWN (-32767) -> pitch increases toward +85 deg (camera looks DOWN).
    in.sticks = std::array<std::int32_t, 4>{0, 0, 0, -32767};
    CoopLocalCam2::Out down;
    for (int i = 0; i < 60; ++i) down = d.Step(in);
    REQUIRE(down.look);
    CHECK(d.Pitch() == doctest::Approx(85.0 * CoopLocalSplit::kPi / 180.0).epsilon(1e-2));
    CHECK(down.look->eye[1] > down.look->target[1]);    // looking DOWN

    // ZL recentre restores rest pitch as well as yaw, and right stick cancels recentre immediately.
    in.sticks = std::array<std::int32_t, 4>{0, 0, 0, 0};
    in.own_yaw = 1.2;
    in.buttons = CoopLocalCam2::kButtonZl;
    (void)d.Step(in);
    in.buttons = 0;
    for (int i = 0; i < 10; ++i) (void)d.Step(in);
    CHECK(d.Pitch() == doctest::Approx(10.0 * CoopLocalSplit::kPi / 180.0).epsilon(1e-2));

    // Clear > 0 clamps pitch_ itself so there is zero integrator wind-up.
    CoopLocalCam2::Driver clamped(CamEnv({{"LICHII_COOP_LOCAL_CAM2_CLEAR", "2.5"}, {"LICHII_COOP_LOCAL_CAM2_DIST", "2.5"}}));
    in.sticks = std::array<std::int32_t, 4>{0, 0, 0, 32767};
    for (int i = 0; i < 40; ++i) (void)clamped.Step(in);
    const double pinned = clamped.Pitch();
    in.sticks = std::array<std::int32_t, 4>{0, 0, 0, -32767};
    (void)clamped.Step(in);
    CHECK(clamped.Pitch() > pinned + 0.05);             // responds on the very first frame (no wind-up lag!)
}

TEST_CASE("follow cam: a steep free look has a clear sightline past either player's head") {
    for (bool adult : {false, true}) {
        for (double yaw : {0.0, 0.8226, -2.3214}) {
            CoopLocalSplit::FollowCam cam;
            CoopLocalSplit::CamIn in;
            in.feet = {6.06, 108.27, 4.14};  // under the map-room vines
            in.adult = adult;
            in.facing = yaw;
            const auto rest = cam.Step(.02, in);
            CHECK(rest.target[0] == doctest::Approx(in.feet[0]));
            CHECK(rest.target[2] == doctest::Approx(in.feet[2]));
            in.stick_y = 1.0f;
            CoopLocalSplit::CamOut up;
            for (int i = 0; i < 80; ++i) up = cam.Step(.02, in);
            const double head_y = in.feet[1] + (adult ? 1.5 : 1.1);
            const double t = (head_y - up.eye[1]) / (up.target[1] - up.eye[1]);
            REQUIRE(t > 0.0);
            REQUIRE(t < 1.0);
            const double x = up.eye[0] + t * (up.target[0] - up.eye[0]);
            const double z = up.eye[2] + t * (up.target[2] - up.eye[2]);
            CHECK(std::hypot(x - in.feet[0], z - in.feet[2]) > .45);
            CHECK(cam.Pitch() == doctest::Approx(-80.0 * CoopLocalSplit::kPi / 180.0));
            in.locked = true;
            const auto locked = cam.Step(.02, in);
            CHECK(locked.target[0] == doctest::Approx(in.feet[0]));
            CHECK(locked.target[2] == doctest::Approx(in.feet[2]));
        }
    }
}

TEST_CASE("aim cam: stick UP looks up, stick X yaws, steep look-up stays above ground") {
    using namespace CoopLocalAim;
    const Switches s = Switches::FromEnv([](const char*) -> const char* { return nullptr; });
    CHECK(s.scale == doctest::Approx(1.0));
    CHECK(s.stick_x);
    AimCam cam;
    AimCam::In in;
    in.feet = Vec3{0.0, 0.0, 0.0};
    in.forward = Vec3{0.0, 0.0, -1.0};
    in.adult = false;
    in.dt = 0.1;
    Detector::Out d;
    d.aiming = true, d.mix = 1.0, d.item = Item::slingshot, d.started = true;
    std::optional<double> hold;
    (void)cam.Step(d, in, s, &hold);
    d.started = false;

    // Stick UP (+1) decreases lat_ -> camera looks UP and eye stays >= 0.35 m above feet even at -85 deg.
    in.stick_y = 1.0f;
    std::optional<Look> l;
    for (int i = 0; i < 20; ++i) l = cam.Step(d, in, s, &hold);
    REQUIRE(l);
    CHECK(cam.Lat() == doctest::Approx(-85.0));
    CHECK(l->eye[1] >= 0.34);

    // Stick X right (+1): Slingshot, Bow, Boomerang, Hookshot, and Longshot all yaw up to +-60 deg.
    in.stick_y = 0.0f;
    in.stick_x = 1.0f;
    l = cam.Step(d, in, s, &hold);
    REQUIRE(l);
    CHECK(cam.YawOffset() < -0.1);

    d.item = Item::hookshot, d.started = true;
    in.adult = true;
    (void)cam.Step(d, in, s, &hold);
    d.started = false;
    l = cam.Step(d, in, s, &hold);
    REQUIRE(l);
    REQUIRE(hold);
    CHECK(cam.YawOffset() < -0.1);
    CHECK(*hold < -0.1);
}

TEST_CASE("controls audit: Join protects P1 reconnect, PauseSaria watches Minus, OcarinaSelf ignores QuickSwap") {
    // 1. CoopLocalJoin: P1 uses pad, disconnects and reconnects (even with P2 pad also plugged in) -> must NOT join as P2.
    CoopLocalJoin::Watch watch;
    CoopLocalJoin::Pad p1{1, 100, "Deck", 0, 1ull << 0, {}};
    CoopLocalJoin::Pad p2{2, 200, "Xbox", 0, 0, {}};
    (void)watch.Step(100, {p1, p2});
    watch.Arm(100, CoopLocalJoin::Rule::Recent);
    // P1 disconnects while P2 remains plugged in
    (void)watch.Step(200, {p2});
    // P1 reconnects with new serial 101 and presses A
    CoopLocalJoin::Pad p1_re{1, 101, "Deck", 0, 0, {}};
    (void)watch.Step(300, {p1_re, p2});
    p1_re.buttons = 1ull << 0;
    CHECK_FALSE(watch.Step(400, {p1_re, p2}).has_value());
    // Meanwhile P2 pressing A DOES join cleanly!
    p1_re.buttons = 0;
    p2.buttons = 1ull << 0;
    const auto joined = watch.Step(450, {p1_re, p2});
    REQUIRE(joined.has_value());
    CHECK(joined->serial == 200);

    // 2. CoopLocalPauseSaria::Owner watches kMinus as well as kPlus.
    CoopLocalPauseSaria::Owner owner;
    std::array<std::optional<std::uint64_t>, CoopLocalInput::kMostExtra> pads{};
    pads[0] = 0;
    CHECK(owner.Step(false, 100, pads, -1) == -1);
    pads[0] = CoopLocalPauseSaria::kMinus;
    CHECK(owner.Step(false, 150, pads, -1) == -1);
    CHECK(owner.Step(true, 200, pads, -1) == 1);

    // 3. CoopLocalOcarinaSelf: L/R + D-pad Left (Quick Swap) must not mark fresh_ or strip L/R.
    CoopLocalOcarinaSelf::Switches osw = CoopLocalOcarinaSelf::Switches::FromEnv([](const char*) -> const char* { return nullptr; });
    CHECK(osw.strip);   // default is strip (no 150 ms movement freeze)
    CoopLocalOcarinaSelf::Live live(osw);
    CoopLocalOcarinaSelf::In oin;
    oin.local = true, oin.split = true;
    oin.seat[0].saria = true, oin.seat[0].actor = 0x5000, oin.seat[0].pad = true;
    (void)live.Step(oin);
    const std::uint64_t qs_combo = CoopLocalOcarinaSelf::kL | CoopLocalOcarinaSelf::kLeft;
    CHECK(live.OnModuleRead(1, qs_combo, 1000) == qs_combo);
    // PadCtl should NOT redirect to idle (fresh_ was not armed during Quick Swap).
    live.SetControllers({0x9000, 0, 0}, 0x8000);
    CHECK(live.PadCtl(0, 0x9000, 0x1000, 1010) == 0x9000);
}
