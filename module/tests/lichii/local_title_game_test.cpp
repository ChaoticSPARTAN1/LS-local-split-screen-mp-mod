// Tests for the title gate's wiring in coop_local_game.cpp (lichii/hook/coop_local_title.h): pause > Title Screen with
// player 2 in, then Load. Credit: ChaoticSPARTAN1.
#include <cstdint>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_game.h"
#include "coop_local_title.h"

namespace {

constexpr std::uint64_t kP1 = 0x5400000, kP1b = 0x5480000;

// The Game with one seat, a game_now dep (player 1's Player) and no other memory.
struct Seat1 {
    std::vector<CoopLocalGame::Pad> pads{{1, 12, "Pad B", 0}};
    std::vector<CoopPuppet::Director::SlotView> slots;
    std::vector<std::string> log;
    CoopLocalGame::Deps::GameNow now{false, "LinkHouse", kP1};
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
        d.main_base = [] { return std::uint64_t{0x1000000}; };
        d.read = [](std::uint64_t, void*, std::size_t) { return false; };
        d.log = [this](const std::string& line) { log.push_back(line); };
        d.game_now = [this] { return now; };
        return d;
    }
    bool Said(const std::string& part) const {
        for (const auto& l : log)
            if (l.find(part) != std::string::npos) return true;
        return false;
    }
};

CoopLocalGame::Facts At(float x) {
    CoopLocalGame::Facts f;
    f.game = true;
    f.position = CoopPuppet::Vec3{x, 0.0f, 20.0f};
    return f;
}

std::size_t Targets(const CoopLocalGame::Game& game) {
    CoopPuppet::Input input;
    game.AddTargets(input);
    return input.targets.size();
}

}  // namespace

TEST_CASE("local title game: Title Screen with player 2 in, then Load: no target while the GameUI place is stale") {
    Seat1 w;
    CoopLocalGame::Game game(w.Deps());
    game.See(At(-15.14f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.See(At(-15.14f));
    CHECK(Targets(game) == 1);
    CHECK_FALSE(game.TitleHold());
    // The title: the game's own player 1 Player is gone, but the GameUI copy still gives its last place (RC1 R14).
    w.now.first_actor = 0;
    for (int i = 0; i < 600; i++) {
        game.See(At(-15.14f));
        if (i >= CoopLocalTitle::kAbsentFrames - 1) {
            CHECK(game.TitleHold());
            CHECK(Targets(game) == 0);
        }
    }
    CHECK(w.Said("title gate: player 1's own Player is gone"));
    // Load: the game makes player 1's Player in the same scene. Held while it settles, then player 2 beside it.
    w.now.first_actor = kP1b;
    int frames = 0;
    while (game.TitleHold() || frames == 0) {
        CHECK(Targets(game) == 0);
        game.See(At(-15.14f));
        if (++frames > 200) break;
    }
    CHECK(frames == CoopLocalTitle::TheSwitches().settle + 1);
    CHECK(w.Said("title gate: player 1 stands in play again"));
    CoopPuppet::Input input;
    game.AddTargets(input);
    REQUIRE(input.targets.size() == 1);
    CHECK(input.targets[0].number == CoopLocalGame::LocalNumber(1));
    CHECK(input.targets[0].position[1] == doctest::Approx(0.0f));
}

TEST_CASE("local title game: player 1's Player made early in a long load: held until settle frames after the load") {
    Seat1 w;
    CoopLocalGame::Game game(w.Deps());
    game.See(At(-15.14f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.See(At(-15.14f));
    REQUIRE(Targets(game) == 1);
    w.now.first_actor = 0;
    for (int i = 0; i < 200; i++) game.See(At(-15.14f));
    REQUIRE(game.TitleHold());
    // Load: the game's player 1 Player exists, frozen on the black screen, while Sequence_IsLoadingBanc stays set.
    w.now.first_actor = kP1b;
    w.now.loading = true;
    for (int i = 0; i < 200; i++) {
        game.See(At(-15.14f));
        CHECK(game.TitleHold());
        CHECK(Targets(game) == 0);
    }
    CHECK_FALSE(w.Said("title gate: player 1 stands in play again"));
    w.now.loading = false;
    int frames = 0;
    while (game.TitleHold() || frames == 0) {
        CHECK(Targets(game) == 0);
        game.See(At(-15.14f));
        if (++frames > 200) break;
    }
    CHECK(frames == CoopLocalTitle::TheSwitches().settle + 1);
    CHECK(w.Said("title gate: player 1 stands in play again"));
    CHECK(Targets(game) == 1);
}

TEST_CASE("local title game: with no game memory (known false) the gate never holds, as RC1") {
    Seat1 w;
    w.now.known = false;
    w.now.first_actor = 0;
    CoopLocalGame::Game game(w.Deps());
    game.See(At(10.0f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    for (int i = 0; i < 100; i++) game.See(At(10.0f));
    CHECK_FALSE(game.TitleHold());
    CHECK(Targets(game) == 1);
}
