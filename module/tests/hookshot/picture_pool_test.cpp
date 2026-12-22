// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2r1-minimap-pool, ledger B105): the draw budget's map reserve and the split HUD's picture pool
// (hookshot/src/coop_draw_budget.h, coop_picture_pool.h), and the minimap icons' table letting go of an id
// (lichii/hook/coop_local_map_icons.h Made::DropId). Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "coop_draw_budget.h"
#include "coop_local_map_icons.h"
#include "coop_picture_pool.h"

namespace {

using CoopDrawBudget::Budget;
using CoopDrawBudget::Kind;
using CoopPicturePool::Events;
using CoopPicturePool::Pool;
using CoopPicturePool::Switches;

// A Hookshot table that hands out ids as vk_coop.cpp does with forget_image: the first id let go, else a new one.
struct FakeDraw {
    void* user = nullptr;
    int (*image)(void*, int, int, const unsigned char*) = nullptr;
};
std::vector<bool> g_alive;   // (g_alive[id - 1])
std::vector<int> g_forgot;
int g_made = 0;
int FakeImage(void*, int, int, const unsigned char*) {
    g_made++;
    for (std::size_t i = 0; i < g_alive.size(); i++)
        if (!g_alive[i]) {
            g_alive[i] = true;
            return static_cast<int>(i) + 1;
        }
    g_alive.push_back(true);
    return static_cast<int>(g_alive.size());
}
void FakeForget(int id) {
    REQUIRE(id >= 1);
    REQUIRE(static_cast<std::size_t>(id) <= g_alive.size());
    CHECK(g_alive[static_cast<std::size_t>(id - 1)]);   // (never one let go twice)
    g_alive[static_cast<std::size_t>(id - 1)] = false;
    g_forgot.push_back(id);
}
void Reset() {
    g_alive.clear(), g_forgot.clear();
    g_made = 0;
}

struct Img {
    int width = 4, height = 4;
    std::vector<unsigned char> rgba = std::vector<unsigned char>(64, 255);
};

// The HUD draw's PictureOf, with the fake table: `loads` counts the files read.
struct Hud {
    Pool pool;
    Budget& budget;
    FakeDraw d;
    CoopPicturePool::ForgetFn forget = nullptr;
    Switches sw;
    int loads = 0;
    std::vector<std::string> missing;   // (files that would not load)
    std::vector<Events::Gone> gone;

    explicit Hud(Budget& b) : budget(b) { d.image = FakeImage; }
    int Get(const std::string& key, Kind kind = Kind::needed) {
        Events ev;
        const auto e = CoopPicturePool::Get(
            pool, budget, key, kind,
            [&]() -> std::optional<Img> {
                loads++;
                for (const auto& m : missing)
                    if (m == key) return std::nullopt;
                return Img{};
            },
            [this](int w, int h, const unsigned char* px, Kind k) { return CoopDrawBudget::Make(d, w, h, px, k, budget); }, forget, sw, ev);
        gone.insert(gone.end(), ev.let_go.begin(), ev.let_go.end());
        return e.id;
    }
};

}  // namespace

TEST_CASE("picture pool: switches, defaults and limits") {
    const Switches def = CoopPicturePool::SwitchesFrom(nullptr, nullptr, nullptr, nullptr);
    CHECK(def.forget);
    CHECK(def.map_reserve == CoopPicturePool::kDefaultMapReserve);
    CHECK(def.idle_frames == CoopPicturePool::kDefaultIdleFrames);
    CHECK(def.probe_lines == CoopPicturePool::kDefaultProbeLines);
    const Switches off = CoopPicturePool::SwitchesFrom("0", "0", "5", "0");
    CHECK_FALSE(off.forget);
    CHECK(off.map_reserve == 0);
    CHECK(off.idle_frames == 5);
    CHECK(off.probe_lines == 0);
    const Switches odd = CoopPicturePool::SwitchesFrom("1", "99", "1", "x");
    CHECK(odd.forget);
    CHECK(odd.map_reserve == CoopPicturePool::kMaxMapReserve);
    CHECK(odd.idle_frames == 2);
    CHECK(odd.probe_lines == CoopPicturePool::kDefaultProbeLines);   // (not a number: the default)
    CHECK(CoopPicturePool::SwitchesFrom(nullptr, "-3", "99999", nullptr).map_reserve == 0);
    CHECK(CoopPicturePool::SwitchesFrom(nullptr, nullptr, "99999", nullptr).idle_frames == 3600);
}

TEST_CASE("draw budget: no map reserve is exactly the old budget") {
    Budget a(13, 7), b(13, 7);
    b.SetMapReserve(0);
    for (int i = 0; i < 20; i++) {
        const bool optional = i % 3 == 0;
        CHECK(a.Take(optional) == b.Take(optional ? Kind::optional : Kind::needed));
    }
    CHECK(a.Used() == b.Used());
    CHECK(a.Refused() == b.Refused());
    // (a map picture with no reserve is an optional one, as her minimap was before)
    Budget c(10, 4);
    for (int i = 0; i < 6; i++) CHECK(c.Take(false));
    CHECK_FALSE(c.Take(Kind::map));
    CHECK_FALSE(c.Take(true));
    CHECK(c.Take(false));
}

TEST_CASE("draw budget: the map reserve keeps places for her minimap pictures") {
    Budget b(60, 7);
    b.SetMapReserve(6);
    CHECK(b.MapHold() == 6);
    CHECK(b.Limit(Kind::needed) == 54);
    CHECK(b.Limit(Kind::optional) == 47);
    CHECK(b.Limit(Kind::map) == 60);
    int needed = 0;
    while (b.Take(false)) needed++;
    CHECK(needed == 54);   // (the other pictures stop 6 short of the cap)
    CHECK_FALSE(b.Take(true));
    for (int i = 0; i < 6; i++) CHECK(b.Take(Kind::map));   // (her minimaps of six areas still fit)
    CHECK(b.Maps() == 6);
    CHECK(b.MapHold() == 0);
    CHECK(b.Used() == 60);
    CHECK_FALSE(b.Take(Kind::map));
    b.Give(Kind::map);   // (one let go: the place is a map place again)
    CHECK(b.Maps() == 5);
    CHECK(b.MapHold() == 1);
    CHECK_FALSE(b.Take(false));
    CHECK(b.Room(Kind::map));
    CHECK(b.Take(Kind::map));
}

TEST_CASE("draw budget: a map picture past the reserve is an optional one") {
    Budget b(20, 4);
    b.SetMapReserve(2);
    CHECK(b.Take(Kind::map));
    CHECK(b.Take(Kind::map));
    CHECK(b.MapHold() == 0);
    for (int i = 0; i < 14; i++) CHECK(b.Take(Kind::map));   // (up to cap - reserve = 16)
    CHECK_FALSE(b.Take(Kind::map));
    CHECK(b.Take(false));   // (the 4 kept for needed ones)
}

TEST_CASE("B105 replay: RC2.1 had no room for her adult minimap, the reserve and the pool give it one") {
    // rc2.1r1b: 30 of 60 after her kid minimap (log 4967), then the round's HUD pictures (each drawn once, then not
    // again) filled the rest; Mini_KokiriForest_Adult_00.png: "no room left for pictures: 60 of 60" (68673/68675).
    const auto run = [](int reserve, bool forget) {
        Reset();
        Budget b(60, 7);
        Hud hud(b);
        hud.sw.map_reserve = reserve;
        hud.forget = forget ? FakeForget : nullptr;
        for (int i = 0; i < 20; i++) CHECK(CoopDrawBudget::Make(hud.d, 4, 4, Img{}.rgba.data(), false, b) != 0);   // (selector, hearts)
        b.SetMapReserve(reserve);   // (the first split HUD frame, Tick)
        hud.pool.Frame();
        CHECK(hud.Get("coop_hud/maps/Mini_KokiriForest_Child_00.png", Kind::map) != 0);
        for (int i = 0; i < 45; i++) {   // (the kid matrix: item icons, fairy, place card, keys ...)
            hud.pool.Frame();
            hud.Get("coop_hud/icons/Item_" + std::to_string(i) + ".png", i % 2 ? Kind::optional : Kind::needed);
        }
        for (int f = 0; f < 200; f++) hud.pool.Frame();   // (the age switch: none of those drawn for a while)
        // (asked each frame, as DrawMinimap does; `asks`: the frames until it had a picture)
        int adult = 0, asks = 0;
        while (adult == 0 && asks < 400) {
            hud.pool.Frame();
            adult = hud.Get("coop_hud/maps/Mini_KokiriForest_Adult_00.png", Kind::map);
            asks++;
        }
        return std::tuple<int, int, int>{adult, asks, b.Used()};
    };
    // RC2.1 (no reserve, nothing let go): her adult minimap never has a picture
    CHECK(std::get<0>(run(0, false)) == 0);
    // the reserve alone (RC2.1's renderer): it has one at once
    {
        const auto [id, asks, used] = run(6, false);
        CHECK(id != 0);
        CHECK(asks == 1);
        CHECK(used <= 60);
    }
    // the defaults with the renderer patch (reserve + letting go): at once, nothing needs to go for it
    {
        const auto [id, asks, used] = run(6, true);
        CHECK(id != 0);
        CHECK(asks == 1);
        CHECK(used <= 60);
    }
    // letting go alone (no reserve): within a few retries (two let go a frame, one try per kRetryFrames), never past the cap
    {
        const auto [id, asks, used] = run(0, true);
        CHECK(id != 0);
        CHECK(asks <= 4 * CoopPicturePool::kRetryFrames + 1);
        CHECK(used <= 60);
        CHECK(g_forgot.size() >= 7);   // (60 used, a map past no reserve is optional: 53)
    }
}

TEST_CASE("picture pool: only pictures idle long enough are let go, least recently drawn first, two a frame") {
    Reset();
    Budget b(5, 0);
    Hud hud(b);
    hud.forget = FakeForget;
    hud.sw.idle_frames = 10;
    const int a = hud.Get("a.png"), c = hud.Get("c.png");
    hud.pool.Frame();
    const int e = hud.Get("e.png");
    hud.Get("f.png"), hud.Get("g.png");
    CHECK(b.Used() == 5);
    // (all drawn just now: nothing may go)
    hud.pool.Frame();
    CHECK(hud.Get("h.png") == 0);
    CHECK(g_forgot.empty());
    for (int i = 0; i < CoopPicturePool::kRetryFrames + 10; i++) {   // (e, f, g drawn every frame; a, c not)
        hud.pool.Frame();
        hud.Get("e.png"), hud.Get("f.png"), hud.Get("g.png");
    }
    const int h = hud.Get("h.png");
    CHECK(h != 0);
    REQUIRE(g_forgot.size() == 1);
    CHECK(g_forgot[0] == a);   // (a and c drawn last at the same frame: the first by name)
    CHECK(hud.gone.size() == 1);
    CHECK(hud.gone[0].idle >= 10);
    CHECK(hud.pool.Find(hud.gone[0].key) == nullptr);
    const int i2 = hud.Get("i.png");   // (c, still this frame: the second of two)
    CHECK(i2 != 0);
    REQUIRE(g_forgot.size() == 2);
    CHECK(g_forgot[1] == c);
    CHECK(hud.Get("j.png") == 0);   // (two let go this frame already; e/f/g/h/i drawn now)
    CHECK(g_forgot.size() == 2);
    CHECK(b.Used() == 5);
    (void)e;
}

TEST_CASE("picture pool: a picture refused for room is asked again later, a missing file never") {
    Reset();
    Budget b(2, 0);
    Hud hud(b);
    hud.missing = {"gone.png"};
    CHECK(hud.Get("gone.png") == 0);
    CHECK(hud.Get("gone.png") == 0);
    for (int i = 0; i < 100; i++) hud.pool.Frame();
    CHECK(hud.Get("gone.png") == 0);
    CHECK(hud.loads == 1);   // (read once only)
    CHECK(hud.Get("a.png") != 0);
    CHECK(hud.Get("b.png") != 0);
    const int loads = hud.loads;
    CHECK(hud.Get("c.png") == 0);   // (no room, nothing may go: no forget_image)
    CHECK(hud.loads == loads + 1);
    hud.pool.Frame();
    CHECK(hud.Get("c.png") == 0);   // (not read again: no room, and inside the retry wait)
    CHECK(hud.loads == loads + 1);
    // (room again, e.g. a place given back: asked again once the wait is over)
    b.Give();
    CHECK(hud.Get("c.png") == 0);
    for (int i = 0; i < CoopPicturePool::kRetryFrames; i++) hud.pool.Frame();
    CHECK(hud.Get("c.png") != 0);
    CHECK(hud.loads == loads + 2);
    // (one held: the same id, no new read)
    CHECK(hud.Get("c.png") == hud.Get("c.png"));
    CHECK(hud.loads == loads + 2);
}

TEST_CASE("picture pool: switched off or no forget_image, nothing is ever let go") {
    for (const bool switched_off : {true, false}) {
        Reset();
        Budget b(3, 0);
        Hud hud(b);
        hud.forget = switched_off ? FakeForget : nullptr;
        hud.sw.forget = !switched_off;
        hud.sw.idle_frames = 2;
        hud.Get("a.png"), hud.Get("b.png"), hud.Get("c.png");
        for (int i = 0; i < 500; i++) hud.pool.Frame();
        CHECK(hud.Get("d.png") == 0);
        CHECK(g_forgot.empty());
        CHECK(hud.pool.Held() == 3);
    }
}

TEST_CASE("picture pool: TouchId keeps her minimap with icons from being let go while drawn") {
    Reset();
    Budget b(2, 0);
    Hud hud(b);
    hud.forget = FakeForget;
    hud.sw.idle_frames = 3;
    Events ev;
    const auto make = [&hud](int w, int h, const unsigned char* px, Kind k) { return CoopDrawBudget::Make(hud.d, w, h, px, k, hud.budget); };
    const auto pic = CoopPicturePool::MakeIn(hud.pool, b, "icons|maps/Mini_A.png|6", Kind::map, 4, 4, Img{}.rgba.data(), make, FakeForget,
                                             hud.sw, ev);
    REQUIRE(pic.id != 0);
    CHECK(ev.made);
    hud.Get("x.png");
    for (int i = 0; i < 10; i++) {
        hud.pool.Frame();
        hud.pool.TouchId(pic.id);   // (drawn each frame through the icons' table)
    }
    CHECK(hud.Get("y.png") != 0);   // (x.png went, not her minimap)
    REQUIRE(g_forgot.size() == 1);
    CHECK(g_forgot[0] != pic.id);
    CHECK(hud.pool.Find("icons|maps/Mini_A.png|6") != nullptr);
}

TEST_CASE("picture pool: the probe's groups and names") {
    using CoopPicturePool::GroupOf;
    CHECK(GroupOf("/x/coop_hud/maps/Mini_KokiriForest_Adult_00.png", Kind::map) == "maps");
    CHECK(GroupOf("icons|/x/coop_hud/maps/Mini_HyruleField_Adult_00.png|39f", Kind::map) == "maps");
    CHECK(GroupOf("/x/coop_hud/icons/Item_Bomb.png", Kind::needed) == "item icons");
    CHECK(GroupOf("/x/coop_hud/fairy-rays-00.png", Kind::optional) == "fairy");
    CHECK(GroupOf("/x/coop_hud/place-line-0-bar.png", Kind::needed) == "place");
    CHECK(GroupOf("/x/coop_hud/rupee.png", Kind::needed) == "rupee");
    CHECK(CoopPicturePool::FileName("icons|/x/maps/Mini_A.png|6") == "Mini_A.png");
    CHECK(CoopPicturePool::FileName("/x/coop_hud/key-a.png") == "key-a.png");
    Reset();
    Budget b(10, 0);
    Hud hud(b);
    hud.Get("/h/fairy-a.png"), hud.Get("/h/fairy-b.png"), hud.Get("/h/icons/Item_Bomb.png"), hud.Get("/h/maps/Mini_A.png", Kind::map);
    CHECK(hud.pool.Held() == 4);
    CHECK(hud.pool.HeldText() == "fairy 2, item icons 1, maps 1 (Mini_A.png)");
}

TEST_CASE("map icons table: a picture let go is made again when next wanted") {
    CoopLocalMapIcons::Made made;
    made.Note("A", 1, 5);
    made.Note("A", 2, 7);
    made.Note("A", 3, 0);   // (no room: mask 3 shows the last one, 7)
    made.Note("B", 1, 9);
    CHECK(made.Last("A") == 7);
    CHECK(made.For("A", 3).id == 7);
    made.DropId(7);
    CHECK(made.Last("A") == 5);
    CHECK(made.For("A", 2).what == CoopLocalMapIcons::Made::Do::make);
    CHECK(made.For("A", 3).what == CoopLocalMapIcons::Made::Do::make);
    CHECK(made.For("A", 1).what == CoopLocalMapIcons::Made::Do::use);
    made.DropId(5);
    CHECK(made.Last("A") == 0);
    CHECK(made.Count("A") == 0);   // (an area with none left starts afresh)
    CHECK(made.For("B", 1).id == 9);
    made.DropId(0);
    CHECK(made.For("B", 1).id == 9);
}

TEST_CASE("picture pool: her minimap with icons let go and its id handed out again stays right") {
    // (Hookshot hands the freed id to the next picture: the icons' table must forget it before that, through OnDrop)
    Reset();
    Budget b(2, 0);
    Hud hud(b);
    hud.forget = FakeForget;
    hud.sw.idle_frames = 3;
    CoopLocalMapIcons::Made made;
    hud.pool.OnDrop([&made](const std::string& key, int id) {
        if (key.rfind("icons|", 0) == 0) made.DropId(id);
    });
    const auto make = [&hud](int w, int h, const unsigned char* px, Kind k) { return CoopDrawBudget::Make(hud.d, w, h, px, k, hud.budget); };
    const auto icons = [&](const std::string& file, std::uint64_t mask) {
        Events ev;
        const auto step = made.For(file, mask);
        if (step.what != CoopLocalMapIcons::Made::Do::make) {
            hud.pool.TouchId(step.id);
            return step.id;
        }
        const int id = CoopPicturePool::MakeIn(hud.pool, b, "icons|" + file + "|" + std::to_string(mask), Kind::map, 4, 4,
                                               Img{}.rgba.data(), make, FakeForget, hud.sw, ev)
                           .id;
        made.Note(file, mask, id);
        return id;
    };
    const int a = icons("Mini_A.png", 1);   // (area A, drawn once, then left)
    hud.Get("x.png");
    for (int i = 0; i < 10; i++) {
        hud.pool.Frame();
        hud.Get("x.png");
    }
    const int bpic = icons("Mini_B.png", 1);   // (area B: A's picture let go, its id handed out again for B's)
    CHECK(bpic == a);   // (the fake hands the freed id out again, as vk_coop.cpp does)
    CHECK(made.Last("Mini_A.png") == 0);   // (A's table no longer names that id)
    CHECK(made.Last("Mini_B.png") == bpic);
    for (int i = 0; i < 5; i++) {
        hud.pool.Frame();
        CHECK(icons("Mini_B.png", 1) == bpic);   // (B keeps its picture, drawn each frame)
        hud.Get("x.png");
    }
    CHECK(g_forgot.size() == 1);
    CHECK(hud.pool.Held() == 2);
    CHECK(b.Used() == 2);
}
