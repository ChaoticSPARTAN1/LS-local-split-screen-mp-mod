// Tests for each player's own quick swap (lichii/hook/coop_local_qs_padswap.h, stream rc2r1-quickswap): the switches,
// when controller 0 and hers trade places, that every slot comes back, the module's untraded view of the slots, the
// Link sites, the input nodes under the trade (review B-1), the blurred capture's bit, the probe line, and the hand-over of a waiting press (coop_local_quickswap.h
// SessionIn::next). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_qs_padswap.h"
#include "coop_local_quickswap.h"

namespace {

namespace PS = CoopLocalQsPadSwap;
namespace QS = CoopLocalQuickSwap;

PS::Switches Env(const std::map<std::string, std::string>& env) {
    return PS::Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

// A little guest memory: 8-byte words by address, plus u16 and u32 cells.
struct Mem {
    std::map<std::uint64_t, std::uint64_t> q;
    std::map<std::uint64_t, std::uint32_t> d;
    std::map<std::uint64_t, std::uint16_t> h;
    std::map<std::uint64_t, std::uint8_t> b;
    int writes = 0;
    bool fail_writes = false;
    PS::Read R() {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            if (n == 8) {
                const auto it = q.find(a);
                if (it == q.end()) return false;
                std::memcpy(out, &it->second, 8);
                return true;
            }
            if (n == 4) {
                const auto it = d.find(a);
                if (it == d.end()) return false;
                std::memcpy(out, &it->second, 4);
                return true;
            }
            if (n == 2) {
                const auto it = h.find(a);
                if (it == h.end()) return false;
                std::memcpy(out, &it->second, 2);
                return true;
            }
            if (n == 1) {
                const auto it = b.find(a);
                if (it == b.end()) return false;
                std::memcpy(out, &it->second, 1);
                return true;
            }
            return false;
        };
    }
    PS::Write W() {
        return [this](std::uint64_t a, const void* in, std::size_t n) {
            if (fail_writes) return false;
            writes++;
            if (n == 8) std::memcpy(&q[a], in, 8);
            else if (n == 4) std::memcpy(&d[a], in, 4);
            else if (n == 2) std::memcpy(&h[a], in, 2);
            else if (n == 1) std::memcpy(&b[a], in, 1);
            else return false;
            return true;
        };
    }
};

constexpr std::uint64_t kManager = 0x1000000;
constexpr std::uint64_t kP1Ctl = 0x2000000, kP2Ctl = 0x3000000, kP3Ctl = 0x4000000;
std::uint64_t Slot(std::uint32_t i) { return kManager + CoopLocalInput::ControllerSlot(i); }

Mem Pads() {
    Mem m;
    m.q[Slot(0)] = kP1Ctl, m.q[Slot(1)] = kP2Ctl, m.q[Slot(2)] = kP3Ctl;
    return m;
}

}  // namespace

TEST_CASE("pad swap: every switch is on unless set to 0, and all are off with the no-pause quick swap off") {
    const PS::Switches on = Env({});
    CHECK(on.swap);
    CHECK(on.bg_off);
    CHECK(on.watch_hold);
    CHECK(on.probe);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_PADSWAP", "0"}}).swap);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_PADSWAP", "1"}}).swap);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_BGOFF", "0"}}).bg_off);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_WATCH_HOLD", "0"}}).watch_hold);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_SWAP_PROBE", "0"}}).probe);
    const PS::Switches np_off = Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE", "0"}});
    CHECK_FALSE(np_off.swap);
    CHECK_FALSE(np_off.bg_off);
    CHECK_FALSE(np_off.watch_hold);
    CHECK_FALSE(np_off.probe);
}

TEST_CASE("pad swap: only an extra player's shown carousel in local split play, never a drop") {
    const PS::Switches sw;
    CHECK(PS::Want(sw, true, 1, true, false) == 1);
    CHECK(PS::Want(sw, true, 1, false, false) == -1);   // (armed: the game's open trigger reads controller 0's L / R)
    CHECK(PS::Want(sw, true, -1, true, false) == -1);   // (player 1's own carousel)
    CHECK(PS::Want(sw, false, 1, true, false) == -1);   // (no local split)
    CHECK(PS::Want(sw, true, 1, true, true) == -1);     // (a drop withholds her L / R from controller 0)
    CHECK(PS::Want(sw, true, 4, true, false) == -1);
    PS::Switches off;
    off.swap = false;
    CHECK(PS::Want(off, true, 1, true, false) == -1);
}

TEST_CASE("pad swap: controller 0 is hers while it is on, and both slots come back") {
    Mem m = Pads();
    PS::Swapper s;
    PS::Swapper::Out o = s.Step(1, kManager, m.R(), m.W());
    CHECK(o.began);
    CHECK(s.Active());
    CHECK(m.q[Slot(0)] == kP2Ctl);
    CHECK(m.q[Slot(1)] == kP1Ctl);
    CHECK(m.q[Slot(2)] == kP3Ctl);
    o = s.Step(1, kManager, m.R(), m.W());
    CHECK_FALSE(o.began);
    CHECK_FALSE(o.ended);
    CHECK(s.Frames() == 1);
    o = s.Step(-1, kManager, m.R(), m.W());
    CHECK(o.ended);
    CHECK_FALSE(s.Active());
    CHECK(m.q[Slot(0)] == kP1Ctl);
    CHECK(m.q[Slot(1)] == kP2Ctl);
    // (and again, for the next carousel)
    CHECK(s.Step(1, kManager, m.R(), m.W()).began);
    CHECK(s.Swaps() == 2);
    s.Step(-1, kManager, m.R(), m.W());
    CHECK(m.q[Slot(0)] == kP1Ctl);
}

TEST_CASE("pad swap: player 1's Link reads his own controller and hers hers, whatever the slots hold") {
    Mem m = Pads();
    PS::Swapper s;
    CHECK_FALSE(s.ForLinkSite(0).has_value());   // (not traded: as chosen)
    s.Step(1, kManager, m.R(), m.W());
    REQUIRE(s.ForLinkSite(0).has_value());
    CHECK(*s.ForLinkSite(0) == kP1Ctl);
    CHECK(*s.ForLinkSite(1) == kP2Ctl);
    CHECK_FALSE(s.ForLinkSite(2).has_value());   // (a third player's: as chosen)
    CHECK_FALSE(s.ForLinkSite(-1).has_value());  // (not a local player's)
    CHECK(s.P1Reads() == 2);
    s.Step(-1, kManager, m.R(), m.W());
    CHECK_FALSE(s.ForLinkSite(0).has_value());
}

TEST_CASE("pad swap: under the trade N5 still zeroes HER Link's input nodes, player 1's get his words (review B-1)") {
    namespace NP = CoopLocalQsNoPause;
    using T = PS::TradedNode;
    constexpr std::uint32_t kIdx = CoopLocalInput::kWrapNodeIndexed, kFirst = CoopLocalInput::kWrapNodeFirst;
    // Her carousel (seat 1) is shown, the slots traded, N5 holds seat 1.
    CHECK(PS::ForTradedNode(kIdx, false, 0, 1, false, 1) == T::zero);     // (her Link: its node of controller 0)
    CHECK(PS::ForTradedNode(kFirst, false, 0, 1, false, 1) == T::zero);   // (her Link: its controller 0 node)
    CHECK(PS::ForTradedNode(kIdx, false, 0, 0, true, 1) == T::his_words);
    CHECK(PS::ForTradedNode(kFirst, false, 0, 0, true, 1) == T::his_words);
    // (the carousel's own graph reads her pad by itself: left, whoever its actor seems to be)
    CHECK(PS::ForTradedNode(kIdx, true, 0, 0, false, 1) == T::leave);
    CHECK(PS::ForTradedNode(kIdx, true, 0, 1, false, 1) == T::leave);
    CHECK(PS::ForTradedNode(kIdx, true, 0, 0, true, 1) == T::leave);
    // (a node that names another controller is nobody's own read)
    CHECK(PS::ForTradedNode(kIdx, false, 1, 1, false, 1) == T::leave);
    CHECK(PS::ForTradedNode(kIdx, false, 1, 0, true, 1) == T::leave);
    // (not a local player's node, or another extra player's: left to the caller)
    CHECK(PS::ForTradedNode(kFirst, false, 0, 0, false, 1) == T::leave);
    CHECK(PS::ForTradedNode(kFirst, false, 0, 2, false, 1) == T::leave);
    // (N5 off, no hold seat: her Link is left to the extra-player path, as with N5 off and no trade)
    CHECK(PS::ForTradedNode(kFirst, false, 0, 1, false, -1) == T::leave);
    CHECK(PS::ForTradedNode(kFirst, false, 0, 0, true, -1) == T::his_words);
    // N5's hold is exactly rc2-qs-nopause's own (RC2.1, untraded) for every Link node; the rest is his words or left.
    for (const std::uint32_t wrap : {kIdx, kFirst})
        for (std::uint32_t index = 0; index <= 2; index++)
            for (int player = 0; player <= CoopLocalInput::kMostExtra; player++)
                for (const bool p1 : {false, true})
                    for (int hold = -1; hold <= CoopLocalInput::kMostExtra; hold++) {
                        const bool n5 = NP::ForNode(wrap, false, index, player, p1, hold, hold) == NP::NodeDo::zero;
                        const T got = PS::ForTradedNode(wrap, false, index, player, p1, hold);
                        CHECK((got == T::zero) == n5);
                        if (!n5) CHECK((got == T::his_words) == (p1 && !(wrap == kIdx && index != 0)));
                        CHECK(PS::ForTradedNode(wrap, true, index, player, p1, hold) == T::leave);
                    }
    // The zero compares the node with controller 0 as the game reads it (hers while traded), never the untraded one.
    Mem m = Pads();
    PS::Swapper s;
    s.Step(1, kManager, m.R(), m.W());
    std::uint64_t raw = 0, un = 0;
    CHECK(m.R()(Slot(0), &raw, 8));
    CHECK(s.UnswappedRead(m.R(), Slot(0), &un, 8));
    CHECK(raw == kP2Ctl);
    CHECK(un == kP1Ctl);
    s.Step(-1, kManager, m.R(), m.W());
}

TEST_CASE("pad swap: the module's own reads see the slots untraded") {
    Mem m = Pads();
    PS::Swapper s;
    s.Step(1, kManager, m.R(), m.W());
    const PS::Read raw = m.R();
    const PS::Read un = s.Unswapped(raw);
    std::uint64_t v = 0;
    CHECK(raw(Slot(0), &v, 8));
    CHECK(v == kP2Ctl);   // (the game's)
    CHECK(un(Slot(0), &v, 8));
    CHECK(v == kP1Ctl);   // (the module's)
    CHECK(un(Slot(1), &v, 8));
    CHECK(v == kP2Ctl);
    CHECK(un(Slot(2), &v, 8));
    CHECK(v == kP3Ctl);   // (others as they are)
    CHECK_FALSE(un(0x999, &v, 8));   // (a read that fails, fails)
    s.Step(-1, kManager, m.R(), m.W());
    CHECK(un(Slot(0), &v, 8));
    CHECK(v == kP1Ctl);
}

TEST_CASE("pad swap: a slot the game changed meanwhile ends it, keeps the game's, and gives up for the run") {
    Mem m = Pads();
    PS::Swapper s;
    s.Step(1, kManager, m.R(), m.W());
    m.q[Slot(0)] = 0x5000000;   // (the game put a new controller 0 in)
    const PS::Swapper::Out o = s.Step(1, kManager, m.R(), m.W());
    CHECK(o.ended);
    CHECK(o.gave_up);
    CHECK(m.q[Slot(0)] == 0x5000000);   // (left as the game made it)
    CHECK(m.q[Slot(1)] == kP2Ctl);      // (ours put back)
    CHECK(s.GivenUp());
    CHECK_FALSE(s.Step(1, kManager, m.R(), m.W()).began);
    CHECK_FALSE(s.Active());
}

TEST_CASE("pad swap: a new manager is never written, a missing or equal controller never traded") {
    Mem m = Pads();
    PS::Swapper s;
    s.Step(1, kManager, m.R(), m.W());
    const int before = m.writes;
    const PS::Swapper::Out o = s.Step(1, kManager + 0x10000, m.R(), m.W());   // (a new manager: a reload)
    CHECK(o.ended);
    CHECK(m.writes == before);
    CHECK_FALSE(s.Active());

    Mem n = Pads();
    n.q[Slot(1)] = 0;
    PS::Swapper t;
    CHECK_FALSE(t.Step(1, kManager, n.R(), n.W()).began);
    CHECK(n.q[Slot(0)] == kP1Ctl);
    n.q[Slot(1)] = kP1Ctl;
    CHECK_FALSE(t.Step(1, kManager, n.R(), n.W()).began);
    CHECK_FALSE(t.Step(1, 0, n.R(), n.W()).began);
}

TEST_CASE("pad swap: slots that cannot be written leave nothing traded") {
    Mem m = Pads();
    m.fail_writes = true;
    PS::Swapper s;
    const PS::Swapper::Out o = s.Step(1, kManager, m.R(), m.W());
    CHECK_FALSE(o.began);
    CHECK(o.gave_up);
    CHECK_FALSE(s.Active());
    CHECK(m.q[Slot(0)] == kP1Ctl);
    CHECK_FALSE(s.ForLinkSite(0).has_value());
}

TEST_CASE("pad swap: another seat's carousel moves the trade to that seat's controller") {
    Mem m = Pads();
    PS::Swapper s;
    s.Step(1, kManager, m.R(), m.W());
    const PS::Swapper::Out o = s.Step(2, kManager, m.R(), m.W());
    CHECK(o.ended);
    CHECK(o.began);
    CHECK(m.q[Slot(0)] == kP3Ctl);
    CHECK(m.q[Slot(1)] == kP2Ctl);
    CHECK(m.q[Slot(2)] == kP1Ctl);
    s.Step(-1, kManager, m.R(), m.W());
    CHECK(m.q[Slot(0)] == kP1Ctl);
    CHECK(m.q[Slot(2)] == kP3Ctl);
}

namespace {
constexpr std::uint64_t kMain = 0x80020000;
constexpr std::uint64_t kGot = 0x6000000, kList = 0x6100000, kArray = 0x6200000;
constexpr std::uint64_t kOther = 0x6300000, kBg = 0x6400000;
Mem Screens(bool with_bg = true) {
    Mem m;
    m.q[kMain + PS::addr::kUiScreensGot] = kGot;
    m.q[kGot] = kList;
    m.d[kList + PS::addr::kListCount] = 3;
    m.q[kList + PS::addr::kList] = kArray;
    m.q[kArray + 0] = kOther, m.q[kArray + 8] = 0, m.q[kArray + 16] = with_bg ? kBg : kOther;
    m.q[kOther] = kMain + 0x4bed7a8;   // (UIShortCutScreen: not the backdrop)
    m.q[kBg] = kMain + PS::addr::kBackdropVtable;
    m.h[kBg + PS::addr::kScreenFlags] = 0x0001;
    return m;
}
}  // namespace

TEST_CASE("capture bit: the backdrop screen is found in the UI's list and its capture bit kept clear") {
    Mem m = Screens();
    CHECK(PS::Backdrop::Find(kMain, m.R()) == kBg);
    PS::Backdrop b;
    PS::Backdrop::Out o = b.Step(false, kMain, m.R(), m.W());   // (no window: nothing)
    CHECK_FALSE(o.found_now);
    o = b.Step(true, kMain, m.R(), m.W());
    CHECK(o.found_now);
    CHECK_FALSE(o.cleared);
    m.h[kBg + PS::addr::kScreenFlags] = 0x0021;   // (the capture node set it)
    o = b.Step(true, kMain, m.R(), m.W());
    CHECK_FALSE(o.found_now);   // (kept)
    CHECK(o.cleared);
    CHECK(o.flags == 0x0021);
    CHECK(m.h[kBg + PS::addr::kScreenFlags] == 0x0001);   // (only that bit)
    CHECK(b.Seen() == 1);
    CHECK(b.Cleared() == 1);
}

TEST_CASE("capture bit: no backdrop in the list, a bad count or no list: nothing written") {
    Mem m = Screens(false);
    PS::Backdrop b;
    CHECK_FALSE(b.Step(true, kMain, m.R(), m.W()).found_now);
    CHECK(b.Misses() == 1);
    CHECK(m.writes == 0);
    Mem big = Screens();
    big.d[kList + PS::addr::kListCount] = PS::kMostScreens + 1;
    CHECK(PS::Backdrop::Find(kMain, big.R()) == 0);
    Mem none = Screens();
    none.q[kGot] = 0;
    CHECK(PS::Backdrop::Find(kMain, none.R()) == 0);
    CHECK(PS::Backdrop::Find(0, none.R()) == 0);
}

TEST_CASE("capture bit: a screen that is not the backdrop any more is looked for again") {
    Mem m = Screens();
    PS::Backdrop b;
    b.Step(true, kMain, m.R(), m.W());
    CHECK(b.Screen() == kBg);
    m.q[kBg] = kMain + 0x4bed7a8;   // (freed and reused: another screen)
    CHECK_FALSE(b.Step(true, kMain, m.R(), m.W()).found_now);
    CHECK(b.Screen() == 0);
    m.q[kBg] = kMain + PS::addr::kBackdropVtable;
    CHECK(b.Step(true, kMain, m.R(), m.W()).found_now);
}

TEST_CASE("capture bit: two carousels in a row that act and never open give it up for the run") {
    Mem m = Screens();
    PS::Backdrop b;
    const auto act = [&] {
        m.h[kBg + PS::addr::kScreenFlags] = 0x0020;
        CHECK(b.Step(true, kMain, m.R(), m.W()).cleared);
    };
    act();
    CHECK_FALSE(b.SessionEnded(false));
    act();
    CHECK_FALSE(b.SessionEnded(true));   // (one that opened: the count starts again)
    act();
    CHECK_FALSE(b.SessionEnded(false));
    act();
    CHECK(b.SessionEnded(false));
    CHECK(b.GivenUp());
    m.h[kBg + PS::addr::kScreenFlags] = 0x0020;
    CHECK_FALSE(b.Step(true, kMain, m.R(), m.W()).cleared);
    CHECK(m.h[kBg + PS::addr::kScreenFlags] == 0x0020);
    // (a carousel that never had the bit to clear does not count)
    PS::Backdrop c;
    CHECK_FALSE(c.SessionEnded(false));
    CHECK_FALSE(c.SessionEnded(false));
    CHECK_FALSE(c.GivenUp());
}

TEST_CASE("pad swap: the view watch waits only while the window is on and its switch is") {
    PS::Live on{PS::Switches{}};
    CHECK_FALSE(on.HoldWatch());
    on.SetWindow(true);
    CHECK(on.HoldWatch());
    on.SetWindow(false);
    CHECK_FALSE(on.HoldWatch());
    PS::Switches sw;
    sw.watch_hold = false;
    PS::Live off{sw};
    off.SetWindow(true);
    CHECK_FALSE(off.HoldWatch());
}

TEST_CASE("pad swap: the probe line says what the round needs, then starts its counts again") {
    Mem m = Pads();
    PS::Live live{PS::Switches{}};
    live.Swap().Step(1, kManager, m.R(), m.W());
    live.Swap().Step(1, kManager, m.R(), m.W());
    live.Swap().ForLinkSite(0);
    live.NoteStick(true);
    live.NoteStick(false);
    live.NoteBackdropCanvas();
    live.NoteHeldKick();
    const std::string a = live.Probe(1);
    CHECK(a.find("player 2's window") != std::string::npos);
    CHECK(a.find("controller 0 was hers for 1 frames") != std::string::npos);
    CHECK(a.find("his own controller 1 times") != std::string::npos);
    CHECK(a.find("her stick pushed in 1 of them") != std::string::npos);
    CHECK(a.find("UIShortCutBGScreen not found") != std::string::npos);
    CHECK(a.find("its canvas at the HUD site 1 times") != std::string::npos);
    CHECK(a.find("view watch held for 1 steps") != std::string::npos);
    const std::string b = live.Probe(0);
    CHECK(b.find("no swap (player 1's own carousel)") != std::string::npos);
    CHECK(b.find("its canvas at the HUD site 0 times") != std::string::npos);
    PS::Switches quiet;
    quiet.probe = false;
    CHECK(PS::Live{quiet}.Probe(1).empty());
}

// ---- B111: a waiting press gets the carousel next (coop_local_quickswap.h SessionIn::next) ---------------------------
namespace {
QS::SessionIn Play(bool p1_holds, bool p2_holds, bool stopped = false, bool next = true) {
    QS::SessionIn in;
    in.can_start = !stopped;
    in.holds[0] = p1_holds, in.holds[1] = p2_holds;
    in.may[0] = in.may[1] = true;
    in.world_stopped = stopped, in.backdrop = stopped;
    in.next = next;
    return in;
}
}  // namespace

TEST_CASE("quick swap next: both hold L or R, player 1's carousel, then hers without a new press") {
    QS::Session s;
    QS::SessionOut o = s.Step(Play(true, true));
    CHECK(o.owner == 0);
    CHECK(o.refused == 1);
    CHECK(s.Waiting() == 1);
    s.Step(Play(true, true, true));    // (his is up)
    s.Step(Play(false, true, true));   // (he lets go)
    int handed = -1;
    for (std::uint32_t i = 0; i < QS::kTailFrames + 2 && handed < 0; i++) handed = s.Step(Play(false, true)).handed;
    CHECK(handed == 1);
    o = s.Step(Play(false, true));
    CHECK(o.started);
    CHECK(o.owner == 1);
    CHECK(s.Handed() == -1);
}

TEST_CASE("quick swap next: the hand-over waits for the game's carousel to be gone, and not forever") {
    QS::Session s;
    s.Step(Play(true, true));
    s.Step(Play(true, true, true));
    s.Step(Play(false, true, true));
    int handed = -1;
    for (std::uint32_t i = 0; i < QS::kTailFrames + 2 && handed < 0; i++) handed = s.Step(Play(false, true)).handed;
    REQUIRE(handed == 1);
    QS::SessionIn busy = Play(false, true);
    busy.can_start = false;   // (the game's pause flag is still up: no start yet)
    for (int i = 0; i < 20; i++) CHECK_FALSE(s.Step(busy).started);
    CHECK(s.Step(Play(false, true)).owner == 1);   // (then hers)

    QS::Session t;
    t.Step(Play(true, true));
    t.Step(Play(true, true, true));
    t.Step(Play(false, true, true));
    handed = -1;
    for (std::uint32_t i = 0; i < QS::kTailFrames + 2 && handed < 0; i++) handed = t.Step(Play(false, true)).handed;
    REQUIRE(handed == 1);
    for (std::uint32_t i = 0; i <= QS::kHandFrames + 1; i++) t.Step(busy);
    CHECK_FALSE(t.Step(Play(false, true)).started);   // (too late: a new press)
}

TEST_CASE("quick swap next: letting go, a stop, or the switch off means no hand-over") {
    {   // (she let go before his closed)
        QS::Session s;
        s.Step(Play(true, true));
        s.Step(Play(true, true, true));
        s.Step(Play(false, false, true));
        CHECK(s.Waiting() == -1);
        int handed = -1;
        for (std::uint32_t i = 0; i < QS::kTailFrames + 2; i++) handed = std::max(handed, s.Step(Play(false, false)).handed);
        CHECK(handed == -1);
        CHECK_FALSE(s.Step(Play(false, false)).started);
    }
    {   // (plus ends his: a stop hands nothing over)
        QS::Session s;
        s.Step(Play(true, true));
        s.Step(Play(true, true, true));
        QS::SessionIn stop = Play(true, true, true);
        stop.stop = true;
        const QS::SessionOut o = s.Step(stop);
        CHECK(o.ended);
        CHECK(o.handed == -1);
        CHECK(s.Handed() == -1);
    }
    {   // (LICHII_COOP_LOCAL_QS_NEXT=0: today's rule, a new press)
        QS::Session s;
        s.Step(Play(true, true, false, false));
        CHECK(s.Waiting() == -1);
        s.Step(Play(true, true, true, false));
        s.Step(Play(false, true, true, false));
        for (std::uint32_t i = 0; i < QS::kTailFrames + 2; i++) CHECK(s.Step(Play(false, true, false, false)).handed == -1);
        CHECK_FALSE(s.Step(Play(false, true, false, false)).started);
    }
}

TEST_CASE("quick swap next: the switch is on unless LICHII_COOP_LOCAL_QS_NEXT=0") {
    const auto env = [](const char* v) {
        return QS::Switches::FromEnv([v](const char* n) -> const char* {
            return std::strcmp(n, "LICHII_COOP_LOCAL_QS_NEXT") == 0 ? v : nullptr;
        });
    };
    CHECK(env(nullptr).next);
    CHECK(env("1").next);
    CHECK_FALSE(env("0").next);
}

TEST_CASE("quick swap visual live: hides UIShortCutBGScreen (+0x1a8) and restores 3D world layers (+0x88)") {
    Mem m = Screens();
    constexpr std::uint64_t kRenderer = 0x70000000;
    constexpr std::uint64_t kLayers = 0x70001000;
    constexpr std::uint64_t kLayer0 = 0x70002000;   // 3D world layer (visible before quick swap)
    constexpr std::uint64_t kLayer1 = 0x70003000;   // another layer already hidden before quick swap
    m.b[kBg + PS::addr::kScreenVisible] = 1;
    m.q[kMain + PS::addr::kRenderer] = kRenderer;
    m.d[kRenderer + PS::addr::kLayerCount] = 2;
    m.q[kRenderer + PS::addr::kLayerArray] = kLayers;
    m.q[kLayers + 0] = kLayer0;
    m.q[kLayers + 8] = kLayer1;
    m.h[kLayer0 + PS::addr::kLayerFlags] = 0x0005;   // bit 0 set (visible) + other flags
    m.h[kLayer1 + PS::addr::kLayerFlags] = 0x0004;   // bit 0 clear (already hidden)

    PS::Backdrop b;
    // Pre-window snapshot: records layer 0 visible, layer 1 hidden; does not touch screen visibility.
    b.Step(false, kMain, m.R(), m.W());
    CHECK_FALSE(b.HidScreen());
    CHECK(m.b[kBg + PS::addr::kScreenVisible] == 1);

    // ShortCutPauseOn runs: clears layer 0 visible bit and sets capture bit on UIShortCutBGScreen.
    m.h[kLayer0 + PS::addr::kLayerFlags] = 0x0004;
    m.h[kBg + PS::addr::kScreenFlags] = 0x0021;
    const PS::Backdrop::Out o1 = b.Step(true, kMain, m.R(), m.W());
    CHECK(o1.cleared);
    CHECK(o1.hid_screen);
    CHECK(o1.layers_restored == 1);
    CHECK(b.HidScreen());
    CHECK(m.b[kBg + PS::addr::kScreenVisible] == 0);
    CHECK(m.h[kLayer0 + PS::addr::kLayerFlags] == 0x0005);   // restored bit 0, kept other bits
    CHECK(m.h[kLayer1 + PS::addr::kLayerFlags] == 0x0004);   // untouched (was hidden pre-window)
    CHECK(b.VisHidden() == 1);
    CHECK(b.LayersRestored() == 1);

    // Window closes (or +/- pause drops it): restores UIShortCutBGScreen +0x1a8 back to 1.
    const PS::Backdrop::Out o2 = b.Step(false, kMain, m.R(), m.W());
    CHECK(o2.restored_screen);
    CHECK_FALSE(b.HidScreen());
    CHECK(m.b[kBg + PS::addr::kScreenVisible] == 1);
}
