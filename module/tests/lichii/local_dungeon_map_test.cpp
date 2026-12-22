// Tests for player 2's dungeon minimap in split screen and her marker over player 1's (lichii/hook/
// coop_local_dungeon_map.h, stream rc2-b023, ledger B023). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_dungeon_map.h"

namespace {

using namespace CoopLocalDungeonMap;
using CoopLocalHud::Box;

// A small table as tools/puppet_pack/hud_dungeonmap.py writes it (Dodongo's Cavern's real floors and rooms 0, 1, 21
// from MapParam, read 2026-11-21).
constexpr const char* kTable =
    "# dungeon.txt\n"
    "floors DodongoCavern 0 90.36 108.0165\n"
    "picture DodongoCavern 0 dungeon/DodongoCavern_1F.png\n"
    "picture DodongoCavern 1 dungeon/DodongoCavern_2F.png\n"
    "room DodongoCavern 0 2.44784e-06 28 1 0 0\n"
    "room DodongoCavern 1 -2.05444e-06 -23.5 1 0 0,1\n"
    "room DodongoCavern 21 24 -78 1 1 0\n"
    "room DodongoCavern 22 23.9 -60.5 1.6 0 -\n";

// Player 2's half, side by side on a 1920 x 1080 picture.
const Box kRightHalf{960, 0, 960, 1080};
const Box kLeftHalf{0, 0, 960, 1080};

std::vector<std::uint8_t> Picture(int w, int h, std::array<std::uint8_t, 4> c) {
    std::vector<std::uint8_t> p(static_cast<std::size_t>(w) * h * 4);
    for (std::size_t i = 0; i < p.size(); i += 4) p[i] = c[0], p[i + 1] = c[1], p[i + 2] = c[2], p[i + 3] = c[3];
    return p;
}

}  // namespace

TEST_CASE("dungeon minimap switches, their defaults and other values") {
    CHECK(On(nullptr));
    CHECK(On("1"));
    CHECK_FALSE(On("0"));
    CHECK(NeedFrom(nullptr) == Need::none);
    CHECK(NeedFrom("map") == Need::map);
    CHECK(NeedFrom("0") == Need::none);
    CHECK(CentreFrom(nullptr) == Centre::room);
    CHECK(CentreFrom("player") == Centre::player);
    CHECK(CentreFrom("room") == Centre::room);
    CHECK(P1ModeFrom(nullptr) == P1Mode::follow);
    CHECK(P1ModeFrom("1") == P1Mode::on);
    CHECK(P1ModeFrom("on") == P1Mode::on);
    CHECK(P1ModeFrom("0") == P1Mode::off);
    CHECK(P1ModeFrom("off") == P1Mode::off);
    CHECK(P1ModeFrom("x") == P1Mode::follow);
    // her marker over his: off by default (rc2ui-hud2-b review B1), on with either switch, never with 0
    CHECK_FALSE(P1On(P1Mode::follow, false));
    CHECK(P1On(P1Mode::follow, true));
    CHECK(P1On(P1Mode::on, false));
    CHECK_FALSE(P1On(P1Mode::off, true));
    CHECK(std::string(NameOf(P1Mode::follow)) == "follow");
}

TEST_CASE("dungeon.txt parses, bad lines are counted and skipped") {
    int bad = -1;
    const Table t = ParseTable(kTable, &bad);
    CHECK(bad == 0);
    REQUIRE(t.size() == 1);
    const Dungeon& d = t.at("DodongoCavern");
    CHECK(d.floors.lowest == 0);
    REQUIRE(d.floors.y.size() == 2);
    CHECK(d.floors.y[1] == doctest::Approx(108.0165));
    CHECK(d.pictures.at(0) == "dungeon/DodongoCavern_1F.png");
    CHECK(d.pictures.at(1) == "dungeon/DodongoCavern_2F.png");
    REQUIRE(d.rooms.size() == 4);
    CHECK(d.rooms.at(1).z == doctest::Approx(-23.5));
    CHECK(d.rooms.at(1).floors == std::vector<int>{0, 1});
    CHECK(d.rooms.at(21).hidden);
    CHECK_FALSE(d.rooms.at(0).hidden);
    CHECK(d.rooms.at(22).zoom == doctest::Approx(1.6));
    CHECK(d.rooms.at(22).floors.empty());
    const Table b = ParseTable("floors X 0 5 3\n"            // not rising
                               "picture X 0 ../../etc/passwd\n"   // out of maps/
                               "picture X 0 /abs.png\n"
                               "picture X 99 a.png\n"           // no such floor
                               "room X -1 0 0 1 0 0\n"          // bad index
                               "room X 1 0 0 0 0 0\n"           // zoom 0
                               "room X 1 0 0 1 2 0\n"           // hidden not 0/1
                               "room X 1 0 0 1 0 0,a\n"         // bad floor list
                               "something else\n"
                               "\r\n# a comment\n",
                               &bad);
    CHECK(bad == 9);
    CHECK(b.empty());
}

TEST_CASE("dungeon minimap window: the game's N_Dungeon_01 moved and sized from the measured field window") {
    const Box w = Window(kRightHalf, 1920, 1080);
    // field window: 988 units across in a 3840 x 2160 layout fitted to her half (u = 0.25); the dungeon window 552 of
    // the field pane's 960, at the field window's scale
    const Box box = CoopLocalHudAnchor::AnchoredBox(kRightHalf, 1920, 1080,
                                                    CoopLocalHudAnchor::Anchor{CoopLocalHudAnchor::V::Bottom, CoopLocalHudAnchor::H::Right});
    REQUIRE(box.h > 0);
    const float u = box.h / 2160.0f, s = 988.0f / 960.0f;
    CHECK(u == doctest::Approx(0.25f));   // (her half 960 wide: the layout fitted by width)
    CHECK(w.w == doctest::Approx(552.0f * s * u));
    CHECK(w.h == doctest::Approx(w.w));
    const Box field = CoopLocalMinimap::PictureBox(kRightHalf, 1920, 1080, 512, 512);
    const float fcx = field.x + field.w * 0.5f, fcy = field.y + field.h * 0.5f;
    CHECK(w.x + w.w * 0.5f - fcx == doctest::Approx(46.0f * s * u));
    CHECK(w.y + w.h * 0.5f - fcy == doctest::Approx(46.0f * s * u));
    // inside her half, at its bottom right
    CHECK(w.x > kRightHalf.x + kRightHalf.w * 0.5f);
    CHECK(w.x + w.w < kRightHalf.x + kRightHalf.w);
    CHECK(w.y + w.h * 0.5f < kRightHalf.y + kRightHalf.h);   // (its rim may run past the bottom, as the field window's)
    // player 1's half: the same place in his
    const Box p1 = Window(kLeftHalf, 1920, 1080);
    CHECK(p1.x == doctest::Approx(w.x - 960.0f));
    CHECK(p1.y == doctest::Approx(w.y));
    // no view: no window
    CHECK(Window(Box{}, 1920, 1080).w == 0);
    CHECK(ArrowRadius(kRightHalf, 1920, 1080) == doctest::Approx(988.0f * 0.25f * 0.045f));
    CHECK(ArrowRadius(Box{}, 1920, 1080) == 0);
}

TEST_CASE("dungeon minimap span: 552 of the 1300 the floor picture is across, over the room's zoom") {
    CHECK(WindowMetres(256, 1.0f) == doctest::Approx(256.0f * 552.0f / 1300.0f));
    CHECK(WindowMetres(256, 2.0f) == doctest::Approx(256.0f * 552.0f / 1300.0f / 2.0f));
    CHECK(WindowMetres(256, 0.0f) == doctest::Approx(WindowMetres(256, 1.0f)));
    CHECK(WindowMetres(0, 1.0f) == 0);
    View v{Box{100, 200, 140, 140}, 10, 20, 70};
    const auto mid = ToScreen(v, 10, 20);
    CHECK(mid[0] == doctest::Approx(170));
    CHECK(mid[1] == doctest::Approx(270));
    const auto right_low = ToScreen(v, 45, 55);   // half the span right and down: the window's corner
    CHECK(right_low[0] == doctest::Approx(240));
    CHECK(right_low[1] == doctest::Approx(340));
    v.metres = 0;
    CHECK(ToScreen(v, 99, 99)[0] == doctest::Approx(170));
}

TEST_CASE("a floor picture's place in the world: its width is the capture's height, square pixels") {
    const Placement dodongo{31, -30, 256};   // coop_maps.txt's DodongoCavern capture
    const auto mid = ToPicture(dodongo, 2000, 1440, 31, -30);
    CHECK(mid[0] == doctest::Approx(1000));
    CHECK(mid[1] == doctest::Approx(720));
    const auto edge = ToPicture(dodongo, 2000, 1440, 31 + 128, -30 + 256 * 0.72f * 0.5f);
    CHECK(edge[0] == doctest::Approx(2000));
    CHECK(edge[1] == doctest::Approx(1440));
    // measured on the game's DodongoCavern_1F_Main (scratch/reg-DodongoCavern-1F-w1.png): the middle room's spine (x 0)
    // at 378 of 1000, its two side doors (x -23.4 and 23.5) on its walls at about 287 and 470
    CHECK(ToPicture(dodongo, 1000, 720, 0, -23.5)[0] == doctest::Approx(378.9).epsilon(0.002));
    CHECK(ToPicture(dodongo, 1000, 720, -23.385f, -23.0f)[0] == doctest::Approx(287.6).epsilon(0.003));
    CHECK(ToPicture(dodongo, 1000, 720, 23.514f, -23.0f)[0] == doctest::Approx(470.7).epsilon(0.003));
    // the same pixel size across and down
    const auto a = ToPicture(dodongo, 1000, 720, 0, 0), b = ToPicture(dodongo, 1000, 720, 10, 10);
    CHECK(b[0] - a[0] == doctest::Approx(b[1] - a[1]));
    CHECK(ToPicture(Placement{0, 0, 0}, 10, 10, 0, 0)[0] < 0);
}

TEST_CASE("dungeon minimap floor: rc2hud-8's floor rule on the feet") {
    const Table t = ParseTable(kTable);
    const Dungeon& d = t.at("DodongoCavern");
    CHECK(FloorOf(d, 101.0f) == 0);
    CHECK(FloorOf(d, 115.0f) == 1);
    CHECK(FloorOf(d, 50.0f) == 0);   // below the lowest: the lowest
    CHECK_FALSE(FloorOf(d, NAN));
    CHECK(FloorOf(d, 108.0165f) == CoopLocalDungeonHud::FloorOf(d.floors, 108.0165f));
    CHECK_FALSE(FloorOf(Dungeon{}, 100.0f));
}

TEST_CASE("dungeon minimap centre: her room's centre and zoom, else her place") {
    const Table t = ParseTable(kTable);
    const Dungeon& d = t.at("DodongoCavern");
    // room 1 known: its centre, zoom 1
    Pick p = CentreOf(d, Centre::room, 1, 5.0f, -10.0f);
    CHECK(p.by_room);
    CHECK(p.x == doctest::Approx(0.0f));
    CHECK(p.z == doctest::Approx(-23.5f));
    CHECK(p.zoom == doctest::Approx(1.0f));
    CHECK_FALSE(p.hidden);
    // a zoomed room
    p = CentreOf(d, Centre::room, 22, 0, 0);
    CHECK(p.zoom == doctest::Approx(1.6f));
    // room not known, or not in the table: her place, zoom 1
    p = CentreOf(d, Centre::room, std::nullopt, 5.0f, -10.0f);
    CHECK_FALSE(p.by_room);
    CHECK(p.x == doctest::Approx(5.0f));
    CHECK(p.z == doctest::Approx(-10.0f));
    p = CentreOf(d, Centre::room, 7, 5.0f, -10.0f);
    CHECK_FALSE(p.by_room);
    // a room with no minimap: hidden in both modes
    CHECK(CentreOf(d, Centre::room, 21, 0, 0).hidden);
    CHECK(CentreOf(d, Centre::player, 21, 0, 0).hidden);
    // centred on her: her place even in a known room
    p = CentreOf(d, Centre::player, 1, 5.0f, -10.0f);
    CHECK_FALSE(p.by_room);
    CHECK(p.x == doctest::Approx(5.0f));
    CHECK(p.zoom == doctest::Approx(1.0f));
}

TEST_CASE("dungeon minimap room: the placements' guess on her floor, else the nearest room on her floor") {
    const Table t = ParseTable(kTable);
    const Dungeon& d = t.at("DodongoCavern");
    CHECK(RoomFor(d, 1, 1, 0, 0) == 1);           // room 1 is on 1F and 2F
    CHECK(RoomFor(d, 0, 0, 0, 20) == 0);
    CHECK(RoomFor(d, 0, 1, 0, -20) == 1);         // room 0 is 1F only: on 2F, the nearest 2F room
    CHECK(RoomFor(d, std::nullopt, 0, 1, 27) == 0);
    CHECK(RoomFor(d, std::nullopt, 0, 23, -77) == 21);
    CHECK_FALSE(RoomFor(d, std::nullopt, 0, 500, 500));   // nothing within kRoomFar
    CHECK(RoomFor(d, 22, 0, 0, 0) == 22);         // a room that lists no floors: kept
    CHECK(RoomFor(d, 99, std::nullopt, 0, 0) == std::nullopt);   // no floor known, no such room: none
    CHECK(RoomFor(d, 1, std::nullopt, 0, 0) == 1);
}

TEST_CASE("dungeon minimap marks: colours, the other floor paler, held at the window's edge") {
    const View v{Box{0, 0, 100, 100}, 0, 0, 50};
    const std::array<float, 4> facing_east{0.0f, 0.7071068f, 0.0f, 0.7071068f};   // +Z turned 90 degrees about Y: +X
    // Saria inside the window, her own floor: green, full, a cone with a yaw
    auto m = MarkIn(v, 5, 10, 0, facing_east, 0.0, 1, false);
    CHECK(m.player == 1);
    CHECK(m.fill == CoopLocalMapMarks::kSariaFill);
    CHECK(m.cone == CoopLocalMapMarks::kSariaCone);
    CHECK_FALSE(m.arrow.clamped);
    CHECK(m.arrow.x == doctest::Approx(70));
    CHECK(m.arrow.y == doctest::Approx(50));
    REQUIRE(m.arrow.angle);
    CHECK(std::cos(*m.arrow.angle) == doctest::Approx(1.0f).epsilon(0.01));   // pointing right (east)
    CHECK(m.view);
    // Link on another floor: red, 0.55 of its alpha
    m = MarkIn(v, 5, 0, 0, std::nullopt, std::nullopt, 0, true);
    CHECK((m.fill & 0x00FFFFFFu) == (CoopLocalMapMarks::kLinkFill & 0x00FFFFFFu));
    CHECK((m.fill >> 24) == 140u);   // 255 * 0.55
    CHECK_FALSE(m.view);
    // far outside: held inside the window by its radius, paler, no cone
    m = MarkIn(v, 5, 500, -500, std::nullopt, 1.0, 1, false);
    CHECK(m.arrow.clamped);
    CHECK(m.arrow.x == doctest::Approx(95));
    CHECK(m.arrow.y == doctest::Approx(5));
    CHECK((m.fill >> 24) == 191u);   // 255 * 0.75
    CHECK_FALSE(m.view);
    CHECK(Faded(0xFF000000u, 0.0f) == 0u);
    CHECK(Faded(0x80112233u, 1.0f) == 0x80112233u);
    // the shapes: the other player first, the half's own on top (rc2ui-hud2-b's order)
    const auto shapes = CoopLocalMapMarks::Shapes(1, {MarkIn(v, 5, 10, 0, std::nullopt, std::nullopt, 1, false),
                                                      MarkIn(v, 5, -10, 0, std::nullopt, std::nullopt, 0, false)}, false);
    REQUIRE(shapes.size() == 4);
    CHECK(shapes[1].rgba == CoopLocalMapMarks::kLinkFill);
    CHECK(shapes[3].rgba == CoopLocalMapMarks::kSariaFill);
}

TEST_CASE("dungeon minimap rectangles: the picture clipped to the window, rows merged by colour") {
    // a 100 x 72 picture placed over 100 m (1 px a metre): left half opaque beige, right half see-through
    std::vector<std::uint8_t> pic = Picture(100, 72, {230, 200, 140, 255});
    for (int y = 0; y < 72; y++)
        for (int x = 50; x < 100; x++) pic[(static_cast<std::size_t>(y) * 100 + x) * 4 + 3] = 0;
    const Placement place{0, 0, 100};
    // the window shows 40 m around (0, 0): 20 m of beige on the left, nothing on the right
    const View v{Box{10, 10, 40, 40}, 0, 0, 40};
    const auto runs = Runs(pic.data(), 100, 72, place, v);
    REQUIRE(runs.size() == 40);   // one run a row, 40 rows (one cell a pixel)
    for (const Run& r : runs) {
        CHECK(r.x0 == doctest::Approx(10));
        CHECK(r.x1 == doctest::Approx(30));   // up to the picture's middle (x 0)
        CHECK(r.y1 - r.y0 == doctest::Approx(1));
        CHECK(r.y0 >= 10);
        CHECK(r.y1 <= 50.001f);
        CHECK(r.rgba == (230u | (200u << 8) | (140u << 16) | (255u << 24)));
    }
    // a colour change past the tolerance splits a row; a small one does not
    std::vector<std::uint8_t> two = Picture(100, 72, {100, 100, 100, 255});
    for (int y = 0; y < 72; y++)
        for (int x = 50; x < 100; x++) two[(static_cast<std::size_t>(y) * 100 + x) * 4] = 200;
    CHECK(Runs(two.data(), 100, 72, place, v).size() == 80);
    for (int y = 0; y < 72; y++)
        for (int x = 50; x < 100; x++) two[(static_cast<std::size_t>(y) * 100 + x) * 4] = 105;
    CHECK(Runs(two.data(), 100, 72, place, v).size() == 40);
    // nothing outside the picture, nothing for no picture or no window
    const View away{Box{0, 0, 40, 40}, 500, 500, 40};
    CHECK(Runs(pic.data(), 100, 72, place, away).empty());
    CHECK(Runs(nullptr, 100, 72, place, v).empty());
    CHECK(Runs(pic.data(), 100, 72, place, View{}).empty());
    CHECK(Runs(pic.data(), 100, 72, Placement{}, v).empty());
    // a big window: no more than max_cells rows and cells a row
    const View big{Box{0, 0, 600, 600}, -25, 0, 40};
    const auto many = Runs(pic.data(), 100, 72, place, big, 50);
    CHECK(many.size() == 50);
    CHECK(many.front().y1 - many.front().y0 == doctest::Approx(12));
    // a see-through edge (alpha under kEmptyAlpha) is no part of the map
    std::vector<std::uint8_t> faint = Picture(100, 72, {255, 255, 255, 40});
    CHECK(Runs(faint.data(), 100, 72, place, v).empty());
}

TEST_CASE("dungeon minimap: the map flag's name hashes as the game's own (game_items.cpp)") {
    CHECK(MapHash("InsideTheDekuTree") == 0x89787395u);
    CHECK(MapHash("WaterTemple") == 0x4a4402abu);
    CHECK(HasMapNow().load() == -1);
    CHECK(std::string(NameOf(Why::hidden_room)).find("IsInvisibleMiniMap") != std::string::npos);
    CHECK(std::string(NameOf(Why::drawn)) == "drawn");
}
