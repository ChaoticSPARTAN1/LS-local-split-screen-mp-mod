// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, aiming in the aiming player's own half (lichii/hook/coop_local_aim.h, stream rc2ui-aim). Credit:
// ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <cmath>
#include <map>
#include <string>

#include "coop_local_aim.h"
#include "coop_local_cam2.h"

using namespace CoopLocalAim;

namespace {
Switches Env(std::map<std::string, std::string> vars) {
    return Switches::FromEnv([vars](const char* n) -> const char* {
        const auto it = vars.find(n);
        return it == vars.end() ? nullptr : it->second.c_str();
    });
}
double Dist(const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
}  // namespace

TEST_CASE("aim: the game's item names, the hand slots and the aiming commands") {
    CHECK(ItemOf("Weapon_Range_Hookshot") == Item::hookshot);
    CHECK(ItemOf("Weapon_Range_Longshot") == Item::longshot);
    CHECK(ItemOf("Item_Hookshot") == Item::hookshot);
    CHECK(ItemOf("Weapon_Range_Bow") == Item::bow);
    CHECK(ItemOf("Item_Range_Bow") == Item::bow);
    CHECK(ItemOf("Weapon_Range_SlingShot") == Item::slingshot);
    CHECK(ItemOf("Weapon_Boomerang") == Item::boomerang);
    CHECK(ItemOf("Pouch_Range_BowAndArrow_Fire") == Item::none);
    CHECK(ItemOf("Item_Arrow_Normal") == Item::none);
    CHECK(ItemOf("Weapon_Hammer") == Item::none);
    CHECK(ItemOf("") == Item::none);
    // (only a DRAWN aim item counts: a sheathed hookshot in slot 3 is not in hand)
    CHECK(InHand({{"Weapon_Sword_Kokiri", true}, {"Weapon_Range_Hookshot", false}}) == Item::none);
    CHECK(InHand({{"Weapon_Sword_Kokiri", true}, {"Weapon_Range_Hookshot", true}}) == Item::hookshot);
    CHECK(InHand({}) == Item::none);
    // (saa6's commands: LockOnTurn while the hookshot aims, HookshotShoot, BowCharge, BowShoot; not Wait, Move, CutS1)
    for (const char* a : {"LockOnTurn", "LockOnWait", "LockOnMove", "HookshotShoot", "BowCharge", "BowReLoad", "BowShoot"})
        CHECK(AimCommand(a));
    for (const char* a : {"Wait", "Move", "CutS1", "HookshotCatch", "HookshotHit", "WeaponEquipOn", "Jump", ""})
        CHECK_FALSE(AimCommand(a));
    CHECK(AimCommand("SlingShotHold", {"SlingShotHold"}));
    CHECK_FALSE(AimCommand("ThrowItem"));
    CHECK(AimCommand("ThrowItem", {"ThrowItem"}));
}

TEST_CASE("aim: switches, defaults and each off-switch") {
    const Switches d = Env({});
    CHECK(d.on);
    CHECK(d.cam);
    CHECK(d.fov);
    CHECK(d.fov_keep);
    CHECK(d.blur);
    CHECK(d.reticle);
    CHECK(d.side == -1);
    CHECK(d.scale == doctest::Approx(1.0));
    CHECK(d.ease_s == doctest::Approx(0.25));
    CHECK(d.BlurFor(0));
    CHECK(d.BlurFor(1));
    CHECK_FALSE(d.BlurFor(2));
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_AIM", "0"}}).on);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_AIM", "0"}}).BlurFor(1));
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_AIM_CAM", "0"}}).cam);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_AIM_FOV", "0"}}).fov);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_AIM_FOV_KEEP", "0"}}).fov_keep);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_AIM_BLUR", "0"}}).BlurFor(0));
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_AIM_BLUR_P1", "0"}}).BlurFor(0));
    CHECK(Env({{"LICHII_COOP_LOCAL_AIM_BLUR_P1", "0"}}).BlurFor(1));
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_AIM_BLUR_P2", "0"}}).BlurFor(1));
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_AIM_RETICLE", "0"}}).reticle);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_AIM_P1_FOV", "0"}}).p1_by_fov);
    CHECK(Env({{"LICHII_COOP_LOCAL_AIM_SIDE", "-1"}}).side == -1);
    CHECK(Env({{"LICHII_COOP_LOCAL_AIM_INVERT", "1"}}).invert);
    // (tuning in range taken, out of range or junk ignored)
    CHECK(Env({{"LICHII_COOP_LOCAL_AIM_SCALE", "0.625"}}).scale == doctest::Approx(0.625));
    CHECK(Env({{"LICHII_COOP_LOCAL_AIM_SCALE", "9"}}).scale == doctest::Approx(1.0));
    CHECK(Env({{"LICHII_COOP_LOCAL_AIM_SCALE", "x"}}).scale == doctest::Approx(1.0));
    CHECK(Env({{"LICHII_COOP_LOCAL_AIM_EASE_MS", "500"}}).ease_s == doctest::Approx(0.5));
    CHECK(Env({{"LICHII_COOP_LOCAL_AIM_BLUR_STRENGTH", "50"}}).blur_strength == doctest::Approx(0.5f));
    CHECK(Env({{"LICHII_COOP_LOCAL_AIM_BLUR_START", "60"}, {"LICHII_COOP_LOCAL_AIM_BLUR_END", "100"}}).blur_start ==
          doctest::Approx(0.6f));
    const Switches empty = Env({{"LICHII_COOP_LOCAL_AIM_BLUR_START", "90"}, {"LICHII_COOP_LOCAL_AIM_BLUR_END", "80"}});
    CHECK(empty.blur_start == doctest::Approx(0.45f));   // (an empty ramp: the defaults)
    CHECK(empty.blur_end == doctest::Approx(1.2f));
    CHECK(Env({{"LICHII_COOP_LOCAL_AIM_BLUR_PX", "20"}}).blur_px == doctest::Approx(20.0f));
    CHECK(Env({{"LICHII_COOP_LOCAL_AIM_P1_FOV_DEG", "42"}}).p1_fov_deg == doctest::Approx(42.0));
    const Switches a = Env({{"LICHII_COOP_LOCAL_AIM_ANIMS", " SlingShotHold, BoomerangHold ,,"}});
    REQUIRE(a.anims.size() == 2);
    CHECK(a.anims[0] == "SlingShotHold");
    CHECK(a.anims[1] == "BoomerangHold");
}

TEST_CASE("aim: sensing needs an aim item in hand and one sign of aiming") {
    CHECK_FALSE(Aiming(Sense{}));
    CHECK_FALSE(Aiming(Sense{Item::none, true, true, true}));
    CHECK_FALSE(Aiming(Sense{Item::hookshot, false, false, false}));   // (held, walking: not aiming)
    CHECK(Aiming(Sense{Item::hookshot, true, false, false}));
    CHECK(Aiming(Sense{Item::slingshot, false, true, false}));          // (her ZR: a command we never saw)
    CHECK(Aiming(Sense{Item::bow, false, false, true}));                // (player 1's narrowed game camera)
}

TEST_CASE("aim: the detector comes on at once, lingers, and eases in and out") {
    const Switches s = Env({});
    Detector d;
    Detector::Out o = d.Step(true, Item::hookshot, 0.05, s);
    CHECK(o.started);
    CHECK(o.aiming);
    CHECK(o.mix == doctest::Approx(0.2));
    for (int i = 0; i < 10; i++) o = d.Step(true, Item::hookshot, 0.05, s);
    CHECK(o.mix == doctest::Approx(1.0));
    CHECK_FALSE(o.started);
    // (a gap shorter than the linger: still aiming)
    o = d.Step(false, Item::none, 0.1, s);
    CHECK(o.aiming);
    CHECK_FALSE(o.ended);
    o = d.Step(true, Item::hookshot, 0.05, s);
    CHECK(o.aiming);
    // (a longer gap ends it; it eases out keeping its item, then forgets it)
    o = d.Step(false, Item::none, 0.1, s);
    o = d.Step(false, Item::none, 0.1, s);
    CHECK(o.ended);
    CHECK_FALSE(o.aiming);
    CHECK(o.item == Item::hookshot);
    CHECK(o.mix < 1.0);
    for (int i = 0; i < 10; i++) o = d.Step(false, Item::none, 0.1, s);
    CHECK(o.mix == doctest::Approx(0.0));
    CHECK(o.item == Item::none);
    // (a long frame counts as 0.1 s at most; a NaN as none)
    Detector e;
    o = e.Step(true, Item::bow, 5.0, s);
    CHECK(o.mix == doctest::Approx(0.4));
    o = e.Step(true, Item::bow, std::nan(""), s);
    CHECK(o.mix == doctest::Approx(0.4));
    CHECK(Smooth(0.0) == doctest::Approx(0.0));
    CHECK(Smooth(0.5) == doctest::Approx(0.5));
    CHECK(Smooth(1.0) == doctest::Approx(1.0));
    CHECK(Smooth(2.0) == doctest::Approx(1.0));
}

TEST_CASE("aim: the game's aiming camera parameters per item and age") {
    const CamParams hook = ParamsFor(Item::hookshot, true);
    CHECK(hook.fovy_deg == doctest::Approx(40.0));
    CHECK(hook.side == doctest::Approx(0.2));
    CHECK(hook.radius_min == doctest::Approx(1.7));
    CHECK(hook.radius_max == doctest::Approx(4.1));
    CHECK(ParamsFor(Item::longshot, true).side == doctest::Approx(0.2));
    CHECK(ParamsFor(Item::bow, true).side == doctest::Approx(0.3));
    CHECK(ParamsFor(Item::bow, false).side == doctest::Approx(0.20));   // (child bow/slingshot: clears child hair)
    CHECK(ParamsFor(Item::slingshot, false).radius_min == doctest::Approx(1.33));
    CHECK(ParamsFor(Item::boomerang, false).side == doctest::Approx(0.28));
    CHECK(ParamsFor(Item::boomerang, false).lat_pow == doctest::Approx(4.0));
    // (radius: the most at level and above, the least looking up from below)
    CHECK(RadiusAt(hook, 0.0) == doctest::Approx(4.1));
    CHECK(RadiusAt(hook, 30.0) == doctest::Approx(4.1));
    CHECK(RadiusAt(hook, -70.0) == doctest::Approx(1.7));
    CHECK(RadiusAt(hook, -85.0) == doctest::Approx(1.7));
    const double mid = RadiusAt(hook, -35.0);
    CHECK(mid > 1.7);
    CHECK(mid < 4.1);
}

TEST_CASE("aim: the aim look is behind her the way her Player faces, at the side, looking ahead") {
    const Vec3 feet{10.0, 2.0, -5.0};
    // (an actor facing -z has its z axis (0, 0, -1): the camera yaw 0, behind her at +z)
    const auto yaw = YawOfForward(Vec3{0.0, 0.0, -1.0});
    REQUIRE(yaw);
    CHECK(*yaw == doctest::Approx(0.0));
    CHECK_FALSE(YawOfForward(Vec3{0.0, 1.0, 0.0}));
    CHECK_FALSE(YawOfForward(Vec3{std::nan(""), 0.0, -1.0}));
    const CamParams p = ParamsFor(Item::hookshot, true);
    const Look l = AimLook(feet, true, *yaw, 0.0, p, 1.0, 1);
    CHECK(l.eye[2] == doctest::Approx(-5.0 + 4.1));              // (4.1 m behind)
    CHECK(l.eye[0] == doctest::Approx(10.0 + 0.2));              // (0.2 m to her right when side=+1)
    CHECK(l.eye[1] == doctest::Approx(3.60));                    // (her shoulder pivot, 1.60 m up)
    CHECK(l.target[2] < l.eye[2]);                               // (looks ahead, down -z)
    CHECK(l.target[1] == doctest::Approx(l.eye[1]));             // (level at lat 0)
    const Look left = AimLook(feet, true, *yaw, 0.0, p, 1.0, -1);
    CHECK(left.eye[0] == doctest::Approx(10.0 - 0.2));
    // (lat up: the camera above, looking down; scaled like her follow camera)
    const Look high = AimLook(feet, false, *yaw, 30.0, p, 0.625, 1);
    CHECK(high.target[1] < high.eye[1]);
    CHECK(Dist(high.eye, Vec3{10.0 + 0.2 * 0.625, 3.35, -5.0}) == doctest::Approx(4.1 * 0.625));
    // (facing +x: forward (1, 0, 0), the camera behind at -x)
    const auto yx = YawOfForward(Vec3{1.0, 0.0, 0.0});
    REQUIRE(yx);
    const Look lx = AimLook(feet, true, *yx, 0.0, p, 1.0, 1);
    CHECK(lx.eye[0] == doctest::Approx(10.0 - 4.1));
    CHECK(lx.target[0] > lx.eye[0]);
    // (blend: ends exact, eased between)
    const Look b0 = Blend(l, lx, 0.0), b1 = Blend(l, lx, 1.0);
    CHECK(Dist(b0.eye, l.eye) == doctest::Approx(0.0));
    CHECK(Dist(b1.eye, lx.eye) == doctest::Approx(0.0));
}

TEST_CASE("aim: her aim camera starts at the game's set-up latitude, follows her stick and holds her follow camera") {
    const Switches s = Env({});
    AimCam cam;
    AimCam::In in;
    in.feet = Vec3{0.0, 0.0, 0.0};
    in.forward = Vec3{0.0, 0.0, -1.0};
    in.adult = true;
    in.dt = 0.1;
    Detector::Out d;
    d.aiming = true, d.mix = 0.2, d.item = Item::hookshot, d.started = true;
    std::optional<double> hold;
    auto l = cam.Step(d, in, s, &hold);
    REQUIRE(l);
    REQUIRE(hold);
    CHECK(*hold == doctest::Approx(0.0));
    CHECK(cam.Lat() == doctest::Approx(2.0));   // (5 - 3)
    d.started = false;
    in.stick_y = 1.0f;                          // (stick UP -> lat_ decreases -> looks UP, matching P1)
    l = cam.Step(d, in, s, &hold);
    CHECK(cam.Lat() == doctest::Approx(2.0 - 9.2));
    in.stick_y = 0.05f;                         // (inside the dead zone)
    l = cam.Step(d, in, s, &hold);
    CHECK(cam.Lat() == doctest::Approx(2.0 - 9.2));
    in.stick_y = 1.0f;
    for (int i = 0; i < 100; i++) l = cam.Step(d, in, s, &hold);
    CHECK(cam.Lat() == doctest::Approx(-85.0));  // (LatMin)
    const Switches inv = Env({{"LICHII_COOP_LOCAL_AIM_INVERT", "1"}});
    for (int i = 0; i < 200; i++) l = cam.Step(d, in, inv, &hold);
    CHECK(cam.Lat() == doctest::Approx(70.0));   // (LatMax when inverted)
    // (easing out: the look stays, nothing is held, the latitude stays)
    d.aiming = false, d.mix = 0.5;
    l = cam.Step(d, in, s, &hold);
    CHECK(l);
    CHECK_FALSE(hold);
    // (a new aim with another item: its own parameters and latitude)
    d.aiming = true, d.mix = 0.1, d.item = Item::boomerang, d.started = true;
    in.adult = false;
    in.stick_y = 0.0f;
    l = cam.Step(d, in, s, &hold);
    CHECK(cam.Params().side == doctest::Approx(0.28));
    CHECK(cam.Lat() == doctest::Approx(-3.0));
    // (no feet, or a mix of 0: no look)
    in.feet.reset();
    CHECK_FALSE(cam.Step(d, in, s, &hold));
    d.mix = 0.0, d.aiming = false;
    in.feet = Vec3{0.0, 0.0, 0.0};
    CHECK_FALSE(cam.Step(d, in, s, &hold));
    // (no forward ever read: no look)
    AimCam fresh;
    AimCam::In none = in;
    none.forward.reset();
    Detector::Out d2;
    d2.aiming = true, d2.mix = 1.0, d2.item = Item::bow, d2.started = true;
    CHECK_FALSE(fresh.Step(d2, none, s, &hold));
}

TEST_CASE("aim: her follow camera is held behind her while she aims (coop_local_cam2.h hold_yaw)") {
    CoopLocalCam2::Driver driver;
    CoopLocalCam2::In in;
    in.feet = CoopLocalCam2::Vec3{0.0, 0.0, 0.0};
    in.game_yaw = 0.0;
    in.dt = 0.05;
    for (int i = 0; i < 5; i++) (void)driver.Step(in);
    in.hold_yaw = CoopLocalSplit::kPi / 2.0;   // (she faces -x)
    CoopLocalCam2::Out o;
    for (int i = 0; i < 20; i++) o = driver.Step(in);
    REQUIRE(o.look);
    CHECK(o.look->eye[0] > o.look->target[0] + 1.0);   // (the eye at +x: behind her, looking down -x)
    // (none: as before, nothing holds it)
    CoopLocalCam2::Driver plain;
    CoopLocalCam2::In p = in;
    p.hold_yaw.reset();
    for (int i = 0; i < 25; i++) o = plain.Step(p);
    REQUIRE(o.look);
    CHECK(o.look->eye[2] > o.look->target[2] + 1.0);   // (still behind at +z: yaw 0)
}

TEST_CASE("aim: the angle of view per build, player 1's never changed, player 2's her own") {
    const Switches s = Env({});
    const float normal = static_cast<float>(50.0 * kDeg), aim = static_cast<float>(40.0 * kDeg);
    FovLatch f;
    // (nobody aims: nothing written, either player)
    CHECK_FALSE(f.Build(0, normal, 0.0, 0.0, 0.0, s));
    CHECK(f.Have());
    CHECK_FALSE(f.Build(1, normal, 0.0, 0.0, 0.0, s));
    // (she aims: her builds eased to 40)
    auto a = f.Build(1, normal, 0.0, 1.0, aim, s);
    REQUIRE(a);
    CHECK(*a == doctest::Approx(aim));
    a = f.Build(1, normal, 0.0, 0.5, aim, s);
    REQUIRE(a);
    CHECK(*a == doctest::Approx((normal + aim) * 0.5));
    // (he aims: his builds keep his 40, the latch stays 50; hers get 50, not his 40)
    CHECK_FALSE(f.Build(0, aim, 1.0, 0.0, 0.0, s));
    CHECK(f.Latched() == doctest::Approx(normal));
    a = f.Build(1, aim, 1.0, 0.0, aim, s);
    REQUIRE(a);
    CHECK(*a == doctest::Approx(normal));
    // (both aim: hers is her own 40 from the latched 50)
    a = f.Build(1, aim, 1.0, 1.0, aim, s);
    CHECK_FALSE(a);   // (40 already: nothing to write)
    // (off-switches)
    CHECK_FALSE(f.Build(1, aim, 1.0, 0.0, aim, Env({{"LICHII_COOP_LOCAL_AIM_FOV", "0"}})));
    CHECK_FALSE(f.Build(1, aim, 1.0, 0.0, aim, Env({{"LICHII_COOP_LOCAL_AIM_FOV_KEEP", "0"}})));
    CHECK_FALSE(f.Build(1, normal, 0.0, 1.0, aim, Env({{"LICHII_COOP_LOCAL_AIM_CAM", "0"}})));
    CHECK_FALSE(f.Build(1, normal, 0.0, 1.0, aim, Env({{"LICHII_COOP_LOCAL_AIM", "0"}})));
    CHECK_FALSE(f.Build(1, 0.0f, 0.0, 1.0, aim, s));
    CHECK_FALSE(f.Build(2, normal, 0.0, 1.0, aim, s));
    CHECK_FALSE(f.Build(-1, normal, 0.0, 1.0, aim, s));
    // (no latch yet while he aims: her build keeps the build's own)
    FovLatch g;
    CHECK_FALSE(g.Build(1, aim, 1.0, 0.0, aim, s));
    const auto t = TrigOf(normal);
    CHECK(t[0] == doctest::Approx(std::sin(normal * 0.5f)));
    CHECK(t[1] == doctest::Approx(std::cos(normal * 0.5f)));
    CHECK(t[2] == doctest::Approx(std::tan(normal * 0.5f)));
}

TEST_CASE("aim: the edge blur is asked for the aiming player's view only") {
    const Switches s = Env({});
    CHECK_FALSE(FxFor(1, 0.0, s));
    const auto f = FxFor(1, 1.0, s);
    REQUIRE(f);
    CHECK(f->strength == doctest::Approx(1.0f));
    CHECK(f->start == doctest::Approx(0.45f));
    CHECK(f->end == doctest::Approx(1.2f));
    CHECK(f->radius_px == doctest::Approx(10.0f));
    const auto half = FxFor(0, 0.5, s);
    REQUIRE(half);
    CHECK(half->strength == doctest::Approx(0.5f));
    CHECK_FALSE(FxFor(0, 1.0, Env({{"LICHII_COOP_LOCAL_AIM_BLUR_P1", "0"}})));
    CHECK(FxFor(1, 1.0, Env({{"LICHII_COOP_LOCAL_AIM_BLUR_P1", "0"}})));
    CHECK_FALSE(FxFor(1, 1.0, Env({{"LICHII_COOP_LOCAL_AIM_BLUR", "0"}})));
    CHECK_FALSE(FxFor(1, 1.0, Env({{"LICHII_COOP_LOCAL_AIM_BLUR_STRENGTH", "0"}})));
    CHECK_FALSE(FxFor(2, 1.0, s));
}

TEST_CASE("aim: player 2's reticle is the game's pointer, in the middle of her part") {
    const Switches s = Env({});
    CHECK(Reticle(Item::none, 100, 100, 0.25f, 1.0f, s).empty());
    CHECK(Reticle(Item::hookshot, 100, 100, 0.0f, 1.0f, s).empty());
    CHECK(Reticle(Item::hookshot, 100, 100, 0.25f, 0.0f, s).empty());
    const auto hook = Reticle(Item::hookshot, 1440.0f, 540.0f, 0.25f, 1.0f, s);
    REQUIRE(hook.size() == 8);   // (four bars, each over its shadow)
    float cx = 0, cy = 0;
    for (const Piece& p : hook) cx += (p.x0 + p.x1) * 0.5f, cy += (p.y0 + p.y1) * 0.5f;
    CHECK(cx / 8.0f == doctest::Approx(1440.0f));   // (centred)
    CHECK(cy / 8.0f == doctest::Approx(540.0f));
    CHECK(hook[0].pic == Pic::line_v_sh);
    CHECK(hook[1].pic == Pic::line_v);
    CHECK(hook[1].x1 - hook[1].x0 == doctest::Approx(8.0f));    // (32 units at a quarter)
    CHECK(hook[1].y1 - hook[1].y0 == doctest::Approx(16.0f));
    CHECK((hook[1].y0 + hook[1].y1) * 0.5f == doctest::Approx(540.0f - 14.0f));   // (56 units up)
    CHECK(hook[1].tint == 0xFFFFFFFFu);
    const auto bow = Reticle(Item::bow, 0.0f, 0.0f, 1.0f, 0.5f, s);
    REQUIRE(bow.size() == 8);   // (three bars and the dot)
    CHECK(bow.back().pic == Pic::dot);
    CHECK(bow.back().x0 == doctest::Approx(-16.0f));
    CHECK((bow.back().tint >> 24) == 128u);
    CHECK(Reticle(Item::slingshot, 0, 0, 1.0f, 1.0f, s).back().pic == Pic::dot);
    CHECK(Reticle(Item::boomerang, 0, 0, 1.0f, 1.0f, s).size() == 8);
    for (int i = 0; i < static_cast<int>(Pic::count); i++) CHECK(std::string(PicFile(static_cast<Pic>(i))).rfind("aim-", 0) == 0);
}

TEST_CASE("aim: the board, per player") {
    Board b;
    CHECK(b.Get(0).mix == doctest::Approx(0.0));
    PlayerNow n;
    n.mix = 0.7, n.aiming = true, n.item = Item::longshot, n.aim_fov_rad = 0.7;
    b.Set(1, n);
    CHECK(b.Get(1).item == Item::longshot);
    CHECK(b.Get(0).item == Item::none);
    b.Set(5, n);
    CHECK(b.Get(5).item == Item::none);
    b.NoteP1Angle(0.6f);
    CHECK(b.P1Angle() == doctest::Approx(0.6f));
    b.Clear();
    CHECK(b.Get(1).mix == doctest::Approx(0.0));
}
