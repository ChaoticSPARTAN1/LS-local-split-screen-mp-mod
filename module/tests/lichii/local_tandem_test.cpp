// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <cmath>

#include "coop_local_guides.h"
#include "coop_local_saria.h"
#include "coop_local_tandem.h"

namespace {

using namespace CoopLocalTandem;

FrameIn BaseIn() {
    FrameIn in;
    in.split = true;
    in.event = false;
    in.scene = "HyruleField_Adult";
    in.p1_actor = 0x1000;
    in.p1_riding = true;
    in.p1_pos = Vec3{10.0f, 151.0f, 20.0f};
    in.p1_rot = Quat{0.0f, 0.0f, 0.0f, 1.0f};  // facing +Z
    in.p2_actor = 0x2000;
    in.p2_saria = true;
    in.p2_pos = Vec3{12.0f, 151.0f, 20.0f};  // 2 m beside P1
    return in;
}

}  // namespace

TEST_CASE("CoopLocalTandem math offsets follow Epona axes") {
    const Vec3 p1{10.0f, 151.0f, 20.0f};
    const Mat3 id = QuatToRows({0, 0, 0, 1});  // left=+X, up=+Y, fwd=+Z
    const Vec3 sad = SaddleOffset(p1, id, 0.42f, 0.04f);
    CHECK(sad[0] == doctest::Approx(10.0f));
    CHECK(sad[1] == doctest::Approx(151.04f));
    CHECK(sad[2] == doctest::Approx(19.58f));

    const Vec3 park = ParkPos(p1, id, 3.6f, 0.15f);
    CHECK(park[0] == doctest::Approx(10.0f));
    CHECK(park[1] == doctest::Approx(151.15f));
    CHECK(park[2] == doctest::Approx(16.4f));

    const Vec3 dis = DismountPos(p1, id, 1.5f, 0.25f);
    CHECK(dis[0] == doctest::Approx(8.5f));  // right = -X
    CHECK(dis[1] == doctest::Approx(151.25f));
    CHECK(dis[2] == doctest::Approx(20.0f));

    // +90 deg yaw around Y: +Z rotates to +X (fwd=+X, left=-Z, right=+Z)
    const float s = std::sqrt(0.5f);
    const Mat3 yaw90 = QuatToRows({0.0f, s, 0.0f, s});
    const Vec3 sad90 = SaddleOffset(p1, yaw90, 0.5f, 0.1f);
    CHECK(sad90[0] == doctest::Approx(9.5f));
    CHECK(sad90[1] == doctest::Approx(151.1f));
    CHECK(sad90[2] == doctest::Approx(20.0f));
    const Vec3 dis90 = DismountPos(p1, yaw90, 1.5f, 0.2f);
    CHECK(dis90[0] == doctest::Approx(10.0f));
    CHECK(dis90[1] == doctest::Approx(151.2f));
    CHECK(dis90[2] == doctest::Approx(21.5f));
}

TEST_CASE("CoopLocalTandem mount, park throttle, driver swap, and clean B dismount") {
    Switches sw;
    Live live(sw);

    FrameIn in = BaseIn();
    // Too far -> cannot mount.
    in.p2_pos = Vec3{20.0f, 151.0f, 20.0f};
    auto out = live.Step(in);
    CHECK_FALSE(out.can_mount);
    CHECK_FALSE(live.CanMount(1));

    // Close beside mounted P1 -> Mount prompt available.
    in.p2_pos = Vec3{12.0f, 151.0f, 20.0f};
    out = live.Step(in);
    CHECK(out.can_mount);
    CHECK(live.CanMount(1));
    CHECK_FALSE(live.Riding(1));

    // Rising edge A mounts P2 and warps hidden P2 behind Epona.
    in.p2_buttons = kButtonA;
    out = live.Step(in);
    CHECK(out.riding);
    CHECK(live.Riding(1));
    CHECK(live.HoldIdle(1));
    CHECK_FALSE(live.CanMount(1));
    REQUIRE(out.warp_p2.has_value());
    CHECK((*out.warp_p2)[2] == doctest::Approx(20.0f - sw.park_back));

    // Release A, P2 stays mounted; hidden P2 already at park distance -> no spam warp.
    in.p2_buttons = 0;
    in.p2_pos = *out.warp_p2;
    out = live.Step(in);
    CHECK(out.riding);
    CHECK_FALSE(out.warp_p2.has_value());

    // Driver swap on Y (or X on Xbox layout) rising edge.
    in.p2_buttons = kButtonY;
    out = live.Step(in);
    CHECK(out.p2_drives);
    CHECK(live.P2Drives());
    // Holding Y does not toggle again.
    out = live.Step(in);
    CHECK(live.P2Drives());
    // Release and press X (top button on Xbox) -> back to P1.
    in.p2_buttons = 0;
    live.Step(in);
    in.p2_buttons = kButtonX;
    live.Step(in);
    CHECK_FALSE(live.P2Drives());

    // Re-take reins, then press B -> dismounts P2 beside Epona and resets driver swap.
    in.p2_buttons = 0;
    live.Step(in);
    in.p2_buttons = kButtonY;
    live.Step(in);
    CHECK(live.P2Drives());
    in.p2_buttons = kButtonB;
    out = live.Step(in);
    CHECK_FALSE(out.riding);
    CHECK_FALSE(live.Riding(1));
    CHECK_FALSE(live.P2Drives());
    CHECK(live.HoldIdle(1));  // B still held -> prevent sword swing on dismount
    REQUIRE(out.warp_p2.has_value());
    CHECK((*out.warp_p2)[0] == doctest::Approx(10.0f - sw.dismount_side));

    // Releasing B immediately releases HoldIdle.
    in.p2_buttons = 0;
    live.Step(in);
    CHECK_FALSE(live.HoldIdle(1));
}

TEST_CASE("CoopLocalTandem tolerates brief horse anim gaps and dismounts cleanly on P1 dismount") {
    Live live(Switches{});
    FrameIn in = BaseIn();
    live.Step(in);
    in.p2_buttons = kButtonA;
    live.Step(in);
    REQUIRE(live.Riding(1));
    in.p2_buttons = 0;

    // Brief 5-frame gap (e.g. jump landing transition) keeps P2 mounted.
    in.p1_riding = false;
    for (int i = 0; i < 5; ++i) {
        live.Step(in);
        CHECK(live.Riding(1));
    }
    // Resuming riding resets grace counter.
    in.p1_riding = true;
    live.Step(in);
    CHECK(live.Riding(1));

    // Explicit P1 dismount animation dismounts immediately.
    in.p1_riding = false;
    in.p1_dismounting = true;
    const auto out = live.Step(in);
    CHECK_FALSE(out.riding);
    CHECK_FALSE(live.Riding(1));
    CHECK(out.warp_p2.has_value());
}

TEST_CASE("CoopLocalTandem driver pad routing preserves P1 camera stick and P1 B") {
    std::int32_t p1_stick[4] = {100, 200, 12000, -8000};
    const std::int32_t p2_stick[4] = {-25000, 30000, 500, 600};
    const std::uint64_t merged = ApplyDriverPad(kButtonB | kButtonX, p1_stick, kButtonA | kButtonY, p2_stick);
    CHECK(p1_stick[0] == -25000);
    CHECK(p1_stick[1] == 30000);
    CHECK(p1_stick[2] == 12000);   // P1 camera X untouched
    CHECK(p1_stick[3] == -8000);   // P1 camera Y untouched
    CHECK((merged & kButtonA) != 0);
    CHECK((merged & kButtonB) != 0);
    CHECK((merged & kButtonX) != 0);
    CHECK((merged & kButtonY) == 0);
}

TEST_CASE("CoopLocalTandem guide, Swap Reins fallback, horse minigame continuity, and Saria/Link-P2 planner wiring") {
    const auto entries = CoopLocalGuides::EntriesOf(CoopLocalGuides::Guide::tandem_ride);
    REQUIRE(entries.size() == 2);
    CHECK(std::string(entries[0].label) == "SwapReins");
    CHECK(std::string(entries[0].glyph) == "Y");
    CHECK(std::string(entries[0].fallback) == "Swap Reins");
    CHECK(std::string(entries[1].label) == "GetOff");

    const auto drive_entries = CoopLocalGuides::EntriesOf(CoopLocalGuides::Guide::tandem_drive);
    REQUIRE(drive_entries.size() == 4);
    CHECK(std::string(drive_entries[2].label) == "SwapReins");

    // Lay() uses Entry::fallback for SwapReins even when guides.json only has vanilla words.
    const auto laid = CoopLocalGuides::Lay(
        CoopLocalHud::Box{960, 0, 960, 1080}, 1920, 1080, CoopLocalGuides::Guide::tandem_ride,
        [](std::string_view k) -> std::optional<std::string> {
            return k == "GetOff" ? std::optional<std::string>("Dismount") : std::nullopt;
        },
        "", [](const std::string& t, float px) { return static_cast<float>(t.size()) * px * 0.5f; });
    REQUIRE(laid.has_value());
    REQUIRE(laid->texts.size() == 2);
    CHECK(laid->texts[0].s == "Swap Reins");
    CHECK(laid->texts[1].s == "Dismount");

    // Horse minigame countdown event does not kick P2 off Epona.
    Live live(Switches{});
    FrameIn fin = BaseIn();
    live.Step(fin);
    fin.p2_buttons = kButtonA;
    live.Step(fin);
    REQUIRE(live.Riding(1));
    fin.p2_buttons = 0;
    fin.event = true;
    fin.split = false;
    fin.in_horse_minigame = true;
    live.Step(fin);
    CHECK(live.Riding(1));

    // Saria tandem target
    CoopLocalSaria::Planner planner;
    CoopPuppet::Planner dress;
    CoopLocalSaria::SeatIn seat;
    seat.player = 1;
    seat.saria = true;
    seat.actor = 0x2000;
    seat.position = CoopPuppet::Vec3{10.0f, 151.0f, 19.58f};
    seat.rotation = CoopPuppet::Quat{0, 0, 0, 1};
    seat.tandem_ride = true;
    seat.pose_from = 0x1000;
    const auto targets = planner.Plan({seat}, true, dress, 1000);
    REQUIRE(targets.size() == 1);
    CHECK(targets[0].tandem_ride);
    CHECK(targets[0].pose_source == 0x1000);

    // Link-P2 tandem target (uses CoopPuppet_Adult*, zero warp flash)
    CoopLocalSaria::SeatIn link_seat;
    link_seat.player = 1;
    link_seat.saria = false;
    link_seat.tandem_link = true;
    link_seat.tandem_ride = true;
    link_seat.actor = 0x2000;
    link_seat.position = CoopPuppet::Vec3{10.0f, 151.0f, 19.58f};
    link_seat.rotation = CoopPuppet::Quat{0, 0, 0, 1};
    link_seat.pose_from = 0x1000;
    const auto link_targets = planner.Plan({link_seat}, true, dress, 2000);
    REQUIRE(link_targets.size() == 1);
    CHECK(link_targets[0].tandem_ride);
    CHECK(link_targets[0].pose_source == 0x1000);
    CHECK(link_targets[0].actor.compare(0, 10, "CoopSaria_") != 0);
}

TEST_CASE("CoopLocalTandem NoteP1Mount provides grounded beside-horse spawn pos") {
    using namespace CoopLocalTandem;
    Switches sw;
    Live live(sw);
    CHECK_FALSE(live.P1Mounted());
    CHECK_FALSE(live.HorseBesidePos().has_value());

    live.NoteP1Mount(true, Vec3{10.0f, 151.1f, 20.0f}, Quat{0, 0, 0, 1});
    CHECK(live.P1Mounted());
    const auto beside = live.HorseBesidePos();
    REQUIRE(beside.has_value());
    CHECK((*beside)[0] == doctest::Approx(10.0f - sw.dismount_side));
    CHECK((*beside)[1] == doctest::Approx(151.1f - sw.horse_saddle_h + sw.dismount_up));
    CHECK((*beside)[2] == doctest::Approx(20.0f));

    for (int i = 0; i < 5; ++i) live.NoteP1Mount(false, Vec3{10.0f, 149.3f, 20.0f}, Quat{0, 0, 0, 1});
    CHECK_FALSE(live.P1Mounted());
    CHECK_FALSE(live.HorseBesidePos().has_value());
}
