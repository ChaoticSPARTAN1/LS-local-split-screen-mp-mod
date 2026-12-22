// Credit: ChaoticSPARTAN1.
// Tests for the fairy's drawn place while her owner aims (lichii/hook/coop_local_fairy_drawn.h and what
// coop_local_fairy_flight.h does with it; stream rc2r1-aimfairy, ledger B093). The aim views are built with the aim
// side's own camera (coop_local_aim.h AimLook, the kid slingshot's parameters) as the RC2.1 round had it.
#include <doctest/doctest.h>

#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_aim.h"
#include "coop_local_fairy_drawn.h"
#include "coop_local_fairy_flight.h"
#include "coop_local_fairy_sense.h"

namespace {

using namespace CoopLocalFairyFlight;
namespace D = CoopLocalFairyDrawn;
using CoopLocalFairy::Numbers;
using CoopLocalFairySense::View;
using CoopPuppet::Input;
using CoopPuppet::Target;

constexpr Numbers kLocal{20, 3};
constexpr float kPi = 3.14159265358979f;

// An owner's turn by `yaw` (radians about up): her own z axis (rows [2], [5], [8]) is (sin, 0, cos).
Mat3 Turn(float yaw) {
    const float c = std::cos(yaw), s = std::sin(yaw);
    return Mat3{c, 0, s, 0, 1, 0, -s, 0, c};
}
// Her right hand's way for that turn (her forward x up).
Vec3 RightOf(float yaw) { return Vec3{-std::cos(yaw), 0.0f, std::sin(yaw)}; }
float Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return Vec3{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }

// Player 2's aim view as the aim side builds it for the kid's slingshot at the aim's start (RC2.1 defaults: scale 0.625,
// the camera to her right), her half's shape side by side, 40 degrees.
View AimView(const Vec3& feet, float yaw, bool adult = false) {
    const CoopLocalAim::CamParams p = CoopLocalAim::ParamsFor(CoopLocalAim::Item::slingshot, adult);
    const CoopLocalAim::Vec3 fwd{std::sin(yaw), 0.0, std::cos(yaw)};
    const double cam_yaw = *CoopLocalAim::YawOfForward(fwd);
    const CoopLocalAim::Look l = CoopLocalAim::AimLook({feet[0], feet[1], feet[2]}, adult, cam_yaw, p.setup_lat, p, 0.625, 1);
    View v;
    v.eye = {l.eye[0], l.eye[1], l.eye[2]};
    v.target = {l.target[0], l.target[1], l.target[2]};
    v.aspect = 960.0 / 1080.0;
    v.fov_deg = p.fovy_deg;
    return v;
}
double FromReticle(const View& v, const Vec3& p) {
    const auto at = v.At(p);
    if (!at) return 9.0;
    return std::hypot((*at)[0] - 0.5, (*at)[1] - 0.5);
}
Target Owner(std::uint8_t number, Vec3 at, float yaw, bool child = true) {
    Target t;
    t.number = number;
    t.position = at;
    t.rotation = Turn(yaw);
    t.child = child;
    return t;
}
Input Frame(std::vector<Target> targets) {
    Input in;
    in.main_base = 0x80000000;
    in.targets = std::move(targets);
    return in;
}
Target Shoulder(const Target& owner) {
    Target f = owner;
    f.position = {owner.position[0] + 0.35f, owner.position[1] + 1.05f, owner.position[2] - 0.25f};
    return f;
}
int Count(const std::vector<std::string>& lines, const std::string& part) {
    int n = 0;
    for (const std::string& l : lines) n += l.find(part) != std::string::npos ? 1 : 0;
    return n;
}

}  // namespace

TEST_CASE("local fairy drawn, the switches: on by default, each with its off") {
    const D::Switches d = D::Switches::Parse("", "", "");
    CHECK(d.on);
    CHECK_FALSE(d.mirror);
    CHECK(d.log);
    CHECK_FALSE(D::Switches::Parse("0", "", "").on);
    CHECK_FALSE(D::Switches::Parse("off", "", "").on);
    CHECK(D::Switches::Parse("1", "", "").on);
    CHECK(D::Switches::Parse("", "mirror", "").mirror);
    CHECK_FALSE(D::Switches::Parse("", "left", "").mirror);
    CHECK_FALSE(D::Switches::Parse("", "", "0").log);
    // The flight's own switches parse as before (the new mode adds no switch there).
    const Switches f = Switches::Parse("", "", "");
    CHECK(f.navi);
    CHECK(f.target);
    CHECK(std::string(ModeText(Mode::drawn)) == "drawn");
    CHECK(std::string(ModeText(Mode::target)) == "target");
}

TEST_CASE("local fairy drawn, the place: the game's NaviParam DrawnOffset by age, by her right shoulder, mirrored on the switch") {
    // Read from romfs Pack/Actor/Npc_Navi.pack.zs, GameParameter/NaviParam: HomePositionPlayer[0] (child), [1] (adult).
    CHECK(D::Offset(false, false)[0] == doctest::Approx(-0.50f));
    CHECK(D::Offset(false, false)[1] == doctest::Approx(0.96f));
    CHECK(D::Offset(false, false)[2] == doctest::Approx(-0.20f));
    CHECK(D::Offset(true, false)[0] == doctest::Approx(-0.50f));
    CHECK(D::Offset(true, false)[1] == doctest::Approx(1.52f));
    CHECK(D::Offset(true, false)[2] == doctest::Approx(-0.27f));
    CHECK(D::Offset(false, true)[0] == doctest::Approx(0.50f));
    CHECK(D::Offset(true, true)[2] == doctest::Approx(-0.27f));
    // In the world, for any turn: half a metre to her RIGHT, a little behind her, at her shoulder; never ahead.
    const Vec3 feet{12.0f, 3.0f, -40.0f};
    for (const float yaw : {0.0f, 0.7f, kPi / 2, 2.5f, kPi, -1.2f}) {
        const Vec3 w = Sub(D::Place(feet, Turn(yaw), false, false, 0.0f), feet);
        const Vec3 fwd{std::sin(yaw), 0.0f, std::cos(yaw)};
        CHECK(Dot(w, RightOf(yaw)) == doctest::Approx(0.50f).epsilon(0.001));
        CHECK(Dot(w, fwd) == doctest::Approx(-0.20f).epsilon(0.001));
        CHECK(w[1] == doctest::Approx(0.96f));
        const Vec3 m = Sub(D::Place(feet, Turn(yaw), false, true, 0.0f), feet);
        CHECK(Dot(m, RightOf(yaw)) == doctest::Approx(-0.50f).epsilon(0.001));   // mirrored: her left
        const Vec3 b = Sub(D::Place(feet, Turn(yaw), true, false, 0.07f), feet);
        CHECK(b[1] == doctest::Approx(1.52f + 0.07f));                            // adult, with the bob
    }
}

TEST_CASE("local fairy drawn, World and LocalOf undo each other, and bad turns are not used") {
    const Vec3 at{-3.0f, 1.0f, 7.5f};
    for (const float yaw : {0.0f, 1.0f, -2.2f}) {
        const Vec3 local{-0.42f, 0.9f, 0.33f};
        const Vec3 back = D::LocalOf(at, Turn(yaw), D::World(at, Turn(yaw), local));
        for (int i = 0; i < 3; ++i) CHECK(back[i] == doctest::Approx(local[i]).epsilon(0.0001));
    }
    CHECK(D::Usable(Turn(0.3f)));
    CHECK_FALSE(D::Usable(Mat3{}));
    Mat3 nan = Turn(0.3f);
    nan[4] = std::nanf("");
    CHECK_FALSE(D::Usable(nan));
}

TEST_CASE("local fairy drawn, B093 replayed: RC2.1's rest puts her by her reticle in her aim view, the drawn place by her shoulder") {
    // Round rc2.1r1c, kid-it-SlingShot-2-aim.p2: Saria stands and aims; her fairy rests (a circle round her head, kept
    // out of the way to her camera and in her picture), so with her aim camera behind her she sits in front of her.
    const Vec3 feet{0.0f, 0.0f, 0.0f};
    for (const float yaw : {0.0f, 1.3f, -2.4f}) {
        const View view = AimView(feet, yaw);
        REQUIRE(view.Sees(Vec3{feet[0], feet[1] + 1.0f, feet[2]}, 0.0, 0.3));   // she is in her own aim view
        const Vec3 fwd{std::sin(yaw), 0.0f, std::cos(yaw)};
        const auto run = [&](bool drawn, double* closest, int* ahead, int* settled_far, int* near_place) {
            Flight flight;
            FlightIn in;
            in.view = &view;
            in.drawn = drawn;
            in.rows = Turn(yaw);
            in.number = 20;
            std::uint64_t now = 1000;
            *closest = 9.0, *ahead = 0, *settled_far = 0, *near_place = 0;
            for (int i = 0; i < 600; ++i, now += 16) {   // ~10 s standing, aiming
                in.owner = feet;
                in.shoulder = D::World(feet, Turn(yaw), {0.35f, 1.05f, -0.25f});
                in.now_ms = now;
                const FlightOut out = flight.Step(in);
                if (i < 60) continue;   // (the first second: flying there)
                CHECK(out.mode == (drawn ? Mode::drawn : Mode::rest));
                *closest = std::min(*closest, FromReticle(view, out.at));
                if (Dot(Sub(out.at, feet), fwd) > 0.1f) ++*ahead;
                if (FromReticle(view, out.at) > 0.25) ++*settled_far;
                const Vec3 local = D::LocalOf(feet, Turn(yaw), out.at);
                if (D::Off(local, D::Offset(false, false)) <= 0.1f) ++*near_place;
            }
        };
        double closest = 0.0;
        int ahead = 0, far = 0, near_place = 0;
        run(false, &closest, &ahead, &far, &near_place);   // RC2.1 (LICHII_COOP_LOCAL_FAIRY_DRAWN=0)
        CHECK(closest < 0.2);    // she passes by her reticle
        CHECK(ahead > 100);      // and spends a good part of the aim in front of her
        run(true, &closest, &ahead, &far, &near_place);    // the fix
        CHECK(closest > 0.25);   // never near her reticle
        CHECK(ahead == 0);       // never in front of her
        CHECK(far == 540);
        CHECK(near_place == 540);   // at the drawn place (the bob is 0.07)
    }
}

TEST_CASE("local fairy drawn, the drawn place is in her aim view and off its middle, kid and adult, as Navi's is in Link's") {
    const Vec3 feet{5.0f, 2.0f, -1.0f};
    for (const bool adult : {false, true}) {
        for (const float yaw : {0.0f, 2.0f}) {
            const View view = AimView(feet, yaw, adult);
            const Vec3 at = D::Place(feet, Turn(yaw), adult, false, 0.0f);
            const auto p = view.At(at);
            REQUIRE(p.has_value());
            CHECK((*p)[0] > 0.6);    // on the right side of her picture (her right shoulder)
            CHECK((*p)[0] < 1.0);    // and in it
            CHECK((*p)[1] > 0.0);
            CHECK((*p)[1] < 1.0);
            CHECK(FromReticle(view, at) > 0.2);
        }
    }
}

TEST_CASE("local fairy drawn, the pilot: her owner's aim flies her to the drawn place, the switch off is RC2.1, a Z-target wins") {
    const auto no_scan = [](int) { return Scan{}; };
    const float yaw = 0.9f;
    const Target owner = Owner(20, {3.0f, 0.0f, -2.0f}, yaw);
    const View view = AimView(owner.position, yaw);
    bool aiming = true;
    int asked_other = 0;
    const auto sense = [&](int player) {
        if (player != 1) ++asked_other;
        Sense s;
        s.view = view;
        s.aiming = aiming;
        return s;
    };
    Pilot pilot(Switches::Parse("", "", ""));
    pilot.SetDrawn(D::Switches::Parse("", "", ""));
    std::vector<std::string> said;
    Input fairies;
    std::uint64_t now = 1000;
    for (int i = 0; i < 120; ++i, now += 16) {
        Input puppets = Frame({owner});
        fairies = Frame({Shoulder(owner)});
        for (const std::string& l : pilot.Fly(puppets, fairies, kLocal, no_scan, now, sense)) said.push_back(l);
    }
    CHECK(asked_other == 0);
    CHECK(pilot.ModeOf(20) == Mode::drawn);
    const Vec3 local = D::LocalOf(owner.position, owner.rotation, fairies.targets[0].position);
    CHECK(D::Off(local, D::Offset(false, false)) <= 0.1f);
    CHECK(Count(said, "player 2 aims: her fairy flies to the game's drawn place (-0.50, 0.96, -0.20) (kid") == 1);
    CHECK(Count(said, "player 2's fairy while she aims: in her frame") == 1);
    CHECK(Count(said, ", AT the drawn place") == 1);
    CHECK(Count(said, "from her reticle") == 1);
    // The aim ends: she flies back to her rest, said once.
    aiming = false;
    said.clear();
    for (int i = 0; i < 60; ++i, now += 16) {
        Input puppets = Frame({owner});
        fairies = Frame({Shoulder(owner)});
        for (const std::string& l : pilot.Fly(puppets, fairies, kLocal, no_scan, now, sense)) said.push_back(l);
    }
    CHECK(pilot.ModeOf(20) == Mode::rest);
    CHECK(Count(said, "player 2 stops aiming: her fairy flies back by her") == 1);
    CHECK(said.size() == 1);
    // The switch off (LICHII_COOP_LOCAL_FAIRY_DRAWN=0): she rests while her owner aims, and nothing is said.
    aiming = true;
    Pilot off(Switches::Parse("", "", ""));
    off.SetDrawn(D::Switches::Parse("0", "", ""));
    said.clear();
    for (int i = 0; i < 80; ++i, now += 16) {
        Input puppets = Frame({owner});
        fairies = Frame({Shoulder(owner)});
        for (const std::string& l : off.Fly(puppets, fairies, kLocal, no_scan, now, sense)) said.push_back(l);
    }
    CHECK(off.ModeOf(20) == Mode::rest);
    CHECK(said.empty());
    // Lines off: the same flight, no line.
    Pilot quiet(Switches::Parse("", "", ""));
    quiet.SetDrawn(D::Switches::Parse("", "", "0"));
    said.clear();
    for (int i = 0; i < 80; ++i, now += 16) {
        Input puppets = Frame({owner});
        fairies = Frame({Shoulder(owner)});
        for (const std::string& l : quiet.Fly(puppets, fairies, kLocal, no_scan, now, sense)) said.push_back(l);
    }
    CHECK(quiet.ModeOf(20) == Mode::drawn);
    CHECK(said.empty());
    // The flight off (LICHII_COOP_LOCAL_FAIRY_FLIGHT=0): the online shoulder, aim or not.
    Pilot shoulder(Switches::Parse("0", "", ""));
    shoulder.SetDrawn(D::Switches::Parse("", "", ""));
    for (int i = 0; i < 30; ++i, now += 16) {
        Input puppets = Frame({owner});
        fairies = Frame({Shoulder(owner)});
        shoulder.Fly(puppets, fairies, kLocal, no_scan, now, sense);
    }
    CHECK(shoulder.ModeOf(20) == Mode::shoulder);
}

TEST_CASE("local fairy drawn, a Z-target still wins over the drawn place, and a parked fairy is not moved") {
    Pilot pilot(Switches::Parse("", "", ""));
    pilot.SetDrawn(D::Switches::Parse("", "", ""));
    const Target owner = Owner(20, {0.0f, 0.0f, 0.0f}, 0.0f);
    Candidate thing;
    thing.id = 0x1234;
    thing.at = {0.0f, 0.0f, 3.0f};   // ahead of her (her z)
    thing.kind = Kind::enemy;
    thing.name = "Enemy_Octarock";
    std::uint32_t serial = 0;
    const auto scan = [&](int) {
        Scan s;
        s.z = true;
        s.serial = ++serial;
        s.presses = 1;
        s.seen = {thing};
        return s;
    };
    const auto sense = [](int) {
        Sense s;
        s.aiming = true;
        return s;
    };
    std::uint64_t now = 1000;
    Input fairies;
    for (int i = 0; i < 60; ++i, now += 16) {
        Input puppets = Frame({owner});
        fairies = Frame({Shoulder(owner)});
        pilot.Fly(puppets, fairies, kLocal, scan, now, sense);
    }
    CHECK(pilot.ModeOf(20) == Mode::target);
    // Parked with her owner (a cutscene): not flown, aim or not.
    Target parked = owner;
    parked.show = CoopPuppet::Show::hide;
    Input puppets = Frame({parked});
    fairies = Frame({Shoulder(parked)});
    fairies.targets[0].show = CoopPuppet::Show::hide;
    const Vec3 before = fairies.targets[0].position;
    pilot.Fly(puppets, fairies, kLocal, scan, now, sense);
    CHECK(fairies.targets[0].position == before);
}

TEST_CASE("local fairy drawn, her owner's turn not usable: she rests as before") {
    Flight flight;
    FlightIn in;
    in.drawn = true;
    in.rows = Mat3{};   // (a turn not read)
    std::uint64_t now = 1000;
    FlightOut out;
    for (int i = 0; i < 30; ++i, now += 16) {
        in.owner = {0, 0, 0};
        in.shoulder = {0.35f, 1.05f, -0.25f};
        in.now_ms = now;
        out = flight.Step(in);
    }
    CHECK(out.mode == Mode::rest);
}

TEST_CASE("local fairy drawn, the aim clock: start, one look 0.6 s in, end, and the lines' budget") {
    D::AimClock c;
    using N = D::AimClock::Now;
    CHECK(c.Step(false, 100) == N::none);
    CHECK(c.Step(true, 1000) == N::started);
    CHECK(c.Step(true, 1300) == N::none);
    CHECK(c.Step(true, 1600) == N::settled);
    CHECK(c.Step(true, 3000) == N::none);   // once per aim
    CHECK(c.Step(false, 3100) == N::ended);
    CHECK(c.Step(false, 3200) == N::none);
    CHECK(c.Step(true, 4000) == N::started);
    CHECK(c.Step(false, 4100) == N::ended);  // a short aim: no look
    D::Budget b;
    int taken = 0;
    for (int i = 0; i < 100; ++i) taken += b.Take() ? 1 : 0;
    CHECK(taken == D::kMostLines);
}

TEST_CASE("local fairy drawn, the probe lines: her fairy against the drawn place, Navi against it in his frame") {
    using N = D::AimClock::Now;
    const std::string at = D::FairyLine(N::settled, 1, false, false, {-0.48f, 0.99f, -0.21f},
                                        std::array<double, 2>{0.84, 0.52}, 2.05);
    CHECK(at.find("player 2's fairy while she aims: in her frame (-0.48, 0.99, -0.21), AT the drawn place (-0.50, 0.96, -0.20)") !=
          std::string::npos);
    CHECK(at.find("in her picture at (0.84, 0.52), 0.34 from her reticle, 2.05 m from her camera") != std::string::npos);
    const std::string away = D::FairyLine(N::settled, 1, true, false, {0.3f, 1.4f, 0.4f}, std::nullopt, 0.0);
    CHECK(away.find("NOT AT the drawn place (-0.50, 1.52, -0.27)") != std::string::npos);
    CHECK(away.find("not in front of her camera (her camera not known)") != std::string::npos);
    CHECK(D::FairyLine(N::started, 1, true, true, {}, std::nullopt, 0.0).find("(0.50, 1.52, -0.27) (adult, Navi's NaviParam DrawnOffset, mirrored)") !=
          std::string::npos);
    CHECK(D::NaviLine(N::settled, false, Vec3{-0.45f, 0.98f, -0.25f}).find("AT the game's drawn place: his half is the game's own look") !=
          std::string::npos);
    CHECK(D::NaviLine(N::settled, false, Vec3{0.50f, 0.96f, -0.20f}).find("AT THE MIRRORED drawn place") != std::string::npos);
    CHECK(D::NaviLine(N::settled, true, Vec3{0.0f, 1.3f, 0.6f}).find("NOT AT the drawn place") != std::string::npos);
    CHECK(D::NaviLine(N::settled, true, std::nullopt).find("not read") != std::string::npos);
    CHECK(D::NaviLine(N::started, false, std::nullopt) == "local co-op: fairy: Navi: player 1 aims (her place in his frame is said 0.6 s in)");
}

TEST_CASE("local fairy drawn, Aims reads the aim side's board for that player only") {
    CoopLocalAim::Board& board = CoopLocalAim::TheBoard();
    board.Clear();
    CHECK_FALSE(D::Aims(0));
    CHECK_FALSE(D::Aims(1));
    CoopLocalAim::PlayerNow n;
    n.aiming = true;
    board.Set(1, n);
    CHECK(D::Aims(1));
    CHECK_FALSE(D::Aims(0));
    CHECK_FALSE(D::Aims(2));
    CHECK_FALSE(D::Aims(-1));
    board.Clear();
    CHECK_FALSE(D::Aims(1));
}
