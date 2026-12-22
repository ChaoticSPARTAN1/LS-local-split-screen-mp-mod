// Tests for an extra player's own text box in her half, worked by her pad (lichii/hook/coop_local_talk_half.h).
// Stream rc2r1-textbox (ledger B100), credit ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_talk_half.h"

namespace {

using namespace CoopLocalTalkHalf;
using CoopLocalLayout::Rect;

const std::array<Rect, 2> kSide{{{0, 0, 960, 1080}, {960, 0, 960, 1080}}};
const std::array<Rect, 2> kStack{{{0, 0, 1920, 540}, {0, 540, 1920, 540}}};
constexpr int kW = 1920, kH = 1080;
constexpr std::uint64_t kA = 1ull << 0, kB = 1ull << 1, kX = 1ull << 2, kZR = 1ull << 9, kPlus = 1ull << 10,
                        kMinus = 1ull << 11;

Switches Sw(const std::map<std::string, std::string>& env) {
    return Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}
ScreenState Open() {
    ScreenState s;
    s.state = 2, s.enabled = 1, s.flags = 0x10;
    return s;
}
ScreenState Closed() {
    ScreenState s;
    s.enabled = 1, s.flags = 0x10;
    return s;
}
// One frame of the keeper: split, an event, `starter`, player 2 in play, the talk screen (and the others) as given.
In Frame(std::uint64_t f, bool event, int starter, std::optional<ScreenState> talk = Closed(),
         std::optional<ScreenState> demo = Closed()) {
    In in;
    in.split = true, in.event = event, in.starter = starter, in.frame = f;
    in.in_play = {true, true, false, false};
    in.screens[0] = talk, in.screens[1] = demo, in.screens[2] = std::nullopt;
    return in;
}
bool Has(const std::vector<std::string>& lines, const std::string& part) {
    for (const std::string& l : lines)
        if (l.find(part) != std::string::npos) return true;
    return false;
}

}  // namespace

TEST_CASE("talk half: switches, defaults and words") {
    const Switches d = Sw({});
    CHECK(d.on);
    CHECK(d.view);
    CHECK(d.pad == PadMode::own);
    CHECK(d.screens == 1u);
    CHECK(d.Watches(0));
    CHECK_FALSE(d.Watches(1));
    CHECK_FALSE(d.Watches(2));
    CHECK(d.up == Up::state);
    CHECK(d.wait == 40);
    CHECK(d.gap == 10);
    CHECK(d.shape == CoopLocalRoute::Shape::box);
    CHECK(d.probe);

    const Switches off = Sw({{"LICHII_COOP_LOCAL_TALK_HALF", "0"}});
    CHECK_FALSE(off.on);
    CHECK_FALSE(off.view);
    CHECK(off.pad == PadMode::off);

    CHECK_FALSE(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_VIEW", "0"}}).view);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_VIEW", "0"}}).pad == PadMode::own);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_PAD", "0"}}).pad == PadMode::off);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_PAD", "off"}}).pad == PadMode::off);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_PAD", "either"}}).pad == PadMode::either);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_PAD", "nonsense"}}).pad == PadMode::own);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_SCREENS", "talk,demo"}}).screens == 3u);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_SCREENS", "system"}}).screens == 4u);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_SCREENS", "talk,demo,system"}}).screens == 7u);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_SCREENS", "what"}}).screens == 1u);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_UP", "draws"}}).up == Up::draws);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_WAIT", "0"}}).wait == 0);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_WAIT", "120"}}).wait == 120);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_WAIT", "121"}}).wait == 40);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_WAIT", "-1"}}).wait == 40);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_GAP", "3x"}}).gap == 10);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_GAP", "30"}}).gap == 30);
    CHECK(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_FIT", "stretch"}}).shape == CoopLocalRoute::Shape::stretch);
    CHECK_FALSE(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_PROBE", "0"}}).probe);
}

TEST_CASE("talk half: the screens, the game's draw test and the reads") {
    CHECK(KindOf(0x84c091f8) == 0);   // MessageDialogScreen (primary sign/NPC/Farore dialog)
    CHECK(KindOf(0x84c08e60) == 1);
    CHECK(KindOf(0x84c0fbf8) == 2);
    CHECK(KindOf(0x84c0ffb0) == -1);  // companion only (UITalkScreen stays state 2 permanently)
    CHECK(IsCompanion(0x84c0ffb0));
    CHECK(IsCompanion(0x84c09a10));
    CHECK(KindOf(0x84c0d7c8) == -1);   // (SimpleInfo_00: rc2hud-10's, not a text box)
    CHECK(IsCutsceneEvent("Dm_Opening_00"));
    CHECK(IsCutsceneEvent("Common_Dungeon_OpenShutterMoveToPlusZ"));
    CHECK(IsCutsceneEvent("Common_Dungeon_OpenShutterWithLockMoveToPlusZ_FocusDeku"));
    CHECK(IsCutsceneEvent("FlowchartEvent_Main"));
    CHECK(IsSplitSafeTalkEvent("SignboardCheck"));
    CHECK(IsSplitSafeTalkEvent("Npc_Kokiri_001_T"));
    CHECK_FALSE(IsSplitSafeTalkEvent("Dm_Signboard"));
    ScreenState s = Open();
    CHECK(IsUp(s, Up::state));
    CHECK(IsUp(s, Up::draws));
    s.hide = 1;   // (not drawn, still open)
    CHECK(IsUp(s, Up::state));
    CHECK_FALSE(IsUp(s, Up::draws));
    s = Open(), s.flags = 0x2010;
    CHECK_FALSE(Draws(s));
    s = Open(), s.closing = 2;
    CHECK_FALSE(Draws(s));
    s = Open(), s.state = 3;   // (closing: still up)
    CHECK(IsUp(s, Up::state));
    CHECK_FALSE(IsUp(Closed(), Up::state));
    CHECK_FALSE(IsUp(Closed(), Up::draws));

    std::map<std::uint64_t, std::uint8_t> mem;
    const auto put = [&](std::uint64_t a, const void* p, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) mem[a + i] = static_cast<const std::uint8_t*>(p)[i];
    };
    const Read read = [&](std::uint64_t a, void* out, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) {
            const auto it = mem.find(a + i);
            if (it == mem.end()) return false;
            static_cast<std::uint8_t*>(out)[i] = it->second;
        }
        return true;
    };
    const std::uint64_t screen = 0x1000, vt = 0x84c091f8;
    put(screen, &vt, 8);
    const std::uint8_t st = 2, cl = 0, en = 1, hi = 0;
    const std::uint16_t fl = 0x10;
    put(screen + addr::kState, &st, 1), put(screen + addr::kClosing, &cl, 1), put(screen + addr::kEnabled, &en, 1);
    put(screen + addr::kHide, &hi, 1), put(screen + addr::kFlags, &fl, 2);
    const auto r = ReadScreen(read, screen, vt);
    REQUIRE(r.has_value());
    CHECK(*r == Open());
    CHECK_FALSE(ReadScreen(read, screen, 0x84c08e60).has_value());   // (another object now)
    CHECK_FALSE(ReadScreen(read, 0, vt).has_value());
    CHECK_FALSE(ReadScreen(read, 0x2000, vt).has_value());   // (not readable)
    CHECK_FALSE(ReadScreen(Read{}, screen, vt).has_value());
}

TEST_CASE("talk half: her Farore box keeps the split, in her half, her pad on it (B100)") {
    Keeper k;
    std::vector<std::string> lines;
    CHECK(k.Step(Frame(100, false, 0), &lines) == Out{});
    // her item press starts the event; the box comes up 6 frames later
    Out o = k.Step(Frame(101, true, 1), &lines);
    CHECK(o.keep);   // (the wait: no whole flash before her box)
    CHECK(o.seat == 1);
    CHECK(o.pad == 1);
    CHECK(o.hold_seat == 1);
    CHECK(Has(lines, "talk half: player 2 started an event (frame 101)"));
    CHECK(Has(lines, "player 2's pad works the game's text now (own"));
    for (std::uint64_t f = 102; f < 107; f++) CHECK(k.Step(Frame(f, true, 1), &lines).keep);
    lines.clear();
    o = k.Step(Frame(107, true, 1, Open()), &lines);
    CHECK(o == Out{true, 1, 1, 1});
    CHECK(Has(lines, "MessageDialogScreen up in player 2's event, 6 frames after it began (state 2 closing 0 draws 1, watched)"));
    // it stays up for 26 s (1040 frames at 40 fps): kept, hers
    for (std::uint64_t f = 108; f < 1148; f++) CHECK(k.Step(Frame(f, true, 1, Open())) == Out{true, 1, 1, 1});
    // between two pages: down 10 frames still split
    for (std::uint64_t f = 1148; f <= 1157; f++) CHECK(k.Step(Frame(f, true, 1)).keep);
    CHECK(k.Step(Frame(1158, true, 1, Open())).keep);
    // her last A: down for good, the event goes on (the Farore demo, if any): whole as before, her pad still on it
    for (std::uint64_t f = 1159; f <= 1168; f++) CHECK(k.Step(Frame(f, true, 1)).keep);
    lines.clear();
    o = k.Step(Frame(1169, true, 1), &lines);
    CHECK_FALSE(o.keep);
    CHECK(o.seat == -1);
    CHECK(o.pad == 1);
    CHECK(o.hold_seat == -1);
    CHECK(Has(lines, "released: her text box is down"));
    // the event ends: each pad its own
    lines.clear();
    CHECK(k.Step(Frame(1200, false, 0), &lines) == Out{});
    CHECK(Has(lines, "each player's pad is their own again"));
}

TEST_CASE("talk half: player 1's sign dialog stays split in P1's half while cutscenes go whole") {
    // Player 1 reads a sign: split stays active in P1's half (seat 0), P1 pad stays 0, P2 not held.
    Keeper k;
    std::vector<std::string> lines;
    In sign_wait = Frame(1, true, 0, Closed());
    sign_wait.event_name = "SignboardCheck";
    CHECK(k.Step(sign_wait, &lines) == Out{true, 0, 0, -1});
    In sign_open = Frame(2, true, 0, Open());
    sign_open.event_name = "SignboardCheck";
    CHECK(k.Step(sign_open, &lines) == Out{true, 0, 0, -1});
    CHECK(Has(lines, "the views stay split: player 1's"));
    // Real cutscene (Dm_*) always goes whole, even if a dialog box is up.
    Keeper kc;
    In cut = Frame(10, true, 0, Open());
    cut.event_name = "Dm_KokiriIntro";
    CHECK(kc.Step(cut) == Out{});
    Keeper forest_intro;
    In meeting = Frame(12, true, 1, Open());
    meeting.event_name = "KokiriForest_StopInFrontOfLinkHouse";
    CHECK(forest_intro.Step(meeting) == Out{});
    for (int starter : {0, 1}) {
        Keeper chest;
        In prize = Frame(20, true, starter, Open());
        prize.event_name = "KokiriForest_TreasureBox_NaviChatOff";
        CHECK(chest.Step(prize) == (starter ? Out{false, -1, 1, 1} : Out{}));
    }
    // Unknown P1 event with no dialog box stays whole.
    Keeper ku;
    CHECK(ku.Step(Frame(1, true, 0, Closed())) == Out{});
    // No split or master switch off changes nothing.
    Keeper k2;
    In in = Frame(1, true, 1, Open());
    in.split = false;   // (single player, the normal co-op launch, or one view)
    CHECK(k2.Step(in) == Out{});
    Keeper k3(Sw({{"LICHII_COOP_LOCAL_TALK_HALF", "0"}}));
    for (std::uint64_t f = 1; f < 30; f++) CHECK(k3.Step(Frame(f, true, 1, Open())) == Out{});
}

TEST_CASE("talk half: the Great Deku Tree greeting stays whole for subtitles and late interactive dialogue") {
    for (int starter : {0, 1}) {
        Keeper greeting;
        for (const auto frame : {1, 41, 1046, 3076, 3200, 3550, 3700, 4500, 6100}) {
            auto in = Frame(frame, true, starter, frame == 3200 || frame == 3700 ? Open() : Closed());
            in.event_name = "KokiriForest_Meet_DekuTree_MeetDekuTree_01";
            CHECK(greeting.Step(in) == (starter ? Out{false, -1, 1, 1} : Out{}));
        }
        CHECK(greeting.Step(Frame(6200, false, 0)) == Out{});
    }
    CHECK(IsSplitSafeTalkEvent("Npc_Kokiri_Mido_Child_DC0_TT"));
}

TEST_CASE("talk half: a dungeon arrival and the Scrub shutter stay whole through scripted dialogue") {
    for (const std::string_view name : {"InsideTheDekuTree_Arrive", "Talk_Deku_01_Attacked"}) {
        for (int starter : {0, 1}) {
            Keeper arrival;
            const bool p2_talk = starter && name == "Talk_Deku_01_Attacked";
            for (int frame : {1, 90, 110, 150, 350}) {
                auto in = Frame(frame, true, starter, frame == 90 || frame == 150 ? Open() : Closed());
                in.event_name = name;
                CHECK(arrival.Step(in) == (p2_talk ? Out{false, -1, 1, 1} : Out{}));
            }
            CHECK(arrival.Step(Frame(360, false, 0)) == Out{});
        }
    }
    CHECK(IsSplitSafeTalkEvent("Talk_Deku_01"));
}

TEST_CASE("talk half: the parent of a boss introduction keeps the native camera throughout the scene") {
    for (int starter : {0, 1}) {
        Keeper k;
        auto in = Frame(1, true, starter, Closed());
        in.event_name = "InsideTheDekuTree_BossArea_ShutIn";
        CHECK(k.Step(in) == Out{});
        CHECK(k.Step(Frame(2, true, starter, Open())) == Out{});
        CHECK(k.Step(Frame(3, true, starter, Closed())) == Out{});
    }
}

TEST_CASE("talk half: Gohma's appearance and defeat have no private dialogue wait") {
    for (const char* name : {"InsideTheDekuTree_BossAppear", "InsideTheDekuTree_BossDie"}) {
        for (int starter : {0, 1}) {
            Keeper scene;
            for (int frame : {1, 2, 40, 41, 1197}) {
                auto in = Frame(frame, true, starter, frame == 2 ? Open() : Closed());
                in.event_name = name;
                CHECK(scene.Step(in) == Out{});
            }
            CHECK(scene.Step(Frame(1198, false, 0)) == Out{});
        }
    }
    CHECK_FALSE(IsCutsceneEvent("InsideTheDekuTree_BossAppear_Effect"));
}

TEST_CASE("talk half: the Kokiri shop transaction stays whole when its text closes and reopens") {
    for (int buyer : {0, 1}) {
        Keeper shop;
        for (const auto frame : {1, 5, 569, 946, 1344, 1365, 1697, 1760, 2003, 2015}) {
            auto in = Frame(frame, true, buyer, (frame == 5 || frame == 946 || frame == 1365 || frame == 1760 ||
                                                   frame == 2015) ? Open() : Closed());
            in.event_name = "Npc_Kokiri_001_Shop_Child_DC0_TT";
            CHECK(shop.Step(in) == (buyer ? Out{false, -1, 1, 1} : Out{}));
        }
        CHECK(shop.Step(Frame(2016, false, 0)) == Out{});
    }
    CHECK(IsSplitSafeTalkEvent("Npc_Kokiri_011_Child_D_T"));
    CHECK(IsSplitSafeTalkEvent("Shop_Advice"));
}

TEST_CASE("talk half: item presentation keeps the collector's controls until a disconnect or a story event") {
    for (const auto name : {"Dm_SY_Get", "Dm_SY_GetInEvent", "Dm_SY_Treasurebox", "Dm_SY_TreasureboxSmall",
                            "Dm_SY_ShopGet", "Npc_Kokiri_001_Shop_Child_DC0_TT", "Get_StoneOfForest_GetSword"}) {
        auto in = Frame(1, true, 1, Open());
        in.event_name = name;
        Keeper off(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_PAD", "off"}}));
        CHECK(off.Step(in) == Out{});
        Keeper item;
        CHECK(item.Step(in) == Out{false, -1, 1, 1});
        in.in_play[1] = false;
        CHECK(item.Step(in) == Out{});
        in.in_play[1] = true;
        CHECK(item.Step(in) == Out{});
        Keeper next;
        CHECK(next.Step(in) == Out{false, -1, 1, 1});
        in.event_name = "Dm_KokiriIntro";
        CHECK(next.Step(in) == Out{});
    }
    Keeper without;
    auto in = Frame(1, true, 1, Open());
    in.event_name = "Dm_SY_Get_WithoutPlayer";
    CHECK(CoopLocalItemEvent::RetainsPlayers(in.event_name));
    CHECK(without.Step(in) == Out{});
}

TEST_CASE("talk half: a cutscene she started with no text box goes whole after the wait") {
    Keeper k;
    std::vector<std::string> lines;
    for (std::uint64_t f = 10; f < 50; f++) CHECK(k.Step(Frame(f, true, 1), &lines).keep);
    Out o = k.Step(Frame(50, true, 1), &lines);
    CHECK_FALSE(o.keep);
    CHECK(o.pad == 1);
    CHECK(Has(lines, "no watched screen came up in player 2's event within 40 frames"));
    CHECK(Has(lines, "released: no text box came up"));
    // a box that comes up later in her event takes the split back
    o = k.Step(Frame(80, true, 1, Open()), &lines);
    CHECK(o.keep);
    CHECK(o.seat == 1);
    // WAIT=0: whole at once until a box is up
    Keeper k0(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_WAIT", "0"}}));
    CHECK_FALSE(k0.Step(Frame(1, true, 1)).keep);
    CHECK(k0.Step(Frame(2, true, 1, Open())).keep);
}

TEST_CASE("talk half: only the watched screens count, and _SCREENS widens it") {
    Keeper k(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_WAIT", "0"}}));
    std::vector<std::string> lines;
    CHECK_FALSE(k.Step(Frame(1, true, 1, Closed(), Open()), &lines).keep);   // (a demo line: not watched by default)
    CHECK(Has(lines, "UIMessageDemoScreen up in player 2's event, 0 frames after it began (state 2 closing 0 draws 1, not watched)"));
    Keeper k2(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_WAIT", "0"}, {"LICHII_COOP_LOCAL_TALK_HALF_SCREENS", "talk,demo"}}));
    CHECK(k2.Step(Frame(1, true, 1, Closed(), Open())).keep);
    // an unknown screen (not noted yet) never counts
    Keeper k3(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_WAIT", "0"}}));
    CHECK_FALSE(k3.Step(Frame(1, true, 1, std::nullopt)).keep);
    // _UP=draws: an open but hidden box is not up
    Keeper k4(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_WAIT", "0"}, {"LICHII_COOP_LOCAL_TALK_HALF_UP", "draws"}}));
    ScreenState hidden = Open();
    hidden.hide = 1;
    CHECK_FALSE(k4.Step(Frame(1, true, 1, hidden)).keep);
    CHECK(k4.Step(Frame(2, true, 1, Open())).keep);
}

TEST_CASE("talk half: the view and pad switches are separate") {
    Keeper v(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_VIEW", "0"}}));
    Out o = v.Step(Frame(1, true, 1, Open()));
    CHECK_FALSE(o.keep);
    CHECK(o.pad == 1);
    Keeper p(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_PAD", "0"}}));
    o = p.Step(Frame(1, true, 1, Open()));
    CHECK(o.keep);
    CHECK(o.pad == 0);
}

TEST_CASE("talk half: her seat leaving or her pad going releases it") {
    Keeper k;
    std::vector<std::string> lines;
    CHECK(k.Step(Frame(1, true, 1, Open()), &lines).keep);
    In gone = Frame(2, true, 1, Open());
    gone.in_play[1] = false;
    lines.clear();
    CHECK(k.Step(gone, &lines) == Out{});
    CHECK(Has(lines, "released: player 2 is not in play"));
    CHECK(Has(lines, "each player's pad is their own again (player 2 is not in play)"));
    CHECK(k.Step(Frame(3, true, 1, Open())) == Out{});   // (the event is not hers any more until it ends)
    CHECK(k.Step(Frame(4, false, 0)) == Out{});
    CHECK(k.Step(Frame(5, true, 1, Open())).keep);   // (her next one is)
    // a starter that is not in play at the event's start, or no seat: player 1's
    Keeper k2;
    In notin = Frame(1, true, 1, Open());
    notin.in_play[1] = false;
    CHECK(k2.Step(notin) == Out{});
    Keeper k3;
    CHECK(k3.Step(Frame(1, true, 5, Open())) == Out{});
}

TEST_CASE("talk half: the probe can be quiet, the change lines stay") {
    Keeper k(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_PROBE", "0"}}));
    std::vector<std::string> lines;
    k.Step(Frame(1, true, 1), &lines);
    k.Step(Frame(2, true, 1, Open()), &lines);
    CHECK_FALSE(Has(lines, "started an event"));
    CHECK_FALSE(Has(lines, "MessageDialogScreen up"));
    CHECK(Has(lines, "the views stay split"));
    CHECK(Has(lines, "pad works the game's text now"));
    // the probe says 12 screen changes an event at most
    Keeper q(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_GAP", "0"}}));
    std::vector<std::string> many;
    for (std::uint64_t f = 1; f < 60; f++) q.Step(Frame(f, true, 1, f % 2 ? Open() : Closed()), &many);
    int ups = 0;
    for (const std::string& l : many)
        if (l.find("MessageDialogScreen") != std::string::npos && l.find("frames after it began") != std::string::npos) ups++;
    CHECK(ups == 12);
}

TEST_CASE("talk half: her box's place is the bottom middle of her own half") {
    const Switches s = Sw({});
    const auto f = FitFor(s, 1, 0x84c091f8, kSide.data(), 2, kW, kH);
    REQUIRE(f.has_value());
    // Companion screens (UITalkScreen / UIMessageLogScreen01) also fit in the reader's half.
    CHECK(FitFor(s, 1, 0x84c0ffb0, kSide.data(), 2, kW, kH).has_value());
    CHECK(FitFor(s, 1, 0x84c09a10, kSide.data(), 2, kW, kH).has_value());
    // Player 1's own dialog (seat 0) fits at the bottom middle of player 1's half.
    const auto fp1 = FitFor(s, 0, 0x84c091f8, kSide.data(), 2, kW, kH);
    REQUIRE(fp1.has_value());
    CHECK((fp1->tx - fp1->sx + 1.0) / 2.0 * kW == doctest::Approx(0.0));
    // her half is x 960..1920: the 16:9 layout as large as fits (960 x 540) at its bottom
    CHECK(f->sx == doctest::Approx(0.5));
    CHECK(f->sy == doctest::Approx(0.5));
    const double left = (f->tx - f->sx + 1.0) / 2.0 * kW, bottom = (1.0 - (f->ty - f->sy)) / 2.0 * kH;
    CHECK(left == doctest::Approx(960.0));
    CHECK(bottom == doctest::Approx(1080.0));
    // the same as rc2hud-10's FitIn at that side
    const CoopLocalSplit::Fit g = CoopLocalRoute::FitIn(kSide[1], kW, kH, kAt, CoopLocalRoute::Shape::box);
    CHECK(f->tx == doctest::Approx(g.tx));
    CHECK(f->ty == doctest::Approx(g.ty));
    // stacked: her half is the bottom one
    const auto st = FitFor(s, 1, 0x84c091f8, kStack.data(), 2, kW, kH);
    REQUIRE(st.has_value());
    CHECK(st->ty < 0.0);
    // stretch
    const auto sh = FitFor(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_FIT", "stretch"}}), 1, 0x84c091f8, kSide.data(), 2, kW, kH);
    REQUIRE(sh.has_value());
    const CoopLocalSplit::Fit h = CoopLocalSplit::HudFit(kSide[1], kW, kH);
    CHECK(sh->sx == doctest::Approx(h.sx));
    CHECK(sh->tx == doctest::Approx(h.tx));
    // nothing: no seat, a screen not watched, no view for her, off
    CHECK_FALSE(FitFor(s, -1, 0x84c091f8, kSide.data(), 2, kW, kH).has_value());
    CHECK_FALSE(FitFor(s, 1, 0x84c08e60, kSide.data(), 2, kW, kH).has_value());
    CHECK_FALSE(FitFor(s, 1, 0x84c0d7c8, kSide.data(), 2, kW, kH).has_value());
    CHECK_FALSE(FitFor(s, 1, 0x84c091f8, kSide.data(), 1, kW, kH).has_value());
    CHECK_FALSE(FitFor(s, 1, 0x84c091f8, nullptr, 2, kW, kH).has_value());
    CHECK_FALSE(FitFor(Sw({{"LICHII_COOP_LOCAL_TALK_HALF", "0"}}), 1, 0x84c091f8, kSide.data(), 2, kW, kH).has_value());
    CHECK(FitFor(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_SCREENS", "demo"}}), 1, 0x84c08e60, kSide.data(), 2, kW, kH).has_value());
}

TEST_CASE("talk half: own pad: her buttons work the text, his wait, his plus and minus stay") {
    PadGuard g;
    std::int32_t st[4] = {0, 0, 0, 0};
    // before her event: his word as it is
    CHECK(g.Step(0, PadMode::own, kA | kB, st, std::nullopt) == (kA | kB));
    // her event begins while he holds nothing and she still holds ZR (her cast): ZR waits until she lets go
    CHECK(g.Step(1, PadMode::own, 0, st, Other{kZR, {}}) == 0);
    CHECK(g.Step(1, PadMode::own, 0, st, Other{kZR, {}}) == 0);
    CHECK(g.Step(1, PadMode::own, 0, st, Other{0, {}}) == 0);
    // her A advances the text; his A never does
    CHECK(g.Step(1, PadMode::own, 0, st, Other{kA, {}}) == kA);
    CHECK(g.Step(1, PadMode::own, kA, st, Other{0, {}}) == 0);
    CHECK(g.Step(1, PadMode::own, kA | kPlus, st, Other{0, {}}) == kPlus);
    CHECK(g.Step(1, PadMode::own, kMinus, st, Other{kB, {}}) == (kMinus | kB));
    CHECK(g.APresses() == 1);
    CHECK(g.Presses() == 2);
    // her stick moves a choice; his does not
    std::int32_t his[4] = {20000, 0, 0, 0};
    g.Step(1, PadMode::own, 0, his, Other{0, {0, -20000, 0, 0}});
    CHECK(his[0] == 0);
    CHECK(his[1] == -20000);
    // her event ends while he holds A: his A waits until he lets go; his stick works at once
    std::int32_t walk[4] = {20000, 0, 0, 0};
    CHECK(g.Step(0, PadMode::own, kA | kZR, walk, std::nullopt) == kZR);
    CHECK(walk[0] == 20000);
    CHECK(g.Step(0, PadMode::own, kA, st, std::nullopt) == 0);
    CHECK(g.Step(0, PadMode::own, 0, st, std::nullopt) == 0);
    CHECK(g.Step(0, PadMode::own, kA, st, std::nullopt) == kA);
    CHECK(g.Idle());
}

TEST_CASE("talk half: her stick held at her event's start waits for rest, either mode, a lost pad, off") {
    PadGuard g;
    std::int32_t st[4] = {0, 0, 0, 0};
    g.Step(1, PadMode::own, 0, st, Other{0, {0, 30000, 0, 0}});   // (still walking when her box opened)
    CHECK(st[1] == 0);
    std::int32_t st2[4] = {0, 0, 0, 0};
    g.Step(1, PadMode::own, 0, st2, Other{0, {0, 0, 0, 0}});
    std::int32_t st3[4] = {0, 0, 0, 0};
    g.Step(1, PadMode::own, 0, st3, Other{0, {0, 30000, 0, 0}});
    CHECK(st3[1] == 30000);
    // either: both pads (the general menu merge's rule for sticks)
    PadGuard e;
    std::int32_t s4[4] = {0, 0, 0, 0};
    CHECK(e.Step(1, PadMode::either, 0, s4, Other{0, {}}) == 0);
    CHECK(e.Step(1, PadMode::either, kB, s4, Other{kA, {}}) == (kA | kB));
    // her pad not read (lost this frame): his own word
    PadGuard l;
    CHECK(l.Step(1, PadMode::own, kA, nullptr, std::nullopt) == kA);
    CHECK(l.Idle());
    // off: his own word
    PadGuard o;
    CHECK(o.Step(1, PadMode::off, kX, nullptr, Other{kA, {}}) == kX);
    CHECK(o.Idle());
}

TEST_CASE("talk half: the game side: screens noted, the keeper, the fit and her pad") {
    std::map<std::uint64_t, std::uint8_t> mem;
    const auto put = [&](std::uint64_t a, const void* p, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) mem[a + i] = static_cast<const std::uint8_t*>(p)[i];
    };
    const Read read = [&](std::uint64_t a, void* out, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) {
            const auto it = mem.find(a + i);
            if (it == mem.end()) return false;
            static_cast<std::uint8_t*>(out)[i] = it->second;
        }
        return true;
    };
    const std::uint64_t screen = 0x5000, vt = 0x84c0ffb0;
    put(screen, &vt, 8);
    std::uint8_t state = 0;
    const std::uint8_t zero = 0, one = 1;
    const std::uint16_t fl = 0x10;
    put(screen + addr::kState, &state, 1), put(screen + addr::kClosing, &zero, 1), put(screen + addr::kEnabled, &one, 1);
    put(screen + addr::kHide, &zero, 1), put(screen + addr::kFlags, &fl, 2);

    Live live(Sw({}));
    std::vector<std::string> said;
    const auto say = [&](const std::string& l) { said.push_back(l); };
    std::uint64_t her = kA;
    const auto pad = [&](int k, std::uint64_t* b, std::int32_t* s) {
        if (k != 1) return false;
        *b = her;
        for (int i = 0; i < 4; i++) s[i] = 0;
        return true;
    };
    // single player / no event: the word as it is
    CHECK(live.OnPad(kA, nullptr, pad) == kA);
    live.NoteScreen(0x84c0d7c8, 0x9000);   // (not a text box: ignored)
    live.NoteScreen(vt, screen);
    In in;
    in.split = true, in.event = true, in.starter = 1, in.frame = 1, in.in_play = {true, true, false, false};
    CHECK(live.Step(in, read, say));   // (the wait)
    CHECK(live.PadOwner() == 1);
    state = 2;
    put(screen + addr::kState, &state, 1);
    in.frame = 2;
    CHECK(live.Step(in, read, say));
    const auto f = live.FitFor(vt, kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep, say);
    REQUIRE(f.has_value());
    CHECK(Has(said, "talk half: the game's UITalkScreen in player 2's half, bottom middle"));
    CHECK_FALSE(live.FitFor(0x84c0d7c8, kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep, say).has_value());
    // her A is held from before: waits; then let go and pressed again: passes
    CHECK(live.OnPad(0, nullptr, pad) == 0);
    her = 0;
    CHECK(live.OnPad(kB, nullptr, pad) == 0);
    her = kA;
    CHECK(live.OnPad(kB, nullptr, pad) == kA);
    // the event ends: her presses said, his word back
    in.event = false, in.frame = 3;
    CHECK_FALSE(live.Step(in, read, say));
    CHECK(Has(said, "talk half: player 2's presses passed to the game's text so far: 1 (A 1)"));
    CHECK(live.PadOwner() == 0);
    her = 0;
    CHECK(live.OnPad(kX, nullptr, pad) == 0);   // (his X held as the owner changed: waits until let go)
    CHECK(live.OnPad(0, nullptr, pad) == 0);
    CHECK(live.OnPad(kX, nullptr, pad) == kX);
    // a screen object made again at the same place with another class is not read
    const std::uint64_t other_vt = 0x84c0d7c8;
    put(screen, &other_vt, 8);
    in.event = true, in.frame = 10;
    Live l2(Sw({{"LICHII_COOP_LOCAL_TALK_HALF_WAIT", "0"}}));
    l2.NoteScreen(vt, screen);
    CHECK_FALSE(l2.Step(in, read, say));
    // the master switch off: nothing noted, nothing kept, the word as it is
    Live off(Sw({{"LICHII_COOP_LOCAL_TALK_HALF", "0"}}));
    off.NoteScreen(vt, screen);
    CHECK_FALSE(off.Step(in, read, say));
    CHECK(off.PadOwner() == 0);
    CHECK(off.OnPad(kX, nullptr, pad) == kX);
}

TEST_CASE("Poe questions go to the confirmed extra drinker until the prompt ends") {
    using namespace CoopLocalTalkHalf;
    Live live(Sw({}));
    In base;
    base.split = true;
    base.in_play[1] = true;
    for (const auto* cmd : {"Wait", "DemoOutBottle", "DemoDrinkBottle", "DemoOutBottleBlueFire", "DemoOutBottleFairy"}) {
        auto in = base;
        live.BottleQuestion(in, 1, cmd);
        CHECK_FALSE(in.event);
    }
    for (int seat : {-1, 0, 2, kSeats}) {
        auto in = base;
        live.BottleQuestion(in, seat, "DemoOutBottleBigPoe");
        CHECK_FALSE(in.event);
    }
    auto in = base;
    in.event = true;
    in.event_name = "Dm_SY_Get";
    live.BottleQuestion(in, 1, "DemoOutBottleBigPoe");
    CHECK(in.starter == 0);
    CHECK(in.event_name == "Dm_SY_Get");
    in = base;
    live.BottleQuestion(in, 1, "DemoOutBottleBigPoe");
    Keeper keeper(Sw({}));
    auto out = keeper.Step(in);
    CHECK(out.pad == 1);
    CHECK(out.hold_seat == 1);
    in.screens[0] = Open();
    ++in.frame;
    out = keeper.Step(in);
    CHECK(out.seat == 1);
    CHECK(out.pad == 1);
    for (const auto* cmd : {"DemoOutBottleBigPoe-Ed", "", "Wait", "DemoDrinkBottle", "DemoDrinkBottle-Ed"}) {
        auto follow = base;
        follow.screens[0] = Open();
        live.BottleQuestion(follow, 1, cmd);
        out = keeper.Step(follow);
        CHECK(out.seat == 1);
        CHECK(out.pad == 1);
    }
    live.BottleQuestion(base, -1, {});
    live.BottleQuestion(base, 1, "DemoDrinkBottle");
    CHECK_FALSE(base.event);
    out = keeper.Step(base);
    CHECK(out.pad == 0);
    CHECK(out.hold_seat == -1);
}
