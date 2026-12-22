// Tests for local co-op from the menu: the saved settings, the "press A to join" watch (lichii/hook/coop_local_join.h)
// and its live glue over the switchboard (coop_local_menu.h).
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local.h"
#include "coop_local_join.h"
#include "coop_local_menu.h"

using CoopLocalJoin::Env;
using CoopLocalJoin::Hearts;
using CoopLocalJoin::Pad;
using CoopLocalJoin::Rule;
using CoopLocalJoin::Settings;
using CoopLocalJoin::Split;
using CoopLocalJoin::Watch;

namespace {

Pad P(int slot, std::uint32_t serial, std::uint64_t buttons = 0, int npad = 0) {
    Pad p;
    p.slot = slot;
    p.serial = serial;
    p.name = "Pad " + std::to_string(slot);
    p.npad = npad;
    p.buttons = buttons;
    return p;
}
constexpr std::uint64_t kA = CoopLocalJoin::kButtonA;
constexpr std::uint64_t kDown = 1ull << 15;   // (any other button: "used")

class FakeGame final : public CoopLocal::Game {
public:
    bool in_play = true;
    std::vector<CoopLocal::Device> devices{{100, "Keyboard and mouse", true}, {1, "Pad 1", false}, {2, "Pad 2", false}};
    std::vector<std::string> log;
    bool Supported() const override { return true; }
    std::vector<CoopLocal::Device> Devices() const override { return devices; }
    bool InPlay() const override { return in_play; }
    bool Add(int player, const CoopLocal::Seat& seat) override {
        log.push_back("add " + std::to_string(player) + " on " + std::to_string(seat.device));
        return true;
    }
    Made Added(int) override { return Made::Yes; }
    bool Remove(int player) override {
        log.push_back("remove " + std::to_string(player));
        return true;
    }
    void Apply(const CoopLocal::Status& status) override {
        log.push_back("apply " + std::to_string(status.players) + (status.split == Split::Stacked ? " stacked" : " side"));
    }
};

// A Live over a fake game and fake controllers, with its own clock; the switchboard put back after.
struct Rig {
    FakeGame game;
    CoopLocal::Core core{game};
    CoopLocal::Core* before = CoopLocal::Installed().load();
    std::vector<Pad> pads{P(1, 11), P(2, 22)};
    std::int64_t now = 10000;
    int samples = 0;
    CoopLocalMenu::Live live;
    Rig() { CoopLocal::Install(&core); }
    ~Rig() { CoopLocal::Install(before); }
    void Install(Env env = {}, bool menu_on = true) {
        live.Install([this] { samples++; return pads; }, 100, env, menu_on, {}, [this] { return now; });
    }
    // One frame hook: the clock moves on, the Live and then the switchboard step.
    void Frame() {
        now += 33;
        live.Frame(game.InPlay());
        core.Frame();
    }
};

}  // namespace

TEST_CASE("local join: the settings' words, and the variables over them") {
    CHECK(CoopLocalJoin::OnWord("On") == true);
    CHECK(CoopLocalJoin::OnWord(" off ") == false);
    CHECK_FALSE(CoopLocalJoin::OnWord("maybe").has_value());
    CHECK(CoopLocalJoin::SplitWord("Side") == Split::Side);
    CHECK(CoopLocalJoin::SplitWord("top and bottom") == Split::Stacked);
    CHECK(CoopLocalJoin::SplitWord("stacked") == Split::Stacked);
    CHECK_FALSE(CoopLocalJoin::SplitWord("diagonal").has_value());
    CHECK(CoopLocalJoin::HeartsWord("Shared") == Hearts::Shared);
    CHECK(CoopLocalJoin::HeartsWord("own") == Hearts::Own);
    CHECK(std::string(CoopLocalJoin::Word(Split::Stacked)) == "stacked");
    CHECK(std::string(CoopLocalJoin::Word(Hearts::Own)) == "own");

    const Settings defaults;
    CHECK_FALSE(defaults.on);   // off by default: the game as today
    CHECK(defaults.split == Split::Side);
    CHECK(defaults.hearts == Hearts::Own);

    const Env none = CoopLocalJoin::ReadEnv(nullptr, nullptr, nullptr);
    CHECK_FALSE(none.auto_slot.has_value());
    CHECK_FALSE(none.forced_off);
    const Env slot = CoopLocalJoin::ReadEnv("2", "stacked", "shared");
    CHECK(slot.auto_slot == 2);
    Settings saved;
    saved.on = true;
    const Settings eff = CoopLocalJoin::Effective(saved, slot);
    CHECK(eff.split == Split::Stacked);
    CHECK(eff.hearts == Hearts::Shared);
    CHECK(CoopLocalJoin::ArmAtBoot(saved, none));
    CHECK_FALSE(CoopLocalJoin::ArmAtBoot(saved, slot));   // LICHII_COOP_LOCAL=<controller> starts it its own way
    CHECK(CoopLocalJoin::ReadEnv("off", nullptr, nullptr).forced_off);
    CHECK(CoopLocalJoin::ReadEnv("0", nullptr, nullptr).forced_off);
    CHECK_FALSE(CoopLocalJoin::ArmAtBoot(saved, CoopLocalJoin::ReadEnv("0", nullptr, nullptr)));
    CHECK_FALSE(CoopLocalJoin::ArmAtBoot(Settings{}, none));   // saved off: nothing at the start
}

TEST_CASE("local join: the controller just used in the menu is player 1's, and another controller's A joins") {
    Watch w;
    w.Step(1000, {P(1, 11, kDown), P(2, 22)});   // player 1 moves through the menu with pad 1
    w.Step(1100, {P(1, 11, kA), P(2, 22)});      // and presses A on the row
    w.Arm(1100, Rule::Recent);
    REQUIRE(w.Owners() == std::vector<std::uint32_t>{11});
    CHECK_FALSE(w.Step(1200, {P(1, 11), P(2, 22)}).has_value());
    CHECK_FALSE(w.Step(1300, {P(1, 11, kA), P(2, 22)}).has_value());   // player 1's A again: not a join
    CHECK(w.Armed());
    const auto join = w.Step(1400, {P(1, 11), P(2, 22, kA)});
    REQUIRE(join.has_value());
    CHECK(join->slot == 2);
    CHECK(join->serial == 22u);
    CHECK_FALSE(w.Armed());   // once
    CHECK_FALSE(w.Step(1500, {P(1, 11), P(2, 22)}).has_value());
    CHECK_FALSE(w.Step(1600, {P(1, 11), P(2, 22, kA)}).has_value());
}

TEST_CASE("local join: an A held when the watch is armed must be let go and pressed again") {
    Watch w;
    w.Step(0, {P(1, 11), P(2, 22, kA)});   // pad 2 holds A from long ago (used then, not lately)
    w.Arm(5000, Rule::Recent);
    CHECK(w.Owners().empty());
    CHECK_FALSE(w.Step(5100, {P(1, 11), P(2, 22, kA)}).has_value());   // still held
    CHECK_FALSE(w.Step(5200, {P(1, 11), P(2, 22)}).has_value());       // let go
    const auto join = w.Step(5300, {P(1, 11), P(2, 22, kA)});
    REQUIRE(join.has_value());
    CHECK(join->slot == 2);
}

TEST_CASE("local join: a controller used long before the watch is armed is not player 1's") {
    Watch w;
    w.Step(1000, {P(1, 11, kDown)});
    w.Step(1100, {P(1, 11)});
    w.Arm(1000 + CoopLocalJoin::kRecentMs + 500, Rule::Recent);
    CHECK(w.Owners().empty());   // (the keyboard and mouse moved through the menu: any controller's A joins)
    const auto join = w.Step(4000, {P(1, 11, kA)});
    REQUIRE(join.has_value());
    CHECK(join->slot == 1);
}

TEST_CASE("local join: at the start of play the last controller used is player 1's") {
    Watch w;
    w.Step(100, {P(1, 11, kDown), P(2, 22)});
    w.Step(200, {P(1, 11), P(2, 22, kDown)});   // pad 2 was used later than pad 1...
    w.Step(300, {P(1, 11, kA), P(2, 22)});      // ...but pad 1 chose the file
    w.Step(400, {P(1, 11), P(2, 22)});
    w.Arm(60000, Rule::Last);   // (the scene took long to load: Last does not care how long ago)
    REQUIRE(w.Owners() == std::vector<std::uint32_t>{11});
    CHECK_FALSE(w.Step(60100, {P(1, 11, kA), P(2, 22)}).has_value());
    const auto join = w.Step(60200, {P(1, 11), P(2, 22, kA)});
    REQUIRE(join.has_value());
    CHECK(join->slot == 2);
}

TEST_CASE("local join: a seat's controller, a disarmed watch and a frame not in play never join") {
    Watch w;
    w.Step(0, {P(1, 11), P(2, 22), P(3, 33, 0, 1)});
    CHECK_FALSE(w.Step(100, {P(1, 11), P(2, 22, kA), P(3, 33, 0, 1)}).has_value());   // not armed
    w.Step(200, {P(1, 11), P(2, 22), P(3, 33, 0, 1)});
    w.Arm(10000, Rule::Recent);
    CHECK_FALSE(w.Step(10100, {P(1, 11), P(2, 22), P(3, 33, kA, 1)}).has_value());   // Npad No.2 is a seat's
    CHECK_FALSE(w.Step(10200, {P(1, 11), P(2, 22, kA), P(3, 33, 0, 1)}, false).has_value());   // not in play
    CHECK(w.Armed());
    CHECK_FALSE(w.Step(10300, {P(1, 11), P(2, 22, kA), P(3, 33, 0, 1)}).has_value());   // the same press: no edge
    w.Step(10400, {P(1, 11), P(2, 22), P(3, 33, 0, 1)});
    const auto join = w.Step(10500, {P(1, 11), P(2, 22, kA), P(3, 33, 0, 1)});
    REQUIRE(join.has_value());
    CHECK(join->slot == 2);
}

TEST_CASE("local join: a parked controller can join, and one that comes back is seen afresh") {
    Watch w;
    w.Step(0, {P(1, 11), P(2, 22, 0, 4)});
    w.Arm(10000, Rule::Recent);
    w.Step(10100, {P(1, 11)});                                           // pad 2 unplugged
    CHECK_FALSE(w.Step(10200, {P(1, 11), P(2, 23, kA, 4)}).has_value());   // back with A held: first seen
    CHECK_FALSE(w.Step(10300, {P(1, 11), P(2, 23, 0, 4)}).has_value());
    const auto join = w.Step(10400, {P(1, 11), P(2, 23, kA, 4)});
    REQUIRE(join.has_value());
    CHECK(join->serial == 23u);
}

TEST_CASE("local menu: turned on, player 2's A starts local co-op on that controller with the saved split") {
    Rig r;
    r.Install();
    Settings s;
    s.on = true;
    s.split = Split::Stacked;
    r.live.SetSaved(s, false);
    r.pads = {P(1, 11, kDown), P(2, 22)};
    r.live.Feed();   // (the menu's page drawn: player 1 used pad 1)
    r.pads = {P(1, 11), P(2, 22)};
    r.live.Arm();
    CHECK(r.live.Get().p2 == CoopLocalMenu::Player2::Watching);
    r.Frame();
    r.pads = {P(1, 11, kA), P(2, 22)};
    r.Frame();
    CHECK(r.live.Get().p2 == CoopLocalMenu::Player2::Watching);   // player 1's own A
    r.pads = {P(1, 11), P(2, 22, kA)};
    r.Frame();
    CHECK(r.game.log == std::vector<std::string>{"add 1 on 2", "apply 2 stacked"});
    const CoopLocalMenu::Snapshot now = r.live.Get();
    CHECK(now.p2 == CoopLocalMenu::Player2::Joined);
    CHECK(now.pad == "Pad 2");
    CHECK(now.why.empty());
    const CoopLocal::Status st = CoopLocal::Get();
    CHECK(st.seat[0].device == 100);   // player 1 keeps the keyboard (and its own pad: coop_local_bind.h)
    CHECK(st.seat[1].device == 2);
    // A split change on the menu counts at once.
    s.split = Split::Side;
    r.live.SetSaved(s, false);
    r.Frame();
    CHECK(r.game.log.back() == "apply 2 side");
}

TEST_CASE("local menu: Leave and turning it off stop local co-op, and nothing joins until the next join") {
    Rig r;
    r.Install();
    Settings s;
    s.on = true;
    r.live.SetSaved(s, false);
    r.live.Arm();
    r.Frame();
    r.pads = {P(1, 11), P(2, 22, kA)};
    r.Frame();
    REQUIRE(r.live.Get().p2 == CoopLocalMenu::Player2::Joined);
    r.live.Leave();
    r.Frame();
    CHECK(r.game.log.back() == "apply 0 side");
    CHECK(r.live.Get().p2 == CoopLocalMenu::Player2::Idle);
    r.pads = {P(1, 11), P(2, 22)};
    r.Frame();
    r.pads = {P(1, 11), P(2, 22, kA)};
    r.Frame();
    CHECK(r.live.Get().p2 == CoopLocalMenu::Player2::Idle);   // no join without Arm
    // Joined again, then the Local co-op row turned off. (A controller pressed as the watch is armed is player 1's:
    // pad 2 lets go first, and the arming is long after its last press.)
    r.pads = {P(1, 11), P(2, 22)};
    r.Frame();
    r.now += 2 * CoopLocalJoin::kRecentMs;
    r.live.Arm();
    r.Frame();
    r.pads = {P(1, 11), P(2, 22, kA)};
    r.Frame();
    REQUIRE(r.live.Get().p2 == CoopLocalMenu::Player2::Joined);
    s.on = false;
    r.live.SetSaved(s, false);
    r.Frame();
    CHECK(r.live.Get().p2 == CoopLocalMenu::Player2::Idle);
    CHECK(r.game.log.back() == "apply 0 side");
    r.live.Arm();   // (off: a join is not offered)
    CHECK(r.live.Get().p2 == CoopLocalMenu::Player2::Idle);
}

TEST_CASE("local menu: local_coop on at the start watches from the first frame in play, the file's controller is player 1's") {
    Rig r;
    Settings s;
    s.on = true;
    r.live.SetSaved(s, true);   // (the module's start: before the game side installs)
    r.Install();
    r.game.in_play = false;
    r.pads = {P(1, 11, kA), P(2, 22)};   // the file chosen with pad 1 at the title
    r.Frame();
    r.pads = {P(1, 11), P(2, 22)};
    r.Frame();
    CHECK(r.live.Get().p2 == CoopLocalMenu::Player2::Watching);
    CHECK(r.game.log.empty());
    r.game.in_play = true;
    r.Frame();
    r.pads = {P(1, 11, kA), P(2, 22)};
    r.Frame();
    CHECK(r.game.log.empty());   // player 1's A in play: not a join
    r.pads = {P(1, 11), P(2, 22, kA)};
    r.Frame();
    CHECK(r.game.log == std::vector<std::string>{"add 1 on 2", "apply 2 side"});
}

TEST_CASE("local menu: saved off, LICHII_COOP_LOCAL set, or LICHII_COOP_LOCAL_MENU off: nothing is sampled at the start") {
    SUBCASE("saved off (the default)") {
        Rig r;
        r.live.SetSaved(Settings{}, true);
        r.Install();
        for (int i = 0; i < 5; i++) r.Frame();
        CHECK(r.samples == 0);
        CHECK(r.live.Get().available);
        CHECK(r.live.Get().p2 == CoopLocalMenu::Player2::Idle);
    }
    SUBCASE("LICHII_COOP_LOCAL=2") {
        Rig r;
        Settings s;
        s.on = true;
        r.live.SetSaved(s, true);
        r.Install(CoopLocalJoin::ReadEnv("2", nullptr, nullptr));
        for (int i = 0; i < 5; i++) r.Frame();
        CHECK(r.samples == 0);
    }
    SUBCASE("LICHII_COOP_LOCAL=off") {
        Rig r;
        Settings s;
        s.on = true;
        r.live.SetSaved(s, true);
        r.Install(CoopLocalJoin::ReadEnv("off", nullptr, nullptr));
        for (int i = 0; i < 5; i++) r.Frame();
        CHECK(r.samples == 0);
    }
    SUBCASE("LICHII_COOP_LOCAL_MENU=0") {
        Rig r;
        Settings s;
        s.on = true;
        r.live.SetSaved(s, true);
        r.Install({}, false);
        r.live.Feed();
        r.live.Arm();
        for (int i = 0; i < 5; i++) r.Frame();
        CHECK(r.samples == 0);
        CHECK_FALSE(r.live.Get().available);   // (the page: the old placeholder)
    }
}

TEST_CASE("local menu: the hearts and the split that count are the saved ones with the variables over them") {
    Rig r;
    r.Install(CoopLocalJoin::ReadEnv(nullptr, "stacked", nullptr));
    Settings s;
    s.hearts = Hearts::Shared;
    r.live.SetSaved(s, false);
    CHECK(r.live.Effective().hearts == Hearts::Shared);
    CHECK(r.live.Effective().split == Split::Stacked);
    CHECK(r.live.Get().env.split.has_value());
    CHECK_FALSE(r.live.Get().env.hearts.has_value());
}

TEST_CASE("local join: boot auto-watch protects sole pad and tracks Steam Input rename/reconnect") {
    Watch w;
    // Sole connected pad at boot without prior press: never stolen for P2 under Rule::Last.
    w.Step(100, {P(1, 11)});
    w.Arm(200, Rule::Last);
    REQUIRE(w.Owners() == std::vector<std::uint32_t>{11});
    CHECK_FALSE(w.Step(300, {P(1, 11, kA)}).has_value());
    // Steam Input renames pad 1 live and reconnects on slot 1 with a new serial: still protected as P1.
    Pad renamed = P(1, 11);
    renamed.name = "Nintendo Switch Pro Controller";
    w.Step(400, {renamed});
    Pad reconnected = P(1, 12);
    reconnected.name = "Nintendo Switch Pro Controller";
    w.Step(500, {reconnected});
    CHECK_FALSE(w.Step(600, {P(1, 12, kA)}).has_value());
    // Second controller arrives late and presses A: joins cleanly as P2!
    w.Step(700, {reconnected, P(2, 22)});
    const auto join = w.Step(800, {reconnected, P(2, 22, kA)});
    REQUIRE(join.has_value());
    CHECK(join->slot == 2);
    CHECK(join->serial == 22u);
}
