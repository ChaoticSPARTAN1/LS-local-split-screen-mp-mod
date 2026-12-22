// Tests for split screen's moments (lichii/hook/coop_local_moments.h and its wiring in coop_local_game.cpp): the
// game's own moments take the whole picture, doors take both, an extra player's own talk, and its respawn.
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_game.h"
#include "coop_local_pickup.h"
#include "coop_local_moments.h"
#include "coop_local_view.h"

using CoopLocalMoments::In;
using CoopLocalMoments::Out;
using CoopLocalMoments::Switches;
using CoopLocalMoments::Watch;
using CoopLocalMoments::Why;

namespace {

In Playing(std::string_view scene = "KokiriForest") {
    In in;
    in.views = true;
    in.game = true;
    in.scene = scene;
    in.first = std::array<float, 3>{10.0f, 0.0f, 20.0f};
    return in;
}

Switches Settle(int frames) {
    Switches s;
    s.settle = frames;
    return s;
}

// Guest memory, byte by byte; anything never set is unmapped.
struct Bytes {
    std::map<std::uint64_t, std::uint8_t> bytes;
    void Put(std::uint64_t a, const void* in, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) bytes[a + i] = static_cast<const std::uint8_t*>(in)[i];
    }
    template <class T> void Set(std::uint64_t a, T v) { Put(a, &v, sizeof v); }
    template <class T> T Get(std::uint64_t a) const {
        T v{};
        for (std::size_t i = 0; i < sizeof v; i++) reinterpret_cast<std::uint8_t*>(&v)[i] = bytes.at(a + i);
        return v;
    }
    bool Read(std::uint64_t a, void* out, std::size_t n) const {
        for (std::size_t i = 0; i < n; i++) {
            const auto it = bytes.find(a + i);
            if (it == bytes.end()) return false;
            static_cast<std::uint8_t*>(out)[i] = it->second;
        }
        return true;
    }
    CoopLocalMoments::Read Reader() const {
        return [this](std::uint64_t a, void* out, std::size_t n) { return Read(a, out, n); };
    }
    // An actor whose Life component is `component`, with its own entries (or `entry` given: a shared one).
    void Actor(std::uint64_t actor, std::uint64_t component, std::int32_t life, std::int32_t most,
               std::uint64_t entry = 0) {
        namespace a = CoopLocalMoments::addr;
        const std::uint64_t table = actor + 0x10000;
        if (entry == 0) entry = component + 0x20000;
        const std::uint64_t max = component + 0x30000;
        Set<std::uint64_t>(actor + a::kActorComponents, table);
        Set<std::uint64_t>(table + a::kComponentLife, component);
        Set<std::uint64_t>(component + a::kLifeValue, entry);
        Set<std::uint64_t>(component + a::kLifeMax, max);
        Set<std::int32_t>(entry + a::kEntryValue, life);
        Set<std::int32_t>(max + a::kEntryValue, most);
    }
};

}  // namespace

TEST_CASE("local moments: the switches come from the environment, all on, and moments off turns every part off") {
    const auto with = [](std::map<std::string, std::string> env) {
        return Switches::FromEnv([env](const char* n) -> const char* {
            const auto it = env.find(n);
            return it == env.end() ? nullptr : it->second.c_str();
        });
    };
    const Switches d = with({});
    CHECK(d.on);
    CHECK(d.loads);
    CHECK(d.hold);
    CHECK(d.talk);
    CHECK(d.respawn);
    CHECK(d.settle == 20);
    CHECK_FALSE(with({{"LICHII_COOP_LOCAL_MOMENTS_LOAD", "0"}}).loads);
    CHECK(with({{"LICHII_COOP_LOCAL_MOMENTS_LOAD", "0"}}).hold);
    CHECK_FALSE(with({{"LICHII_COOP_LOCAL_P2_HOLD", "0"}}).hold);
    CHECK_FALSE(with({{"LICHII_COOP_LOCAL_P2_TALK", "0"}}).talk);
    CHECK_FALSE(with({{"LICHII_COOP_LOCAL_P2_RESPAWN", "0"}}).respawn);
    CHECK(with({{"LICHII_COOP_LOCAL_P2_RESPAWN", "1"}}).respawn);
    CHECK(with({{"LICHII_COOP_LOCAL_SETTLE", "45"}}).settle == 45);
    CHECK(with({{"LICHII_COOP_LOCAL_SETTLE", "0"}}).settle == 0);
    CHECK(with({{"LICHII_COOP_LOCAL_SETTLE", "301"}}).settle == 20);
    CHECK(with({{"LICHII_COOP_LOCAL_SETTLE", "-3"}}).settle == 20);
    CHECK(with({{"LICHII_COOP_LOCAL_SETTLE", "9x"}}).settle == 20);
    const Switches off = with({{"LICHII_COOP_LOCAL_MOMENTS", "0"}});
    CHECK_FALSE(off.on);
    CHECK_FALSE(off.loads);
    CHECK_FALSE(off.hold);
    CHECK_FALSE(off.talk);
    CHECK_FALSE(off.respawn);
}

TEST_CASE("local moments: menus and events make the views whole for those frames only, then split at once") {
    Watch w(Settle(10));
    CHECK_FALSE(w.Step(Playing()).whole);
    In menu = Playing();
    menu.menu = true;
    Out o = w.Step(menu);
    CHECK(o.whole);
    CHECK(o.why == Why::menu);
    CHECK_FALSE(w.Step(Playing()).whole);
    In event = Playing();
    event.event = true;
    o = w.Step(event);
    CHECK(o.whole);
    CHECK(o.why == Why::event);
    o = w.Step(Playing());
    CHECK_FALSE(o.whole);
    CHECK(o.why == Why::split);
    CHECK_FALSE(o.hold);
}

TEST_CASE("local moments: the title, a load and no Link are whole, then the split waits for the settle frames") {
    Watch w(Settle(3));
    In title = Playing("");
    title.game = false;
    title.first.reset();
    Out o = w.Step(title);
    CHECK(o.whole);
    CHECK(o.why == Why::no_link);
    In loading = Playing();
    loading.loading = true;
    o = w.Step(loading);
    CHECK(o.why == Why::load);
    CHECK_FALSE(o.scene_changed);   // (the first scene known is not a change)
    for (int i = 0; i < 3; i++) {
        o = w.Step(Playing());
        CHECK(o.whole);
        CHECK(o.why == Why::settle);
    }
    o = w.Step(Playing());
    CHECK_FALSE(o.whole);
    // A menu during the settle does not start it again; a load does.
    w.Step(loading);
    In menu = Playing();
    menu.menu = true;
    CHECK(w.Step(menu).why == Why::menu);
    CHECK(w.Step(Playing()).why == Why::settle);
    CHECK(w.Step(Playing()).why == Why::settle);
    CHECK(w.Step(Playing()).why == Why::settle);
    CHECK_FALSE(w.Step(Playing()).whole);
}

TEST_CASE("local moments: doors take both, a new scene holds the extra players until player 1 stands there") {
    Switches s = Settle(6);
    Watch w(s);
    w.Step(Playing("KokiriForest"));
    for (int i = 0; i < 6; i++) w.Step(Playing("KokiriForest"));
    CHECK_FALSE(w.Step(Playing("KokiriForest")).whole);
    In arrive = Playing("LostWoods");
    Out o = w.Step(arrive);
    CHECK(o.scene_changed);
    CHECK(o.hold);
    CHECK(o.whole);
    CHECK(o.why == Why::scene);
    CHECK(w.Scene() == "LostWoods");
    // Still for 5 frames, then a jump (the place the load gave first): the count starts again.
    for (int i = 0; i < 5; i++) CHECK(w.Step(arrive).hold);
    In jumped = arrive;
    jumped.first = std::array<float, 3>{300.0f, 5.0f, -40.0f};
    CHECK(w.Step(jumped).hold);
    for (int i = 0; i < 5; i++) CHECK(w.Step(jumped).hold);
    o = w.Step(jumped);
    CHECK_FALSE(o.hold);
    CHECK(o.why == Why::settle);   // (then the settle frames, as after any load)
    // Walking in slowly counts as standing there.
    o = w.Step(Playing("Kakariko"));
    REQUIRE(o.hold);
    In walk = Playing("Kakariko");
    for (int i = 0; i < 6; i++) {
        (*walk.first)[0] += 0.2f;
        w.Step(walk);
    }
    CHECK_FALSE(w.Step(walk).hold);
    // No hold with its switch off (the picture still waits).
    s.hold = false;
    Watch nohold(s);
    nohold.Step(Playing("A"));
    o = nohold.Step(Playing("B"));
    CHECK(o.scene_changed);
    CHECK_FALSE(o.hold);
}

TEST_CASE("local moments: a joining or hidden extra player and player 1 down are whole, no split wanted is never whole") {
    Watch w(Settle(2));
    In joining = Playing();
    joining.players_live = false;
    Out o = w.Step(joining);
    CHECK(o.whole);
    CHECK(o.why == Why::joining);
    CHECK(w.Step(Playing()).why == Why::settle);
    CHECK(w.Step(Playing()).why == Why::settle);
    CHECK_FALSE(w.Step(Playing()).whole);
    In down = Playing();
    down.p1_down = true;
    CHECK(w.Step(down).why == Why::p1_down);
    In solo = Playing();
    solo.views = false;
    solo.menu = solo.event = solo.loading = true;
    solo.game = false;
    o = w.Step(solo);
    CHECK_FALSE(o.whole);
    CHECK(o.why == Why::split);
    // (the split starts at once when it is turned on: nothing to settle)
    CHECK_FALSE(w.Step(Playing()).whole);
}

TEST_CASE("local moments: switched off, only menus and events are whole, as before") {
    Switches s;
    s.on = false, s.loads = false, s.hold = false;
    Watch w(s);
    In title = Playing("");
    title.game = false;
    CHECK_FALSE(w.Step(title).whole);
    In loading = Playing("A");
    loading.loading = true;
    loading.players_live = false;
    loading.p1_down = true;
    CHECK_FALSE(w.Step(loading).whole);
    const Out o = w.Step(Playing("B"));
    CHECK(o.scene_changed);
    CHECK_FALSE(o.hold);
    CHECK_FALSE(o.whole);
    In menu = Playing("B");
    menu.menu = true;
    CHECK(w.Step(menu).why == Why::menu);
    In event = Playing("B");
    event.event = true;
    CHECK(w.Step(event).why == Why::event);
    CHECK_FALSE(w.Step(Playing("B")).whole);
    // Loads off alone: no settle, no joining wait, no hold.
    Switches l;
    l.loads = false;
    Watch w2(l);
    CHECK_FALSE(w2.Step(title).whole);
    w2.Step(Playing("A"));
    CHECK_FALSE(w2.Step(Playing("B")).hold);
}

TEST_CASE("local moments: an event an extra player started does not hide it, any other one does") {
    CoopLocalMoments::Starter s;
    int talker = 0;
    const auto ask = [&] { return talker; };
    s.Step(false, ask);
    CHECK_FALSE(s.Hides(1));
    talker = 1;   // (player 2 pressed A at the sign)
    s.Step(true, ask);
    CHECK(s.Who() == 1);
    CHECK_FALSE(s.Hides(1));
    CHECK(s.Hides(2));
    talker = 0;   // (asked only when the event begins)
    s.Step(true, ask);
    CHECK_FALSE(s.Hides(1));
    s.Step(false, ask);
    CHECK_FALSE(s.Hides(1));
    CHECK(s.Who() == 0);
    s.Step(true, ask);   // (player 1's talk, or a cutscene nobody pressed for)
    CHECK(s.Hides(1));
    s.Step(false, ask);
    CoopLocalMoments::Starter off(false);
    talker = 1;
    off.Step(true, ask);
    CHECK(off.Hides(1));
}

TEST_CASE("local moments: a Player's life is read through its Life component, nothing when a part is missing") {
    Bytes m;
    m.Actor(0x5000000, 0x6000000, 12, 24);
    const auto l = CoopLocalMoments::LifeOf(m.Reader(), 0x5000000);
    REQUIRE(l);
    CHECK(l->component == 0x6000000);
    CHECK(l->entry == 0x6020000);
    CHECK(l->life == 12);
    CHECK(l->most == 24);
    CHECK_FALSE(CoopLocalMoments::LifeOf(m.Reader(), 0));
    CHECK_FALSE(CoopLocalMoments::LifeOf(m.Reader(), 0x7000000));
    CHECK_FALSE(CoopLocalMoments::LifeOf({}, 0x5000000));
    m.Actor(0x5100000, 0x6100000, 30, 24);   // (more than the most: not a life)
    CHECK_FALSE(CoopLocalMoments::LifeOf(m.Reader(), 0x5100000));
    m.Actor(0x5200000, 0x6200000, 4, 0);
    CHECK_FALSE(CoopLocalMoments::LifeOf(m.Reader(), 0x5200000));
}

TEST_CASE("local moments: the guard holds back an extra player's last quarter heart only, and says so once") {
    CoopLocalMoments::Guard g;
    CHECK(g.Step(0x6000000, 4, 8) == 8);   // (nobody guarded)
    g.Set(1, 0x6000000);
    CHECK(g.Whose(0x6000000) == 1);
    CHECK(g.Whose(0) == 0);
    CHECK(g.Whose(0x6100000) == 0);
    CHECK(g.Step(0x6000000, 12, 4) == 4);    // (not lethal)
    CHECK(g.Step(0x6000000, 12, -8) == -8);  // (healing)
    CHECK_FALSE(g.TakeLethal(1));
    CHECK(g.Step(0x6000000, 4, 8) == 3);     // (lethal: one quarter left)
    CHECK(g.Step(0x6000000, 1, 2) == 0);     // (and again in the same frame: nothing)
    CHECK(g.TakeLethal(1));
    CHECK_FALSE(g.TakeLethal(1));
    CHECK(g.Step(0x6100000, 4, 8) == 8);     // (player 1's or anyone else's: the game's)
    CHECK_FALSE(g.TakeLethal(0));
    CHECK_FALSE(g.TakeLethal(4));
    g.Set(1, 0);
    CHECK(g.Step(0x6000000, 4, 8) == 8);
}

TEST_CASE("local moments: an extra player down hides, is made again beside player 1 and gets its full hearts") {
    using CoopLocalMoments::Respawn;
    Bytes m;
    m.Actor(0x5000000, 0x6000000, 1, 24);
    Respawn r;
    Respawn::In in;
    in.on = true;
    in.actor = 0x5000000;
    in.life = CoopLocalMoments::LifeOf(m.Reader(), in.actor);
    in.first_entry = 0x9990000;
    Respawn::Out o = r.Step(in);
    CHECK(o.guard == 0x6000000);
    CHECK_FALSE(o.hidden);
    CHECK_FALSE(o.shared);
    in.lethal = true;
    in.now_s = 10.0;
    o = r.Step(in);
    CHECK(o.down);
    CHECK(o.hidden);
    CHECK(o.guard == 0);
    in.lethal = false;
    in.now_s = 10.5;
    CHECK(r.Step(in).hidden);   // (still there)
    in.actor = 0;               // (deleted by the Director)
    in.life.reset();
    in.now_s = 11.0;
    CHECK(r.Step(in).hidden);   // (not long enough yet)
    in.now_s = 11.6;
    o = r.Step(in);
    CHECK_FALSE(o.hidden);      // (made again)
    CHECK(r.Now() == Respawn::Phase::back);
    CHECK_FALSE(r.Step(in).arrive);   // (not live yet)
    m.Actor(0x5800000, 0x6800000, 8, 24);
    in.actor = 0x5800000;
    in.life = CoopLocalMoments::LifeOf(m.Reader(), in.actor);
    o = r.Step(in);
    CHECK(o.arrive);
    REQUIRE(o.write);
    CHECK(*o.write == 24);
    CHECK(r.Now() == Respawn::Phase::up);
    CHECK(r.Step(in).guard == 0x6800000);
    // A life read as 0 (no lethal seen) is down too; never seen deleted: made again after kGoneWaitS.
    in.life->life = 0;
    in.now_s = 20.0;
    CHECK(r.Step(in).down);
    in.now_s = 20.0 + CoopLocalMoments::kGoneWaitS - 0.1;
    CHECK(r.Step(in).hidden);
    in.now_s = 20.0 + CoopLocalMoments::kGoneWaitS;
    CHECK_FALSE(r.Step(in).hidden);
    // Switched off: nothing guarded, back to up.
    in.on = false;
    o = r.Step(in);
    CHECK(o.guard == 0);
    CHECK_FALSE(o.hidden);
    CHECK(r.Now() == Respawn::Phase::up);
}

TEST_CASE("local moments: shared hearts (player 1's life entry) are never held back, and a respawn waits at most so long") {
    using CoopLocalMoments::Respawn;
    Bytes m;
    m.Actor(0x5000000, 0x6000000, 4, 24, 0x7770000);
    Respawn r;
    Respawn::In in;
    in.on = true;
    in.actor = 0x5000000;
    in.life = CoopLocalMoments::LifeOf(m.Reader(), in.actor);
    in.first_entry = 0x7770000;
    Respawn::Out o = r.Step(in);
    CHECK(o.shared);
    CHECK(o.guard == 0);
    in.life->life = 0;
    CHECK_FALSE(r.Step(in).down);
    // Own hearts, down, made again, but never live: back to up after kBackWaitS with nothing written.
    in.first_entry = 0;
    in.life->life = 0;
    in.now_s = 1.0;
    CHECK(r.Step(in).down);
    in.actor = 0;
    in.life.reset();
    in.now_s = 3.0;
    r.Step(in);
    REQUIRE(r.Now() == Respawn::Phase::back);
    in.now_s = 3.0 + CoopLocalMoments::kBackWaitS;
    o = r.Step(in);
    CHECK_FALSE(o.write);
    CHECK_FALSE(o.arrive);
    CHECK(r.Now() == Respawn::Phase::up);
}

// ---- The wiring in CoopLocalGame::Game -------------------------------------------------------------------------

namespace {

constexpr std::uint64_t kBase = 0x80020000;
constexpr std::uint64_t kRendererAt = 0x9000000;
constexpr std::uint64_t kArray = 0x9100000;
constexpr std::uint64_t kLayer = 0x9200000;
constexpr std::uint64_t kProjection = 0x9300000;
constexpr std::uint64_t kP2 = 0x5000000, kP2Life = 0x6000000;
constexpr std::uint64_t kP1 = 0x5400000, kP1Life = 0x6400000;

struct Split {
    Bytes m;
    std::vector<CoopLocalGame::Pad> pads{{1, 12, "Pad B", 0}};
    std::vector<CoopPuppet::Director::SlotView> slots;
    std::vector<std::string> log;
    CoopLocalGame::Deps::GameNow now{false, "KokiriForest", kP1};

    Split() {
        m.Set<std::uint64_t>(kBase + CoopLocalView::kRenderer, kRendererAt);
        m.Set<std::uint32_t>(kRendererAt + CoopLocalView::kLayerCount, 32);
        m.Set<std::uint64_t>(kRendererAt + CoopLocalView::kLayerArray, kArray);
        m.Set<std::uint64_t>(kArray, kLayer);
        m.Set(kLayer + CoopLocalView::kLayerRect, CoopLocalView::Rect{0, 0, 1280, 720});
        m.Set<std::uint64_t>(kLayer + CoopLocalView::kLayerProjection, kProjection);
        m.Set<std::uint8_t>(kProjection + CoopLocalView::kProjectionDirty, 0);
        m.Set<float>(kProjection + CoopLocalView::kProjectionRatio, 1280.0f / 720.0f);
        m.Actor(kP2, kP2Life, 12, 12);
        m.Actor(kP1, kP1Life, 12, 12);
    }
    CoopLocalGame::Deps Deps() {
        CoopLocalGame::Deps d;
        d.pads = [this] { return pads; };
        d.take = [this](int slot, std::uint32_t serial, int npad) {
            for (auto& p : pads)
                if (p.slot == slot && p.serial == serial) return p.npad = npad, true;
            return false;
        };
        d.wraps = [] { return true; };
        d.slots = [this] { return slots; };
        d.main_base = [] { return kBase; };
        d.read = [this](std::uint64_t a, void* out, std::size_t n) { return m.Read(a, out, n); };
        d.write = [this](std::uint64_t a, const void* in, std::size_t n) {
            if (!m.Read(a, std::vector<std::uint8_t>(n).data(), n)) return false;
            m.Put(a, in, n);
            return true;
        };
        d.log = [this](const std::string& line) { log.push_back(line); };
        d.game_now = [this] { return now; };
        return d;
    }
    void Live(std::uint64_t actor) {
        slots.clear();
        if (actor == 0) return;
        CoopPuppet::Director::SlotView s;
        s.number = CoopLocalGame::LocalNumber(1);
        s.phase = CoopPuppet::Phase::live;
        s.actor = actor;
        slots.push_back(s);
    }
    float RectW() const { return m.Get<CoopLocalView::Rect>(kLayer + CoopLocalView::kLayerRect).W(); }
};

CoopLocalGame::Facts At(float x) {
    CoopLocalGame::Facts f;
    f.game = true;
    f.position = CoopPuppet::Vec3{x, 0.0f, 20.0f};
    return f;
}

CoopLocal::Status TwoPlayers() {
    CoopLocal::Status s;
    s.state = CoopLocal::State::On;
    s.players = 2;
    s.seat[1].device = 1;
    return s;
}

std::size_t Targets(const CoopLocalGame::Game& game) {
    CoopPuppet::Input input;
    game.AddTargets(input);
    return input.targets.size();
}

}  // namespace

TEST_CASE("local moments game: split once player 2 is live and settled, whole for a load or no Link, held after a door") {
    Split w;
    CoopLocalGame::Game game(w.Deps());
    game.See(At(10.0f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(TwoPlayers());
    game.See(At(10.0f));
    CHECK(game.MomentsNow().why == Why::joining);
    CHECK_FALSE(game.SplitNow());
    CHECK(w.RectW() == doctest::Approx(1280.0f));
    CHECK(Targets(game) == 1);   // (being made)
    w.Live(kP2);
    for (int i = 0; i < 20; i++) game.See(At(10.0f));
    CHECK(game.MomentsNow().why == Why::settle);
    game.See(At(10.0f));
    CHECK(game.MomentsNow().why == Why::split);
    CHECK(game.SplitNow());
    CHECK(w.RectW() == doctest::Approx(640.0f));
    // The scene loads: whole, the extra player's target kept (the game's own scene change deletes it).
    w.now.loading = true;
    game.See(At(10.0f));
    CHECK(game.MomentsNow().why == Why::load);
    CHECK_FALSE(game.SplitNow());
    CHECK(w.RectW() == doctest::Approx(1280.0f));
    CHECK(Targets(game) == 1);
    // No Link to read mid-load: still whole.
    CoopLocalGame::Facts none;
    game.See(none);
    CHECK(game.MomentsNow().why == Why::no_link);
    CHECK_FALSE(game.SplitNow());
    // The new scene: player 2 is held until player 1 stands there, then made beside its new place.
    w.now.loading = false;
    w.now.scene = "LostWoods";
    w.Live(0);
    game.See(At(500.0f));
    CHECK(game.MomentsNow().scene_changed);
    CHECK(game.MomentsNow().hold);
    CHECK(Targets(game) == 0);
    for (int i = 0; i < 20; i++) game.See(At(500.0f));
    CHECK_FALSE(game.MomentsNow().hold);
    CoopPuppet::Input input;
    game.AddTargets(input);
    REQUIRE(input.targets.size() == 1);
    CHECK(input.targets[0].position[0] == doctest::Approx(500.0f));
    CHECK_FALSE(game.SplitNow());   // (player 2 not live yet)
    w.Live(kP2);
    for (int i = 0; i < 21; i++) game.See(At(500.0f));
    CHECK(game.SplitNow());
}

TEST_CASE("local moments game: player 2's lethal hit is held back, it hides, and player 1 down makes the views whole") {
    Split w;
    CoopLocalGame::Game game(w.Deps());
    game.See(At(10.0f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(TwoPlayers());
    w.Live(kP2);
    for (int i = 0; i < 22; i++) game.See(At(10.0f));
    REQUIRE(game.SplitNow());
    CHECK(game.LifeStep(kP1Life, 40) == 40);   // (player 1's: the game's own)
    CHECK(game.LifeStep(kP2Life, 4) == 4);
    CHECK(game.LifeStep(kP2Life, 40) == 11);   // (12 quarters: one left)
    CHECK(CoopLocalGame::LifeStep(kP2Life, 40) == 40);   // (no game installed)
    game.See(At(10.0f));
    CHECK(Targets(game) == 0);
    CHECK_FALSE(game.SplitNow());
    CHECK(game.MomentsNow().why == Why::joining);
    // Shared hearts: player 2's Life component on player 1's entry. Nothing is guarded.
    Split s;
    s.m.Actor(kP2, kP2Life, 12, 12, kP1Life + 0x20000);
    CoopLocalGame::Game shared(s.Deps());
    shared.See(At(10.0f));
    REQUIRE(shared.Add(1, seat));
    shared.Apply(TwoPlayers());
    s.Live(kP2);
    shared.See(At(10.0f));
    CHECK(shared.LifeStep(kP2Life, 40) == 40);
    // Player 1 down.
    s.m.Set<std::int32_t>(kP1Life + 0x20000 + 8, 0);
    shared.See(At(10.0f));
    CHECK(shared.MomentsNow().why == Why::p1_down);
    CHECK_FALSE(shared.SplitNow());
}

TEST_CASE("local moments game: shared hearts (the Hearts row) pool both Links' hearts, own hearts leave them apart") {
    struct Saved {   // (the Hearts row as the menu saves it; put back after)
        explicit Saved(CoopLocalJoin::Hearts h) {
            CoopLocalJoin::Settings s;
            s.hearts = h;
            CoopLocalMenu::TheLive().SetSaved(s, true);
        }
        ~Saved() { CoopLocalMenu::TheLive().SetSaved(CoopLocalJoin::Settings{}, true); }
    };
    const std::uint64_t p1_entry = kP1Life + 0x20000, p2_entry = kP2Life + 0x20000;
    CoopLocal::Seat seat;
    seat.device = 1;
    {
        Saved shared(CoopLocalJoin::Hearts::Shared);
        Split w;
        w.m.Actor(kP1, kP1Life, 8, 12);   // (player 1's save: two hearts down; player 2 is made full)
        CoopLocalGame::Game game(w.Deps());
        game.See(At(10.0f));
        REQUIRE(game.Add(1, seat));
        game.Apply(TwoPlayers());
        w.Live(kP2);
        for (int i = 0; i < 22; i++) game.See(At(10.0f));
        REQUIRE(game.SplitNow());
        CHECK(w.m.Get<std::int32_t>(p2_entry + 8) == 8);   // the pool starts from player 1's
        w.m.Set<std::int32_t>(p2_entry + 8, 5);             // player 2 hit
        game.See(At(10.0f));
        CHECK(w.m.Get<std::int32_t>(p1_entry + 8) == 5);
        w.m.Set<std::int32_t>(p1_entry + 8, 9);             // player 1 picks up a heart
        game.See(At(10.0f));
        CHECK(w.m.Get<std::int32_t>(p2_entry + 8) == 9);
        // player 2's lethal hit: held back at its last quarter by the guard, the pool empties through player 1
        CHECK(game.LifeStep(kP2Life, 40) == 8);
        w.m.Set<std::int32_t>(p2_entry + 8, 1);
        game.See(At(10.0f));
        CHECK(w.m.Get<std::int32_t>(p1_entry + 8) == 0);
        CHECK(w.m.Get<std::int32_t>(p2_entry + 8) == 1);
        game.See(At(10.0f));   // (player 1's hearts are read before the pool's write: down from the next frame)
        CHECK(w.m.Get<std::int32_t>(p1_entry + 8) == 0);
        CHECK(w.m.Get<std::int32_t>(p2_entry + 8) == 1);
        CHECK(game.MomentsNow().why == Why::p1_down);   // (the game's own game over, whole picture)
        bool said = false;
        for (const auto& line : w.log) said = said || line.find("shared hearts: every Link") != std::string::npos;
        CHECK(said);
    }
    {
        Saved own(CoopLocalJoin::Hearts::Own);
        Split w;
        CoopLocalGame::Game game(w.Deps());
        game.See(At(10.0f));
        REQUIRE(game.Add(1, seat));
        game.Apply(TwoPlayers());
        w.Live(kP2);
        for (int i = 0; i < 22; i++) game.See(At(10.0f));
        REQUIRE(game.SplitNow());
        w.m.Set<std::int32_t>(p2_entry + 8, 5);
        game.See(At(10.0f));
        CHECK(w.m.Get<std::int32_t>(p1_entry + 8) == 12);   // apart, as before
    }
}

TEST_CASE("local moments game: a P1 eye switch keeps P2 live through the whole cutaway") {
    Split w;
    w.now.scene = "InsideTheDekuTree";
    w.m.Set(kP1 + CoopPuppet::addr::kActorPosition, CoopPuppet::Vec3{10, 0, 20});
    w.m.Set(kP2 + CoopPuppet::addr::kActorPosition, CoopPuppet::Vec3{0, 0, 20});
    CoopLocalGame::Game game(w.Deps());
    game.See(At(10.0f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(TwoPlayers());
    w.Live(kP2);
    for (int i = 0; i < 30; ++i) game.See(At(10.0f));
    REQUIRE(game.SplitNow());
    constexpr std::uint64_t events = 0x6500000;
    w.m.Set<std::uint64_t>(kBase + 0x4e94840, events);
    w.m.Set<std::uint64_t>(events + 104, 1);
    CoopLocalTransition::Requests().Accepted("InsideTheDekuTree_Gimmick_RoomF_EyeSwitch",
                                             {kP1}, CoopLocalVoidOut::NowMs());
    for (int i = 0; i < 60; ++i) {
        game.See(At(10.0f));
        CHECK(Targets(game) == 1);
    }
    CHECK(game.MomentsNow().whole);
    w.m.Set<std::uint64_t>(events + 104, 0);
    for (int i = 0; i < 20; ++i) game.See(At(10.0f));
    CHECK(game.SplitNow());
    for (const auto& line : w.log) CHECK(line.find("transition: moving player") == std::string::npos);
}

TEST_CASE("local moments game: native transfers preserve a living P2 across a copied P1 actor") {
    Split w;
    CoopLocalGame::Game game(w.Deps());
    game.See(At(10.0f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(TwoPlayers());
    w.Live(kP2);
    const auto advance = [&](int frames) {
        for (int i = 0; i < frames; ++i) game.See(At(10.0f));
    };
    advance(22);
    REQUIRE(game.SplitNow());
    constexpr auto p1 = kP1Life + 0x20000 + 8;
    constexpr auto p2 = kP2Life + 0x20000 + 8;
    constexpr std::uint64_t events = 0x6500000;
    w.m.Set<std::uint64_t>(kBase + 0x4e94840, events);
    auto start = [&](const char* name) {
        w.m.Set<std::uint64_t>(events + 104, 1);
        CoopLocalTransition::Requests().Accepted(name, {}, CoopLocalVoidOut::NowMs());
        advance(5);
        w.Live(0);
        advance(5);
    };
    auto finish = [&](int copied = 8) {
        w.m.Set<std::uint64_t>(events + 104, 0);
        w.m.Set<std::int32_t>(p1, copied);
        w.m.Set<std::int32_t>(p2, copied);
        w.Live(kP2);
        advance(22);
        CHECK(w.m.Get<std::int32_t>(p1) == copied);
    };
    SUBCASE("Crater P1 fall") {
        start("DmF_SY_FallDown");
        finish();
        CHECK(w.m.Get<std::int32_t>(p2) == 12);
    }
    SUBCASE("Fire Temple door and load") {
        w.m.Set<std::int32_t>(p1, 8);
        w.m.Set<std::int32_t>(p2, 2);
        advance(2);
        start("Dm_SY_BancChangeGo");
        w.now.loading = true;
        w.now.first_actor = 0;
        advance(22);
        w.now.loading = false;
        w.now.scene = "DeathMountainCrater_Adult";
        w.now.first_actor = kP1;
        advance(22);
        finish();
        CHECK(w.m.Get<std::int32_t>(p2) == 2);
    }
    SUBCASE("Scrub room reveal preserves Saria's eight quarters before the dropped heart") {
        w.m.Set<std::int32_t>(p1, 4);
        w.m.Set<std::int32_t>(p2, 8);
        advance(2);
        start("RoomReveal");
        finish(4);
        CHECK(w.m.Get<std::int32_t>(p2) == 8);
    }
    SUBCASE("unrelated recreation outside an event never applies a previous value") {
        w.Live(0);
        advance(5);
        finish();
        CHECK(w.m.Get<std::int32_t>(p2) == 8);
    }
    SUBCASE("an ordinary cinematic does not retain life through a file load") {
        start("RoomReveal");
        w.now.loading = true;
        w.now.first_actor = 0;
        advance(22);
        w.now.loading = false;
        w.now.first_actor = kP1;
        advance(22);
        finish();
        CHECK(w.m.Get<std::int32_t>(p2) == 8);
    }
}

TEST_CASE("local moments game: each player receives a missing recovery heart once and can wear shared purchases") {
    Split w;
    w.m.Actor(kP1, kP1Life, 4, 16);
    w.m.Actor(kP2, kP2Life, 4, 16);
    w.now.equip_shield = "Weapon_Shield_Deku";
    w.now.heart_pieces = 0;
    CoopLocalGame::Game game(w.Deps());
    game.See(At(10.0f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(TwoPlayers());
    w.Live(kP2);
    const auto advance = [&](int frames) {
        for (int i = 0; i < frames; ++i) game.See(At(10.0f));
    };
    advance(22);
    REQUIRE(game.SplitNow());
    const auto seats = CoopLocalArmorSync::TheBoard().Snapshot();
    CHECK(seats[0].actor == kP1);
    CHECK(seats[1].actor == kP2);
    CHECK(seats[0].shield == w.now.equip_shield);
    CHECK(seats[1].shield == w.now.equip_shield);
    constexpr auto p1 = kP1Life + 0x20000 + 8;
    constexpr auto p2 = kP2Life + 0x20000 + 8;
    auto& q = CoopLocalPickup::TheHealQueue();
    q.Add(0, 4);
    advance(5);
    CHECK(w.m.Get<std::int32_t>(p1) == 8);
    CHECK(w.m.Get<std::int32_t>(p2) == 4);
    q.Add(1, 4);
    advance(5);
    CHECK(w.m.Get<std::int32_t>(p1) == 8);
    CHECK(w.m.Get<std::int32_t>(p2) == 8);
    // The game can deliver a heal just before the pickup disappears or a frame later.
    w.m.Set<std::int32_t>(p1, 12);
    advance(1);
    q.Add(0, 4);
    q.Add(1, 4);
    advance(1);
    w.m.Set<std::int32_t>(p2, 12);
    advance(5);
    CHECK(w.m.Get<std::int32_t>(p1) == 12);
    CHECK(w.m.Get<std::int32_t>(p2) == 12);
    w.now.heart_pieces = 1;
    advance(1);
    CHECK(w.m.Get<std::int32_t>(p1) == 16);
    CHECK(w.m.Get<std::int32_t>(p2) == 16);
    w.m.Set<std::int32_t>(p1, 0);
    q.Add(0, 4);
    advance(5);
    CHECK(w.m.Get<std::int32_t>(p1) == 0);
    w.now.loading = true;
    advance(1);
    CHECK(CoopLocalArmorSync::TheBoard().Snapshot()[0].actor == 0);
}

TEST_CASE("local moments game: first recovery tutorial stays whole with both actors, only the collector heals") {
    Split w;
    w.m.Actor(kP1, kP1Life, 3, 12);
    w.m.Actor(kP2, kP2Life, 7, 12);
    CoopLocalGame::Game game(w.Deps());
    game.See(At(10.0f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(TwoPlayers());
    w.Live(kP2);
    const auto advance = [&](int frames) {
        for (int i = 0; i < frames; ++i) game.See(At(10.0f));
    };
    advance(22);
    REQUIRE(game.SplitNow());
    constexpr auto p1 = kP1Life + 0x20000 + 8;
    constexpr auto p2 = kP2Life + 0x20000 + 8;
    constexpr std::uint64_t events = 0x6500000;
    w.m.Set<std::uint64_t>(kBase + 0x4e94840, events);
    w.m.Set<std::uint64_t>(events + 104, 1);
    CoopLocalTransition::Requests().Accepted("Dm_SY_Get", {}, CoopLocalVoidOut::NowMs());
    advance(5);
    CHECK(game.MomentsNow().whole);
    CHECK(Targets(game) == 1);
    auto& queue = CoopLocalPickup::TheHealQueue();
    w.m.Set<std::int32_t>(p2, 11);
    advance(1);
    queue.Add(0, 4, true);
    advance(7);
    w.m.Set<std::uint64_t>(events + 104, 0);
    advance(8);
    CHECK(game.SplitNow());
    CHECK(w.m.Get<std::int32_t>(p1) == 7);
    CHECK(w.m.Get<std::int32_t>(p2) == 7);
    queue.Add(1, 4, true);
    advance(1);
    w.m.Set<std::int32_t>(p1, 11);
    advance(8);
    CHECK(w.m.Get<std::int32_t>(p1) == 7);
    CHECK(w.m.Get<std::int32_t>(p2) == 11);
    // Both collect, so the native heal stays on the player who received it.
    queue.Add(0, 4, true);
    w.m.Set<std::int32_t>(p2, 12);
    advance(1);
    queue.Add(1, 4, true);
    advance(8);
    CHECK(w.m.Get<std::int32_t>(p1) == 11);
    CHECK(w.m.Get<std::int32_t>(p2) == 12);
}
