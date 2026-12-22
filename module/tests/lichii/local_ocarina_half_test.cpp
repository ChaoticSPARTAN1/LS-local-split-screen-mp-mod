// Tests for split screen's Ocarina in the half of the player whose Ocarina it is (lichii/hook/coop_local_ocarina_half.h,
// ledger bug #9) and the Ocarina owner rule's two new answers (coop_local_ocarina_p2.h Pending, P1Anim).
// The command names are the game's own, as this project's runs and the game's files have them: "DemoOcarina" (free
// play, seen), "OcarinaReadyStart" (the raise, a name in the game's files), "DemoOcarinaMelodyGet" (a song taught),
// "EvtWait" (a talk). Credit: ChaoticSPARTAN1.
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop/host/scene.hpp"
#include "coop_local_ocarina_half.h"

namespace {

using namespace CoopLocalOcarinaHalf;

Switches Env(std::map<std::string, std::string> vars) {
    return Switches::FromEnv([vars](const char* n) -> const char* {
        const auto it = vars.find(n);
        return it == vars.end() ? nullptr : it->second.c_str();
    });
}

// One extra player (player 2, seat 1) in play, split, no event.
struct Rig {
    Keeper keeper;
    In in;
    std::string anim = "Wait";
    std::vector<std::string> notes;
    explicit Rig(Switches sw = {}) : keeper(std::move(sw)) {
        in.split = true;
        in.in_play[0] = true;
    }
    Out Frame() {
        in.p1_anim = anim;
        Out o = keeper.Step(in);
        for (const std::string& n : o.notes) notes.push_back(n);
        return o;
    }
    bool Said(const std::string& part) const {
        for (const std::string& n : notes)
            if (n.find(part) != std::string::npos) return true;
        return false;
    }
};

// The saa6 order: the event flag first, then player 1's Link plays the Ocarina command, then the owner rule gives it
// to her (a frame later, as it steps after the local game's frame).
void OpenHers(Rig& r) {
    r.in.pending = 1;
    r.in.event = true;
    CHECK(r.Frame().keep);   // (her press waits: kept split)
    r.anim = "DemoOcarina";
    CHECK(r.Frame().keep);
    r.in.pending = -1, r.in.owner = 1;
    const Out o = r.Frame();
    CHECK(o.keep);
    CHECK(o.seat == 1);
    CHECK(r.keeper.Now() == Phase::own);
}

CoopLocalQuickSwap::Views Side() {
    return CoopLocalQuickSwap::ViewsFor(2, CoopLocalLayout::Split::Side, 1920, 1080);
}

// The real owner rule and the Keeper in the game's order: the Keeper first (coop_local_game.cpp StepMoments, with the
// owner rule's state of the frame before), then the owner rule's own step (after the local game's frame).
struct Game {
    CoopLocalOcarinaP2::Live live;
    Keeper keeper;
    std::vector<std::string> notes;
    std::uint64_t frame = 100;
    Out Frame(bool event, std::string_view p1_anim, std::uint64_t p2_buttons) {
        In oh;
        oh.split = true, oh.event = event, oh.frame = ++frame;
        oh.in_play[0] = true;
        oh.dpad[0] = (p2_buttons & CoopLocalOcarinaP2::kDpad) != 0;
        oh.own_mode = live.Switch().mode == CoopLocalOcarinaP2::Mode::own;
        oh.owner = live.Owner(), oh.pending = live.Pending(), oh.p1_anim = live.P1Anim();
        Out o = keeper.Step(oh);
        for (const std::string& n : o.notes) notes.push_back(n);
        CoopLocalOcarinaP2::Live::In in;
        in.local = true, in.in_play[0] = true, in.extra[0] = p2_buttons, in.p1_anim = p1_anim;
        for (const std::string& n : live.Step(in).notes) notes.push_back(n);
        return o;
    }
    int Kept(int frames, bool event, std::string_view p1_anim, std::uint64_t p2_buttons = 0) {
        int kept = 0;
        for (int i = 0; i < frames; i++) kept += Frame(event, p1_anim, p2_buttons).keep ? 1 : 0;
        return kept;
    }
    bool Said(const std::string& part) const {
        for (const std::string& n : notes)
            if (n.find(part) != std::string::npos) return true;
        return false;
    }
};
constexpr std::uint64_t kPadLeft = 1ull << 12, kPadB = 1ull << 1;

}  // namespace

TEST_CASE("ocarina half: on by default, each part off by its own switch, numbers in range only") {
    const Switches d = Env({});
    CHECK(d.on);
    CHECK(d.wait == 8);
    CHECK(d.after == 15);
    CHECK(d.screens.empty());
    const Switches s = Env({{"LICHII_COOP_LOCAL_OCARINA_P2_HALF", "0"}, {"LICHII_COOP_LOCAL_OCARINA_P2_WAIT", "20"}, {"LICHII_COOP_LOCAL_OCARINA_P2_AFTER", "0"},
                            {"LICHII_COOP_LOCAL_OCARINA_P2_SCREENS", "0x84c05318, 0x84c02d48,junk"}});
    CHECK_FALSE(s.on);
    CHECK(s.wait == 20);
    CHECK(s.after == 0);
    REQUIRE(s.screens.size() == 2);
    CHECK(s.screens[0] == 0x84c05318);
    CHECK(s.screens[1] == 0x84c02d48);
    const Switches bad = Env({{"LICHII_COOP_LOCAL_OCARINA_P2_WAIT", "61"}, {"LICHII_COOP_LOCAL_OCARINA_P2_AFTER", "x"},
                              {"LICHII_COOP_LOCAL_OCARINA_P2_HALF", "1"}});
    CHECK(bad.on);
    CHECK(bad.wait == 8);
    CHECK(bad.after == 15);
}

TEST_CASE("ocarina half: free play is DemoOcarina or Ocarina..., a song taught is MelodyGet, as the project's own rules") {
    // the game's names: free play as seen in runs, the raise and the loop from the game's files
    CHECK(FreePlay("DemoOcarina"));
    CHECK(FreePlay("OcarinaReadyStart"));
    CHECK(FreePlay("Ocarina_Adult_B_lp"));
    CHECK_FALSE(FreePlay("DemoOcarinaMelodyGet"));
    CHECK_FALSE(FreePlay("DemoOcarinaMelodyGetStart"));
    CHECK_FALSE(FreePlay("Wait"));
    CHECK_FALSE(FreePlay("EvtWait"));
    CHECK_FALSE(FreePlay(""));
    CHECK(SongScene("DemoOcarinaMelodyGet"));
    CHECK(SongScene("DemoOcarinaMelodyGetStart"));
    CHECK_FALSE(SongScene("DemoOcarina"));
    CHECK_FALSE(SongScene("OcarinaReadyStart"));
    CHECK_FALSE(SongScene("EvtWait"));
    // the same answer as the two rules this project already has from game runs
    using coop::host::Activity;
    using coop::host::activity_of;
    for (const char* name : {"DemoOcarina", "OcarinaReadyStart", "Ocarina_Adult_B_lp", "DemoOcarinaMelodyGet",
                             "DemoOcarinaMelodyGetStart", "Wait", "EvtWait", "Walk", "HorseRide"}) {
        CAPTURE(name);
        CHECK(FreePlay(name) == (activity_of(std::string_view(name)) == Activity::ocarina));
    }
    // a note says Link's command bounded and printable
    CHECK(CommandText("DemoOcarina") == "DemoOcarina");
    CHECK(CommandText("") == "?");
    CHECK(CommandText(std::string(100, 'a')).size() == kMostCommandText + 3);
    CHECK(CommandText("a'b\nc") == "a.b.c");
}

TEST_CASE("ocarina half: saa6 with the real owner rule, the event and DemoOcarina begin together, split all the way") {
    Game g;
    CHECK(g.Kept(5, false, "Wait") == 0);
    g.Frame(false, "Wait", kPadLeft);                    // her d-pad press
    CHECK(g.Kept(300, true, "DemoOcarina") == 300);      // (12 s of notes at 25 fps: never whole)
    CHECK(g.Said("opened Link's Ocarina"));
    CHECK(g.Said("an event began right after player 2's d-pad press (Link plays 'Wait')"));
    CHECK(g.Said("player 2's Ocarina keeps the views split (Link plays 'DemoOcarina')"));
    CHECK_FALSE(g.Said("whole as before"));
    // her B: the game puts it away, the command ends, the event flag falls a few frames later
    CHECK(g.Kept(4, true, "DemoOcarina", kPadB) == 4);
    CHECK(g.Kept(6, true, "Wait") == 6);
    CHECK(g.Said("Link plays 'Wait' now: player 2's Ocarina is put away"));
    CHECK(g.Kept(3, false, "Wait") == 0);
    CHECK(g.Said("player 2's Ocarina is over (Link plays 'Wait'): the views stay split"));
    CHECK_FALSE(g.Said("whole as before"));
    CHECK(g.keeper.Now() == Phase::idle);
}

TEST_CASE("ocarina half: the raise OcarinaReadyStart, then DemoOcarina for the notes, split all the way") {
    Game g;
    g.Kept(5, false, "Wait");
    g.Frame(false, "Wait", kPadLeft);
    CHECK(g.Kept(50, true, "OcarinaReadyStart") == 50);   // (2 s raise)
    CHECK(g.Kept(250, true, "DemoOcarina") == 250);       // (the notes)
    CHECK(g.Said("player 2's Ocarina keeps the views split (Link plays 'OcarinaReadyStart')"));
    CHECK(g.Said("Link plays 'DemoOcarina' now (player 2's Ocarina, the views stay split)"));
    CHECK_FALSE(g.Said("whole as before"));
}

TEST_CASE("ocarina half: a song being taught, DemoOcarinaMelodyGet, goes whole at once and stays whole") {
    Game g;
    g.Kept(5, false, "Wait");
    g.Frame(false, "Wait", kPadLeft);
    CHECK(g.Kept(40, true, "DemoOcarina") == 40);
    // (the keeper reads Link's command a frame late: one more frame split, then whole)
    CHECK(g.Kept(60, true, "DemoOcarinaMelodyGet") == 1);
    CHECK(g.Said("whole as before (a song being taught, Link plays 'DemoOcarinaMelodyGet')"));
    CHECK(g.Kept(60, true, "DemoOcarina") == 0);   // (never split again inside that event)
    CHECK(g.keeper.Now() == Phase::refused);
    // from the first frame: no wait is held for it either
    Game h;
    h.Kept(5, false, "Wait");
    h.Frame(false, "DemoOcarinaMelodyGet", kPadLeft);
    CHECK(h.Kept(30, true, "DemoOcarinaMelodyGet") == 0);
}

TEST_CASE("ocarina half: a long take-out as a talk (EvtWait) before the Ocarina is whole, and the note names the command") {
    // [guess] not seen for her d-pad (saa6: the Ocarina command came with the event). If a round's log has this line,
    // LICHII_COOP_LOCAL_OCARINA_P2_WAIT is the switch.
    Game g;
    g.Kept(5, false, "Wait");
    g.Frame(false, "Wait", kPadLeft);
    CHECK(g.Kept(100, true, "EvtWait") == 8);
    CHECK(g.Said("whole as before (no Ocarina of hers followed her press, Link plays 'EvtWait')"));
    CHECK(g.Kept(100, true, "DemoOcarina") == 0);
}

TEST_CASE("ocarina half: player 1's own Ocarina (DemoOcarina, no press of hers) is whole as before") {
    Game g;
    g.Kept(5, false, "Wait");
    g.live.OnPad(kPadLeft, nullptr, {}, nullptr);   // (player 1's d-pad, as the input thread sees it)
    g.Frame(false, "Wait", 0);
    CHECK(g.Kept(200, true, "DemoOcarina") == 0);
    CHECK_FALSE(g.Said("opened Link's Ocarina"));
    CHECK(g.keeper.Now() == Phase::refused);
}

TEST_CASE("ocarina half: saa6, her Ocarina's event keeps the views split from its first frame and ends split") {
    Rig r;
    CHECK_FALSE(r.Frame().keep);   // (no event)
    OpenHers(r);
    CHECK(r.Said("player 2's Ocarina keeps the views split (Link plays 'DemoOcarina')"));
    for (int i = 0; i < 300; i++) REQUIRE(r.Frame().keep);   // (12 s of notes at 25 fps: never whole)
    // her B: the command ends, the owner rule lets go 3 frames later, the event flag falls a little after
    r.anim = "Wait";
    CHECK(r.Frame().keep);
    r.in.owner = -1;
    for (int i = 0; i < 5; i++) CHECK(r.Frame().keep);
    CHECK(r.keeper.Now() == Phase::after);
    r.in.event = false;
    const Out o = r.Frame();
    CHECK_FALSE(o.keep);
    CHECK(r.keeper.Now() == Phase::idle);
    CHECK(r.Said("player 2's Ocarina is over (Link plays 'Wait'): the views stay split"));
    CHECK_FALSE(r.Said("whole as before"));
}

TEST_CASE("ocarina half: her own fresh d-pad press on the event's first frame is a claim too") {
    Rig r;
    r.Frame();
    r.in.dpad[0] = true;   // (the owner rule has not stepped since: no pending yet)
    r.in.event = true;
    CHECK(r.Frame().keep);
    CHECK(r.keeper.Now() == Phase::wait);
    CHECK(r.Said("kept split up to 8 frames"));
}

TEST_CASE("ocarina half: an old d-pad press is no claim, and the event is whole as before") {
    Rig r;
    r.in.dpad[0] = true;
    r.Frame();
    r.in.dpad[0] = false;
    for (int i = 0; i < 20; i++) r.Frame();
    r.in.event = true;
    CHECK_FALSE(r.Frame().keep);
    CHECK(r.keeper.Now() == Phase::refused);
}

TEST_CASE("ocarina half: a press that opens no Ocarina (a Navi talk) is whole after the wait, and stays whole") {
    Rig r;
    r.in.pending = 1;
    r.in.event = true;
    for (int i = 0; i < 8; i++) CHECK(r.Frame().keep);
    r.in.pending = -1;
    CHECK_FALSE(r.Frame().keep);
    CHECK(r.Said("no Ocarina of hers followed her press"));
    // her Ocarina later in the SAME event: never split again mid-event (no flip back)
    r.anim = "DemoOcarina", r.in.owner = 1;
    for (int i = 0; i < 10; i++) CHECK_FALSE(r.Frame().keep);
    // the next event is judged again
    r.in.event = false, r.in.owner = -1, r.anim = "Wait";
    r.Frame();
    OpenHers(r);
}

TEST_CASE("ocarina half: an event with no press of hers is the game's (a cutscene, a talk, player 1's Ocarina)") {
    Rig r;
    r.in.event = true;
    CHECK_FALSE(r.Frame().keep);
    r.anim = "DemoOcarina";   // (player 1's own: the owner rule gives no owner)
    for (int i = 0; i < 20; i++) CHECK_FALSE(r.Frame().keep);
    CHECK(r.keeper.Now() == Phase::refused);
}

TEST_CASE("ocarina half: a song being taught is whole at once, in every phase") {
    Rig r;
    OpenHers(r);
    r.anim = "DemoOcarinaMelodyGet";
    CHECK_FALSE(r.Frame().keep);
    CHECK(r.Said("whole as before (a song being taught, Link plays 'DemoOcarinaMelodyGet')"));
    r.anim = "DemoOcarina";   // (and stays whole until that event is over)
    CHECK_FALSE(r.Frame().keep);
    // while her press still waits
    Rig w;
    w.in.pending = 1, w.in.event = true;
    CHECK(w.Frame().keep);
    w.anim = "DemoOcarinaMelodyGet";
    CHECK_FALSE(w.Frame().keep);
    // while the event ends after her Ocarina
    Rig a;
    OpenHers(a);
    a.anim = "Wait", a.in.owner = -1;
    CHECK(a.Frame().keep);
    a.anim = "DemoOcarinaMelodyGet";
    CHECK_FALSE(a.Frame().keep);
}

TEST_CASE("ocarina half: an event that ends in the waiting frames says so, not that an Ocarina is over") {
    Rig r;
    r.in.pending = 1, r.in.event = true;
    CHECK(r.Frame().keep);
    r.in.event = false;
    CHECK_FALSE(r.Frame().keep);
    CHECK(r.Said("the event ended before any Ocarina of player 2's (Link plays 'Wait')"));
    CHECK_FALSE(r.Said("Ocarina is over"));
}

TEST_CASE("ocarina half: a change of Link's free-play command is said, a few times at most") {
    Rig r;
    OpenHers(r);
    for (int i = 0; i < 40; i++) {
        r.anim = i % 2 == 0 ? "Ocarina_Adult_B_lp" : "DemoOcarina";
        CHECK(r.Frame().keep);
    }
    int said = 0;
    for (const std::string& n : r.notes)
        if (n.find(" now (player 2's Ocarina, the views stay split)") != std::string::npos) said++;
    CHECK(said == static_cast<int>(kMostCommandNotes));
    CHECK(r.Said("Link plays 'Ocarina_Adult_B_lp' now"));
}

TEST_CASE("ocarina half: the event going on long after it was put away is whole") {
    Rig r;
    OpenHers(r);
    r.anim = "Wait", r.in.owner = -1;
    int kept = 0;
    for (int i = 0; i < 40; i++) kept += r.Frame().keep ? 1 : 0;
    CHECK(kept == 15);
    CHECK(r.Said("the event goes on after her Ocarina"));
    Switches none;
    none.after = 0;
    Rig q(none);
    OpenHers(q);
    q.anim = "Wait", q.in.owner = -1;
    CHECK_FALSE(q.Frame().keep);
}

TEST_CASE("ocarina half: put away too early and up again (her second B) stays hers") {
    Rig r;
    OpenHers(r);
    r.anim = "Wait", r.in.owner = -1;
    r.Frame();
    r.anim = "DemoOcarina", r.in.owner = 1;
    CHECK(r.Frame().keep);
    CHECK(r.keeper.Now() == Phase::own);
}

TEST_CASE("ocarina half: off, not split, or the owner rule not 'own': never kept") {
    Switches off;
    off.on = false;
    Rig a(off);
    a.in.pending = 1, a.in.event = true;
    CHECK_FALSE(a.Frame().keep);
    a.anim = "DemoOcarina", a.in.owner = 1;
    CHECK_FALSE(a.Frame().keep);

    Rig b;
    b.in.split = false;
    b.in.pending = 1, b.in.event = true, b.anim = "DemoOcarina", b.in.owner = 1;
    CHECK_FALSE(b.Frame().keep);

    Rig c;
    c.in.own_mode = false;
    c.in.pending = 1, c.in.event = true, c.anim = "DemoOcarina", c.in.owner = 1;
    CHECK_FALSE(c.Frame().keep);

    // the split ending mid-Ocarina lets go at once
    Rig d;
    OpenHers(d);
    d.in.split = false;
    CHECK_FALSE(d.Frame().keep);
    CHECK(d.Said("ocarina half: ended (not split)"));
}

TEST_CASE("ocarina half: the Ocarina's screens go to the bottom of her half, player 1's HUD stays his") {
    Rig r;
    const CoopLocalQuickSwap::Views v = Side();
    REQUIRE(v.count == 2);
    constexpr std::uint64_t kOcarinaScreen = 0x84c0aaa0;   // (not in the HUD table: as the Ocarina's own screens)
    CHECK_FALSE(r.keeper.FitFor(kOcarinaScreen, v, true));   // (not kept: the caller's rule)
    OpenHers(r);
    const auto f = r.keeper.FitFor(kOcarinaScreen, v, true);
    REQUIRE(f);
    const CoopLocalLayout::Rect& hers = v.rect[1];
    const double s = std::min(static_cast<double>(hers.w) / 1920.0, static_cast<double>(hers.h) / 1080.0);
    CHECK(f->sx == doctest::Approx(s));
    CHECK(f->sy == doctest::Approx(s));
    // its middle across is her view's middle (the right half), its bottom edge is her view's bottom
    const double mid_x = (f->tx + 1.0) * 0.5 * 1920.0;
    CHECK(mid_x == doctest::Approx(hers.x + hers.w * 0.5).epsilon(0.001));
    CHECK(mid_x > 960.0);
    const double bottom_y = (1.0 - (f->ty - f->sy)) * 0.5 * 1080.0;
    CHECK(bottom_y == doctest::Approx(static_cast<double>(hers.y + hers.h)).epsilon(0.001));
    // the HUD table's screens (player 1's hearts, his guide) are not touched; the keep canvases neither
    CHECK_FALSE(r.keeper.FitFor(0x84c0b710, v, true));
    CHECK_FALSE(r.keeper.FitFor(0x84c05318, v, true));
    CHECK_FALSE(r.keeper.FitFor(CoopLocalQuickSwap::kBackdropScreen, v, true));
    CHECK_FALSE(r.keeper.FitFor(0, v, true));
    // the dimming overlay: her half only
    const auto dim = r.keeper.FitFor(CoopLocalQuickSwap::kOverlayScreen, v, true);
    REQUIRE(dim);
    const CoopLocalSplit::Fit h = CoopLocalSplit::HudFit(hers, 1920, 1080);
    CHECK(dim->sx == doctest::Approx(h.sx));
    CHECK(dim->tx == doctest::Approx(h.tx));
    // not split this frame: the caller's rule
    CHECK_FALSE(r.keeper.FitFor(kOcarinaScreen, v, false));
}

TEST_CASE("ocarina half: a listed HUD-table screen is moved too, and each moved screen is said once") {
    Switches sw;
    sw.screens = {0x84c05318};
    Rig r(sw);
    OpenHers(r);
    const CoopLocalQuickSwap::Views v = Side();
    CHECK(r.keeper.FitFor(0x84c05318, v, true));
    CHECK(r.keeper.FitFor(0x84c0aaa0, v, true));
    CHECK(r.keeper.FitFor(0x84c0aaa0, v, true));
    r.Frame();
    int said = 0;
    for (const std::string& n : r.notes)
        if (n.find("drawn in player 2's half") != std::string::npos) said++;
    CHECK(said == 2);
    CHECK(r.Said("0x84c05318"));
    CHECK(r.Said("0x84c0aaa0"));
}

TEST_CASE("ocarina half: the waiting frames fit her half only once Link plays the Ocarina, a refused event never") {
    const CoopLocalQuickSwap::Views v = Side();
    // a talk player 1 began right after her press: the split is held, but no screen (his message box) goes to her half
    Rig r;
    r.in.pending = 1, r.in.event = true;
    CHECK(r.Frame().keep);
    r.anim = "EvtWait";
    CHECK(r.Frame().keep);
    CHECK_FALSE(r.keeper.Fits());
    CHECK_FALSE(r.keeper.FitFor(0x84c0aaa0, v, true));
    r.in.pending = -1;
    for (int i = 0; i < 10; i++) r.Frame();
    CHECK(r.keeper.Now() == Phase::refused);
    CHECK_FALSE(r.keeper.FitFor(0x84c0aaa0, v, true));
    // Link's command is the Ocarina's, the owner rule has not said "hers" yet: her half already
    Rig q;
    q.in.pending = 1, q.in.event = true;
    q.Frame();
    q.anim = "DemoOcarina";
    CHECK(q.Frame().keep);
    CHECK(q.keeper.Now() == Phase::wait);
    CHECK(q.keeper.Fits());
    CHECK(q.keeper.FitFor(0x84c0aaa0, v, true));
}

TEST_CASE("ocarina half: the log names the Ocarina's own screens and the HUD-table screens seen with it") {
    Rig r;
    const CoopLocalQuickSwap::Views v = Side();
    r.in.frame = 500;
    r.Frame();
    r.in.frame = 501;
    OpenHers(r);   // (the keep begins at calc frame 501)
    const auto notes_with = [&](const std::string& part) {
        int n = 0;
        for (const std::string& s : r.notes)
            if (s.find(part) != std::string::npos) n++;
        return n;
    };
    // a screen that is not in the table and came on screen with her Ocarina: moved, and said as the Ocarina's own
    CHECK(r.keeper.FitFor(0x84c0aaa0, v, true, 502));
    CHECK(r.keeper.FitFor(0x84c0aaa0, v, true, 502));
    // one that was on screen long before, and one not on screen now: moved, not said as its own
    CHECK(r.keeper.FitFor(0x84c0bbb0, v, true, 40));
    CHECK(r.keeper.FitFor(0x84c0ccc0, v, true));
    // the control guide strip (a HUD-table screen) set up with her Ocarina: left where it is, and said with the switch
    CHECK_FALSE(r.keeper.FitFor(0x84c05318, v, true, 501));
    CHECK_FALSE(r.keeper.FitFor(0x84c05318, v, true, 501));
    // player 1's hearts on screen since long before: left, said as "was on screen before"; not on screen now: nothing
    CHECK_FALSE(r.keeper.FitFor(0x84c0b710, v, true, 12));
    CHECK_FALSE(r.keeper.FitFor(0x84c08300, v, true));
    r.Frame();
    CHECK(notes_with("drawn in player 2's half") == 3);
    CHECK(notes_with("ocarina half: screen vtable 0x84c0aaa0 came on screen with player 2's Ocarina (frame 502, hers from 501)") == 1);
    CHECK(notes_with("came on screen with player 2's Ocarina") == 2);   // (the Ocarina's own, and the guide strip)
    CHECK(notes_with("ocarina half: HUD screen vtable 0x84c05318 (CtrlGuide_00) came on screen with player 2's Ocarina "
                     "(frame 501, hers from 501): left in player 1's half (LICHII_COOP_LOCAL_OCARINA_P2_SCREENS=0x84c05318 "
                     "draws it in hers)") == 1);
    CHECK(notes_with("ocarina half: HUD screen vtable 0x84c0b710 (PlayerStatus_00) was on screen before player 2's Ocarina "
                     "(frame 12, hers from 501)") == 1);
    CHECK(notes_with("0x84c08300") == 0);
    // a screen set up up to kWithFrames frames before the keep began (her press, then the event) came with it too
    CHECK(r.keeper.FitFor(0x84c0ddd0, v, true, 501 - kWithFrames));
    CHECK(r.keeper.FitFor(0x84c0eee0, v, true, 501 - kWithFrames - 1));
    r.Frame();
    CHECK(notes_with("0x84c0ddd0 came on screen with") == 1);
    CHECK(notes_with("0x84c0eee0 came on screen with") == 0);
}

TEST_CASE("ocarina half: the HUD site asks through the quick swap's first question, set by StepGame") {
    using QS = CoopLocalQuickSwap::Live;
    const CoopLocalQuickSwap::Views v = Side();
    const QS::First before = QS::FitFirst();
    // no first question: the quick swap's own rule (not local: no say)
    QS::FitFirst() = nullptr;
    QS qs;
    CHECK_FALSE(qs.FitFor(0x84c0aaa0, v, true, CoopLocalHud::FitMode::Keep, true, 7));
    // a first question is asked with the canvas's vtable, the views, split_now and appeared, and its fit wins
    int asked = 0;
    QS::FitFirst() = [&](std::uint64_t vtable, const CoopLocalQuickSwap::Views& views, bool split_now,
                         std::optional<std::uint64_t> appeared) -> std::optional<CoopLocalSplit::Fit> {
        asked++;
        CHECK(views.count == 2);
        CHECK(split_now);
        CHECK(appeared == std::optional<std::uint64_t>(7));
        if (vtable != 0x84c0aaa0) return std::nullopt;
        return CoopLocalSplit::Fit{0.5, 0.5, 0.25, -0.25};
    };
    const auto f = qs.FitFor(0x84c0aaa0, v, true, CoopLocalHud::FitMode::Keep, true, 7);
    REQUIRE(f);
    CHECK(f->sx == 0.5);
    CHECK(f->ty == -0.25);
    CHECK_FALSE(qs.FitFor(0x84c0bbb0, v, true, CoopLocalHud::FitMode::Keep, true, 7));   // (none: its own rule)
    CHECK(asked == 2);
    // StepGame sets the process's question once (the process's Keeper is idle here: it has no say)
    QS::FitFirst() = nullptr;
    In in;
    StepGame(in);
    CHECK(static_cast<bool>(QS::FitFirst()));
    CHECK_FALSE(The().Keeps());
    CHECK_FALSE(qs.FitFor(0x84c0aaa0, v, true, CoopLocalHud::FitMode::Keep, true, 7));
    if (before) QS::FitFirst() = before;
}

// ---- the Ocarina owner rule's new answers ----------------------------------------------------------------------------

namespace {
struct P2Rig {
    CoopLocalOcarinaP2::Live live;
    CoopLocalOcarinaP2::Live::In in;
    std::string anim = "Wait";
    P2Rig() {
        in.local = true;
        in.in_play[0] = true;
    }
    void Frame(std::uint64_t p2) {
        in.extra[0] = p2;
        in.p1_anim = std::string_view(anim);
        live.Step(in);
    }
};
constexpr std::uint64_t kLeft = 1ull << 12;
}  // namespace

TEST_CASE("ocarina owner rule: her d-pad press is pending until an Ocarina command or the window ends") {
    P2Rig r;
    r.Frame(0);
    CHECK(r.live.Pending() == -1);
    CHECK(r.live.P1Anim() == "Wait");
    r.Frame(kLeft);
    CHECK(r.live.Pending() == 1);
    r.anim = "DemoOcarina";
    r.Frame(0);
    CHECK(r.live.Pending() == -1);   // (the command came: she owns it now)
    CHECK(r.live.Owner() == 1);
    CHECK(r.live.P1Anim() == "DemoOcarina");

    P2Rig q;
    q.Frame(kLeft);
    for (std::uint32_t i = 0; i < CoopLocalOcarinaP2::kOwnWindow; i++) q.Frame(0);
    CHECK(q.live.Pending() == 1);    // (the window's last frame)
    q.Frame(0);
    CHECK(q.live.Pending() == -1);   // (the window ran out: "opened nothing")
}

TEST_CASE("ocarina owner rule: player 1's later press is no pending of hers, and off says nothing") {
    P2Rig r;
    r.Frame(kLeft);
    REQUIRE(r.live.Pending() == 1);
    r.live.OnPad(kLeft, nullptr, {}, nullptr);   // (player 1's d-pad, as the input thread sees it)
    r.Frame(kLeft);
    CHECK(r.live.Pending() == -1);

    CoopLocalOcarinaP2::Switches off;
    off.mode = CoopLocalOcarinaP2::Mode::off;
    CoopLocalOcarinaP2::Live live(off);
    CoopLocalOcarinaP2::Live::In in;
    in.local = true, in.in_play[0] = true, in.extra[0] = kLeft;
    live.Step(in);
    CHECK(live.Pending() == -1);
}
