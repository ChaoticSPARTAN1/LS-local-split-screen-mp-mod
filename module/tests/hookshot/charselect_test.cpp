// SPDX-License-Identifier: GPL-3.0-or-later
// The character selector (hookshot/src/coop_charselect.h) and the shared choice (lichii/hook/coop_character.h).
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "coop_character.h"
#include "coop_charselect.h"

using namespace CoopCharSelect;
using CoopCharacter::Character;
using CoopCharacter::Pick;

namespace {

Pick LinkIn(const char* tunic) {
    Pick p;
    p.tunic = tunic;
    return p;
}
Pick Saria() {
    Pick p;
    p.character = Character::saria;
    return p;
}
Keys::Out Press(bool a, bool b, Dir d = Dir::none) {
    Keys::Out k;
    k.a = a;
    k.b = b;
    k.dir = d;
    return k;
}
Keys::Out A() { return Press(true, false); }
Keys::Out B() { return Press(false, true); }
Keys::Out Go(Dir d) { return Press(false, false, d); }

}  // namespace

TEST_CASE("character: text form, parse and tunic names") {
    CHECK(CoopCharacter::Text(LinkIn("blue")) == "link blue");
    CHECK(CoopCharacter::Text(Saria()) == "saria");
    CHECK(CoopCharacter::Parse("link blue") == LinkIn("blue"));
    CHECK(CoopCharacter::Parse("  Link:Red ") == LinkIn("red"));
    CHECK(CoopCharacter::Parse("LINK") == LinkIn("green"));
    CHECK(CoopCharacter::Parse("link mauve") == LinkIn("green"));
    CHECK(CoopCharacter::Parse("Saria") == Saria());
    CHECK_FALSE(CoopCharacter::Parse("zelda").has_value());
    CHECK_FALSE(CoopCharacter::Parse("").has_value());
    CHECK(CoopCharacter::TunicIndex("GREEN") == 0u);
    CHECK(CoopCharacter::TunicIndex("black") == CoopCharacter::kTunics.size() - 1);
    CHECK_FALSE(CoopCharacter::TunicIndex("gree").has_value());
    for (const auto t : CoopCharacter::kTunics) {
        CHECK(CoopCharacter::Parse(CoopCharacter::Text(LinkIn(std::string(t).c_str())))->tunic == t);
    }
}

TEST_CASE("character: wire value round trip, unknown values refused") {
    for (const auto t : CoopCharacter::kTunics) {
        const Pick l = LinkIn(std::string(t).c_str());
        CHECK(CoopCharacter::FromWire(CoopCharacter::ToWire(l)) == l);
    }
    CHECK(CoopCharacter::FromWire(CoopCharacter::ToWire(Saria()))->character == Character::saria);
    CHECK_FALSE(CoopCharacter::FromWire(0x200).has_value());
    CHECK_FALSE(CoopCharacter::FromWire(0x0FF).has_value());
    CHECK(CoopCharacter::kWirePart > 16);   // never one of CoopLook's part numbers
}

TEST_CASE("character: the switch's words") {
    CHECK(CoopCharacter::ModeFrom(nullptr) == CoopCharacter::Mode::on);
    CHECK(CoopCharacter::ModeFrom("1") == CoopCharacter::Mode::on);
    CHECK(CoopCharacter::ModeFrom("0") == CoopCharacter::Mode::off);
    CHECK(CoopCharacter::ModeFrom("off") == CoopCharacter::Mode::off);
    CHECK(CoopCharacter::ModeFrom("split") == CoopCharacter::Mode::split);
}

TEST_CASE("character: the shared choice, per seat, with its version and picking flag") {
    CoopCharacter::ResetForTests();
    CHECK_FALSE(CoopCharacter::Of(0).has_value());
    CHECK_FALSE(CoopCharacter::Of(1).has_value());
    const auto v0 = CoopCharacter::Version();
    CoopCharacter::Set(1, Saria());
    CHECK(CoopCharacter::IsSaria(1));
    CHECK_FALSE(CoopCharacter::IsSaria(0));
    const auto v1 = CoopCharacter::Version();
    CHECK(v1 != v0);
    CoopCharacter::Set(1, Saria());   // the same again: no change
    CHECK(CoopCharacter::Version() == v1);
    CoopCharacter::Set(0, LinkIn("red"));
    CHECK(CoopCharacter::Of(0) == LinkIn("red"));
    CoopCharacter::Clear(1);
    CHECK_FALSE(CoopCharacter::Of(1).has_value());
    CoopCharacter::Set(7, Saria());   // no such seat: nothing
    CHECK_FALSE(CoopCharacter::Of(7).has_value());
    CHECK_FALSE(CoopCharacter::Picking(1));
    CoopCharacter::SetPicking(1, true);
    CHECK(CoopCharacter::Picking(1));
    CoopCharacter::ResetForTests();
    CHECK_FALSE(CoopCharacter::Picking(1));
    CHECK_FALSE(CoopCharacter::Of(0).has_value());
}

TEST_CASE("charselect keys: presses, the held A at opening, the direction repeat") {
    Keys k;
    k.Arm({kA, 0, 0});   // the A that opened it, still held
    CHECK_FALSE(k.Step({kA, 0, 0}, 0).a);
    CHECK_FALSE(k.Step({0, 0, 0}, 10).any());
    CHECK(k.Step({kA, 0, 0}, 20).a);   // a new press
    CHECK_FALSE(k.Step({kA, 0, 0}, 30).a);
    CHECK(k.Step({kB, 0, 0}, 40).b);
    // a direction: once, then again after the first wait, then every repeat
    CHECK(k.Step({kRight, 0, 0}, 1000).dir == Dir::right);
    CHECK(k.Step({kRight, 0, 0}, 1000 + Keys::kRepeatFirstMs - 1).dir == Dir::none);
    CHECK(k.Step({kRight, 0, 0}, 1000 + Keys::kRepeatFirstMs).dir == Dir::right);
    CHECK(k.Step({kRight, 0, 0}, 1000 + Keys::kRepeatFirstMs + 10).dir == Dir::none);
    CHECK(k.Step({kRight, 0, 0}, 1000 + Keys::kRepeatFirstMs + Keys::kRepeatMs).dir == Dir::right);
    CHECK(k.Step({0, 0, 0}, 3000).dir == Dir::none);
    // the stick, by its values and by the stick's own direction bits
    CHECK(k.Step({0, -30000, 0}, 4000).dir == Dir::left);
    CHECK(k.Step({0, 0, 0}, 4010).dir == Dir::none);
    CHECK(k.Step({0, 0, 20000}, 4020).dir == Dir::up);
    CHECK(k.Step({0, 0, 0}, 4030).dir == Dir::none);
    CHECK(k.Step({kStickDown, 0, 0}, 4040).dir == Dir::down);
    CHECK(k.Step({0, 0, 0}, 4050).dir == Dir::none);
    CHECK(k.Step({0, 9000, 0}, 4060).dir == Dir::none);   // a small tilt is no press
    // a direction held at opening counts only once let go
    Keys h;
    h.Arm({kLeft, 0, 0});
    CHECK(h.Step({kLeft, 0, 0}, 0).dir == Dir::none);
    CHECK(h.Step({kLeft, 0, 0}, 5000).dir == Dir::none);
    CHECK(h.Step({0, 0, 0}, 5010).dir == Dir::none);
    CHECK(h.Step({kLeft, 0, 0}, 5020).dir == Dir::left);
}

TEST_CASE("charselect: one press keeps the last choice") {
    Selector s;
    s.Open(Why::title_continue, {{0, LinkIn("blue")}});
    REQUIRE(s.open());
    CHECK(s.Press(0, A()) == Selector::Result::done);
    const auto picks = s.Take();
    REQUIRE(picks.size() == 1);
    CHECK(picks[0].pick == LinkIn("blue"));
    CHECK_FALSE(s.open());
}

TEST_CASE("charselect: Left and Right change the character, Down reaches Link's tunic") {
    Selector s;
    s.Open(Why::title_new, {{0, LinkIn("green")}});
    CHECK(s.Press(0, Go(Dir::down)) == Selector::Result::changed);
    CHECK(s.PanelOf(0)->row == Row::tunic);
    CHECK(s.Press(0, Go(Dir::right)) == Selector::Result::changed);
    CHECK(s.PanelOf(0)->pick.tunic == "red");
    CHECK(s.Press(0, Go(Dir::left)) == Selector::Result::changed);
    CHECK(s.Press(0, Go(Dir::left)) == Selector::Result::changed);   // round the list
    CHECK(s.PanelOf(0)->pick.tunic == "black");
    CHECK(s.Press(0, Go(Dir::down)) == Selector::Result::none);      // no row below
    CHECK(s.Press(0, Go(Dir::up)) == Selector::Result::changed);
    CHECK(s.Press(0, Go(Dir::right)) == Selector::Result::changed);
    CHECK(s.PanelOf(0)->pick.character == Character::saria);
    CHECK(s.PanelOf(0)->pick.tunic == "black");                      // kept for when she goes back to Link
    CHECK(s.Press(0, Go(Dir::down)) == Selector::Result::none);      // Saria has no tunic row
    CHECK(s.PanelOf(0)->row == Row::character);
    CHECK(s.Press(0, Go(Dir::left)) == Selector::Result::changed);
    CHECK(s.PanelOf(0)->pick == LinkIn("black"));
}

TEST_CASE("charselect: choosing Saria on the tunic row goes back to the character row") {
    Pick p = LinkIn("red");
    CHECK(Turn(p, Row::character, 1).character == Character::saria);
    CHECK(Turn(Turn(p, Row::character, 1), Row::character, -1) == p);
    CHECK(Turn(p, Row::tunic, 1).tunic == "orange");
    CHECK(Turn(LinkIn("green"), Row::tunic, -1).tunic == "black");
    CHECK(Turn(LinkIn("nonsense"), Row::tunic, 1).tunic == "red");
}

TEST_CASE("charselect: B before ready closes on the title and the menu, never for a join") {
    Selector s;
    s.Open(Why::title_new, {{0, LinkIn("green")}});
    CHECK(s.Press(0, B()) == Selector::Result::cancelled);
    CHECK_FALSE(s.open());
    s.Open(Why::menu, {{0, LinkIn("green")}, {1, Saria()}});
    CHECK(s.Press(1, B()) == Selector::Result::none);   // player 2 cannot close it for everyone
    CHECK(s.open());
    CHECK(s.Press(0, B()) == Selector::Result::cancelled);
    s.Open(Why::join, {{1, Saria()}});
    CHECK(s.Press(1, B()) == Selector::Result::none);
    CHECK(s.open());
}

TEST_CASE("charselect: two players, each with their own panel, done when both are ready") {
    Selector s;
    s.Open(Why::title_continue, {{0, LinkIn("blue")}, {1, Saria()}});
    CHECK(s.Press(0, A()) == Selector::Result::ready);
    CHECK(s.Press(0, Go(Dir::right)) == Selector::Result::none);   // ready: no changes
    CHECK(s.Press(0, B()) == Selector::Result::unready);
    CHECK(s.Press(0, A()) == Selector::Result::ready);
    CHECK(s.Press(3, A()) == Selector::Result::none);              // no such panel
    CHECK(s.Press(1, Go(Dir::left)) == Selector::Result::changed);
    CHECK(s.Press(1, A()) == Selector::Result::done);
    const auto picks = s.Take();
    REQUIRE(picks.size() == 2);
    CHECK(picks[0].pick == LinkIn("blue"));
    CHECK(picks[1].seat == 1);
    CHECK(picks[1].pick.character == Character::link);
}

TEST_CASE("charselect: a player who leaves or joins while it is up") {
    Selector s;
    s.Open(Why::menu, {{0, LinkIn("blue")}, {1, Saria()}});
    CHECK(s.Press(0, A()) == Selector::Result::ready);
    CHECK(s.Drop(1) == Selector::Result::done);   // the one left was ready
    s.Open(Why::menu, {{0, LinkIn("blue")}});
    s.Add({2, LinkIn("red")});
    s.Add({2, LinkIn("red")});                    // twice: one panel
    CHECK(s.panels().size() == 2);
    CHECK(s.Press(0, A()) == Selector::Result::ready);
    CHECK(s.Press(2, A()) == Selector::Result::done);
    s.Open(Why::join, {{1, Saria()}});
    CHECK(s.Drop(1) == Selector::Result::cancelled);
    CHECK_FALSE(s.open());
    s.Open(Why::menu, {});
    CHECK_FALSE(s.open());
}

TEST_CASE("charselect record: last choice, the save's own choice, co-op saves") {
    std::string t;
    CHECK_FALSE(Recorded(t, std::nullopt, 0).has_value());
    t = Remember(t, std::nullopt, 0, LinkIn("blue"));
    CHECK(t.find("last.p1 = link blue") != std::string::npos);
    CHECK(Recorded(t, std::nullopt, 0) == LinkIn("blue"));
    CHECK(Recorded(t, std::string("slot_01"), 0) == LinkIn("blue"));   // no slot record: the last choice
    CHECK_FALSE(IsCoopSave(t, "slot_01"));
    t = Remember(t, std::string("slot_01"), 0, LinkIn("red"));
    t = Remember(t, std::string("slot_01"), 1, Saria());
    CHECK(Recorded(t, std::string("slot_01"), 0) == LinkIn("red"));
    CHECK(Recorded(t, std::string("slot_01"), 1) == Saria());
    CHECK(Recorded(t, std::nullopt, 0) == LinkIn("red"));   // the last choice moved with it
    CHECK(IsCoopSave(t, "slot_01"));
    CHECK_FALSE(IsCoopSave(t, "slot_00"));
    CHECK_FALSE(IsCoopSave(t, ""));
    const auto chars = SaveCharacters(t, "slot_01");
    REQUIRE(chars.size() == 2);
    CHECK(chars[0] == LinkIn("red"));
    CHECK(chars[1] == Saria());
    t = Remember(t, std::string("slot_01"), 0, Saria());   // changed later (the co-op menu)
    CHECK(SaveCharacters(t, "slot_01")[0] == Saria());
    CHECK(t.find("slot_01.p1") == t.rfind("slot_01.p1"));   // one line, changed in place
    CHECK(RecordKey(std::nullopt, 1) == "last.p2");
    CHECK(RecordKey(std::string("slot_03"), 0) == "slot_03.p1");
    // a line written by hand that is not a pick: passed over
    CHECK_FALSE(Recorded("last.p1 = ganon\n", std::nullopt, 0).has_value());
}

TEST_CASE("charselect record: the first choice with nothing recorded") {
    CHECK(DefaultFor(0, "purple") == LinkIn("purple"));
    CHECK(DefaultFor(0, "") == LinkIn("green"));
    CHECK(DefaultFor(0, "nonsense") == LinkIn("green"));
    CHECK(DefaultFor(1, "purple") == LinkIn("red"));     // player 2's number colour
    CHECK(DefaultFor(2, "") == LinkIn("green"));
    CHECK(DefaultFor(3, "") == LinkIn("yellow"));
}

TEST_CASE("charselect slots: the newest save, and the one the game wrote since") {
    const std::vector<SlotTime> before{{"slot_00", 10}, {"slot_01", 30}, {"slot_02", 20}};
    CHECK(Newest(before) == std::string("slot_01"));
    CHECK_FALSE(Newest({}).has_value());
    CHECK_FALSE(PlayedSlot(before, before).has_value());
    CHECK(PlayedSlot(before, {{"slot_00", 50}, {"slot_01", 30}, {"slot_02", 20}}) == std::string("slot_00"));
    CHECK(PlayedSlot(before, {{"slot_00", 10}, {"slot_01", 30}, {"slot_02", 20}, {"slot_03", 5}}) ==
          std::string("slot_03"));   // a new game's new slot
    CHECK(PlayedSlot(before, {{"slot_00", 40}, {"slot_01", 30}, {"slot_02", 45}}) == std::string("slot_02"));
}

TEST_CASE("charselect title: New Game and Continue open it, Options never, nor with co-op off") {
    CHECK(StartOf(0) == Why::title_new);
    CHECK(StartOf(2) == Why::title_continue);
    CHECK_FALSE(StartOf(1).has_value());
    CHECK_FALSE(StartOf(-1).has_value());
    TitleGate g;
    TitleGate::In in{true, 1, true, 100};
    CHECK_FALSE(g.OnA(in, false).has_value());
    in.focused = 2;
    in.coop_on = false;
    CHECK_FALSE(g.OnA(in, false).has_value());
    in.coop_on = true;
    in.title_up = false;
    CHECK_FALSE(g.OnA(in, false).has_value());
    in.title_up = true;
    CHECK(g.OnA(in, false) == Why::title_continue);
    in.focused = 0;
    CHECK(g.OnA(in, true) == Why::title_new);
}

TEST_CASE("charselect title: with a save Continue is first (round M10a), New Game second, Options never") {
    CHECK(StartOf(0, true) == Why::title_continue);
    CHECK(StartOf(1, true) == Why::title_new);
    CHECK_FALSE(StartOf(2, true).has_value());
    CHECK_FALSE(StartOf(3, true).has_value());
    CHECK_FALSE(StartOf(-1, true).has_value());
    // no save: the first order (a guest's AutoLoad shows Continue third)
    CHECK(StartOf(0, false) == Why::title_new);
    CHECK(StartOf(2, false) == Why::title_continue);
    TitleGate g;
    TitleGate::In in{true, 0, true, 100};
    in.continue_first = true;
    CHECK(g.OnA(in, false) == Why::title_continue);   // M10a: the cursor on Continue, the focus button 0
    in.focused = 1;
    CHECK(g.OnA(in, true) == Why::title_new);
    in.focused = 2;
    CHECK_FALSE(g.OnA(in, false).has_value());
    in.continue_first = false;
    in.focused = 0;
    CHECK(g.OnA(in, false) == Why::title_new);
}

TEST_CASE("charselect record: a later choice joins the one waiting for its save, per seat") {
    const std::vector<Panel> p1{{0, LinkIn("blue")}};
    const std::vector<Panel> p2{{1, Saria()}};
    const auto both = MergePicks(p1, p2);
    REQUIRE(both.size() == 2);
    CHECK(both[0].seat == 0);
    CHECK(both[0].pick == LinkIn("blue"));
    CHECK(both[1].seat == 1);
    CHECK(both[1].pick.character == Character::saria);
    const auto again = MergePicks(both, {{0, LinkIn("red")}});   // player 1 chose again from the menu
    REQUIRE(again.size() == 2);
    CHECK(again[0].pick == LinkIn("red"));
    CHECK(again[1].pick.character == Character::saria);
    CHECK(MergePicks({}, p2).size() == 1);
    CHECK(MergePicks(p1, {}).size() == 1);
    // the save's own choice first for a seat that joins in play (Recorded with the save being played)
    std::string rec = Remember("", std::string("slot_02"), 1, Saria());
    rec = Remember(rec, std::nullopt, 1, LinkIn("red"));
    CHECK(Recorded(rec, std::string("slot_02"), 1)->character == Character::saria);
    CHECK(Recorded(rec, std::nullopt, 1)->character == Character::link);
}

TEST_CASE("charselect title: after the choice the player's A goes in once let go, and not asked twice") {
    TitleGate g;
    TitleGate::In in{true, 2, true, 1000};
    REQUIRE(g.OnA(in, false).has_value());
    g.Done(false, 1000);
    CHECK(g.cleared());
    CHECK_FALSE(g.PressNow(true, 1010));   // A still held from the choice
    CHECK(g.PressNow(false, 1020));        // let go: the A goes in
    CHECK(g.PressNow(false, 1020 + TitleGate::kPressMs - 1));
    CHECK_FALSE(g.PressNow(false, 1020 + TitleGate::kPressMs));
    CHECK_FALSE(g.PressNow(false, 2000));
    in.now_ms = 1100;
    CHECK_FALSE(g.OnA(in, false).has_value());   // the same visit: the start goes on
    // the title away for a moment: still the same visit
    in.title_up = false;
    in.now_ms = 3000;
    g.See(in);
    in.now_ms = 3000 + TitleGate::kGoneMs - 1;
    g.See(in);
    CHECK(g.cleared());
    in.now_ms = 3000 + TitleGate::kGoneMs;
    g.See(in);
    CHECK_FALSE(g.cleared());
    in.title_up = true;
    in.now_ms = 9000;
    CHECK(g.OnA(in, false) == Why::title_continue);   // back on the title: asked again
}

TEST_CASE("charselect title: AutoLoad's A is not put in again, B puts nothing in") {
    TitleGate g;
    TitleGate::In in{true, 2, true, 1000};
    REQUIRE(g.OnA(in, true).has_value());
    g.Done(true, 1000);
    CHECK_FALSE(g.PressNow(false, 1010));
    CHECK(g.cleared());
    TitleGate c;
    REQUIRE(c.OnA(in, false).has_value());
    c.Cancelled();
    CHECK_FALSE(c.PressNow(false, 1010));
    CHECK_FALSE(c.cleared());
    CHECK(c.OnA(in, false).has_value());
}

TEST_CASE("charselect layout: panels inside the picture, side by side, or in each player's view") {
    const Picture p = PictureOf(1920, 1080);
    CHECK(p.u == doctest::Approx(1.5));
    const auto one = PanelBoxes(1920, 1080, 1);
    REQUIRE(one.size() == 1);
    CHECK((one[0].x0 + one[0].x1) / 2 == doctest::Approx(960));
    CHECK(one[0].x0 >= 0);
    CHECK(one[0].y1 <= 1080);
    const auto two = PanelBoxes(1920, 1080, 2);
    REQUIRE(two.size() == 2);
    CHECK(two[0].x1 < two[1].x0);
    CHECK(two[0].w() == doctest::Approx(two[1].w()));
    const auto four = PanelBoxes(1280, 720, 4);
    REQUIRE(four.size() == 4);
    CHECK(four[0].x0 >= 0);
    CHECK(four[3].x1 <= 1280);
    // a narrow window: the picture is letterboxed, the panels stay in it
    const auto tall = PanelBoxes(800, 1200, 2);
    CHECK(tall[0].x0 >= 0);
    CHECK(tall[1].x1 <= 800);
    // stacked views: each panel inside its view, smaller to fit
    const std::vector<Box> views{{0, 0, 1, 0.5f}, {0, 0.5f, 1, 1}};
    const auto in_views = PanelBoxes(1920, 1080, 2, views);
    REQUIRE(in_views.size() == 2);
    CHECK(in_views[0].y1 <= 540);
    CHECK(in_views[1].y0 >= 540);
    CHECK(in_views[1].h() <= 540);
    const Box badge = BadgeBox(1920, 1080);
    CHECK(badge.x0 > 0);
    CHECK(badge.y1 < 1080);
    CHECK(badge.y0 < badge.y1);
}

TEST_CASE("charselect picture: the tunic's green takes the colour, the rest stays") {
    // two green texels (one bright, one dark), a brown belt, a transparent corner
    std::vector<std::uint8_t> px{40, 160, 40, 255, 20, 80, 20, 255, 120, 70, 30, 255, 0, 200, 0, 0};
    const auto before = px;
    Recolour(px, 0xFF0000);
    CHECK(px[0] > 150);              // red now
    CHECK(px[1] < 40);
    CHECK(px[4] < px[0]);            // the dark one stays darker
    CHECK(px[4] > 0);
    CHECK(px[3] == 255);             // alpha kept
    CHECK(px[8] == before[8]);       // the belt untouched
    CHECK(px[9] == before[9]);
    CHECK(px[13] == before[13]);     // a texel with no alpha untouched
    std::vector<std::uint8_t> none{120, 70, 30, 255};
    Recolour(none, 0x0000FF);        // no green at all: nothing
    CHECK(none == std::vector<std::uint8_t>{120, 70, 30, 255});
}
