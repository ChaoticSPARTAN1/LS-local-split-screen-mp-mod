// Tests for split screen's quick item swap per player (lichii/hook/coop_local_quickswap.h): who owns the carousel,
// what reaches controller 0, each player's own item pick, whose half the carousel and the item prompts are drawn in.
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_quickswap.h"

namespace {

using namespace CoopLocalQuickSwap;

constexpr std::uint64_t kA = 1ull << 0, kB = 1ull << 1, kX = 1ull << 2, kY = 1ull << 3, kStickL = 1ull << 4, kStickR = 1ull << 5;
constexpr std::uint64_t kZL = 1ull << 8, kDpad = 0xfull << 12, kLeftStickKeys = 0xfull << 16, kRightStickKeys = 0xfull << 20;
constexpr std::uint64_t kPlayerStatus = 0x84c0b710, kDoCommand = 0x84c05a50, kUnknown = 0x84c0ac28, kUnknown2 = 0x84c09a10;
constexpr std::uint32_t kBow = 0x1001, kHammer = 0x1002, kHook = 0x1003, kSling = 0x1004;

Switches Env(const std::map<std::string, std::string>& env) {
    return Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

// Where a point of the game's 3840 x 2160 layout (from its centre, y up) lands in a window of w x h under a fit.
struct Px {
    double x, y;
};
Px Land(const CoopLocalSplit::Fit& f, double lx, double ly, double w, double h) {
    const double fx = f.sx * (lx / 1920.0) + f.tx, fy = f.sy * (ly / 1080.0) + f.ty;
    return {(fx + 1) * 0.5 * w, (1 - fy) * 0.5 * h};
}

// `stopped`: a carousel is up (the world stopped under it and its backdrop canvas drawn).
SessionIn Play(bool p1_holds, bool p2_holds, bool stopped = false) {
    SessionIn in;
    in.can_start = !stopped;
    in.holds[0] = p1_holds, in.holds[1] = p2_holds;
    in.may[0] = in.may[1] = true;
    in.world_stopped = stopped, in.backdrop = stopped;
    return in;
}
// The game's own hitch: no gameplay view for longer than the gap, and no carousel anywhere.
SessionIn Hitch(bool p1_holds, bool p2_holds) {
    SessionIn in = Play(p1_holds, p2_holds);
    in.can_start = false, in.world_stopped = true, in.backdrop = false;
    return in;
}
// The rule before round 3 (LICHII_COOP_LOCAL_QS_BACKDROP=1): "open" also needs the carousel's backdrop canvas.
Switches Strict() {
    Switches sw;
    sw.backdrop = true;
    return sw;
}
// Each player's own item (F4b) is opt-in: the cases that need it ask for it.
Switches PerSeat() {
    Switches sw;
    sw.per_seat = true;
    return sw;
}

TEST_CASE("quick swap: every switch is on unless set to 0, but the item per player and the extras, off unless asked") {
    const Switches d = Env({});
    CHECK(d.p2_open);
    CHECK(d.half);
    CHECK(d.owner);
    CHECK_FALSE(d.per_seat);   // (review B1: items stay shared, ChaoticSPARTAN1's decision 8, until round Q2 has proven it)
    CHECK(d.prompt_owner);
    CHECK_FALSE(d.backdrop);   // (round 3: the backdrop was never seen in round saa2)
    CHECK_FALSE(Switches{}.backdrop);
    CHECK(d.prompt_fresh);
    CHECK(d.prompt_fresh_frames == 90);
    CHECK_FALSE(d.stay_split);
    CHECK(d.scale_pct == 100);
    CHECK(d.open_gap_ms == 60);
    CHECK(d.prompt_screens.empty());
    CHECK_FALSE(Switches{}.per_seat);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_P2", "0"}}).p2_open);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_HALF", "0"}}).half);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_OWNER", "0"}}).owner);
    CHECK(Env({{"LICHII_COOP_LOCAL_ITEM_PER_SEAT", "1"}}).per_seat);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_ITEM_PER_SEAT", "0"}}).per_seat);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_ITEM_PER_SEAT", ""}}).per_seat);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_ITEM_PER_SEAT", "yes"}}).per_seat);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_PROMPT_OWNER", "0"}}).prompt_owner);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_BACKDROP", "0"}}).backdrop);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_BACKDROP", "1"}}).backdrop);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_BACKDROP", "yes"}}).backdrop);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_PROMPT_FRESH", "0"}}).prompt_fresh);
    CHECK(Env({{"LICHII_COOP_LOCAL_PROMPT_FRESH_FRAMES", "3"}}).prompt_fresh_frames == 10);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_P2", "1"}}).p2_open);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SPLIT", "1"}}).stay_split);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SCALE", "999"}}).scale_pct == 200);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SCALE", "junk"}}).scale_pct == 100);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_OPEN_MS", "5"}}).open_gap_ms == 20);
    const Switches p = Env({{"LICHII_COOP_LOCAL_PROMPT_SCREENS", "0x84c05a50, 84c0ac28"}});
    REQUIRE(p.prompt_screens.size() == 2);
    CHECK(p.prompt_screens[0] == kDoCommand);
    CHECK(p.prompt_screens[1] == kUnknown);
    Switches none = Env({{"LICHII_COOP_LOCAL_QS_P2", "0"}, {"LICHII_COOP_LOCAL_QS_HALF", "0"}, {"LICHII_COOP_LOCAL_QS_OWNER", "0"},
                         {"LICHII_COOP_LOCAL_PROMPT_OWNER", "0"}});
    CHECK_FALSE(none.Any());   // (the item per player is off by itself)
    CHECK_FALSE(none.Delays());
}

TEST_CASE("quick swap: the carousel belongs to the player who pressed L or R, from press to gone") {
    Session s;
    CHECK_FALSE(s.Step(Play(false, false)).started);
    SessionOut o = s.Step(Play(false, true));
    CHECK(o.started);
    CHECK(o.owner == 1);
    CHECK(o.phase == Phase::armed);
    CHECK(s.Fits());
    CHECK_FALSE(s.Lock());
    o = s.Step(Play(false, true, true));   // (the world stopped under it)
    CHECK(o.opened);
    CHECK(o.phase == Phase::open);
    CHECK(s.Lock());
    o = s.Step(Play(false, false, true));   // (let go: the game closes it, the world is still stopped)
    CHECK(o.closed);
    CHECK(o.phase == Phase::closing);
    CHECK_FALSE(s.Lock());   // (review B2: let go = nothing of this player's pad to controller 0 any more)
    CHECK(s.Closing());
    CHECK(s.Fits());
    o = s.Step(Play(false, false));
    CHECK_FALSE(s.Lock());   // (the world runs: player 1's pad is player 1's again at once)
    CHECK(s.Fits());         // (its fade out stays where it was)
    for (std::uint32_t i = 1; i < kTailFrames - 1; i++) CHECK_FALSE(s.Step(Play(false, false)).ended);
    o = s.Step(Play(false, false));
    CHECK(o.ended);
    CHECK(o.was_owner == 1);
    CHECK(o.was_open);
    CHECK_FALSE(o.expired);
    CHECK(o.owner == -1);
    CHECK_FALSE(s.Active());
    CHECK_FALSE(s.Fits());
}

TEST_CASE("quick swap: only a fresh press in play starts one") {
    Session s;
    SessionIn menu = Play(true, false);
    menu.can_start = false;   // (L flips the pause menu's pages)
    for (std::uint32_t i = 0; i <= kGraceFrames; i++) CHECK_FALSE(s.Step(menu).started);
    CHECK_FALSE(s.Step(Play(true, false)).started);   // (still held when the pause is gone: no carousel of ours)
    CHECK_FALSE(s.Step(Play(false, false)).started);
    CHECK(s.Step(Play(true, false)).started);
    CHECK(s.Owner() == 0);
}

TEST_CASE("quick swap: a press during the game's own hitch still starts one, a few frames late") {
    Session s;
    SessionIn hitch = Play(false, true);
    hitch.can_start = false;
    for (std::uint32_t i = 0; i < kGraceFrames; i++) CHECK_FALSE(s.Step(hitch).started);
    const SessionOut o = s.Step(Play(false, true));
    CHECK(o.started);
    CHECK(o.owner == 1);
}

TEST_CASE("quick swap: a second player's press is refused while one is up, and needs a new press after") {
    Session s;
    CHECK(s.Step(Play(true, false)).owner == 0);
    SessionOut o = s.Step(Play(true, true));
    CHECK(o.refused == 1);
    CHECK(o.owner == 0);
    CHECK(s.Step(Play(true, true)).refused == -1);   // (said once per press)
    s.Step(Play(true, true, true));
    s.Step(Play(false, true, true));
    for (std::uint32_t i = 0; i < kTailFrames + 2; i++) o = s.Step(Play(false, true));
    CHECK_FALSE(s.Active());   // (player 1's is gone; player 2 still holds: nothing opens by itself)
    s.Step(Play(false, false));
    CHECK(s.Step(Play(false, true)).owner == 1);
}

TEST_CASE("quick swap: both press in one frame, player 1 gets it and player 2 is refused") {
    Session s;
    const SessionOut o = s.Step(Play(true, true));
    CHECK(o.started);
    CHECK(o.owner == 0);
    CHECK(o.refused == 1);
}

TEST_CASE("quick swap: a seat that may not open one never owns one") {
    Session s;
    SessionIn in = Play(false, true);
    in.may[1] = false;   // (LICHII_COOP_LOCAL_QS_P2=0, or its pad is gone)
    CHECK_FALSE(s.Step(in).started);
    CHECK_FALSE(s.Active());
}

TEST_CASE("quick swap: plus or minus, an event, or the owner's pad gone ends it at once") {
    Session s;
    s.Step(Play(false, true));
    s.Step(Play(false, true, true));
    SessionIn stop = Play(false, true, true);
    stop.stop = true;
    SessionOut o = s.Step(stop);
    CHECK(o.ended);
    CHECK(o.was_owner == 1);
    CHECK_FALSE(s.Lock());
    s.Step(Play(false, false));
    s.Step(Play(false, true));
    REQUIRE(s.Owner() == 1);
    SessionIn gone = Play(false, false);
    gone.may[1] = false;
    CHECK(s.Step(gone).ended);
}

TEST_CASE("quick swap: held again while it closes, it is open again for the same player") {
    Session s;
    s.Step(Play(true, false));
    s.Step(Play(true, false, true));
    s.Step(Play(false, false, true));
    REQUIRE(s.Now() == Phase::closing);
    const SessionOut o = s.Step(Play(true, false, true));
    CHECK(o.opened);
    CHECK(o.owner == 0);
    CHECK(s.Lock());
}

TEST_CASE("quick swap: a tap that opens it late is still its player's, but a let-go button locks nothing") {
    Session s;
    s.Step(Play(false, true));
    s.Step(Play(false, false));   // (let go before the world stopped)
    REQUIRE(s.Now() == Phase::closing);
    CHECK_FALSE(s.Lock());
    s.Step(Play(false, false, true));
    CHECK_FALSE(s.Lock());   // (the game closes it by itself: controller 0 stays player 1's)
    CHECK(s.Owner() == 1);
    CHECK(s.Fits());         // (and it is drawn in her half while it shows)
    for (std::uint32_t i = 0; i < 60; i++) CHECK_FALSE(s.Step(Play(false, false, true)).ended);
    bool ended = false;
    for (std::uint32_t i = 0; i < kTailFrames; i++) ended = s.Step(Play(false, false)).ended || ended;
    CHECK(ended);
}

TEST_CASE("quick swap: a held button that opens nothing ends by itself, and needs a new press (review B2 d)") {
    Session s;
    s.Step(Play(false, true));   // (a save with no quick select, a state where the game refuses it: nothing opens)
    for (std::uint32_t i = 0; i < kArmedFitFrames; i++) {
        const SessionOut o = s.Step(Play(false, true));
        CHECK_FALSE(o.ended);
        CHECK(o.owner == 1);
    }
    CHECK(s.Fits());
    SessionOut o = s.Step(Play(false, true));
    CHECK(o.ended);
    CHECK(o.expired);
    CHECK_FALSE(o.gap_only);
    CHECK_FALSE(o.was_open);
    CHECK(o.was_owner == 1);
    CHECK_FALSE(s.Active());
    CHECK_FALSE(s.Fits());
    for (int i = 0; i < 500; i++) CHECK_FALSE(s.Step(Play(false, true)).started);   // (still held: nothing by itself)
    // player 1 is not kept waiting by her held button
    o = s.Step(Play(true, true));
    CHECK(o.started);
    CHECK(o.owner == 0);
    CHECK(o.refused == -1);   // (her old hold is no press)
    s.Reset();
    // let go inside the time: it ends after the tail, as before
    s.Step(Play(true, false));
    s.Step(Play(false, false));
    bool ended = false, expired = false;
    for (std::uint32_t i = 0; i < kTailFrames; i++) {
        o = s.Step(Play(false, false));
        ended = ended || o.ended, expired = expired || o.expired;
    }
    CHECK(ended);
    CHECK_FALSE(expired);
}

TEST_CASE("quick swap: the game's hitch is not a carousel: the stopped world alone opens and locks nothing (review B2 a)") {
    Session s;
    s.Step(Play(false, true));
    for (std::uint32_t i = 1; i < kArmedFitFrames; i++) {
        const SessionOut o = s.Step(Hitch(false, true));   // (no gameplay view, she holds L, no backdrop)
        CHECK_FALSE(o.opened);
        CHECK(o.phase == Phase::armed);
        CHECK_FALSE(s.Lock());
    }
    s.Step(Hitch(false, true));
    const SessionOut o = s.Step(Hitch(false, true));
    CHECK(o.expired);
    CHECK(o.gap_only);   // (for the log: the world did stop, the backdrop was never seen)
    CHECK_FALSE(s.Active());
    // the backdrop alone (drawn, the world not stopped yet) is not open either
    s.Reset();
    s.Step(Play(true, false));
    SessionIn early = Play(true, false);
    early.backdrop = true;
    CHECK_FALSE(s.Step(early).opened);
    CHECK_FALSE(s.Lock());
    CHECK(s.Step(Play(true, false, true)).opened);
    CHECK(s.Lock());
    // an open one whose backdrop goes away is closing: the lock is gone at once
    SessionIn gone = Play(true, false, true);
    gone.backdrop = false;
    const SessionOut c = s.Step(gone);
    CHECK(c.closed);
    CHECK_FALSE(s.Lock());
    CHECK(s.Step(Play(true, false, true)).opened);   // (it was a flicker: open again for the same player)
}

TEST_CASE("quick swap: a new press while the last carousel fades is the same player's again") {
    Session s;
    s.Step(Play(false, true));
    s.Step(Play(false, true, true));
    s.Step(Play(false, false, true));
    s.Step(Play(false, false));
    REQUIRE(s.Now() == Phase::closing);
    SessionOut o = s.Step(Play(false, true));   // (she presses again, 2 frames into the fade)
    CHECK(o.started);
    CHECK(o.owner == 1);
    CHECK(o.phase == Phase::armed);
    CHECK(s.Frames() == 0);   // (as a first press: the fit first, her L / R one frame later)
    o = s.Step(Play(false, true, true));
    CHECK(o.opened);
    CHECK(s.Lock());
    // player 1's press during her fade is refused, not taken
    s.Step(Play(false, false, true));
    o = s.Step(Play(true, false));
    CHECK(o.refused == 0);
    CHECK(o.owner == 1);
}

TEST_CASE("quick swap: the game closed it while the button is held (Back): no lock, gone after the fade, a new press needed") {
    Session s;
    s.Step(Play(false, true));
    s.Step(Play(false, true, true));
    SessionOut o = s.Step(Play(false, true));
    CHECK(o.closed);
    CHECK_FALSE(s.Lock());
    CHECK(s.Closing());
    for (std::uint32_t i = 1; i < kTailFrames; i++) {
        CHECK_FALSE(s.Step(Play(false, true)).ended);
        CHECK(s.Fits());   // (its fade out stays in her half)
    }
    o = s.Step(Play(false, true));
    CHECK(o.ended);   // (still held: she does not keep player 1's L / R waiting)
    CHECK(o.was_open);
    CHECK_FALSE(o.expired);
    CHECK_FALSE(s.Active());
    for (int i = 0; i < 100; i++) CHECK_FALSE(s.Step(Play(false, true)).started);
    s.Step(Play(false, false));
    CHECK(s.Step(Play(false, true)).started);
}

TEST_CASE("quick swap: what the calc thread tells the input thread survives the atomic word") {
    for (int owner = -1; owner < kSeats; owner++)
        for (int bits = 0; bits < 64; bits++) {
            Snapshot s;
            s.on = bits & 1, s.guard = bits & 2, s.ready = bits & 4, s.lock = bits & 8, s.p1_item = bits & 16, s.owner = owner;
            s.closing = bits & 32;
            CHECK(Snapshot::Unpack(s.Pack()) == s);
        }
    CHECK_FALSE(Snapshot::Unpack(0).on);
}

TEST_CASE("quick swap pad: with no second player the word is the pad's own") {
    std::int32_t stick[4] = {100, 200, 300, 400};
    bool skip = true;
    Snapshot s;
    s.guard = true, s.owner = 1, s.lock = true, s.p1_item = false;
    CHECK(Filter({}, s, kL | kZR | kA, stick, {}, &skip) == (kL | kZR | kA));
    CHECK(Filter(PerSeat(), s, kL | kZR | kA, stick, {}, &skip) == (kL | kZR | kA));
    CHECK_FALSE(skip);
    CHECK(stick[0] == 100);
}

TEST_CASE("quick swap pad: player 1's own L or R waits for its session, and only then") {
    std::int32_t stick[4] = {};
    bool skip = false;
    Snapshot s;
    s.on = true, s.guard = true;
    CHECK(Filter({}, s, kL | kA, stick, {}, &skip) == kA);   // (in play: held back until the fit is in)
    s.guard = false;
    CHECK(Filter({}, s, kL | kA, stick, {}, &skip) == (kL | kA));   // (a menu is up: L flips its pages as always)
    s.guard = true;
    Switches plain;
    plain.half = false, plain.per_seat = false;
    CHECK(Filter(plain, s, kR, stick, {}, &skip) == kR);   // (nothing to wait for)
    s.owner = 0;
    CHECK(Filter({}, s, kL | kA, stick, {}, &skip) == kA);
    s.ready = true;
    CHECK(Filter({}, s, kL | kA, stick, {}, &skip) == (kL | kA));
    CHECK(skip);   // (player 1's carousel: no other pad is merged in)
    Switches shared;
    shared.owner = false;
    Filter(shared, s, kL, stick, {}, &skip);
    CHECK_FALSE(skip);
}

TEST_CASE("quick swap pad: an extra player's L or R opens their own, and nothing else of their pad leaks in") {
    std::int32_t stick[4] = {11, 12, 13, 14};
    bool skip = false;
    ExtraPads extra{};
    extra[0].there = true, extra[0].buttons = kR | kA | kZR, extra[0].stick[0] = 30000;
    Snapshot s;
    s.on = true, s.owner = 1;
    CHECK(Filter({}, s, kB, stick, extra, &skip) == kB);   // (not ready: the fit and the item value come first)
    s.ready = true;
    CHECK(Filter({}, s, kB, stick, extra, &skip) == (kB | kR));
    CHECK(stick[0] == 11);   // (the world still runs: player 1's Link keeps player 1's stick)
    CHECK(Filter({}, s, kB | kL, stick, extra, &skip) == (kB | kR));   // (player 1's own L opens nothing meanwhile)
    extra[0].there = false;
    CHECK(Filter({}, s, kB, stick, extra, &skip) == kB);
}

TEST_CASE("quick swap pad: while it is open only its opener's pad moves it, with the carousel's buttons only (review B2 c)") {
    std::int32_t stick[4] = {-32000, 0, 111, 222};
    bool skip = false;
    ExtraPads extra{};
    extra[0].there = true, extra[0].buttons = kL | kA | kPlus, extra[0].stick[0] = 30000, extra[0].stick[1] = -7, extra[0].stick[3] = -5;
    Snapshot s;
    s.on = true, s.owner = 1, s.ready = true, s.lock = true;
    std::uint64_t got = Filter({}, s, kB | kPlus | kR, stick, extra, &skip);
    CHECK(got == (kL | kA | kPlus));   // (player 1's B and R are not there; plus is player 1's own, the owner's is not put in)
    CHECK(stick[0] == 30000);
    CHECK(stick[1] == -7);
    CHECK(stick[2] == 0);   // (the right stick is nobody's under a carousel: not hers, and player 1's waits)
    CHECK(stick[3] == 0);
    CHECK(skip);
    // everything down on her pad: the carousel's buttons and her L / R pass, nothing that is "use", "target" or a menu
    extra[0].buttons = ~0ull;
    got = Filter({}, s, 0, stick, extra, &skip);
    CHECK(got == (kCarouselButtons | kL | kR));
    CHECK((got & (kZR | kZL | kStickL | kStickR | kPlus | kMinus | kRightStickKeys)) == 0);
    CHECK((kCarouselButtons & (kA | kB | kX | kY)) == (kA | kB | kX | kY));
    CHECK((kCarouselButtons & kDpad) == kDpad);
    CHECK((kCarouselButtons & kLeftStickKeys) == kLeftStickKeys);
    CHECK((kCarouselButtons & (kOpenButtons | kItemButton | kMenuButtons | kZL)) == 0);
    s.ready = false;   // (her L / R only once the fit is in)
    CHECK(Filter({}, s, 0, stick, extra, &skip) == kCarouselButtons);
    s.ready = true;
    extra[0].buttons = kL | kA | kPlus;
    // the owner switch off: both pads work it, as before (only the L / R bits are put in here)
    Switches shared;
    shared.owner = false;
    std::int32_t stick2[4] = {-32000, 0, 0, 0};
    CHECK(Filter(shared, s, kB, stick2, extra, &skip) == (kB | kL));
    CHECK(stick2[0] == -32000);
    CHECK_FALSE(skip);
}

TEST_CASE("quick swap pad: while it closes nothing of an extra player's pad reaches controller 0 (review B2 b)") {
    std::int32_t stick[4] = {-32000, 5, 6, 7};
    bool skip = false;
    ExtraPads extra{};
    extra[0].there = true, extra[0].buttons = ~0ull, extra[0].stick[0] = 30000, extra[0].stick[2] = 30000;
    Snapshot s;
    s.on = true, s.owner = 1, s.ready = true, s.closing = true;
    CHECK(Filter({}, s, kA | kB | kZR | kL, stick, extra, &skip) == (kA | kB | kZR));   // (player 1's own pad, but L / R)
    CHECK(stick[0] == -32000);
    CHECK(stick[1] == 5);
    CHECK(stick[2] == 6);
    CHECK(stick[3] == 7);
    CHECK(skip);   // (and the menu merge does not put her pad in either)
    s.lock = true;   // (never both; closing wins)
    CHECK(Filter({}, s, kA, stick, extra, &skip) == kA);
    CHECK(stick[0] == -32000);
    // player 1's own closing carousel: his pad as it is
    s.owner = 0, s.lock = false;
    CHECK(Filter({}, s, kA | kL, stick, extra, &skip) == (kA | kL));
}

TEST_CASE("quick swap pad: player 1's item button waits while the item value is another player's") {
    std::int32_t stick[4] = {};
    Snapshot s;
    s.on = true, s.p1_item = false;
    CHECK(Filter(PerSeat(), s, kZR | kA, stick, {}, nullptr) == kA);
    s.p1_item = true;
    CHECK(Filter(PerSeat(), s, kZR | kA, stick, {}, nullptr) == (kZR | kA));
    s.p1_item = false;
    CHECK(Filter({}, s, kZR, stick, {}, nullptr) == kZR);   // (as delivered: the item button is never held back)
}

SeatItems::In Two(std::uint32_t live) {
    SeatItems::In in;
    in.on = true, in.adult = true, in.live = live;
    in.seat[0] = in.seat[1] = true;
    return in;
}

TEST_CASE("items per player: both start with what the game has, and a carousel's pick is its opener's alone") {
    SeatItems items;
    SeatItems::Out o = items.Step(Two(kBow));
    CHECK_FALSE(o.write);
    CHECK(items.PickOf(0) == kBow);
    CHECK(items.PickOf(1) == kBow);
    SeatItems::In in = Two(kBow);
    in.session_owner = 1;   // (player 2 opens it: the value is already hers to change)
    o = items.Step(in);
    CHECK_FALSE(o.write);
    CHECK(o.live_seat == 1);
    CHECK_FALSE(o.p1_item);
    in.live = kHammer;   // (she picked the hammer)
    o = items.Step(in);
    CHECK(items.PickOf(1) == kHammer);
    CHECK(items.PickOf(0) == kBow);
    CHECK(o.settled);
}

TEST_CASE("items per player: the item button gets a player's own pick before their press reaches the game") {
    SeatItems items;
    items.Step(Two(kBow));
    SeatItems::In in = Two(kBow);
    in.session_owner = 1;
    items.Step(in);
    in.live = kHammer;
    items.Step(in);   // (player 2: hammer; the game holds the hammer)
    in = Two(kHammer);
    in.use[0] = true;   // (player 1 presses the item button)
    SeatItems::Out o = items.Step(in);
    REQUIRE(o.write);
    CHECK(*o.write == kBow);
    CHECK_FALSE(o.settled);
    CHECK_FALSE(o.p1_item);   // (player 1's press waits)
    o = items.Step(in);        // (the game has not taken it yet)
    CHECK_FALSE(o.write);
    CHECK_FALSE(o.p1_item);
    in.live = kBow;
    o = items.Step(in);
    CHECK(o.settled);
    CHECK(o.p1_item);
    CHECK(o.live_seat == 0);
    CHECK(items.PickOf(1) == kHammer);   // (the change was ours: nobody "picked" the bow)
    // player 2 presses hers: the hammer comes back
    in = Two(kBow);
    in.use[1] = true;
    o = items.Step(in);
    REQUIRE(o.write);
    CHECK(*o.write == kHammer);
    CHECK(o.live_seat == 1);
}

TEST_CASE("items per player: a player who holds the item button keeps the item while the other presses") {
    SeatItems items;
    items.Step(Two(kBow));
    SeatItems::In in = Two(kBow);
    in.session_owner = 1;
    items.Step(in);
    in.live = kHook;
    items.Step(in);   // (player 2: hookshot, live)
    in = Two(kHook);
    in.use[1] = true, in.use[0] = true;   // (she aims; player 1 presses)
    SeatItems::Out o = items.Step(in);
    CHECK_FALSE(o.write);
    CHECK(o.live_seat == 1);
    CHECK_FALSE(o.p1_item);   // (player 1's press waits until she lets go)
    in.use[1] = false;
    o = items.Step(in);
    REQUIRE(o.write);
    CHECK(*o.write == kBow);
}

TEST_CASE("items per player: the same pick for both needs no write") {
    SeatItems items;
    items.Step(Two(kBow));
    SeatItems::In in = Two(kBow);
    in.use[1] = true;
    const SeatItems::Out o = items.Step(in);
    CHECK_FALSE(o.write);
    CHECK(o.live_seat == 1);
    CHECK(o.settled);
}

TEST_CASE("items per player: an item assigned in the pause menu is its opener's") {
    SeatItems items;
    items.Step(Two(kBow));
    SeatItems::In in = Two(kHammer);
    in.menu_owner = 1;   // (player 2 opened the pause and put the hammer on the button)
    SeatItems::Out o = items.Step(in);
    CHECK(items.PickOf(1) == kHammer);
    CHECK(items.PickOf(0) == kBow);
    CHECK(o.live_seat == 1);
    // with no menu and no carousel (the game itself, a test command): the live seat's
    in = Two(kSling);
    o = items.Step(in);
    CHECK(items.PickOf(1) == kSling);
    CHECK(items.PickOf(0) == kBow);
}

TEST_CASE("items per player: a write the game does not take is given up, and the seat KEEPS its pick (review B1)") {
    SeatItems items;
    items.Step(Two(kBow));
    SeatItems::In in = Two(kHammer);
    in.menu_owner = 1;
    items.Step(in);   // (player 2: hammer, in the game; player 1: bow)
    in = Two(kHammer);
    in.use[0] = true;
    SeatItems::Out o = items.Step(in);
    REQUIRE(o.write);
    for (std::uint32_t i = 0; i < kWriteWaitFrames; i++) {
        o = items.Step(in);
        CHECK_FALSE(o.settled);
    }
    o = items.Step(in);   // (a stopped world: it never landed)
    CHECK(o.settled);
    CHECK(o.p1_item);   // (player 1's button is let go again: it uses what the game has)
    CHECK_FALSE(o.write);
    CHECK_FALSE(o.note.empty());
    CHECK(items.PickOf(0) == kBow);      // kept, not replaced by the other player's hammer
    CHECK(items.PickOf(1) == kHammer);
    CHECK(o.live_seat == 1);             // (the game still holds her hammer)
    for (int i = 0; i < 100; i++) {      // (still held: no write after write)
        o = items.Step(in);
        CHECK_FALSE(o.write);
        CHECK(items.PickOf(0) == kBow);
        CHECK(items.PickOf(1) == kHammer);
    }
    in.use[0] = false;
    CHECK_FALSE(items.Step(in).write);
    in.use[0] = true;   // (his next press: tried again)
    o = items.Step(in);
    REQUIRE(o.write);
    CHECK(*o.write == kBow);
    in.live = kBow;
    o = items.Step(in);
    CHECK(o.settled);
    CHECK(o.live_seat == 0);
    CHECK(items.PickOf(0) == kBow);
    CHECK(items.PickOf(1) == kHammer);
}

TEST_CASE("items per player: a given-up write that lands late is its own seat's pick, nobody else's") {
    SeatItems items;
    items.Step(Two(kBow));
    SeatItems::In in = Two(kHammer);
    in.menu_owner = 1;
    items.Step(in);
    in = Two(kHammer);
    in.use[0] = true;
    items.Step(in);
    for (std::uint32_t i = 0; i <= kWriteWaitFrames; i++) items.Step(in);   // (given up)
    REQUIRE(items.LiveSeat() == 1);
    in.live = kBow;   // (the queue ran after all)
    const SeatItems::Out o = items.Step(in);
    CHECK(o.live_seat == 0);
    CHECK(o.p1_item);
    CHECK(items.PickOf(0) == kBow);
    CHECK(items.PickOf(1) == kHammer);   // her hammer is not "picked" away by his bow
    CHECK_FALSE(o.write);
}

TEST_CASE("items per player: while a seat's write is given up, the other player's pause-menu pick is still theirs") {
    SeatItems items;
    items.Step(Two(kBow));
    SeatItems::In in = Two(kHammer);
    in.menu_owner = 1;
    items.Step(in);
    in.use[0] = true;   // (player 1 presses in her pause menu: the world is stopped)
    items.Step(in);
    for (std::uint32_t i = 0; i <= kWriteWaitFrames; i++) items.Step(in);
    in.live = kSling;   // (she assigns another item on the Items page)
    items.Step(in);
    CHECK(items.PickOf(1) == kSling);
    CHECK(items.PickOf(0) == kBow);
}

TEST_CASE("items per player: a write given up after the other player left is tried again, player 1's pick is kept") {
    SeatItems items;
    items.Step(Two(kBow));
    SeatItems::In in = Two(kHammer);
    in.menu_owner = 1;
    items.Step(in);
    in = Two(kHammer);
    in.seat[1] = false;   // (she leaves with her hammer in the game)
    SeatItems::Out o = items.Step(in);
    REQUIRE(o.write);
    CHECK(*o.write == kBow);
    for (std::uint32_t i = 0; i < kWriteWaitFrames; i++) items.Step(in);
    o = items.Step(in);   // (given up: nobody's value in the game, so it is asked for again at once)
    REQUIRE(o.write);
    CHECK(*o.write == kBow);
    CHECK(items.PickOf(0) == kBow);
    in.live = kBow;
    o = items.Step(in);
    CHECK(o.settled);
    CHECK(o.p1_item);
    CHECK(items.PickOf(0) == kBow);
}

TEST_CASE("items per player: a player leaves with their pick on the button, player 1's comes back") {
    SeatItems items;
    items.Step(Two(kBow));
    SeatItems::In in = Two(kHammer);
    in.menu_owner = 1;
    items.Step(in);
    in = Two(kHammer);
    in.seat[1] = false;
    SeatItems::Out o = items.Step(in);
    REQUIRE(o.write);
    CHECK(*o.write == kBow);
    CHECK(o.live_seat == 0);
    CHECK_FALSE(items.PickOf(1));
    in.live = kBow;
    CHECK(items.Step(in).p1_item);
}

TEST_CASE("items per player: the other age starts again from its own value, and an unread value changes nothing") {
    SeatItems items;
    items.Step(Two(kBow));
    SeatItems::In in = Two(kHammer);
    in.menu_owner = 1;
    items.Step(in);
    in = Two(kSling);
    in.adult = false;
    SeatItems::Out o = items.Step(in);
    CHECK_FALSE(o.write);
    CHECK(items.PickOf(0) == kSling);
    CHECK(items.PickOf(1) == kSling);
    CHECK(o.live_seat == 0);
    in.live.reset();
    o = items.Step(in);
    CHECK_FALSE(o.write);
    CHECK(o.settled);
}

TEST_CASE("prompts: they belong to whoever touched the item button or closed a carousel last") {
    PromptOwner p;
    std::array<bool, kSeats> seat{true, true, false, false}, use{};
    CHECK(p.Step(use, seat) == 0);
    use[1] = true;
    CHECK(p.Step(use, seat) == 1);
    CHECK(p.Step(use, seat) == 1);   // (held: no new touch)
    use[0] = true;
    CHECK(p.Step(use, seat) == 0);
    use = {};
    p.Step(use, seat);
    use[0] = use[1] = true;
    CHECK(p.Step(use, seat) == 0);   // (both in one frame: player 1)
    use = {};
    CHECK(p.Step(use, seat, 1) == 1);   // (player 2 closed her carousel: its help box is hers)
    seat[1] = false;
    CHECK(p.Step(use, seat) == 0);   // (she left)
}

const Views kSide = ViewsFor(2, CoopLocalLayout::Split::Side, 1920, 1080);
const Views kStacked = ViewsFor(2, CoopLocalLayout::Split::Stacked, 1920, 1080);

TEST_CASE("carousel fit: which canvas is what while a carousel is up") {
    CHECK(RoleOf(kPlayerStatus) == Role::hud);
    CHECK(RoleOf(kDoCommand) == Role::hud);
    CHECK(RoleOf(kActionGuide) == Role::hud);
    CHECK(RoleOf(kOverlayScreen) == Role::overlay);
    CHECK(RoleOf(kUnknown) == Role::carousel);
    CHECK(kOverlayScreen == 0x84c0f4a0);
    CHECK(kBackdropScreen == CoopLocalSplit::kKeepCanvases[0]);
    CHECK(CoopLocalSplit::KeepsWhole(kBackdropScreen));
    CHECK(kSide.count == 2);
    CHECK(ViewsFor(1, CoopLocalLayout::Split::Side, 1920, 1080).count == 0);
    CHECK(kSide.Of(2) == nullptr);
}

TEST_CASE("carousel fit: side by side, the whole carousel is inside its opener's half, in its middle") {
    for (int owner = 0; owner < 2; owner++) {
        const auto f = FitFor({}, kUnknown, owner, 0, kSide, false, CoopLocalHud::FitMode::Keep, true);
        REQUIRE(f);
        const double x0 = owner * 960.0, x1 = x0 + 960.0;
        const Px mid = Land(*f, 0, 0, 1920, 1080);
        CHECK(mid.x == doctest::Approx(x0 + 480.0));   // (the picked item and its name: the half's middle, not the divider)
        CHECK(mid.y == doctest::Approx(540.0));
        const Px tl = Land(*f, -1920, 1080, 1920, 1080), br = Land(*f, 1920, -1080, 1920, 1080);
        CHECK(tl.x == doctest::Approx(x0));
        CHECK(br.x == doctest::Approx(x1));   // (the layout's own edges are the half's: nothing crosses the divider)
        CHECK(br.x - tl.x == doctest::Approx(960.0));
        CHECK(br.y - tl.y == doctest::Approx(540.0));   // (its shape kept: half size at 1080p)
        CHECK(tl.y == doctest::Approx(270.0));
    }
}

TEST_CASE("carousel fit: stacked, each player's carousel is in their own band") {
    for (int owner = 0; owner < 2; owner++) {
        const auto f = FitFor({}, kUnknown2, owner, 0, kStacked, true, CoopLocalHud::FitMode::Keep, true);
        REQUIRE(f);
        const Px tl = Land(*f, -1920, 1080, 1920, 1080), br = Land(*f, 1920, -1080, 1920, 1080);
        CHECK(tl.y == doctest::Approx(owner * 540.0));
        CHECK(br.y == doctest::Approx(owner * 540.0 + 540.0));
        CHECK(tl.x == doctest::Approx(480.0));
        CHECK(br.x == doctest::Approx(1440.0));
    }
}

TEST_CASE("carousel fit: the HUD's own screens stay, the dimming overlay covers the opener's half alone") {
    CHECK_FALSE(FitFor({}, kPlayerStatus, 1, 0, kSide, true, CoopLocalHud::FitMode::Keep, true));
    CHECK_FALSE(FitFor({}, kDoCommand, 1, 0, kSide, false, CoopLocalHud::FitMode::Keep, true));
    const auto f = FitFor({}, kOverlayScreen, 1, 0, kSide, false, CoopLocalHud::FitMode::Keep, true);
    REQUIRE(f);
    const Px tl = Land(*f, -1920, 1080, 1920, 1080), br = Land(*f, 1920, -1080, 1920, 1080);
    CHECK(tl.x == doctest::Approx(960.0));
    CHECK(tl.y == doctest::Approx(0.0));
    CHECK(br.x == doctest::Approx(1920.0));
    CHECK(br.y == doctest::Approx(1080.0));
}

TEST_CASE("carousel fit: nothing with no carousel, with the switch off, or with no such view") {
    CHECK_FALSE(FitFor({}, kUnknown, -1, 0, kSide, true, CoopLocalHud::FitMode::Keep, true));
    Switches off;
    off.half = false;
    CHECK_FALSE(FitFor(off, kUnknown, 1, 0, kSide, true, CoopLocalHud::FitMode::Keep, true));
    CHECK_FALSE(FitFor({}, kUnknown, 1, 0, Views{}, true, CoopLocalHud::FitMode::Keep, true));
    CHECK_FALSE(FitFor({}, kUnknown, 3, 0, kSide, true, CoopLocalHud::FitMode::Keep, true));
}

TEST_CASE("carousel fit: the scale switch grows it about its own middle (keep-in off)") {
    Switches big;
    big.scale_pct = 150;
    big.keep_in = false;   // (F3b off: today's box, past the view's sides)
    const auto f = FitFor(big, kUnknown, 1, 0, kSide, false, CoopLocalHud::FitMode::Keep, true);
    REQUIRE(f);
    const Px mid = Land(*f, 0, 0, 1920, 1080), tl = Land(*f, -1920, 1080, 1920, 1080), br = Land(*f, 1920, -1080, 1920, 1080);
    CHECK(mid.x == doctest::Approx(1440.0));
    CHECK(mid.y == doctest::Approx(540.0));
    CHECK(br.x - tl.x == doctest::Approx(1440.0));
}

TEST_CASE("prompt fit: player 2's item prompts are in player 2's half, at the place they have in player 1's") {
    const auto p1 = CoopLocalHudAnchor::P1FitFor(kSide.rect[0], 1920, 1080, CoopLocalHud::FitMode::Keep, kActionGuide, true);
    const auto f = FitFor({}, kActionGuide, -1, 1, kSide, true, CoopLocalHud::FitMode::Keep, true);
    REQUIRE(f);
    const Px a = Land(p1, 0, -100, 1920, 1080), b = Land(*f, 0, -100, 1920, 1080);
    CHECK(b.x == doctest::Approx(a.x + 960.0));
    CHECK(b.y == doctest::Approx(a.y));
    CHECK(FitFor({}, kActionGuideTips, -1, 1, kSide, true, CoopLocalHud::FitMode::Keep, true));
    // player 1's own, the whole picture, other screens, the switch off: the caller's rule
    CHECK_FALSE(FitFor({}, kActionGuide, -1, 0, kSide, true, CoopLocalHud::FitMode::Keep, true));
    CHECK_FALSE(FitFor({}, kActionGuide, -1, 1, kSide, false, CoopLocalHud::FitMode::Keep, true));
    CHECK_FALSE(FitFor({}, kDoCommand, -1, 1, kSide, true, CoopLocalHud::FitMode::Keep, true));
    CHECK_FALSE(FitFor({}, kPlayerStatus, -1, 1, kSide, true, CoopLocalHud::FitMode::Keep, true));
    Switches off;
    off.prompt_owner = false;
    CHECK_FALSE(FitFor(off, kActionGuide, -1, 1, kSide, true, CoopLocalHud::FitMode::Keep, true));
    // a screen named by the switch is owned too
    const Switches more = Env({{"LICHII_COOP_LOCAL_PROMPT_SCREENS", "0x84c05a50"}});
    CHECK(FitFor(more, kDoCommand, -1, 1, kSide, true, CoopLocalHud::FitMode::Keep, true));
}

TEST_CASE("prompt fit: a carousel's own canvases win over the prompt rule, a HUD prompt keeps its owner under it") {
    const auto c = FitFor({}, kUnknown, 0, 1, kSide, true, CoopLocalHud::FitMode::Keep, true);
    REQUIRE(c);
    CHECK(Land(*c, 0, 0, 1920, 1080).x == doctest::Approx(480.0));
    const auto g = FitFor({}, kActionGuide, 0, 1, kSide, true, CoopLocalHud::FitMode::Keep, true);
    REQUIRE(g);
    CHECK(Land(*g, 0, 0, 1920, 1080).x == doctest::Approx(1440.0));
}

TEST_CASE("the stored canvas fit: the whole picture's fit gives the original's own bits") {
    CoopLocalSplit::CanvasMtx m{};
    for (int i = 0; i < CoopLocalSplit::kCanvasFloats; i++) m[static_cast<std::size_t>(i)] = 0.25f * static_cast<float>(i) - 3.0f;
    m[0] = -0.0f, m[3] = 0.0f, m[7] = 0.0f, m[11] = 0.0f, m[15] = 1.0f;
    CHECK(CoopLocalSplit::SameBits(CoopLocalSplit::FitStored(m, {}, 1), m));
    CHECK(CoopLocalSplit::SameBits(CoopLocalSplit::FitStored(m, {}, 0), m));
    CHECK_FALSE(CoopLocalSplit::SameBits(CoopLocalSplit::FitStored(m, {0.5, 0.5, -0.5, 0.0}, 1), m));
}

// ---- the whole of it ----
struct Rig {
    Live live;
    Live::In in;
    std::uint64_t p2_buttons = 0;
    std::int32_t p2_stick[4] = {};
    bool hitch = false;   // the world stops with no carousel on screen (no backdrop canvas)
    explicit Rig(Switches sw = {}) : live(std::move(sw)) {
        in.local = true, in.can_start = true;
        in.in_play[0] = true;
        in.extra[0].there = true;
    }
    Live::Out Frame(std::optional<std::uint32_t> item = std::nullopt) {
        in.backdrop = in.world_stopped && !in.menu_up && !hitch;
        in.extra[0].buttons = p2_buttons;
        std::memcpy(in.extra[0].stick, p2_stick, sizeof p2_stick);
        const Live::Out o = live.Step(in);
        live.Publish();
        if (item) last = live.Items(true, *item);
        return o;
    }
    std::uint64_t Poll(std::uint64_t p1, std::int32_t stick[4], bool* skip = nullptr) {
        return live.OnPad(p1, stick, [this](int k, std::uint64_t* b, std::int32_t* s) {
            if (k != 1) return false;
            *b = p2_buttons;
            std::memcpy(s, p2_stick, sizeof p2_stick);
            return true;
        }, skip);
    }
    SeatItems::Out last;
};

TEST_CASE("quick swap live: player 2 opens her own carousel, in her half, and only her stick moves it") {
    Rig r(PerSeat());
    std::int32_t stick[4] = {-20000, 0, 0, 0};
    r.Frame(kBow);
    CHECK(r.Poll(kA, stick) == kA);
    r.p2_buttons = kL, r.p2_stick[0] = 25000;
    Live::Out o = r.Frame(kBow);   // (she presses L)
    CHECK(o.session.started);
    CHECK(o.session.owner == 1);
    CHECK(r.live.FitsNow());       // (her carousel's canvases are in her half before the game hears of her L)
    const auto f = r.live.FitFor(kUnknown, kSide, true, CoopLocalHud::FitMode::Keep, true);
    REQUIRE(f);
    CHECK(Land(*f, 0, 0, 1920, 1080).x == doctest::Approx(1440.0));
    CHECK(r.Poll(kA, stick) == kA);   // (frame 0: not yet)
    r.Frame(kBow);
    CHECK(r.Poll(kA, stick) == (kA | kL));   // (the game opens the carousel: controller 0 holds L)
    CHECK(stick[0] == -20000);               // (player 1's Link keeps its stick until the world stops)
    r.in.world_stopped = true, r.in.can_start = false;
    o = r.Frame(kBow);
    CHECK(o.session.opened);
    bool skip = false;
    CHECK(r.Poll(kA | kR, stick, &skip) == kL);   // (player 1's A and R do nothing to her carousel)
    CHECK(stick[0] == 25000);
    CHECK(skip);
    r.Frame(kHammer);   // (she picked the hammer)
    CHECK(r.live.ItemOf(1) == kHammer);
    CHECK(r.live.ItemOf(0) == kBow);
    r.p2_buttons = 0, r.p2_stick[0] = 0;
    r.p2_buttons = kA, r.p2_stick[0] = 25000;   // (she let go of L; her A and stick are for her own Link again)
    r.Frame(kHammer);
    stick[0] = -20000;
    CHECK(r.Poll(kA, stick) == kA);   // (closing, the world still stopped: player 1's own pad, nothing of hers)
    CHECK(stick[0] == -20000);
    CHECK(r.Poll(0, stick) == 0);
    CHECK(stick[0] == -20000);
    r.p2_buttons = 0, r.p2_stick[0] = 0;
    r.in.world_stopped = false, r.in.can_start = true;
    r.Frame(kHammer);
    stick[0] = -20000;
    CHECK(r.Poll(kA, stick) == kA);
    CHECK(stick[0] == -20000);
    bool ended = false;
    for (std::uint32_t i = 0; i < kTailFrames; i++) ended = r.Frame(kHammer).session.ended || ended;
    CHECK(ended);
    CHECK_FALSE(r.live.FitsNow());
    CHECK_FALSE(r.live.FitFor(kUnknown, kSide, true, CoopLocalHud::FitMode::Keep, true));
    // her prompts (the item's help box) are hers now
    CHECK(r.live.FitFor(kActionGuide, kSide, true, CoopLocalHud::FitMode::Keep, true));
}

TEST_CASE("quick swap live: player 1's L waits one calc frame, so no frame shows the carousel in the wrong place") {
    Rig r;
    std::int32_t stick[4] = {};
    r.Frame(kBow);
    CHECK(r.Poll(kL, stick) == 0);   // (held back; the calc thread sees it)
    Live::Out o = r.Frame(kBow);
    CHECK(o.session.started);
    CHECK(o.session.owner == 0);
    CHECK(r.live.FitsNow());
    const auto f = r.live.FitFor(kUnknown, kSide, true, CoopLocalHud::FitMode::Keep, true);
    REQUIRE(f);
    CHECK(Land(*f, 0, 0, 1920, 1080).x == doctest::Approx(480.0));
    CHECK(r.Poll(kL, stick) == 0);
    r.Frame(kBow);
    CHECK(r.Poll(kL, stick) == kL);
    // player 2's stick and buttons stay out while it is player 1's
    r.in.world_stopped = true, r.in.can_start = false;
    r.p2_buttons = kA | kR, r.p2_stick[0] = 30000;
    o = r.Frame(kBow);
    CHECK(o.session.refused == 1);
    bool skip = false;
    CHECK(r.Poll(kL, stick, &skip) == kL);
    CHECK(stick[0] == 0);
    CHECK(skip);
}

TEST_CASE("quick swap live: the owner's button never waits long for the item value") {
    Rig r(PerSeat());
    std::int32_t stick[4] = {};
    r.Frame();   // (the item step is not running: no flags yet)
    r.p2_buttons = kR;
    r.Frame();
    std::uint32_t frames = 0;
    while (r.Poll(0, stick) == 0 && frames < 20) r.Frame(), frames++;
    CHECK(frames == kReadyMaxFrames);
}

TEST_CASE("quick swap live: each player's item button gets their own item (opt-in)") {
    Rig r(PerSeat());
    std::int32_t stick[4] = {};
    r.Frame(kBow);
    r.p2_buttons = kR;
    r.Frame(kBow);
    r.Frame(kBow);
    r.in.world_stopped = true, r.in.can_start = false;
    r.Frame(kHook);   // (she picks the hookshot)
    r.p2_buttons = 0;
    r.in.world_stopped = false, r.in.can_start = true;
    for (std::uint32_t i = 0; i < kTailFrames + 2; i++) r.Frame(kHook);
    REQUIRE(r.live.ItemOf(1) == kHook);
    REQUIRE(r.live.ItemOf(0) == kBow);
    // player 1 presses the item button: held back, the bow is written, then it goes through
    CHECK(r.Poll(kZR, stick) == 0);
    r.Frame(kHook);
    REQUIRE(r.last.write);
    CHECK(*r.last.write == kBow);
    CHECK(r.Poll(kZR, stick) == 0);
    r.Frame(kBow);
    CHECK(r.Poll(kZR, stick) == kZR);
    // she opens her carousel again: it shows the hookshot before her R reaches the game
    r.Poll(0, stick);
    r.Frame(kBow);
    r.p2_buttons = kR;
    r.Frame(kBow);
    REQUIRE(r.last.write);
    CHECK(*r.last.write == kHook);
    CHECK(r.Poll(0, stick) == 0);
    r.Frame(kBow);   // (not taken yet)
    CHECK(r.Poll(0, stick) == 0);
    r.Frame(kHook);
    CHECK(r.Poll(0, stick) == kR);
}

TEST_CASE("quick swap live: nothing is touched with no second player, with every switch off, or when the calc thread stops") {
    std::int32_t stick[4] = {};
    Rig solo;
    solo.in.local = false;
    solo.Frame(kBow);
    CHECK(solo.Poll(kL | kZR, stick) == (kL | kZR));
    CHECK_FALSE(solo.live.ItemOf(0));
    CHECK_FALSE(solo.live.FitsNow());
    CHECK_FALSE(solo.last.write);

    Switches off;
    off.p2_open = off.half = off.owner = off.per_seat = off.prompt_owner = false;
    Rig none(off);
    none.p2_buttons = kL;
    none.Frame(kBow);
    none.Frame(kBow);
    CHECK(none.Poll(kL | kZR, stick) == (kL | kZR));
    CHECK_FALSE(none.live.TheSession().Active());

    Rig r;
    r.Frame(kBow);
    CHECK(r.Poll(kL, stick) == 0);
    for (std::uint32_t i = 0; i < kStalePolls; i++) r.Poll(kL, stick);
    CHECK(r.Poll(kL, stick) == kL);   // (a load, the title: the pad is the pad's)
    r.Frame(kBow);
    CHECK(r.Poll(0, stick) == 0);

    // the second player leaves: everything is as with one player again
    Rig left;
    left.p2_buttons = kL;
    left.Frame(kBow);
    left.Frame(kBow);
    left.in.local = false;
    left.Frame(kBow);
    CHECK_FALSE(left.live.TheSession().Active());
    CHECK(left.Poll(kL, stick) == kL);
}

TEST_CASE("quick swap live: with only F2 on, player 2 opens the shared whole-window carousel as player 1 does") {
    Switches sw;
    sw.half = sw.owner = sw.per_seat = sw.prompt_owner = false;
    Rig r(sw);
    std::int32_t stick[4] = {-9000, 0, 0, 0};
    r.Frame(kBow);
    CHECK(r.Poll(kL, stick) == kL);   // (player 1: no wait at all)
    r.Poll(0, stick);
    r.Frame(kBow);
    r.p2_buttons = kR, r.p2_stick[0] = 30000;
    r.Frame(kBow);
    bool skip = true;
    CHECK(r.Poll(0, stick, &skip) == kR);   // (hers, at once)
    CHECK_FALSE(skip);                      // (the menu merge runs as before: both sticks)
    CHECK(stick[0] == -9000);
    CHECK_FALSE(r.live.FitsNow());
    CHECK_FALSE(r.live.FitFor(kUnknown, kSide, true, CoopLocalHud::FitMode::Keep, true));
}

TEST_CASE("quick swap live: the pause menu is not a carousel, and its opener's Items page is theirs") {
    Rig r(PerSeat());
    std::int32_t stick[4] = {};
    r.Frame(kBow);
    r.in.can_start = false, r.in.menu_up = true, r.in.world_stopped = true, r.in.menu_by = 1;   // (player 2 pressed plus)
    r.p2_buttons = kL;   // (she flips a page)
    const Live::Out o = r.Frame(kBow);
    CHECK_FALSE(o.session.started);
    CHECK(r.Poll(kL, stick) == kL);   // (player 1's L flips pages too: not held back in a menu)
    CHECK_FALSE(r.live.FitsNow());
    r.Frame(kSling);   // (she assigns in the Items page)
    CHECK(r.live.ItemOf(1) == kSling);
    CHECK(r.live.ItemOf(0) == kBow);
}

TEST_CASE("quick swap live: the opt-in switch keeps the views split under a carousel") {
    Rig plain;
    plain.p2_buttons = kL;
    CHECK_FALSE(plain.Frame(kBow).keeps_split);
    Switches sw;
    sw.stay_split = true;
    Rig r(sw);
    CHECK_FALSE(r.Frame(kBow).keeps_split);
    r.p2_buttons = kL;
    CHECK(r.Frame(kBow).keeps_split);
}

// ---- review B1 / B2, as whole-of-it cases ----
TEST_CASE("review B2: player 2 holds L with nothing opening, then the game hitches: player 1's pad stays his") {
    Rig r;
    std::int32_t stick[4] = {-20000, 0, 0, 0};
    r.Frame();
    r.p2_buttons = kL | kA | kZR, r.p2_stick[0] = 25000;
    bool expired = false;
    Live::Out o = r.Frame();
    CHECK(o.session.started);
    for (int i = 0; i < 100; i++) {   // (the game opens nothing: a kid save, a state with no quick select)
        o = r.Frame();
        expired = expired || o.session.expired;
        const std::uint64_t got = r.Poll(kB, stick);
        CHECK((got & ~kL) == kB);   // (at most her L, never her A or ZR)
        CHECK(stick[0] == -20000);
    }
    CHECK(expired);
    CHECK_FALSE(r.live.TheSession().Active());   // armed timed out
    CHECK(r.Poll(kB, stick) == kB);              // her L is not put in any more
    // one hitch: no view built, no backdrop
    r.in.world_stopped = true, r.in.can_start = false, r.hitch = true;
    for (int i = 0; i < 10; i++) {
        o = r.Frame();
        CHECK_FALSE(o.session.opened);
        CHECK(r.Poll(kB, stick) == kB);
        CHECK(stick[0] == -20000);
    }
    r.in.world_stopped = false, r.in.can_start = true, r.hitch = false;
    r.Frame();
    // player 1 opens his own while she still holds hers
    CHECK(r.Poll(kR, stick) == 0);
    o = r.Frame();
    CHECK(o.session.started);
    CHECK(o.session.owner == 0);
    r.Frame();
    CHECK(r.Poll(kR, stick) == kR);
}

TEST_CASE("review B2: a hitch right after her press (still armed) gives controller 0 her L and nothing else") {
    Rig r(Strict());   // (the backdrop rule, LICHII_COOP_LOCAL_QS_BACKDROP=1)
    std::int32_t stick[4] = {-20000, 0, 0, 0};
    r.Frame();
    r.p2_buttons = kL | kA, r.p2_stick[0] = 25000;
    r.Frame();
    r.Frame();
    r.in.world_stopped = true, r.in.can_start = false, r.hitch = true;
    for (int i = 0; i < 5; i++) {
        const Live::Out o = r.Frame();
        CHECK_FALSE(o.session.opened);
        CHECK_FALSE(r.live.Now().lock);
        CHECK(r.Poll(0, stick) == kL);
        CHECK(stick[0] == -20000);
    }
    // round 3's default (the gap alone with her L held): it opens
    Switches old;
    old.backdrop = false;
    Rig t(old);
    t.Frame();
    t.p2_buttons = kL;
    t.Frame();
    t.in.world_stopped = true, t.in.can_start = false, t.hitch = true;
    CHECK(t.Frame().session.opened);
}

TEST_CASE("review B2: the game closes her carousel while she holds L (Back): the first world frames read player 1's pad") {
    Rig r;
    std::int32_t stick[4] = {-20000, 0, 0, 0};
    r.Frame();
    r.p2_buttons = kL, r.p2_stick[0] = 25000;
    r.Frame();
    r.Frame();
    r.in.world_stopped = true, r.in.can_start = false;
    REQUIRE(r.Frame().session.opened);
    r.p2_buttons = kL | kB;   // (Back; she keeps L and her stick)
    r.Frame();
    r.in.world_stopped = false, r.in.can_start = true;
    const Live::Out o = r.Frame();   // (the calc frame that sees the world again)
    CHECK(o.session.closed);
    for (std::uint32_t i = 0; i < kTailFrames + 40; i++) {
        stick[0] = -20000;
        CHECK(r.Poll(kA, stick) == kA);   // (not her B, not her L, not her stick)
        CHECK(stick[0] == -20000);
        r.Frame();
    }
    CHECK_FALSE(r.live.TheSession().Active());   // (ended after the fade though she still holds L)
    // player 1 can open his own at once
    CHECK(r.Poll(kL, stick) == 0);
    r.Frame();
    r.Frame();
    CHECK(r.Poll(kL, stick) == kL);
}

TEST_CASE("review B1: as delivered the item is shared: no pick of ours, no write, and no item button is ever held back") {
    Rig r;   // (the default switches)
    std::int32_t stick[4] = {};
    r.Frame(kBow);
    CHECK_FALSE(r.live.ItemOf(0));
    CHECK_FALSE(r.live.ItemOf(1));
    // she picks the hammer in her carousel: the one value is the hammer for both
    r.p2_buttons = kL;
    r.Frame(kBow);
    r.Frame(kBow);
    r.in.world_stopped = true, r.in.can_start = false;
    r.Frame(kBow);
    r.Frame(kHammer);
    CHECK_FALSE(r.last.write);
    r.p2_buttons = 0;
    r.Frame(kHammer);
    r.in.world_stopped = false, r.in.can_start = true;
    for (std::uint32_t i = 0; i <= kTailFrames + 1; i++) r.Frame(kHammer);
    CHECK_FALSE(r.live.ItemOf(1));   // (her HUD icon reads the game's value)
    // she aims; his item button works on every poll, and nothing is written
    r.p2_buttons = kItemButton;
    int dead = 0, writes = 0;
    for (int i = 0; i < 300; i++) {
        if ((r.Poll(kItemButton, stick) & kItemButton) == 0) dead++;
        r.Frame(kHammer);
        if (r.last.write) writes++;
        if ((r.Poll(kItemButton, stick) & kItemButton) == 0) dead++;
    }
    CHECK(dead == 0);
    CHECK(writes == 0);
    CHECK(r.live.Now().p1_item);
    // each takes a turn: still no write
    r.p2_buttons = 0;
    r.Poll(0, stick);
    r.Frame(kHammer);
    r.Poll(kItemButton, stick);
    r.Frame(kHammer);
    CHECK_FALSE(r.last.write);
    r.p2_buttons = kItemButton;
    r.Poll(0, stick);
    r.Frame(kHammer);
    CHECK_FALSE(r.last.write);
}

TEST_CASE("review B2: an L or R that opened nothing moves no prompt and says why in the log") {
    Rig r;
    r.Frame();
    r.p2_buttons = kL;
    std::string said;
    for (std::uint32_t i = 0; i < kArmedFitFrames + 5; i++)
        for (const std::string& note : r.Frame().notes) said += note + "|";
    CHECK(said.find("nothing opened for player 2") != std::string::npos);
    CHECK(said.find("is gone") == std::string::npos);
    CHECK_FALSE(r.live.TheSession().Active());
    CHECK_FALSE(r.live.FitsNow());
    CHECK_FALSE(r.live.FitFor(kUnknown, kSide, true, CoopLocalHud::FitMode::Keep, true));
    CHECK_FALSE(r.live.FitFor(kActionGuide, kSide, true, CoopLocalHud::FitMode::Keep, true));   // (still player 1's)
}

// ---- round 3 (round3-items) ----
TEST_CASE("round 3: with no backdrop seen, a stopped world under her held L is her carousel, and only her pad moves it") {
    Rig r;   // (the default switches: the backdrop is not needed)
    std::int32_t stick[4] = {-20000, 0, 0, 0};
    r.Frame();
    r.p2_buttons = kL, r.p2_stick[0] = 25000;
    std::string said;
    for (const std::string& n : r.Frame().notes) said += n + "|";
    r.Frame();
    // the game opens it: the world stops, its backdrop canvas is not seen at the HUD site (round saa2)
    r.in.world_stopped = true, r.in.can_start = false, r.hitch = true;
    const Live::Out o = r.Frame();
    for (const std::string& n : o.notes) said += n + "|";
    CHECK(o.session.opened);
    CHECK(said.find("open for player 2") != std::string::npos);
    CHECK(r.live.Now().lock);
    bool skip = false;
    CHECK(r.Poll(kA | kR, stick, &skip) == kL);   // (player 1's A and R: nothing; her L keeps it open)
    CHECK(skip);                                   // (no menu merge: the other stick cannot move it)
    CHECK(stick[0] == 25000);
    // it stays open (and hers) for as long as she holds L and the world is stopped, past the armed limit
    for (std::uint32_t i = 0; i < kArmedFitFrames + 10; i++) {
        const Live::Out k = r.Frame();
        CHECK_FALSE(k.session.expired);
    }
    CHECK(r.live.TheSession().Lock());
    CHECK(r.live.FitsNow());
    // she lets go: closing at once, nothing of hers goes to controller 0
    r.p2_buttons = kA;
    r.Frame();
    stick[0] = -20000;
    CHECK(r.Poll(kB, stick) == kB);
    CHECK(stick[0] == -20000);
    // the strict rule (the off-switch) is round 2's: it never opens without the backdrop and runs out
    Rig s(Strict());
    s.Frame();
    s.p2_buttons = kL;
    s.Frame();
    s.Frame();
    s.in.world_stopped = true, s.in.can_start = false, s.hitch = true;
    bool expired = false, opened = false;
    for (std::uint32_t i = 0; i < kArmedFitFrames + 5; i++) {
        const Live::Out k = s.Frame();
        expired = expired || k.session.expired;
        opened = opened || k.session.opened;
    }
    CHECK(expired);
    CHECK_FALSE(opened);
}

TEST_CASE("round 3 prompts: an unnamed screen that comes up after her item press is drawn in her half") {
    Switches f6b;
    f6b.prompt_window = false;   // (RC2: F6b is F6c's off-switch)
    Rig r(f6b);
    r.in.frame = 100;
    r.Frame();
    r.p2_buttons = kItemButton;   // (she aims the bow with no arrows)
    r.in.frame = 101;
    r.Frame();
    CHECK(r.live.Fresh(103));   // (it came up 2 frames after her press)
    const auto f = r.live.FitFor(kUnknown2, kSide, true, CoopLocalHud::FitMode::Keep, true, 103);
    REQUIRE(f);
    CHECK(Land(*f, 0, 0, 1920, 1080).x > 960.0);   // (her half)
    // up before her press (it was there already), too late after it, not drawn now: the caller's rule
    CHECK_FALSE(r.live.Fresh(99));
    CHECK_FALSE(r.live.Fresh(101 + 91));
    CHECK_FALSE(r.live.Fresh(std::nullopt));
    CHECK_FALSE(r.live.FitFor(kUnknown2, kSide, true, CoopLocalHud::FitMode::Keep, true, 99));
    // a HUD screen of the table is never taken by this rule
    CHECK_FALSE(r.live.FitFor(kPlayerStatus, kSide, true, CoopLocalHud::FitMode::Keep, true, 103));
    // the whole picture: the caller's rule
    CHECK_FALSE(r.live.FitFor(kUnknown2, kSide, false, CoopLocalHud::FitMode::Keep, true, 103));
    // player 1 presses his item button later: player 1's again
    std::int32_t stick[4] = {};
    r.p2_buttons = 0;
    r.Poll(kItemButton, stick);
    r.in.frame = 110;
    r.Frame();
    CHECK_FALSE(r.live.Fresh(111));
    CHECK_FALSE(r.live.FitFor(kUnknown2, kSide, true, CoopLocalHud::FitMode::Keep, true, 111));
    // the switch off
    Switches off;
    off.prompt_fresh = false, off.prompt_window = false;
    Rig o(off);
    o.in.frame = 5;
    o.Frame();
    o.p2_buttons = kItemButton;
    o.in.frame = 6;
    o.Frame();
    CHECK_FALSE(o.live.Fresh(7));
    CHECK_FALSE(o.live.FitFor(kUnknown2, kSide, true, CoopLocalHud::FitMode::Keep, true, 7));
}

TEST_CASE("RC2 prompts F6c: the switches") {
    const auto env = [](const char* name, const char* value) {
        return Switches::FromEnv([=](const char* n) -> const char* { return std::strcmp(n, name) == 0 ? value : nullptr; });
    };
    CHECK(Switches{}.prompt_window);
    CHECK(Switches{}.prompt_window_frames == 120);
    CHECK(env("X", "1").prompt_window);
    CHECK_FALSE(env("LICHII_COOP_LOCAL_PROMPT_WINDOW", "0").prompt_window);
    CHECK(env("LICHII_COOP_LOCAL_PROMPT_WINDOW_FRAMES", "45").prompt_window_frames == 45);
    CHECK(env("LICHII_COOP_LOCAL_PROMPT_WINDOW_FRAMES", "5").prompt_window_frames == 10);
}

TEST_CASE("RC2 prompts F6c: every unnamed screen goes to her half for the window after her item press") {
    Rig r;
    r.in.frame = 100;
    r.Frame();
    CHECK_FALSE(r.live.InWindow());   // (no press yet)
    r.p2_buttons = kItemButton;       // (she aims the bow with no arrows)
    r.in.frame = 101;
    const Live::Out o = r.Frame();
    CHECK(r.live.InWindow());
    bool said = false;
    for (const auto& n : o.notes) said = said || n.find("unnamed screens go to their half") != std::string::npos;
    CHECK(said);
    // a screen drawn since long before her press (the HUD site notes every canvas every frame) still moves
    CHECK(r.live.Fresh(3));
    auto f = r.live.FitFor(kUnknown2, kSide, true, CoopLocalHud::FitMode::Keep, true, 3);
    REQUIRE(f);
    CHECK(Land(*f, 0, 0, 1920, 1080).x > 960.0);
    // not drawn now, a HUD table screen, the whole picture: the caller's rule
    CHECK_FALSE(r.live.Fresh(std::nullopt));
    CHECK_FALSE(r.live.FitFor(kPlayerStatus, kSide, true, CoopLocalHud::FitMode::Keep, true, 3));
    CHECK_FALSE(r.live.FitFor(kUnknown2, kSide, false, CoopLocalHud::FitMode::Keep, true, 3));
    // she holds the button: no second note; still in the window 120 frames on, out after
    r.in.frame = 221;
    const Live::Out held = r.Frame();
    for (const auto& n : held.notes) CHECK(n.find("unnamed screens") == std::string::npos);
    CHECK(r.live.InWindow());
    r.in.frame = 222;
    r.Frame();
    CHECK_FALSE(r.live.InWindow());
    CHECK_FALSE(r.live.FitFor(kUnknown2, kSide, true, CoopLocalHud::FitMode::Keep, true, 3));
}

TEST_CASE("RC2 prompts F6c: player 1's A or item press ends her window at once") {
    std::int32_t stick[4] = {};
    for (const std::uint64_t his : {kA, kItemButton}) {
        Rig r;
        r.in.frame = 10;
        r.Frame();
        r.p2_buttons = kItemButton;
        r.in.frame = 11;
        r.Frame();
        CHECK(r.live.InWindow());
        r.p2_buttons = 0;
        r.Poll(his, stick);   // (his A: a talk or a chest; his item: his own prompt)
        r.in.frame = 12;
        r.Frame();
        CHECK_FALSE(r.live.InWindow());
        CHECK_FALSE(r.live.FitFor(kUnknown2, kSide, true, CoopLocalHud::FitMode::Keep, true, 3));
    }
    // his A BEFORE her press does not stop it
    Rig q;
    q.Poll(kA, stick);
    q.in.frame = 20;
    q.Frame();
    q.Poll(0, stick);
    q.in.frame = 21;
    q.Frame();
    q.p2_buttons = kItemButton;
    q.in.frame = 22;
    q.Frame();
    CHECK(q.live.InWindow());
}

TEST_CASE("RC2 prompts F6c: off, F6b's rule is back") {
    Switches off;
    off.prompt_window = false;
    Rig r(off);
    r.in.frame = 100;
    r.Frame();
    r.p2_buttons = kItemButton;
    r.in.frame = 101;
    r.Frame();
    CHECK_FALSE(r.live.InWindow());
    CHECK_FALSE(r.live.Fresh(3));     // (drawn since before her press)
    CHECK(r.live.Fresh(103));
}

}  // namespace
