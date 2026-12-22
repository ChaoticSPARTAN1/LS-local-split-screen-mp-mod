// Credit: ChaoticSPARTAN1.
// Tests for the fairy's fix round 2 (lichii/hook/coop_local_fairy_sense.h and what coop_local_fairy_flight.h,
// coop_local_fairy_aim.h and coop_local_cam2.h do with it): the marker kept inside player 2's part and her camera
// framing her target, the pick rules (height, her own picture), swimming and waiting at an edge (the floor memory),
// the Navi watch, and her colour on her own model alone. Numbers of round ff1 (2026-11-20) are used where it failed.
#include <doctest/doctest.h>

#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_cam2.h"
#include "coop_local_fairy_aim.h"
#include "coop_local_fairy_flight.h"
#include "coop_local_fairy_sense.h"

namespace {

using namespace CoopLocalFairyFlight;
using CoopLocalFairy::Numbers;
using CoopLocalFairySense::ClearOfFace;
using CoopLocalFairySense::Colour;
using CoopLocalFairySense::KeepInView;
using CoopLocalFairySense::ColourFacts;
using CoopLocalFairySense::ColourGate;
using CoopLocalFairySense::ColourNo;
using CoopLocalFairySense::MayColour;
using CoopLocalFairySense::NaviFrame;
using CoopLocalFairySense::NaviWatch;
using CoopLocalFairySense::StateOf;
using CoopLocalFairySense::StateShelf;
using CoopLocalFairySense::Walker;
using CoopPuppet::Input;
using CoopPuppet::Show;
using CoopPuppet::Target;

constexpr Numbers kLocal{20, 3};

Candidate Thing(std::uint64_t id, Vec3 at, std::string name) {
    Candidate c;
    c.id = id;
    c.at = at;
    c.kind = KindOf(name);
    c.name = std::move(name);
    return c;
}
Target At(std::uint8_t number, Vec3 at, bool child = true, Show show = Show::show) {
    Target t;
    t.number = number;
    t.position = at;
    t.child = child;
    t.show = show;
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
float Flat(const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[2] - b[2]); }
bool Has(const std::vector<std::string>& lines, const std::string& part) {
    for (const std::string& l : lines) {
        if (l.find(part) != std::string::npos) return true;
    }
    return false;
}
// A camera 4 behind and above an owner at `feet`, looking down at her by `pitch_deg`, the way round ff1's was.
View Behind(const Vec3& feet, double pitch_deg, double yaw = 0.0, double distance = 4.0) {
    View v;
    const double p = pitch_deg * 3.14159265358979 / 180.0;
    v.target = {feet[0], feet[1] + 1.1, feet[2]};
    v.eye = {v.target[0] + std::sin(yaw) * std::cos(p) * distance, v.target[1] + std::sin(p) * distance,
             v.target[2] + std::cos(yaw) * std::cos(p) * distance};
    return v;
}

}  // namespace

TEST_CASE("local fairy fix 2, the switches: each new rule has its own off, and the old ones parse as before") {
    const Switches d = Switches::Parse("", "", "");
    CHECK(d.pick);
    CHECK(d.sense);
    CHECK(d.floor);
    CHECK(d.pick_view);
    CHECK_FALSE(d.pick_strict);
    const Switches facing = Switches::Parse("", "", "", "facing");
    CHECK(facing.pick);
    CHECK_FALSE(facing.pick_view);
    CHECK_FALSE(facing.pick_strict);
    const Switches picture = Switches::Parse("", "", "", "picture");
    CHECK(picture.pick);
    CHECK(picture.pick_view);
    CHECK(picture.pick_strict);
    const Switches off = Switches::Parse("", "", "", "old", "0", "0");
    CHECK_FALSE(off.pick);
    CHECK_FALSE(off.pick_view);
    CHECK_FALSE(off.pick_strict);
    CHECK_FALSE(off.sense);
    CHECK_FALSE(off.floor);
    CHECK(off.navi);
    CHECK(off.target);
    using CoopLocalFairyAim::Switches;
    const auto a = Switches::Parse(true, true, "", "", "", "");
    CHECK(a.camera);
    CHECK(a.frame);
    CHECK(a.mark);
    CHECK(a.clamp);
    CHECK(a.frame_most == doctest::Approx(1.2f));
    const auto turn = Switches::Parse(true, true, "", "turn", "strict", "", "2.5");
    CHECK(turn.camera);
    CHECK_FALSE(turn.frame);
    CHECK(turn.mark);
    CHECK_FALSE(turn.clamp);
    CHECK(turn.frame_most == doctest::Approx(2.5f));
    const auto none = Switches::Parse(true, true, "", "0", "0", "", "99");
    CHECK_FALSE(none.frame);
    CHECK_FALSE(none.clamp);
    CHECK(none.frame_most == doctest::Approx(1.2f));   // (out of range: the default)
    // Without the fairy, or without her Z-target, nothing of it.
    CHECK_FALSE(Switches::Parse(false, true, "", "", "", "").frame);
    CHECK_FALSE(Switches::Parse(true, false, "", "", "", "").clamp);
    CHECK(FlightSettingsFor("").swim_lift == doctest::Approx(0.45f));
    CHECK(FlightSettingsFor("1.2").swim_lift == doctest::Approx(1.2f));
    CHECK(FlightSettingsFor("9").swim_lift == doctest::Approx(0.45f));
}

TEST_CASE("local fairy fix 2, her owner's state: by her own Player's command, the names seen in a game") {
    using CoopLocalFairySense::OwnerState;
    for (const char* c : {"SwimMove", "SwimWait", "SwimRiseEnd", "SwimLockOnWait", "SwimLockOnMove", "FloatWait", "EvtSwim"}) {
        CHECK(StateOf(c) == OwnerState::swim);
    }
    for (const char* c : {"CliffHoldJump", "CliffHoldFall", "CliffHoldBackFall", "Slide", "ClimbUp", "LadderUp", "Jump_Clamber"}) {
        CHECK(StateOf(c) == OwnerState::hold);
    }
    for (const char* c : {"Wait", "Move", "Brake", "Grab", "LockOnWait", "LockOnMove"}) {
        CHECK(StateOf(c) == OwnerState::ground);
    }
    CHECK(StateOf("") == OwnerState::unknown);
    // The shelf: each player's own, and stale after half a second.
    StateShelf shelf;
    shelf.Offer(1, "SwimMove", 1000);
    std::string command;
    CHECK(shelf.Of(1, 1100, &command) == OwnerState::swim);
    CHECK(command == "SwimMove");
    CHECK(shelf.Of(2, 1100) == OwnerState::unknown);
    CHECK(shelf.Of(1, 1000 + StateShelf::kFreshMs + 1) == OwnerState::unknown);
    shelf.Offer(1, "Wait", 3000);
    CHECK(shelf.Of(1, 3001) == OwnerState::ground);
    shelf.Clear();
    CHECK(shelf.Of(1, 3001) == OwnerState::unknown);
}

TEST_CASE("local fairy fix 2, the pick: round ff1's roof, the sign in front of her is taken, not the Kokiri a storey up") {
    // Round ff1: she stood at (1.4, 110.7, -11.4); her ZL took Npc_Kokiri_011_Child at (-1.1, 113.6, -15.4), on the
    // shop's roof, over the sign at (-3.6, 110.6, -15.4).
    const Vec3 at{1.4f, 110.7f, -11.4f};
    const Vec3 forward{-5.0f, 0.0f, -4.0f};
    const std::vector<Candidate> seen{Thing(1, {-1.1f, 113.6f, -15.4f}, "Npc_Kokiri_011_Child"),
                                      Thing(2, {-3.6f, 110.6f, -15.4f}, "Obj_Kokiri_Signboard_A_01")};
    LockSettings old;
    old.rules = false;
    REQUIRE(Best(seen, at, forward, old) != nullptr);
    CHECK(Best(seen, at, forward, old)->id == 1);   // (what the first build did)
    REQUIRE(Best(seen, at, forward) != nullptr);
    CHECK(Best(seen, at, forward)->id == 2);
    // Only the Kokiri on the roof there: nothing is taken.
    CHECK(Best({seen[0]}, at, forward) == nullptr);
    // A storey below is out too; a step up or down is not.
    CHECK(Best({Thing(3, {-3.6f, 107.0f, -15.4f}, "Enemy_Below")}, at, forward) == nullptr);
    CHECK(Best({Thing(4, {-3.6f, 111.9f, -15.4f}, "Enemy_OnAStep")}, at, forward) != nullptr);
    CHECK(Best({Thing(5, {-3.6f, 108.5f, -15.4f}, "Enemy_DownTheBank")}, at, forward) != nullptr);
    // Of two the same way off, the one on her own level.
    const std::vector<Candidate> two{Thing(6, {-3.6f, 112.5f, -15.4f}, "Enemy_High"),
                                     Thing(7, {-3.9f, 110.7f, -15.7f}, "Enemy_Level")};
    CHECK(Best(two, at, forward)->id == 7);
}

TEST_CASE("local fairy fix 2, the pick: what is taken is in her own picture") {
    const Vec3 at{0, 0, 0};
    const Vec3 forward{0, 0, -1};
    const View view = Behind(at, 20.0);   // her camera behind her, looking along -z
    const InView in_view = [view](const Vec3& p) { return view.Sees(p, 0.02); };
    // Ahead of her, in her picture: taken. Far to the side (in the cone of her facing, outside her narrow part): not.
    CHECK(in_view({0, 0.8f, -6}));
    const Candidate ahead = Thing(1, {0, 0, -6}, "Enemy_Ahead");
    const Candidate side = Thing(2, {5.0f, 0, -3.2f}, "Enemy_Side");
    CHECK_FALSE(in_view(MiddleOf(side, LockSettings{})));
    REQUIRE(Best({ahead, side}, at, forward, {}, in_view) != nullptr);
    CHECK(Best({ahead, side}, at, forward, {}, in_view)->id == 1);
    // (review 2, B3) Only the thing outside her picture there: taken by her facing, and said so. With the fallback
    // off (LICHII_COOP_LOCAL_FAIRY_PICK=picture) nothing is taken, as fix round 2 was first written.
    bool by_facing = false;
    REQUIRE(Best({side}, at, forward, {}, in_view, &by_facing) != nullptr);
    CHECK(by_facing);
    LockSettings strict;
    strict.fallback = false;
    CHECK(Best({side}, at, forward, strict, in_view, &by_facing) == nullptr);
    CHECK_FALSE(by_facing);
    CHECK(Best({side}, at, forward) != nullptr);   // (her camera not known: her facing alone decides, as before)
    // What is in her picture is taken before a thing outside it, also when that thing would score better by her
    // facing (nearer): her picture comes first, her facing only when her picture holds nothing.
    const Candidate far_ahead = Thing(4, {0.5f, 0, -9.0f}, "Enemy_FarAhead");
    const Candidate near_side = Thing(5, {3.2f, 0, -2.6f}, "Enemy_NearSide");
    CHECK(in_view(MiddleOf(far_ahead, LockSettings{})));
    CHECK_FALSE(in_view(MiddleOf(near_side, LockSettings{})));
    REQUIRE(Best({far_ahead, near_side}, at, forward) != nullptr);
    CHECK(Best({far_ahead, near_side}, at, forward)->id == 5);   // (by her facing alone)
    REQUIRE(Best({far_ahead, near_side}, at, forward, {}, in_view, &by_facing) != nullptr);
    CHECK(Best({far_ahead, near_side}, at, forward, {}, in_view, &by_facing)->id == 4);
    CHECK_FALSE(by_facing);
    // Right by her it is taken whatever her picture holds (as a thing behind her is when it is close).
    CHECK(Best({Thing(3, {1.5f, 0, 1.0f}, "Npc_Close")}, at, forward, {}, in_view) != nullptr);
    // The old rule asks nothing of her picture.
    LockSettings old;
    old.rules = false;
    CHECK(Best({side}, at, forward, old, in_view) != nullptr);
}

TEST_CASE("local fairy fix 2, the lock breaks: a storey apart, or out of her picture for two seconds, not only far away") {
    const Vec3 at{0, 0, 0};
    const Vec3 forward{0, 0, -1};
    Lock lock;
    Scan scan;
    scan.z = true;
    scan.presses = 1;
    scan.serial = 1;
    scan.seen = {Thing(1, {0, 0, -5}, "Enemy_A")};
    REQUIRE(lock.Step(scan, at, forward).has_value());
    // She climbs: it is 3 below her, still held (the slack); 5 below: let go.
    scan.serial = 2;
    CHECK(lock.Step(scan, {0, 3.0f, 0}, forward).has_value());
    scan.serial = 3;
    CHECK_FALSE(lock.Step(scan, {0, 5.0f, 0}, forward).has_value());
    // And it stays let go until Z is pressed again (N3: a new press between two frames counts).
    scan.serial = 4;
    CHECK_FALSE(lock.Step(scan, at, forward).has_value());
    scan.presses = 2;
    scan.serial = 5;
    lock.Step(scan, at, forward);
    scan.serial = 6;
    REQUIRE(lock.Step(scan, at, forward).has_value());
    // Out of her picture: kept for the first looks, let go after them.
    bool seen_now = false;
    const InView in_view = [&seen_now](const Vec3&) { return seen_now; };
    const int looks = LockSettings{}.unseen_looks;
    for (int i = 0; i < looks; ++i) {
        ++scan.serial;
        CHECK(lock.Step(scan, at, forward, in_view).has_value());
    }
    ++scan.serial;
    CHECK_FALSE(lock.Step(scan, at, forward, in_view).has_value());
    // Seen again in between: the count starts anew.
    Lock other;
    Scan s2 = scan;
    s2.presses = 9;
    s2.serial = 100;
    other.Step(s2, at, forward);
    s2.serial = 101;
    seen_now = true;
    REQUIRE(other.Step(s2, at, forward, in_view).has_value());
    for (int round = 0; round < 3; ++round) {
        seen_now = false;
        for (int i = 0; i < looks; ++i) {
            ++s2.serial;
            CHECK(other.Step(s2, at, forward, in_view).has_value());
        }
        seen_now = true;
        ++s2.serial;
        CHECK(other.Step(s2, at, forward, in_view).has_value());
    }
    // The old rule: none of it.
    LockSettings old;
    old.rules = false;
    Lock plain(old);
    Scan s3;
    s3.z = true;
    s3.presses = 1;
    s3.serial = 1;
    s3.seen = {Thing(1, {0, 0, -5}, "Enemy_A")};
    plain.Step(s3, at, forward);
    s3.serial = 2;
    seen_now = false;
    for (int i = 0; i < 40; ++i) {
        ++s3.serial;
        CHECK(plain.Step(s3, {0, 5.0f, 0}, forward, in_view).has_value());
    }
}

TEST_CASE("local fairy fix 2, swimming: a small circle well over her, with her, and no lead") {
    using CoopLocalFairySense::OwnerState;
    Flight flight;
    FlightIn in;
    in.number = 20;
    in.state = OwnerState::swim;
    FlightOut out;
    std::uint64_t now = 1000;
    float x = 0.0f;
    float lowest = 1.0e9f, farthest = 0.0f;
    // Round ff1: her place while she swims is 108.8 (the bed she wades on beside it is 108.95).
    for (int i = 0; i < 400; ++i, now += 16) {
        x += 1.6f * 0.016f;   // she swims along +x
        in.owner = {x, 108.8f, 0};
        in.shoulder = {x + 0.35f, 109.85f, -0.25f};
        in.now_ms = now;
        out = flight.Step(in);
        if (i > 120) {
            lowest = std::min(lowest, out.at[1]);
            farthest = std::max(farthest, Flat(out.at, in.owner));
        }
    }
    CHECK(out.mode == Mode::swim);
    const FlightSettings s;
    CHECK(lowest > 108.8f + s.head + s.swim_lift - s.bob - 0.1f);   // over the water: head height and the lift
    CHECK(farthest < s.swim_circle + 0.25f);                        // by her, never out ahead
    // She climbs out and stands: back to her head's height.
    in.state = OwnerState::ground;
    for (int i = 0; i < 200; ++i, now += 16) {
        in.now_ms = now;
        out = flight.Step(in);
    }
    CHECK(out.mode == Mode::rest);
    CHECK(out.at[1] < 108.8f + s.head + s.bob + 0.1f);
    // The lift is the setting's.
    Flight high(FlightSettingsFor("1.5"));
    in.state = OwnerState::swim;
    for (int i = 0; i < 300; ++i, now += 16) {
        in.now_ms = now;
        out = high.Step(in);
    }
    CHECK(out.at[1] > 108.8f + s.head + 1.5f - 0.2f);
}

TEST_CASE("local fairy fix 2, waiting: while her owner hangs from an edge or climbs she does not lead, whatever her speed") {
    using CoopLocalFairySense::OwnerState;
    Flight flight;
    FlightIn in;
    in.number = 20;
    FlightOut out;
    std::uint64_t now = 1000;
    float x = 0.0f;
    // She shuffles along an edge at walking speed, hanging (CliffHold*): the old rule would lead (her feet do not
    // move up or down).
    in.state = OwnerState::hold;
    for (int i = 0; i < 200; ++i, now += 16) {
        x += 3.0f * 0.016f;
        in.owner = {x, 0, 0};
        in.shoulder = {x + 0.35f, 1.05f, -0.25f};
        in.now_ms = now;
        out = flight.Step(in);
        if (i > 20) CHECK(out.mode == Mode::wait);
    }
    CHECK(Flat(out.at, in.owner) < 0.5f);
    CHECK_FALSE(flight.grounded());
    // On her feet again and walking on: she leads a moment later.
    in.state = OwnerState::ground;
    for (int i = 0; i < 120; ++i, now += 16) {
        x += 5.0f * 0.016f;
        in.owner = {x, 0, 0};
        in.shoulder = {x + 0.35f, 1.05f, -0.25f};
        in.now_ms = now;
        out = flight.Step(in);
    }
    CHECK(out.mode == Mode::lead);
    CHECK(flight.grounded());
}

TEST_CASE("local fairy fix 2, the floor memory: known and level, how far along a way") {
    FloorMemory floor;
    CHECK(floor.size() == 0);
    CHECK_FALSE(floor.At(0, 0).has_value());
    for (float x = 0.0f; x <= 3.25f; x += 0.1f) floor.Note({x, 10.0f, 0});
    REQUIRE(floor.At(1.0f, 0.1f).has_value());
    CHECK(*floor.At(1.0f, 0.1f) == doctest::Approx(10.0f));
    // From x = 2 along +x: known to 3.2 (the cell's end at 3.5), so about a unit and a bit; never more than asked.
    const float clear = floor.Clear({2.0f, 10.0f, 0}, 1, 0, 3.0f);
    CHECK(clear >= 1.0f);
    CHECK(clear <= 1.5f);
    CHECK(floor.Clear({2.0f, 10.0f, 0}, 1, 0, 0.5f) == doctest::Approx(0.5f));
    // Sideways nobody has walked: nothing.
    CHECK(floor.Clear({2.0f, 10.0f, 0}, 0, 1, 2.0f) < 0.3f);
    // A drop that is known (someone stood down there): not level, the way ends before it.
    for (float x = 3.5f; x <= 6.0f; x += 0.1f) floor.Note({x, 8.0f, 0});
    CHECK(floor.Clear({2.0f, 10.0f, 0}, 1, 0, 3.0f) <= 1.5f);
    // A step is level.
    for (float x = 0.0f; x >= -3.0f; x -= 0.1f) floor.Note({x, 10.4f, 0});
    CHECK(floor.Clear({1.0f, 10.0f, 0}, -1, 0, 2.0f) == doctest::Approx(2.0f));
    // Not a number is never kept; forgetting empties it; it never grows past its most.
    floor.Note({std::nanf(""), 0, 0});
    const std::size_t n = floor.size();
    floor.Note({std::nanf(""), 1, 2});
    CHECK(floor.size() == n);
    floor.Forget();
    CHECK(floor.size() == 0);
    CoopLocalFairySense::FloorSettings small;
    small.most = 16;
    FloorMemory tiny(small);
    for (int i = 0; i < 200; ++i) tiny.Note({static_cast<float>(i), 0, 0});
    CHECK(tiny.size() <= 16);
}

TEST_CASE("local fairy fix 2, waits at an edge: over floor nobody has stood on she stays by her owner, over known floor she leads") {
    const auto run = [](const FloorMemory* floor) {
        Flight flight;
        FlightIn in;
        in.number = 20;
        in.floor = floor;
        FlightOut out;
        std::uint64_t now = 1000;
        float x = 0.0f, most = 0.0f;
        for (int i = 0; i < 60; ++i, now += 16) {
            in.owner = {0, 0, 0};
            in.shoulder = {0.35f, 1.05f, -0.25f};
            in.now_ms = now;
            out = flight.Step(in);
        }
        // She runs at 6 units a second for 2 s (an edge may be anywhere ahead of her).
        for (int i = 0; i < 125; ++i, now += 16) {
            x += 6.0f * 0.016f;
            in.owner = {x, 0, 0};
            in.shoulder = {x + 0.35f, 1.05f, -0.25f};
            in.now_ms = now;
            out = flight.Step(in);
            if (i > 20) CHECK(out.mode == Mode::lead);
            most = std::max(most, out.at[0] - x);
        }
        return most;
    };
    // No floor memory (the off-switch): up to the whole lead ahead, as before.
    const float before = run(nullptr);
    CHECK(before > 0.9f);
    // Floor nobody has stood on: within her rest circle of her owner, so within a step, never out past an edge.
    FloorMemory unknown;
    const float fresh = run(&unknown);
    CHECK(fresh < FlightSettings{}.orbit + 0.2f);
    // Floor that is known and level all the way: she leads as before.
    FloorMemory known;
    for (float x = -1.0f; x <= 16.0f; x += 0.2f) known.Note({x, 0, 0});
    CHECK(run(&known) > 0.9f);
    // Known floor that ends at x = 5 (an edge: beyond it nobody has stood): she leads until there, then stays by her.
    FloorMemory edge;
    for (float x = -1.0f; x <= 5.0f; x += 0.2f) edge.Note({x, 0, 0});
    Flight flight;
    FlightIn in;
    in.number = 20;
    in.floor = &edge;
    FlightOut out;
    std::uint64_t now = 1000;
    float x = 0.0f;
    for (int i = 0; i < 125; ++i, now += 16) {
        x = std::min(x + 6.0f * 0.016f, 4.9f);   // she runs to the edge and stops on it
        in.owner = {x, 0, 0};
        in.shoulder = {x + 0.35f, 1.05f, -0.25f};
        in.now_ms = now;
        out = flight.Step(in);
        CHECK(out.at[0] < 5.5f + FlightSettings{}.orbit + 0.2f);   // never far past the edge
    }
}

TEST_CASE("local fairy fix 2, at rest she is never between her owner's own camera and her owner's face") {
    // The pure rule: the angle is never inside the part, and it has no jump as time goes on.
    const Vec3 head{0, 1.15f, 0};
    const Vec3 eye{0, 2.5f, 4.0f};   // her camera at +z
    const float half = FlightSettings{}.face_half;
    const float to_eye = std::atan2(eye[2] - head[2], eye[0] - head[0]);
    float last = ClearOfFace(0.0f, head, eye, half);
    for (int i = 1; i < 4000; ++i) {
        const float a = ClearOfFace(static_cast<float>(i) * 0.01f, head, eye, half);
        float d = std::fmod(a - to_eye, 6.28318530718f);
        if (d > 3.14159265f) d -= 6.28318530718f;
        if (d < -3.14159265f) d += 6.28318530718f;
        CHECK(std::fabs(d) >= half - 1.0e-3f);
        CHECK(std::fabs(a - last) < 0.011f);
        last = a;
    }
    // Her camera right over her, or no part: the angle as it was.
    CHECK(ClearOfFace(1.0f, head, {0, 6, 0.05f}, half) == doctest::Approx(1.0f));
    CHECK(ClearOfFace(1.0f, head, eye, 0.0f) == doctest::Approx(1.0f));
    // In flight: over 20 s of rest her fairy is never in the part before her owner's face (N7), with her camera known;
    // without it she goes all the way round, as before.
    const auto front = [&](bool with_view) {
        Flight flight;
        FlightIn in;
        in.number = 20;
        const View view = Behind({0, 0, 0}, 20.0);   // eye at +z
        if (with_view) in.view = &view;
        int n = 0;
        std::uint64_t now = 1000;
        for (int i = 0; i < 1250; ++i, now += 16) {
            in.owner = {0, 0, 0};
            in.shoulder = {0.35f, 1.05f, -0.25f};
            in.now_ms = now;
            const FlightOut out = flight.Step(in);
            if (i > 120 && out.at[2] > 0.3f && std::fabs(out.at[0]) < 0.2f) ++n;   // before her face, as her camera sees
        }
        return n;
    };
    CHECK(front(false) > 20);
    CHECK(front(true) == 0);
}

TEST_CASE("local fairy fix 2, by her owner she is in her owner's own picture, also with her camera pulled in close") {
    const Vec3 feet{0, 0, 0};
    const Vec3 crown{0, 1.15f, 0};
    // Her camera pulled in to 1.7 and looking down steeply (the swim still of round ff1).
    const View close = Behind(feet, 50.0, 0.0, 1.7);
    REQUIRE(close.Sees(crown));
    // A place up by her camera is not in her picture; kept in, it is, and it is on the way back to her head.
    const Vec3 by_eye{0, 2.6f, 1.2f};
    CHECK_FALSE(close.Sees(by_eye, 0.06, 0.9));
    const Vec3 kept = KeepInView(close, crown, by_eye);
    CHECK(close.Sees(kept, 0.05, 0.85));
    CHECK(Distance(kept, crown) <= Distance(by_eye, crown));
    // A place her picture holds is left alone.
    const Vec3 fine{0.3f, 1.2f, -0.3f};
    REQUIRE(close.Sees(fine, 0.06, 0.9));
    CHECK(Distance(KeepInView(close, crown, fine), fine) < 1.0e-6f);
    // Her own head not in her picture (a camera that looks elsewhere): nothing is done.
    View away = close;
    away.target = {40, 0, 0};
    away.eye = {44, 2, 0};
    CHECK(Distance(KeepInView(away, crown, by_eye), by_eye) < 1.0e-6f);
    // In flight, swimming under that camera: she is in her owner's picture in every frame after she has settled.
    using CoopLocalFairySense::OwnerState;
    Flight flight(FlightSettingsFor("1.5"));   // (a lift that would put her up by the camera)
    FlightIn in;
    in.number = 20;
    in.state = OwnerState::swim;
    in.view = &close;
    std::uint64_t now = 1000;
    int outside = 0;
    for (int i = 0; i < 600; ++i, now += 16) {
        in.owner = feet;
        in.shoulder = {0.35f, 1.05f, -0.25f};
        in.now_ms = now;
        const FlightOut out = flight.Step(in);
        if (i > 120 && !close.Sees(out.at, 0.02, 0.6)) ++outside;
    }
    CHECK(outside == 0);
}

TEST_CASE("local fairy fix 2, the pilot: her owner's state and camera are hers alone, said in the status line, each with its off") {
    using CoopLocalFairySense::OwnerState;
    const auto no_scan = [](int) { return Scan{}; };
    Pilot pilot(Switches::Parse("", "", "1"));
    const Target owner = At(20, {0, 108.8f, 0});
    const Target remote = At(3, {30, 0, 0});
    std::uint64_t now = 1000;
    int asked_other = 0;
    Input fairies;
    for (int i = 0; i < 200; ++i, now += 16) {
        Input puppets = Frame({remote, owner});
        fairies = Frame({Shoulder(remote), Shoulder(owner)});
        pilot.Fly(puppets, fairies, kLocal, no_scan, now, [&](int player) {
            if (player != 1) ++asked_other;
            Sense s;
            s.state = OwnerState::swim;
            s.view = Behind({0, 108.8f, 0}, 30.0);
            return s;
        });
    }
    CHECK(asked_other == 0);                        // only her own player's state is asked for
    CHECK(pilot.ModeOf(20) == Mode::swim);
    CHECK(fairies.targets[0].position == Shoulder(remote).position);   // a remote player's fairy is not touched
    CHECK(fairies.targets[1].position[1] > 108.8f + 1.15f + 0.2f);
    const std::vector<std::string> status = pilot.Status(kLocal);
    REQUIRE(status.size() == 1);
    CHECK(status[0].find("player 2's fairy: swim") != std::string::npos);
    CHECK(status[0].find("her owner (swim)") != std::string::npos);
    CHECK(status[0].find("in her picture") != std::string::npos);
    CHECK(status[0].find("NOT IN HER PICTURE") == std::string::npos);
    // Sense off: her state is not asked for at all, and she rests as before.
    Pilot plain(Switches::Parse("", "", "", "", "0", ""));
    int asked = 0;
    for (int i = 0; i < 100; ++i, now += 16) {
        Input puppets = Frame({owner});
        fairies = Frame({Shoulder(owner)});
        plain.Fly(puppets, fairies, kLocal, no_scan, now, [&](int) {
            ++asked;
            Sense s;
            s.state = OwnerState::swim;
            return s;
        });
    }
    CHECK(asked == 0);
    CHECK(plain.ModeOf(20) == Mode::rest);
    // The floor: her owner's feet are noted while she stands; with the floor off nothing is kept.
    CHECK(plain.Floor().size() >= 1);
    Pilot no_floor(Switches::Parse("", "", "", "", "", "0"));
    for (int i = 0; i < 50; ++i, now += 16) {
        Input puppets = Frame({owner});
        fairies = Frame({Shoulder(owner)});
        no_floor.Fly(puppets, fairies, kLocal, no_scan, now);
    }
    no_floor.NoteFloor({1, 2, 3});
    CHECK(no_floor.Floor().size() == 0);
    // A parked fairy has no status line.
    Input puppets = Frame({owner});
    Target hidden = Shoulder(owner);
    hidden.show = Show::hide;
    fairies = Frame({hidden});
    pilot.Fly(puppets, fairies, kLocal, no_scan, now);
    CHECK(pilot.Status(kLocal).empty());
}

TEST_CASE("local fairy fix 2, the pilot: her target is what her own picture holds, and the old pick is the off-switch") {
    const Vec3 feet{1.4f, 110.7f, -11.4f};
    Target owner = At(20, feet);
    // She faces the sign: her z axis along (-5, 0, -4), normalised.
    const float l = std::sqrt(41.0f);
    owner.rotation = {-4.0f / l, 0, -5.0f / l, 0, 1, 0, 5.0f / l, 0, -4.0f / l};
    Scan scan;
    scan.z = true;
    scan.presses = 1;
    scan.serial = 1;
    scan.seen = {Thing(1, {-1.1f, 113.6f, -15.4f}, "Npc_Kokiri_011_Child"),
                 Thing(2, {-3.6f, 110.6f, -15.4f}, "Obj_Kokiri_Signboard_A_01")};
    const auto fly = [&](Pilot& pilot) {
        std::uint64_t now = 1000;
        Scan s = scan;
        for (int i = 0; i < 20; ++i, now += 16) {
            Input puppets = Frame({owner});
            Input fairies = Frame({Shoulder(owner)});
            pilot.Fly(puppets, fairies, kLocal, [&](int) { return s; }, now);
            ++s.serial;
        }
        const auto it = pilot.Aims().find(1);
        return it != pilot.Aims().end() && it->second ? it->second->id : 0;
    };
    Pilot rules(Switches::Parse("", "", ""));
    CHECK(fly(rules) == 2);
    Pilot old(Switches::Parse("", "", "", "old"));
    CHECK(fly(old) == 1);
    // Her own picture: with a camera that looks the other way "picture" takes nothing; "facing" does not ask her picture
    // (the height rule stays), and over her target the status line says so and never "NOT IN HER PICTURE".
    const auto fly_seen = [&](Pilot& pilot) {
        std::uint64_t now = 1000;
        Scan s = scan;
        View away = Behind(feet, 20.0);          // her camera looks along -z ...
        away.eye[2] = away.target[2] - (away.eye[2] - away.target[2]);   // ... turned round: along +z, away from the sign
        for (int i = 0; i < 20; ++i, now += 16) {
            Input puppets = Frame({owner});
            Input fairies = Frame({Shoulder(owner)});
            pilot.Fly(puppets, fairies, kLocal, [&](int) { return s; }, now, [&](int) {
                Sense sense;
                sense.view = away;
                return sense;
            });
            ++s.serial;
        }
        const auto it = pilot.Aims().find(1);
        return it != pilot.Aims().end() && it->second ? it->second->id : 0;
    };
    // (review 2, B3) By default the sign she faces is taken by her facing, the roof Kokiri still never; only
    // "picture" takes nothing.
    Pilot strict(Switches::Parse("", "", "", "picture"));
    CHECK(fly_seen(strict) == 0);
    Pilot byface(Switches::Parse("", "", ""));
    CHECK(fly_seen(byface) == 2);
    Pilot facing(Switches::Parse("", "", "", "facing"));
    CHECK(fly_seen(facing) == 2);
    const std::vector<std::string> status = facing.Status(kLocal);
    REQUIRE(status.size() == 1);
    CHECK(status[0].find("at her owner's target") != std::string::npos);
    CHECK(status[0].find("NOT IN HER PICTURE") == std::string::npos);
}

TEST_CASE("local fairy fix 2, the marker: kept inside her part, at its edge when her target is outside it, never in player 1's") {
    using namespace CoopLocalFairyAim;
    const Box hers{960, 0, 960, 1080};   // the right half of a 1920 x 1080 picture
    // Round ff1: her camera looks down at her, the point over her target is above the top edge of her part.
    const View v = Behind({0, 0, 0}, 38.0);
    const Look look{v.eye, v.target};
    const Aim sign{0x7001, {0, 0.3f, -6.4f}, 1.6f};
    CHECK_FALSE(PlaceMark(look, sign, hers, 45.0f, 0).has_value());   // (the first build: not drawn)
    bool clamped = false;
    const auto mark = PlaceMarkIn(look, sign, hers, 45.0f, 0, &clamped);
    REQUIRE(mark.has_value());
    CHECK(clamped);
    CHECK(mark->y0 >= hers.y);
    CHECK(mark->y0 < hers.y + 40.0f);                                  // at the top edge of HER part
    CHECK((mark->x0 + mark->x1) * 0.5f == doctest::Approx(1440.0f).epsilon(0.02));
    CHECK(mark->x1 - mark->x0 >= 1080.0f / 18.0f);                     // never a few pixels
    CHECK(mark->tint == kMarkTint);
    // In her picture: where PlaceMark put it (the same point), not moved.
    const Look level{{0, 2, 6}, {0, 1, 0}};
    const Aim ahead{0x7001, {0, 0, -2}, 1.4f};
    const auto in = PlaceMarkIn(level, ahead, hers, 45.0f, 0, &clamped);
    const auto before = PlaceMark(level, ahead, hers, 45.0f, 0);
    REQUIRE(in.has_value());
    REQUIRE(before.has_value());
    CHECK_FALSE(clamped);
    CHECK((in->x0 + in->x1) * 0.5f == doctest::Approx((before->x0 + before->x1) * 0.5f));
    CHECK(in->y0 + (in->y1 - in->y0) * kTipY == doctest::Approx(before->y0 + (before->y1 - before->y0) * kTipY).epsilon(0.001));
    // Behind her camera, or no view: none.
    CHECK_FALSE(PlaceMarkIn(level, Aim{1, {0, 0, 20}, 1.4f}, hers, 45.0f, 0).has_value());
    CHECK_FALSE(PlaceMarkIn(level, ahead, Box{}, 45.0f, 0).has_value());
    // Wherever her target is and whenever: wholly inside HER part, so never a pixel of player 1's half (x < 960).
    int drawn = 0, moved = 0;
    for (int ix = -30; ix <= 30; ++ix) {
        for (int iy = -4; iy <= 12; ++iy) {
            for (int iz = -12; iz <= 2; ++iz) {
                const Aim a{1, {static_cast<float>(ix), static_cast<float>(iy) * 0.5f, static_cast<float>(iz)}, 1.6f};
                const auto m = PlaceMarkIn(look, a, hers, 45.0f, static_cast<std::uint64_t>((ix + 30) * 131 + iz * 17 + 400),
                                           &clamped);
                if (!m) continue;
                ++drawn;
                moved += clamped ? 1 : 0;
                CHECK(m->x0 >= hers.x);
                CHECK(m->x1 <= hers.x + hers.w);
                CHECK(m->y0 >= hers.y);
                CHECK(m->y1 <= hers.y + hers.h);
                CHECK(m->x1 - m->x0 == doctest::Approx(m->y1 - m->y0));
            }
        }
    }
    CHECK(drawn > 1000);
    CHECK(moved > 100);
    CHECK(moved < drawn);
    // The same in a part that is the bottom half (stacked), and in a small one.
    for (const Box part : {Box{0, 540, 1920, 540}, Box{1280, 0, 640, 360}}) {
        for (int ix = -20; ix <= 20; ++ix) {
            const Aim a{1, {static_cast<float>(ix), 3.0f, -6.0f}, 1.6f};
            const auto m = PlaceMarkIn(look, a, part, 45.0f, 77);
            REQUIRE(m.has_value());
            CHECK(m->x0 >= part.x);
            CHECK(m->x1 <= part.x + part.w);
            CHECK(m->y0 >= part.y);
            CHECK(m->y1 <= part.y + part.h);
        }
    }
}

TEST_CASE("local fairy fix 2, her camera frames her target: the point over it comes into her picture, eased, and goes back") {
    using CoopLocalCam2::Driver;
    using CoopLocalCam2::In;
    using CoopLocalCam2::Out;
    // Her camera as it was in round ff1 (RC2.1 M8b geometry): 2.5 off, its eye 2.5 over her feet, so 34 degrees down.
    const CoopLocalCam2::Switches sw = CoopLocalCam2::Switches::FromEnv([](const char* n) -> const char* {
        return std::strcmp(n, "LICHII_COOP_LOCAL_CAM2_FULL_ROM") == 0 ? "0" : nullptr;
    });
    const CoopLocalCam2::Vec3 sign{0, 0.3, -6.4};
    const CoopLocalCam2::Vec3 over{0, 0.3 + 1.6, -6.4};
    const double fov = 45.0 * 3.14159265358979 / 180.0, aspect = 960.0 / 1080.0;
    const auto run = [&](const CoopLocalCam2::Switches& w, bool frame, std::vector<Out>* all = nullptr) {
        Driver driver(w);
        In in;
        in.feet = CoopLocalCam2::Vec3{0, 0, 0};
        in.game_yaw = 0.0;
        in.dt = 1.0 / 30.0;
        Out out;
        for (int i = 0; i < 90; ++i) {
            if (i >= 10) {
                in.lock = sign;
                if (frame) in.frame = over;
            }
            out = driver.Step(in);
            if (all != nullptr) all->push_back(out);
        }
        return out;
    };
    const Out turned = run(sw, false);
    std::vector<Out> steps;
    const Out framed = run(sw, true, &steps);
    REQUIRE(turned.look.has_value());
    REQUIRE(framed.look.has_value());
    const auto at = [&](const Out& o, const CoopLocalCam2::Vec3& p) {
        return CoopLocalFairySense::ProjectTo(o.look->eye, o.look->target, p, aspect, fov);
    };
    // Turned only (the first build): the point over her target is above the top edge of her part.
    REQUIRE(at(turned, over).has_value());
    CHECK((*at(turned, over))[1] < 0.0);
    // Framed: it is inside her picture, and so is she from the knees up (her head well inside).
    REQUIRE(at(framed, over).has_value());
    REQUIRE(at(framed, {0, 1.1, 0}).has_value());
    REQUIRE(at(framed, {0, 0.44, 0}).has_value());
    INFO("framed: mark " << (*at(framed, over))[1] << " head " << (*at(framed, {0, 1.1, 0}))[1] << " knees "
                         << (*at(framed, {0, 0.44, 0}))[1] << ", turned: mark " << (*at(turned, over))[1]);
    CHECK((*at(framed, over))[1] > 0.02);
    CHECK((*at(framed, over))[1] < 0.5);
    CHECK((*at(framed, {0, 1.1, 0}))[1] < 0.85);
    CHECK((*at(framed, {0, 0.44, 0}))[1] < 1.0);
    CHECK(CoopLocalCam2::AngleAt(framed.look->eye, framed.look->target, {0, 0.44, 0}) <= CoopLocalCam2::kFrameFeet + 1.0e-6);
    // The marker then lands over the sign, in her part, without being moved to an edge.
    {
        using namespace CoopLocalFairyAim;
        bool clamped = true;
        const auto mark = PlaceMarkIn(Look{framed.look->eye, framed.look->target}, Aim{1, {0, 0.3f, -6.4f}, 1.6f},
                                      Box{960, 0, 960, 1080}, 45.0f, 0, &clamped);
        REQUIRE(mark.has_value());
        CHECK_FALSE(clamped);
        CHECK(mark->x0 >= 960.0f);
    }
    // The eye is not higher than it was and never under the height the camera keeps over her feet (the ferns' rule).
    CHECK(framed.look->eye[1] <= turned.look->eye[1] + 1.0e-6);
    CHECK(framed.look->eye[1] >= sw.clear - 1.0e-6);
    CHECK(std::fabs(framed.look->eye[0] - turned.look->eye[0]) < 0.01);
    // The look-at point moved toward her target, by no more than the most.
    const double moved = std::hypot(framed.look->target[0] - turned.look->target[0],
                                    framed.look->target[1] - turned.look->target[1],
                                    framed.look->target[2] - turned.look->target[2]);
    CHECK(moved > 0.3);
    CHECK(moved <= 1.2 + 1.0e-6);
    CHECK(framed.look->target[2] < turned.look->target[2]);
    // Eased: no jump of the look-at point or of the eye from one frame to the next.
    for (std::size_t i = 1; i < steps.size(); ++i) {
        for (const bool eye : {false, true}) {
            const auto& a = eye ? steps[i].look->eye : steps[i].look->target;
            const auto& b = eye ? steps[i - 1].look->eye : steps[i - 1].look->target;
            CHECK(std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) < (eye ? 1.5 : 0.3));   // (the eye swings behind her)
        }
    }
    // Her walking stick's turn is the same with and without the framing (it is her camera's yaw).
    CHECK(framed.turn == doctest::Approx(turned.turn).epsilon(0.001));
    // A camera that looks down more steeply than its rule needs (no height rule, 45 degrees) comes down behind her.
    CoopLocalCam2::Switches steep;
    steep.clear = 0.0;
    steep.pitch_deg = 45.0;
    const Out steep_turned = run(steep, false), steep_framed = run(steep, true);
    CHECK(steep_framed.look->eye[1] < steep_turned.look->eye[1] - 0.5);
    CHECK(steep_framed.look->eye[2] > steep_turned.look->eye[2]);
    CHECK((*at(steep_framed, over))[1] > 0.02);
    // Let go: eased back to exactly the camera without it.
    Driver a(sw), b(sw);
    In in;
    in.feet = CoopLocalCam2::Vec3{0, 0, 0};
    in.game_yaw = 0.0;
    in.dt = 1.0 / 30.0;
    Out oa, ob;
    for (int i = 0; i < 150; ++i) {
        In ia = in, ib = in;
        if (i >= 10 && i < 70) {
            ia.lock = ib.lock = sign;
            ia.frame = over;
        }
        const Out before = oa;
        oa = a.Step(ia);
        ob = b.Step(ib);
        if (i > 0 && before.look) {
            CHECK(std::hypot(oa.look->target[0] - before.look->target[0], oa.look->target[1] - before.look->target[1],
                             oa.look->target[2] - before.look->target[2]) < 0.3);
        }
    }
    for (int i = 0; i < 3; ++i) {
        CHECK(oa.look->target[i] == doctest::Approx(ob.look->target[i]).epsilon(1.0e-9));
        CHECK(oa.look->eye[i] == doctest::Approx(ob.look->eye[i]).epsilon(1.0e-9));
    }
    // The pure steps: never more than the share or the most, nothing for no mix, a far point is capped.
    using CoopLocalCam2::Framed;
    const CoopLocalCam2::Vec3 t{0, 1, 0};
    CHECK(Framed(t, {0, 1, -2}, 1.0, 1.6)[2] == doctest::Approx(-2.0 * CoopLocalCam2::kFrameShare));
    CHECK(Framed(t, {0, 1, -40}, 1.0, 1.6)[2] == doctest::Approx(-1.6));
    CHECK(Framed(t, {0, 1, -40}, 0.0, 1.6)[2] == doctest::Approx(0.0));
    CHECK(Framed(t, {0, 1, -40}, 1.0, 0.0)[2] == doctest::Approx(0.0));
    CHECK(Framed(t, t, 1.0, 1.6)[1] == doctest::Approx(1.0));
    CHECK(In{}.frame_most == doctest::Approx(1.2));
    // The eye's way down: to the framing pitch at most, never up, never under the floor it is given, nothing for no mix.
    using CoopLocalCam2::Lowered;
    const CoopLocalCam2::Vec3 high{0, 1 + 3.0, 2.0};
    const auto pitch_of = [&](const CoopLocalCam2::Vec3& e) { return std::atan2(e[1] - t[1], std::hypot(e[0] - t[0], e[2] - t[2])); };
    CHECK(pitch_of(Lowered(high, t, 1.0, -100.0)) == doctest::Approx(CoopLocalCam2::kFramePitch));
    CHECK(pitch_of(Lowered(high, t, 0.5, -100.0)) == doctest::Approx((pitch_of(high) + CoopLocalCam2::kFramePitch) * 0.5));
    CHECK(Lowered(high, t, 0.0, -100.0)[1] == doctest::Approx(high[1]));
    CHECK(Lowered(high, t, 1.0, 3.0)[1] >= 3.0 - 1.0e-6);                // (the clear rule's height)
    CHECK(Lowered(high, t, 1.0, 99.0)[1] == doctest::Approx(high[1]));   // (a floor over it: left as it is)
    const CoopLocalCam2::Vec3 low{0, 1 + 0.2, 4.0};
    CHECK(Lowered(low, t, 1.0, -100.0)[1] == doctest::Approx(low[1]));   // already flatter: not raised
    CHECK(std::hypot(Lowered(high, t, 1.0, -100.0)[1] - t[1], Lowered(high, t, 1.0, -100.0)[2]) ==
          doctest::Approx(std::hypot(3.0, 2.0)));
}

TEST_CASE("local fairy fix 2, the board: her own camera and her part's shape are kept for her fairy, each player's own") {
    using namespace CoopLocalFairyAim;
    Board board;
    CHECK_FALSE(board.ViewOf(1, 1000, 45.0).has_value());
    board.SetLook(1, {0, 2, 6}, {0, 1, 0}, 1000);
    const auto v = board.ViewOf(1, 1100, 45.0);
    REQUIRE(v.has_value());
    CHECK(v->aspect == doctest::Approx(960.0 / 1080.0));   // side by side until the draw thread says
    CHECK(v->eye[2] == doctest::Approx(6.0));
    board.SetShape(1, 1920.0 / 540.0);
    CHECK(board.ViewOf(1, 1100, 45.0)->aspect == doctest::Approx(1920.0 / 540.0));
    board.SetShape(1, 0.0);     // nonsense is not taken
    board.SetShape(1, 1.0e9);
    CHECK(board.ViewOf(1, 1100, 45.0)->aspect == doctest::Approx(1920.0 / 540.0));
    CHECK_FALSE(board.ViewOf(2, 1100, 45.0).has_value());
    CHECK_FALSE(board.ViewOf(0, 1100, 45.0).has_value());
    CHECK_FALSE(board.ViewOf(1, 1000 + Board::kFreshMs + 1, 45.0).has_value());   // stale
}

TEST_CASE("local fairy fix 2, the Navi watch: Navi at player 1's target is said, Navi at player 2's own target is said in capitals") {
    const Vec3 p1{0, 0, 0}, p2{10, 0, 0};
    const Vec3 t1{0, 0, -6}, t2{10, 0, -6};   // two different things, 10 apart
    const auto frame = [&](Vec3 navi, bool z1, bool z2, std::uint64_t ms) {
        NaviFrame f;
        f.navi = navi;
        f.p1 = p1;
        f.p2 = p2;
        f.z1 = z1;
        f.z2 = z2;
        if (z1) f.cursor = t1;
        if (z2) f.p2_target = t2;
        f.now_ms = ms;
        return f;
    };
    const auto all = [](NaviWatch& w, const std::vector<NaviFrame>& frames) {
        std::vector<std::string> lines;
        for (const NaviFrame& f : frames) {
            for (std::string& l : w.Step(f)) lines.push_back(std::move(l));
        }
        return lines;
    };
    const auto seconds = [&](Vec3 navi, bool z1, bool z2, int n = 120, std::uint64_t from = 1000) {
        std::vector<NaviFrame> fs;
        for (int i = 0; i < n; ++i) fs.push_back(frame(navi, z1, z2, from + static_cast<std::uint64_t>(i) * 16));
        return fs;
    };
    // (the clip step) Both hold Z at different things; Navi flies to player 1's and stays there.
    {
        NaviWatch w;
        auto lines = all(w, seconds({0, 1.2f, -6}, true, true));
        CHECK(Has(lines, "Navi: found"));
        CHECK(Has(lines, "Navi is at player 1's target"));
        CHECK(Has(lines, "Navi stays away from player 2's target"));
        CHECK_FALSE(Has(lines, "NAVI IS AT PLAYER 2'S TARGET"));
        CHECK_FALSE(Has(lines, "cannot tell"));
        CHECK(w.bad_frames() == 0);
        CHECK(w.p2_frames() == 120);
        CHECK(w.away_frames() == 120);
        CHECK(w.p1_at_frames() == 120);
        CHECK(Has(lines, "fairy probe: Navi: Navi at"));   // her place, once a second while a Z is held
        CHECK(Has(lines, "over the ground)"));             // (review 2, B1) the distances are printed, both kinds
        CHECK(w.Summary().find("120 with player 2's own target held: away 120, at it 0, cannot tell 0") != std::string::npos);
        CHECK(w.Summary().find("player 1's own target held 120, Navi at it 120") != std::string::npos);
        // (review 2, B1) The hold's own count, said when she lets go: the positive evidence the round's checks ask for.
        CHECK_FALSE(Has(lines, "own target was held"));
        lines = all(w, seconds({0, 1.2f, -6}, true, false, 2, 4000));
        CHECK(Has(lines, "Navi watch: player 2's own target was held 120 frames with Navi seen: away 120, at it 0, "
                         "cannot tell 0, nearest 10.0 over the ground"));
        CHECK_FALSE(Has(all(w, seconds({0, 1.2f, -6}, true, false, 5, 5000)), "own target was held"));   // (once)
    }
    // Only player 2 holds Z; Navi stays by player 1: good.
    {
        NaviWatch w;
        const auto lines = all(w, seconds({0.4f, 1.2f, 0.2f}, false, true));
        CHECK(Has(lines, "Navi stays away from player 2's target"));
        CHECK_FALSE(Has(lines, "NAVI"));
    }
    // Only player 2 holds Z and Navi flies to HER target: the failure, in capitals, and counted.
    {
        NaviWatch w;
        auto lines = all(w, seconds({10, 1.3f, -6}, false, true));
        CHECK(Has(lines, "NAVI IS AT PLAYER 2'S TARGET"));
        CHECK_FALSE(Has(lines, "stays away"));
        CHECK(w.bad_frames() == 120);
        CHECK(w.away_frames() == 0);
        lines = all(w, seconds({10, 1.3f, -6}, false, false, 1, 4000));
        CHECK(Has(lines, "was held 120 frames with Navi seen: away 0, at it 120, cannot tell 0, nearest 0.0"));
    }
    // Both at different things and Navi at player 2's: the failure too.
    {
        NaviWatch w;
        CHECK(Has(all(w, seconds({10, 1.3f, -6}, true, true)), "NAVI IS AT PLAYER 2'S TARGET"));
    }
    // Both hold Z at the SAME thing: Navi there is player 1's right, not a failure, but it is no proof either:
    // "cannot tell", never counted as "away".
    {
        NaviWatch w;
        std::vector<NaviFrame> fs = seconds({10, 1.3f, -6}, true, true);
        for (NaviFrame& f : fs) f.cursor = t2;
        const auto lines = all(w, fs);
        CHECK_FALSE(Has(lines, "NAVI IS AT PLAYER 2'S TARGET"));
        CHECK_FALSE(Has(lines, "stays away"));
        CHECK(Has(lines, "cannot tell whose target she is at (player 1's own target is at player 2's)"));
        CHECK(w.bad_frames() == 0);
        CHECK(w.away_frames() == 0);
        CHECK(w.unclear_frames() == 120);
    }
    // A blink at her target (a fly-by under half a second) is not said in capitals; its frames are counted.
    {
        NaviWatch w;
        std::vector<NaviFrame> fs = seconds({0, 1.2f, 0}, false, true, 60);
        for (int i = 0; i < 10; ++i) fs.push_back(frame({10, 1.3f, -6}, false, true, 1960 + static_cast<std::uint64_t>(i) * 16));
        for (int i = 0; i < 60; ++i) fs.push_back(frame({0, 1.2f, 0}, false, true, 2120 + static_cast<std::uint64_t>(i) * 16));
        CHECK_FALSE(Has(all(w, fs), "NAVI IS AT PLAYER 2'S TARGET"));
        CHECK(w.bad_frames() == 10);
    }
    // Nobody holds Z and Navi sits by player 2, away from player 1, for over two seconds: in capitals.
    {
        NaviWatch w;
        const auto lines = all(w, seconds({10.3f, 1.2f, 0.2f}, false, false, 200));
        CHECK(Has(lines, "NAVI IS BY PLAYER 2"));
        NaviWatch ok;
        CHECK_FALSE(Has(all(ok, seconds({0.3f, 1.2f, 0.2f}, false, false, 200)), "NAVI"));
        // (review 2, B1) Also at an ADULT's head: 2.0 over her feet (a 1.6 ball round her feet missed it).
        NaviWatch adult;
        CHECK(Has(all(adult, seconds({10.3f, 2.0f, 0.2f}, false, false, 200)), "NAVI IS BY PLAYER 2"));
    }
    // The players side by side: "by player 2" cannot be told and is not said.
    {
        NaviWatch w;
        std::vector<NaviFrame> fs = seconds({1.0f, 1.2f, 0}, false, false, 200);
        for (NaviFrame& f : fs) f.p2 = Vec3{1.2f, 0, 0};
        CHECK_FALSE(Has(all(w, fs), "NAVI"));
    }
    // The probe's "2": her place every frame, Z or not; else only while a Z is held, once a second.
    {
        NaviWatch every(CoopLocalFairySense::NaviSettingsFor("2"));
        int n = 0;
        for (const std::string& l : all(every, seconds({0.3f, 1.2f, 0.2f}, false, false, 100))) {
            n += l.find("fairy probe: Navi: Navi at") != std::string::npos ? 1 : 0;
        }
        CHECK(n == 100);
        NaviWatch quiet(CoopLocalFairySense::NaviSettingsFor("1"));
        CHECK_FALSE(Has(all(quiet, seconds({0.3f, 1.2f, 0.2f}, false, false, 100)), "fairy probe: Navi: Navi at"));
        NaviWatch held(CoopLocalFairySense::NaviSettingsFor("1"));
        n = 0;
        for (const std::string& l : all(held, seconds({0.3f, 1.2f, 0.2f}, true, false, 200))) {
            n += l.find("fairy probe: Navi: Navi at") != std::string::npos ? 1 : 0;
        }
        CHECK(n >= 3);
        CHECK(n <= 5);
    }
    // No Navi in the scene: said once, nothing is counted against anyone, and nothing FOR anyone either: the
    // frames without Navi are not frames of "away".
    {
        NaviWatch w;
        std::vector<NaviFrame> fs = seconds({0, 1.2f, 0}, false, true, 10);
        NaviFrame gone = frame({0, 0, 0}, false, true, 1200);
        gone.navi.reset();
        fs.push_back(gone);
        fs.push_back(gone);
        const auto lines = all(w, fs);
        int n = 0;
        for (const std::string& l : lines) n += l.find("Navi: not found") != std::string::npos ? 1 : 0;
        CHECK(n == 1);
        CHECK(w.bad_frames() == 0);
        CHECK(w.p2_frames() == 10);
        CHECK(Has(lines, "was held 10 frames with Navi seen: away 10"));
    }
}

TEST_CASE("local fairy review 2, B1: the Navi watch does not lean toward passing (the reviewer's probe D)") {
    // Player 2 at (0,0,0) holds her own target, whose feet are at (0,0,-5).
    const Vec3 tgt{0, 0, -5};
    struct Result {
        std::vector<std::string> lines;
        std::uint64_t bad = 0, away = 0, unclear = 0, held = 0;
    };
    const auto run = [&](Vec3 navi, Vec3 p1, std::optional<Vec3> cursor, bool z1, std::optional<Vec3> target = Vec3{0, 0, -5}) {
        NaviWatch w;
        Result r;
        for (int i = 0; i < 122; ++i) {
            NaviFrame f;
            f.navi = navi;
            f.p1 = p1;
            f.p2 = Vec3{0, 0, 0};
            f.p2_target = target;
            f.cursor = cursor;
            f.z1 = z1;
            f.z2 = i < 120;   // (two last frames: she lets go, the hold is counted)
            f.now_ms = 1000 + static_cast<std::uint64_t>(i) * 33;
            for (std::string& l : w.Step(f)) r.lines.push_back(std::move(l));
        }
        r.bad = w.bad_frames();
        r.away = w.away_frames();
        r.unclear = w.unclear_frames();
        r.held = w.p2_frames();
        return r;
    };
    const Vec3 far1{10, 0, 0};
    const auto capitals = [](const Result& r) {
        return Has(r.lines, "NAVI IS AT PLAYER 2'S TARGET") && !Has(r.lines, "stays away") && r.bad == 120 && r.away == 0;
    };
    // D1 to D3: Navi over her target at any height a thing's head may be: a child's, an adult's, a ReDead's.
    CHECK(capitals(run({0, 1.0f, -5}, far1, std::nullopt, false)));
    CHECK(capitals(run({0, 2.3f, -5}, far1, std::nullopt, false)));
    CHECK(capitals(run({0, 3.0f, -5}, far1, std::nullopt, false)));
    CHECK(capitals(run({0.8f, 5.5f, -5.6f}, far1, std::nullopt, false)));
    // Far over it, or under the floor: not at it (another storey).
    CHECK(run({0, 9.0f, -5}, far1, std::nullopt, false).away == 120);
    CHECK(run({0, -3.0f, -5}, far1, std::nullopt, false).away == 120);
    // The same reach over the ground for both players' targets.
    {
        NaviWatch w;
        const float reach = CoopLocalFairySense::NaviSettings{}.at_flat;
        CHECK(w.AtThing({reach - 0.05f, 1.5f, 0}, {0, 0, 0}));
        CHECK(w.AtCursor({reach - 0.05f, 1.5f, 0}, {0, 0, 0}));
        CHECK_FALSE(w.AtThing({reach + 0.05f, 1.5f, 0}, {0, 0, 0}));
        CHECK_FALSE(w.AtCursor({reach + 0.05f, 1.5f, 0}, {0, 0, 0}));
    }
    // D4: Navi AT her target while player 1 stands 2.9 from it. He is not where Navi is: no excuse.
    CHECK(capitals(run({0, 1.0f, -5}, {2.9f, 0, -5}, std::nullopt, false)));
    // Player 1 stands AT her target with Navi by his own head: it cannot be told, and it is not counted as away.
    {
        const Result r = run({0.3f, 1.2f, -5}, {0.5f, 0, -5}, std::nullopt, false);
        CHECK_FALSE(Has(r.lines, "NAVI IS AT PLAYER 2'S TARGET"));
        CHECK_FALSE(Has(r.lines, "stays away"));
        CHECK(Has(r.lines, "cannot tell whose target she is at (player 1 himself is at player 2's target)"));
        CHECK(r.unclear == 120);
        CHECK(r.away == 0);
        CHECK(Has(r.lines, "away 0, at it 0, cannot tell 120"));
    }
    // D5: Navi AT her target while player 1's cursor is on ANOTHER thing 2.9 away, his Z held: no excuse. The same
    // with his cursor 2.0 away (within reach of Navi, but she is nearer to player 2's target).
    CHECK(capitals(run({0, 1.0f, -5}, far1, Vec3{2.9f, 0, -5}, true)));
    CHECK(capitals(run({0, 1.0f, -5}, far1, Vec3{2.0f, 1.5f, -5}, true)));
    // Navi at player 1's own target, which is 2.0 from player 2's: she is where she should be, and near player 2's
    // too: cannot tell (place them apart), not capitals, not "away".
    {
        const Result r = run({2.0f, 1.2f, -5}, far1, Vec3{2.0f, 1.5f, -5}, true);
        CHECK_FALSE(Has(r.lines, "NAVI"));
        CHECK(Has(r.lines, "Navi is at player 1's target"));
        CHECK(r.unclear == 120);
        CHECK(r.away == 0);
    }
    // D6: a cursor still read 1 m from her target while player 1's Z is UP excuses nothing.
    CHECK(capitals(run({0, 1.0f, -5}, far1, Vec3{1.0f, 0, -5}, false)));
    // Positive evidence: her Z held but her pick took NOTHING (no target of her own): no frame is counted, no
    // "stays away" is said, no hold is counted. The round's checks then say "not shown", not OK.
    {
        const Result r = run({10.3f, 1.2f, 0}, far1, std::nullopt, false, std::nullopt);
        CHECK(r.held == 0);
        CHECK(r.away == 0);
        CHECK_FALSE(Has(r.lines, "stays away"));
        CHECK_FALSE(Has(r.lines, "own target was held"));
    }
    // And the good case still reads good: Navi by player 1, 10 m off.
    {
        const Result r = run({10.3f, 1.2f, 0}, far1, std::nullopt, false);
        CHECK(Has(r.lines, "Navi stays away from player 2's target"));
        CHECK(Has(r.lines, "was held 120 frames with Navi seen: away 120, at it 0, cannot tell 0, nearest 11."));
        CHECK(r.bad == 0);
    }
    (void)tgt;
}

TEST_CASE("local fairy fix 2, her colour: the Kokiri fairies' own, on her own model alone, never on Navi's") {
    // The default with the fairy on: the game's own Kokiri body colour; off without the fairy, or by its switch.
    const Colour d = Colour::Parse(true, "", "");
    CHECK(d.on);
    CHECK(d.rgb == CoopLocalFairySense::kKokiriRgb);
    CHECK(d.strength == doctest::Approx(CoopLocalFairySense::kColourStrength));
    CHECK_FALSE(Colour::Parse(false, "", "").on);
    CHECK_FALSE(Colour::Parse(true, "0", "").on);
    CHECK_FALSE(Colour::Parse(true, "off", "").on);
    CHECK(Colour::Parse(true, "kokiri", "").rgb == CoopLocalFairySense::kKokiriRgb);
    CHECK(Colour::Parse(true, "#40C060", "0.8").rgb == 0x40C060u);
    CHECK(Colour::Parse(true, "40c060", "0.8").strength == doctest::Approx(0.8f));
    CHECK(Colour::Parse(true, "green", "7").rgb == CoopLocalFairySense::kKokiriRgb);   // (not a colour: the default)
    CHECK(Colour::Parse(true, "green", "7").strength == doctest::Approx(CoopLocalFairySense::kColourStrength));
    const auto rgba = d.Rgba();
    CHECK(rgba[0] == doctest::Approx(164.0f / 255.0f));
    CHECK(rgba[1] == doctest::Approx(30.0f / 255.0f));
    CHECK(rgba[2] == doctest::Approx(29.0f / 255.0f));
    CHECK(rgba[3] == doctest::Approx(0.6f));
    CHECK(rgba[0] > rgba[1] * 3.0f);   // not Navi's white (183, 174, 161)
    // Which model object may take it: an allow-list (review 2, B2). Every fact must hold.
    constexpr std::uint64_t kFairy = 0x10544ce3a0, kFairyModel = 0x1054400000;
    constexpr std::uint64_t kScene = CoopLocalFairySense::SceneMark("Field/KokiriForest");
    const auto good = [&] {
        ColourFacts f;
        f.actor = kFairy;
        f.model = kFairyModel;
        f.present = true;
        f.slot_name = "CoopFairy_Saria";
        f.read_name = "CoopFairy_Saria";
        f.scene = kScene;
        f.scene_first = kScene;
        f.walk_whole = true;
        f.walk_met_her = true;
        f.others_with_model = 0;
        return f;
    };
    CHECK(MayColour(good()) == ColourNo::ok);
    CHECK(MayColour(ColourFacts{}) == ColourNo::no_model);   // (nothing known: nothing written)
    const auto with = [&](auto&& change) {
        ColourFacts f = good();
        change(f);
        return MayColour(f);
    };
    CHECK(with([](ColourFacts& f) { f.actor = 0; }) == ColourNo::no_model);
    CHECK(with([](ColourFacts& f) { f.model = 0; }) == ColourNo::no_model);
    CHECK(with([](ColourFacts& f) { f.present = false; }) == ColourNo::not_present);
    // Only the pack's own fairy actors: never the game's own kinds, whatever is read from the actor.
    for (const char* name : {"Npc_Navi", "Dm_Npc_Navi", "Npc_Kokiri_011_Child", "", "CoopFairy_", "CoopPuppet_Child"}) {
        CHECK(with([&](ColourFacts& f) { f.slot_name = f.read_name = name; }) == ColourNo::not_ours);
    }
    CHECK(CoopLocalFairySense::OurFairyActor("CoopFairy_Saria"));
    // The name read from the actor must be the slot's (an address that is another actor's now, or unreadable).
    CHECK(with([](ColourFacts& f) { f.read_name = ""; }) == ColourNo::name);
    CHECK(with([](ColourFacts& f) { f.read_name = "Npc_Navi"; }) == ColourNo::name);
    CHECK(with([](ColourFacts& f) { f.read_name = "Dm_Npc_Navi"; }) == ColourNo::name);
    CHECK(with([](ColourFacts& f) { f.read_name = "CoopFairy_Sari"; }) == ColourNo::name);
    // The scene: none in a load, and never another than the one she was made in.
    CHECK(with([](ColourFacts& f) { f.scene = 0; }) == ColourNo::no_scene);
    CHECK(with([](ColourFacts& f) { f.scene_first = 0; }) == ColourNo::no_scene);
    CHECK(with([](ColourFacts& f) { f.scene = CoopLocalFairySense::SceneMark("Field/HyruleField"); }) == ColourNo::scene);
    // The walk of the game's actors: whole, with her in it, and no other actor with her model object. This is what
    // keeps Navi's model from her colour whether or not anyone knows where Navi is (the reviewer's probe A: "Navi
    // not known" used to pass everything).
    CHECK(with([](ColourFacts& f) { f.walk_whole = false; }) == ColourNo::walk);
    CHECK(with([](ColourFacts& f) { f.walk_met_her = false; }) == ColourNo::walk);
    CHECK(with([](ColourFacts& f) { f.others_with_model = 1; }) == ColourNo::shared);
    CHECK(with([](ColourFacts& f) { f.others_with_model = 7; }) == ColourNo::shared);
    // What is said in capitals (a refusal) and what only waits.
    using CoopLocalFairySense::Refused;
    CHECK(Refused(ColourNo::not_ours));
    CHECK(Refused(ColourNo::name));
    CHECK(Refused(ColourNo::scene));
    CHECK(Refused(ColourNo::shared));
    CHECK_FALSE(Refused(ColourNo::ok));
    CHECK_FALSE(Refused(ColourNo::no_model));
    CHECK_FALSE(Refused(ColourNo::not_present));
    CHECK_FALSE(Refused(ColourNo::no_scene));
    CHECK_FALSE(Refused(ColourNo::walk));
    for (int i = 0; i <= static_cast<int>(ColourNo::shared); ++i) {
        CHECK(std::string(CoopLocalFairySense::ColourNoText(static_cast<ColourNo>(i))).size() > 1);
    }
}

TEST_CASE("local fairy review 2, B2: the scene she was made in is kept per slot, and each verdict is said once") {
    using CoopLocalFairySense::SceneMark;
    CHECK(SceneMark("") == 0);
    CHECK(SceneMark("Field/KokiriForest") != 0);
    CHECK(SceneMark("Field/KokiriForest") == SceneMark("Field/KokiriForest"));
    CHECK(SceneMark("Field/KokiriForest") != SceneMark("Field/HyruleField"));
    const std::uint64_t a = SceneMark("A"), b = SceneMark("B");
    ColourGate gate;
    // Seen live first in a load (no scene): none yet; then the first scene with a name is hers and stays hers.
    CHECK(gate.First(20, 0x100, 0) == 0);
    CHECK(gate.First(20, 0x100, a) == a);
    CHECK(gate.First(20, 0x100, b) == a);   // the scene changed under her: MayColour says "scene"
    CHECK(gate.First(20, 0x100, 0) == a);
    CHECK(gate.First(20, 0x100, a) == a);   // back in her scene (the same scene loaded again keeps her)
    // Another actor in the slot (made anew): starts anew. Another slot: its own.
    CHECK(gate.First(20, 0x200, b) == b);
    CHECK(gate.First(21, 0x300, a) == a);
    CHECK(gate.size() == 2);
    // The slot is not live: forgotten, so the SAME address made again in another scene is not held to the old one.
    gate.Gone(20);
    CHECK(gate.size() == 1);
    CHECK(gate.First(20, 0x200, a) == a);
    // Said: "ok" once, a refusal once per kind, again after a change; a wait only when it has lasted.
    CHECK(gate.Say(20, ColourNo::ok));
    CHECK_FALSE(gate.Say(20, ColourNo::ok));
    CHECK(gate.Say(20, ColourNo::shared));
    CHECK_FALSE(gate.Say(20, ColourNo::shared));
    CHECK(gate.Say(20, ColourNo::name));
    CHECK(gate.Say(20, ColourNo::ok));
    int said = 0;
    for (int i = 0; i < 1000; ++i) said += gate.Say(20, ColourNo::walk, 300) ? 1 : 0;
    CHECK(said == 1);
    CHECK_FALSE(gate.Say(99, ColourNo::ok));   // (a slot never seen)
}

TEST_CASE("local fairy fix 2, player 1's feet as floor: only while his height is steady") {
    Walker w;
    std::uint64_t now = 1000;
    CHECK_FALSE(w.Step({0, 0, 0}, now));
    bool calm = false;
    for (int i = 0; i < 40; ++i) calm = w.Step({static_cast<float>(i) * 0.1f, 0, 0}, now += 16);
    CHECK(calm);
    // A fall: not floor, and not for a moment after landing.
    float y = 0.0f;
    for (int i = 0; i < 30; ++i) {
        y -= 0.15f;
        CHECK_FALSE(w.Step({4, y, 0}, now += 16));
    }
    CHECK_FALSE(w.Step({4, y, 0}, now += 16));
    for (int i = 0; i < 40; ++i) calm = w.Step({4, y, 0}, now += 16);
    CHECK(calm);
    // A long gap (a load) or a place that is not a number starts anew.
    CHECK_FALSE(w.Step({4, y, 0}, now += 5000));
    CHECK_FALSE(w.Step({std::nanf(""), y, 0}, now += 16));
}

TEST_CASE("local fairy fix 2, a target whose place is not a number is no target (N2)") {
    Flight flight;
    FlightIn in;
    in.number = 20;
    in.owner = {0, 0, 0};
    in.shoulder = {0.35f, 1.05f, -0.25f};
    Candidate bad = Thing(1, {std::nanf(""), 0, -4}, "Enemy_A");
    std::uint64_t now = 1000;
    FlightOut out;
    for (int i = 0; i < 60; ++i, now += 16) {
        in.now_ms = now;
        in.target = bad;
        out = flight.Step(in);
        CHECK(std::isfinite(out.at[0] + out.at[1] + out.at[2]));
        CHECK(out.mode != Mode::target);
    }
    CHECK(Flat(out.at, in.owner) < 0.7f);
}

TEST_CASE("local fairy review 2, B3: she faces her camera, or stands side-on to it, and her Z still takes the thing in front of her") {
    // The reviewer's probe C. Her camera is in FRONT of her (she ran toward it), looking back at her; a sign 4 m
    // ahead of her is behind her camera. Fix round 2 as first written took nothing.
    const Vec3 at{0, 0, 0}, forward{0, 0, -1};
    const std::vector<Candidate> seen{Thing(1, {0, 0, -4.0f}, "Obj_Kokiri_Signboard_A_01"),
                                      Thing(2, {0.5f, 0, -7.0f}, "Npc_Kokiri_003_Child")};
    View front;
    front.eye = {0, 2.5, -2.5};
    front.target = {0, 1.0, 0};
    const InView front_view = [front](const Vec3& p) { return front.Sees(p, -0.1); };
    CHECK_FALSE(front_view(MiddleOf(seen[0], LockSettings{})));
    CHECK_FALSE(front_view(MiddleOf(seen[1], LockSettings{})));
    bool by_facing = false;
    REQUIRE(Best(seen, at, forward, {}, front_view, &by_facing) != nullptr);
    CHECK(Best(seen, at, forward, {}, front_view, &by_facing)->id == 1);
    CHECK(by_facing);
    // Her camera side-on (she turned a quarter and has not moved on).
    View side;
    side.eye = {2.5, 2.5, 0};
    side.target = {0, 1.0, 0};
    const InView side_view = [side](const Vec3& p) { return side.Sees(p, -0.1); };
    REQUIRE(Best(seen, at, forward, {}, side_view, &by_facing) != nullptr);
    CHECK(Best(seen, at, forward, {}, side_view, &by_facing)->id == 1);
    // What she does NOT face is still not taken (behind her, farther than the near circle), camera or not.
    CHECK(Best({Thing(3, {0, 0, 5.0f}, "Npc_Behind")}, at, forward, {}, front_view) == nullptr);
    // The height rule holds for the fallback too: round ff1's roof Kokiri alone is never taken.
    const Vec3 ff1{1.4f, 110.7f, -11.4f}, ff1_forward{-5.0f, 0.0f, -4.0f};
    const InView nothing = [](const Vec3&) { return false; };
    CHECK(Best({Thing(4, {-1.1f, 113.6f, -15.4f}, "Npc_Kokiri_011_Child")}, ff1, ff1_forward, {}, nothing) == nullptr);
    const std::vector<Candidate> roof{Thing(4, {-1.1f, 113.6f, -15.4f}, "Npc_Kokiri_011_Child"),
                                      Thing(5, {-3.6f, 110.6f, -15.4f}, "Obj_Kokiri_Signboard_A_01")};
    REQUIRE(Best(roof, ff1, ff1_forward, {}, nothing) != nullptr);
    CHECK(Best(roof, ff1, ff1_forward, {}, nothing)->id == 5);

    // The lock: a target taken by her facing is not let go for being out of her picture before it has once been in
    // it (her camera needs its turn; with her camera's turn off it is held as the game holds one).
    Lock lock;
    Scan scan;
    scan.z = true;
    scan.presses = 1;
    scan.serial = 1;
    scan.seen = seen;
    bool in_picture = false;
    const InView view = [&in_picture](const Vec3&) { return in_picture; };
    REQUIRE(lock.Step(scan, at, forward, view).has_value());
    CHECK(lock.Step(scan, at, forward, view)->id == 1);
    CHECK(lock.by_facing());
    const int looks = LockSettings{}.unseen_looks;
    for (int i = 0; i < looks * 4; ++i) {
        ++scan.serial;
        CHECK(lock.Step(scan, at, forward, view).has_value());
    }
    // Her camera has turned to it: in her picture. From then on the rule of two seconds out of it holds again.
    in_picture = true;
    ++scan.serial;
    CHECK(lock.Step(scan, at, forward, view).has_value());
    in_picture = false;
    for (int i = 0; i < looks; ++i) {
        ++scan.serial;
        CHECK(lock.Step(scan, at, forward, view).has_value());
    }
    ++scan.serial;
    CHECK_FALSE(lock.Step(scan, at, forward, view).has_value());
    CHECK_FALSE(lock.by_facing());
    // A new press with it in her picture: taken by her picture, not said to be by her facing.
    in_picture = true;
    scan.presses = 2;
    ++scan.serial;
    lock.Step(scan, at, forward, view);
    ++scan.serial;
    REQUIRE(lock.Step(scan, at, forward, view).has_value());
    CHECK_FALSE(lock.by_facing());

    // The pilot says how it was taken, for the round's log (tools/flight-check.sh pick-facing).
    Target owner = At(20, at);
    owner.rotation = {-1, 0, 0, 0, 1, 0, 0, 0, -1};   // her z axis along -z
    Pilot pilot(Switches::Parse("", "", ""));
    std::vector<std::string> said;
    Scan s;
    s.z = true;
    s.presses = 1;
    s.serial = 1;
    s.seen = seen;
    std::uint64_t now = 1000;
    for (int i = 0; i < 10; ++i, now += 16) {
        Input puppets = Frame({owner});
        Input fairies = Frame({Shoulder(owner)});
        for (std::string& l : pilot.Fly(puppets, fairies, kLocal, [&](int) { return s; }, now, [&](int) {
                 Sense sense;
                 sense.view = front;
                 return sense;
             })) {
            said.push_back(std::move(l));
        }
        ++s.serial;
    }
    CHECK(Has(said, "flies to her Z-target, the sign Obj_Kokiri_Signboard_A_01"));
    CHECK(Has(said, "taken by her facing (nothing she faces was in her picture)"));
    // With her camera behind her the same press says nothing of her facing.
    Pilot behind(Switches::Parse("", "", ""));
    said.clear();
    s.serial = 1;
    for (int i = 0; i < 10; ++i, now += 16) {
        Input puppets = Frame({owner});
        Input fairies = Frame({Shoulder(owner)});
        for (std::string& l : behind.Fly(puppets, fairies, kLocal, [&](int) { return s; }, now, [&](int) {
                 Sense sense;
                 sense.view = Behind(at, 20.0);
                 return sense;
             })) {
            said.push_back(std::move(l));
        }
        ++s.serial;
    }
    CHECK(Has(said, "flies to her Z-target, the sign Obj_Kokiri_Signboard_A_01"));
    CHECK_FALSE(Has(said, "taken by her facing"));
}

TEST_CASE("local fairy Z-target: aims from the center of player 2's screen rather than Saria's body facing") {
    const Vec3 at{0, 0, 0};
    // Camera sits behind Saria (+z) looking straight down -z; screen center is along (0, y, -z).
    View cam;
    cam.eye = {0, 1.8, 3.0};
    cam.target = {0, 1.0, -5.0};
    cam.aspect = 960.0 / 1080.0;
    cam.fov_deg = 45.0;
    const InView in_view = [cam](const Vec3& p) { return cam.Sees(p, -0.1); };

    // 1. Target at screen center (8 m away) beats a closer off-center target (3.5 m away to the right),
    // even when Saria's body is turned right toward the off-center target.
    const Vec3 body_right{1, 0, 0};
    const std::vector<Candidate> two{Thing(10, {1.4f, 0, -3.2f}, "Enemy_OffCenterNear"),
                                     Thing(20, {0.0f, 0, -8.0f}, "Enemy_ScreenCenter")};
    bool by_facing = true;
    const Candidate* picked = Best(two, at, body_right, {}, in_view, &by_facing, &cam);
    REQUIRE(picked != nullptr);
    CHECK(picked->id == 20);
    CHECK_FALSE(by_facing);

    // 2. Target in screen center is still picked even when Saria's body faces completely away (+z, 180 deg off).
    const Vec3 body_away{0, 0, 1};
    const std::vector<Candidate> one_center{Thing(20, {0.0f, 0, -7.0f}, "Enemy_ScreenCenter")};
    const Candidate* picked_away = Best(one_center, at, body_away, {}, in_view, &by_facing, &cam);
    REQUIRE(picked_away != nullptr);
    CHECK(picked_away->id == 20);
    CHECK_FALSE(by_facing);

    // 3. Target sitting behind Saria near the camera lens does not steal lock-on from a centered target ahead of Saria.
    const std::vector<Candidate> sandwich{Thing(30, {0.0f, 0, 1.5f}, "Npc_BehindBack"),
                                          Thing(40, {0.0f, 0, -6.0f}, "Enemy_AheadCenter")};
    const Candidate* picked_ahead = Best(sandwich, at, body_away, {}, in_view, &by_facing, &cam);
    REQUIRE(picked_ahead != nullptr);
    CHECK(picked_ahead->id == 40);

    // 4. Lock snapshots press_view on ZL rising edge so a camera recentre starting before the next actor scan arrives
    // still picks the target that was at screen center when P2 pressed ZL.
    Lock lock;
    Scan scan;
    scan.z = false;
    scan.serial = 1;
    scan.seen = two;
    CHECK_FALSE(lock.Step(scan, at, body_right, in_view, &cam).has_value());
    // Press frame (before calc thread's next scan arrives, so serial is still 1): camera aims straight at id 20.
    scan.z = true;
    scan.presses = 1;
    CHECK_FALSE(lock.Step(scan, at, body_right, in_view, &cam).has_value());
    // Next frame (scan.serial advances): camera has already swung right toward Enemy_OffCenterNear (id 10).
    View swung;
    swung.eye = {-2.5, 1.8, 0.5};
    swung.target = {3.0, 1.0, -3.2};
    swung.aspect = cam.aspect;
    swung.fov_deg = cam.fov_deg;
    const InView swung_in_view = [swung](const Vec3& p) { return swung.Sees(p, -0.1); };
    ++scan.serial;
    const auto locked = lock.Step(scan, at, body_right, swung_in_view, &swung);
    REQUIRE(locked.has_value());
    CHECK(locked->id == 20);
    CHECK_FALSE(lock.by_facing());
}
