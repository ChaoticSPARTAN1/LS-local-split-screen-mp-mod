// Tests for the game's map icons on player 2's split-screen minimap (lichii/hook/coop_local_map_icons.h, stream
// rc2hud-7): the pack's icon table, which icons show, where they go on the picture, and drawing them into it.
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_map_icons.h"
#include "coop_local_minimap.h"

namespace {

using namespace CoopLocalMapIcons;

// Kakariko Village as the game's map table has it (Game/MapCaptureInfo: camera -50, 42; Height 246).
coop::overlay::map::Capture Kakariko() {
    coop::overlay::map::Capture c;
    c.location = "KakarikoVillage";
    c.scenes = {"KakarikoVillage_Child", "KakarikoVillage_Adult", "KakarikoVillage_Adult_Alternative"};
    c.centre_x = -50.0f, c.centre_z = 42.0f, c.height = 246.0f;
    c.floors = {{}};
    return c;
}

// The pack's lines for kid Kakariko (tools/puppet_pack/hud_mapicons.py on the game's Banc files), shortened.
constexpr const char* kKakariko =
    "# coop map icons 1\n"
    "scene KakarikoVillage_Child\n"
    "i e MapIconArrow_00 -127.76 56.57 66.0 0 -\n"
    "i e MapIconArrow_00 -39.38 -28.28 355.0 0 -\n"
    "i e MapIconArrow_00 24.51 68.20 270.0 0 -\n"
    "i d MapIconArrow_00 -29.02 44.22 240.0 0 -\n"
    "i f MapIconSign_00 -25.44 75.59 0.0 0 b:GatheringTokenGold_FirstTalk\n"
    "i h MapIconCollectHeartPieceCheck_00 1.48 37.52 0.0 0 k:b9d0070b468f26d2\n"
    "i fh MapIconCollectHeartPieceCheck_00 -25.44 75.59 0.0 0 b:GatheringTokenGold_FirstTalk&b:KakarikoVillage_IsAfterSave_Npc_Hylia_025\n"
    "i s MapIconCollectSkullSignCheck_00 -73.60 43.48 0.0 0 k:6a8d9b2373d08fcb\n"
    "scene KakarikoVillage_Adult_Alternative\n"
    "i f MapIconObaba_00 -27.70 29.30 0.0 0 b:KakarikoVillage_ObabaShop_FirstTalk\n";

const Icon& Nth(const std::vector<Icon>& icons, std::size_t i) { return icons.at(i); }

}  // namespace

TEST_CASE("map icons: the switch picks the kinds, default exits, places and taken heart pieces") {
    const Kinds def = KindsFrom(nullptr);
    CHECK(def[static_cast<std::size_t>(Kind::exit)]);
    CHECK(def[static_cast<std::size_t>(Kind::place)]);
    CHECK(def[static_cast<std::size_t>(Kind::heart)]);
    CHECK(def[static_cast<std::size_t>(Kind::place_heart)]);
    CHECK_FALSE(def[static_cast<std::size_t>(Kind::dungeon_in)]);   // (the photo's well, sak12's Deku Tree: no arrow)
    CHECK_FALSE(def[static_cast<std::size_t>(Kind::skull)]);
    CHECK(KindsFrom("1") == def);
    CHECK(KindsFrom("") == def);
    CHECK(KindsFrom("bogus") == def);
    const Kinds none = KindsFrom("0");
    for (bool b : none) CHECK_FALSE(b);
    for (bool b : KindsFrom("all")) CHECK(b);
    const Kinds two = KindsFrom("e,s");
    CHECK(two[static_cast<std::size_t>(Kind::exit)]);
    CHECK(two[static_cast<std::size_t>(Kind::skull)]);
    CHECK_FALSE(two[static_cast<std::size_t>(Kind::place)]);
    CHECK(KindOf("fh") == Kind::place_heart);
    CHECK_FALSE(KindOf("q"));
    CHECK(std::string(NameOf(Kind::place)) == "f");
}

TEST_CASE("map icons: the map rule, default the measured 1.0, bad values ignored") {
    CHECK(SpanFrom(nullptr) == doctest::Approx(1.0f));
    CHECK(SpanFrom("1.3889") == doctest::Approx(1.3889f));
    CHECK(SpanFrom("0.1") == doctest::Approx(1.0f));
    CHECK(SpanFrom("nan") == doctest::Approx(1.0f));
    CHECK(SpanFrom("2x") == doctest::Approx(1.0f));
    CHECK(SpanPerHeight() == doctest::Approx(1.0f));   // (the tests run without the switch)
}

TEST_CASE("map icons: the pack's table, terms, bad lines and the scene lookup") {
    int bad = -1;
    const Table t = Table::Parse(std::string(kKakariko) +
                                     "i q MapIconArrow_00 0 0 0 0 -\n"            // (an unknown kind)
                                     "i e ../evil 0 0 0 0 -\n"                     // (a path out of the folder)
                                     "i e MapIconArrow_00 nope 0 0 0 -\n"          // (not a number)
                                     "i f MapIconSign_00 0 0 0 0 k:123\n"          // (a short key)
                                     "i f MapIconSign_00 0 0 0 2 -\n"              // (a slot past 1)
                                     "scene\n",                                     // (no name)
                                 &bad);
    CHECK(bad == 6);
    CHECK(t.Scenes() == 2);
    CHECK(t.Icons() == 9);
    const auto* kid = t.Find("KakarikoVillage_Child");
    REQUIRE(kid);
    REQUIRE(kid->size() == 8);
    CHECK(Nth(*kid, 0).kind == Kind::exit);
    CHECK(Nth(*kid, 0).turn == doctest::Approx(66.0f));
    CHECK(Nth(*kid, 0).when.empty());
    CHECK(Nth(*kid, 3).kind == Kind::dungeon_in);
    const Icon& web = Nth(*kid, 4);
    CHECK(web.kind == Kind::place);
    CHECK(web.picture == "MapIconSign_00");
    REQUIRE(web.when.size() == 1);
    CHECK_FALSE(web.when[0].key64);
    CHECK(web.when[0].name == "GatheringTokenGold_FirstTalk");
    const Icon& heart = Nth(*kid, 5);
    REQUIRE(heart.when.size() == 1);
    CHECK(heart.when[0].key64);
    CHECK(heart.when[0].key == 0xb9d0070b468f26d2ull);
    CHECK(Nth(*kid, 6).kind == Kind::place_heart);
    CHECK(Nth(*kid, 6).when.size() == 2);
    // (by its exact scene; an area's own era scene otherwise; nothing for an unknown one)
    CHECK(t.Find("KakarikoVillage_Adult_Alternative"));
    CHECK(t.Find("KakarikoVillage_Adult_Whatever", "KakarikoVillage", false) == kid);
    CHECK_FALSE(t.Find("KakarikoVillage_Adult", "KakarikoVillage", true));
    CHECK_FALSE(t.Find("Nowhere"));
    CHECK(TermOf("k:6A8D9B2373D08FCB")->key == 0x6a8d9b2373d08fcbull);
    CHECK_FALSE(TermOf("k:6a8d9b2373d08fcz"));
    CHECK_FALSE(TermOf("x:1"));
    CHECK_FALSE(TermOf("b:"));
}

TEST_CASE("map icons: what shows follows the game's flags (a place once open, a heart piece once taken)") {
    const Table t = Table::Parse(kKakariko);
    const auto& kid = *t.Find("KakarikoVillage_Child");
    std::map<std::string, bool> flags;
    const Lookup look = [&flags](const Term& term) -> std::optional<bool> {
        const auto it = flags.find(term.text);
        if (it == flags.end()) return std::nullopt;
        return it->second;
    };
    const Kinds def = KindsFrom(nullptr);
    // Nothing read yet: the three exits (always) only; the well's door and the Skulltula are not default kinds.
    CHECK(Mask(kid, def, look) == 0b111u);
    // ChaoticSPARTAN1's photo 2: the House of Skulltula talked to: its web too, no hearts.
    flags["b:GatheringTokenGold_FirstTalk"] = true;
    CHECK(Mask(kid, def, look) == 0b10111u);
    // Its prize taken: the place's heart; the lone heart piece taken: its mark.
    flags["b:KakarikoVillage_IsAfterSave_Npc_Hylia_025"] = true;
    flags["k:b9d0070b468f26d2"] = true;
    CHECK(Mask(kid, def, look) == 0b1110111u);
    // A flag read as false hides again; a place's heart needs the place open too.
    flags["b:GatheringTokenGold_FirstTalk"] = false;
    CHECK(Mask(kid, def, look) == 0b0100111u);
    // Every kind: the well's door, and the Skulltula's mark once its key is set.
    flags["k:6a8d9b2373d08fcb"] = true;
    CHECK(Mask(kid, KindsFrom("all"), look) == 0b10101111u);
    CHECK(Mask(kid, KindsFrom("0"), look) == 0u);
    CHECK_FALSE(Shows(Nth(kid, 4), def, Lookup{}));   // (no lookup: a flagged icon never shows)
    // The terms asked about, once each, of the kinds on only.
    const auto terms = TermsOf(kid, def);
    CHECK(terms.size() == 3);   // (the web's flag, the heart's key, the prize's flag: not the Skulltula's key)
    CHECK(TermsOf(kid, KindsFrom("all")).size() == 4);
    CHECK(TermsOf(kid, KindsFrom("e")).empty());
}

TEST_CASE("map icons: Kakariko's icons land where ChaoticSPARTAN1's photo 2 shows them (the Mini picture, 1067 px)") {
    const Table t = Table::Parse(kKakariko);
    const auto& kid = *t.Find("KakarikoVillage_Child");
    const auto cap = Kakariko();
    const float w = 1067.0f;
    // Measured on the photo, in the game's Mini picture's pixels (the photo's minimap fitted to the picture by four
    // trees and the well: 1.097 photo pixels per picture pixel, no turn).
    struct Seen {
        std::size_t icon;
        float x, y;
    };
    for (const Seen s : {Seen{4, 640.0f, 678.6f},     // the web on the hexagon roof (the House of Skulltula)
                         Seen{2, 880.7f, 646.7f},     // the right exit's arrows (to the Graveyard)
                         Seen{1, 580.7f, 203.6f},     // the top exit's (Death Mountain Trail)
                         Seen{0, 173.0f, 584.7f}}) {  // the left exit's (Hyrule Field)
        const auto at = PlaceOn(Nth(kid, s.icon), cap, w, w);
        REQUIRE(at);
        CAPTURE(s.icon);
        CHECK(std::abs(at->x - s.x) < 12.0f);   // (within 1.1 % of the picture: the photo is a phone video's still)
        CHECK(std::abs(at->y - s.y) < 12.0f);
    }
    // rc2ui-hud's first rule (2000 / 1440) misses them by 4 % to 9 % of the picture.
    const auto old_web = PlaceOn(Nth(kid, 4), cap, w, w, 2000.0f / 1440.0f);
    REQUIRE(old_web);
    CHECK(std::abs(old_web->y - 678.6f) > 30.0f);
    // The exits' arrows point out of the area: right 270, up 355, left (and a little up) 66.
    const auto right = *PlaceOn(Nth(kid, 2), cap, w, w);
    CHECK(right.angle == doctest::Approx(270.0f * 3.14159265f / 180.0f));
    // An exit's arrows 5.7 % across, a place 5.1 %; a taken mark 0.5 / 0.7 of a place; a place's heart at its upper right.
    CHECK(right.size == doctest::Approx(kExitIcon * w));
    CHECK(PlaceOn(Nth(kid, 4), cap, w, w)->size == doctest::Approx(kIcon * w));
    const auto mark = *PlaceOn(Nth(kid, 5), cap, w, w);
    CHECK(mark.size == doctest::Approx(kIcon * w * 0.5f / 0.7f));
    const auto web = *PlaceOn(Nth(kid, 4), cap, w, w);
    const auto prize = *PlaceOn(Nth(kid, 6), cap, w, w);
    CHECK(prize.x > web.x);
    CHECK(prize.y < web.y);
    CHECK(prize.angle == 0.0f);
    // Bad numbers: nothing.
    auto flat = cap;
    flat.height = 0.0f;
    CHECK_FALSE(PlaceOn(Nth(kid, 4), flat, w, w));
    CHECK_FALSE(PlaceOn(Nth(kid, 4), cap, 0.0f, w));
}

TEST_CASE("map icons: her arrow follows the same map rule as the icons") {
    const auto cap = Kakariko();
    const CoopLocalHud::Box pic{100, 200, 1067, 1067};
    // Standing on the House of Skulltula's placement: her arrow where its web is drawn.
    const auto arrow = CoopLocalMinimap::ArrowOn(pic, cap, {-25.44f, 0.0f, 75.59f}, std::nullopt);
    REQUIRE(arrow);
    Icon web;
    web.kind = Kind::place, web.x = -25.44f, web.z = 75.59f;
    const auto at = *PlaceOn(web, cap, pic.w, pic.h);
    CHECK(arrow->x == doctest::Approx(pic.x + at.x));
    CHECK(arrow->y == doctest::Approx(pic.y + at.y));
}

namespace {
// A 16 x 16 icon: its top half opaque red, its bottom half clear (an arrow's head is up).
Rgba TopRed() {
    Rgba r;
    r.w = r.h = 16;
    r.px.assign(16 * 16 * 4, 0);
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 16; x++) {
            std::uint8_t* p = &r.px[(static_cast<std::size_t>(y) * 16 + static_cast<std::size_t>(x)) * 4];
            p[0] = 255, p[3] = 255;
        }
    return r;
}
Rgba Blank(int w, int h, std::uint8_t alpha) {
    Rgba r;
    r.w = w, r.h = h;
    r.px.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 0);
    for (std::size_t i = 3; i < r.px.size(); i += 4) r.px[i] = alpha;
    return r;
}
const std::uint8_t* At(const Rgba& r, int x, int y) {
    return &r.px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(r.w) + static_cast<std::size_t>(x)) * 4];
}
}  // namespace

TEST_CASE("map icons: an icon drawn into the picture, turned as the game turns the exits' arrows") {
    const Rgba icon = TopRed();
    // Unturned: red above the middle, the picture untouched below it.
    Rgba pic = Blank(64, 64, 255);
    CHECK(Compose(pic, icon, Placed{32, 32, 16, 0}) > 0);
    CHECK(At(pic, 32, 26)[0] > 200);
    CHECK(At(pic, 32, 38)[0] == 0);
    CHECK(At(pic, 32, 26)[3] == 255);   // (over an opaque picture: still opaque)
    // Turned 270 (counter-clockwise): pointing right, red right of the middle.
    pic = Blank(64, 64, 255);
    Compose(pic, icon, Placed{32, 32, 16, 270.0f * 3.14159265f / 180.0f});
    CHECK(At(pic, 38, 32)[0] > 200);
    CHECK(At(pic, 26, 32)[0] == 0);
    // Turned 90: pointing left.
    pic = Blank(64, 64, 255);
    Compose(pic, icon, Placed{32, 32, 16, 90.0f * 3.14159265f / 180.0f});
    CHECK(At(pic, 26, 32)[0] > 200);
    CHECK(At(pic, 38, 32)[0] == 0);
    // Over a see-through picture: the icon's own colour and alpha (no dark fringe).
    pic = Blank(64, 64, 0);
    Compose(pic, icon, Placed{32, 32, 16, 0});
    CHECK(At(pic, 32, 26)[0] == 255);
    CHECK(At(pic, 32, 26)[3] == 255);
    CHECK(At(pic, 32, 40)[3] == 0);
    // Half off the picture's corner: only the inside is drawn; bad boxes draw nothing.
    pic = Blank(64, 64, 255);
    CHECK(Compose(pic, icon, Placed{1, 1, 16, 0}) > 0);
    CHECK(Compose(pic, icon, Placed{1, 1, 0, 0}) == 0);
    CHECK(Compose(pic, icon, Placed{NAN, 1, 16, 0}) == 0);
    CHECK(Compose(pic, Rgba{}, Placed{32, 32, 16, 0}) == 0);
    // Made smaller (a 16 px icon in 4 px): the mean, not one sample.
    pic = Blank(64, 64, 0);
    Compose(pic, icon, Placed{32, 32, 4, 0});
    CHECK(At(pic, 31, 30)[3] > 0);
}

TEST_CASE("map icons: drawing order, marks under exits under places under a place's hearts") {
    const Table t = Table::Parse(kKakariko);
    const auto& kid = *t.Find("KakarikoVillage_Child");
    const auto order = DrawOrder(kid, 0xFFu);
    REQUIRE(order.size() == 8);
    CHECK(kid[order.front()].kind == Kind::heart);
    CHECK(kid[order[1]].kind == Kind::skull);
    CHECK(kid[order.back()].kind == Kind::place_heart);
    CHECK(kid[order[order.size() - 2]].kind == Kind::place);
    CHECK(DrawOrder(kid, 0b100u) == std::vector<std::size_t>{2});
}

TEST_CASE("map icons: the flags travel from the calc thread to the draw thread for the area asked about") {
    Board b;
    CHECK(b.Ready());
    const auto web = *TermOf("b:GatheringTokenGold_FirstTalk");
    const auto heart = *TermOf("k:b9d0070b468f26d2");
    b.Want({web, heart});
    CHECK_FALSE(b.Ready());
    CHECK_FALSE(b.Value(web));
    int bool_reads = 0;
    const auto bool_flag = [&bool_reads](const std::string& name) -> std::optional<bool> {
        bool_reads++;
        return name == "GatheringTokenGold_FirstTalk";
    };
    const auto key64 = [](std::uint64_t key) -> std::optional<bool> {
        if (key == 0xb9d0070b468f26d2ull) return std::nullopt;   // (not in the game's tables)
        return true;
    };
    AnswerNow(b, bool_flag, key64);
    CHECK(b.Ready());
    CHECK(bool_reads == 1);
    CHECK(b.Value(web) == std::optional<bool>(true));
    CHECK_FALSE(b.Value(heart));
    // The same terms again: still answered; new ones: not ready until the next answer.
    b.Want({web, heart});
    CHECK(b.Ready());
    const auto [terms, asked] = b.Wanted();
    b.Want({heart});
    b.Answer(asked, {{web.text, false}});   // (an answer to the older question is dropped)
    CHECK_FALSE(b.Ready());
    CHECK(b.Value(web) == std::optional<bool>(true));
    AnswerNow(b, bool_flag, key64);
    CHECK(b.Ready());
    CHECK_FALSE(b.Value(web));   // (no longer asked about)
    b.Clear();
    CHECK(b.Ready());
    CHECK(terms.size() == 2);
}

TEST_CASE("map icons: an area's picture is made again only when its icons change, kMaxPerArea at most") {
    Made m;
    const std::string kak = "maps/Mini_KakarikoVillage_Child_00.png";
    CHECK(m.For(kak, 0b111).what == Made::Do::make);
    m.Note(kak, 0b111, 7);
    CHECK(m.For(kak, 0b111).what == Made::Do::use);
    CHECK(m.For(kak, 0b111).id == 7);
    CHECK(m.For(kak, 0b10111).what == Made::Do::make);
    m.Note(kak, 0b10111, 0);   // (no room: the last good one stands for it)
    CHECK(m.For(kak, 0b10111).id == 7);
    CHECK(m.Last(kak) == 7);
    m.Note(kak, 1, 8);
    m.Note(kak, 2, 9);
    CHECK(m.Count(kak) == kMaxPerArea);
    const auto keep = m.For(kak, 3);
    CHECK(keep.what == Made::Do::keep);
    CHECK(keep.id == 9);
    CHECK(m.For("maps/Mini_KokiriForest_Child_00.png", 3).what == Made::Do::make);
    CHECK(m.Last("maps/none.png") == 0);
}
