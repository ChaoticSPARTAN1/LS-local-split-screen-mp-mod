// Tests for the warp effects where a puppet appears or goes
// (lichii/hook/coop_warp_fx.cpp, PLAN-teleport-fx.md).
#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <vector>

#include "coop_warp_fx.h"

using CoopWarpFx::Fx;
using CoopWarpFx::Kind;
using CoopWarpFx::Look;
using CoopWarpFx::Seen;
using CoopWarpFx::Vec3;
using CoopWarpFx::Watcher;

namespace {

const std::optional<std::string> kScene = std::string("KokiriForest_Child");

Seen One(std::uint8_t n, Vec3 at, bool visible, bool live, bool held = false) {
    Seen s;
    s.number = n;
    s.position = at;
    s.visible = visible;
    s.live = live;
    s.held = held;
    return s;
}

// A watcher that has seen player 2 drawn at `at` for a while (past the scene settle).
Watcher Settled(Vec3 at, std::uint64_t& now) {
    Watcher w;
    now = 1000;
    for (int i = 0; i < 3; ++i) {
        w.Step(now, kScene, false, {One(2, at, true, true)}, std::nullopt);
        now += Watcher::kSceneSettleMs;
    }
    CHECK(w.Live().empty());
    return w;
}

std::vector<Kind> Kinds(const Watcher& w) {
    std::vector<Kind> out;
    for (const Fx& f : w.Live()) {
        out.push_back(f.kind);
    }
    return out;
}

}  // namespace

TEST_CASE("warp fx: looks parse as Actor:Key[:ms] and only name our carriers") {
    auto a = CoopWarpFx::ParseLook("CoopWarpFx_Point:Farore_WarpMarker_Arrive");
    REQUIRE(a);
    CHECK(a->actor == "CoopWarpFx_Point");
    CHECK(a->key == "Farore_WarpMarker_Arrive");
    CHECK(a->life_ms == 2500);
    CHECK_FALSE(a->real);
    auto b = CoopWarpFx::ParseLook("CoopWarpFx_Flash:Flash_01:900");
    REQUIRE(b);
    CHECK(b->life_ms == 900);
    auto r = CoopWarpFx::ParseLook("FaroreWindWarpPoint:Farore_WarpMarker_Arrive");
    REQUIRE(r);
    CHECK(r->real);
    CHECK_FALSE(CoopWarpFx::ParseLook("Item_DekuNut:Flash_00"));  // the game's nut would stun
    CHECK_FALSE(CoopWarpFx::ParseLook("CoopWarpFx_Point"));
    CHECK_FALSE(CoopWarpFx::ParseLook("CoopWarpFx_Point:"));
    CHECK_FALSE(CoopWarpFx::ParseLook("CoopWarpFx_Point:Set:abc"));
    CHECK_FALSE(CoopWarpFx::ParseLook("CoopWarpFx_Point:Set:50"));
}

TEST_CASE("warp fx: a puppet drawn for the first time arrives with an effect") {
    Watcher w;
    CoopWarpFx::Settings settings = CoopWarpFx::DefaultSettings();
    settings.lead = false;   // (the effect asked when drawn: the lead, below, asks it before)
    w.Configure(settings);
    std::uint64_t now = 1000;
    const Vec3 at{3, 0, 4};
    w.Step(now, kScene, false, {One(2, at, true, false)}, std::nullopt);
    CHECK(w.Live().empty());  // not drawn yet
    now += 500;
    w.Step(now, kScene, false, {One(2, at, true, false)}, std::nullopt);
    now += 30;
    w.Step(now, kScene, false, {One(2, at, true, true)}, std::nullopt);
    REQUIRE(w.Live().size() == 1);
    const Fx& f = w.Live()[0];
    CHECK(f.kind == Kind::arrive);
    CHECK(f.look.actor == "CoopWarpFx_Point");
    CHECK(f.look.key == "Farore_WarpMarker_Arrive");
    CHECK(f.position == at);
    CHECK((f.key & Watcher::kKeyBit) != 0);
    CHECK(f.until_ms == now + 2500);
    CHECK(w.Changes().size() == 1);
    // It goes when its life is over.
    w.Step(now + 2500, kScene, false, {One(2, at, true, true)}, std::nullopt);
    CHECK(w.Live().empty());
}

TEST_CASE("warp fx: leaving our place shows a departure where they were last drawn") {
    std::uint64_t now = 0;
    Watcher w = Settled({1, 0, 1}, now);
    w.Step(now, kScene, false, {One(2, {1.5f, 0, 1}, true, true)}, std::nullopt);
    now += 30;
    w.Step(now, kScene, false, {One(2, {300, 0, 300}, false, true)}, std::nullopt);
    REQUIRE(w.Live().size() == 1);
    CHECK(w.Live()[0].kind == Kind::depart);
    CHECK(w.Live()[0].position == Vec3{1.5f, 0, 1});
    CHECK(w.Live()[0].look.key == "Farore_WarpMarker_Set");
    Vec3 at{};
    CHECK(w.HoldShown(2, now + 100, &at));
    CHECK(at == Vec3{1.5f, 0, 1});
    CHECK_FALSE(w.HoldShown(2, now + 550));   // (its effect never started: the lead's wait is over)
}

TEST_CASE("warp fx: our own cutscene hides with no effect and brings them back with one") {
    std::uint64_t now = 0;
    Watcher w = Settled({1, 0, 1}, now);
    w.Step(now, kScene, true, {One(2, {1, 0, 1}, false, true)}, std::nullopt);
    now += 30;
    w.Step(now, kScene, true, {One(2, {1, 0, 1}, false, false)}, std::nullopt);
    CHECK(w.Live().empty());
    now += 5000;
    // Back: asked at once (the puppet is parked and shows next frame).
    w.Step(now, kScene, false, {One(2, {2, 0, 2}, true, false)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
    CHECK(w.Live()[0].position == Vec3{2, 0, 2});
    CHECK(w.HoldHidden(2, now + 100));
    CHECK_FALSE(w.HoldHidden(2, now + 550));
    // Drawn: no second arrival.
    now += 30;
    w.Step(now, kScene, false, {One(2, {2, 0, 2}, true, true)}, std::nullopt);
    CHECK(w.Live().size() == 1);
}

TEST_CASE("warp fx: a puppet made again where it stands gets one pop") {
    std::uint64_t now = 0;
    Watcher w = Settled({1, 0, 1}, now);
    w.Step(now, kScene, false, {One(2, {1, 0, 1}, true, false)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::pop});
    CHECK(w.Live()[0].position == Vec3{1, 0, 1});
    CHECK(w.Live()[0].until_ms == now + 1500);
    now += 200;
    w.Step(now, kScene, false, {One(2, {1, 0, 1}, true, true)}, std::nullopt);
    CHECK(w.Live().size() == 1);  // the new one is drawn: no arrival on top
}

TEST_CASE("warp fx: a warp while drawn shows both ends, a run or a stall does not") {
    std::uint64_t now = 0;
    Watcher w = Settled({0, 0, 0}, now);
    w.Step(now, kScene, false, {One(2, {2, 0, 0}, true, true)}, std::nullopt);
    CHECK(w.Live().empty());
    w.Step(now + 30, kScene, false, {One(2, {6, 0, 0}, true, true)}, std::nullopt);  // a stall's catch-up
    CHECK(w.Live().empty());
    w.Step(now + 60, kScene, false, {One(2, {40, 0, 0}, true, true)}, std::nullopt);
    REQUIRE(Kinds(w) == (std::vector<Kind>{Kind::depart, Kind::arrive}));
    CHECK(w.Live()[0].position == Vec3{6, 0, 0});
    CHECK(w.Live()[1].position == Vec3{40, 0, 0});
}

TEST_CASE("warp fx: in their cutscene a jump of a few metres is a teleport (a void-out)") {
    std::uint64_t now = 0;
    Watcher w = Settled({0, 0, 0}, now);
    w.Step(now, kScene, false, {One(2, {1, 0, 0}, true, true, true)}, std::nullopt);
    CHECK(w.Live().empty());  // an event's start mark
    w.Step(now + 30, kScene, false, {One(2, {7, 0, 0}, true, true, true)}, std::nullopt);
    CHECK(Kinds(w) == (std::vector<Kind>{Kind::depart, Kind::arrive}));
}

TEST_CASE("warp fx: our own scene change shows no departure and drops the old carriers") {
    std::uint64_t now = 0;
    Watcher w = Settled({1, 0, 1}, now);
    w.Step(now, kScene, false, {One(2, {1, 0, 1}, true, false)}, std::nullopt);  // a pop
    REQUIRE(w.Live().size() == 1);
    now += 30;
    const std::optional<std::string> other = std::string("LostWoods");
    w.Step(now, other, false, {One(2, {1, 0, 1}, false, false)}, std::nullopt);
    CHECK(w.Live().empty());
    // They come here too: drawn after our load, so an arrival.
    now += 2000;
    w.Step(now, other, false, {One(2, {5, 0, 5}, true, false)}, std::nullopt);
    now += 30;
    w.Step(now, other, false, {One(2, {5, 0, 5}, true, true)}, std::nullopt);
    CHECK(Kinds(w) == std::vector<Kind>{Kind::arrive});
}

TEST_CASE("warp fx: rate, distance and the carrier cap") {
    std::uint64_t now = 0;
    Watcher w = Settled({0, 0, 0}, now);
    // Far from our Link: nothing.
    w.Step(now, kScene, false, {One(2, {0, 0, 0}, true, false)}, Vec3{100, 0, 0});
    CHECK(w.Live().empty());
    w.Step(now + 30, kScene, false, {One(2, {0, 0, 0}, true, true)}, Vec3{100, 0, 0});
    now += 60;
    // Near: a pop, then not again within kGapMs.
    w.Step(now, kScene, false, {One(2, {0, 0, 0}, true, false)}, Vec3{1, 0, 0});
    CHECK(w.Live().size() == 1);
    w.Step(now + 30, kScene, false, {One(2, {0, 0, 0}, true, true)}, Vec3{1, 0, 0});
    w.Step(now + 60, kScene, false, {One(2, {0, 0, 0}, true, false)}, Vec3{1, 0, 0});
    CHECK(w.Live().size() == 1);
    // Four players popping at once plus one more: the oldest goes.
    Watcher many;
    now = 1000;
    std::vector<Seen> drawn, gone;
    for (std::uint8_t n = 1; n <= 5; ++n) {
        drawn.push_back(One(n, {float(n), 0, 0}, true, true));
        gone.push_back(One(n, {float(n), 0, 0}, true, false));
    }
    many.Step(now, kScene, false, drawn, std::nullopt);
    now += Watcher::kSceneSettleMs + 10;
    many.Step(now, kScene, false, drawn, std::nullopt);
    many.Step(now + 30, kScene, false, gone, std::nullopt);
    REQUIRE(many.Live().size() == Watcher::kMaxLive);
    CHECK(many.Live()[0].number == 2);
}

TEST_CASE("warp fx: the test route plays the same keys on the game's own point, off shows nothing") {
    const auto real = CoopWarpFx::RealSettings();
    for (const Look& l : real.child) {
        CHECK(l.actor == "FaroreWindWarpPoint");
        CHECK(l.real);
    }
    Watcher w;
    auto off = CoopWarpFx::DefaultSettings();
    off.on = false;
    w.Configure(off);
    w.Step(1000, kScene, false, {One(2, {0, 0, 0}, true, false)}, std::nullopt);
    w.Step(1030, kScene, false, {One(2, {0, 0, 0}, true, true)}, std::nullopt);
    CHECK(w.Live().empty());
}

TEST_CASE("warp fx lead: an arrival is asked when the puppet may show, it stays parked until the effect started") {
    Watcher w;
    std::uint64_t now = 1000;
    const Vec3 at{3, 0, 4};
    w.Step(now, kScene, false, {One(2, at, true, false)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
    const std::uint64_t key = w.Live()[0].key;
    CHECK(w.Live()[0].position == at);
    CHECK(w.HoldHidden(2, now + 10));
    CHECK(w.HoldHidden(2, now + 400));   // (not started yet, within the wait)
    CHECK(w.Started(key + 1, now + 60).empty());   // (another key)
    CHECK_FALSE(w.Started(key, now + 60).empty());
    CHECK(w.Started(key, now + 70).empty());   // (told once)
    CHECK(w.HoldHidden(2, now + 60 + 249));
    CHECK_FALSE(w.HoldHidden(2, now + 60 + 250));
    // Drawn after the hold: no second arrival.
    now += 300;
    w.Step(now, kScene, false, {One(2, at, true, true)}, std::nullopt);
    CHECK(w.Live().size() == 1);
}

TEST_CASE("warp fx lead: an effect that never starts holds the puppet at most lead_ms") {
    Watcher w;
    std::uint64_t now = 1000;
    w.Step(now, kScene, false, {One(2, {1, 0, 1}, true, false)}, std::nullopt);
    REQUIRE(w.Live().size() == 1);
    const std::uint64_t key = w.Live()[0].key;
    CHECK(w.HoldHidden(2, now + 499));
    CHECK_FALSE(w.HoldHidden(2, now + 500));
    // Started after the wait was over: no hold again.
    w.Started(key, now + 800);
    CHECK_FALSE(w.HoldHidden(2, now + 850));
}

TEST_CASE("warp fx lead: a departure keeps the puppet drawn until its effect started, then vanish_ms") {
    std::uint64_t now = 0;
    Watcher w = Settled({1, 0, 1}, now);
    w.Step(now, kScene, false, {One(2, {1.5f, 0, 1}, true, true)}, std::nullopt);
    now += 30;
    w.Step(now, kScene, false, {One(2, {300, 0, 300}, false, true)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::depart});
    const std::uint64_t key = w.Live()[0].key;
    Vec3 at{};
    CHECK(w.HoldShown(2, now + 40, &at));
    CHECK(at == Vec3{1.5f, 0, 1});
    CHECK_FALSE(w.Started(key, now + 50).empty());
    const std::uint64_t vanish = CoopWarpFx::DefaultSettings().vanish_ms;
    CHECK(w.HoldShown(2, now + 50 + vanish - 1));
    CHECK_FALSE(w.HoldShown(2, now + 50 + vanish));
}

TEST_CASE("warp fx lead: by default a departing puppet stays drawn until the flash, about 1 s after the effect starts") {
    const CoopWarpFx::Settings s = CoopWarpFx::DefaultSettings();
    CHECK(s.vanish_ms >= 1000);
    CHECK(s.vanish_ms <= 1300);
}

TEST_CASE("warp fx lead: off holds nothing and asks the arrival when drawn") {
    Watcher w;
    CoopWarpFx::Settings settings = CoopWarpFx::DefaultSettings();
    settings.lead = false;
    w.Configure(settings);
    std::uint64_t now = 1000;
    w.Step(now, kScene, false, {One(2, {1, 0, 1}, true, false)}, std::nullopt);
    CHECK(w.Live().empty());
    CHECK_FALSE(w.HoldHidden(2, now + 10));
    now += 30;
    w.Step(now, kScene, false, {One(2, {1, 0, 1}, true, true)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
    CHECK_FALSE(w.HoldHidden(2, now + 10));
}

TEST_CASE("warp fx lift: a Point look's carrier is made where the game puts its warp point, 1.5 m up for a child, 2 m for an adult") {
    std::uint64_t now = 0;
    Watcher w = Settled({1, 10, 1}, now);
    w.Step(now, kScene, false, {One(2, {1, 10, 1}, true, false)}, std::nullopt);  // a pop
    REQUIRE(w.Live().size() == 1);
    CHECK(w.Live()[0].position == Vec3{1, 10, 1});
    CHECK(w.Live()[0].place == Vec3{1, 11.5f, 1});
    // An adult: 2 m.
    Watcher a;
    now = 1000;
    Seen grown = One(3, {0, 0, 0}, true, true);
    grown.adult = true;
    for (int i = 0; i < 3; ++i) {
        a.Step(now, kScene, false, {grown}, std::nullopt);
        now += Watcher::kSceneSettleMs;
    }
    grown.live = false;
    a.Step(now, kScene, false, {grown}, std::nullopt);
    REQUIRE(a.Live().size() == 1);
    CHECK(a.Live()[0].place == Vec3{0, 2.0f, 0});
}

TEST_CASE("warp fx lift: other looks play at the feet, and a lift of 0 puts the point on the ground") {
    auto s = CoopWarpFx::DefaultSettings();
    s.child[std::size_t(Kind::pop)] = Look{"CoopWarpFx_Link", "FaroreWind_Marking", 1500, false};
    Watcher w;
    w.Configure(s);
    std::uint64_t now = 1000;
    for (int i = 0; i < 3; ++i) {
        w.Step(now, kScene, false, {One(2, {1, 10, 1}, true, true)}, std::nullopt);
        now += Watcher::kSceneSettleMs;
    }
    w.Step(now, kScene, false, {One(2, {1, 10, 1}, true, false)}, std::nullopt);
    REQUIRE(w.Live().size() == 1);
    CHECK(w.Live()[0].place == Vec3{1, 10, 1});  // Link's own effect: his root, no lift
    CHECK(CoopWarpFx::IsPointLook(Look{"FaroreWindWarpPoint", "Farore_WarpMarker_Arrive", 2500, true}));
    CHECK_FALSE(CoopWarpFx::IsPointLook(Look{"CoopWarpFx_Flash", "Flash_01", 900, false}));
    auto ground = CoopWarpFx::DefaultSettings();
    ground.point_lift_child = ground.point_lift_adult = 0.0f;
    Watcher g;
    g.Configure(ground);
    now = 1000;
    for (int i = 0; i < 3; ++i) {
        g.Step(now, kScene, false, {One(2, {1, 10, 1}, true, true)}, std::nullopt);
        now += Watcher::kSceneSettleMs;
    }
    g.Step(now, kScene, false, {One(2, {1, 10, 1}, true, false)}, std::nullopt);
    REQUIRE(g.Live().size() == 1);
    CHECK(g.Live()[0].place == Vec3{1, 10, 1});
}

TEST_CASE("warp fx: unset or real is the game's own point (the shipping default), pack or 1 the carriers, 0 off") {
    for (const char* mode : {"", "real"}) {
        const CoopWarpFx::Settings s = CoopWarpFx::SettingsFor(mode);
        CHECK(s.on);
        CHECK(s.child[0].real);
    }
    for (const char* mode : {"pack", "1"}) {
        const CoopWarpFx::Settings s = CoopWarpFx::SettingsFor(mode);
        CHECK(s.on);
        CHECK_FALSE(s.child[0].real);
        CHECK(s.child[0].actor == "CoopWarpFx_Point");
    }
    CHECK_FALSE(CoopWarpFx::SettingsFor("0").on);
}

// --- Local split (2026-11-21): Saria's seat with no session (coop_warp_fx.h "Local split") ----------------------------

namespace {

constexpr std::uint8_t kSaria = 20;  // (player 2's Saria: CoopLocalSaria::NumberFor(1) = 16 + 3 + 1, below 32)

Seen Local(Vec3 at, bool visible, bool live, bool made, bool quiet = false, bool game_hidden = false) {
    Seen s;
    s.number = kSaria;
    s.position = at;
    s.visible = visible;
    s.live = live;
    s.made = made;
    s.local = true;
    s.quiet_hide = quiet;
    s.game_hidden = game_hidden;
    return s;
}

// A watcher that has seen her drawn at `at` for a while (past the scene settle).
Watcher SettledLocal(Vec3 at, std::uint64_t& now) {
    Watcher w;
    now = 1000;
    for (int i = 0; i < 3; ++i) {
        w.Step(now, kScene, false, {Local(at, true, true, true)}, std::nullopt);
        now += Watcher::kSceneSettleMs;
    }
    CHECK(w.Live().empty());
    CHECK(w.Changes().empty());
    return w;
}

bool Said(const std::vector<std::string>& lines, const std::string& text) {
    for (const auto& l : lines) {
        if (l.find(text) != std::string::npos) return true;
    }
    return false;
}

}  // namespace

TEST_CASE("warp fx local: the route is online with a session, local for split screen with none, else none") {
    using CoopWarpFx::Route;
    using CoopWarpFx::RouteFor;
    CHECK(RouteFor(true, 0x100, true, 5, true, false) == Route::online);
    CHECK(RouteFor(true, 0x100, true, 5, true, true) == Route::online);    // (online the seats come along)
    CHECK(RouteFor(true, 0x100, false, 0, true, true) == Route::local);    // split screen, co-op off (RC1's way)
    CHECK(RouteFor(true, 0x100, false, 0, false, true) == Route::none);    // LICHII_COOP_LOCAL_WARP_FX=0: as RC1
    CHECK(RouteFor(true, 0x100, false, 0, true, false) == Route::none);    // solo play: nothing
    CHECK(RouteFor(true, 0, false, 0, true, true) == Route::none);         // a load (no game read): reset
    CHECK(RouteFor(false, 0x100, true, 5, true, true) == Route::none);     // LICHII_COOP_WARP_FX=0
    CHECK(CoopWarpFx::LocalOn(nullptr));
    CHECK(CoopWarpFx::LocalOn(""));
    CHECK(CoopWarpFx::LocalOn("1"));
    CHECK_FALSE(CoopWarpFx::LocalOn("0"));
}

TEST_CASE("warp fx local: a Saria seat is seen with the local rules, or plainly as RC1") {
    using CoopWarpFx::Masks;
    const CoopWarpFx::LocalSeat seat{kSaria, true, {1, 2, 3}, true};
    const std::uint32_t bit = 1u << kSaria;
    const Seen s = CoopWarpFx::SeenOfLocalSeat(seat, true, Masks{bit, bit, 0}, true);
    CHECK(s.local);
    CHECK(s.number == kSaria);
    CHECK(s.adult);
    CHECK(s.position == Vec3{1, 2, 3});
    CHECK(s.visible);
    CHECK(s.live);
    CHECK(s.made);
    CHECK_FALSE(s.quiet_hide);
    CHECK_FALSE(s.game_hidden);
    // Our Link not read (a load): hidden quietly.
    const Seen q = CoopWarpFx::SeenOfLocalSeat(seat, false, Masks{bit, bit, 0}, true);
    CHECK_FALSE(q.visible);
    CHECK(q.quiet_hide);
    // Parked because the game hides her Player.
    const Seen g = CoopWarpFx::SeenOfLocalSeat(seat, true, Masks{0, bit, bit}, true);
    CHECK(g.visible);
    CHECK_FALSE(g.live);
    CHECK(g.made);
    CHECK(g.game_hidden);
    // Off (LICHII_COOP_LOCAL_WARP_FX=0): RC1's mapping, a remote's rules.
    const Seen plain = CoopWarpFx::SeenOfLocalSeat(seat, false, Masks{bit, bit, bit}, false);
    CHECK_FALSE(plain.local);
    CHECK(plain.visible);
    CHECK(plain.live);
    CHECK_FALSE(plain.made);
    CHECK_FALSE(plain.game_hidden);
    // No bit past 31.
    const Seen high = CoopWarpFx::SeenOfLocalSeat(CoopWarpFx::LocalSeat{40, false, {}, true}, true,
                                                  Masks{~0u, ~0u, ~0u}, true);
    CHECK_FALSE(high.live);
    CHECK_FALSE(high.made);
}

TEST_CASE("warp fx local: Saria joining stays parked until her puppet is made, then arrives with the lead, at any distance") {
    Watcher w;
    std::uint64_t now = 1000;
    const Vec3 at{3, 0, 4};
    const std::optional<Vec3> far = Vec3{500, 0, 0};   // (player 1 far away: she is on this screen, P2's own half)
    w.Step(now, kScene, false, {Local(at, true, false, false)}, far);
    CHECK(w.Live().empty());
    CHECK(w.HoldHidden(kSaria, now + 10));   // (parked while she is made)
    now += 500;
    w.Step(now, kScene, false, {Local(at, true, false, true)}, far);
    CHECK(w.Live().empty());                  // (made, but our scene's settle is not over)
    now = 1000 + Watcher::kSceneSettleMs;
    w.Step(now, kScene, false, {Local(at, true, false, true)}, far);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
    CHECK(w.Live()[0].position == at);
    CHECK(w.Live()[0].place == Vec3{3, 0.59f, 4});  // (rc2-teleportfx-com: her center of mass, a child; was the point 1.5 m)
    CHECK(Said(w.Changes(), "P20 arrive (shown)"));
    const std::uint64_t key = w.Live()[0].key;
    CHECK(w.HoldHidden(kSaria, now + 10));
    CHECK_FALSE(w.Started(key, now + 60).empty());
    CHECK(w.HoldHidden(kSaria, now + 60 + 249));
    CHECK_FALSE(w.HoldHidden(kSaria, now + 60 + 250));
    now += 400;
    w.Step(now, kScene, false, {Local(at, true, true, true)}, far);
    CHECK(w.Live().size() == 1);   // (drawn: no second arrival)
}

TEST_CASE("warp fx local: a cutscene hides her with no departure, she comes back beside player 1 with an arrival") {
    std::uint64_t now = 0;
    const Vec3 at{1, 0, 1};
    Watcher w = SettledLocal(at, now);
    // An event (CoopLocalAway hides her seat at once).
    w.Step(now, kScene, true, {Local(at, false, true, true)}, std::nullopt);
    now += 30;
    w.Step(now, kScene, true, {Local(at, false, false, true)}, std::nullopt);
    CHECK(w.Live().empty());
    CHECK_FALSE(w.HoldShown(kSaria, now));
    now += 8000;
    // Back beside player 1, her puppet parked.
    w.Step(now, kScene, false, {Local({2, 0, 2}, true, false, true)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
    CHECK(w.Live()[0].position == Vec3{2, 0, 2});
    CHECK(w.HoldHidden(kSaria, now + 10));
    CHECK(Said(w.Changes(), "back after a cutscene or a load"));
}

TEST_CASE("warp fx local: a zone change through a load brings her along with one arrival in the new scene, no departure") {
    std::uint64_t now = 0;
    const Vec3 at{1, 0, 1};
    Watcher w = SettledLocal(at, now);
    using CoopWarpFx::Masks;
    const std::uint32_t bit = 1u << kSaria;
    const CoopWarpFx::LocalSeat old_place{kSaria, false, at, true};
    // The load: our Link not read, her seat still in play for a frame, then gone.
    w.Step(now, std::nullopt, false, {CoopWarpFx::SeenOfLocalSeat(old_place, false, Masks{bit, bit, 0}, true)}, std::nullopt);
    now += 30;
    w.Step(now, std::nullopt, false,
           {CoopWarpFx::SeenOfLocalSeat(CoopWarpFx::LocalSeat{kSaria, false, at, false}, false, Masks{}, true)}, std::nullopt);
    now += 2000;
    CHECK(w.Live().empty());
    // The new scene: her Player is in play beside player 1, her puppet is being made.
    const std::optional<std::string> other = std::string("LostWoods");
    const Vec3 there{5, 0, 5};
    w.Step(now, other, false, {Local(there, true, false, false)}, std::nullopt);
    CHECK(w.Live().empty());
    CHECK(w.HoldHidden(kSaria, now + 10));
    now += Watcher::kSceneSettleMs;
    w.Step(now, other, false, {Local(there, true, false, false)}, std::nullopt);
    CHECK(w.Live().empty());   // (still being made)
    now += 1000;
    w.Step(now, other, false, {Local(there, true, false, true)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
    CHECK(w.Live()[0].position == there);
    const auto lines = w.Changes();
    CHECK(lines.size() == 1);
    CHECK_FALSE(Said(lines, "depart"));
}

TEST_CASE("warp fx local: a scene change while her old puppet is still drawn gives the arrival once it is made again") {
    std::uint64_t now = 0;
    const Vec3 at{1, 0, 1};
    Watcher w = SettledLocal(at, now);
    const std::optional<std::string> other = std::string("LostWoods");
    w.Step(now, other, false, {Local({4, 0, 4}, true, true, true)}, std::nullopt);   // (the old scene's mask)
    CHECK(w.Live().empty());
    now += 30;
    w.Step(now, other, false, {Local({4, 0, 4}, true, false, false)}, std::nullopt);   // (deleted with the old scene)
    CHECK(w.Live().empty());   // (no pop: settling)
    CHECK(w.HoldHidden(kSaria, now + 10));
    now += Watcher::kSceneSettleMs;
    w.Step(now, other, false, {Local({4, 0, 4}, true, false, true)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
    CHECK(Said(w.Changes(), "made again in our new scene"));
}

TEST_CASE("warp fx local: our Link unread for a frame while she stays drawn shows nothing and holds nothing") {
    std::uint64_t now = 0;
    const Vec3 at{1, 0, 1};
    Watcher w = SettledLocal(at, now);
    w.Step(now, std::nullopt, false, {Local(at, false, true, true, true)}, std::nullopt);
    now += 30;
    w.Step(now, kScene, false, {Local(at, true, true, true)}, std::nullopt);
    now += 30;
    w.Step(now, kScene, false, {Local(at, true, true, true)}, std::nullopt);
    CHECK(w.Live().empty());
    CHECK_FALSE(w.HoldHidden(kSaria, now));
    CHECK_FALSE(w.HoldShown(kSaria, now));
}

TEST_CASE("warp fx local: parked because the game hides her Player is no pop and no arrival after") {
    std::uint64_t now = 0;
    const Vec3 at{1, 0, 1};
    Watcher w = SettledLocal(at, now);
    w.Step(now, kScene, false, {Local(at, true, false, true, false, true)}, std::nullopt);
    now += 3000;
    w.Step(now, kScene, false, {Local(at, true, false, true, false, true)}, std::nullopt);
    now += 30;
    w.Step(now, kScene, false, {Local(at, true, true, true)}, std::nullopt);
    CHECK(w.Live().empty());
}

TEST_CASE("warp fx local: made again where she stands (her outfit row) still gets one pop") {
    std::uint64_t now = 0;
    const Vec3 at{1, 0, 1};
    Watcher w = SettledLocal(at, now);
    w.Step(now, kScene, false, {Local(at, true, false, false)}, Vec3{500, 0, 0});
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::pop});
    CHECK(w.Live()[0].position == at);
}

TEST_CASE("warp fx local: her controller gone 30 s is a departure, back is an arrival") {
    std::uint64_t now = 0;
    const Vec3 at{1, 0, 1};
    Watcher w = SettledLocal(at, now);
    w.Step(now, kScene, false, {Local(at, false, true, true)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::depart});
    CHECK(w.HoldShown(kSaria, now + 10));
    now += 5000;
    w.Step(now, kScene, false, {Local({2, 0, 2}, true, false, true)}, std::nullopt);
    CHECK(Kinds(w) == std::vector<Kind>{Kind::arrive});
}

TEST_CASE("warp fx local: a puppet never made frees her after kMadeWaitMs and the arrival waits for her drawing") {
    Watcher w;
    std::uint64_t now = 1000;
    const Vec3 at{1, 0, 1};
    w.Step(now, kScene, false, {Local(at, true, false, false)}, std::nullopt);
    CHECK(w.HoldHidden(kSaria, now + Watcher::kMadeWaitMs - 1));
    CHECK_FALSE(w.HoldHidden(kSaria, now + Watcher::kMadeWaitMs));
    now += Watcher::kMadeWaitMs;
    w.Step(now, kScene, false, {Local(at, true, false, false)}, std::nullopt);
    CHECK(w.Live().empty());
    CHECK_FALSE(w.HoldHidden(kSaria, now + 10));
    now += 30;
    w.Step(now, kScene, false, {Local(at, true, true, true)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
}

TEST_CASE("warp fx local: with the lead off she arrives when drawn, never held") {
    Watcher w;
    CoopWarpFx::Settings settings = CoopWarpFx::DefaultSettings();
    settings.lead = false;
    w.Configure(settings);
    std::uint64_t now = 1000;
    const Vec3 at{1, 0, 1};
    w.Step(now, kScene, false, {Local(at, true, false, false)}, std::nullopt);
    CHECK_FALSE(w.HoldHidden(kSaria, now + 10));
    now += 30;
    w.Step(now, kScene, false, {Local(at, true, true, true)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
}

TEST_CASE("warp fx local: a remote player is unchanged by the local rules (distance still counts)") {
    std::uint64_t now = 0;
    Watcher w = Settled({0, 0, 0}, now);
    w.Step(now, kScene, false, {One(2, {0, 0, 0}, true, false)}, Vec3{100, 0, 0});
    CHECK(w.Live().empty());
}

// --- Split's gentle arrival (bug #16, 2026-11-21): no full burst at P2's close camera, no marker left glowing ----------

namespace {

// Her arrival asked (joined, puppet made, past the settle) at `now`; returns the watcher.
Watcher LocalArrival(std::uint64_t& now, CoopWarpFx::Settings settings, bool adult = false) {
    Watcher w;
    w.Configure(std::move(settings));
    now = 1000;
    Seen s = Local({3, 0, 4}, true, false, true);
    s.adult = adult;
    w.Step(now, kScene, false, {s}, std::nullopt);
    now += Watcher::kSceneSettleMs;
    w.Step(now, kScene, false, {s}, std::nullopt);
    return w;
}

void Parked(Watcher& w, std::uint64_t now) {
    w.Step(now, kScene, false, {Local({3, 0, 4}, true, false, true)}, std::nullopt);
}

}  // namespace

TEST_CASE("warp fx gentle: split's arrival plays the small point-set orb, not the game's arrival burst") {
    for (const auto& settings : {CoopWarpFx::RealSettings(), CoopWarpFx::DefaultSettings()}) {
        std::uint64_t now = 0;
        Watcher w = LocalArrival(now, settings);
        REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
        const Fx& f = w.Live()[0];
        CHECK(f.look.actor == settings.child[0].actor);   // (the same carrier: the game's point, or the pack's)
        CHECK(f.look.key == "Farore_WarpMarker_Set");
        CHECK(f.keep_ms == 700);
        CHECK(f.look.life_ms == 500 + 700);                // (lead_ms + keep: the most it can live unstarted)
        CHECK(f.until_ms == now + 1200);
        CHECK(f.place == Vec3{3, 0.59f, 4});               // (rc2-teleportfx-com: her center of mass, not the point's 1.5 m)
        CHECK(Said(w.Changes(), "plays Farore_WarpMarker_Set at 3.000000 0.590000 4.000000 for 1200 ms (split, gentle: gone 700 ms after it starts)"));
    }
}

TEST_CASE("warp fx gentle: the carrier and its green marker go 700 ms after the effect starts, not after 2.5 s") {
    std::uint64_t now = 0;
    Watcher w = LocalArrival(now, CoopWarpFx::RealSettings());
    REQUIRE(w.Live().size() == 1);
    const std::uint64_t asked = now, key = w.Live()[0].key;
    CHECK_FALSE(w.Started(key, asked + 50).empty());
    CHECK(w.Live()[0].until_ms == asked + 50 + 700);
    // She is shown 250 ms after the start (the lead), inside the orb, while the carrier still lives.
    CHECK(w.HoldHidden(kSaria, asked + 50 + 249));
    CHECK_FALSE(w.HoldHidden(kSaria, asked + 50 + 250));
    Parked(w, asked + 100);
    w.Step(asked + 300, kScene, false, {Local({3, 0, 4}, true, true, true)}, std::nullopt);
    w.Step(asked + 749, kScene, false, {Local({3, 0, 4}, true, true, true)}, std::nullopt);
    CHECK(w.Live().size() == 1);
    w.Step(asked + 750, kScene, false, {Local({3, 0, 4}, true, true, true)}, std::nullopt);
    CHECK(w.Live().empty());
    // Told again later (each frame while listed) never makes it live longer.
    CHECK(w.Started(key, asked + 900).empty());
    CHECK(w.Live().empty());
}

TEST_CASE("warp fx gentle: an effect never reported started still goes after lead_ms + keep, an adult too") {
    std::uint64_t now = 0;
    Watcher w = LocalArrival(now, CoopWarpFx::RealSettings(), true);
    REQUIRE(w.Live().size() == 1);
    CHECK(w.Live()[0].place == Vec3{3, 0.83f, 4});   // (rc2-teleportfx-com: her adult center of mass, not 2 m)
    const std::uint64_t asked = now;
    Parked(w, asked + 1199);
    CHECK(w.Live().size() == 1);
    Parked(w, asked + 1200);
    CHECK(w.Live().empty());
}

TEST_CASE("warp fx gentle: a started time past the cap does not stretch it, another key trims nothing") {
    std::uint64_t now = 0;
    Watcher w = LocalArrival(now, CoopWarpFx::RealSettings());
    const std::uint64_t asked = now, key = w.Live()[0].key;
    w.Started(key + 1, asked + 10);
    CHECK(w.Live()[0].until_ms == asked + 1200);
    w.Started(key, asked + 600);                       // (later than lead_ms: capped, not asked + 1300)
    CHECK(w.Live()[0].until_ms == asked + 1200);
}

TEST_CASE("warp fx gentle: after a zone hop the orb is gone well before the 4 s still (tc2 h2-4s)") {
    std::uint64_t now = 0;
    const Vec3 at{1, 0, 1};
    Watcher w = SettledLocal(at, now);
    using CoopWarpFx::Masks;
    const std::uint32_t bit = 1u << kSaria;
    const std::uint64_t hop = now;
    w.Step(now, std::nullopt, false,
           {CoopWarpFx::SeenOfLocalSeat(CoopWarpFx::LocalSeat{kSaria, false, at, true}, false, Masks{bit, bit, 0}, true)},
           std::nullopt);
    const std::optional<std::string> other = std::string("LostWoods");
    const Vec3 there{5, 0, 5};
    now += 300;
    w.Step(now, other, false, {Local(there, true, false, true)}, std::nullopt);
    now += Watcher::kSceneSettleMs;
    w.Step(now, other, false, {Local(there, true, false, true)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
    CHECK(w.Live()[0].look.key == "Farore_WarpMarker_Set");
    w.Started(w.Live()[0].key, now + 50);
    std::uint64_t gone = 0;
    for (std::uint64_t t = now; t <= hop + 4000; t += 16) {
        w.Step(t, other, false, {Local(there, true, t > now + 300, true)}, std::nullopt);
        if (gone == 0 && w.Live().empty()) gone = t;
    }
    REQUIRE(gone != 0);
    CHECK(gone - hop <= 300 + Watcher::kSceneSettleMs + 50 + 700 + 16);   // (~2.55 s after the hop, was ~4.3 s)
    CHECK(w.Live().empty());
}

TEST_CASE("warp fx gentle: off (LICHII_COOP_LOCAL_WARP_FX_GENTLE=0) is exactly as before") {
    CoopWarpFx::Settings settings = CoopWarpFx::RealSettings();
    settings.local_gentle = false;
    std::uint64_t now = 0;
    Watcher w = LocalArrival(now, settings);
    REQUIRE(w.Live().size() == 1);
    const Fx f = w.Live()[0];
    CHECK(f.look.key == "Farore_WarpMarker_Arrive");
    CHECK(f.look.life_ms == 2500);
    CHECK(f.keep_ms == 0);
    w.Started(f.key, now + 50);
    CHECK(w.Live()[0].until_ms == now + 2500);
    CHECK_FALSE(Said(w.Changes(), "gentle"));
}

TEST_CASE("warp fx gentle: KEY game keeps the arrival burst but still trims, another look keeps its key") {
    CoopWarpFx::Settings settings = CoopWarpFx::RealSettings();
    settings.local_key = "game";
    std::uint64_t now = 0;
    Watcher w = LocalArrival(now, settings);
    CHECK(w.Live()[0].look.key == "Farore_WarpMarker_Arrive");
    CHECK(w.Live()[0].keep_ms == 700);
    // A look that is not the warp point (LICHII_COOP_WARP_FX_ARRIVE=CoopWarpFx_Flash:Flash_01): its key, trimmed.
    CoopWarpFx::Settings flash = CoopWarpFx::DefaultSettings();
    flash.child[0] = *CoopWarpFx::ParseLook("CoopWarpFx_Flash:Flash_01:2000");
    Watcher v = LocalArrival(now, flash);
    CHECK(v.Live()[0].look.key == "Flash_01");
    CHECK(v.Live()[0].look.life_ms == 1200);
    CHECK(v.Live()[0].place == Vec3{3, 0, 4});
    // A keep of 0 is no trim at all.
    CoopWarpFx::Settings zero = CoopWarpFx::RealSettings();
    zero.local_keep_ms = 0;
    Watcher z = LocalArrival(now, zero);
    CHECK(z.Live()[0].look.key == "Farore_WarpMarker_Arrive");
    CHECK(z.Live()[0].look.life_ms == 2500);
}

TEST_CASE("warp fx gentle: a remote player's arrival, her departure and her pop are unchanged") {
    // Remote (online): the game's burst and the whole life.
    Watcher w;
    w.Configure(CoopWarpFx::RealSettings());
    w.Step(1000, kScene, false, {One(2, {0, 0, 0}, true, false)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
    CHECK(w.Live()[0].look.key == "Farore_WarpMarker_Arrive");
    CHECK(w.Live()[0].keep_ms == 0);
    w.Started(w.Live()[0].key, 1050);
    CHECK(w.Live()[0].until_ms == 1000 + 2500);
    // Hers: departure (the lead's vanish under the flash needs the whole life) and pop.
    std::uint64_t now = 0;
    const Vec3 at{1, 0, 1};
    Watcher d = SettledLocal(at, now);
    d.Configure(CoopWarpFx::RealSettings());
    d.Step(now, kScene, false, {Local(at, false, true, true)}, std::nullopt);
    REQUIRE(Kinds(d) == std::vector<Kind>{Kind::depart});
    CHECK(d.Live()[0].look.life_ms == 2000);
    CHECK(d.Live()[0].keep_ms == 0);
    Watcher p = SettledLocal(at, now);
    p.Step(now, kScene, false, {Local(at, true, false, false)}, std::nullopt);
    REQUIRE(Kinds(p) == std::vector<Kind>{Kind::pop});
    CHECK(p.Live()[0].look.life_ms == 1500);
    CHECK(p.Live()[0].keep_ms == 0);
}

TEST_CASE("warp fx gentle: the switch and the keep parse") {
    CHECK(CoopWarpFx::GentleOn(nullptr));
    CHECK(CoopWarpFx::GentleOn(""));
    CHECK(CoopWarpFx::GentleOn("1"));
    CHECK_FALSE(CoopWarpFx::GentleOn("0"));
    CHECK(CoopWarpFx::ParseKeepMs("700") == std::optional<std::uint64_t>(700));
    CHECK(CoopWarpFx::ParseKeepMs("300") == std::optional<std::uint64_t>(300));
    CHECK(CoopWarpFx::ParseKeepMs("2000") == std::optional<std::uint64_t>(2000));
    CHECK_FALSE(CoopWarpFx::ParseKeepMs("299"));
    CHECK_FALSE(CoopWarpFx::ParseKeepMs("2001"));
    CHECK_FALSE(CoopWarpFx::ParseKeepMs(""));
    CHECK_FALSE(CoopWarpFx::ParseKeepMs("7x"));
    CHECK_FALSE(CoopWarpFx::ParseKeepMs("-5"));
    const CoopWarpFx::Settings d = CoopWarpFx::SettingsFor("");
    CHECK(d.local_gentle);
    CHECK(d.local_keep_ms == 700);
    CHECK(d.local_key == "Farore_WarpMarker_Set");
}

// --- rc2-teleportfx-com: split's teleport effects at the center of mass (ChaoticSPARTAN1 2026-11-21) -----------------------------

namespace {

// Her departure: drawn at `at` past the settle, then hidden by her doing (her controller gone).
Watcher LocalDeparture(std::uint64_t& now, CoopWarpFx::Settings settings, bool adult) {
    Watcher w;
    w.Configure(std::move(settings));
    now = 1000;
    Seen s = Local({3, 0, 4}, true, true, true);
    s.adult = adult;
    for (int i = 0; i < 3; ++i) {
        w.Step(now, kScene, false, {s}, std::nullopt);
        now += Watcher::kSceneSettleMs;
    }
    s.visible = false;
    s.live = false;
    w.Step(now, kScene, false, {s}, std::nullopt);
    return w;
}

}  // namespace

TEST_CASE("warp fx com: split's arrival is made at Saria's center of mass, kid 0.59 m and adult 0.83 m, not 1.5 or 2 m up") {
    for (const auto& settings : {CoopWarpFx::RealSettings(), CoopWarpFx::DefaultSettings()}) {
        std::uint64_t now = 0;
        Watcher kid = LocalArrival(now, settings);
        REQUIRE(Kinds(kid) == std::vector<Kind>{Kind::arrive});
        CHECK(kid.Live()[0].position == Vec3{3, 0, 4});     // (her feet: the holds still use them)
        CHECK(kid.Live()[0].place == Vec3{3, 0.59f, 4});
        Watcher adult = LocalArrival(now, settings, true);
        REQUIRE(Kinds(adult) == std::vector<Kind>{Kind::arrive});
        CHECK(adult.Live()[0].place == Vec3{3, 0.83f, 4});
    }
}

TEST_CASE("warp fx com: the gentle arrival keeps its key, keep and timing, only the height moves") {
    CoopWarpFx::Settings on = CoopWarpFx::RealSettings();
    CoopWarpFx::Settings off = on;
    off.local_com = false;
    std::uint64_t now_on = 0, now_off = 0;
    Watcher a = LocalArrival(now_on, on);
    Watcher b = LocalArrival(now_off, off);
    REQUIRE(a.Live().size() == 1);
    REQUIRE(b.Live().size() == 1);
    const Fx& fa = a.Live()[0];
    const Fx& fb = b.Live()[0];
    CHECK(fa.look == fb.look);   // (Farore_WarpMarker_Set on the game's point, life lead + keep)
    CHECK(fa.look.key == "Farore_WarpMarker_Set");
    CHECK(fa.keep_ms == fb.keep_ms);
    CHECK(fa.until_ms - now_on == fb.until_ms - now_off);
    CHECK(fa.position == fb.position);
    CHECK(fa.place[0] == fb.place[0]);
    CHECK(fa.place[2] == fb.place[2]);
    CHECK(fa.place[1] == doctest::Approx(0.59f));
    CHECK(fb.place[1] == doctest::Approx(1.5f));
    // The lead is the same: she shows 250 ms after the start, and the carrier goes 700 ms after it.
    a.Started(fa.key, now_on + 50);
    CHECK(a.HoldHidden(kSaria, now_on + 50 + 249));
    CHECK_FALSE(a.HoldHidden(kSaria, now_on + 50 + 250));
    CHECK(a.Live()[0].until_ms == now_on + 50 + 700);
}

TEST_CASE("warp fx com: her departure and her pop are at her center of mass too, kid and adult") {
    std::uint64_t now = 0;
    Watcher d = LocalDeparture(now, CoopWarpFx::RealSettings(), false);
    REQUIRE(Kinds(d) == std::vector<Kind>{Kind::depart});
    CHECK(d.Live()[0].place == Vec3{3, 0.59f, 4});
    CHECK(d.Live()[0].look.life_ms == 2000);           // (departure's life unchanged)
    Vec3 at{};
    CHECK(d.HoldShown(kSaria, now + 10, &at));          // (she is still drawn at her feet while it starts)
    CHECK(at == Vec3{3, 0, 4});
    Watcher da = LocalDeparture(now, CoopWarpFx::RealSettings(), true);
    REQUIRE(Kinds(da) == std::vector<Kind>{Kind::depart});
    CHECK(da.Live()[0].place == Vec3{3, 0.83f, 4});
    const Vec3 feet{1, 0, 1};
    Watcher p = SettledLocal(feet, now);
    p.Configure(CoopWarpFx::RealSettings());
    p.Step(now, kScene, false, {Local(feet, true, false, false)}, std::nullopt);
    REQUIRE(Kinds(p) == std::vector<Kind>{Kind::pop});
    CHECK(p.Live()[0].place == Vec3{1, 0.59f, 1});
    CHECK(p.Live()[0].look.life_ms == 1500);
}

TEST_CASE("warp fx com: off (LICHII_COOP_LOCAL_WARP_FX_COM=0) is the game's point lift, 1.5 m and 2 m, as RC2.1") {
    CoopWarpFx::Settings off = CoopWarpFx::RealSettings();
    off.local_com = false;
    off.com_add = 0.3f;   // (the add does nothing with the switch off)
    std::uint64_t now = 0;
    Watcher kid = LocalArrival(now, off);
    CHECK(kid.Live()[0].place == Vec3{3, 1.5f, 4});
    CHECK_FALSE(Said(kid.Changes(), "center of mass"));
    Watcher adult = LocalArrival(now, off, true);
    CHECK(adult.Live()[0].place == Vec3{3, 2.0f, 4});
    Watcher d = LocalDeparture(now, off, true);
    CHECK(d.Live()[0].place == Vec3{3, 2.0f, 4});
}

TEST_CASE("warp fx com: a remote player keeps the game's point lift, with any lift or add") {
    CoopWarpFx::Settings s = CoopWarpFx::RealSettings();
    s.com_add = 0.2f;
    Watcher w;
    w.Configure(s);
    w.Step(1000, kScene, false, {One(2, {0, 0, 0}, true, false)}, std::nullopt);
    REQUIRE(Kinds(w) == std::vector<Kind>{Kind::arrive});
    CHECK(w.Live()[0].place == Vec3{0, 1.5f, 0});
    CHECK_FALSE(Said(w.Changes(), "center of mass"));
    Seen grown = One(3, {0, 0, 0}, true, false);
    grown.adult = true;
    Watcher a;
    a.Configure(s);
    a.Step(1000, kScene, false, {grown}, std::nullopt);
    REQUIRE(a.Live().size() == 1);
    CHECK(a.Live()[0].place == Vec3{0, 2.0f, 0});
    // LICHII_COOP_WARP_FX_LIFT (point_lift_*) still moves a remote player's point, and not her split seat's.
    CoopWarpFx::Settings lift = CoopWarpFx::RealSettings();
    lift.point_lift_child = lift.point_lift_adult = 0.0f;
    Watcher r;
    r.Configure(lift);
    r.Step(1000, kScene, false, {One(2, {0, 0, 0}, true, false)}, std::nullopt);
    CHECK(r.Live()[0].place == Vec3{0, 0, 0});
    std::uint64_t now = 0;
    Watcher l = LocalArrival(now, lift);
    CHECK(l.Live()[0].place == Vec3{3, 0.59f, 4});
}

TEST_CASE("warp fx com: other looks (Link's own effects, the Deku Nut flash) stay at the feet") {
    CoopWarpFx::Settings s = CoopWarpFx::DefaultSettings();
    s.child[0] = Look{"CoopWarpFx_Link", "FaroreWind_Warp", 1500, false};
    std::uint64_t now = 0;
    Watcher w = LocalArrival(now, s);
    REQUIRE(w.Live().size() == 1);
    CHECK(w.Live()[0].place == Vec3{3, 0, 4});
    CHECK_FALSE(Said(w.Changes(), "center of mass"));
    CoopWarpFx::Settings f = CoopWarpFx::DefaultSettings();
    f.child[0] = *CoopWarpFx::ParseLook("CoopWarpFx_Flash:Flash_01:2000");
    Watcher v = LocalArrival(now, f);
    CHECK(v.Live()[0].place == Vec3{3, 0, 4});
}

TEST_CASE("warp fx com: the heights per body and age sit on the hips, below every head and below the game's point") {
    using CoopWarpFx::Body;
    const CoopWarpFx::ComHeights h;
    CHECK(CoopWarpFx::ComHeight(h, Body::saria, false) == doctest::Approx(0.59f));
    CHECK(CoopWarpFx::ComHeight(h, Body::saria, true) == doctest::Approx(0.83f));
    CHECK(CoopWarpFx::ComHeight(h, Body::link, false) == doctest::Approx(0.57f));
    CHECK(CoopWarpFx::ComHeight(h, Body::link, true) == doctest::Approx(0.885f));
    // Every one within 2 cm of its dumped Spine_1 / Skl_Root, and under its dumped head bone (Head) and head top.
    struct Row { Body body; bool adult; float spine_1, head, top; };
    for (const Row& r : {Row{Body::link, false, 0.575f, 0.906f, 1.17f}, Row{Body::link, true, 0.885f, 1.402f, 1.69f},
                         Row{Body::saria, false, 0.590f, 0.933f, 1.10f}, Row{Body::saria, true, 0.832f, 1.318f, 1.52f}}) {
        const float c = CoopWarpFx::ComHeight(h, r.body, r.adult);
        CHECK(c == doctest::Approx(r.spine_1).epsilon(0.03));
        CHECK(c < r.head - 0.3f);
        CHECK(c < r.top / 2.0f + 0.1f);   // (about the middle of the body)
        CHECK(c > r.top / 2.0f - 0.1f);
    }
    const CoopWarpFx::Settings s = CoopWarpFx::RealSettings();
    CHECK(s.local_com);
    CHECK(s.com == h);
    CHECK(s.com_add == 0.0f);
    CHECK(CoopWarpFx::PointLiftFor(s, true, Body::saria, false) == doctest::Approx(0.59f));
    CHECK(CoopWarpFx::PointLiftFor(s, true, Body::link, true) == doctest::Approx(0.885f));
    CHECK(CoopWarpFx::PointLiftFor(s, false, Body::saria, false) == doctest::Approx(1.5f));
    CHECK(CoopWarpFx::PointLiftFor(s, false, Body::link, true) == doctest::Approx(2.0f));
    CoopWarpFx::Settings add = s;
    add.com_add = 0.1f;
    CHECK(CoopWarpFx::PointLiftFor(add, true, Body::saria, true) == doctest::Approx(0.93f));
    add.com_add = -0.5f;
    CHECK(CoopWarpFx::PointLiftFor(add, true, Body::saria, false) == doctest::Approx(0.09f));
    add.com = CoopWarpFx::ComHeights{0.1f, 0.1f, 0.1f, 0.1f};
    CHECK(CoopWarpFx::PointLiftFor(add, true, Body::link, false) == doctest::Approx(0.05f));   // (never under the floor)
    CoopWarpFx::Settings off = s;
    off.local_com = false;
    CHECK(CoopWarpFx::PointLiftFor(off, true, Body::saria, true) == doctest::Approx(2.0f));
}

TEST_CASE("warp fx com: a Link-bodied local seat uses Link's heights, and the seat mapping marks her Saria") {
    std::uint64_t now = 0;
    Watcher w;
    w.Configure(CoopWarpFx::RealSettings());
    now = 1000;
    Seen s = Local({3, 0, 4}, true, false, true);
    s.body = CoopWarpFx::Body::link;
    w.Step(now, kScene, false, {s}, std::nullopt);
    now += Watcher::kSceneSettleMs;
    w.Step(now, kScene, false, {s}, std::nullopt);
    REQUIRE(w.Live().size() == 1);
    CHECK(w.Live()[0].place == Vec3{3, 0.57f, 4});
    using CoopWarpFx::Masks;
    const CoopWarpFx::LocalSeat seat{kSaria, true, {1, 2, 3}, true};
    const Seen mapped = CoopWarpFx::SeenOfLocalSeat(seat, true, Masks{}, true);
    CHECK(mapped.local);
    CHECK(mapped.body == CoopWarpFx::Body::saria);
    CHECK(mapped.adult);
    const Seen plain = CoopWarpFx::SeenOfLocalSeat(seat, true, Masks{}, false);   // (LICHII_COOP_LOCAL_WARP_FX=0)
    CHECK_FALSE(plain.local);                                                     // (so no center of mass either)
}

TEST_CASE("warp fx com: the log line says the center of mass and its height") {
    std::uint64_t now = 0;
    Watcher w = LocalArrival(now, CoopWarpFx::RealSettings(), true);
    const auto lines = w.Changes();
    CHECK(Said(lines, "plays Farore_WarpMarker_Set at 3.000000 0.830000 4.000000"));
    CHECK(Said(lines, "(split, center of mass: 0.830000 m above the feet)"));
    // At a real world height (sak13: her feet at y 118.43) the line still says the height chosen, not a rounded sum.
    Watcher k;
    k.Configure(CoopWarpFx::RealSettings());
    Seen s = Local({-46.21f, 118.43f, 13.99f}, true, false, true);
    k.Step(1000, kScene, false, {s}, std::nullopt);
    k.Step(1000 + Watcher::kSceneSettleMs, kScene, false, {s}, std::nullopt);
    REQUIRE(k.Live().size() == 1);
    CHECK(k.Live()[0].place[1] == doctest::Approx(118.43f + 0.59f));
    CHECK(Said(k.Changes(), "(split, center of mass: 0.590000 m above the feet)"));
}

TEST_CASE("warp fx com: the switch and the add parse") {
    CHECK(CoopWarpFx::ComOn(nullptr));
    CHECK(CoopWarpFx::ComOn(""));
    CHECK(CoopWarpFx::ComOn("1"));
    CHECK_FALSE(CoopWarpFx::ComOn("0"));
    CHECK(CoopWarpFx::ParseComAdd("0.1") == std::optional<float>(0.1f));
    CHECK(CoopWarpFx::ParseComAdd("-0.5") == std::optional<float>(-0.5f));
    CHECK(CoopWarpFx::ParseComAdd("0.5") == std::optional<float>(0.5f));
    CHECK(CoopWarpFx::ParseComAdd("0") == std::optional<float>(0.0f));
    CHECK_FALSE(CoopWarpFx::ParseComAdd("0.51"));
    CHECK_FALSE(CoopWarpFx::ParseComAdd("-0.6"));
    CHECK_FALSE(CoopWarpFx::ParseComAdd(""));
    CHECK_FALSE(CoopWarpFx::ParseComAdd("0.1m"));
    CHECK_FALSE(CoopWarpFx::ParseComAdd("nan"));
    CHECK_FALSE(CoopWarpFx::ParseComAdd("inf"));
    const CoopWarpFx::Settings d = CoopWarpFx::SettingsFor("");
    CHECK(d.local_com);
    CHECK(d.com_add == 0.0f);
    CHECK(d.point_lift_child == 1.5f);   // (the game's lift is kept for everyone else)
    CHECK(d.point_lift_adult == 2.0f);
}

// --- rc2-linkwarpfx: Link gets the warp effect when split screen moves him (ChaoticSPARTAN1 2026-11-22) -------------------------

namespace {

using CoopWarpFx::LinkArrival;
using CoopWarpFx::LinkIn;
using CoopWarpFx::LinkSeatIn;
using CoopWarpFx::LinkWarp;

const std::string kOld = "KokiriForest_Child";
const std::string kNew = "LostWoods_Child";
constexpr std::uint8_t kSeat = 17;   // CoopLocalGame::LocalNumber(1)

LinkIn Frame(const std::optional<std::string>& scene, bool event, std::optional<Vec3> first, std::optional<Vec3> seat,
             std::uint64_t actor = 0x1000, bool link_seat = false, bool adult = false) {
    LinkIn in;
    in.scene = scene;
    in.event = event;
    in.first = first;
    in.adult = adult;
    LinkSeatIn s;
    s.number = kSeat;
    s.link = link_seat;
    s.actor = seat ? actor : 0;
    s.position = seat;
    in.seats.push_back(s);
    return in;
}

// One scene change: player 2 walks `p2_walk` m in the 700 ms before the event, the event lasts `event_ms` while
// player 1 moves `p1_event` m, a 1000 ms load, then player 1 stands in `to`. Returns every arrival, `now` after it.
std::vector<LinkArrival> SceneChange(LinkWarp& w, std::uint64_t& now, float p2_walk, std::uint64_t event_ms,
                                     float p1_event, const std::string& to = kNew, bool adult = false,
                                     std::uint64_t stand_ms = 1000, std::vector<std::string>* lines = nullptr) {
    std::vector<LinkArrival> all;
    const auto take = [&](std::vector<LinkArrival> got) { all.insert(all.end(), got.begin(), got.end()); };
    const Vec3 p1{0, 0, 0};
    now = 10000;
    for (int i = 0; i <= 7; ++i, now += 100) {   // (player 2 walks into the zone, player 1 stands)
        take(w.Step(now, Frame(kOld, false, p1, Vec3{10.0f + p2_walk * float(i) / 7.0f, 0, 0}, 0x1000, false, adult)));
    }
    const std::uint64_t start = now;
    for (; now <= start + event_ms; now += 50) {   // (the exit's event: player 2 is hidden at once, actor gone)
        const float f = event_ms ? float(now - start) / float(event_ms) : 1.0f;
        take(w.Step(now, Frame(kOld, true, Vec3{p1_event * f, 0, 0}, std::nullopt, 0, false, adult)));
    }
    for (const std::uint64_t end = now + 1000; now < end; now += 100) {   // (the load: player 1 not read)
        take(w.Step(now, Frame(std::nullopt, false, std::nullopt, std::nullopt, 0, false, adult)));
    }
    for (const std::uint64_t end = now + stand_ms; now < end; now += 50) {
        take(w.Step(now, Frame(to, false, Vec3{5, 1, 5}, std::nullopt, 0, false, adult)));
    }
    if (lines) *lines = w.Lines();
    return all;
}

}  // namespace

TEST_CASE("warp fx link: player 1 brought by player 2's loading zone gets one arrival once he stands in the new scene") {
    LinkWarp w;
    std::uint64_t now = 0;
    std::vector<std::string> lines;
    const auto got = SceneChange(w, now, 1.5f, 500, 0.0f, kNew, false, 1000, &lines);
    REQUIRE(got.size() == 1);
    CHECK(got[0].number == LinkWarp::kFirstNumber);
    CHECK_FALSE(got[0].adult);
    CHECK(got[0].position == Vec3{5, 1, 5});
    CHECK(Said(lines, "player 1 in LostWoods_Child: brought by another player's scene change"));
}

TEST_CASE("warp fx link: the arrival waits kSettleMs in the new scene, not shown during the load") {
    LinkWarp w;
    std::uint64_t now = 0;
    CHECK(SceneChange(w, now, 1.5f, 500, 0.0f, kNew, false, 350).empty());   // (350 ms standing: not yet)
    const auto got = w.Step(now + 50, Frame(kNew, false, Vec3{5, 1, 5}, std::nullopt, 0));   // (400 ms)
    REQUIRE(got.size() == 1);
    CHECK(w.Step(now + 100, Frame(kNew, false, Vec3{5, 1, 5}, std::nullopt, 0)).empty());   // (once)
}

TEST_CASE("warp fx link: player 1 took the zone himself (walked on in the event): no effect for him") {
    LinkWarp w;
    std::uint64_t now = 0;
    std::vector<std::string> lines;
    CHECK(SceneChange(w, now, 1.5f, 500, 0.8f, kNew, false, 1000, &lines).empty());
    CHECK(Said(lines, "not brought: player 1 was walked on in the event"));
}

TEST_CASE("warp fx link: the game's own warps give none: a long event (song, Farore's Wind), no event, same scene") {
    std::uint64_t now = 0;
    std::vector<std::string> lines;
    LinkWarp song;
    CHECK(SceneChange(song, now, 1.5f, 4000, 0.0f, kNew, false, 1000, &lines).empty());
    CHECK(Said(lines, "not brought: a long event before the load"));
    LinkWarp still;   // (nobody else walked just before: e.g. his own Farore's Wind return with her standing)
    CHECK(SceneChange(still, now, 0.0f, 500, 0.0f, kNew, false, 1000, &lines).empty());
    CHECK(Said(lines, "not brought: no other player walked just before the event"));
    LinkWarp same;    // (a void-out's reload of the same scene)
    CHECK(SceneChange(same, now, 1.5f, 500, 0.0f, kOld, false, 1000, &lines).empty());
    CHECK(lines.empty());
    LinkWarp menu;    // (a load with no event before it)
    now = 1000;
    for (int i = 0; i < 10; ++i, now += 100) menu.Step(now, Frame(kOld, false, Vec3{0, 0, 0}, Vec3{float(i), 0, 0}));
    for (int i = 0; i < 10; ++i, now += 100) menu.Step(now, Frame(std::nullopt, false, std::nullopt, std::nullopt));
    std::vector<LinkArrival> got;
    for (int i = 0; i < 30; ++i, now += 100) {
        auto g = menu.Step(now, Frame(kNew, false, Vec3{0, 0, 0}, std::nullopt));
        got.insert(got.end(), g.begin(), g.end());
    }
    CHECK(got.empty());
    CHECK(Said(menu.Lines(), "not brought: no event before the load"));
}

TEST_CASE("warp fx link: an entrance event in the new scene holds the arrival until he stands, and kWaitMs gives up") {
    LinkWarp w;
    std::uint64_t now = 0;
    CHECK(SceneChange(w, now, 1.5f, 500, 0.0f, kNew, false, 0).empty());
    for (const std::uint64_t end = now + 2000; now < end; now += 50) {   // (the game's entrance walk: an event)
        CHECK(w.Step(now, Frame(kNew, true, Vec3{5, 1, 5}, std::nullopt, 0)).empty());
    }
    std::vector<LinkArrival> got;
    for (const std::uint64_t end = now + 1000; now < end; now += 50) {
        auto g = w.Step(now, Frame(kNew, false, Vec3{6, 1, 5}, std::nullopt, 0));
        got.insert(got.end(), g.begin(), g.end());
    }
    REQUIRE(got.size() == 1);
    CHECK(got[0].position == Vec3{6, 1, 5});
    LinkWarp late;
    CHECK(SceneChange(late, now, 1.5f, 500, 0.0f, kNew, false, 0).empty());
    got.clear();
    for (const std::uint64_t end = now + LinkWarp::kWaitMs + 1000; now < end; now += 50) {
        auto g = late.Step(now, Frame(kNew, true, Vec3{5, 1, 5}, std::nullopt, 0));
        got.insert(got.end(), g.begin(), g.end());
    }
    for (int i = 0; i < 20; ++i, now += 50) {
        auto g = late.Step(now, Frame(kNew, false, Vec3{5, 1, 5}, std::nullopt, 0));
        got.insert(got.end(), g.begin(), g.end());
    }
    CHECK(got.empty());
    CHECK(Said(late.Lines(), "player 1's arrival not shown"));
}

TEST_CASE("warp fx link: a seat that plays Link gets an arrival each time split makes its Player, a Saria seat never") {
    LinkWarp w;
    std::uint64_t now = 1000;
    const Vec3 p1{0, 0, 0};
    CHECK(w.Step(now, Frame(kOld, false, p1, std::nullopt, 0, true)).empty());   // (not made yet)
    now += 50;
    auto got = w.Step(now, Frame(kOld, false, p1, Vec3{1, 0, 0}, 0xA000, true));   // (its join: made beside player 1)
    REQUIRE(got.size() == 1);
    CHECK(got[0].number == kSeat);
    CHECK(got[0].position == Vec3{1, 0, 0});
    for (int i = 0; i < 10; ++i) CHECK(w.Step(now += 50, Frame(kOld, false, p1, Vec3{1.0f + float(i), 0, 0}, 0xA000, true)).empty());
    CHECK(w.Step(now += 50, Frame(kOld, false, p1, std::nullopt, 0, true)).empty());   // (hidden for a cutscene)
    got = w.Step(now += 50, Frame(kOld, false, p1, Vec3{1, 0, 1}, 0xB000, true));      // (back beside player 1)
    REQUIRE(got.size() == 1);
    CHECK(got[0].position == Vec3{1, 0, 1});
    // A Saria seat's Player made: none (her puppet has its own arrival).
    LinkWarp s;
    CHECK(s.Step(now, Frame(kOld, false, p1, Vec3{1, 0, 0}, 0xC000, false)).empty());
    // The pick turning to Link with the same Player: not made anew, none.
    CHECK(s.Step(now + 50, Frame(kOld, false, p1, Vec3{1, 0, 0}, 0xC000, true)).empty());
    // Made while player 1 is not read: it waits for him, then plays once.
    LinkWarp l;
    CHECK(l.Step(now, Frame(std::nullopt, false, std::nullopt, Vec3{2, 0, 0}, 0xD000, true)).empty());
    got = l.Step(now + 50, Frame(kOld, false, p1, Vec3{2, 0, 0}, 0xD000, true));
    REQUIRE(got.size() == 1);
    CHECK(l.Step(now + 100, Frame(kOld, false, p1, Vec3{2, 0, 0}, 0xD000, true)).empty());
}

TEST_CASE("warp fx link: the watcher makes his arrival at his center of mass, kid 0.57 m and adult 0.885 m") {
    for (const bool adult : {false, true}) {
        Watcher w;
        w.Configure(CoopWarpFx::RealSettings());
        REQUIRE(w.LinkArrive({LinkWarp::kFirstNumber, adult, Vec3{3, 10, 4}, "test"}, 5000, std::nullopt));
        REQUIRE(w.Live().size() == 1);
        const Fx& f = w.Live()[0];
        CHECK(f.number == LinkWarp::kFirstNumber);
        CHECK(f.kind == Kind::arrive);
        CHECK(f.position == Vec3{3, 10, 4});
        CHECK(f.place[1] == doctest::Approx(10.0f + (adult ? 0.885f : 0.57f)));
        CHECK(Said(w.Changes(), adult ? "(split, center of mass: 0.885000 m above the feet)"
                                      : "(split, center of mass: 0.570000 m above the feet)"));
    }
}

TEST_CASE("warp fx link: his arrival is Saria's own: the same look, key, keep and life, only the height differs") {
    for (const bool adult : {false, true}) {
        std::uint64_t now = 0;
        Watcher s = LocalArrival(now, CoopWarpFx::RealSettings(), adult);
        REQUIRE(s.Live().size() == 1);
        Watcher l;
        l.Configure(CoopWarpFx::RealSettings());
        REQUIRE(l.LinkArrive({LinkWarp::kFirstNumber, adult, Vec3{3, 0, 4}, "test"}, now, std::nullopt));
        REQUIRE(l.Live().size() == 1);
        const Fx& a = s.Live()[0];
        const Fx& b = l.Live()[0];
        CHECK(a.look.actor == b.look.actor);
        CHECK(a.look.key == b.look.key);
        CHECK(b.look.key == "Farore_WarpMarker_Set");
        CHECK(a.look.life_ms == b.look.life_ms);
        CHECK(a.look.real == b.look.real);
        CHECK(a.keep_ms == b.keep_ms);
        CHECK(b.keep_ms == 700);
        CHECK(a.until_ms == b.until_ms);
        CHECK(a.position == b.position);
        CHECK(a.place[1] == doctest::Approx(adult ? 0.83f : 0.59f));
        CHECK(b.place[1] == doctest::Approx(adult ? 0.885f : 0.57f));
        // The gentle keep: gone keep_ms after the director played it.
        l.Started(b.key, now + 50);
        CHECK(l.Live()[0].until_ms == now + 50 + 700);
    }
}

TEST_CASE("warp fx link: one arrival per Link per kGapMs, kept apart from the puppets' players, gone with Reset") {
    Watcher w;
    w.Configure(CoopWarpFx::RealSettings());
    w.Step(4000, kScene, false, {}, std::nullopt);   // (our scene known: a scene change clears every carrier)
    CHECK(w.LinkArrive({LinkWarp::kFirstNumber, false, Vec3{0, 0, 0}, "a"}, 5000, std::nullopt));
    CHECK_FALSE(w.LinkArrive({LinkWarp::kFirstNumber, false, Vec3{0, 0, 0}, "b"}, 5000 + Watcher::kGapMs - 1, std::nullopt));
    CHECK(w.LinkArrive({kSeat, false, Vec3{1, 0, 0}, "c"}, 5000, std::nullopt));   // (another Link: its own gap)
    // A puppet step with nobody seen leaves the Links' effects alone and asks nothing for them.
    w.Step(5100, kScene, false, {}, std::nullopt);
    CHECK(w.Live().size() == 2);
    CHECK_FALSE(w.HoldHidden(LinkWarp::kFirstNumber, 5100));   // (no hold: a Link is always drawn)
    CHECK_FALSE(w.LinkArrive({kSeat, false, Vec3{0, 0, 0}, "far"}, 9000, Vec3{100, 0, 0}));   // (nobody near sees it)
    w.Reset();
    CHECK(w.Live().empty());
    CHECK(w.LinkArrive({LinkWarp::kFirstNumber, false, Vec3{0, 0, 0}, "d"}, 5000, std::nullopt));
    CoopWarpFx::Settings off = CoopWarpFx::RealSettings();
    off.on = false;
    Watcher o;
    o.Configure(off);
    CHECK_FALSE(o.LinkArrive({LinkWarp::kFirstNumber, false, Vec3{0, 0, 0}, "off"}, 5000, std::nullopt));
}

TEST_CASE("warp fx link: LocalFrame keeps the Links through a load only with seats and both switches on") {
    CHECK(CoopWarpFx::LinkKeepThroughNone(true, true, true, true));
    CHECK_FALSE(CoopWarpFx::LinkKeepThroughNone(false, true, true, true));   // (Frame, the online path)
    CHECK_FALSE(CoopWarpFx::LinkKeepThroughNone(true, false, true, true));   // (the seats are gone)
    CHECK_FALSE(CoopWarpFx::LinkKeepThroughNone(true, true, false, true));   // (LICHII_COOP_LOCAL_WARP_FX_LINK=0)
    CHECK_FALSE(CoopWarpFx::LinkKeepThroughNone(true, true, true, false));   // (LICHII_COOP_LOCAL_WARP_FX=0)
}

namespace {

// The glue's own load: while player 1 is not read the route is none, and Run either feeds LinkWarp LinkIn{} (kept)
// or resets it. Player 2 (a Link seat when `link_seat`, same actor all along) walks into the zone, a 500 ms event,
// a 1000 ms load, then 1000 ms in the new scene with player 2 beside player 1 again (her Player kept, same actor).
std::vector<LinkArrival> GlueLoad(LinkWarp& w, bool keep, bool link_seat, std::vector<std::string>* lines) {
    std::vector<LinkArrival> all;
    const auto take = [&](std::vector<LinkArrival> got) { all.insert(all.end(), got.begin(), got.end()); };
    const Vec3 p1{0, 0, 0};
    std::uint64_t now = 10000;
    for (int i = 0; i <= 7; ++i, now += 100) {
        take(w.Step(now, Frame(kOld, false, p1, Vec3{10.0f + 1.5f * float(i) / 7.0f, 0, 0}, 0xA000, link_seat)));
    }
    for (const std::uint64_t start = now; now <= start + 500; now += 50) {
        take(w.Step(now, Frame(kOld, true, p1, Vec3{11.5f, 0, 0}, 0xA000, link_seat)));
    }
    std::vector<std::string> said = w.Lines();
    for (const std::uint64_t end = now + 1000; now < end; now += 100) {
        if (keep) {
            take(w.Step(now, LinkIn{}));
        } else {
            w.Reset();
        }
    }
    for (const std::uint64_t end = now + 1000; now < end; now += 50) {
        take(w.Step(now, Frame(kNew, false, Vec3{5, 1, 5}, Vec3{6, 1, 5}, 0xA000, link_seat)));
    }
    for (auto& l : w.Lines()) said.push_back(std::move(l));
    if (lines) *lines = std::move(said);
    return all;
}

}  // namespace

TEST_CASE("warp fx link: kept through the glue's load (route none), player 1 gets his decision line and one arrival") {
    LinkWarp kept;
    std::vector<std::string> lines;
    const auto got = GlueLoad(kept, CoopWarpFx::LinkKeepThroughNone(true, true, true, true), false, &lines);
    REQUIRE(got.size() == 1);
    CHECK(got[0].number == LinkWarp::kFirstNumber);
    CHECK(got[0].position == Vec3{5, 1, 5});
    CHECK(Said(lines, "player 1 in LostWoods_Child: brought by another player's scene change"));
    // The old glue (reset at every route-none frame): no decision line and no arrival, ever.
    LinkWarp reset;
    std::vector<std::string> none;
    CHECK(GlueLoad(reset, false, false, &none).empty());
    CHECK_FALSE(Said(none, "player 1 in LostWoods_Child"));
}

TEST_CASE("warp fx link: an unchanged Link seat gets no arrival after the glue's load, only player 1 does") {
    LinkWarp kept;
    // (its join: made once, before the load)
    const auto got = GlueLoad(kept, true, true, nullptr);
    REQUIRE(got.size() == 2);
    CHECK(got[0].number == kSeat);                    // (its join, the first frame)
    CHECK(got[1].number == LinkWarp::kFirstNumber);   // (player 1 brought; no second P17 for the same actor)
    // The old glue: the reset forgot its actor, so the same Player got a false "made" arrival after the load.
    LinkWarp reset;
    const auto old = GlueLoad(reset, false, true, nullptr);
    REQUIRE(old.size() == 2);
    CHECK(old[1].number == kSeat);
}

TEST_CASE("warp fx link: the switch parses, unset or 1 on, 0 off") {
    CHECK(CoopWarpFx::LinkOn(nullptr));
    CHECK(CoopWarpFx::LinkOn(""));
    CHECK(CoopWarpFx::LinkOn("1"));
    CHECK_FALSE(CoopWarpFx::LinkOn("0"));
}
