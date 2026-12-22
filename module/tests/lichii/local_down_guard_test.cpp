// Tests for B109 (lichii/hook/coop_local_down_guard.h and its wiring in coop_local_game.cpp): player 2 out of hearts
// never brings up the game's own Game Over; her guard stays on while she waits to hide. Credit: ChaoticSPARTAN1.
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_down_guard.h"
#include "coop_local_game.h"
#include "coop_local_moments.h"
#include "coop_local_view.h"

using CoopLocalDownGuard::Keeper;
using CoopLocalDownGuard::Switches;
using CoopLocalMoments::Respawn;

namespace {

// Guest memory, byte by byte; anything never set is unmapped (as local_moments_test's).
struct DgMem {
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
    void Actor(std::uint64_t actor, std::uint64_t component, std::int32_t life, std::int32_t most, std::uint64_t entry = 0) {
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

struct DgEnv {   // (one variable set for a test's life, then unset)
    DgEnv(const char* n, const char* v) : name(n) { setenv(n, v, 1); }
    ~DgEnv() { unsetenv(name.c_str()); }
    std::string name;
};

bool Has(const std::vector<std::string>& lines, const char* part) {
    for (const std::string& l : lines)
        if (l.find(part) != std::string::npos) return true;
    return false;
}
int Count(const std::vector<std::string>& lines, const char* part) {
    int n = 0;
    for (const std::string& l : lines) n += l.find(part) != std::string::npos ? 1 : 0;
    return n;
}

// The respawn and the keeper together, as StepMoments runs them for one seat.
struct DownSeat {
    Respawn respawn;
    Keeper keeper;
    Switches sw;
    std::vector<std::string> notes;
    std::uint64_t Step(Respawn::In in, bool event = false, bool p1_alive = true,
                       std::optional<std::int32_t>* lift = nullptr) {
        const Respawn::Out out = respawn.Step(in);
        CoopLocalDownGuard::In d;
        d.on = in.on, d.actor = in.actor, d.life = in.life, d.shared = out.shared, d.guard = out.guard;
        d.went_down = out.down, d.lethal = in.lethal, d.waiting = respawn.Now() != Respawn::Phase::up;
        d.event = event, d.p1_alive = p1_alive, d.now_s = in.now_s;
        CoopLocalDownGuard::Out o = keeper.Step(sw, d, "player 2");
        notes.insert(notes.end(), o.notes.begin(), o.notes.end());
        if (lift) *lift = o.lift;
        return o.guard;
    }
};

}  // namespace

TEST_CASE("down guard: the switches come from the environment, all on, each 0 turns its own part off") {
    const auto none = [](const char*) -> const char* { return nullptr; };
    Switches s = Switches::FromEnv(none);
    CHECK(s.keep);
    CHECK(s.lift);
    CHECK(s.probe);
    s = Switches::FromEnv([](const char* n) -> const char* { return std::strcmp(n, "LICHII_COOP_LOCAL_P2_DOWN_GUARD") == 0 ? "0" : nullptr; });
    CHECK_FALSE(s.keep);
    CHECK(s.lift);
    s = Switches::FromEnv([](const char* n) -> const char* { return std::strcmp(n, "LICHII_COOP_LOCAL_P2_DOWN_LIFT") == 0 ? "0" : nullptr; });
    CHECK(s.keep);
    CHECK_FALSE(s.lift);
    s = Switches::FromEnv([](const char* n) -> const char* { return std::strcmp(n, "LICHII_COOP_LOCAL_P2_DOWN_PROBE") == 0 ? "0" : nullptr; });
    CHECK_FALSE(s.probe);
    s = Switches::FromEnv([](const char*) -> const char* { return "1"; });
    CHECK(s.keep);
    CHECK(s.lift);
    CHECK(s.probe);
}

TEST_CASE("down guard: B109, her guard stays on her Player from the down until she is live again, then the respawn's own") {
    for (const std::int32_t most : {12, 20}) {   // (kid save: 3 hearts; adult save: 5 hearts. The path has no age)
        CAPTURE(most);
        DgMem m;
        m.Actor(0x5000000, 0x6000000, 1, most);
        DownSeat s;
        Respawn::In in;
        in.on = true;
        in.actor = 0x5000000;
        in.life = CoopLocalMoments::LifeOf(m.Reader(), in.actor);
        in.first_entry = 0x9990000;
        CHECK(s.Step(in) == 0x6000000);
        // The held lethal hit (life stays 1): she goes down. RC2.1 dropped the guard here.
        in.lethal = true, in.now_s = 10.0;
        CHECK(s.Step(in) == 0x6000000);
        CHECK(s.keeper.Waiting());
        CHECK(Has(s.notes, "player 2 went down (B109 probe): the guard held a lethal hit, life 1 of"));
        CHECK(Has(s.notes, "kept while she waits to hide"));
        // Still in the world (the Director has not deleted her yet): hit again, held, the guard still on.
        in.lethal = true, in.now_s = 10.4;
        CHECK(s.Step(in) == 0x6000000);
        CHECK(s.keeper.Held() == 1);
        CHECK(Has(s.notes, "was hit again while she waits to hide: held"));
        // The Life step's guard itself: with her life 1, any hit takes nothing.
        CoopLocalMoments::Guard g;
        g.Set(1, 0x6000000);
        CHECK(g.Step(0x6000000, 1, 4) == 0);
        CHECK(g.Step(0x6000000, 1, 1) == 0);
        // Deleted: nothing to guard; made again after kDownS; live: the respawn's own guard and her hearts.
        in.lethal = false, in.actor = 0, in.life.reset(), in.now_s = 11.0;
        CHECK(s.Step(in) == 0);
        in.now_s = 11.6;
        CHECK(s.Step(in) == 0);
        REQUIRE(s.respawn.Now() == Respawn::Phase::back);
        m.Actor(0x5800000, 0x6800000, most - 1, most);
        in.actor = 0x5800000;
        in.life = CoopLocalMoments::LifeOf(m.Reader(), in.actor);
        CHECK(s.Step(in) == 0x6800000);   // (arrive: up again, the respawn guards it)
        CHECK(s.respawn.Now() == Respawn::Phase::up);
        CHECK_FALSE(s.keeper.Waiting());
        CHECK(Has(s.notes, "player 2's wait to hide is over (she is back, B109 probe): 1.6 s, 1 hits held, lowest life 1 quarters, 0 lifts"));
        CHECK(s.Step(in) == 0x6800000);
    }
}

TEST_CASE("down guard: switched off (LICHII_COOP_LOCAL_P2_DOWN_GUARD=0) the guard is dropped at the down, as RC2.1") {
    DgMem m;
    m.Actor(0x5000000, 0x6000000, 1, 12);
    DownSeat s;
    s.sw.keep = false;
    Respawn::In in;
    in.on = true;
    in.actor = 0x5000000;
    in.life = CoopLocalMoments::LifeOf(m.Reader(), in.actor);
    CHECK(s.Step(in) == 0x6000000);
    in.lethal = true, in.now_s = 1.0;
    CHECK(s.Step(in) == 0);   // (RC2.1)
    CHECK(Has(s.notes, "dropped (LICHII_COOP_LOCAL_P2_DOWN_GUARD=0, as RC2.1)"));
    in.now_s = 1.2;
    CHECK(s.Step(in) == 0);
    CHECK(Has(s.notes, "NOT held, the guard is off"));
}

TEST_CASE("down guard: a life read of 0 while she waits is lifted to 1 quarter, once per read, and said") {
    DgMem m;
    m.Actor(0x5000000, 0x6000000, 2, 12);
    DownSeat s;
    Respawn::In in;
    in.on = true;
    in.actor = 0x5000000;
    in.life = CoopLocalMoments::LifeOf(m.Reader(), in.actor);
    std::optional<std::int32_t> lift;
    s.Step(in, false, true, &lift);
    CHECK_FALSE(lift);
    // A life read of 0 with no held hit (not through the Life step): down, and lifted at once.
    in.life->life = 0, in.now_s = 5.0;
    CHECK(s.Step(in, false, true, &lift) == 0x6000000);
    REQUIRE(lift);
    CHECK(*lift == 1);
    CHECK(Has(s.notes, "life read 0 (no held hit: not through the guarded Life step)"));
    CHECK(Has(s.notes, "lifted to 1 quarter"));
    in.life->life = 1, in.now_s = 5.1;
    s.Step(in, false, true, &lift);
    CHECK_FALSE(lift);
    in.life->life = 0, in.now_s = 5.2;
    s.Step(in, false, true, &lift);
    REQUIRE(lift);
    CHECK(s.keeper.Lifted() == 2);
    CHECK(Has(s.notes, "player 2's life 1 -> 0 quarters while she waits to hide"));
    // Lift off: said, nothing written.
    DownSeat t;
    t.sw.lift = false;
    in = Respawn::In{};
    in.on = true, in.actor = 0x5000000;
    in.life = CoopLocalMoments::LifeOf(m.Reader(), in.actor);
    in.life->life = 0;
    t.Step(in, false, true, &lift);
    CHECK_FALSE(lift);
    CHECK(Has(t.notes, "left at 0 (the lift is off)"));
    // Shared hearts (player 1's entry): never ours, never lifted, never guarded.
    DgMem sm;
    sm.Actor(0x5000000, 0x6000000, 0, 12, 0x7770000);
    DownSeat u;
    in = Respawn::In{};
    in.on = true, in.actor = 0x5000000, in.first_entry = 0x7770000;
    in.life = CoopLocalMoments::LifeOf(sm.Reader(), in.actor);
    CHECK(u.Step(in, false, true, &lift) == 0);
    CHECK_FALSE(lift);
    CHECK(u.notes.empty());
}

TEST_CASE("down guard: an event that begins while she waits is named once, the probe's lines are capped") {
    DgMem m;
    m.Actor(0x5000000, 0x6000000, 1, 12);
    DownSeat s;
    Respawn::In in;
    in.on = true;
    in.actor = 0x5000000;
    in.life = CoopLocalMoments::LifeOf(m.Reader(), in.actor);
    s.Step(in);
    in.lethal = true, in.now_s = 1.0;
    s.Step(in);
    in.lethal = false, in.now_s = 1.1;
    s.Step(in, true);
    s.Step(in, true);
    CHECK(Count(s.notes, "an event began while player 2 waits to hide (B109 probe): her life 1, player 1 alive") == 1);
    // Many hits while she waits: the repeating lines stop at kEpisodeLines, the hits are still counted.
    for (int i = 0; i < 40; i++) {
        in.lethal = true, in.now_s = 1.2 + 0.01 * i;
        s.Step(in);
    }
    CHECK(s.keeper.Held() == 40);
    CHECK(Count(s.notes, "was hit again") == CoopLocalDownGuard::kEpisodeLines);
    // The respawn switched off mid-wait (split ended): the wait ends, said once; nothing guarded.
    in.on = false, in.lethal = false;
    CHECK(s.Step(in) == 0);
    CHECK(Has(s.notes, "the respawn is off now"));
    CHECK_FALSE(s.keeper.Waiting());
}

TEST_CASE("down guard: a property run, whatever the hits and reads, her guard is on whenever her own Player waits") {
    std::uint32_t seed = 109;
    const auto rnd = [&seed](std::uint32_t n) {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) % n;
    };
    for (int run = 0; run < 200; run++) {
        DgMem m;
        m.Actor(0x5000000, 0x6000000, 12, 12);
        DownSeat s;
        Respawn::In in;
        in.on = true;
        double t = 0.0;
        std::uint64_t actor = 0x5000000, component = 0x6000000;
        for (int f = 0; f < 400; f++) {
            t += 0.05;
            in.now_s = t;
            in.actor = rnd(40) == 0 && s.respawn.Now() != Respawn::Phase::up ? 0 : actor;
            if (in.actor == 0 && s.respawn.Now() == Respawn::Phase::down) actor = 0;   // (deleted)
            if (actor == 0 && s.respawn.Now() == Respawn::Phase::back) {   // (made again)
                actor = 0x5000000 + 0x100000 * static_cast<std::uint64_t>(rnd(8) + 1);
                component = actor + 0x1000000;
                m.Actor(actor, component, static_cast<std::int32_t>(rnd(12) + 1), 12);
            }
            in.actor = actor;
            in.life = CoopLocalMoments::LifeOf(m.Reader(), actor);
            if (in.life && rnd(10) == 0) in.life->life = static_cast<std::int32_t>(rnd(3));
            in.lethal = rnd(6) == 0;
            const std::uint64_t g = s.Step(in);
            if (actor != 0 && in.life) CHECK(g == in.life->component);   // (up: the respawn's; waiting or arriving: kept)
        }
    }
}

// ---- The wiring in CoopLocalGame::Game ---------------------------------------------------------------------------

namespace {

constexpr std::uint64_t kBase = 0x80020000;
constexpr std::uint64_t kRendererAt = 0x9000000;
constexpr std::uint64_t kArray = 0x9100000;
constexpr std::uint64_t kLayer = 0x9200000;
constexpr std::uint64_t kProjection = 0x9300000;
constexpr std::uint64_t kEvents = 0x9400000;
constexpr std::uint64_t kP2 = 0x5000000, kP2Life = 0x6000000, kP2Entry = kP2Life + 0x20000;
constexpr std::uint64_t kP1 = 0x5400000, kP1Life = 0x6400000;

struct B109World {
    DgMem m;
    std::vector<CoopLocalGame::Pad> pads{{1, 12, "Pad B", 0}};
    std::vector<CoopPuppet::Director::SlotView> slots;
    std::vector<std::string> log;
    CoopLocalGame::Deps::GameNow now{false, "KokiriForest", kP1};

    explicit B109World(std::int32_t most) {
        m.Set<std::uint64_t>(kBase + CoopLocalView::kRenderer, kRendererAt);
        m.Set<std::uint32_t>(kRendererAt + CoopLocalView::kLayerCount, 32);
        m.Set<std::uint64_t>(kRendererAt + CoopLocalView::kLayerArray, kArray);
        m.Set<std::uint64_t>(kArray, kLayer);
        m.Set(kLayer + CoopLocalView::kLayerRect, CoopLocalView::Rect{0, 0, 1280, 720});
        m.Set<std::uint64_t>(kLayer + CoopLocalView::kLayerProjection, kProjection);
        m.Set<std::uint8_t>(kProjection + CoopLocalView::kProjectionDirty, 0);
        m.Set<float>(kProjection + CoopLocalView::kProjectionRatio, 1280.0f / 720.0f);
        m.Actor(kP2, kP2Life, most, most);
        m.Actor(kP1, kP1Life, most, most);
        m.Set<std::uint64_t>(kBase + 0x4e94840, kEvents);   // (the event flag: none playing)
        m.Set<std::uint64_t>(kEvents + 104, 0);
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
    std::int32_t P2Life() const { return m.Get<std::int32_t>(kP2Entry + CoopLocalMoments::addr::kEntryValue); }
    void SetP2Life(std::int32_t v) { m.Set<std::int32_t>(kP2Entry + CoopLocalMoments::addr::kEntryValue, v); }
};

CoopLocalGame::Facts At(float x, bool adult) {
    CoopLocalGame::Facts f;
    f.game = true;
    f.adult = adult;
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

// Split with player 2 live and settled; her life set to `life`.
void Settle(B109World& w, CoopLocalGame::Game& game, bool adult) {
    game.See(At(10.0f, adult));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(TwoPlayers());
    w.Live(kP2);
    for (int i = 0; i < 22; i++) game.See(At(10.0f, adult));
    REQUIRE(game.SplitNow());
}

}  // namespace

TEST_CASE("down guard game: B109 kid and adult, a second hit before her Player is deleted never takes her last quarter heart") {
    for (const bool adult : {false, true}) {
        CAPTURE(adult);
        B109World w(adult ? 20 : 12);
        CoopLocalGame::Game game(w.Deps());
        Settle(w, game, adult);
        // At 1 quarter (rc2.1r1c line 58295), the lethal hit is held: 1 stays.
        w.SetP2Life(1);
        game.See(At(10.0f, adult));
        CHECK(game.LifeStep(kP2Life, 4) == 0);
        game.See(At(10.0f, adult));   // (down: hides, the Director is asked to delete her)
        CHECK(Has(w.log, "player 2 ran out of hearts: hides, then comes back beside player 1"));
        CHECK(Has(w.log, "player 2 went down (B109 probe): the guard held a lethal hit, life 1 of"));
        CHECK_FALSE(game.SplitNow());
        // Her Player is still in the world (rc2.1r1c: DamageS, then 'Dead' and the Game Over): the next hit is held.
        CHECK(game.LifeStep(kP2Life, 4) == 0);
        CHECK(game.LifeStep(kP2Life, 40) == 0);
        CHECK(game.LifeStep(kP1Life, 4) == 4);   // (player 1's: the game's own, always)
        game.See(At(10.0f, adult));
        CHECK(Has(w.log, "player 2 was hit again while she waits to hide: held, her last quarter heart kept (B109)"));
        CHECK(w.P2Life() == 1);
        // A 0 read while she waits (a hit past the Life step): lifted to 1 at once.
        w.SetP2Life(0);
        game.See(At(10.0f, adult));
        CHECK(w.P2Life() == 1);
        CHECK(Has(w.log, "player 2's life read 0 while she waits to hide (not through the guard): lifted to 1 quarter"));
        // An event begins while she waits (the B109 Game Over came as an event): said, with her life.
        w.m.Set<std::uint64_t>(kEvents + 104, 0x1234);
        game.See(At(10.0f, adult));
        CHECK(Has(w.log, "an event began while player 2 waits to hide (B109 probe): her life 1, player 1 alive"));
        // Deleted by the Director: nothing guarded on her old component any more.
        w.m.Set<std::uint64_t>(kEvents + 104, 0);
        w.Live(0);
        game.See(At(10.0f, adult));
        CHECK(game.LifeStep(kP2Life, 4) == 4);
    }
}

TEST_CASE("down guard game: LICHII_COOP_LOCAL_P2_DOWN_GUARD=0 and _LIFT=0 give RC2.1's B109 (the second hit is the game's)") {
    DgEnv guard("LICHII_COOP_LOCAL_P2_DOWN_GUARD", "0");
    DgEnv lift("LICHII_COOP_LOCAL_P2_DOWN_LIFT", "0");
    B109World w(12);
    CoopLocalGame::Game game(w.Deps());
    Settle(w, game, false);
    w.SetP2Life(1);
    game.See(At(10.0f, false));
    CHECK(game.LifeStep(kP2Life, 4) == 0);
    game.See(At(10.0f, false));
    CHECK(Has(w.log, "player 2 ran out of hearts"));
    CHECK(game.LifeStep(kP2Life, 4) == 4);   // (RC2.1: unguarded, her life would go to 0: the game's death)
    w.SetP2Life(0);
    game.See(At(10.0f, false));
    CHECK(w.P2Life() == 0);
    CHECK(Has(w.log, "left at 0 (the lift is off)"));
}

TEST_CASE("down guard game: the probe switch silences only the probe lines, the guard stays") {
    DgEnv probe("LICHII_COOP_LOCAL_P2_DOWN_PROBE", "0");
    B109World w(12);
    CoopLocalGame::Game game(w.Deps());
    Settle(w, game, true);
    w.SetP2Life(1);
    game.See(At(10.0f, true));
    CHECK(game.LifeStep(kP2Life, 4) == 0);
    game.See(At(10.0f, true));
    CHECK(game.LifeStep(kP2Life, 4) == 0);
    game.See(At(10.0f, true));
    CHECK(Has(w.log, "player 2 ran out of hearts"));
    CHECK_FALSE(Has(w.log, "B109 probe"));
    CHECK_FALSE(Has(w.log, "while she waits to hide"));
}

TEST_CASE("down guard game: one player (no split) and shared hearts never reach the keeper") {
    {   // One player: no extra seat, nothing guarded, no line.
        B109World w(12);
        CoopLocalGame::Game game(w.Deps());
        for (int i = 0; i < 5; i++) game.See(At(10.0f, false));
        CHECK(game.LifeStep(kP2Life, 40) == 40);
        CHECK(game.LifeStep(kP1Life, 40) == 40);
        CHECK_FALSE(Has(w.log, "waits to hide"));
        CHECK_FALSE(Has(w.log, "B109"));
    }
    {   // Shared hearts by the life entry (player 2's Life component on player 1's entry): the game's own death.
        B109World w(12);
        w.m.Actor(kP2, kP2Life, 12, 12, kP1Life + 0x20000);
        CoopLocalGame::Game game(w.Deps());
        Settle(w, game, false);
        CHECK(game.LifeStep(kP2Life, 40) == 40);
        CHECK_FALSE(Has(w.log, "B109"));
    }
}
