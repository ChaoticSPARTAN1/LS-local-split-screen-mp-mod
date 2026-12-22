// SPDX-License-Identifier: GPL-3.0-or-later
// The row "Saria outfit" on the Local co-op page (hookshot/src/coop_pause_menu.cpp) and its saved line
// (coop-options.ini local_saria_outfit, hookshot/src/coop_title_menu.cpp). Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "coop_pause_menu.h"
#include "coop_saria_outfit.h"
#include "coop_title_menu.h"

using namespace CoopPauseMenu;

namespace {

std::vector<std::string> Names(const Menu& m) {
    std::vector<std::string> out;
    for (const auto& r : m.view().rows) out.push_back(r.name);
    return out;
}
std::string Selected(const Menu& m) {
    const View v = m.view();
    return v.selected >= 0 ? v.rows[static_cast<std::size_t>(v.selected)].name : std::string();
}
void SelectRow(Menu& m, const std::string& name) {
    for (int i = 0; i < 20 && Selected(m) != name; ++i) m.Press(Input::kDown);
    REQUIRE(Selected(m) == name);
}
Row RowNamed(const Menu& m, const std::string& name) {
    for (const auto& r : m.view().rows)
        if (r.name == name) return r;
    FAIL("no row " << name);
    return {};
}
bool Has(const Menu& m, const std::string& name) {
    for (const auto& r : m.view().rows)
        if (r.name == name) return true;
    return false;
}
Local Joined(bool saria) {
    Local l;
    l.available = l.supported = l.in_play = true;
    l.p2 = Local::Player2::kJoined;
    l.saria_row = saria;
    l.saria_value = "auto";
    return l;
}
CoopTitleMenu::Options LocalOptions() {
    CoopTitleMenu::Options o;
    o.local_on = true;
    return o;
}

}  // namespace

TEST_CASE("saria outfit row: only under a joined player 2 who plays Saria") {
    Menu m;
    m.Show(LocalOptions());
    m.SetLocal(Joined(false));                                    // (player 2 is Link)
    m.Open(Page::kLocal);
    CHECK(Names(m) == std::vector<std::string>{"Local co-op", "Screen", "Hearts", "Player 2"});   // (the page as before)
    m.SetLocal(Joined(true));
    CHECK(Names(m) == std::vector<std::string>{"Local co-op", "Screen", "Hearts", "Player 2", "Saria outfit"});
    const Row r = RowNamed(m, "Saria outfit");
    CHECK(r.kind == RowKind::kChoice);
    CHECK(r.value == "Match tunic");                              // (the default: as before the row)
    CHECK_FALSE(r.fixed);
    Local idle = Joined(true);
    idle.p2 = Local::Player2::kIdle;                              // (nobody joined: no row)
    m.SetLocal(idle);
    CHECK_FALSE(Has(m, "Saria outfit"));
    Local leaving = Joined(true);
    leaving.p2 = Local::Player2::kStopping;
    m.SetLocal(leaving);
    CHECK_FALSE(Has(m, "Saria outfit"));
    CoopTitleMenu::Options off = LocalOptions();
    off.local_on = false;                                         // (local co-op off: the page's three rows)
    Menu n;
    n.Show(off);
    n.SetLocal(Joined(true));
    n.Open(Page::kLocal);
    CHECK(Names(n) == std::vector<std::string>{"Local co-op", "Screen", "Hearts"});
}

TEST_CASE("saria outfit row: four outfits either way round, saved and asked for at once") {
    Menu m;
    m.Show(LocalOptions());
    m.SetLocal(Joined(true));
    m.Open(Page::kLocal);
    SelectRow(m, "Saria outfit");
    CHECK(m.view().help.find("pause screen") != std::string::npos);
    const std::vector<std::pair<std::string, std::string>> forward{
        {"Kokiri green", "green"}, {"Goron red", "goron"}, {"Zora blue", "zora"}, {"Match tunic", ""}};
    for (const auto& [label, word] : forward) {
        m.Press(Input::kRight);
        CHECK(RowNamed(m, "Saria outfit").value == label);
        CHECK(m.options().local_saria_outfit == word);
        const auto r = m.TakeRequest();
        REQUIRE(r.has_value());
        CHECK(r->kind == Request::Kind::kLocal);                  // (saved, and handed to the game side)
    }
    m.Press(Input::kLeft);
    CHECK(RowNamed(m, "Saria outfit").value == "Zora blue");
    CHECK(m.TakeRequest().has_value());
    m.Press(Input::kDecide);                                      // (A: forward)
    CHECK(RowNamed(m, "Saria outfit").value == "Match tunic");
    CHECK(m.options().local_saria_outfit.empty());
    CHECK(m.TakeRequest().has_value());
    CHECK(Selected(m) == "Saria outfit");                         // (the selection stays on the row)
}

TEST_CASE("saria outfit row: fixed when the game's start chose, and it shows what counts") {
    CoopTitleMenu::Options o = LocalOptions();
    o.local_saria_outfit = "goron";
    Menu m;
    m.Show(o);
    Local l = Joined(true);
    m.SetLocal(l);
    m.Open(Page::kLocal);
    CHECK(RowNamed(m, "Saria outfit").value == "Goron red");      // (the saved row)
    l.saria_fixed = true;
    l.saria_value = "zora";                                       // (LICHII_COOP_SARIA_OUTFIT=zora)
    m.SetLocal(l);
    const Row r = RowNamed(m, "Saria outfit");
    CHECK(r.fixed);
    CHECK(r.value == "Zora blue");
    SelectRow(m, "Saria outfit");
    CHECK(m.view().help.find("LICHII_COOP_SARIA_OUTFIT") != std::string::npos);
    m.Press(Input::kRight);
    m.Press(Input::kDecide);
    CHECK(m.options().local_saria_outfit == "goron");             // (no change, nothing asked)
    CHECK_FALSE(m.TakeRequest().has_value());
}

TEST_CASE("saria outfit row: a press with no row changes nothing") {
    Menu m;
    m.Show(LocalOptions());
    m.SetLocal(Joined(false));
    m.Open(Page::kLocal);
    SelectRow(m, "Player 2");
    m.Press(Input::kRight);
    CHECK(m.options().local_saria_outfit.empty());
}

TEST_CASE("saria outfit: the saved line is written only when it is not Match tunic") {
    using CoopTitleMenu::IniGet;
    using CoopTitleMenu::Options;
    Options o;
    CHECK(o.local_saria_outfit.empty());
    std::string c, opt = "pvp = off\nlocal_hearts = shared\n";
    o.local_shared_hearts = true;
    o.Write(c, opt);
    CHECK_FALSE(IniGet(opt, "local_saria_outfit").has_value());   // (the default: no line, the file as before)
    for (const char* word : {"green", "goron", "zora"}) {
        o.local_saria_outfit = word;
        o.Write(c, opt);
        CHECK(IniGet(opt, "local_saria_outfit") == word);
        CHECK(Options::Read("", opt).local_saria_outfit == word);
    }
    o.local_saria_outfit.clear();                                  // (back to Match tunic: the line goes)
    o.Write(c, opt);
    CHECK_FALSE(IniGet(opt, "local_saria_outfit").has_value());
    CHECK(IniGet(opt, "local_hearts") == "shared");               // (its neighbours stay)
    CHECK(Options::Read("", "local_saria_outfit = Goron\n").local_saria_outfit == "goron");
    CHECK(Options::Read("", "local_saria_outfit = Zora blue\n").local_saria_outfit.empty());   // (not a word of the row)
    CHECK(Options::Read("", "local_saria_outfit = auto\n").local_saria_outfit.empty());
    CHECK(Options::Read("", "local_saria_outfit = gerudo\n").local_saria_outfit.empty());      // (ours only)
    CHECK(Options::Read("", "").local_saria_outfit.empty());
    o.local_saria_outfit = "junk";                                 // (never written as it is)
    o.Write(c, opt);
    CHECK_FALSE(IniGet(opt, "local_saria_outfit").has_value());
}
