// Tests for player 2's hookshot aiming with her own camera (lichii/hook/coop_local_hook_aim.h, stream rc2r1-hookshot,
// ledger B110): the switches, the game's handles and camera slot read from a fake memory, the slot-0 check against
// player 1's view, the swap window and its restore, and the hook tip probe's verdicts. Credit: ChaoticSPARTAN1.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_hook_aim.h"

namespace {

using namespace CoopLocalHookAim;
namespace ad = CoopLocalHookAim::addr;

Switches Env(const std::map<std::string, std::string>& env) {
    return Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

// A byte-addressed fake of the game's memory: a read of any byte never written fails, as an unmapped page would.
struct Fake {
    std::map<std::uint64_t, std::uint8_t> mem;
    int reads = 0, writes = 0;
    void Put(std::uint64_t a, const void* p, std::size_t n) {
        const auto* b = static_cast<const std::uint8_t*>(p);
        for (std::size_t i = 0; i < n; ++i) mem[a + i] = b[i];
    }
    template <typename T>
    void Set(std::uint64_t a, T v) {
        Put(a, &v, sizeof v);
    }
    template <typename T>
    T Get(std::uint64_t a) const {
        T v{};
        auto* b = reinterpret_cast<std::uint8_t*>(&v);
        for (std::size_t i = 0; i < sizeof v; ++i) b[i] = mem.at(a + i);
        return v;
    }
    ReadFn Reader() {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            ++reads;
            auto* b = static_cast<std::uint8_t*>(out);
            for (std::size_t i = 0; i < n; ++i) {
                const auto it = mem.find(a + i);
                if (it == mem.end()) return false;
                b[i] = it->second;
            }
            return true;
        };
    }
    WriteFn Writer() {
        return [this](std::uint64_t a, const void* in, std::size_t n) {
            ++writes;
            Put(a, in, n);
            return true;
        };
    }
};

constexpr std::uint64_t kMain = 0x80020000;
constexpr std::uint64_t kCell = 0x1000, kManager = 0x2000;
constexpr std::uint64_t kCamHolder = 0x3000, kCamActor = 0x4000, kCamParts = 0x5000, kCamPart = 0x6000;
constexpr std::uint64_t kP1 = 0x10000, kP2 = 0x20000;          // the Players
constexpr std::uint64_t kP1Holder = 0x11000, kP2Holder = 0x21000;
constexpr std::uint64_t kC1 = 0x12000, kC2 = 0x22000;          // their hookshot components
constexpr std::uint64_t kPiece1 = 0x13000, kPiece2 = 0x23000;

// A handle {holder at at+hoff, id at at+ioff} to `actor` through `holder`.
void Handle(Fake& f, std::uint64_t holder_at, std::uint64_t id_at, std::uint64_t holder, std::uint64_t actor, std::uint32_t id) {
    f.Set<std::uint64_t>(holder_at, holder);
    f.Set<std::uint32_t>(id_at, id);
    f.Set<std::uint32_t>(holder + ad::kHolderId, id);
    f.Set<std::uint64_t>(holder + ad::kHolderActor, actor);
    f.Set<std::uint32_t>(actor + ad::kActorState, 4);
}

// The game as the aim compute sees it: slot 0 = player 1's camera (eye behind Link looking +z), two Players each with a
// hookshot component.
Fake Game(V3 eye = {0, 2, -4}, V3 look = {0, 1, 0}) {
    Fake f;
    f.Set<std::uint64_t>(kMain + ad::kSlotManagerCell, kCell);
    f.Set<std::uint64_t>(kCell, kManager);
    Handle(f, kManager + ad::kSlotTable + ad::kSlotHolder, kManager + ad::kSlotTable + ad::kSlotId, kCamHolder, kCamActor, 7);
    f.Set<std::uint64_t>(kCamActor + ad::kActorParts, kCamParts);
    f.Set<std::uint64_t>(kCamParts + ad::kPartsAimCamera, kCamPart);
    f.Put(kCamPart + ad::kCamEye, eye.data(), sizeof eye);
    f.Put(kCamPart + ad::kCamLook, look.data(), sizeof look);
    Handle(f, kC1 + ad::kAimOwnerHolder, kC1 + ad::kAimOwnerId, kP1Holder, kP1, 11);
    Handle(f, kC2 + ad::kAimOwnerHolder, kC2 + ad::kAimOwnerId, kP2Holder, kP2, 12);
    f.Set<std::uint64_t>(kC1 + ad::kAimPiece, kPiece1);
    f.Set<std::uint64_t>(kC2 + ad::kAimPiece, kPiece2);
    return f;
}

Look L(V3 eye, V3 target) {
    Look l;
    l.eye = eye, l.target = target, l.valid = true;
    return l;
}

V3 Eye(const Fake& f) {
    return {f.Get<float>(kCamPart + ad::kCamEye), f.Get<float>(kCamPart + ad::kCamEye + 4), f.Get<float>(kCamPart + ad::kCamEye + 8)};
}
V3 LookAt(const Fake& f) {
    return {f.Get<float>(kCamPart + ad::kCamLook), f.Get<float>(kCamPart + ad::kCamLook + 4), f.Get<float>(kCamPart + ad::kCamLook + 8)};
}

// Player 1's view as the view thread saw it: the slot's own pair. Her camera: 5 m to the right, looking +x (90 degrees
// off his), as in rc2.1r1c's Hyrule Field take where her sight line went far off her reticle.
const Look kP1View = L({0, 2, -4}, {0, 1, 0});
const Look kHer = L({5, 2, 0}, {9, 1.5f, 0});

}  // namespace

TEST_CASE("hook aim switches: default on with the probe, probe, off, match degrees") {
    const Switches d = Env({});
    CHECK(d.mode == Switches::Mode::on);
    CHECK(d.Reads());
    CHECK(d.Writes());
    CHECK(d.probe_lines);
    CHECK(d.match_deg == doctest::Approx(12.0f));
    const Switches p = Env({{"LICHII_COOP_LOCAL_HOOK_AIM", "probe"}});
    CHECK(p.Reads());
    CHECK_FALSE(p.Writes());
    CHECK(p.probe_lines);
    for (const char* v : {"0", "off"}) {
        const Switches o = Env({{"LICHII_COOP_LOCAL_HOOK_AIM", v}});
        CHECK_FALSE(o.Reads());
        CHECK_FALSE(o.Writes());
        CHECK_FALSE(o.probe_lines);   // (off is RC2.1 exactly: not even the probe)
    }
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HOOK_AIM_PROBE", "0"}}).probe_lines);
    CHECK(Env({{"LICHII_COOP_LOCAL_HOOK_AIM_PROBE", "0"}}).Writes());
    CHECK(Env({{"LICHII_COOP_LOCAL_HOOK_AIM_MATCH", "100"}}).match_deg == doctest::Approx(45.0f));
    CHECK(Env({{"LICHII_COOP_LOCAL_HOOK_AIM_MATCH", "1"}}).match_deg == doctest::Approx(2.0f));
    CHECK(Env({{"LICHII_COOP_LOCAL_HOOK_AIM_MATCH", "x"}}).match_deg == doctest::Approx(12.0f));
}

TEST_CASE("hook aim: the game's handle is live only with its id and a living actor") {
    Fake f = Game();
    const ReadFn r = f.Reader();
    CHECK(HandleActor(r, kC2 + ad::kAimOwnerHolder, kC2 + ad::kAimOwnerId) == kP2);
    f.Set<std::uint32_t>(kP2Holder + ad::kHolderId, 99);   // (the holder was reused)
    CHECK(HandleActor(r, kC2 + ad::kAimOwnerHolder, kC2 + ad::kAimOwnerId) == 0);
    f.Set<std::uint32_t>(kP2Holder + ad::kHolderId, 12);
    for (std::uint32_t dead : {7u, 9u, 11u}) {
        f.Set<std::uint32_t>(kP2 + ad::kActorState, dead);
        CHECK(HandleActor(r, kC2 + ad::kAimOwnerHolder, kC2 + ad::kAimOwnerId) == 0);
    }
    f.Set<std::uint32_t>(kP2 + ad::kActorState, 4);
    f.Set<std::uint32_t>(kC2 + ad::kAimOwnerId, 0xffffffffu);
    CHECK(HandleActor(r, kC2 + ad::kAimOwnerHolder, kC2 + ad::kAimOwnerId) == 0);
}

TEST_CASE("hook aim: slot 0's camera and the aim component's owner are read as the game reads them") {
    Fake f = Game();
    const ReadFn r = f.Reader();
    const SlotCam c = ReadSlotCam(r, kMain);
    REQUIRE(c.ok);
    CHECK(c.actor == kCamActor);
    CHECK(c.part == kCamPart);
    CHECK(c.eye[2] == doctest::Approx(-4.0f));
    REQUIRE(c.Forward());
    CHECK((*c.Forward())[2] > 0.9f);
    const AimOwner o = ReadAimOwner(r, kC2);
    CHECK(o.piece == kPiece2);
    CHECK(o.player == kP2);
    CHECK_FALSE(ReadSlotCam(r, 0).ok);
    CHECK_FALSE(ReadSlotCam(r, kMain + 8).ok);   // (no manager cell there)
    Fake same = Game({1, 1, 1}, {1, 1, 1});       // (look-at on the eye: no direction)
    CHECK_FALSE(ReadSlotCam(same.Reader(), kMain).ok);
}

TEST_CASE("hook aim: slot 0 must match player 1's view before anything is written") {
    Fake f = Game();
    const SlotCam c = ReadSlotCam(f.Reader(), kMain);
    CHECK(SlotMatchesView(c, kP1View, 12.0f).yes);
    const Match turned = SlotMatchesView(c, L({0, 2, -4}, {4, 1, 0}), 12.0f);   // (45 degrees off)
    CHECK_FALSE(turned.yes);
    CHECK(turned.dir_deg > 30.0f);
    CHECK_FALSE(SlotMatchesView(c, L({0, 2, -14}, {0, 1, -10}), 12.0f).yes);   // (same direction, eye 10 m away)
    CHECK_FALSE(SlotMatchesView(c, Look{}, 12.0f).yes);                         // (no view seen yet)
}

namespace {

// A rig: the fake game, the shared gate / guard (qualify 0 = armed at once unless said), one thread's caller.
constexpr std::uint64_t kNow = 100000;
Seats Her(Look her = kHer, std::uint64_t at = kNow) {
    Seats s{};
    her.at_ms = at;
    s[0] = {kP2, her};
    return s;
}
struct Rig {
    Fake f = Game();
    Shared sh;
    Caller c;
    Counters n;
    explicit Rig(int qualify = 0) : sh(qualify) {}
    Event P0(const Switches& sw, std::uint64_t comp, const Seats& seats, const Look& view = kP1View, std::uint64_t now = kNow) {
        return c.Phase0(sw, f.Reader(), f.Writer(), kMain, comp, seats, view, now, sh, n, 0);
    }
    Event P1() { return c.Phase1(f.Reader(), f.Writer(), sh, n); }
};

}  // namespace

TEST_CASE("hook aim window: B110, her aim compute sees her camera, then player 1's comes back") {
    Rig g;
    const ReadFn r = g.f.Reader();
    // (today, RC2.3: the game's ray for her goes along slot 0 = player 1's camera, 90 degrees off her reticle)
    CHECK(AngleDeg(ReadSlotCam(r, kMain).Forward(), kHer.Forward()) > 80.0f);
    CHECK(g.P0(Env({}), kC2, Her()).act == Act::swapped);
    CHECK(g.c.Win().Open());
    CHECK(g.sh.gate.State() == -1);   // (her window holds the gate alone)
    // (inside the call: the ray's direction is hers)
    CHECK(AngleDeg(ReadSlotCam(r, kMain).Forward(), kHer.Forward()) < 0.1f);   // (float acos near 1)
    CHECK(Eye(g.f)[0] == doctest::Approx(5.0f));
    CHECK(g.P1().closed == Closed::restored);
    CHECK_FALSE(g.c.Win().Open());
    CHECK(g.sh.gate.State() == 0);
    CHECK(Eye(g.f)[2] == doctest::Approx(-4.0f));
    CHECK(LookAt(g.f)[1] == doctest::Approx(1.0f));
    CHECK(g.n.swapped == 1);
    CHECK(g.n.restored == 1);
    CHECK(g.n.restore_skipped == 0);
}

TEST_CASE("hook aim window: player 1's own aim compute is never touched") {
    Rig g;
    const int before = g.f.writes;
    CHECK(g.P0(Env({}), kC1, Her()).act == Act::not_hers);
    CHECK(g.sh.gate.State() == 1);   // (counted in: her window cannot open while it runs)
    g.P1();
    CHECK(g.sh.gate.State() == 0);
    CHECK(g.f.writes == before);
    CHECK(g.n.swapped == 0);
    CHECK(Eye(g.f)[2] == doctest::Approx(-4.0f));
}

TEST_CASE("hook aim window: nothing is written without her camera, with slot 0 not his view, or in probe mode") {
    {
        Rig g;
        CHECK(g.P0(Env({}), kC2, Her(Look{})).act == Act::no_look);
        CHECK(g.f.writes == 0);
    }
    {
        Rig g;
        CHECK(g.P0(Env({}), kC2, Her(), L({0, 2, -4}, {-4, 1, 0})).act == Act::not_p1_view);
        CHECK(g.f.writes == 0);
        CHECK(g.n.skipped == 1);
        CHECK(g.sh.gate.State() == 0);   // (no window: the gate is free again)
    }
    {
        Rig g;
        CHECK(g.P0(Env({{"LICHII_COOP_LOCAL_HOOK_AIM", "probe"}}), kC2, Her()).act == Act::probe_only);
        CHECK(g.P1().closed == Closed::watch_clean);
        CHECK(g.f.writes == 0);
    }
    {
        Rig g;
        g.f.reads = 0;
        CHECK(g.P0(Env({{"LICHII_COOP_LOCAL_HOOK_AIM", "0"}}), kC2, Her()).act == Act::none);
        CHECK(g.f.reads == 0);   // (off: not even a read)
        CHECK(g.f.writes == 0);
    }
    {
        Rig g;
        g.f.mem.erase(kCell);   // (the slot cannot be read)
        CHECK(g.P0(Env({}), kC2, Her()).act == Act::no_slot);
        CHECK(g.f.writes == 0);
    }
}

TEST_CASE("hook aim window: a pair the game wrote inside the call stays the game's, and the swap latches off") {
    Rig g;
    REQUIRE(g.P0(Env({}), kC2, Her()).act == Act::swapped);
    const V3 fresh{0.5f, 2.0f, -3.5f};
    const V3 fresh_look{0.5f, 1.0f, 0.5f};
    g.f.Put(kCamPart + ad::kCamEye, fresh.data(), sizeof fresh);   // (the camera's own update ran meanwhile)
    g.f.Put(kCamPart + ad::kCamLook, fresh_look.data(), sizeof fresh_look);
    const Event e = g.P1();
    CHECK(e.closed == Closed::restore_skipped);
    CHECK(e.latched_now);
    CHECK(g.n.restore_skipped == 1);
    CHECK(g.n.restored == 0);
    CHECK(Eye(g.f)[0] == doctest::Approx(0.5f));
    // (latched: the next aim compute of hers only watches; nothing is written again this session)
    const int before = g.f.writes;
    CHECK(g.P0(Env({}), kC2, Her()).act == Act::watching);
    g.P1();
    CHECK(g.f.writes == before);
}

TEST_CASE("hook aim window: a phase 1 that never came is put back at the next phase 0") {
    Rig g;
    REQUIRE(g.P0(Env({}), kC2, Her()).act == Act::swapped);
    // (next frame: player 1's aim compute first on this thread; the window still open is closed before anything else)
    CHECK(g.P0(Env({}), kC1, Her()).act == Act::not_hers);
    CHECK(Eye(g.f)[2] == doctest::Approx(-4.0f));
    CHECK(g.n.restored == 1);
    CHECK(g.sh.gate.State() == 1);   // (her hold released, his count in)
    g.P1();
    CHECK(g.sh.gate.State() == 0);
}

TEST_CASE("hook aim blocker 2: a stale seat whose actor equals the holder must not write") {
    Rig g;
    // (player 2 left 1 s ago; P1's new Link landed at her old Player address = the holder of this aim compute)
    const Seats stale = Her(kHer, kNow - 1000);
    CHECK(g.P0(Env({}), kC2, stale).act == Act::stale);
    CHECK(g.f.writes == 0);
    CHECK(g.sh.gate.State() == 0);
    CHECK(Eye(g.f)[2] == doctest::Approx(-4.0f));
    // (199 ms old is still this frame's; 201 ms is not)
    CHECK(g.P0(Env({}), kC2, Her(kHer, kNow - 199)).act == Act::swapped);
    g.P1();
    CHECK(g.P0(Env({}), kC2, Her(kHer, kNow - 201)).act == Act::stale);
    // (a time from the future (clock mismatch) is not fresh either)
    CHECK(g.P0(Env({}), kC2, Her(kHer, kNow + 5000)).act == Act::stale);
    // (a cleared seat: nobody's)
    CHECK(g.P0(Env({}), kC2, Seats{}).act == Act::not_hers);
    g.P1();
}

TEST_CASE("hook aim blocker 1: the swap only watches until it qualified, then arms") {
    Rig g(3);
    for (int i = 0; i < 3; ++i) {
        CHECK(g.P0(Env({}), kC2, Her()).act == Act::watching);
        const Event e = g.P1();
        CHECK(e.closed == Closed::watch_clean);
        CHECK(e.armed_now == (i == 2));
    }
    CHECK(g.f.writes == 0);
    CHECK(g.n.watch_clean == 3);
    CHECK(g.sh.guard.Armed());
    CHECK(g.P0(Env({}), kC2, Her()).act == Act::swapped);
    g.P1();
    CHECK(Eye(g.f)[2] == doctest::Approx(-4.0f));
}

TEST_CASE("hook aim blocker 1: a camera write during a watch window latches the swap off for good") {
    Rig g(2);
    CHECK(g.P0(Env({}), kC2, Her()).act == Act::watching);
    const V3 moved{0.2f, 2.0f, -4.0f};
    g.f.Put(kCamPart + ad::kCamEye, moved.data(), sizeof moved);   // (the PlayerCamera's calc ran in parallel)
    const Event e = g.P1();
    CHECK(e.closed == Closed::watch_written);
    CHECK(e.latched_now);
    for (int i = 0; i < 5; ++i) {
        CHECK(g.P0(Env({}), kC2, Her()).act == Act::watching);
        g.P1();
    }
    CHECK_FALSE(g.sh.guard.Armed());
    CHECK(g.f.writes == 0);   // (the module wrote nothing: the move above was the game's)
}

TEST_CASE("hook aim blocker 1: the gate, her window and another aim compute never overlap") {
    Shared sh(0);
    bool waited = false;
    REQUIRE(sh.gate.OpenHers(0));
    CHECK_FALSE(sh.gate.EnterOther(0, waited));   // (his aim compute meets her window)
    CHECK(waited);
    CHECK_FALSE(sh.gate.OpenHers(0));             // (one window at a time)
    sh.gate.CloseHers();
    CHECK(sh.gate.EnterOther(0, waited));
    CHECK_FALSE(waited);
    CHECK_FALSE(sh.gate.OpenHers(0));             // (his runs: her window waits)
    sh.gate.LeaveOther();
    sh.gate.LeaveOther();                          // (a stray leave never goes below 0)
    CHECK(sh.gate.State() == 0);
    // Two threads: his aim compute waits for her window to close; while it waits slot 0 holds her camera, and when it
    // runs slot 0 is his again (the order the game sees).
    std::atomic<int> hers_open{0}, his_saw_open{-1};
    REQUIRE(sh.gate.OpenHers(0));
    hers_open = 1;
    std::thread his([&] {
        bool w = false;
        if (sh.gate.EnterOther(2000000, w)) {
            his_saw_open = hers_open.load();
            sh.gate.LeaveOther();
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    hers_open = 0;
    sh.gate.CloseHers();
    his.join();
    CHECK(his_saw_open == 0);
}

TEST_CASE("hook aim blocker 1: an armed swap whose other aim compute times out is an overlap and latches off") {
    Rig g;
    REQUIRE(g.P0(Env({}), kC2, Her()).act == Act::swapped);   // (her window open on this thread)
    Caller his;   // (another game thread)
    const Event e = his.Phase0(Env({}), g.f.Reader(), g.f.Writer(), kMain, kC1, Her(), kP1View, kNow, g.sh, g.n, 0);
    CHECK(e.act == Act::not_hers);
    CHECK(e.waited);
    CHECK(e.overlap);
    CHECK(e.latched_now);
    CHECK(g.n.overlaps == 1);
    CHECK(his.Holds() == Caller::Role::none);   // (not counted in: no stray leave)
    g.P1();
    CHECK(g.sh.gate.State() == 0);
    CHECK(g.P0(Env({}), kC2, Her()).act == Act::watching);   // (latched)
    g.P1();
}

TEST_CASE("hook aim blocker 1: while not armed, his aim compute never waits") {
    Rig g(100);
    REQUIRE(g.P0(Env({}), kC2, Her()).act == Act::watching);
    Caller his;
    const Event e = his.Phase0(Env({}), g.f.Reader(), g.f.Writer(), kMain, kC1, Her(), kP1View, kNow, g.sh, g.n, 2000000);
    CHECK(e.waited);
    CHECK_FALSE(e.overlap);
    CHECK_FALSE(e.latched_now);
    CHECK(g.n.waits == 1);
    g.P1();
}

TEST_CASE("hook aim switches: qualify count") {
    CHECK(Env({}).qualify == kQualify);
    CHECK(Env({{"LICHII_COOP_LOCAL_HOOK_AIM_QUALIFY", "0"}}).qualify == 0);
    CHECK(Env({{"LICHII_COOP_LOCAL_HOOK_AIM_QUALIFY", "-5"}}).qualify == 0);
    CHECK(Env({{"LICHII_COOP_LOCAL_HOOK_AIM_QUALIFY", "x"}}).qualify == kQualify);
    CHECK(Env({{"LICHII_COOP_LOCAL_HOOK_AIM_QUALIFY", "999999"}}).qualify == 100000);
}

TEST_CASE("hook aim probe: whose camera a tip flew along, and its hide byte") {
    CHECK(Judge(3.0f, 70.0f) == Along::hers);
    CHECK(Judge(60.0f, 4.0f) == Along::p1);
    CHECK(Judge(40.0f, 50.0f) == Along::neither);
    CHECK(Judge(5.0f, 5.0f) == Along::hers);
    TipTracker t;
    Sample s;
    s.p1 = V3{0, 0, 0};
    s.p2 = V3{5, 0, 0};
    s.her_dir = V3{1, 0, 0};
    s.slot_dir = V3{0, 0, 1};
    TipSeen tip;
    tip.actor = 0x1234567, tip.name = "Shootable_Hook", tip.at = V3{5.3f, 1.2f, 0}, tip.mask = 0x00;
    s.tips = {tip};
    auto lines = t.Step(0, s);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("made") != std::string::npos);
    CHECK(lines[0].find("of P2") != std::string::npos);
    s.tips[0].at = V3{12.0f, 1.2f, 0.2f};   // (it flew along her camera, +x)
    CHECK(t.Step(100, s).empty());
    s.tips.clear();
    std::vector<std::string> all;
    for (std::uint64_t ms = 200; ms <= 600; ms += 100)
        for (const std::string& l : t.Step(ms, s)) all.push_back(l);
    REQUIRE(all.size() == 1);
    CHECK(all[0].find("ALONG HER AIM") != std::string::npos);
    CHECK(all[0].find("our bit off") != std::string::npos);

    TipTracker t2;   // (today's B110: along player 1's camera, +z; our bit on its model)
    tip.actor = 0x2222222, tip.at = V3{5.2f, 1.2f, 0.1f}, tip.mask = 0x80;
    s.tips = {tip};
    t2.Step(0, s);
    s.tips[0].at = V3{5.2f, 1.0f, 9.0f};
    t2.Step(100, s);
    s.tips.clear();
    all.clear();
    for (std::uint64_t ms = 200; ms <= 600; ms += 100)
        for (const std::string& l : t2.Step(ms, s)) all.push_back(l);
    REQUIRE(all.size() == 1);
    CHECK(all[0].find("ALONG PLAYER 1'S CAMERA") != std::string::npos);
    CHECK(all[0].find("ON: hidden by us") != std::string::npos);

    TipTracker t3;   // (it never left her)
    tip.actor = 0x3333333, tip.at = V3{5.2f, 1.2f, 0.1f}, tip.mask = std::nullopt;
    s.tips = {tip};
    t3.Step(0, s);
    s.tips.clear();
    all.clear();
    for (std::uint64_t ms = 100; ms <= 500; ms += 100)
        for (const std::string& l : t3.Step(ms, s)) all.push_back(l);
    REQUIRE(all.size() == 1);
    CHECK(all[0].find("went only") != std::string::npos);
    CHECK(all[0].find("not read") != std::string::npos);
    CHECK(IsTipName("Shootable_HookLong"));
    CHECK_FALSE(IsTipName("Weapon_Range_Hookshot"));
}
