// Tests for split screen's place-name card in player 2's half (lichii/hook/coop_local_place_card.h, stream rc2-auto-10).
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_place_card.h"

namespace {

using namespace CoopLocalPlaceCard;
using CoopLocalHud::Box;

// Guest memory as a few regions (address -> bytes).
struct Mem {
    std::map<std::uint64_t, std::vector<std::uint8_t>> at;
    void Put(std::uint64_t a, const void* v, std::size_t n) {
        auto& r = at[a];
        r.assign(static_cast<const std::uint8_t*>(v), static_cast<const std::uint8_t*>(v) + n);
    }
    void U64(std::uint64_t a, std::uint64_t v) { Put(a, &v, 8); }
    void U32(std::uint64_t a, std::uint32_t v) { Put(a, &v, 4); }
    void F32(std::uint64_t a, float v) { Put(a, &v, 4); }
    void Utf16(std::uint64_t a, const std::u16string& s, std::size_t pad = 98) {
        std::vector<std::uint8_t> b(std::max(pad, (s.size() + 1) * 2), 0);
        for (std::size_t i = 0; i < s.size(); i++) b[2 * i] = s[i] & 0xFF, b[2 * i + 1] = s[i] >> 8;
        at[a] = b;
    }
    ReadFn Fn() {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            for (const auto& [base, bytes] : at)
                if (a >= base && a + n <= base + bytes.size()) {
                    std::memcpy(out, bytes.data() + (a - base), n);
                    return true;
                }
            return false;
        };
    }
};

constexpr std::uint64_t kScreen = 0x1000000, kCanvas = kScreen + 0x1b8;

// A Location_00 screen with its four animations (LocationIn at `in` of `frames`).
void MakeScreen(Mem& m, float in, std::uint32_t frames = 240, float size = 1, float out = 0, float region = 0) {
    m.U64(kScreen, addr::kLocationScreen);
    const std::uint64_t slots[4] = {addr::kAnimIn, addr::kAnimSize, addr::kAnimOut, addr::kAnimRegion};
    const float values[4] = {in, size, out, region};
    const std::uint32_t counts[4] = {frames, 1, 20, 1};
    for (int i = 0; i < 4; i++) {
        const std::uint64_t anim = 0x2000000 + 0x1000 * i, ctrl = anim + 0x100, res = anim + 0x200;
        m.U64(kScreen + slots[i], anim);
        m.U64(anim + addr::kAnimCtrl, ctrl);
        m.U64(ctrl, res);
        m.F32(ctrl + addr::kCtrlFrame, values[i]);
        m.U32(res + addr::kResFrames, counts[i]);
    }
    m.F32(kScreen + addr::kDelay, -1.0f);
}

}  // namespace

TEST_CASE("place card: the switches") {
    CHECK(On(nullptr));
    CHECK(On("1"));
    CHECK_FALSE(On("0"));
    CHECK(PaneTextOn(nullptr));
    CHECK_FALSE(PaneTextOn("0"));
    CHECK(SizeFrom(nullptr) == SizeMode::Auto);
    CHECK(SizeFrom("small") == SizeMode::Small);
    CHECK(SizeFrom("large") == SizeMode::Large);
    CHECK(SizeFrom("what") == SizeMode::Auto);
}

TEST_CASE("place card: only Location_00's canvas is noted, and its screen is 0x1b8 before it") {
    Watch w;
    CHECK(w.Screen() == 0);
    w.Canvas(0x5000, 0x84c08300);   // (MapMenu_00)
    CHECK(w.Screen() == 0);
    w.Canvas(0x100, addr::kLocationScreen);   // (no room for the screen before it)
    CHECK(w.Screen() == 0);
    w.Canvas(kCanvas, addr::kLocationScreen);
    CHECK(w.Screen() == kScreen);
}

TEST_CASE("place card: the game's screen is read through its animations") {
    Mem m;
    MakeScreen(m, 37.5f, 240, 1.0f, 0.0f, 1.0f);
    Card c;
    REQUIRE(ReadCard(kScreen, m.Fn(), c) == ReadWhy::ok);
    CHECK(c.in.frame == doctest::Approx(37.5));
    CHECK(c.in.frames == 240);
    CHECK(c.size.frame == doctest::Approx(1.0));
    CHECK(c.out.frames == 20);
    CHECK(c.region.frame == doctest::Approx(1.0));
    CHECK(c.delay == doctest::Approx(-1.0));
    CHECK(RegionOf(c) == 1);
}

TEST_CASE("place card: an unreadable or foreign screen gives no card, and says why") {
    Mem m;
    Card c;
    CHECK(ReadCard(0, m.Fn(), c) == ReadWhy::no_screen);
    CHECK(ReadCard(kScreen, m.Fn(), c) == ReadWhy::screen_gone);
    MakeScreen(m, 10);
    m.U64(kScreen, 0x84c08300);   // (another screen there now)
    CHECK(ReadCard(kScreen, m.Fn(), c) == ReadWhy::screen_gone);
    m.U64(kScreen, addr::kLocationScreen);
    m.U64(kScreen + addr::kAnimOut, 0);
    CHECK(ReadCard(kScreen, m.Fn(), c) == ReadWhy::no_anim);
    MakeScreen(m, std::numeric_limits<float>::quiet_NaN());
    CHECK(ReadCard(kScreen, m.Fn(), c) == ReadWhy::bad_values);
    MakeScreen(m, 10, 0);   // (no frames)
    CHECK(ReadCard(kScreen, m.Fn(), c) == ReadWhy::bad_values);
    CHECK(std::string(WhyText(ReadWhy::no_screen)).find("0x84c07ec8") != std::string::npos);
}

TEST_CASE("place card: up only between LocationIn's first and last frame, as the game's update stops it") {
    Card c;
    c.in.frames = 240;
    c.in.frame = 0;
    CHECK_FALSE(Up(c));
    c.in.frame = 0.5f;
    CHECK(Up(c));
    c.in.frame = 239.5f;
    CHECK(Up(c));
    c.in.frame = 240;
    CHECK_FALSE(Up(c));
    c.in.frames = 0;
    c.in.frame = 5;
    CHECK_FALSE(Up(c));
}

TEST_CASE("place card: the copy fades with the game's frame") {
    Card c;
    c.in.frames = 240;
    c.in.frame = 0;
    CHECK(AlphaOf(c) == 0.0f);
    c.in.frame = 10;
    CHECK(AlphaOf(c) == doctest::Approx(0.5));
    c.in.frame = 100;
    CHECK(AlphaOf(c) == doctest::Approx(1.0));
    c.in.frame = 210;   // (halfway from 180 to 240)
    CHECK(AlphaOf(c) == doctest::Approx(0.5));
    c.in.frame = 100;
    c.out.frames = 20;
    c.out.frame = 5;   // (a menu forces it out: a quarter through)
    CHECK(AlphaOf(c) == doctest::Approx(0.75));
    c.out.frame = 20;
    CHECK(AlphaOf(c) == 0.0f);
    Card s;   // (a short card: out from three quarters)
    s.in.frames = 100;
    s.in.frame = 87.5f;
    CHECK(AlphaOf(s) == doctest::Approx(0.5));
}

TEST_CASE("place card: small or large, field or dungeon") {
    Card c;
    c.size.frame = 1;
    CHECK(VariantOf(c, SizeMode::Auto) == Variant::Small);
    c.size.frame = 0;
    CHECK(VariantOf(c, SizeMode::Auto) == Variant::Large);
    CHECK(VariantOf(c, SizeMode::Small) == Variant::Small);
    c.size.frame = 1;
    CHECK(VariantOf(c, SizeMode::Large) == Variant::Large);
    c.region.frame = 0;
    CHECK(RegionOf(c) == 0);
}

TEST_CASE("place card: player 2's box is player 1's, moved into her half (side by side and stacked)") {
    const float w = 1920, h = 1080;
    const Box p1{0, 0, 960, 1080}, p2{960, 0, 960, 1080};
    const Box a = CardBox(p1, w, h, true, CoopLocalHud::FitMode::Keep), b = CardBox(p2, w, h, true, CoopLocalHud::FitMode::Keep);
    CHECK(b.x == doctest::Approx(a.x + 960));
    CHECK(b.y == doctest::Approx(a.y));
    CHECK(b.w == doctest::Approx(960));
    CHECK(b.h == doctest::Approx(540));
    CHECK(b.y == doctest::Approx(270));   // (Location_00's anchor: the middle of the view)
    // the same box player 1's canvas fit gives (P1FitFor): its centre and scale
    const CoopLocalSplit::Fit f = CoopLocalHudAnchor::P1FitFor({0, 0, 960, 1080}, 1920, 1080, CoopLocalHud::FitMode::Keep,
                                                               addr::kLocationScreen, true);
    CHECK(f.sx == doctest::Approx(a.w / w));
    CHECK((f.tx + 1) * 0.5 * w == doctest::Approx(a.x + a.w * 0.5));
    CHECK((1 - f.ty) * 0.5 * h == doctest::Approx(a.y + a.h * 0.5));
    // stacked: player 2's view below
    const Box top{0, 0, 1920, 540}, low{0, 540, 1920, 540};
    const Box c = CardBox(top, w, h, true, CoopLocalHud::FitMode::Keep), d = CardBox(low, w, h, true, CoopLocalHud::FitMode::Keep);
    CHECK(d.x == doctest::Approx(c.x));
    CHECK(d.y == doctest::Approx(c.y + 540));
    // anchors off: the top box; the stretch fit: the whole view
    CHECK(CardBox(p2, w, h, false, CoopLocalHud::FitMode::Keep).y == doctest::Approx(0));
    CHECK(CardBox(p2, w, h, true, CoopLocalHud::FitMode::Stretch) == p2);
}

TEST_CASE("place card: the small card lands where the game drew player 1's, mirrored into player 2's half") {
    // saa9 adult-qsx-p1-2c-other-B: the game's card in player 1's half, capitals centred at y 729, words from x 52 to
    // 303 ("Kokiri Forest"), the line from x 42 to 337 at y 755.
    const Box b{960, 270, 960, 540};   // (player 2's box, side by side at 1920 x 1080)
    const float per_px = 5.19f;        // ("Kokiri Forest" in the card's font: width per pixel of size)
    const Placed p = Place(b, Variant::Small, per_px, 0.8f, 0.64f);
    CHECK(p.px == doctest::Approx(49.0));
    CHECK(p.x == doctest::Approx(960 + 50).epsilon(0.01));
    const float caps_mid = p.y + (0.8f - 0.32f) * p.px;
    CHECK(caps_mid == doctest::Approx(729).epsilon(0.005));
    const float right = p.x + per_px * p.px;
    CHECK(right == doctest::Approx(960 + 304).epsilon(0.01));
    REQUIRE(p.line);
    // the line: the bar then the flourish, touching, its stroke at y 755, visible from about 42 to 337
    CHECK(p.bar.x + p.bar.w == doctest::Approx(p.end.x));
    const float k = 96.0f / 64.0f * 0.25f;
    CHECK(p.end.w == doctest::Approx((277 - 185) * k));
    CHECK(p.bar.y + 36.5f * k == doctest::Approx(270 + (1080 + 860) * 0.25f));
    CHECK(p.bar.y + 36.5f * k == doctest::Approx(755).epsilon(0.005));
    CHECK(p.bar.x + 16 * k == doctest::Approx(960 + 42).epsilon(0.01));
    CHECK(p.end.x + p.end.w - 12 * k == doctest::Approx(960 + 338).epsilon(0.01));
    CHECK(p.bar.h == doctest::Approx(24));
}

TEST_CASE("place card: the large card is centred, with no line, and nothing for an empty box") {
    const Box b{960, 270, 960, 540};
    const Placed p = Place(b, Variant::Large, 5.0f, 0.8f, 0.64f);
    CHECK_FALSE(p.line);
    CHECK(p.x + 5.0f * p.px * 0.5f == doctest::Approx(960 + 480));
    CHECK(p.px == doctest::Approx(59.0));
    const Placed none = Place({0, 0, 0, 0}, Variant::Small, 5.0f, 0.8f, 0.64f);
    CHECK(none.px == 0.0f);
    CHECK_FALSE(none.line);
}

TEST_CASE("place card: a pane's words are read only when they look like a place name") {
    const auto t = [](const std::u16string& s, std::size_t pad = 98) {
        std::vector<std::uint8_t> b(std::max(pad, (s.size() + 1) * 2), 0);
        for (std::size_t i = 0; i < s.size(); i++) b[2 * i] = s[i] & 0xFF, b[2 * i + 1] = s[i] >> 8;
        return PlaceText(b.data(), pad);
    };
    CHECK(t(u"Kokiri Forest") == std::optional<std::string>("Kokiri Forest"));
    CHECK(t(u"Zora's Domain") == std::optional<std::string>("Zora's Domain"));
    CHECK(t(u"Forêt Kokiri") == std::optional<std::string>("For\xc3\xaat Kokiri"));
    CHECK(t(u"Lon Lon Ranch") == std::optional<std::string>("Lon Lon Ranch"));
    CHECK_FALSE(t(u"A").has_value());              // (too short)
    CHECK_FALSE(t(u"12").has_value());             // (no letter)
    CHECK_FALSE(t(u"Ko\x0ekiri").has_value());     // (a control code)
    CHECK_FALSE(t(u"Kokiri一").has_value());   // (not a Latin letter)
    CHECK_FALSE(t(std::u16string(60, u'a'), 200).has_value());   // (too long)
    const std::vector<std::uint8_t> no_end(98, 'a');
    CHECK_FALSE(PlaceText(no_end.data(), no_end.size()).has_value());
}

TEST_CASE("place card: the pane's text offset is locked only on the scene's own name, then read for every card") {
    Mem m;
    const std::uint64_t pane = 0x3000000;
    std::vector<std::uint8_t> bytes(PaneText::kScan, 0);
    const auto ptr = [&](std::uint64_t off, std::uint64_t v) { std::memcpy(bytes.data() + off, &v, 8); };
    ptr(0x08, 0x4000000);   // a pointer to other words
    ptr(0x10, 0x5);         // not a pointer
    ptr(0x48, 0x4100000);   // the text
    m.Put(pane, bytes.data(), bytes.size());
    m.Utf16(0x4000000, u"T Small");
    m.Utf16(0x4100000, u"Kokiri Forest");
    PaneText pt;
    // a scene name that is not the pane's words: not locked, the scene's name
    PaneText::Answer a = pt.Words(pane, m.Fn(), "Hyrule Field");
    CHECK(a.text == "Hyrule Field");
    CHECK_FALSE(a.from_pane);
    CHECK_FALSE(pt.Locked().has_value());
    // the same words: locked at +0x48
    a = pt.Words(pane, m.Fn(), "Kokiri Forest");
    CHECK(a.text == "Kokiri Forest");
    CHECK(a.from_pane);
    CHECK(a.locked_now);
    REQUIRE(pt.Locked().has_value());
    CHECK(*pt.Locked() == 0x48);
    // later: an area of a scene (the scene's name says Hyrule Field, the game's card says Lon Lon Ranch)
    m.Utf16(0x4100000, u"Lon Lon Ranch");
    a = pt.Words(pane, m.Fn(), "Hyrule Field");
    CHECK(a.text == "Lon Lon Ranch");
    CHECK(a.from_pane);
    CHECK_FALSE(a.locked_now);
    // the pane's words unreadable now: the scene's name
    m.Utf16(0x4100000, u"\x0e\x01");
    a = pt.Words(pane, m.Fn(), "Hyrule Field");
    CHECK(a.text == "Hyrule Field");
    CHECK_FALSE(a.from_pane);
    // no pane, or no name to look for: the expected name, nothing locked
    PaneText fresh;
    CHECK(fresh.Words(0, m.Fn(), "Kokiri Forest").text == "Kokiri Forest");
    CHECK(fresh.Words(pane, m.Fn(), "").text.empty());
    CHECK_FALSE(fresh.Locked().has_value());
}

TEST_CASE("place card: run edges for the log") {
    Runs r;
    CHECK(r.Step(false) == Runs::Edge::none);
    CHECK(r.Step(true) == Runs::Edge::began);
    CHECK(r.Step(true) == Runs::Edge::none);
    CHECK(r.Step(false) == Runs::Edge::ended);
}

// ---- Fix round 1 (review 2026-11-21 16:50: B1 the words again, B2 a frozen card) -------------------------------------

TEST_CASE("place card: the fix round's switches, re-read and stuck guard, are on unless 0") {
    CHECK(RereadOn(nullptr));
    CHECK(RereadOn("1"));
    CHECK_FALSE(RereadOn("0"));
    CHECK(StuckOn(nullptr));
    CHECK_FALSE(StuckOn("0"));
}

TEST_CASE("place card: the HUD site's note reads the screen's vtable, once per new canvas") {
    Mem m;
    MakeScreen(m, 0);
    int reads = 0;
    const ReadFn base = m.Fn();
    const ReadFn counted = [&](std::uint64_t a, void* out, std::size_t n) { reads++; return base(a, out, n); };
    Watch w;
    w.Note(kCanvas, nullptr);
    CHECK(w.Screen() == 0);
    w.Note(0x100, counted);   // (no room for a screen before it: no read)
    CHECK(reads == 0);
    m.U64(0x3000000, 0x84c08300);   // another screen (MapMenu_00) at canvas 0x3000000 + 0x1b8
    w.Note(0x3000000 + 0x1b8, counted);
    CHECK(w.Screen() == 0);
    CHECK(reads == 1);
    w.Note(kCanvas, counted);
    CHECK(w.Screen() == kScreen);
    CHECK(reads == 2);
    w.Note(kCanvas, counted);   // already noted: no read
    w.Note(kCanvas, counted);
    CHECK(reads == 2);
    w.Note(0x3000000 + 0x1b8, counted);   // other screens are read but never replace it
    CHECK(w.Screen() == kScreen);
    w.Note(0x7000000, counted);   // unreadable: nothing
    CHECK(w.Screen() == kScreen);
}

namespace {
// What the draw does each drawn frame with Runs, Fresh and Stuck (coop_local_place_card_draw.h), with the switches.
struct Sim {
    Runs runs;
    Fresh fresh;
    Stuck stuck;
    bool reread = true, guard = true;
    int reads = 0;   // times the words were read
    std::string words, scene;
    bool shown = false;
    void Draw(const Card& c, std::uint64_t now_ms) {
        const bool up = Up(c);
        const Runs::Edge e = runs.Step(up);
        const Fresh::Why fw = fresh.Step(up, c.in.frame, now_ms);
        const bool again = reread && e == Runs::Edge::none && Fresh::Again(fw);
        const Stuck::Answer h = stuck.Step(up, c.in.frame, now_ms);
        if (e == Runs::Edge::began || again) reads++, words = scene;
        shown = up && !words.empty() && !(guard && h.hide);
    }
};
Card CardAt(float frame, int frames = 240) {
    Card c;
    c.in = {frame, frames};
    c.size = {1, 1};
    c.out = {0, 20};
    c.region = {0, 1};
    return c;
}
}  // namespace

TEST_CASE("place card: B1, a quick zone change reads the new place's words, although the card never went down") {
    for (const bool reread : {true, false}) {
        Sim s;
        s.reread = reread;
        s.scene = "Kokiri Forest";
        std::uint64_t t = 1000;
        for (float f = 1; f <= 60; f += 1, t += 16) s.Draw(CardAt(f), t);   // card A plays
        CHECK(s.words == "Kokiri Forest");
        CHECK(s.reads == 1);
        // a loading zone: the picture is whole for 1.5 s, so the copy is not drawn; the game's card B starts meanwhile
        t += 1500;
        s.scene = "Lost Woods";
        s.Draw(CardAt(25), t);
        CHECK(s.words == (reread ? "Lost Woods" : "Kokiri Forest"));   // (off: the old words, the bug)
        CHECK(s.reads == (reread ? 2 : 1));
        CHECK(s.shown);
        for (float f = 26; f <= 40; f += 1) s.Draw(CardAt(f), t += 16);   // steady again: no more reads
        CHECK(s.reads == (reread ? 2 : 1));
    }
}

TEST_CASE("place card: B1, a gap where card B is further on than card A was still re-reads") {
    Sim s;
    s.scene = "Kokiri Forest";
    std::uint64_t t = 0;
    for (float f = 1; f <= 10; f += 1) s.Draw(CardAt(f), t += 16);
    s.scene = "Lost Woods";
    s.Draw(CardAt(120), t += 3000);   // (a long load: B is already half way)
    CHECK(s.words == "Lost Woods");
}

TEST_CASE("place card: B1, a card that starts again without a gap (its frame went back) re-reads") {
    Fresh f;
    std::uint64_t t = 0;
    CHECK(f.Step(true, 1, t += 16) == Fresh::Why::first);
    for (float x = 2; x < 150; x += 1) CHECK(f.Step(true, x, t += 16) == Fresh::Why::none);
    CHECK(f.Step(true, 3, t += 16) == Fresh::Why::restart);
    CHECK(f.Step(true, 4, t += 16) == Fresh::Why::none);
    CHECK(f.Step(true, 3.5f, t += 16) == Fresh::Why::none);   // (less than a frame back: not a new card)
    CHECK(f.Step(false, 0, t += 16) == Fresh::Why::none);
    CHECK(f.Step(true, 1, t += 16) == Fresh::Why::first);   // (Runs' own new run)
    CHECK(f.Step(true, 2, t += 1000) == Fresh::Why::gap);
    CHECK(f.Step(true, 3, t - 5000) == Fresh::Why::gap);   // (a clock that went back counts as a gap)
    CHECK(Fresh::Again(Fresh::Why::gap));
    CHECK(Fresh::Again(Fresh::Why::restart));
    CHECK_FALSE(Fresh::Again(Fresh::Why::first));
    CHECK_FALSE(Fresh::Again(Fresh::Why::none));
    CHECK(std::string(FreshText(Fresh::Why::gap)).find(';') == std::string::npos);
}

TEST_CASE("place card: B2, a card frame that stops moving hides the copy after a second of drawn frames") {
    for (const bool guard : {true, false}) {
        Sim s;
        s.guard = guard;
        s.scene = "Kokiri Forest";
        std::uint64_t t = 0;
        for (float f = 1; f <= 90; f += 1) s.Draw(CardAt(f), t += 16);
        CHECK(s.shown);
        // the game stops updating Location_00 at frame 90 of 240 (no ForceOut, no last frame)
        int shown_draws = 0;
        for (int i = 0; i < 120; i++) {   // ~1.9 s
            s.Draw(CardAt(90), t += 16);
            shown_draws += s.shown ? 1 : 0;
        }
        if (guard) {
            CHECK(shown_draws >= 60);   // ~1 s still shown (a live card may hold a moment)
            CHECK(shown_draws <= 64);
            CHECK_FALSE(s.shown);       // then hidden, for good while it stays
        } else {
            CHECK(shown_draws == 120);  // (off: up for ever, the bug)
        }
    }
}

TEST_CASE("place card: B2, the stuck answer says it once, and shows the copy again once the frame moves") {
    Stuck st;
    std::uint64_t t = 0;
    CHECK_FALSE(st.Step(true, 1, t += 16).hide);
    int said = 0;
    for (int i = 0; i < 100; i++) {
        const Stuck::Answer a = st.Step(true, 1, t += 16);
        said += a.stuck_now ? 1 : 0;
    }
    CHECK(said == 1);
    CHECK(st.IsStuck());
    const Stuck::Answer back = st.Step(true, 2, t += 16);
    CHECK_FALSE(back.hide);
    CHECK(back.moved_again);
    CHECK_FALSE(st.IsStuck());
    CHECK_FALSE(st.Step(true, 3, t += 16).moved_again);
    // down clears it
    for (int i = 0; i < 100; i++) st.Step(true, 3, t += 16);
    CHECK(st.IsStuck());
    CHECK_FALSE(st.Step(false, 0, t += 16).hide);
    CHECK_FALSE(st.IsStuck());
    CHECK_FALSE(st.Step(true, 1, t += 16).hide);
}

TEST_CASE("place card: B2, time across a gap does not count, but after a gap the copy waits for the frame to move") {
    Stuck st;
    std::uint64_t t = 0;
    for (float f = 1; f <= 50; f += 1) CHECK_FALSE(st.Step(true, f, t += 16).hide);
    // a pause menu (picture whole, the game paused): 5 s with no draw, the same frame after it
    CHECK(st.Step(true, 50, t += 5000).hide);   // held back until it moves ...
    CHECK_FALSE(st.IsStuck());                  // ... but not stuck: the 5 s were not drawn frames
    CHECK_FALSE(st.Step(true, 51, t += 16).hide);   // the game runs on: shown at once
    // a return to title or a load with the card frozen: same frame after the gap, and it never moves again
    for (float f = 52; f <= 60; f += 1) st.Step(true, f, t += 16);
    int hidden = 0;
    CHECK(st.Step(true, 60, t += 4000).hide);
    for (int i = 0; i < 80; i++) hidden += st.Step(true, 60, t += 16).hide ? 1 : 0;
    CHECK(hidden == 80);       // never shown again while it stays
    CHECK(st.IsStuck());       // and said as stuck after a second of drawn frames
}

TEST_CASE("place card: B2, a card played at 30 updates a second under 60 drawn frames is never held back") {
    Sim s;
    s.scene = "Hyrule Field";
    std::uint64_t t = 0;
    int hidden = 0;
    for (int i = 0; i < 470; i++) {   // the whole card, each frame drawn twice
        const float f = 1.0f + static_cast<float>(i / 2);
        if (f >= 240) break;
        s.Draw(CardAt(f), t += 16);
        hidden += s.shown ? 0 : 1;
    }
    CHECK(hidden == 0);
    s.Draw(CardAt(0), t += 16);   // the game's own end
    CHECK_FALSE(s.shown);
}

TEST_CASE("place card: B1 and B2 together, a frozen old card over a load is re-read and then held back") {
    Mem m;
    MakeScreen(m, 70);
    Card c;
    REQUIRE(ReadCard(kScreen, m.Fn(), c) == ReadWhy::ok);
    Sim s;
    s.scene = "Kokiri Forest";
    std::uint64_t t = 0;
    s.Draw(c, t += 16);
    CHECK(s.shown);
    s.scene = "Hyrule Field";
    s.Draw(c, t += 2000);   // the same frozen frame after a load
    CHECK(s.words == "Hyrule Field");
    CHECK_FALSE(s.shown);
}
