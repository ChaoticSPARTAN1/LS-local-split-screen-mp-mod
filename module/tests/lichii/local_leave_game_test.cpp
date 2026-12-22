// Tests for the wiring of split screen's bridge to a scene's load in coop_local_game.cpp (lichii/hook/
// coop_local_leave.h, ledger B080): a scene change with two players is one whole picture, the loading fade is no menu,
// and player 2 does not come back in the frames before the load. Credit: ChaoticSPARTAN1.
#include <array>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_game.h"
#include "coop_local_leave.h"
#include "coop_local_moments.h"
#include "coop_local_view.h"

using CoopLocalMoments::Why;

namespace {

constexpr std::uint64_t kBase = 0x80020000;
constexpr std::uint64_t kRendererAt = 0x9000000;
constexpr std::uint64_t kArray = 0x9100000;
constexpr std::uint64_t kLayer = 0x9200000;
constexpr std::uint64_t kProjection = 0x9300000;
constexpr std::uint64_t kEvents = 0x9400000;    // [[main+0x4e94840]+104]: the event flag (Longshot oot_fov.c)
constexpr std::uint64_t kCanvas = 0x9500000;    // a canvas: its screen's vtable 0x1b8 before it
constexpr std::uint64_t kP2 = 0x5000000, kP2Life = 0x6000000;
constexpr std::uint64_t kP1 = 0x5400000, kP1Life = 0x6400000;

// A two-player game in guest memory, byte by byte (anything never set is unmapped).
struct Leave {
    std::map<std::uint64_t, std::uint8_t> bytes;
    std::vector<CoopLocalGame::Pad> pads{{1, 12, "Pad B", 0}};
    std::vector<CoopPuppet::Director::SlotView> slots;
    std::vector<std::string> log;
    CoopLocalGame::Deps::GameNow now{false, "HyruleField_Adult", kP1};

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
    void Actor(std::uint64_t actor, std::uint64_t component, std::int32_t life, std::int32_t most) {
        namespace a = CoopLocalMoments::addr;
        const std::uint64_t table = actor + 0x10000, entry = component + 0x20000, max = component + 0x30000;
        Set<std::uint64_t>(actor + a::kActorComponents, table);
        Set<std::uint64_t>(table + a::kComponentLife, component);
        Set<std::uint64_t>(component + a::kLifeValue, entry);
        Set<std::uint64_t>(component + a::kLifeMax, max);
        Set<std::int32_t>(entry + a::kEntryValue, life);
        Set<std::int32_t>(max + a::kEntryValue, most);
    }

    Leave() {
        Set<std::uint64_t>(kBase + CoopLocalView::kRenderer, kRendererAt);
        Set<std::uint32_t>(kRendererAt + CoopLocalView::kLayerCount, 32);
        Set<std::uint64_t>(kRendererAt + CoopLocalView::kLayerArray, kArray);
        Set<std::uint64_t>(kArray, kLayer);
        Set(kLayer + CoopLocalView::kLayerRect, CoopLocalView::Rect{0, 0, 1280, 720});
        Set<std::uint64_t>(kLayer + CoopLocalView::kLayerProjection, kProjection);
        Set<std::uint8_t>(kProjection + CoopLocalView::kProjectionDirty, 0);
        Set<float>(kProjection + CoopLocalView::kProjectionRatio, 1280.0f / 720.0f);
        Actor(kP2, kP2Life, 12, 12);
        Actor(kP1, kP1Life, 12, 12);
        Set<std::uint64_t>(kBase + 0x4e94840, kEvents);
        Event(false);
    }
    void Event(bool on) { Set<std::uint64_t>(kEvents + 104, on ? 1 : 0); }
    // A screen with this vtable is set up: what patch 0024's HUD site tells the game side.
    void SetUp(CoopLocalGame::Game& game, std::uint64_t vtable) {
        Set<std::uint64_t>(kCanvas - 0x1b8, vtable);
        float r0[4] = {}, r1[4] = {};
        game.HudFit(kCanvas, r0, r1);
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
        d.read = [this](std::uint64_t a, void* out, std::size_t n) { return Read(a, out, n); };
        d.write = [this](std::uint64_t a, const void* in, std::size_t n) {
            if (!Read(a, std::vector<std::uint8_t>(n).data(), n)) return false;
            Put(a, in, n);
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
    float RectW() const { return Get<CoopLocalView::Rect>(kLayer + CoopLocalView::kLayerRect).W(); }
    int Said(const std::string& part) const {
        int n = 0;
        for (const auto& l : log) n += l.find(part) != std::string::npos ? 1 : 0;
        return n;
    }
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

// Two players, split and settled.
void Join(Leave& w, CoopLocalGame::Game& game) {
    game.See(At(10.0f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(TwoPlayers());
    w.Live(kP2);
    for (int i = 0; i < 22; i++) game.See(At(10.0f));
    REQUIRE(game.SplitNow());
    REQUIRE(Targets(game) == 1);
}

// The reasons the views gave, one entry per change.
struct Reasons {
    std::vector<Why> said;
    void Note(const CoopLocalGame::Game& game) {
        const Why w = game.MomentsNow().why;
        if (said.empty() || said.back() != w) said.push_back(w);
    }
};

struct Env {   // (the switches are read when the Game is made)
    std::string name;
#ifdef _WIN32
    Env(const char* n, const char* v) : name(n) { _putenv_s(n, v); }
    ~Env() { _putenv_s(name.c_str(), ""); }
#else
    Env(const char* n, const char* v) : name(n) { setenv(n, v, 1); }
    ~Env() { unsetenv(name.c_str()); }
#endif
};

}  // namespace

TEST_CASE("local leave game: a scene change is one whole picture, and player 2 does not come back before the load") {
    Leave w;
    CoopLocalGame::Game game(w.Deps());
    Join(w, game);
    Reasons r;
    const auto see = [&](const CoopLocalGame::Facts& f) {
        game.See(f);
        r.Note(game);
    };
    const int splits_before = w.Said("views: split");
    // The game's own scene-change event: whole, player 2 hides.
    w.Event(true);
    for (int i = 0; i < 10; i++) see(At(10.0f));
    CHECK(game.MomentsNow().why == Why::event);
    CHECK_FALSE(game.SplitNow());
    CHECK(Targets(game) == 0);
    CHECK(w.Said("player 2 hides beside player 1 (a cutscene)") == 1);
    // The game sets up its loading fade while the event still plays: not a menu, nobody's pad is merged.
    w.SetUp(game, CoopLocalLeave::kLoadingFadeScreen);
    for (int i = 0; i < 5; i++) {
        see(At(10.0f));
        CHECK(game.MomentsNow().why == Why::event);
        CHECK_FALSE(game.MergeOn());
        CHECK(game.MomentsNow().leave_hide);
    }
    CHECK(w.Said("scene change: the loading fade is up, its event still plays") == 1);
    CHECK(w.Said("scene change probe: keep-whole screen set up: the loading fade") == 1);
    CHECK(w.Said("either player's pad works the menu now") == 0);
    // The event's flag drops three frames before the load flag rises: still whole, player 2 still hidden.
    w.Event(false);
    for (int i = 0; i < 3; i++) {
        see(At(10.0f));
        CHECK(game.MomentsNow().why == Why::leaving);
        CHECK(game.MomentsNow().whole);
        CHECK_FALSE(game.SplitNow());
        CHECK(w.RectW() == doctest::Approx(1280.0f));
        CHECK(Targets(game) == 0);
    }
    CHECK(w.Said("comes back beside player 1") == 0);
    // The load.
    w.now.loading = true;
    for (int i = 0; i < 2; i++) {
        see(At(10.0f));
        CHECK(game.MomentsNow().why == Why::load);
        CHECK(Targets(game) == 0);
    }
    CHECK(w.Said("scene change: the load began: 8 frames since the loading fade, 3 of them with no event (kept whole)") == 1);
    CoopLocalGame::Facts none;
    for (int i = 0; i < 5; i++) see(none);
    CHECK(game.MomentsNow().why == Why::no_link);
    CHECK(w.Said("comes back beside player 1") == 0);
    // The new scene: held until player 1 stands there, then player 2 comes back, once.
    w.now.loading = false;
    w.now.scene = "KokiriForest_Adult";
    w.Live(0);
    see(At(500.0f));
    CHECK(game.MomentsNow().hold);
    CHECK(Targets(game) == 0);
    for (int i = 0; i < 22 + CoopLocalAway::kCutsceneSettleFrames; i++) see(At(500.0f));
    CHECK_FALSE(game.MomentsNow().hold);
    CHECK_FALSE(game.MomentsNow().leave_hide);
    CHECK(w.Said("comes back beside player 1") == 1);
    CHECK(Targets(game) == 1);
    w.Live(kP2);
    for (int i = 0; i < 22; i++) see(At(500.0f));
    CHECK(game.SplitNow());
    CHECK(r.said == std::vector<Why>{Why::event, Why::leaving, Why::load, Why::no_link, Why::scene, Why::joining, Why::settle, Why::split});
    CHECK(w.Said("views: split") == splits_before + 1);   // (only the one at the end: no split before the load)
}

TEST_CASE("local leave game: a talk with no loading fade gives the split back at the event's end, as before") {
    Leave w;
    CoopLocalGame::Game game(w.Deps());
    Join(w, game);
    w.Event(true);
    for (int i = 0; i < 30; i++) game.See(At(10.0f));
    CHECK(game.MomentsNow().why == Why::event);
    CHECK(Targets(game) == 0);
    w.Event(false);
    for (int i = 0; i < CoopLocalAway::kCutsceneSettleFrames + 1; i++) game.See(At(10.0f));
    CHECK(game.MomentsNow().why == Why::split);
    CHECK(Targets(game) == 1);
    CHECK(w.Said("comes back beside player 1") == 1);
    CHECK(w.Said("scene change:") == 0);
}

TEST_CASE("local leave game: the pause menu's backdrop is still a menu canvas, and so is the fade for one player") {
    Leave w;
    CoopLocalGame::Game game(w.Deps());
    Join(w, game);
    w.SetUp(game, CoopLocalLeave::kCommonScreen);
    game.See(At(10.0f));
    CHECK(game.MomentsNow().why == Why::menu);
    CHECK(game.MergeOn());
    CHECK(w.Said("scene change:") == 0);
    // One player (no split wanted): the loading fade is noted as a menu canvas, as before, and nothing else happens.
    Leave solo;
    CoopLocalGame::Game one(solo.Deps());
    for (int i = 0; i < 3; i++) one.See(At(10.0f));
    solo.SetUp(one, CoopLocalLeave::kLoadingFadeScreen);
    for (int i = 0; i < 3; i++) one.See(At(10.0f));
    CHECK_FALSE(one.MomentsNow().whole);
    CHECK_FALSE(one.MomentsNow().leave_hide);
    CHECK(solo.Said("scene change") == 0);
}

TEST_CASE("local leave game: a loading fade that no load follows gives the split back after the longest bridge") {
    Env frames("LICHII_COOP_LOCAL_LEAVE_FRAMES", "6");
    Leave w;
    CoopLocalGame::Game game(w.Deps());
    Join(w, game);
    w.SetUp(game, CoopLocalLeave::kLoadingFadeScreen);   // (no event plays)
    for (int i = 0; i < 6; i++) {
        game.See(At(10.0f));
        CHECK(game.MomentsNow().why == Why::leaving);
        CHECK(Targets(game) == 1);   // (not hidden by an event: left alone)
    }
    game.See(At(10.0f));
    CHECK(game.MomentsNow().why == Why::split);
    CHECK(w.Said("scene change: no load within 6 frames of the event's end") == 1);
}

TEST_CASE("local leave game: LICHII_COOP_LOCAL_LEAVE=0 is as before, the fade a menu and the split back before the load") {
    Env off("LICHII_COOP_LOCAL_LEAVE", "0");
    Leave w;
    CoopLocalGame::Game game(w.Deps());
    Join(w, game);
    Reasons r;
    const auto see = [&](const CoopLocalGame::Facts& f) {
        game.See(f);
        r.Note(game);
    };
    w.Event(true);
    for (int i = 0; i < 10; i++) see(At(10.0f));
    w.SetUp(game, CoopLocalLeave::kLoadingFadeScreen);
    see(At(10.0f));
    CHECK(game.MomentsNow().why == Why::menu);
    CHECK(game.MergeOn());
    for (int i = 0; i < 4; i++) see(At(10.0f));
    CHECK(game.MomentsNow().why == Why::event);
    w.Event(false);
    for (int i = 0; i < CoopLocalAway::kCutsceneSettleFrames + 3; i++) see(At(10.0f));
    CHECK(game.MomentsNow().why == Why::split);
    CHECK(game.SplitNow());
    CHECK(Targets(game) == 1);
    CHECK(w.Said("comes back beside player 1") == 1);
    w.now.loading = true;
    see(At(10.0f));
    CHECK(r.said == std::vector<Why>{Why::event, Why::menu, Why::event, Why::split, Why::load});
    CHECK(w.Said("scene change: the") == 0);
}
