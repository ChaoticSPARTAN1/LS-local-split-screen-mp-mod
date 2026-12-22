// Tests for the second copy of the game's shared screens in split screen (lichii/hook/coop_local_mirror.h).
// Stream rc2hud-10-b, credit ChaoticSPARTAN1.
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

#include "coop_local_mirror.h"
#include "coop_local_route.h"

namespace {

using namespace CoopLocalMirror;

// A guest memory: bytes put at addresses; a read of any byte not put fails.
struct Mem {
    std::map<std::uint64_t, std::uint8_t> b;
    void Put(std::uint64_t a, const void* p, std::size_t n) {
        const auto* c = static_cast<const std::uint8_t*>(p);
        for (std::size_t i = 0; i < n; i++) b[a + i] = c[i];
    }
    template <class T>
    void Put(std::uint64_t a, T v) {
        Put(a, &v, sizeof v);
    }
    void Str(std::uint64_t a, const char* s) { Put(a, s, std::strlen(s) + 1); }
    void U16(std::uint64_t a, const std::u16string& s) {
        for (std::size_t i = 0; i < s.size(); i++) Put<std::uint16_t>(a + 2 * i, static_cast<std::uint16_t>(s[i]));
        Put<std::uint16_t>(a + 2 * s.size(), 0);
    }
    ReadFn Fn() {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            auto* o = static_cast<std::uint8_t*>(out);
            for (std::size_t i = 0; i < n; i++) {
                const auto it = b.find(a + i);
                if (it == b.end()) return false;
                o[i] = it->second;
            }
            return true;
        };
    }
};

Config ConfigOf(const std::map<std::string, std::string>& env) {
    return Config::From([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}
CoopLocalRoute::Config RouteOf(const std::map<std::string, std::string>& env) {
    return CoopLocalRoute::Config::From([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

// A screen the game draws: its vtable and base fields as the draw test wants them.
void PutScreen(Mem& m, std::uint64_t screen, std::uint64_t vt, std::uint8_t state = 2) {
    m.Put<std::uint64_t>(screen, vt);
    const std::uint8_t b[5] = {0, state, 0, 1, 0};   // close, state, state_b, enabled, hold
    m.Put(screen + addr::kClose, b, sizeof b);
    m.Put<std::uint16_t>(screen + addr::kFlags, addr::kFlagShown);
}
// An animation at screen + `at` with its frame and count (the place card's chain).
void PutAnim(Mem& m, std::uint64_t screen, std::uint64_t at, std::uint64_t anim, float frame, std::uint32_t frames) {
    const std::uint64_t ctrl = anim + 0x100, res = anim + 0x200;
    m.Put<std::uint64_t>(screen + at, anim);
    m.Put<std::uint64_t>(anim + 0x20, ctrl);
    m.Put<float>(ctrl + 0x18, frame);
    m.Put<std::uint64_t>(ctrl, res);
    m.Put<std::uint32_t>(res + 0x28, frames);
}
// A layout with named panes (the FindPane structures); returns each pane's address.
std::vector<std::uint64_t> PutLayout(Mem& m, std::uint64_t layout, const std::vector<std::string>& names) {
    const std::uint64_t root = layout + 0x1000, map = layout + 0x2000, table = layout + 0x3000, panes = layout + 0x10000;
    m.Put<std::uint64_t>(layout + addr::kRoot, root);
    m.Put<std::uint64_t>(root + addr::kMap, map);
    m.Put<std::uint64_t>(root + addr::kPanes, panes);
    m.Put<std::uint64_t>(map + addr::kNames, table);
    m.Put<std::uint32_t>(map + addr::kNameCount, static_cast<std::uint32_t>(names.size()));
    std::vector<std::uint64_t> out;
    for (std::size_t i = 0; i < names.size(); i++) {
        const std::uint64_t s = layout + 0x4000 + 0x40 * i;
        m.Str(s, names[i].c_str());
        m.Put<std::uint64_t>(table + 8 * i, s);
        out.push_back(panes + addr::kPaneSize * i);
    }
    return out;
}
// A text box pane holding `text` (UTF-16LE, `len` units recorded).
void PutText(Mem& m, std::uint64_t pane, const std::u16string& text, std::optional<std::uint32_t> len = std::nullopt) {
    const std::uint64_t ext = pane + 0x100000, obj = pane + 0x110000, str = pane + 0x120000;
    m.Put<std::uint32_t>(pane + addr::kPaneType, addr::kTypeText | 0x5);
    m.Put<std::uint64_t>(pane + addr::kPaneExt, ext);
    m.Put<std::uint64_t>(ext + addr::kExtText, obj);
    m.Put<std::uint64_t>(obj + addr::kTextString, str);
    m.Put<std::uint32_t>(obj + addr::kTextLength, len.value_or(static_cast<std::uint32_t>(text.size())));
    m.U16(str, text);
}

PackWords Pack() {
    PackWords w;
    w.saving = "Saving...", w.ready = "Ready...", w.go = "Go!", w.finished = "Finished!", w.cleared = "Cleared!";
    w.record = "New Record!", w.slash = "/";
    return w;
}

}  // namespace

TEST_CASE("mirror: the table matches the route's elements, one vtable each") {
    for (const Spec& s : kSpecs) {
        const CoopLocalRoute::Element* e = CoopLocalRoute::ElementOf(s.vtable);
        REQUIRE(e != nullptr);
        CHECK(std::string(e->key) == s.name);
        CHECK(std::string(e->layout) == s.layout);
        CHECK(IndexOf(s.vtable) == static_cast<int>(&s - kSpecs.data()));
        CHECK(static_cast<int>(s.key) == static_cast<int>(&s - kSpecs.data()));
    }
    CHECK(IndexOf(0x84c07ec8) == -1);   // (Location_00: the place card's own copy)
    CHECK(IndexOf(0x84c05a50) == -1);   // (DoCommand_00: drawn per player, not copied)
    CHECK(AnchorOf(SpecOf(Key::autosave)) == CoopLocalHudAnchor::Anchor{CoopLocalHudAnchor::V::Bottom, CoopLocalHudAnchor::H::Left});
    CHECK(AnchorOf(SpecOf(Key::timer)) == CoopLocalHudAnchor::Anchor{CoopLocalHudAnchor::V::Top, CoopLocalHudAnchor::H::Middle});
    CHECK(AnchorOf(SpecOf(Key::readygo)) == CoopLocalHudAnchor::Anchor{CoopLocalHudAnchor::V::Middle, CoopLocalHudAnchor::H::Middle});
}

TEST_CASE("mirror: switches, the master and each screen") {
    const Config on = ConfigOf({});
    CHECK(on.on);
    CHECK(on.Any());
    CHECK(on.probe_lines);
    for (Mode m : on.mode) CHECK(m == Mode::on);
    for (float f : on.scale) CHECK(f == doctest::Approx(1.0f));
    const Config off = ConfigOf({{"LICHII_COOP_LOCAL_MIRROR", "0"}, {"LICHII_COOP_LOCAL_MIRROR_TIMER", "on"}});
    CHECK_FALSE(off.on);
    CHECK_FALSE(off.Any());
    CHECK_FALSE(off.probe_lines);
    const Config some = ConfigOf({{"LICHII_COOP_LOCAL_MIRROR_AUTOSAVE", "0"},
                                  {"LICHII_COOP_LOCAL_MIRROR_CHALLENGE", "probe"},
                                  {"LICHII_COOP_LOCAL_MIRROR_TIMER", "1"},
                                  {"LICHII_COOP_LOCAL_MIRROR_FINISH", "nonsense"},
                                  {"LICHII_COOP_LOCAL_MIRROR_READYGO_SCALE", "1.5"},
                                  {"LICHII_COOP_LOCAL_MIRROR_MGCOUNT_SCALE", "9"},
                                  {"LICHII_COOP_LOCAL_MIRROR_PROBE", "0"}});
    CHECK(some.mode[static_cast<int>(Key::autosave)] == Mode::off);
    CHECK(some.mode[static_cast<int>(Key::challenge)] == Mode::probe);
    CHECK(some.mode[static_cast<int>(Key::timer)] == Mode::on);
    CHECK(some.mode[static_cast<int>(Key::finish)] == Mode::on);
    CHECK(some.scale[static_cast<int>(Key::readygo)] == doctest::Approx(1.5f));
    CHECK(some.scale[static_cast<int>(Key::mgcount)] == doctest::Approx(1.0f));   // (out of range: the default)
    CHECK_FALSE(some.probe_lines);
    CHECK(SwitchOf("AUTOSAVE") == "LICHII_COOP_LOCAL_MIRROR_AUTOSAVE");
    CHECK(SwitchOf("TIMER", "SCALE") == "LICHII_COOP_LOCAL_MIRROR_TIMER_SCALE");
    // (the route's and the view manager's words are not this file's)
    const Config other = ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE", "0"}, {"LICHII_COOP_LOCAL_ROUTE", "0"}});
    CHECK(other.on);
    CHECK(other.Any());
}

TEST_CASE("mirror: the game's draw test, every condition") {
    Base b;
    b.enabled = 1, b.state = 2, b.flags = addr::kFlagShown;
    CHECK(GameDraws(b));
    Base x = b;
    x.enabled = 0;
    CHECK_FALSE(GameDraws(x));
    x = b, x.enabled = 2;
    CHECK_FALSE(GameDraws(x));
    x = b, x.hold = 1;
    CHECK_FALSE(GameDraws(x));
    x = b, x.hold = 2;   // (only its bit 0 counts)
    CHECK(GameDraws(x));
    x = b, x.flags = 0;
    CHECK_FALSE(GameDraws(x));
    x = b, x.flags = addr::kFlagShown | addr::kFlagOff;
    CHECK_FALSE(GameDraws(x));
    x = b, x.state = 0;
    CHECK_FALSE(GameDraws(x));
    x = b, x.state = 3;
    CHECK(GameDraws(x));
    x = b, x.state = 1;
    CHECK(GameDraws(x));
    x = b, x.state_b = 2;
    CHECK_FALSE(GameDraws(x));
    x = b, x.state_b = 1;
    CHECK(GameDraws(x));
    CHECK(PhaseOf(b) == Phase::open);
    x.state = 3;
    CHECK(PhaseOf(x) == Phase::closing);
}

TEST_CASE("mirror: the screen's base fields are read only from the screen asked for") {
    Mem m;
    const std::uint64_t screen = 0x1000000;
    PutScreen(m, screen, 0x84c0c5d0);
    const auto b = ReadBase(m.Fn(), screen, 0x84c0c5d0);
    REQUIRE(b);
    CHECK(GameDraws(*b));
    CHECK_FALSE(ReadBase(m.Fn(), screen, 0x84bba110));   // (another screen now)
    CHECK_FALSE(ReadBase(m.Fn(), 0, 0x84c0c5d0));
    CHECK_FALSE(ReadBase(m.Fn(), 0x2000000, 0x84c0c5d0));   // (nothing there)
    CHECK_FALSE(ReadBase(ReadFn{}, screen, 0x84c0c5d0));
}

TEST_CASE("mirror: the watch notes the shared screens' canvases only") {
    Mem m;
    Watch w;
    const std::uint64_t save = 0x1000000, timer = 0x3000000, other = 0x5000000;
    m.Put<std::uint64_t>(save, 0x84c0c5d0);
    m.Put<std::uint64_t>(timer, 0x84c10348);
    m.Put<std::uint64_t>(other, 0x84c07ec8);
    w.Note(save + addr::kCanvasScreen, m.Fn());
    w.Note(other + addr::kCanvasScreen, m.Fn());
    w.Note(timer + addr::kCanvasScreen, m.Fn());
    w.Note(0x10, m.Fn());
    CHECK(w.Screen(static_cast<int>(Key::autosave)) == save);
    CHECK(w.Screen(static_cast<int>(Key::timer)) == timer);
    CHECK(w.Screen(static_cast<int>(Key::challenge)) == 0);
    CHECK(w.Screen(-1) == 0);
    CHECK(w.Screen(kCount) == 0);
    // (a new timer screen elsewhere replaces the old one)
    const std::uint64_t timer2 = 0x7000000;
    m.Put<std::uint64_t>(timer2, 0x84c10348);
    w.Note(timer2 + addr::kCanvasScreen, m.Fn());
    CHECK(w.Screen(static_cast<int>(Key::timer)) == timer2);
    // (a canvas seen again costs no read: a read function that fails changes nothing)
    int reads = 0;
    const ReadFn counting = [&](std::uint64_t a, void* o, std::size_t n) { return reads++, m.Fn()(a, o, n); };
    w.Note(other + addr::kCanvasScreen, counting);
    w.Note(timer2 + addr::kCanvasScreen, counting);
    CHECK(reads == 0);
}

TEST_CASE("mirror: panes by name and their words") {
    Mem m;
    const std::uint64_t layout = 0x20000000;
    const auto panes = PutLayout(m, layout, {"RootPane", "N_All_00", "T_Title_00", "T_ChallengeText_00", "T_Title_001"});
    CHECK(PaneByName(m.Fn(), layout, "T_Title_00") == panes[2]);
    CHECK(PaneByName(m.Fn(), layout, "T_ChallengeText_00") == panes[3]);
    CHECK(PaneByName(m.Fn(), layout, "T_Title_001") == panes[4]);
    CHECK(PaneByName(m.Fn(), layout, "T_Title") == 0);   // (a prefix is not the name)
    CHECK(PaneByName(m.Fn(), layout, "nothing") == 0);
    CHECK(PaneByName(m.Fn(), 0, "T_Title_00") == 0);
    CHECK(PaneByName(m.Fn(), layout, "") == 0);
    // (a count that makes no sense: nothing)
    Mem bad = m;
    bad.Put<std::uint32_t>(layout + 0x2000 + addr::kNameCount, 100000);
    CHECK(PaneByName(bad.Fn(), layout, "T_Title_00") == 0);

    PutText(m, panes[2], u"Meet the Great Fairy");
    TextWhy why = TextWhy::no_pane;
    const auto w = TextOf(m.Fn(), panes[2], &why);
    REQUIRE(w);
    CHECK(why == TextWhy::ok);
    CHECK(w->text == "Meet the Great Fairy");
    CHECK(w->plain);
    CHECK(w->bytes.substr(0, 10) == "004d 0065 ");
    // (not a text box)
    m.Put<std::uint32_t>(panes[1] + addr::kPaneType, 0x400000);
    CHECK_FALSE(TextOf(m.Fn(), panes[1], &why));
    CHECK(why == TextWhy::not_text);
    // (the length counts; a NUL inside ends it; too long is refused)
    PutText(m, panes[3], u"12:34", 2);
    CHECK(TextOf(m.Fn(), panes[3])->text == "12");
    PutText(m, panes[3], u"1234", 4);
    CHECK(TextOf(m.Fn(), panes[3])->text == "1234");
    PutText(m, panes[3], u"x", 500);
    CHECK_FALSE(TextOf(m.Fn(), panes[3], &why));
    CHECK(why == TextWhy::too_long);
}

TEST_CASE("mirror: words that are not plain text are not drawn") {
    const std::u16string tag{0x000e, 0x0002, 0x0001, u'0', u'0'};
    CHECK_FALSE(Decode(reinterpret_cast<const std::uint16_t*>(tag.data()), tag.size()).plain);
    const std::u16string glyph{0xe04c, u' ', u'O', u'p', u'e', u'n'};
    const Words g = Decode(reinterpret_cast<const std::uint16_t*>(glyph.data()), glyph.size());
    CHECK_FALSE(g.plain);
    const std::u16string spaces{u' ', u' '};
    CHECK_FALSE(Decode(reinterpret_cast<const std::uint16_t*>(spaces.data()), spaces.size()).plain);
    CHECK_FALSE(Decode(nullptr, 0).plain);
    const std::u16string accents{u'C', 0x00e9, u'l', u'i', u'a', u' ', u'1', u'/', u'5'};
    const Words a = Decode(reinterpret_cast<const std::uint16_t*>(accents.data()), accents.size());
    CHECK(a.plain);
    CHECK(a.text == "C\xc3\xa9lia 1/5");
}

TEST_CASE("mirror: what each copy shows") {
    const PackWords w = Pack();
    Live l;
    // autosave: the icon, the words only while EnableText is on
    Show s = ShowOf(Key::autosave, l, w);
    CHECK(s.why.empty());
    CHECK(s.pics);
    CHECK(s.lines[0].empty());
    l.a = Anim{1.0f, 1};
    CHECK(ShowOf(Key::autosave, l, w).lines[0] == "Saving...");
    // ready / go: by the animation that plays, the last word kept between them
    std::string sticky;
    l = Live{};
    l.a = Anim{10.0f, 60}, l.b = Anim{0.0f, 40};
    CHECK(ShowOf(Key::readygo, l, w, &sticky).lines[0] == "Ready...");
    l.a = Anim{60.0f, 60};
    CHECK(ShowOf(Key::readygo, l, w, &sticky).lines[0] == "Ready...");   // (held)
    l.b = Anim{5.0f, 40};
    CHECK(ShowOf(Key::readygo, l, w, &sticky).lines[0] == "Go!");
    std::string none;
    l = Live{};
    CHECK_FALSE(ShowOf(Key::readygo, l, w, &none).why.empty());
    // finish: by its type, the record line with IsNewRecords
    l = Live{};
    l.a = Anim{1.0f, 3}, l.b = Anim{0.0f, 1};
    s = ShowOf(Key::finish, l, w);
    CHECK(s.lines[0] == "Cleared!");
    CHECK(s.lines[1].empty());
    CHECK(s.pics);
    l.a = Anim{2.0f, 3}, l.b = Anim{1.0f, 1};
    s = ShowOf(Key::finish, l, w);
    CHECK(s.lines[0] == "Finished!");
    CHECK(s.lines[1] == "New Record!");
    l.a = Anim{0.0f, 3};
    s = ShowOf(Key::finish, l, w);
    CHECK_FALSE(s.why.empty());
    CHECK_FALSE(s.pics);
    l.a.reset();
    CHECK_FALSE(ShowOf(Key::finish, l, w).why.empty());
    // challenge, timer, count: their own words, plain only
    l = Live{};
    l.words[0] = Words{"New Event", true, ""};
    l.words[1] = Words{"Meet the Great Fairy", true, ""};
    s = ShowOf(Key::challenge, l, w);
    CHECK(s.lines[0] == "New Event");
    CHECK(s.lines[1] == "Meet the Great Fairy");
    CHECK(s.pics);
    l.words[0] = Words{"x", false, ""}, l.words[1].reset();
    s = ShowOf(Key::challenge, l, w);
    CHECK_FALSE(s.why.empty());
    CHECK_FALSE(s.pics);
    CHECK(s.lines[0].empty());
    l = Live{};
    l.words[1] = Words{"0:45", true, ""};
    CHECK(ShowOf(Key::timer, l, w).lines[0] == "0:45");
    l.words[0] = Words{"1:02", true, ""};
    CHECK(ShowOf(Key::timer, l, w).lines[0] == "1:02");
    CHECK_FALSE(ShowOf(Key::timer, Live{}, w).why.empty());
    l = Live{};
    l.words[0] = Words{"7", true, ""};
    CHECK(ShowOf(Key::mgcount, l, w).lines[0] == "7");
    l.words[1] = Words{"10", true, ""};
    CHECK(ShowOf(Key::mgcount, l, w).lines[0] == "7 / 10");
    l.words[0].reset();
    CHECK_FALSE(ShowOf(Key::mgcount, l, w).why.empty());
    // no pack words: the fixed-word copies are left out
    l = Live{};
    l.a = Anim{2.0f, 3};
    CHECK_FALSE(ShowOf(Key::finish, l, PackWords{}).why.empty());
}

TEST_CASE("mirror: the copy goes into every half the original is not in") {
    CHECK(CopySeats(0, 2) == 2u);
    CHECK(CopySeats(1, 2) == 1u);
    CHECK(CopySeats(-1, 2) == 0u);   // (across both halves)
    CHECK(CopySeats(0, 1) == 0u);    // (no player 2)
    CHECK(CopySeats(1, 4) == 1u);    // (two views only)

    CoopLocalRoute::Owners owners;
    CoopLocalRoute::In in;
    in.in_play[1] = true;
    const auto vt = [](Key k) { return SpecOf(k).vtable; };
    const CoopLocalRoute::Config def = RouteOf({});
    owners.Step(in);
    CHECK(OriginalSeat(def, owners, vt(Key::autosave), 2) == 0);   // (player 1's by default)
    CHECK(OriginalSeat(def, owners, vt(Key::timer), 2) == 0);      // (nobody started an event: player 1)
    in.event = true, in.talker = 1;
    owners.Step(in);   // (player 2 starts a talk: the minigame screens follow her)
    CHECK(OriginalSeat(def, owners, vt(Key::timer), 2) == 1);
    CHECK(OriginalSeat(def, owners, vt(Key::challenge), 2) == 1);
    CHECK(OriginalSeat(def, owners, vt(Key::autosave), 2) == 0);
    CHECK(CopySeats(OriginalSeat(def, owners, vt(Key::timer), 2), 2) == 1u);   // (his half gets the copy)
    CHECK(OriginalSeat(def, owners, vt(Key::timer), 1) == 0);
    // the route's switches move the original, and the copy with it
    const CoopLocalRoute::Config p2 = RouteOf({{"LICHII_COOP_LOCAL_UIROUTE_AUTOSAVE", "p2"}});
    CHECK(OriginalSeat(p2, owners, vt(Key::autosave), 2) == 1);
    const CoopLocalRoute::Config whole = RouteOf({{"LICHII_COOP_LOCAL_UIROUTE_AUTOSAVE", "whole"}});
    CHECK(OriginalSeat(whole, owners, vt(Key::autosave), 2) == -1);
    const CoopLocalRoute::Config zero = RouteOf({{"LICHII_COOP_LOCAL_UIROUTE_TIMER", "0"}});
    CHECK(OriginalSeat(zero, owners, vt(Key::timer), 2) == 0);   // (the older rules: player 1's half)
    const CoopLocalRoute::Config master = RouteOf({{"LICHII_COOP_LOCAL_UIROUTE", "0"}});
    CHECK(OriginalSeat(master, owners, vt(Key::timer), 2) == 0);
    CHECK(OriginalSeat(master, owners, vt(Key::autosave), 2) == 0);
}

TEST_CASE("mirror: the board is fresh for a second") {
    Board b;
    CHECK_FALSE(b.Get(100));
    Plan p;
    p.split = true, p.seats = 2, p.ms = 1000;
    p.original[0] = 1;
    b.Set(p);
    REQUIRE(b.Get(1500));
    CHECK(b.Get(1500)->original[0] == 1);
    CHECK(b.Get(2000));
    CHECK_FALSE(b.Get(2001));
    CHECK_FALSE(b.Get(999));
}

TEST_CASE("mirror: the fade follows the game's drawing and its closing") {
    Fade f;
    CHECK(f.Step(false, Phase::closed, 0) == 0.0f);
    CHECK(f.Step(true, Phase::open, 1000) == doctest::Approx(0.0f));
    CHECK(f.Step(true, Phase::open, 1060) == doctest::Approx(0.5f));
    CHECK(f.Step(true, Phase::open, 1200) == doctest::Approx(1.0f));
    CHECK(f.Step(true, Phase::closing, 2000) == doctest::Approx(1.0f));
    CHECK(f.Step(true, Phase::closing, 2100) == doctest::Approx(0.5f));
    CHECK(f.Step(true, Phase::closing, 2300) == doctest::Approx(0.0f));
    CHECK(f.Step(false, Phase::closed, 2400) == 0.0f);
    CHECK(f.Step(true, Phase::open, 3000) == doctest::Approx(0.0f));   // (a new run fades in again)
    CHECK(WithAlpha(Rgba(10, 20, 30, 200), 0.5f) == Rgba(10, 20, 30, 100));
    CHECK(WithAlpha(Rgba(10, 20, 30, 200), 0.0f) == Rgba(10, 20, 30, 0));
}

TEST_CASE("mirror: the copy sits where the original sits in its own half") {
    // side by side on 1920 x 1080: each half 960 x 1080; the HUD box 960 x 540
    const Box p2{960, 0, 960, 1080}, p1{0, 0, 960, 1080};
    const Spec& save = SpecOf(Key::autosave);
    const Box b = CopyBox(p2, 1920, 1080, save);
    CHECK(b.x == doctest::Approx(960.0f));
    CHECK(b.y == doctest::Approx(540.0f));   // (bottom of her half)
    CHECK(b.w == doctest::Approx(960.0f));
    CHECK(b.h == doctest::Approx(540.0f));
    const Box t = CopyBox(p1, 1920, 1080, SpecOf(Key::timer));
    CHECK(t.y == doctest::Approx(0.0f));     // (top of his half)
    const Box r = CopyBox(p2, 1920, 1080, SpecOf(Key::readygo));
    CHECK(r.y == doctest::Approx(270.0f));   // (the middle)
    CHECK(CopyBox(p2, 1920, 1080, save, false).y == doctest::Approx(0.0f));   // (hudfit anchors off: the top box)
    // the icon at the layout's place: (-1718, -936) of the 3840 x 2160 grid in the box
    const Grid g = GridFor(b, save, 1.0f);
    const Box icon = g.Of(save.pics[1]);
    const float u = 960.0f / 3840.0f;
    CHECK(icon.x + icon.w * 0.5f == doctest::Approx(960.0f + (1920.0f - 1718.0f) * u));
    CHECK(icon.y + icon.h * 0.5f == doctest::Approx(540.0f + (1080.0f + 936.0f) * u));
    CHECK(icon.w == doctest::Approx(102.4f * u));
    // a scale grows it about its own centre
    const Grid g2 = GridFor(b, save, 2.0f);
    const Box icon2 = g2.Of(save.pics[1]);
    CHECK(icon2.x + icon2.w * 0.5f == doctest::Approx(icon.x + icon.w * 0.5f));
    CHECK(icon2.w == doctest::Approx(icon.w * 2.0f));
    // words: centred, or from their left edge; the capitals centred on the line
    const Spec& fin = SpecOf(Key::finish);
    const Grid gf = GridFor(CopyBox(p2, 1920, 1080, fin), fin, 1.0f);
    const TextAt at = Place(gf, fin.lines[0], 100.0f, 0.8f, 0.64f);
    CHECK(at.x + 50.0f == doctest::Approx(gf.X(0.0f)));
    CHECK(at.px == doctest::Approx(180.0f * u));
    CHECK(at.y + (0.8f - 0.32f) * at.px == doctest::Approx(gf.Y(144.0f)));
    const TextAt left = Place(g, save.lines[0], 100.0f, 0.8f, 0.64f);
    CHECK(left.x == doctest::Approx(g.X(-1664.0f)));
    // every picture and line of every copy lands inside its box at scale 1
    for (const Spec& s : kSpecs) {
        const Box bx = CopyBox(p2, 1920, 1080, s);
        const Grid gg = GridFor(bx, s, 1.0f);
        for (const Pic& p : s.pics) {
            if (p.file == nullptr) continue;
            const Box pb = gg.Of(p);
            CHECK(pb.x >= bx.x - 0.5f);
            CHECK(pb.x + pb.w <= bx.x + bx.w + 0.5f);
            CHECK(pb.y >= bx.y - 0.5f);
            CHECK(pb.y + pb.h <= bx.y + bx.h + 0.5f);
        }
        for (const Line& l : s.lines) {
            if (l.em <= 0.0f) continue;
            CHECK(gg.Y(l.y) >= bx.y);
            CHECK(gg.Y(l.y) <= bx.y + bx.h);
        }
    }
}

TEST_CASE("mirror: the probe line says what decides the copy") {
    Base b;
    b.enabled = 1, b.state = 2, b.flags = addr::kFlagShown;
    Live l;
    l.words[1] = Words{"0000", false, "000e 0002 "};
    Show s = ShowOf(Key::timer, l, Pack());
    std::string line = ProbeLine(SpecOf(Key::timer), true, b, l, s, 2u, 0);
    CHECK(line.find("the game draws its MiniGameTimer_00") != std::string::npos);
    CHECK(line.find("T_Num_00 '0000' (not plain) [000e 0002 ]") != std::string::npos);
    CHECK(line.find("no copy: its number did not read as plain text") != std::string::npos);
    CHECK(line.find("state 2 open") != std::string::npos);
    l = Live{};
    l.a = Anim{1.0f, 1};
    s = ShowOf(Key::autosave, l, Pack());
    line = ProbeLine(SpecOf(Key::autosave), true, b, l, s, 2u, 0);
    CHECK(line.find("EnableText 1.0 of 1") != std::string::npos);
    CHECK(line.find("the original in player 1's half; copy in player 2's half") != std::string::npos);
    line = ProbeLine(SpecOf(Key::autosave), true, b, l, s, 0u, -1);
    CHECK(line.find("across both halves: no copy") != std::string::npos);
    line = ProbeLine(SpecOf(Key::readygo), false, b, Live{}, Show{}, 0u, 0);
    CHECK(line.find("stopped drawing its ReadyGo_00") != std::string::npos);
    CHECK(line.find("Ready -") != std::string::npos);
}

TEST_CASE("mirror: anims read through the place card's chain, only sensible ones") {
    Mem m;
    const std::uint64_t screen = 0x1000000;
    PutScreen(m, screen, 0x84c0c238);
    PutAnim(m, screen, addr::kReady, 0x9000000, 12.0f, 60);
    PutAnim(m, screen, addr::kGo, 0xa000000, std::nanf(""), 40);
    const auto r = ReadAnim(m.Fn(), screen, addr::kReady);
    REQUIRE(r);
    CHECK(r->frame == doctest::Approx(12.0f));
    CHECK(r->frames == 60);
    CHECK(Playing(*r));
    CHECK_FALSE(ReadAnim(m.Fn(), screen, addr::kGo));   // (not a number)
    CHECK_FALSE(ReadAnim(m.Fn(), screen, 0x2c8));       // (none there)
    CHECK_FALSE(Playing(Anim{0.0f, 60}));
    CHECK_FALSE(Playing(Anim{60.0f, 60}));
    CHECK(Lit(Anim{1.0f, 1}));
    CHECK_FALSE(Lit(Anim{0.0f, 1}));
}
