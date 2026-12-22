// Tests for what a local Saria's own Z-target does besides her fairy's flight (lichii/hook/coop_local_fairy_aim.h):
// the Z guard (her Player does not see ZL, player 1's controller is never written), her camera framing her target
// (coop_local_cam2.h), and the marker in her part of the picture only.
#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "coop_local_cam2.h"
#include "coop_local_fairy_aim.h"

namespace {

using namespace CoopLocalFairyAim;

// A little guest memory of 32-bit words.
struct Memory {
    std::map<std::uint64_t, std::uint32_t> words;
    std::vector<std::uint64_t> written;
    bool fail_writes = false;
    auto Read() {
        return [this](std::uint64_t at, void* out, std::size_t size) {
            if (size == 8) {   // (a pointer: two words)
                std::uint64_t v = 0;
                const auto lo = words.find(at), hi = words.find(at + 4);
                if (lo == words.end()) return false;
                v = lo->second | (static_cast<std::uint64_t>(hi != words.end() ? hi->second : 0) << 32);
                std::memcpy(out, &v, 8);
                return true;
            }
            const auto it = words.find(at);
            if (it == words.end() || size != 4) return false;
            std::memcpy(out, &it->second, 4);
            return true;
        };
    }
    auto Write() {
        return [this](std::uint64_t at, const void* in, std::size_t size) {
            if (fail_writes || size != 4) return false;
            std::memcpy(&words[at], in, 4);
            written.push_back(at);
            return true;
        };
    }
};

constexpr std::uint64_t kFirst = 0x1000, kHers = 0x2000;
constexpr std::uint32_t kA = 1u << 0, kZl = 1u << 2, kZr = 1u << 5, kL = 1u << 13;

// Both controllers with A, ZL, ZR and L held, ZL and A just pressed.
Memory Pads() {
    Memory m;
    for (const std::uint64_t c : {kFirst, kHers}) {
        m.words[c + 0x8] = kA | kZl | kZr | kL;
        m.words[c + 0xc] = kA | kZl;
        m.words[c + 0x10] = 0;
        m.words[c + 0x114] = kA | kZl | kZr;
    }
    return m;
}

}  // namespace

TEST_CASE("local fairy aim, the switches: all three only with the fairy and her Z-target on, each with its own off") {
    const Switches on = Switches::Parse(true, true, "", "", "", "");
    CHECK_FALSE(on.guard);   // default OFF so P2's ZL raises Shield / CrouchGuard / backflip / sidehop!
    CHECK(Switches::Parse(true, true, "1", "", "", "").guard);
    CHECK(on.camera);
    CHECK(on.mark);
    CHECK(on.fov_deg == doctest::Approx(45.0f));
    CHECK_FALSE(Switches::Parse(false, true, "", "", "", "").Any());   // LICHII_COOP_LOCAL_FAIRY unset: nothing
    CHECK_FALSE(Switches::Parse(true, false, "1", "1", "1", "").Any());   // her Z-target off: nothing
    const Switches no_guard = Switches::Parse(true, true, "0", "", "", "");
    CHECK_FALSE(no_guard.guard);
    CHECK(no_guard.camera);
    CHECK(no_guard.mark);
    CHECK_FALSE(Switches::Parse(true, true, "", "0", "", "").camera);
    CHECK_FALSE(Switches::Parse(true, true, "", "", "0", "").mark);
    CHECK(Switches::Parse(true, true, "", "", "", "50").fov_deg == doctest::Approx(50.0f));
    CHECK(Switches::Parse(true, true, "", "", "", "5").fov_deg == doctest::Approx(45.0f));     // (out of range: kept)
    CHECK(Switches::Parse(true, true, "", "", "", "wide").fov_deg == doctest::Approx(45.0f));
}

TEST_CASE("local fairy aim, the board: a flown fairy and her target are each player's own and go stale") {
    Board board;
    CHECK_FALSE(board.Piloted(1, 1000));
    board.Flown(1, Aim{0x7001, {1, 2, 3}, 1.4f}, 1000);
    CHECK(board.Piloted(1, 1000));
    CHECK(board.Piloted(1, 1400));
    CHECK_FALSE(board.Piloted(2, 1000));           // player 3 has no fairy flown
    CHECK_FALSE(board.Target(2, 1000).has_value());
    REQUIRE(board.Target(1, 1100).has_value());
    CHECK(board.Target(1, 1100)->id == 0x7001);
    CHECK_FALSE(board.Piloted(1, 1000 + Board::kFreshMs + 1));   // the present thread stopped: no guard, no target
    CHECK_FALSE(board.Target(1, 1000 + Board::kFreshMs + 1).has_value());
    board.Flown(1, std::nullopt, 2000);            // flown with Z up
    CHECK(board.Piloted(1, 2000));
    CHECK_FALSE(board.Target(1, 2000).has_value());
    board.Flown(1, Aim{0x7002, {}, 1.0f}, 2016);
    board.Parked(1);                               // a cutscene, a talk, a pause
    CHECK_FALSE(board.Piloted(1, 2016));
    CHECK_FALSE(board.Target(1, 2016).has_value());
    CHECK_FALSE(board.Piloted(0, 2016));           // player 1 has no place on it
    CHECK_FALSE(board.Piloted(4, 2016));
    board.Flown(0, Aim{}, 2016);
    board.Flown(4, Aim{}, 2016);
    CHECK_FALSE(board.Piloted(0, 2016));
    // Her camera.
    CHECK_FALSE(board.LookOf(1, 3000).has_value());
    board.SetLook(1, {0, 2, 5}, {0, 1, 0}, 3000);
    REQUIRE(board.LookOf(1, 3100).has_value());
    CHECK(board.LookOf(1, 3100)->eye[2] == doctest::Approx(5.0));
    CHECK_FALSE(board.LookOf(1, 3000 + Board::kFreshMs + 1).has_value());
    CHECK_FALSE(board.LookOf(2, 3000).has_value());
}

TEST_CASE("local fairy aim, the Z guard: her Player's read does not see ZL, and her controller is as it was after it") {
    Memory m = Pads();
    const Memory before = m;
    Guard guard;
    guard.OnLinkRead(0, 1, kHers, kFirst, true, m.Read(), m.Write());
    // What her Player reads now: ZL out of the three words it takes, every other button as held.
    CHECK(m.words[kHers + 0x8] == (kA | kZr | kL));
    CHECK(m.words[kHers + 0xc] == kA);
    CHECK(m.words[kHers + 0x114] == (kA | kZr));
    CHECK(m.words[kHers + 0x10] == 0);
    CHECK(guard.Stripped() == 1);
    CHECK(guard.SayFirst());
    CHECK_FALSE(guard.SayFirst());   // (one log line)
    // The stick read of the same function: all back, bit for bit.
    guard.OnLinkRead(1, 1, kHers, kFirst, true, m.Read(), m.Write());
    CHECK(m.words == before.words);
    CHECK(guard.GivenBack() == 1);
    CHECK(guard.Dropped() == 0);
    CHECK_FALSE(guard.SayDropped());
    // Player 1's controller was never written.
    for (const std::uint64_t at : m.written) CHECK(at >= kHers);
}

TEST_CASE("local fairy aim, the Z guard: never player 1's controller, never while her fairy is not flown") {
    Guard guard;
    {
        Memory m = Pads();   // her read follows player 1's pad (no controller of her own): the game's controller
        guard.OnLinkRead(0, 1, kFirst, kFirst, true, m.Read(), m.Write());
        guard.OnLinkRead(1, 1, kFirst, kFirst, true, m.Read(), m.Write());
        CHECK(m.written.empty());
    }
    {
        Memory m = Pads();   // parked, or no fairy (a player 2 who plays Link): her Player sees ZL as before
        guard.OnLinkRead(0, 1, kHers, kFirst, false, m.Read(), m.Write());
        guard.OnLinkRead(1, 1, kHers, kFirst, false, m.Read(), m.Write());
        CHECK(m.written.empty());
    }
    {
        Memory m = Pads();   // not a local extra player, not a Link site
        guard.OnLinkRead(0, 0, kHers, kFirst, true, m.Read(), m.Write());
        guard.OnLinkRead(0, 4, kHers, kFirst, true, m.Read(), m.Write());
        guard.OnLinkRead(2, 1, kHers, kFirst, true, m.Read(), m.Write());
        guard.OnLinkRead(0, 1, 0, kFirst, true, m.Read(), m.Write());
        CHECK(m.written.empty());
    }
    {
        Memory m = Pads();   // ZL up: nothing to take, nothing written
        for (const std::uint64_t w : {0x8, 0xc, 0x114}) m.words[kHers + w] &= ~kZl;
        guard.OnLinkRead(0, 1, kHers, kFirst, true, m.Read(), m.Write());
        guard.OnLinkRead(1, 1, kHers, kFirst, true, m.Read(), m.Write());
        CHECK(m.written.empty());
    }
    CHECK(guard.Stripped() == 0);
}

TEST_CASE("local fairy aim, the Z guard: a strip with no stick read after it is dropped, never given back late") {
    Memory m = Pads();
    Guard guard;
    guard.OnLinkRead(0, 1, kHers, kFirst, true, m.Read(), m.Write());
    // The next frame: the game filled her controller anew (ZL let go meanwhile), and her read comes again.
    m.words[kHers + 0x8] = kA;
    m.words[kHers + 0xc] = 0;
    m.words[kHers + 0x114] = kA;
    guard.OnLinkRead(0, 1, kHers, kFirst, true, m.Read(), m.Write());
    CHECK(guard.Dropped() == 1);
    CHECK(guard.SayDropped());
    CHECK_FALSE(guard.SayDropped());   // (one log line)
    guard.OnLinkRead(1, 1, kHers, kFirst, true, m.Read(), m.Write());
    CHECK(m.words[kHers + 0x8] == kA);      // no stale ZL put back
    CHECK(m.words[kHers + 0x114] == kA);
    // Two local players: each one's own controller and state.
    Memory two = Pads();
    two.words[0x3000 + 0x8] = kZl | kL;
    two.words[0x3000 + 0xc] = 0;
    two.words[0x3000 + 0x114] = 0;
    guard.OnLinkRead(0, 1, kHers, kFirst, true, two.Read(), two.Write());
    guard.OnLinkRead(0, 2, 0x3000, kFirst, true, two.Read(), two.Write());
    CHECK(two.words[0x3000 + 0x8] == kL);
    guard.OnLinkRead(1, 2, 0x3000, kFirst, true, two.Read(), two.Write());
    CHECK(two.words[0x3000 + 0x8] == (kZl | kL));
    CHECK(two.words[kHers + 0x8] == (kA | kZr | kL));   // (hers still out until her own stick read)
    guard.OnLinkRead(1, 1, kHers, kFirst, true, two.Read(), two.Write());
    CHECK(two.words[kHers + 0x8] == (kA | kZl | kZr | kL));
    // A write that fails takes nothing and leaves nothing to give back.
    Memory ro = Pads();
    ro.fail_writes = true;
    Guard other;
    other.OnLinkRead(0, 1, kHers, kFirst, true, ro.Read(), ro.Write());
    CHECK(other.Stripped() == 0);
    CHECK(ro.words[kHers + 0x8] == (kA | kZl | kZr | kL));
}

TEST_CASE("local fairy aim, the Z guard: the mask for the AI nodes' copies, and no work at all with the switch off") {
    CHECK(Keep(false) == 0xffffffffu);
    CHECK(Keep(true) == 0xfffffffbu);
    CHECK(((kA | kZl | kZr | kL) & Keep(true)) == (kA | kZr | kL));
    // In a test run LICHII_COOP_LOCAL_FAIRY is unset: the glue's call reads nothing and writes nothing.
    if (!TheSwitches().guard) {
        Memory m = Pads();
        int reads = 0, logs = 0;
        struct {
            int Of(std::uint64_t) const { return 1; }
        } players;
        GuardLink(
            0, 0x5000, kHers, kFirst, players,
            [&](std::uint64_t, void*, std::size_t) { return ++reads, false; }, m.Write(),
            [&](const std::string&) { ++logs; });
        CHECK(reads == 0);
        CHECK(logs == 0);
        CHECK(m.written.empty());
        CHECK_FALSE(GuardLive(1));
        CHECK_FALSE(CameraLock(1).has_value());
        CHECK_FALSE(MarkNow(1, Box{960, 0, 960, 1080}).has_value());
    }
}

TEST_CASE("local fairy aim, her camera: with a target it swings behind her, facing the target, and without one as before") {
    using CoopLocalCam2::Driver;
    using CoopLocalCam2::In;
    const auto run = [](bool lock, CoopLocalCam2::Vec3 target) {
        Driver driver;
        In in;
        in.feet = CoopLocalCam2::Vec3{0, 0, 0};
        in.game_yaw = 0.0;
        in.dt = 1.0 / 30.0;
        CoopLocalCam2::Out out;
        for (int i = 0; i < 60; ++i) {
            if (lock && i >= 5) in.lock = target;
            out = driver.Step(in);
        }
        return out;
    };
    const CoopLocalCam2::Out free = run(false, {});
    REQUIRE(free.look.has_value());
    // (the camera starts behind her as the game's camera looks, yaw 0: the eye at +z)
    CHECK(free.look->eye[2] > 1.0);
    CHECK(std::fabs(free.look->eye[0]) < 0.01);
    // Her target stands at +x: the eye goes to -x of her, so she and her target are both before it.
    const CoopLocalCam2::Out side = run(true, {8, 0, 0});
    REQUIRE(side.look.has_value());
    CHECK(side.look->eye[0] < -1.0);
    CHECK(std::fabs(side.look->eye[2]) < 0.2);
    // Her walking stick is turned to this camera (not to where it was): forward walks at her target.
    CHECK(side.turn == doctest::Approx(CoopLocalSplit::TurnFor(CoopLocalSplit::YawOf(side.look->eye, side.look->target), 0.0)).epsilon(0.05));
    CHECK(std::fabs(side.turn) > 1.0f);
    // A target on top of her does not spin the camera.
    const CoopLocalCam2::Out near = run(true, {0.2, 0, 0.1});
    REQUIRE(near.look.has_value());
    CHECK(near.look->eye[2] > 1.0);
    // Let go: the camera stays where it is (no snap back).
    Driver driver;
    In in;
    in.feet = CoopLocalCam2::Vec3{0, 0, 0};
    in.dt = 1.0 / 30.0;
    in.lock = CoopLocalCam2::Vec3{8, 0, 0};
    CoopLocalCam2::Out out;
    for (int i = 0; i < 60; ++i) out = driver.Step(in);
    in.lock.reset();
    const double x = out.look->eye[0];
    for (int i = 0; i < 30; ++i) out = driver.Step(in);
    CHECK(out.look->eye[0] == doctest::Approx(x).epsilon(0.02));
}

TEST_CASE("local fairy aim, the projection: the look-at point is the middle, right is right, up is up, behind is none") {
    const Look look{{0, 1, 5}, {0, 1, 0}};   // from +z, level, looking down -z
    const double fov = 45.0 * 3.14159265358979323846 / 180.0;
    auto p = Project(look, {0, 1, 0}, 1.0, fov);
    REQUIRE(p.has_value());
    CHECK((*p)[0] == doctest::Approx(0.5));
    CHECK((*p)[1] == doctest::Approx(0.5));
    p = Project(look, {1, 1, 0}, 1.0, fov);
    REQUIRE(p.has_value());
    CHECK((*p)[0] > 0.5);
    CHECK((*p)[1] == doctest::Approx(0.5));
    // 5 away, tan(22.5 degrees) = 0.4142: the view's top edge is 2.071 over the middle.
    p = Project(look, {0, 1 + 2.0711, 0}, 1.0, fov);
    REQUIRE(p.has_value());
    CHECK((*p)[1] == doctest::Approx(0.0).epsilon(0.001));
    // A narrower part (side by side, 8:9) shows less to the sides: the same point lands farther out.
    const double wide = (*Project(look, {1, 1, 0}, 16.0 / 9.0, fov))[0], half = (*Project(look, {1, 1, 0}, 8.0 / 9.0, fov))[0];
    CHECK(half > wide);
    CHECK_FALSE(Project(look, {0, 1, 9}, 1.0, fov).has_value());                    // behind the eye
    CHECK_FALSE(Project(Look{{0, 1, 5}, {0, 1, 5}}, {0, 1, 0}, 1.0, fov).has_value());   // no direction
}

TEST_CASE("local fairy aim, the marker: over her target, wholly in her part of the picture or not at all") {
    const Box hers{960, 0, 960, 1080};   // the right half of a 1920 x 1080 picture
    const Look look{{0, 2, 6}, {0, 1, 0}};
    const Aim aim{0x7001, {0, 0, -2}, 1.4f};   // straight ahead of her camera
    const auto mark = PlaceMark(look, aim, hers, 45.0f, 0);
    REQUIRE(mark.has_value());
    CHECK((mark->x0 + mark->x1) * 0.5f == doctest::Approx(1440.0f).epsilon(0.01));   // the middle of HER half
    CHECK(mark->x0 >= hers.x);
    CHECK(mark->x1 <= hers.x + hers.w);
    CHECK(mark->x1 - mark->x0 == doctest::Approx(mark->y1 - mark->y0));               // a square picture
    CHECK(mark->x1 - mark->x0 >= 1080.0f / 30.0f);
    CHECK(mark->x1 - mark->x0 <= 1080.0f / 9.0f);
    CHECK(mark->tint == kMarkTint);
    // Higher over a taller thing: the mark is higher in the picture.
    const auto tall = PlaceMark(look, Aim{0x7001, {0, 0, -2}, 2.4f}, hers, 45.0f, 0);
    REQUIRE(tall.has_value());
    CHECK(tall->y0 < mark->y0);
    // Nearer: bigger.
    const auto close = PlaceMark(look, Aim{0x7001, {0, 0, 3}, 1.4f}, hers, 45.0f, 0);
    REQUIRE(close.has_value());
    CHECK(close->x1 - close->x0 > mark->x1 - mark->x0);
    // Far to the side, behind her camera, or no view: none. It is never drawn over player 1's half.
    CHECK_FALSE(PlaceMark(look, Aim{1, {-30, 0, -2}, 1.4f}, hers, 45.0f, 0).has_value());
    CHECK_FALSE(PlaceMark(look, Aim{1, {0, 0, 20}, 1.4f}, hers, 45.0f, 0).has_value());
    CHECK_FALSE(PlaceMark(look, aim, Box{}, 45.0f, 0).has_value());
    for (int i = -40; i <= 40; ++i) {
        const auto m = PlaceMark(look, Aim{1, {static_cast<float>(i) * 0.25f, 0, -2}, 1.4f}, hers, 45.0f,
                                 static_cast<std::uint64_t>(i + 40) * 37);
        if (m) {
            CHECK(m->x0 >= hers.x);
            CHECK(m->x1 <= hers.x + hers.w);
            CHECK(m->y0 >= hers.y);
            CHECK(m->y1 <= hers.y + hers.h);
        }
    }
    // The mark's height by what it is: over where her fairy circles.
    using CoopLocalFairyFlight::Kind;
    CHECK(MarkHeight(Kind::person) > MarkHeight(Kind::sign));
    CHECK(MarkHeight(Kind::sign) > MarkHeight(Kind::enemy));
    CoopLocalFairyFlight::Candidate c;
    c.id = 9;
    c.at = {1, 2, 3};
    c.kind = Kind::sign;
    CHECK(AimOf(c).id == 9);
    CHECK(AimOf(c).height == doctest::Approx(1.6f));
}
