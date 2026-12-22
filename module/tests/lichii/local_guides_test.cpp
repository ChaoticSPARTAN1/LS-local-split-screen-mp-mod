// Tests for split screen's own control guides and player 2's minimap (lichii/hook/coop_local_guides.h,
// lichii/hook/coop_local_minimap.h). Stream rc2ui-hud, credit ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_guides.h"
#include "coop_local_minimap.h"

namespace {

using namespace CoopLocalGuides;
using CoopLocalHud::Box;

// A font where every character is half as wide as it is high.
float FakeWidth(const std::string& s, float px) { return static_cast<float>(s.size()) * px * 0.5f; }
std::optional<std::string> GameWords(std::string_view label) {
    if (label == "Accelerate") return std::string("Dash");
    if (label == "Dive") return std::string("Dive");
    return std::nullopt;
}

// Round sak12: side by side at 1920 x 1080, player 1 left, player 2 right.
constexpr Box kP1{0, 0, 960, 1080}, kP2{960, 0, 960, 1080};

}  // namespace

TEST_CASE("guides: a swim command gives the swim guide, a plain move none, anything else unknown") {
    CHECK(GuideOf(false, std::string_view("SwimMove")) == Guide::swim);
    CHECK(GuideOf(false, std::string_view("SwimWait")) == Guide::swim);
    CHECK(GuideOf(false, std::string_view("EvtSwimWait")) == Guide::swim);
    CHECK(GuideOf(false, std::string_view("Float")) == Guide::swim);
    CHECK(GuideOf(false, std::string_view("Wait")) == Guide::none);
    CHECK(GuideOf(false, std::string_view("Run")) == Guide::none);
    CHECK(GuideOf(false, std::string_view("Move")) == Guide::none);
    CHECK(GuideOf(true, std::string_view("SwimMove")) == Guide::none);   // (an event: the game's HUD is away)
    // (review B2) Not modelled: unknown, never drawn by the module.
    CHECK(GuideOf(false, std::nullopt) == Guide::unknown);
    for (const char* a : {"LockOnWait", "LockOnMove", "CutS1", "LadderWait", "HoldItem", "BowCharge", "DekuNutThrow",
                          "BoomerangThrow", "HookshotShoot", "Jump", "FootClamber", "CliffHold", "Grab", "WaitSomething"})
        CHECK_MESSAGE(GuideOf(false, std::string_view(a)) == Guide::unknown, a);
}

TEST_CASE("guides: an item out of its slot makes a plain move unknown, the sword and shield do not") {
    using S = std::optional<std::string>;
    CHECK(ItemOut(std::nullopt, S{}) == std::nullopt);                     // (not read)
    CHECK(ItemOut(std::uint8_t{0}, S{"Weapon_Sword_Kokiri"}) == false);    // (nothing in hand)
    CHECK(ItemOut(std::uint8_t{0x01}, S{"Weapon_Sword_Kokiri"}) == false); // (sword out)
    CHECK(ItemOut(std::uint8_t{0x11}, S{"Weapon_Sword_Master"}) == false); // (sword and shield out)
    CHECK(ItemOut(std::uint8_t{0x80}, S{"Weapon_Sword_Kokiri"}) == false); // (a mask: slot 7)
    CHECK(ItemOut(std::uint8_t{0x02}, S{"Weapon_Sword_Kokiri"}) == true);  // (round sak12: her Deku Stick, slot 1)
    CHECK(ItemOut(std::uint8_t{0x08}, S{}) == true);                       // (the slingshot aimed, slot 3)
    CHECK(ItemOut(std::uint8_t{0x20}, S{}) == true);
    CHECK(ItemOut(std::uint8_t{0x40}, S{}) == true);
    CHECK(ItemOut(std::uint8_t{0x04}, S{}) == true);
    CHECK(ItemOut(std::uint8_t{0x01}, S{"Weapon_DekuStick"}) == true);     // (a stick in the sword hand, docs/puppet.md)
    CHECK(ItemOut(std::uint8_t{0x01}, S{""}) == false);
    CHECK(ItemOut(std::uint8_t{0x01}, std::nullopt) == false);
    // What the guide says then.
    CHECK(GuideOf(false, std::string_view("Wait"), true) == Guide::unknown);
    CHECK(GuideOf(false, std::string_view("Wait"), std::nullopt) == Guide::unknown);
    CHECK(GuideOf(false, std::string_view("Wait"), false) == Guide::none);
    CHECK(GuideOf(false, std::string_view("SwimWait"), true) == Guide::swim);   // (in the water the swim guide rules)
    CHECK(GuideOf(true, std::string_view("Wait"), true) == Guide::none);
}

TEST_CASE("guides: the hide mode switch, unset is always, 0 is the first patch") {
    CHECK(HideModeOf(nullptr) == HideMode::always);
    CHECK(HideModeOf("") == HideMode::always);
    CHECK(HideModeOf("always") == HideMode::always);
    CHECK(HideModeOf("1") == HideMode::always);
    CHECK(HideModeOf("unknown") == HideMode::unknown);
    CHECK(HideModeOf("0") == HideMode::differ);
    CHECK(HideModeOf("differ") == HideMode::differ);
    CHECK(ForMode(Guide::unknown, HideMode::differ) == Guide::none);
    CHECK(ForMode(Guide::unknown, HideMode::unknown) == Guide::unknown);
    CHECK(ForMode(Guide::swim, HideMode::differ) == Guide::swim);
    CHECK(std::string_view(NameOf(Guide::unknown)) == "unknown");
    CHECK(std::string_view(NameOf(HideMode::always)) == "always");
}

TEST_CASE("guides: an unknown counts at once and is let go only after five samples") {
    Steady s;
    CHECK(s.Step(Guide::unknown) == Guide::unknown);   // (at once: hide first)
    for (int i = 1; i < kUnknownRelease; i++) CHECK(s.Step(Guide::none) == Guide::unknown);
    CHECK(s.Step(Guide::none) == Guide::none);
    // A flicker between unknown and a plain move stays unknown.
    s.Reset();
    for (int i = 0; i < 20; i++) CHECK(s.Step(i % 2 == 0 ? Guide::unknown : Guide::none) == Guide::unknown);
    // Swimming wins over an unknown only after five swim samples in a row.
    for (int i = 1; i < kUnknownRelease; i++) CHECK(s.Step(Guide::swim) == Guide::unknown);
    CHECK(s.Step(Guide::swim) == Guide::swim);
    CHECK(s.Step(Guide::unknown) == Guide::unknown);
}

TEST_CASE("guides: the swim guide is the game's Dive set, Dash with X then Dive Hold with A") {
    const auto e = EntriesOf(Guide::swim);
    REQUIRE(e.size() == 2);
    CHECK(std::string_view(e[0].label) == "Accelerate");
    CHECK(e[0].key == 'X');
    CHECK_FALSE(e[0].hold);
    CHECK(std::string_view(e[1].label) == "Dive");
    CHECK(e[1].key == 'A');
    CHECK(e[1].hold);
    CHECK(EntriesOf(Guide::none).empty());
}

TEST_CASE("guides: a guide changes only after two samples in a row, so one odd sample never blinks it") {
    Steady s;
    CHECK(s.Step(Guide::swim) == Guide::none);
    CHECK(s.Step(Guide::swim) == Guide::swim);
    CHECK(s.Step(Guide::none) == Guide::swim);   // (one odd sample)
    CHECK(s.Step(Guide::swim) == Guide::swim);
    CHECK(s.Step(Guide::none) == Guide::swim);
    CHECK(s.Step(Guide::none) == Guide::none);
    s.Reset();
    CHECK(s.Now() == Guide::none);
}

TEST_CASE("guides: the game's guide is hidden only while the two players' guides differ") {
    // Round sak12: player 1 on land, player 2 swimming: the game's guide blinked between the two. Hidden, his (none)
    // and her swim guide drawn by the module.
    Plan p = PlanFor(true, true, true, Guide::none, Guide::swim);
    CHECK(p.hide_game);
    CHECK(p.p1 == Guide::none);
    CHECK(p.p2 == Guide::swim);
    // The other way round: his own swim guide drawn in his half.
    p = PlanFor(true, true, true, Guide::swim, Guide::none);
    CHECK(p.hide_game);
    CHECK(p.p1 == Guide::swim);
    CHECK(p.p2 == Guide::none);
    // Both swim: the game's guide stays (it shows the same), hers drawn too.
    p = PlanFor(true, true, true, Guide::swim, Guide::swim);
    CHECK_FALSE(p.hide_game);
    CHECK(p.p1 == Guide::none);
    CHECK(p.p2 == Guide::swim);
    // Neither: as before.
    CHECK(PlanFor(true, true, true, Guide::none, Guide::none) == Plan{});
    // (the first patch, mode differ: an unknown is none there)
    CHECK(PlanFor(true, true, true, Guide::none, Guide::unknown, HideMode::differ) == Plan{});
}

TEST_CASE("guides: mode always hides the game's guide for the whole split, mode unknown on any unknown") {
    for (const Guide a : {Guide::none, Guide::swim, Guide::unknown})
        for (const Guide b : {Guide::none, Guide::swim, Guide::unknown}) {
            const Plan p = PlanFor(true, true, true, a, b, HideMode::always);
            CHECK(p.hide_game);
            CHECK(p.p1 == (a == Guide::swim ? Guide::swim : Guide::none));   // (an unknown is never drawn)
            CHECK(p.p2 == (b == Guide::swim ? Guide::swim : Guide::none));
            const Plan u = PlanFor(true, true, true, a, b, HideMode::unknown);
            CHECK(u.hide_game == (a == Guide::unknown || b == Guide::unknown || a != b));
            CHECK(u.p2 == p.p2);
            CHECK(u.p1 == (u.hide_game ? p.p1 : Guide::none));
            // Off, not split, no words: nothing in any mode.
            for (const HideMode m : {HideMode::differ, HideMode::unknown, HideMode::always}) {
                CHECK(PlanFor(false, true, true, a, b, m) == Plan{});
                CHECK(PlanFor(true, false, true, a, b, m) == Plan{});
                CHECK(PlanFor(true, true, false, a, b, m) == Plan{});
            }
        }
}

TEST_CASE("guides: round sak12 Deku Stick, her stick out and him on land, the game's guide hidden on every sample") {
    // kid-it-DekuStick: player 2 holds the stick (slot 1 drawn, commands Wait / CutS1 / LockOnWait), player 1 stands on
    // land (Wait). The game's "Swing (RT) / Put Away (B)" blinked in his half. Now: hidden on every sample, in both the
    // default mode and the fail-safe mode, and nothing of it is drawn by the module in either half (0 blink frames).
    const char* her[] = {"Wait", "CutS1", "CutS1", "Wait", "LockOnWait", "LockOnWait", "Move", "Wait", "CutS1", "Wait"};
    for (const HideMode m : {HideMode::always, HideMode::unknown}) {
        Steady g1, g2;
        Board b;
        int hidden = 0;
        std::int64_t t = 10000;
        const auto his_hand = ItemOut(std::uint8_t{0x01}, std::string("Weapon_Sword_Kokiri"));
        const auto her_hand = ItemOut(std::uint8_t{0x02}, std::string("Weapon_Sword_Kokiri"));
        for (const char* a : her) {
            const Guide s1 = g1.Step(ForMode(GuideOf(false, std::string_view("Wait"), his_hand), m));
            const Guide s2 = g2.Step(ForMode(GuideOf(false, std::string_view(a), her_hand), m));
            b.Set(PlanFor(true, true, true, s1, s2, m), t);
            CHECK_MESSAGE(b.HidesGame(kCtrlGuide, t + 50), a);
            const auto p = b.Get(t + 50);
            REQUIRE(p);
            CHECK(p->p1 == Guide::none);
            CHECK(p->p2 == Guide::none);
            hidden++;
            t += 100;
        }
        CHECK(hidden == 10);
    }
    // The first patch (mode differ) did not catch it: that is the off-switch's "as before".
    Steady g1, g2;
    const Guide s1 = g1.Step(ForMode(GuideOf(false, std::string_view("Wait"), false), HideMode::differ));
    const Guide s2 = g2.Step(ForMode(GuideOf(false, std::string_view("CutS1"), true), HideMode::differ));
    CHECK_FALSE(PlanFor(true, true, true, s1, s2, HideMode::differ).hide_game);
}

TEST_CASE("guides: the board carries an unknown guide") {
    Board b;
    b.Set(PlanFor(true, true, true, Guide::unknown, Guide::swim, HideMode::unknown), 1000);
    REQUIRE(b.Get(1001));
    CHECK(b.Get(1001)->hide_game);
    CHECK(b.Get(1001)->p1 == Guide::none);
    CHECK(b.Get(1001)->p2 == Guide::swim);
}

TEST_CASE("guides: no module guide or minimap in a half whose player has a quick swap carousel up") {
    // (review B1) rc2-qs-nopause keeps the views split under the carousel, so the P2 HUD draw runs on.
    CHECK(CarouselShown(true, false, false, false));     // open
    CHECK(CarouselShown(false, true, false, false));     // closing, in its fade
    CHECK(CarouselShown(false, false, true, true));      // just pressed, its backdrop already drawn
    CHECK_FALSE(CarouselShown(false, false, true, false));   // a press that opens nothing (yet): nothing hidden
    CHECK_FALSE(CarouselShown(false, false, false, true));   // idle
    CarouselBoard c;
    CHECK_FALSE(c.Covers(0, 1000));   // (nothing published)
    CHECK_FALSE(c.Covers(1, 1000));
    c.Set(1, false, 1000);            // her carousel, in her half
    CHECK(c.Covers(1, 1100));
    CHECK_FALSE(c.Covers(0, 1100));   // (his half keeps his guide)
    c.Set(0, false, 2000);            // his carousel
    CHECK(c.Covers(0, 2001));
    CHECK_FALSE(c.Covers(1, 2001));   // (her minimap and guide stay: she is playing on)
    c.Set(1, true, 3000);             // a carousel over the whole picture (the quick swap's half switch off)
    CHECK(c.Covers(0, 3001));
    CHECK(c.Covers(1, 3001));
    c.Set(-1, true, 4000);            // none
    CHECK_FALSE(c.Covers(0, 4001));
    CHECK_FALSE(c.Covers(1, 4001));
    c.Set(1, false, 5000);
    CHECK_FALSE(c.Covers(1, 5000 + CarouselBoard::kStaleMs + 1));   // (stale: drawn, as before)
    CHECK_FALSE(c.Covers(1, 4999));                                  // (clock went back)
    c.Clear();
    CHECK_FALSE(c.Covers(1, 5001));
    CHECK(CarouselGateOn(nullptr));
    CHECK(CarouselGateOn("1"));
    CHECK_FALSE(CarouselGateOn("0"));
}

TEST_CASE("guides: off, not split or no words in the pack: nothing hidden, nothing drawn, as before") {
    CHECK(PlanFor(false, true, true, Guide::none, Guide::swim) == Plan{});
    CHECK(PlanFor(true, false, true, Guide::none, Guide::swim) == Plan{});
    CHECK(PlanFor(true, true, false, Guide::none, Guide::swim) == Plan{});
    CHECK(On(nullptr));
    CHECK(On("1"));
    CHECK_FALSE(On("0"));
}

TEST_CASE("guides: the board hides only the guide screen, and nothing once stale") {
    Board b;
    CHECK_FALSE(b.Get(1000));
    CHECK_FALSE(b.HidesGame(kCtrlGuide, 1000));
    b.Set(PlanFor(true, true, true, Guide::none, Guide::swim), 1000);
    REQUIRE(b.Get(1500));
    CHECK(b.Get(1500)->hide_game);
    CHECK(b.Get(1500)->p2 == Guide::swim);
    CHECK(b.HidesGame(kCtrlGuide, 1500));
    CHECK_FALSE(b.HidesGame(0x84c05a50, 1500));   // (DoCommand_00: never)
    CHECK_FALSE(b.HidesGame(0x84c08300, 1500));   // (MapMenu_00: never)
    CHECK_FALSE(b.HidesGame(kCtrlGuide, 1000 + Board::kStaleMs + 1));
    b.Set(PlanFor(true, true, true, Guide::swim, Guide::swim), 2000);
    CHECK_FALSE(b.HidesGame(kCtrlGuide, 2001));
    b.Clear();
    CHECK_FALSE(b.Get(2001));
}

TEST_CASE("guides: the hidden fit is a full-scale shift that puts every corner of the canvas far outside the picture") {
    // The game's HUD projection as stored (column-major M: 2 / 3840, 2 / 2160 on the diagonal, centred), and its
    // y-flipped copy.
    CoopLocalSplit::CanvasMtx m{};
    m[0] = 2.0f / 3840.0f, m[5] = 2.0f / 2160.0f, m[10] = 1.0f, m[15] = 1.0f;
    for (int i = 0; i < 16; i++) m[16 + i] = m[i];
    m[16 + 5] = -m[5];
    REQUIRE(CoopLocalSplit::FlipOf(m) == 1);
    // (review B3) Never a zero-scale (degenerate) matrix: the scale stays the game's own.
    CHECK(kHidden.sx == 1.0);
    CHECK(kHidden.sy == 1.0);
    const auto o = CoopLocalSplit::FitStored(m, kHidden, 1);
    CHECK(o[0] == doctest::Approx(m[0]));
    CHECK(o[5] == doctest::Approx(m[5]));
    CHECK(o[16 + 5] == doctest::Approx(m[16 + 5]));
    CHECK(o[0] * o[5] - o[4] * o[1] == doctest::Approx(m[0] * m[5]));   // (invertible: the determinant is the game's own)
    for (const float x : {-1920.0f, 1920.0f})
        for (const float y : {-1080.0f, 1080.0f}) {
            const float cx = o[0] * x + o[4] * y + o[12], cy = o[1] * x + o[5] * y + o[13];
            CHECK(std::fabs(cx) > 1.5f);
            CHECK(std::fabs(cy) > 1.5f);
            const float fx = o[16 + 0] * x + o[16 + 4] * y + o[16 + 12], fy = o[16 + 1] * x + o[16 + 5] * y + o[16 + 13];
            CHECK(std::fabs(fx) > 1.5f);
            CHECK(std::fabs(fy) > 1.5f);
        }
}

TEST_CASE("guides: player 1's guide lands where the game drew it in round sak12, player 2's at the same place in hers") {
    const auto a = Lay(kP1, 1920, 1080, Guide::swim, GameWords, "Hold", FakeWidth);
    REQUIRE(a);
    // Words: Dash, Dive, (Hold); keys X then A.
    REQUIRE(a->texts.size() == 3);
    CHECK(a->texts[0].s == "Dash");
    CHECK(a->texts[1].s == "Dive");
    CHECK(a->texts[2].s == "(Hold)");
    REQUIRE(a->keys.size() == 2);
    CHECK(a->keys[0].key == 'X');
    CHECK(a->keys[1].key == 'A');
    // Middle line 1044.5 of 1080 (the still: about 1044), centred across the half (the still: about 470 of 960).
    const float mid = a->back.y + a->back.h * 0.5f;
    CHECK(mid == doctest::Approx(1044.5f));
    CHECK(a->back.x + a->back.w * 0.5f == doctest::Approx(480.0f));
    CHECK(a->back.h == doctest::Approx(32.0f));
    CHECK(a->back.y + a->back.h <= 1080.0f);
    // In order left to right: Dash, its key, Dive, (Hold), its key.
    CHECK(a->texts[0].x < a->keys[0].at.x);
    CHECK(a->keys[0].at.x < a->texts[1].x);
    CHECK(a->texts[1].x < a->texts[2].x);
    CHECK(a->texts[2].x < a->keys[1].at.x);
    // The smaller "(Hold)" on the same baseline as "Dive".
    CHECK(a->texts[2].y + a->texts[2].px == doctest::Approx(a->texts[1].y + a->texts[1].px));
    // Player 2's: the same, moved by the half's width.
    const auto b = Lay(kP2, 1920, 1080, Guide::swim, GameWords, "Hold", FakeWidth);
    REQUIRE(b);
    CHECK(b->back.x == doctest::Approx(a->back.x + 960.0f));
    CHECK(b->back.y == doctest::Approx(a->back.y));
    CHECK(b->keys[1].at.x == doctest::Approx(a->keys[1].at.x + 960.0f));
}

TEST_CASE("guides: an entry with no word is left out, no word at all or no guide is nothing") {
    const auto only_dash = [](std::string_view l) -> std::optional<std::string> {
        return l == "Accelerate" ? std::optional<std::string>("Dash") : std::nullopt;
    };
    const auto a = Lay(kP2, 1920, 1080, Guide::swim, only_dash, "Hold", FakeWidth);
    REQUIRE(a);
    CHECK(a->texts.size() == 1);
    CHECK(a->keys.size() == 1);
    const auto none = [](std::string_view) -> std::optional<std::string> { return std::nullopt; };
    CHECK_FALSE(Lay(kP2, 1920, 1080, Guide::swim, none, "Hold", FakeWidth));
    CHECK_FALSE(Lay(kP2, 1920, 1080, Guide::none, GameWords, "Hold", FakeWidth));
    CHECK_FALSE(Lay(Box{}, 1920, 1080, Guide::swim, GameWords, "Hold", FakeWidth));
    // No "Hold" word: "Dive" alone.
    const auto c = Lay(kP2, 1920, 1080, Guide::swim, GameWords, "", FakeWidth);
    REQUIRE(c);
    CHECK(c->texts.size() == 2);
}

TEST_CASE("guides: the key pictures of the HUD pack") {
    CHECK(KeyFile('A') == "key-a.png");
    CHECK(KeyFile('B') == "key-b.png");
    CHECK(KeyFile('X') == "key-x.png");
    CHECK(KeyFile('Y') == "key-y.png");
    CHECK(KeyFile('Z').empty());
    CHECK(KeyFile(0).empty());
}

TEST_CASE("minimap: the area picture of her age from the HUD pack") {
    CHECK(CoopLocalMinimap::MapFile("KokiriForest", false) == "maps/Mini_KokiriForest_Child_00.png");
    CHECK(CoopLocalMinimap::MapFile("HyruleField", true) == "maps/Mini_HyruleField_Adult_00.png");
    CHECK(CoopLocalMinimap::MapFile("", true).empty());
    CHECK(CoopLocalMinimap::On(nullptr));
    CHECK_FALSE(CoopLocalMinimap::On("0"));
}

TEST_CASE("minimap: her picture sits at the bottom right of her half, where player 1's is in his (round sak12)") {
    // Player 1's Kokiri Forest picture in the still: about 247 px square, its middle at about (826, 1000) of his half.
    const Box p1 = CoopLocalMinimap::PictureBox(kP1, 1920, 1080, 355, 355);
    CHECK(p1.w == doctest::Approx(247.0f));
    CHECK(p1.h == doctest::Approx(247.0f));
    CHECK(p1.x + p1.w * 0.5f == doctest::Approx(826.0f));
    CHECK(p1.y + p1.h * 0.5f == doctest::Approx(1000.0f));
    const Box p2 = CoopLocalMinimap::PictureBox(kP2, 1920, 1080, 500, 500);
    CHECK(p2.x == doctest::Approx(p1.x + 960.0f));
    CHECK(p2.y == doctest::Approx(p1.y));
    // Inside her half across; down, only the picture's see-through rim may run past the window's bottom edge, as the
    // game's does (the area itself ended at y 1057 in the still).
    CHECK(p2.x >= kP2.x);
    CHECK(p2.x + p2.w <= kP2.x + kP2.w);
    CHECK(p2.w == doctest::Approx(p1.w));   // (a 500 px Mini picture: the same size on screen)
    CHECK(p2.y + p2.h * 0.5f <= kP2.y + kP2.h);
    // A picture that is not square keeps its shape inside the window.
    const Box tall = CoopLocalMinimap::PictureBox(kP2, 1920, 1080, 1000, 2000);
    CHECK(tall.h == doctest::Approx(988.0f * 0.25f));
    CHECK(tall.w < tall.h);
    CHECK(CoopLocalMinimap::PictureBox(kP2, 1920, 1080, 0, 100).w == 0.0f);
    CHECK(CoopLocalMinimap::PictureBox(Box{}, 1920, 1080, 2000, 1440).w == 0.0f);
}

TEST_CASE("minimap: her arrow at her place on the picture, held inside it, pointing the way she faces") {
    coop::overlay::map::Capture c;
    c.location = "KokiriForest";
    c.centre_x = 10.0f, c.centre_z = 20.0f, c.height = 100.0f;
    const Box pic{1000, 900, 200, 200};   // (the Mini picture: Height 100 m across and down; rc2hud-7's measured rule)
    const float span = 100.0f * CoopLocalMapIcons::SpanPerHeight();
    // At the picture's middle; no rotation: pointing up.
    auto a = CoopLocalMinimap::ArrowOn(pic, c, {10.0f, 0.0f, 20.0f}, std::nullopt);
    REQUIRE(a);
    CHECK(a->x == doctest::Approx(1100.0f));
    CHECK(a->y == doctest::Approx(1000.0f));
    CHECK_FALSE(a->clamped);
    CHECK_FALSE(a->angle);
    auto corners = CoopLocalMinimap::ArrowCorners(*a, 1.0f);
    CHECK(corners[1] < a->y);   // (its tip above its middle)
    // 30 m east and 20 m south (+Z is down on the picture).
    a = CoopLocalMinimap::ArrowOn(pic, c, {40.0f, 0.0f, 40.0f}, std::nullopt);
    REQUIRE(a);
    CHECK(a->x == doctest::Approx(1100.0f + 30.0f / span * 200.0f));
    CHECK(a->y == doctest::Approx(1000.0f + 20.0f / span * 200.0f));
    // Far outside: held at the edge.
    a = CoopLocalMinimap::ArrowOn(pic, c, {5000.0f, 0.0f, 20.0f}, std::nullopt);
    REQUIRE(a);
    CHECK(a->clamped);
    CHECK(a->x <= pic.x + pic.w);
    // Facing +Z (the identity rotation): pointing down the picture.
    a = CoopLocalMinimap::ArrowOn(pic, c, {10.0f, 0.0f, 20.0f}, std::array<float, 4>{0, 0, 0, 1});
    REQUIRE(a);
    REQUIRE(a->angle);
    corners = CoopLocalMinimap::ArrowCorners(*a, 1.0f);
    CHECK(corners[1] > a->y);
    CHECK(corners[0] == doctest::Approx(a->x).epsilon(0.001));
    // Bad numbers: nothing.
    CHECK_FALSE(CoopLocalMinimap::ArrowOn(pic, c, {NAN, 0.0f, 0.0f}, std::nullopt));
    coop::overlay::map::Capture flat = c;
    flat.height = 0.0f;
    CHECK_FALSE(CoopLocalMinimap::ArrowOn(pic, flat, {10.0f, 0.0f, 20.0f}, std::nullopt));
}

TEST_CASE("minimap: her place on the board goes stale after a second") {
    CoopLocalMinimap::Board b;
    const auto t0 = CoopLocalMinimap::Board::Clock::time_point{} + std::chrono::seconds(100);
    CHECK_FALSE(b.Get(t0));
    CoopLocalMinimap::Place p;
    p.scene = "KokiriForest_Child";
    b.Set(p, t0);
    REQUIRE(b.Get(t0 + std::chrono::milliseconds(500)));
    CHECK(b.Get(t0 + std::chrono::milliseconds(500))->scene == "KokiriForest_Child");
    CHECK_FALSE(b.Get(t0 + std::chrono::milliseconds(1500)));
    b.Set(p, t0);
    b.Clear();
    CHECK_FALSE(b.Get(t0));
}
