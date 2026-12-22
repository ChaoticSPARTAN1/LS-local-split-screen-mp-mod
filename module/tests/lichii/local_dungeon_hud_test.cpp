// Tests for player 2's dungeon HUD in split screen: the small-key / boss-key counter and her own floor label
// (lichii/hook/coop_local_dungeon_hud.h, stream rc2hud-8). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_dungeon_hud.h"

namespace {

using namespace CoopLocalDungeonHud;
using CoopLocalHud::Box;

// The game's own floors (Banc/BancBasedResource/MapParam, read 2026-11-21) and words (LayoutMsg/MapMenu_00), as
// tools/puppet_pack/hud_keys.py writes them.
constexpr const char* kFloorsTxt =
    "# floors.txt\n"
    "label -4 B4\nlabel -3 B3\nlabel -2 B2\nlabel -1 B1\nlabel 0 1F\nlabel 1 2F\nlabel 2 3F\nlabel 3 4F\nlabel 4 5F\n"
    "dungeon InsideTheDekuTree -2 45 73 93.5 106.5 118\n"
    "dungeon WaterTemple -1 85 96.9742 108.7 115.61\n"
    "dungeon ShadowTemple -4 -47.1483 49.3423 72.8526 89.8542\n"
    "dungeon IceCavern 0 65\n";

TEST_CASE("dungeon HUD: switches") {
    CHECK(On(nullptr));
    CHECK_FALSE(On("0"));
    CHECK(On("1"));
    CHECK(KeysModeFrom(nullptr) == KeysMode::owned);
    CHECK(KeysModeFrom("0") == KeysMode::off);
    CHECK(KeysModeFrom("always") == KeysMode::always);
    CHECK(KeysModeFrom("owned") == KeysMode::owned);
    CHECK(KeysModeFrom("anything") == KeysMode::owned);
    CHECK_FALSE(FloorOn(nullptr));
    CHECK_FALSE(FloorOn("0"));
    CHECK_FALSE(FloorOn("on"));
    CHECK(FloorOn("1"));
}

TEST_CASE("dungeon HUD: the scene's dungeon, its keys' flag names as the game's") {
    CHECK(DungeonOf("ForestTemple") == "ForestTemple");
    CHECK(DungeonOf("InsideTheDekuTree") == "InsideTheDekuTree");
    CHECK(DungeonOf("GerudoFortress_Adult") == "GerudoFortress");
    CHECK(DungeonOf("GerudoFortress_Child") == "GerudoFortress");
    CHECK(DungeonOf("KokiriForest_Child") == "");
    CHECK(DungeonOf("HyruleField_Adult") == "");
    CHECK(DungeonOf("") == "");
    CHECK(DungeonOf("_Adult") == "");
    // (coop/host/src/game_items.cpp: the same hashes the co-op flag sync uses)
    CHECK(KeysHash("ForestTemple") == 0x90237092u);
    CHECK(KeysHash("InsideTheDekuTree") == 0x0914ba07u);
    CHECK(KeysHash("GerudoFortress") == 0x3a28b6a4u);
    CHECK(BossKeyHash("ForestTemple") == 0x427333a0u);
    CHECK(BossKeyHash("WaterTemple") == 0x79daf80au);
}

TEST_CASE("dungeon HUD: floors.txt parses, bad lines are counted and skipped") {
    int bad = -1;
    const Table t = ParseTable(kFloorsTxt, &bad);
    CHECK(bad == 0);
    CHECK(t.labels.size() == 9);
    CHECK(LabelOf(t, -1) == "B1");
    CHECK(LabelOf(t, 0) == "1F");
    CHECK(LabelOf(t, 4) == "5F");
    CHECK(LabelOf(t, 5) == "");
    REQUIRE(t.dungeons.count("WaterTemple") == 1);
    CHECK(t.dungeons.at("WaterTemple").lowest == -1);
    CHECK(t.dungeons.at("WaterTemple").y.size() == 4);
    const Table b = ParseTable("label x B1\nlabel 9 9F\ndungeon A -1 5 4\ndungeon B -1\ndungeon C z 1\nfloor 1\n"
                               "label 1 2 F\r\ndungeon D 0 nan\ndungeon E -1 1 2\n",
                               &bad);
    CHECK(bad == 7);
    CHECK(LabelOf(b, 1) == "2 F");   // (the rest of the line, a CR dropped)
    CHECK(b.dungeons.size() == 1);
    CHECK(b.dungeons.count("E") == 1);
    CHECK(ParseTable("").dungeons.empty());
}

TEST_CASE("dungeon HUD: the floor rule puts the room entrances on their rooms' floors") {
    const Table t = ParseTable(kFloorsTxt);
    const Floors& deku = t.dungeons.at("InsideTheDekuTree");
    // (MapParam rooms: entrance heights and the floors the rooms list)
    CHECK(FloorOf(deku, 53.0f) == -2);       // room 9, B2
    CHECK(FloorOf(deku, 75.2f) == -1);       // room 4, B1
    CHECK(FloorOf(deku, 92.5f) == -1);       // room 4's high door, still B1
    CHECK(FloorOf(deku, 94.55f) == 0);       // room 0, 1F
    CHECK(FloorOf(deku, 109.3f) == 1);       // room 1, 2F
    CHECK(FloorOf(deku, 119.5f) == 2);       // room 3, 3F
    CHECK(FloorOf(deku, 73.0f) == -1);       // exactly at a floor's height: that floor
    CHECK(FloorOf(deku, 72.999f) == -2);
    CHECK(FloorOf(deku, 10.0f) == -2);       // below the lowest: the lowest
    CHECK(FloorOf(deku, 500.0f) == 2);       // above the highest: the highest
    CHECK_FALSE(FloorOf(deku, NAN).has_value());
    CHECK_FALSE(FloorOf(Floors{}, 50.0f).has_value());
    const Floors& shadow = t.dungeons.at("ShadowTemple");
    CHECK(FloorOf(shadow, 41.29f) == -4);    // B4 (the boat's floor)
    CHECK(FloorOf(shadow, 90.4f) == -1);     // the entrance, B1
    CHECK(FloorOf(t.dungeons.at("IceCavern"), 80.0f) == 0);
}

TEST_CASE("dungeon HUD: a new floor shows once it has held 300 ms, a gap takes it at once") {
    Hold h;
    CHECK(h.Step(0, 1000) == 0);
    CHECK(h.Step(-1, 1100) == 0);            // (a fall past a floor's height: not yet)
    CHECK(h.Step(0, 1200) == 0);             // (back: no change)
    CHECK(h.Step(-1, 1300) == 0);
    CHECK(h.Step(-1, 1500) == 0);
    CHECK(h.Step(-1, 1600) == -1);           // held 300 ms
    CHECK_FALSE(h.Step(std::nullopt, 1700).has_value());
    CHECK(h.Step(2, 1800) == 2);             // (after nothing: at once)
    CHECK(h.Step(1, 1900) == 2);
    CHECK(h.Step(1, 3500) == 1);             // (a gap of more than 1 s: at once)
}

TEST_CASE("dungeon HUD: when her key counter shows") {
    Sample s;
    s.dungeon = "ForestTemple";
    s.keys = 0;
    CHECK_FALSE(KeysShown(KeysMode::owned, s));
    CHECK(KeysShown(KeysMode::always, s));
    s.keys = 2;
    CHECK(KeysShown(KeysMode::owned, s));
    CHECK_FALSE(KeysShown(KeysMode::off, s));
    s.keys = 0, s.boss = true;
    CHECK(KeysShown(KeysMode::owned, s));
    s.keys = -1, s.boss = false;
    CHECK_FALSE(KeysShown(KeysMode::always, s));   // (not read)
    s.dungeon.clear(), s.keys = 3;
    CHECK_FALSE(KeysShown(KeysMode::owned, s));    // (no dungeon)
    CHECK_FALSE(KeysShown(KeysMode::always, s));
}

TEST_CASE("dungeon HUD: placed where the game's layout has it, in her half's bottom-right box") {
    // Side by side, 1920 x 1080: her half is 960 x 1080 at x 960; the layout box 960 x 540 at its bottom.
    const Box box = MapBox({960, 0, 960, 1080}, 1920, 1080);
    CHECK(box.x == doctest::Approx(960));
    CHECK(box.y == doctest::Approx(540));
    CHECK(box.w == doctest::Approx(960));
    CHECK(box.h == doctest::Approx(540));
    Sample s;
    s.dungeon = "ForestTemple", s.keys = 3;
    const Laid l = Place(box, s, true, "B1");
    REQUIRE(l.pics.size() == 3);
    REQUIRE(l.texts.size() == 2);
    const double u = 540.0 / 2160.0;
    // The small key's icon: (1444, -198) in the layout, 0.3 of 512 units.
    CHECK(l.pics[2].art == Art::SmallKey);
    CHECK(l.pics[2].at.x + l.pics[2].at.w / 2 == doctest::Approx(960 + (1920 + 1444) * u));
    CHECK(l.pics[2].at.y + l.pics[2].at.h / 2 == doctest::Approx(540 + (1080 + 198) * u));
    CHECK(l.pics[2].at.w == doctest::Approx(153.6 * u));
    // The base: 760 x 120 at (1330, -220).
    CHECK(l.pics[0].art == Art::Base);
    CHECK(l.pics[0].at.w == doctest::Approx(760 * u));
    CHECK(l.pics[0].at.x + l.pics[0].at.w / 2 == doctest::Approx(960 + (1920 + 1330) * u));
    CHECK(l.pics[0].tint == kBaseTint);
    // The number "3" in T_Num_00's box (1510, -220); the floor word in T_Floor_00's (1690, -862).
    CHECK(l.texts[0].s == "3");
    CHECK(l.texts[0].alpha == 255);
    CHECK(l.texts[0].at.x + l.texts[0].at.w / 2 == doctest::Approx(960 + (1920 + 1510) * u));
    CHECK(l.texts[1].s == "B1");
    CHECK(l.texts[1].at.x + l.texts[1].at.w / 2 == doctest::Approx(960 + (1920 + 1690) * u));
    CHECK(l.texts[1].at.y + l.texts[1].at.h / 2 == doctest::Approx(540 + (1080 + 862) * u));
    // Everything inside her half.
    for (const Pic& p : l.pics) {
        CHECK(p.at.x >= 960);
        CHECK(p.at.x + p.at.w <= 1920);
        CHECK(p.at.y + p.at.h <= 1080);
    }
}

TEST_CASE("dungeon HUD: the boss key takes the right place, the small key moves left, 0 is dimmed") {
    const Box box{0, 0, 3840, 2160};   // (1 pixel per layout unit)
    Sample s;
    s.dungeon = "ForestTemple", s.keys = 0, s.boss = true;
    const Laid l = Place(box, s, true, "");
    REQUIRE(l.pics.size() == 6);
    REQUIRE(l.texts.size() == 1);
    CHECK(l.pics[2].art == Art::SmallKey);
    CHECK(l.pics[2].at.x + l.pics[2].at.w / 2 == doctest::Approx(1920 + 1444 - 350));
    CHECK(l.pics[5].art == Art::BossKey);
    CHECK(l.pics[5].at.x + l.pics[5].at.w / 2 == doctest::Approx(1920 + 1444));
    CHECK(l.pics[5].at.y + l.pics[5].at.h / 2 == doctest::Approx(1080 + 186));
    CHECK(l.pics[5].tint == 0xFFFFFFFFu);
    CHECK(l.texts[0].s == "0");
    CHECK(l.texts[0].alpha == kDimAlpha);
    CHECK((l.pics[2].tint >> 24) == kDimAlpha);
    CHECK(l.pics[5].at.x + l.pics[5].at.w <= 3840);
    // (no keys, no label: nothing)
    CHECK(Place(box, s, false, "").pics.empty());
    CHECK(Place(Box{}, s, true, "B1").texts.empty());
    s.keys = 120, s.boss = false;
    CHECK(Place(box, s, true, "").texts[0].s == "99");
}

TEST_CASE("dungeon HUD: the rule's check against the game's floor for player 1") {
    const Table t = ParseTable(kFloorsTxt);
    const Floors& water = t.dungeons.at("WaterTemple");
    CHECK(CheckP1(water, 100.0f, GameFloors{0, 4, -1}) == Check::agree);
    CHECK(CheckP1(water, 100.0f, GameFloors{1, 4, -1}) == Check::floor_differs);
    CHECK(CheckP1(water, 100.0f, GameFloors{0, 3, -1}) == Check::table_differs);
    CHECK(CheckP1(water, 100.0f, std::nullopt) == Check::unknown);
    CHECK(CheckP1(water, NAN, GameFloors{0, 4, -1}) == Check::unknown);
    CHECK(CheckP1(water, 100.0f, GameFloors{0, 0, 0}) == Check::unknown);
    CHECK(std::string(NameOf(Check::agree)) == "agrees with");
}

TEST_CASE("dungeon HUD: the board goes stale after 1 s") {
    Board b;
    Sample s;
    s.dungeon = "WaterTemple", s.keys = 1;
    const auto t0 = Board::Clock::now();
    b.Set(s, t0);
    REQUIRE(b.Get(t0 + std::chrono::milliseconds(500)).has_value());
    CHECK(b.Get(t0 + std::chrono::milliseconds(500))->keys == 1);
    CHECK_FALSE(b.Get(t0 + std::chrono::milliseconds(1500)).has_value());
    b.Clear();
    CHECK_FALSE(b.Get(t0).has_value());
    Sample n;
    CHECK(n == Sample{});   // (NaN heights compare equal to themselves here)
}

}  // namespace
