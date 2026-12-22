// Tests for split screen's quick swap wait after a load (lichii/hook/coop_local_qs_settle.h): no carousel on the whole
// picture while the split comes back, a press held through the wait opens the player's own carousel in their half, and
// a carousel nobody owns is not worked by the other player's pad. Bug #6, round saa9. Credit: ChaoticSPARTAN1.
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_moments.h"
#include "coop_local_qs_settle.h"
#include "coop_local_quickswap.h"

namespace {

namespace QS = CoopLocalQuickSwap;
namespace M = CoopLocalMoments;
using CoopLocalQsSettle::In;
using CoopLocalQsSettle::Live;
using CoopLocalQsSettle::LoadLike;
using CoopLocalQsSettle::Runs;
using CoopLocalQsSettle::Switches;

constexpr std::uint64_t kA = 1ull << 0, kB = 1ull << 1, kL = QS::kL, kR = QS::kR, kPlus = QS::kPlus;

Switches Env(const std::map<std::string, std::string>& env) {
    return Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}
Switches All() { return Switches{true, true, true}; }

bool Has(const std::vector<std::string>& notes, const std::string& part) {
    for (const std::string& n : notes)
        if (n.find(part) != std::string::npos) return true;
    return false;
}

// Every quick swap switch off (its rollback): it never publishes, so its guard is never true.
QS::Switches QsAllOff() {
    QS::Switches q;
    q.p2_open = false, q.half = false, q.owner = false, q.per_seat = false, q.prompt_owner = false;
    return q;
}

In LoadIn(bool load, bool guard = false) {
    In in;
    in.local = true, in.load = load, in.guard = guard, in.why = "an extra player is not in play yet";
    return in;
}

}  // namespace

TEST_CASE("qs settle: every part is on unless set to 0, and the main switch takes the others with it") {
    const Switches d = Env({});
    CHECK(d.on);
    CHECK(d.late);
    CHECK(d.owner);
    const Switches off = Env({{"LICHII_COOP_LOCAL_QS_SETTLE", "0"}});
    CHECK_FALSE(off.on);
    CHECK_FALSE(off.late);
    CHECK_FALSE(off.owner);
    const Switches late = Env({{"LICHII_COOP_LOCAL_QS_SETTLE_LATE", "0"}});
    CHECK(late.on);
    CHECK_FALSE(late.late);
    CHECK(late.owner);
    const Switches owner = Env({{"LICHII_COOP_LOCAL_QS_SETTLE_OWNER", "0"}});
    CHECK(owner.on);
    CHECK(owner.late);
    CHECK_FALSE(owner.owner);
    CHECK(d.cap);
    CHECK(d.cap_ms == 8000);
    CHECK_FALSE(off.cap);
    const Switches cap = Env({{"LICHII_COOP_LOCAL_QS_SETTLE_CAP", "0"}});
    CHECK(cap.on);
    CHECK(cap.late);
    CHECK(cap.owner);
    CHECK_FALSE(cap.cap);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SETTLE", "1"}}).on);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SETTLE", ""}}).on);
}

TEST_CASE("qs settle: only the three load moments with a Link in play wait") {
    CHECK(LoadLike(M::Why::scene));
    CHECK(LoadLike(M::Why::joining));
    CHECK(LoadLike(M::Why::settle));
    CHECK_FALSE(LoadLike(M::Why::split));
    CHECK_FALSE(LoadLike(M::Why::menu));
    CHECK_FALSE(LoadLike(M::Why::event));
    CHECK_FALSE(LoadLike(M::Why::no_link));   // (the title and file select keep their L / R)
    CHECK_FALSE(LoadLike(M::Why::load));
    CHECK_FALSE(LoadLike(M::Why::p1_down));
}

TEST_CASE("qs settle: the wait starts with a load moment and lasts until the quick swap's guard is back") {
    Live s(All());
    CHECK_FALSE(s.Step(LoadIn(false)).wait);
    CHECK_FALSE(s.Waiting(false));
    const auto o = s.Step(LoadIn(true, true));   // (the first frame: the guard may still be the split's)
    CHECK(o.wait);
    CHECK(o.began);
    CHECK(Has(o.notes, "waits until the split is back (an extra player is not in play yet)"));
    CHECK(s.Waiting(true));    // (a load moment itself always waits, whatever the guard says)
    CHECK(s.Waiting(false));
    CHECK(s.Step(LoadIn(true)).wait);
    // the split is back, the guard not yet: still waiting (no frame lets a press through)
    CHECK(s.Step(LoadIn(false, false)).wait);
    CHECK(s.Waiting(false));
    CHECK_FALSE(s.Waiting(true));   // (the input thread sees the guard as soon as it is published)
    const auto e = s.Step(LoadIn(false, true));
    CHECK_FALSE(e.wait);
    CHECK(e.ended);
    CHECK(Has(e.notes, "the wait is over (the split is back)"));
    CHECK_FALSE(s.Waiting(false));
}

TEST_CASE("qs settle: a pause or minus press, a cutscene or another screen ends the wait at once") {
    Live s(All());
    s.Step(LoadIn(true));
    In p = LoadIn(true);
    p.other = true;
    const auto o = s.Step(p);
    CHECK_FALSE(o.wait);
    CHECK(o.ended);
    CHECK(Has(o.notes, "a pause, a menu or a cutscene"));
    CHECK_FALSE(s.Waiting(false));
    CHECK(s.P1(kL | kPlus, false) == (kL | kPlus));   // (the pause screen's own L / R pages)
    CHECK(s.Word(kR, false) == kR);
}

TEST_CASE("qs settle: no local co-op or the switch off: never a wait") {
    Live s(All());
    In in = LoadIn(true);
    in.local = false;
    CHECK_FALSE(s.Step(in).wait);
    CHECK(s.Word(kL, false) == kL);
    Live off(Env({{"LICHII_COOP_LOCAL_QS_SETTLE", "0"}}));
    CHECK_FALSE(off.Step(LoadIn(true)).wait);
    CHECK(off.P1(kL, false) == kL);
    CHECK(off.Word(kL | kR, false) == (kL | kR));
    CHECK(off.Extra(kL) == kL);
}

TEST_CASE("qs settle: the wait runs only with the quick swap running (every quick swap switch off: no wait, as before)") {
    CHECK(Runs(true, QS::Switches{}));
    CHECK_FALSE(Runs(false, QS::Switches{}));
    CHECK_FALSE(Runs(true, QsAllOff()));
    QS::Switches one = QsAllOff();
    one.p2_open = true;
    CHECK(Runs(true, one));
    QS::Switches seat = QsAllOff();
    seat.per_seat = true;   // (LICHII_COOP_LOCAL_ITEM_PER_SEAT=1 alone)
    CHECK(Runs(true, seat));
}

TEST_CASE("qs settle: S4 ends a wait that lasts too long, and no new one starts until that load moment is over") {
    Live s(All());
    In in = LoadIn(true);
    in.now_ms = 1000;
    CHECK(s.Step(in).began);
    in.now_ms = 1000 + 7999;
    CHECK(s.Step(in).wait);
    CHECK(s.P1(kL, false) == 0);
    in.now_ms = 1000 + 8000;
    const auto o = s.Step(in);
    CHECK_FALSE(o.wait);
    CHECK(o.ended);
    CHECK(o.capped);
    CHECK(Has(o.notes, "the wait is over (the split is not back after 8000 ms: L and R go to the game as before"));
    CHECK_FALSE(s.Waiting(false));
    CHECK(s.P1(kL, false) == kL);
    CHECK(s.Word(kR, false) == kR);
    in.now_ms = 30000;
    CHECK_FALSE(s.Step(in).wait);   // (the same load moment: no new wait)
    CHECK_FALSE(s.Waiting(false));
    In split = LoadIn(false, true);
    split.now_ms = 31000;
    CHECK_FALSE(s.Step(split).wait);
    In next = LoadIn(true);          // (the next door: a new wait)
    next.now_ms = 40000;
    CHECK(s.Step(next).began);
    // after the split is back but with no guard yet (the wait's tail), the cap ends it as well
    Live t(All());
    In a = LoadIn(true);
    a.now_ms = 0;
    t.Step(a);
    In b = LoadIn(false, false);
    b.now_ms = 8000;
    CHECK(t.Step(b).capped);
    b.now_ms = 9000;
    CHECK_FALSE(t.Step(b).wait);
    // S4 off: as long as the load moment lasts
    Live off(Env({{"LICHII_COOP_LOCAL_QS_SETTLE_CAP", "0"}}));
    In c = LoadIn(true);
    off.Step(c);
    c.now_ms = 60000;
    CHECK(off.Step(c).wait);
    CHECK(off.P1(kL, false) == 0);
}

TEST_CASE("qs settle: while waiting no L or R reaches the game, and nothing else is touched") {
    Live s(All());
    s.Step(LoadIn(true));
    CHECK(s.P1(kL | kA, false) == kA);
    CHECK(s.Word(kL | kR | kB, false) == kB);
    CHECK(s.Extra(kR | kA) == kA);   // (S2: the session sees her hold as not held)
    Live late(Env({{"LICHII_COOP_LOCAL_QS_SETTLE_LATE", "0"}}));
    late.Step(LoadIn(true));
    CHECK(late.P1(kL | kA, false) == (kL | kA));   // (left for the quick swap's own read, a stale hold after)
    CHECK(late.Extra(kR) == kR);
    CHECK(late.Word(kL | kA, false) == kA);         // (but the game never gets it)
}

TEST_CASE("qs settle: the calc thread stopped stepping (a long load): nothing is held back") {
    Live s(All());
    s.Step(LoadIn(true));
    for (std::uint32_t i = 0; i < CoopLocalQuickSwap::kStalePolls; i++) CHECK(s.P1(kL, false) == 0);
    CHECK(s.P1(kL, false) == kL);
    CHECK(s.Word(kR, false) == kR);
    s.Step(LoadIn(true));   // (it steps again: the wait is back)
    CHECK(s.P1(kL, false) == 0);
}

TEST_CASE("qs settle: the presses held back are counted per player in the log") {
    Live s(All());
    s.Step(LoadIn(true));
    s.P1(kL, false), s.P1(kL, false), s.P1(0, false), s.P1(kR, false);   // (two presses)
    CHECK(s.Pad(1, true, kL | kA) == kA);   // (player 2 holds L over two frames: one press)
    s.Step(LoadIn(true));
    CHECK(s.Pad(1, true, kL | kA) == kA);
    CHECK(s.Pad(2, true, kR) == 0);       // (a third seat, if there is one)
    s.Step(LoadIn(true));
    s.Pad(2, false, kR);                  // (not read: not a press)
    CHECK(s.Pad(0, true, kL) == 0);       // (seat 0 is player 1's: counted on the input thread, not here)
    CHECK(s.Pad(CoopLocalQsSettle::kSeats, true, kL) == 0);
    const auto e = s.Step(LoadIn(false, true));
    CHECK(Has(e.notes, "presses held back: player 1 2, player 2 1, player 3 1"));
    s.Step(LoadIn(true));
    CHECK(Has(s.Step(LoadIn(false, true)).notes, "presses held back: none"));
}

TEST_CASE("qs settle: S3 leaves the merge out only for player 1's own carousel with no session") {
    Live s(All());
    In in = LoadIn(false, true);
    s.Step(in);
    CHECK(s.NoMerge(kL, -1, true));
    CHECK(s.NoMerge(kR | kA, -1, true));
    CHECK_FALSE(s.NoMerge(kA, -1, true));    // (no L / R held: a pause or a hitch, the merge as before)
    CHECK_FALSE(s.NoMerge(kL, 0, true));     // (a session: the quick swap's own owner rule)
    CHECK_FALSE(s.NoMerge(kL, 1, true));
    CHECK_FALSE(s.NoMerge(kL, -1, false));   // (no merge anyway)
    In screen = in;
    screen.screen = true;                    // (the pause screen, a system menu, a fade)
    s.Step(screen);
    CHECK_FALSE(s.NoMerge(kL, -1, true));
    In press = in;
    press.other = true;                      // (plus or minus pressed, a cutscene)
    s.Step(press);
    CHECK_FALSE(s.NoMerge(kL, -1, true));
    In rule = in;
    rule.owner_rule = false;                 // (LICHII_COOP_LOCAL_QS_OWNER=0: anyone works a carousel)
    s.Step(rule);
    CHECK_FALSE(s.NoMerge(kL, -1, true));
    In solo = in;
    solo.local = false;
    s.Step(solo);
    CHECK_FALSE(s.NoMerge(kL, -1, true));
    Live off(Env({{"LICHII_COOP_LOCAL_QS_SETTLE_OWNER", "0"}}));
    off.Step(in);
    CHECK_FALSE(off.NoMerge(kL, -1, true));
    s.Step(in);
    CHECK(s.NoMerge(kL, -1, true));
    CHECK(Has(s.Step(in).notes, "the other players' pads are not merged in"));
    CHECK(s.Step(in).notes.empty());   // (said once per stretch)
}

// ---- The whole of it: Game::See's order and Game::MenuMerge's, with the game's own carousel --------------------------
// The game opens its carousel while controller 0 holds L or R, stops the world under it (a menu moment), and closes it
// on B. Each calc frame: the wait steps (on last frame's moments), the quick swap steps, the moments step, the HUD fit,
// the quick swap publishes. Two pad polls between calc frames.
namespace {
struct Sim {
    explicit Sim(Switches s = Switches{true, true, true}, QS::Switches q = {}) : qs(q), settle(s) {}
    QS::Live qs;
    Live settle;
    M::Watch watch;
    M::Out moments;
    bool hud_on = true, merge_on = false;
    bool carousel = false, b_latch = false, pause = false;
    std::uint64_t frame = 0;
    std::string scene = "Kokiri Forest";
    bool p2_live = true;
    std::uint64_t p1 = 0, p2 = 0;
    int whole_frames = 0;     // a carousel up but drawn with the game's whole-picture matrices (the bug's still)
    int whole_polls = 0;      // a pad poll that left the game's carousel up with no fit of ours in (any one frame)
    int fitted_frames = 0;    // a carousel up in its opener's half
    int closed_by_b = 0;      // a carousel the game closed for a B on controller 0
    int fit_owner = -1;
    float fit_tx = 0.0f;
    std::vector<std::string> notes;

    void Poll() {
        const QS::Snapshot snap = qs.Now();
        std::uint64_t w = settle.P1(p1, snap.guard);
        std::int32_t stick[4] = {};
        bool alone = false;
        w = qs.OnPad(w, stick, [this](int k, std::uint64_t* b, std::int32_t* s) {
            if (k != 1) return false;
            *b = p2;
            std::memset(s, 0, 4 * sizeof(std::int32_t));
            return true;
        }, &alone);
        if (!(alone || !merge_on || settle.NoMerge(w, snap.owner, true))) w |= p2;   // (CoopLocalMenuMerge::Merge)
        w = settle.Word(w, snap.guard);
        // the game
        const bool held = (w & QS::kOpenButtons) != 0;
        if (!held) b_latch = false;
        if (carousel && (w & kB) != 0) b_latch = true, closed_by_b++;
        carousel = held && !b_latch;
        if (carousel && !qs.FitsNow()) whole_polls++;
    }
    void Frame() {
        frame++;
        QS::Live::In qi;
        qi.local = true;
        qi.world_stopped = carousel, qi.backdrop = carousel, qi.menu_up = carousel;
        qi.stop = pause;
        qi.can_start = hud_on && !qi.menu_up && !qi.stop && !qi.world_stopped;
        qi.frame = frame;
        qi.extra[0].there = true, qi.extra[0].buttons = p2, qi.in_play[0] = p2_live;
        In si;
        si.local = Runs(qi.local, qs.Switch());   // (as Game::See)
        si.now_ms = static_cast<std::int64_t>(frame) * 1000 / 60;
        si.load = moments.whole && LoadLike(moments.why);
        si.why = M::Text(moments.why);
        si.other = qi.stop;
        si.guard = qs.Now().guard;
        si.owner_rule = qs.Switch().owner;
        const auto so = settle.Step(si);
        notes.insert(notes.end(), so.notes.begin(), so.notes.end());
        qi.extra[0].buttons = settle.Pad(1, qi.extra[0].there, qi.extra[0].buttons);   // (as Game::See's pad loop)
        Poll();   // (the input thread runs while the calc thread steps)
        const auto qo = qs.Step(qi);
        notes.insert(notes.end(), qo.notes.begin(), qo.notes.end());
        Poll();
        M::In mi;
        mi.views = true, mi.game = true, mi.menu = carousel || pause, mi.scene = scene, mi.players_live = p2_live;
        mi.first = std::array<float, 3>{1.0f, 2.0f, 3.0f};
        moments = watch.Step(mi);
        merge_on = carousel || pause;   // (CoopLocalMenuMerge::MergeNow: a frozen world)
        hud_on = !moments.whole;
        qs.Publish();
        if (carousel && !qs.FitsNow()) whole_frames++;
        if (carousel && qs.FitsNow()) {
            fitted_frames++, fit_owner = qs.TheSession().Owner();
            const auto f = qs.FitFor(0x84c0ac28, QS::ViewsFor(2, CoopLocalLayout::Split::Side, 1920, 1080), hud_on,
                                     CoopLocalHud::FitMode::Keep, true);
            if (f) fit_tx = static_cast<float>(f->tx);
        }
    }
    void Run(int n) {
        for (int i = 0; i < n; i++) Poll(), Poll(), Frame();
    }
    // A door: the new scene, player 2 made again after `joining` frames.
    void Load() {
        scene = scene == "Kokiri Forest" ? "Kokiri Forest 2" : "Kokiri Forest";
        p2_live = false;
    }
    bool Said(const std::string& part) const { return Has(notes, part); }
};

// Round saa9's qsx-p1: the load, player 1 holds L while player 2 is made again, player 2 taps B, then lets the split
// come back with player 1 still holding L.
void Saa9(Sim& s) {
    s.Run(30);   // (split play)
    REQUIRE(s.hud_on);
    s.Load();
    s.Run(8);    // (a new scene, player 1 not settled yet)
    s.p1 = kL;   // (player 1 opens the quick swap)
    s.Run(40);   // (an extra player is not in play yet)
    s.p2 = kB;   // (11:55:34.986 'pad2 b')
    s.Run(3);
    s.p2 = 0;
    s.Run(20);
    s.p2_live = true;
    s.Run(60);   // (settling after a load, then split)
}
}  // namespace

TEST_CASE("qs settle sim: the bug as round saa9 had it (switch off): a whole-screen carousel, closed by player 2's B") {
    Sim s(Env({{"LICHII_COOP_LOCAL_QS_SETTLE", "0"}}));
    Saa9(s);
    CHECK(s.whole_frames > 0);
    CHECK(s.closed_by_b > 0);
    CHECK_FALSE(s.Said("quick swap: player 1 holds L or R"));   // (no session ever started for it)
}

TEST_CASE("qs settle sim: after a load no carousel on the whole picture, player 2's B closes nothing, and the held L opens "
          "player 1's own carousel in his half once the split is back") {
    Sim s;
    Saa9(s);
    CHECK(s.whole_frames == 0);
    CHECK(s.whole_polls == 0);
    CHECK(s.closed_by_b == 0);
    CHECK(s.Said("quick swap: waits until the split is back (a new scene, player 1 not settled yet)"));
    CHECK(s.Said("the wait is over (the split is back), L and R work again; presses held back: player 1 1"));
    CHECK(s.Said("quick swap: player 1 holds L or R: the carousel is theirs, drawn in their half"));
    CHECK(s.Said("quick swap: open for player 1"));
    CHECK(s.carousel);
    CHECK(s.fitted_frames > 0);
    CHECK(s.fit_owner == 0);
    CHECK(s.fit_tx < 0.0f);   // (the left half)
    // player 2's B under player 1's carousel now: the owner rule keeps it his
    s.p2 = kB;
    s.Run(3);
    s.p2 = 0;
    CHECK(s.carousel);
    CHECK(s.closed_by_b == 0);
    s.p1 = 0;
    s.Run(30);
    CHECK_FALSE(s.carousel);
    CHECK(s.Said("carousel is gone"));
    CHECK(s.whole_frames == 0);
    CHECK(s.whole_polls == 0);
}

TEST_CASE("qs settle sim: player 2's L held through the wait opens her own carousel in her half once the split is back") {
    Sim s;
    s.Run(30);
    s.Load();
    s.Run(8);
    s.p2 = kL;
    s.Run(40);
    CHECK_FALSE(s.carousel);
    CHECK_FALSE(s.Said("quick swap: player 2 holds L or R"));
    s.p2_live = true;
    s.Run(60);
    CHECK(s.whole_frames == 0);
    CHECK(s.whole_polls == 0);
    CHECK(s.Said("presses held back: player 2 1"));
    CHECK(s.Said("quick swap: player 2 holds L or R: the carousel is theirs"));
    CHECK(s.carousel);
    CHECK(s.fit_owner == 1);
    CHECK(s.fit_tx > 0.0f);   // (the right half)
}

TEST_CASE("qs settle sim: with S2 off a hold through the wait opens nothing, a new press opens it in the half") {
    Sim s(Env({{"LICHII_COOP_LOCAL_QS_SETTLE_LATE", "0"}}));
    Saa9(s);
    CHECK(s.whole_frames == 0);
    CHECK(s.whole_polls == 0);
    CHECK(s.closed_by_b == 0);
    CHECK_FALSE(s.carousel);
    s.p1 = 0;
    s.Run(5);
    s.p1 = kL;
    s.Run(10);
    CHECK(s.carousel);
    CHECK(s.fit_owner == 0);
    CHECK(s.whole_frames == 0);
    CHECK(s.whole_polls == 0);
}

TEST_CASE("qs settle sim: S3 alone keeps player 2's B off a carousel that has no session") {
    Sim s(Switches{false, false, true});
    Saa9(s);
    CHECK(s.whole_frames > 0);   // (S1 off: the game still opens it whole)
    CHECK(s.closed_by_b == 0);   // (but only player 1's pad works it)
    CHECK(s.Said("the other players' pads are not merged in"));
}

TEST_CASE("qs settle sim: split play is as before: no wait, the carousel in its opener's half from the first frame") {
    Sim s;
    s.Run(30);
    s.p1 = kL;
    s.Run(10);
    CHECK(s.carousel);
    CHECK(s.whole_frames == 0);
    CHECK(s.whole_polls == 0);
    CHECK(s.fit_owner == 0);
    s.p2 = kB;
    s.Run(2);
    CHECK(s.carousel);
    CHECK(s.closed_by_b == 0);
    CHECK_FALSE(s.Said("quick swap: waits"));
}

TEST_CASE("qs settle sim: a pause pressed during the wait gets L and R for its pages") {
    Sim s;
    s.Run(30);
    s.Load();
    s.Run(10);
    REQUIRE(s.settle.Now());
    s.pause = true;   // (plus pressed: the press window, then the pause screen)
    s.Run(1);
    CHECK_FALSE(s.settle.Now());
    CHECK_FALSE(s.settle.Waiting(false));
    CHECK(s.settle.Word(kR, false) == kR);
}

TEST_CASE("qs settle sim: every quick swap switch off (its rollback): no wait, player 1's L opens the carousel as before") {
    Sim s(All(), QsAllOff());
    REQUIRE_FALSE(s.qs.Switch().Any());
    s.Run(30);
    s.Load();
    s.Run(8);
    CHECK_FALSE(s.settle.Now());
    s.Run(40);
    s.p2_live = true;
    s.Run(120);   // (long past settle: the split is back)
    CHECK(s.hud_on);
    CHECK_FALSE(s.settle.Now());
    CHECK_FALSE(s.Said("quick swap: waits"));
    s.p1 = kL;
    s.Run(5);
    CHECK(s.carousel);   // (the game's own carousel, as with the settle switched off)
    // the baseline: the settle switched off, the same quick swap switches
    Sim b(Env({{"LICHII_COOP_LOCAL_QS_SETTLE", "0"}}), QsAllOff());
    b.Run(30);
    b.Load();
    b.Run(48);
    b.p2_live = true;
    b.Run(120);
    b.p1 = kL;
    b.Run(5);
    CHECK(b.carousel);
}

TEST_CASE("qs settle sim: player 2 never made again (joining lasts): after 8000 ms player 1's L reaches the game as before") {
    Sim s;
    s.Run(30);
    s.Load();
    s.Run(60 * 7);   // (7 s: still waiting)
    CHECK(s.settle.Now());
    s.p1 = kL;
    s.Run(5);
    CHECK_FALSE(s.carousel);
    s.p1 = 0;
    s.Run(60 * 2);   // (past 8000 ms)
    CHECK_FALSE(s.settle.Now());
    CHECK(s.Said("the split is not back after 8000 ms"));
    s.p1 = kL;
    s.Run(5);
    CHECK(s.carousel);   // (the game's own, as before the patch)
    // S4 off: nothing for as long as the joining lasts
    Sim off(Env({{"LICHII_COOP_LOCAL_QS_SETTLE_CAP", "0"}}));
    off.Run(30);
    off.Load();
    off.Run(600);
    off.p1 = kL;
    off.Run(5);
    CHECK_FALSE(off.carousel);
    CHECK(off.settle.Now());
}
