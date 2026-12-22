// Tests for local co-op's input routing and its game side
// (lichii/hook/coop_local_input.h, coop_local_game.h).
#include <algorithm>
#include <ostream>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_game.h"
#include "coop_local_input.h"
#include "coop_local_net.h"
#include "coop_local_probe.h"
#include "coop_player_input.h"

using CoopLocalGame::Facts;
using CoopLocalGame::Pad;
using CoopLocalGame::kKeyboardSlot;
using CoopLocalGame::LocalNumber;
using CoopPuppet::Phase;
using SlotView = CoopPuppet::Director::SlotView;

namespace {

// Guest memory as a map of 8-byte words; anything else is unmapped.
struct Memory {
    std::map<std::uint64_t, std::uint64_t> words;
    bool Read(std::uint64_t address, void* out, std::size_t size) const {
        if (size != 8) return false;
        const auto it = words.find(address);
        if (it == words.end()) return false;
        std::memcpy(out, &it->second, 8);
        return true;
    }
    // An AI node whose actor is `actor`: [[[node+8]+8]+0x1f0].
    void Node(std::uint64_t node, std::uint64_t actor) {
        words[node + 8] = node + 0x1000;
        words[node + 0x1000 + 8] = node + 0x2000;
        words[node + 0x2000 + 0x1f0] = actor;
    }
};

struct World {
    std::vector<Pad> pads{{0, 11, "Pad A", 0}, {1, 12, "Pad B", 0}, {2, 13, "Pad C", 0}};
    std::vector<SlotView> slots;
    std::vector<std::string> log;
    Memory memory;
    bool wraps = true;
    std::vector<std::string> takes;

    CoopLocalGame::Deps Deps() {
        CoopLocalGame::Deps d;
        d.pads = [this] { return pads; };
        d.take = [this](int slot, std::uint32_t serial, int npad) {
            for (Pad& p : pads)
                if (p.slot == slot && p.serial == serial) {
                    p.npad = npad;
                    takes.push_back(std::to_string(slot) + "->" + std::to_string(npad));
                    return true;
                }
            return false;
        };
        d.wraps = [this] { return wraps; };
        d.slots = [this] { return slots; };
        d.read = [this](std::uint64_t a, void* out, std::size_t n) { return memory.Read(a, out, n); };
        d.log = [this](const std::string& line) { log.push_back(line); };
        return d;
    }
    void Live(std::uint8_t number, std::uint64_t actor) {
        SlotView s;
        s.number = number;
        s.phase = Phase::live;
        s.actor = actor;
        slots.push_back(s);
    }
};

Facts InPlay() {
    Facts f;
    f.game = true;
    f.position = CoopPuppet::Vec3{10.0f, 0.0f, 20.0f};
    return f;
}

CoopLocal::Seat SeatOn(int device) {
    CoopLocal::Seat s;
    s.device = device;
    return s;
}

}  // namespace

TEST_CASE("local input: the manager's controller slots are where getController reads them") {
    using CoopLocalInput::ControllerSlot;
    CHECK(ControllerSlot(0) == 0xb0);
    CHECK(ControllerSlot(1) == 0x110);
    CHECK(ControllerSlot(2) == 0x118);
    CHECK(ControllerSlot(3) == 0x120);
    CHECK(ControllerSlot(4) == 0xb8);
    CHECK(ControllerSlot(9) == 0x110);
    CHECK(CoopLocalInput::ControllerFor(1) == 1);
    CHECK(CoopLocalInput::ControllerFor(3) == 3);
}

TEST_CASE("local input: players are found by their actor, 0 for anyone else") {
    CoopLocalInput::Players players;
    CHECK_FALSE(players.Any());
    players.Set(1, 0x1000);
    players.Set(3, 0x3000);
    players.Set(4, 0x4000);   // (no such player: ignored)
    players.Set(0, 0x5000);
    CHECK(players.Any());
    CHECK(players.Of(0x1000) == 1);
    CHECK(players.Of(0x3000) == 3);
    CHECK(players.Of(0x4000) == 0);
    CHECK(players.Of(0x5000) == 0);
    CHECK(players.Of(0) == 0);
    players.Set(1, 0);
    CHECK(players.Of(0x1000) == 0);
    players.Clear();
    CHECK_FALSE(players.Any());
}

TEST_CASE("local input: only an extra player's read of controller 0 is turned, and only to a controller the game has") {
    CoopLocalInput::Thread t;
    const auto all = [](std::uint32_t) { return true; };
    const auto none = [](std::uint32_t) { return false; };
    CHECK_FALSE(t.ControllerGet(0, all).has_value());   // nobody reading
    t.Read(0, 0);                                      // the first Link reads
    CHECK_FALSE(t.ControllerGet(0, all).has_value());
    t.Read(1, 0);
    t.Read(0, 2);                                      // local player 2 reads
    CHECK(t.ControllerGet(0, all) == 2u);
    CHECK_FALSE(t.ControllerGet(1, all).has_value());  // (another index asked: left alone)
    CHECK_FALSE(t.ControllerGet(0, none).has_value()); // the game has no controller 2
    t.Read(1, 0);
    CHECK(t.Reading() == 0);
    CHECK_FALSE(t.ControllerGet(0, all).has_value());  // a menu's read after it: controller 0
}

TEST_CASE("local game: devices are the keyboard and the pads, supported only with the pads and the wraps") {
    World w;
    CoopLocalGame::Game game(w.Deps());
    CHECK(game.Supported());
    const auto devices = game.Devices();
    REQUIRE(devices.size() == 4);
    CHECK(devices[0].slot == kKeyboardSlot);
    CHECK(devices[0].keyboard);
    CHECK(devices[2].name == "Pad B");
    w.wraps = false;
    CHECK_FALSE(game.Supported());
    CoopLocalGame::Deps none;
    CoopLocalGame::Game bare(std::move(none));
    CHECK_FALSE(bare.Supported());
    CHECK(bare.Devices().size() == 1);
}

TEST_CASE("local game: a second player takes its pad, is planned beside the first Link and is made by the Director") {
    World w;
    CoopLocalGame::Game game(w.Deps());
    CHECK_FALSE(game.InPlay());
    game.See(InPlay());
    CHECK(game.InPlay());
    REQUIRE(game.Add(1, SeatOn(1)));
    CHECK(w.takes == std::vector<std::string>{"1->1"});
    CoopPuppet::Input input;
    game.AddTargets(input);
    REQUIRE(input.targets.size() == 1);
    const auto& t = input.targets[0];
    CHECK(t.number == LocalNumber(1));
    CHECK(t.number == 17);
    CHECK(t.actor == "Player_Child");
    CHECK(t.position == CoopPuppet::Vec3{10.0f, 0.0f, 20.0f});
    CHECK(t.color.has_value());
    CHECK(game.Added(1) == CoopLocal::Game::Made::Pending);
    w.Live(17, 0xabc0);
    CHECK(game.Added(1) == CoopLocal::Game::Made::Yes);
    CHECK(game.Players().Of(0xabc0) == 1);
}

TEST_CASE("local game: the keyboard, a missing pad or no wraps cannot make a second player") {
    World w;
    CoopLocalGame::Game game(w.Deps());
    game.See(InPlay());
    CHECK_FALSE(game.Add(1, SeatOn(kKeyboardSlot)));
    CHECK_FALSE(game.Add(1, SeatOn(7)));
    CHECK_FALSE(game.Add(0, SeatOn(1)));
    CHECK_FALSE(game.Add(4, SeatOn(1)));
    w.wraps = false;
    CHECK_FALSE(game.Add(1, SeatOn(1)));
    CHECK(w.takes.empty());
    CoopPuppet::Input input;
    game.AddTargets(input);
    CHECK(input.targets.empty());
}

TEST_CASE("local game: local players' numbers are past every session number") {
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        CHECK(LocalNumber(k) > coop::protocol::kMaxPlayers);
        CHECK(LocalNumber(k) < 32);
    }
    CHECK(LocalNumber(1) != LocalNumber(2));
}

TEST_CASE("local game: removing gives the pad back and waits for the Director to delete the Player") {
    World w;
    CoopLocalGame::Game game(w.Deps());
    game.See(InPlay());
    REQUIRE(game.Add(1, SeatOn(2)));
    w.Live(17, 0x7000);
    REQUIRE(game.Added(1) == CoopLocal::Game::Made::Yes);
    CHECK_FALSE(game.Remove(1));   // still live
    CHECK(w.takes == std::vector<std::string>{"2->1", "2->0"});
    CHECK(game.Players().Of(0x7000) == 0);
    CoopPuppet::Input input;
    game.AddTargets(input);
    CHECK(input.targets.empty());   // no longer planned: the Director deletes it
    w.slots[0].phase = Phase::idle;
    CHECK(game.Remove(1));
    CHECK(w.takes.size() == 2);     // (given back once)
}

TEST_CASE("local game: a new scene's Player is followed, and a changed device is taken in its place") {
    World w;
    CoopLocalGame::Game game(w.Deps());
    game.See(InPlay());
    REQUIRE(game.Add(1, SeatOn(0)));
    w.Live(17, 0x1111);
    game.See(InPlay());
    CHECK(game.Players().Of(0x1111) == 1);
    w.slots[0].actor = 0x2222;   // made again in the next scene
    game.See(InPlay());
    CHECK(game.Players().Of(0x1111) == 0);
    CHECK(game.Players().Of(0x2222) == 1);
    CoopLocal::Status status;
    status.state = CoopLocal::State::On;
    status.players = 2;
    status.seat[0] = SeatOn(kKeyboardSlot);
    status.seat[1] = SeatOn(2);
    status.seat[1].color = 0x123456u;
    game.Apply(status);
    CHECK(w.takes == std::vector<std::string>{"0->1", "0->0", "2->1"});
    CoopPuppet::Input input;
    game.AddTargets(input);
    REQUIRE(input.targets.size() == 1);
    CHECK(input.targets[0].color == 0x123456u);
}

TEST_CASE("local game: the wraps turn only the extra player's controller reads, and only to a controller that exists") {
    World w;
    CoopLocalGame::Game game(w.Deps());
    game.See(InPlay());
    REQUIRE(game.Add(1, SeatOn(1)));
    w.Live(17, 0x9000);
    game.See(InPlay());
    w.memory.Node(0x100000, 0x9000);   // the extra player's AI node
    w.memory.Node(0x200000, 0x8000);   // the first Link's
    const std::uint64_t manager = 0x300000;
    w.memory.words[manager + 0x110] = 0x310000;   // controller 1 exists

    std::uint64_t x[32] = {};
    const auto read_and_ask = [&](std::uint64_t node, std::uint32_t wrap) {
        x[19] = node;
        game.Wrap(wrap, 0, x);
        std::uint64_t get[32] = {};
        get[0] = manager;
        get[1] = 0xdead'0000'0000ull;   // (the upper half is not the index: kept)
        get[2] = 0x1234;
        game.Wrap(CoopPlayerInput::kWrapControllerGet, 0, get);
        game.Wrap(CoopPlayerInput::kWrapControllerGet, 1, get);
        game.Wrap(wrap, 1, x);
        return get[1];
    };
    CHECK(read_and_ask(0x100000, CoopPlayerInput::kWrapButtons) == 0xdead'0000'0001ull);
    CHECK(read_and_ask(0x100000, CoopPlayerInput::kWrapSticks) == 0xdead'0000'0001ull);
    CHECK(read_and_ask(0x200000, CoopPlayerInput::kWrapButtons) == 0xdead'0000'0000ull);
    CHECK(read_and_ask(0x400000, CoopPlayerInput::kWrapButtons) == 0xdead'0000'0000ull);   // (unmapped node)
    // After the read: a menu's controller 0 is controller 0.
    std::uint64_t menu[32] = {};
    menu[0] = manager;
    game.Wrap(CoopPlayerInput::kWrapControllerGet, 0, menu);
    CHECK(menu[1] == 0);
    // No controller 1 in the manager: the Player keeps controller 0, said once.
    w.memory.words.erase(manager + 0x110);
    CHECK(read_and_ask(0x100000, CoopPlayerInput::kWrapButtons) == 0xdead'0000'0000ull);
    CHECK(read_and_ask(0x100000, CoopPlayerInput::kWrapButtons) == 0xdead'0000'0000ull);
    int said = 0;
    for (const auto& line : w.log) said += line.find("has no controller 1") != std::string::npos;
    CHECK(said == 1);
}

namespace {

// Guest memory as bytes at addresses, for the probe.
struct Bytes {
    std::map<std::uint64_t, std::uint8_t> at;
    void Put(std::uint64_t address, const void* data, std::size_t n) {
        const auto* p = static_cast<const std::uint8_t*>(data);
        for (std::size_t i = 0; i < n; i++) at[address + i] = p[i];
    }
    void Word(std::uint64_t address, std::uint64_t v) { Put(address, &v, 8); }
    bool Read(std::uint64_t address, void* out, std::size_t n) const {
        auto* p = static_cast<std::uint8_t*>(out);
        for (std::size_t i = 0; i < n; i++) {
            const auto it = at.find(address + i);
            p[i] = it == at.end() ? 0 : it->second;   // (unwritten bytes read as 0, as a zeroed heap)
        }
        return true;
    }
};

}  // namespace

TEST_CASE("local probe: each layer's name, camera and viewport-looking floats are logged") {
    namespace a = CoopLocalProbe::addr;
    const std::uint64_t main = 0x80020000;
    Bytes m;
    const std::uint64_t owner = 0x10000000, array = 0x10001000, layer = 0x10002000, camera = 0x10003000;
    m.Word(main + a::kLayers, owner);
    m.Word(owner, main + 0x123450);
    const std::uint32_t count = 2;
    m.Put(owner + a::kLayerCount, &count, 4);
    m.Word(owner + a::kLayerArray, array);
    m.Word(array, layer);   // id 0; id 1 empty
    m.Word(layer, main + 0x200000);
    m.Word(layer + a::kLayerCamera, camera);
    m.Word(camera, main + a::kLookAtCamera);
    m.Put(layer + a::kLayerName, "Main_3D_0", 10);
    const float viewport[4] = {0.0f, 0.0f, 1920.0f, 1080.0f};
    m.Put(layer + 0x300, viewport, sizeof viewport);
    const auto read = [&m](std::uint64_t ad, void* out, std::size_t n) { return m.Read(ad, out, n); };
    const auto lines = CoopLocalProbe::Layers(read, main);
    REQUIRE(lines.size() == 2);
    CHECK(lines[0].find("count 2") != std::string::npos);
    CHECK(lines[0].find("vtable main+0x123450") != std::string::npos);
    CHECK(lines[1].find("layer 0 ") == 0);
    CHECK(lines[1].find("\"Main_3D_0\"") != std::string::npos);
    CHECK(lines[1].find("(LookAtCamera)") != std::string::npos);
    CHECK(lines[1].find("+0x300 (0 0 1920 1080)") != std::string::npos);
}

TEST_CASE("local probe: a name behind a string object, the controllers, and no owner") {
    namespace a = CoopLocalProbe::addr;
    const std::uint64_t main = 0x80020000;
    Bytes m;
    const auto read = [&m](std::uint64_t ad, void* out, std::size_t n) { return m.Read(ad, out, n); };
    CHECK(CoopLocalProbe::Layers(read, main) == std::vector<std::string>{"layers: no owner at main+0x4e81cf0"});
    CHECK(CoopLocalProbe::Controllers(read, main) ==
          std::vector<std::string>{"controllers: no manager at main+0x4e92f10"});
    const std::uint64_t layer = 0x20000000;
    m.Word(layer + a::kLayerName, main + 0x777000);   // (a vtable: no text)
    m.Word(layer + a::kLayerName + 8, 0x20100000);
    m.Put(0x20100000, "UI_2D", 6);
    CHECK(CoopLocalProbe::LayerName(read, layer) == "UI_2D");
    CHECK(CoopLocalProbe::LayerName(read, 0x30000000) == "?");
    const std::uint64_t manager = 0x40000000;
    m.Word(main + a::kControllers, manager);
    m.Word(manager + 0xb0, 0x40100000);
    m.Word(manager + 0x110, 0x40200000);
    m.Word(0x40200000, main + 0x500);
    const auto lines = CoopLocalProbe::Controllers(read, main);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("0: 0x40100000") != std::string::npos);
    CHECK(lines[0].find("1: 0x40200000 vtable main+0x500") != std::string::npos);
    CHECK(lines[0].find("2: 0 ") != std::string::npos);
}

TEST_CASE("local probe: what looks like a viewport") {
    const float whole[4] = {0, 0, 1280, 720};
    const float unit[4] = {0, 0, 1, 1};
    const float half[4] = {640, 0, 640, 720};
    const float small[4] = {0, 0, 8, 8};
    const float fraction[4] = {0, 0, 1280.5f, 720};
    const float negative[4] = {-1, 0, 1280, 720};
    CHECK(CoopLocalProbe::LooksLikeViewport(whole));
    CHECK(CoopLocalProbe::LooksLikeViewport(unit));
    CHECK(CoopLocalProbe::LooksLikeViewport(half));
    CHECK_FALSE(CoopLocalProbe::LooksLikeViewport(small));
    CHECK_FALSE(CoopLocalProbe::LooksLikeViewport(fraction));
    CHECK_FALSE(CoopLocalProbe::LooksLikeViewport(negative));
}

namespace {

struct Wire {
    std::vector<coop::protocol::Message> sent;
    CoopLocalNet::Seats::Send Send() {
        return [this](const coop::protocol::Message& m) {
            sent.push_back(m);
            return true;
        };
    }
};

std::vector<CoopLocalGame::SeatNow> OneSeat(const std::string& name = "Saria") {
    return {{1, 0x1000, name, std::nullopt}};
}

}  // namespace

TEST_CASE("local net: a seat in play asks for a number once connected, again every 3 s until answered") {
    using coop::protocol::LocalJoin;
    CoopLocalNet::Seats seats;
    Wire w;
    seats.Frame(false, OneSeat(), 1000, w.Send());
    CHECK(w.sent.empty());   // not connected: nothing
    seats.Frame(true, OneSeat(), 1000, w.Send());
    REQUIRE(w.sent.size() == 1);
    CHECK(w.sent[0] == coop::protocol::Message{LocalJoin{1, "Saria"}});
    seats.Frame(true, OneSeat(), 2000, w.Send());
    CHECK(w.sent.size() == 1);
    seats.Frame(true, OneSeat(), 4000, w.Send());
    CHECK(w.sent.size() == 2);   // asked again
    seats.Answer({1, 7, coop::protocol::RefuseReason::server_full});
    CHECK(seats.Number(1) == 7);
    seats.Frame(true, OneSeat(), 9000, w.Send());
    CHECK(w.sent.size() == 2);   // in: no more asking
    CHECK_FALSE(seats.Number(2).has_value());
}

TEST_CASE("local net: a seat out of play leaves, a refusal stops asking until the next connection") {
    using coop::protocol::LocalLeave;
    std::vector<std::string> log;
    CoopLocalNet::Seats seats([&log](const std::string& line) { log.push_back(line); });
    Wire w;
    seats.Frame(true, OneSeat(), 0, w.Send());
    seats.Answer({1, 7, coop::protocol::RefuseReason::server_full});
    seats.Frame(true, {}, 100, w.Send());
    REQUIRE(w.sent.size() == 2);
    CHECK(w.sent[1] == coop::protocol::Message{LocalLeave{1}});
    CHECK_FALSE(seats.Number(1).has_value());
    // In again, refused: no more asking on this connection.
    w.sent.clear();
    seats.Frame(true, OneSeat("Navi"), 200, w.Send());
    seats.Answer({1, 0, coop::protocol::RefuseReason::name_taken});
    seats.Frame(true, OneSeat("Navi"), 9000, w.Send());
    CHECK(w.sent.size() == 1);
    CHECK(log.back().find("plays here only: its name is taken") != std::string::npos);
    // A new connection: asks again.
    seats.Welcomed();
    seats.Frame(true, OneSeat("Navi"), 9100, w.Send());
    CHECK(w.sent.size() == 2);
}

TEST_CASE("local net: a number for a seat that left meanwhile is given back, and a reconnect forgets numbers") {
    CoopLocalNet::Seats seats;
    Wire w;
    seats.Frame(true, OneSeat(), 0, w.Send());   // asks
    seats.Frame(true, {}, 10, w.Send());         // left play before the answer
    CHECK(w.sent.size() == 1);
    seats.Answer({1, 9, coop::protocol::RefuseReason::server_full});
    CHECK_FALSE(seats.Number(1).has_value());
    seats.Frame(true, {}, 20, w.Send());
    REQUIRE(w.sent.size() == 2);
    CHECK(w.sent[1] == coop::protocol::Message{coop::protocol::LocalLeave{1}});
    // Reconnect: the number is gone, asked for again.
    seats.Frame(true, OneSeat(), 30, w.Send());
    seats.Answer({1, 4, coop::protocol::RefuseReason::server_full});
    CHECK(seats.Number(1) == 4);
    seats.Welcomed();
    CHECK_FALSE(seats.Number(1).has_value());
    // Wrap: only a joined seat's own kinds.
    seats.Answer({1, 4, coop::protocol::RefuseReason::server_full});
    const auto wrapped = seats.Wrap(1, coop::protocol::PlayerStatus{0, 0});
    REQUIRE(wrapped.has_value());
    CHECK(std::holds_alternative<coop::protocol::LocalMessage>(*wrapped));
    CHECK_FALSE(seats.Wrap(1, coop::protocol::Chat{0, "hi"}).has_value());
    CHECK_FALSE(seats.Wrap(2, coop::protocol::PlayerStatus{0, 0}).has_value());
}

TEST_CASE("local game: a pad that reconnects into its slot is taken again for its player") {
    World w;
    CoopLocalGame::Game game(w.Deps());
    game.See(InPlay());
    REQUIRE(game.Add(1, SeatOn(1)));
    CHECK(w.pads[1].npad == 1);
    game.See(InPlay());
    CHECK(w.takes.size() == 1);   // (nothing changed: nothing taken)
    // Hookshot: a new opening in slot 1, given back to player 1's pad.
    w.pads[1].serial = 99;
    w.pads[1].npad = 0;
    game.See(InPlay());
    CHECK(w.takes == std::vector<std::string>{"1->1", "1->1"});
    CHECK(w.pads[1].npad == 1);
    game.See(InPlay());
    CHECK(w.takes.size() == 2);
    // Gone from its slot: nothing to take until it is back.
    const Pad gone = w.pads[1];
    w.pads.erase(w.pads.begin() + 1);
    game.See(InPlay());
    CHECK(w.takes.size() == 2);
    w.pads.push_back({1, 100, gone.name, 0});
    game.See(InPlay());
    CHECK(w.takes.size() == 3);
}

TEST_CASE("local game: an extra player's Player whose controller is missing gets input off, never player 1's pad") {
    World w;
    static constexpr std::uint64_t main = 0x80000000;
    auto deps = w.Deps();
    deps.main_base = [] { return main; };
    CoopLocalGame::Game game(std::move(deps));
    game.See(InPlay());
    REQUIRE(game.Add(1, SeatOn(1)));
    w.Live(17, 0x9000);
    game.See(InPlay());
    w.memory.Node(0x100000, 0x9000);   // the extra player's node
    w.memory.Node(0x200000, 0x8000);   // the first Link's
    const std::uint64_t manager = 0x300000;
    w.memory.words[main + CoopLocalInput::addr::kControllerManager] = manager;
    const auto off = [&](std::uint64_t node) {
        std::uint64_t x[32] = {};
        x[19] = node;
        const int taken = game.Wrap(CoopPlayerInput::kWrapInputOff, 0, x);
        x[0] = 0;   // (what the game's check would have said)
        game.Wrap(CoopPlayerInput::kWrapInputOff, 1, x);
        return std::make_pair(taken, x[0]);
    };
    CHECK(off(0x100000) == std::make_pair(1, std::uint64_t{1}));   // no controller 1: off
    CHECK(off(0x200000) == std::make_pair(0, std::uint64_t{0}));   // the first Link: the game decides
    w.memory.words[manager + 0x110] = 0x310000;                    // controller 1 is there
    CHECK(off(0x100000) == std::make_pair(0, std::uint64_t{0}));
}

TEST_CASE("local game: a seat follows its pad by its opening, not by its place in the list") {
    World w;
    w.pads = {{1, 11, "Pad A", 0}, {2, 12, "Pad B", 0}};   // player 1 on place 1, player 2 on place 2
    CoopLocalGame::Game game(w.Deps());
    game.See(InPlay());
    REQUIRE(game.Add(1, SeatOn(2)));
    REQUIRE(w.takes == std::vector<std::string>{"2->1"});
    // (a) Player 1's pad sleeps: player 2's pad moves up to place 1. It is still player 2's; nothing is taken.
    w.pads = {{1, 12, "Pad B", 1}};
    game.See(InPlay());
    game.See(InPlay());
    CHECK(w.takes.size() == 1);
    // (b) Player 1's pad wakes as a new opening at place 2 (the seat's old place): it is not taken.
    w.pads = {{1, 12, "Pad B", 1}, {2, 21, "Pad A", 0}};
    game.See(InPlay());
    game.See(InPlay());
    CHECK(w.takes.size() == 1);
    CHECK(w.pads[1].npad == 0);
    // A menu status that still names place 2 is not a new pick: nothing moves.
    CoopLocal::Status status;
    status.state = CoopLocal::State::On;
    status.players = 2;
    status.seat[0] = SeatOn(kKeyboardSlot);
    status.seat[1] = SeatOn(2);
    game.Apply(status);
    CHECK(w.takes.size() == 1);
    CHECK(w.pads[0].npad == 1);
    // (c) The seat's own pad comes back as a new opening (another place): taken again, once.
    w.pads = {{1, 21, "Pad A", 0}};
    game.See(InPlay());
    w.pads = {{1, 21, "Pad A", 0}, {2, 30, "Pad B", 0}};
    game.See(InPlay());
    game.See(InPlay());
    CHECK(w.takes == std::vector<std::string>{"2->1", "2->1"});
    CHECK(w.pads[1].npad == 1);
    CHECK(w.pads[0].npad == 0);
}

TEST_CASE("local game: a pad that was already there is never taken for a lost seat, and a failing take is said once") {
    World w;
    w.pads = {{1, 11, "Pad", 0}, {2, 12, "Pad", 0}};   // two pads of the same name
    CoopLocalGame::Game game(w.Deps());
    game.See(InPlay());
    REQUIRE(game.Add(1, SeatOn(2)));
    w.pads = {{1, 11, "Pad", 0}};   // its pad leaves; player 1's (same name) stays
    game.See(InPlay());
    game.See(InPlay());
    CHECK(w.takes.size() == 1);
    CHECK(w.pads[0].npad == 0);
    // Its pad comes back, but the exe refuses the take: said once, tried each frame, then taken.
    bool refuse = true;
    auto take = w.Deps().take;
    CoopLocalGame::Deps d = w.Deps();
    d.take = [&](int slot, std::uint32_t serial, int npad) { return !refuse && take(slot, serial, npad); };
    CoopLocalGame::Game other(d);
    other.See(InPlay());
    w.pads = {{1, 11, "Pad", 0}, {2, 12, "Pad", 0}};
    refuse = false;
    REQUIRE(other.Add(1, SeatOn(2)));
    other.See(InPlay());
    w.pads = {{1, 11, "Pad", 0}};
    other.See(InPlay());
    refuse = true;
    w.pads = {{1, 11, "Pad", 0}, {2, 40, "Pad", 0}};
    const std::size_t said = w.log.size();
    other.See(InPlay());
    other.See(InPlay());
    other.See(InPlay());
    CHECK(w.log.size() == said + 1);
    refuse = false;
    other.See(InPlay());
    CHECK(w.pads[1].npad == 1);
    CHECK(w.log.back().find("came back: taken again") != std::string::npos);
}

TEST_CASE("local game: after both identical pads disconnect the first returning primary keeps its slot") {
    World w;
    w.pads = {{0, 11, "Xbox 360", 0}, {1, 12, "Xbox 360", 0}};
    auto deps = w.Deps();
    deps.pad_read = [](int, std::uint64_t* buttons, std::int32_t stick[4]) {
        *buttons = 0;
        std::fill_n(stick, 4, 0);
        return true;
    };
    CoopLocalGame::Game game(deps);
    auto seat = SeatOn(1);
    seat.pad_serial = 12;
    seat.p1_serial = 11;
    game.See(InPlay());
    REQUIRE(game.Add(1, seat));
    game.See(InPlay());
    w.pads.clear();
    game.See(InPlay());
    w.pads = {{0, 30, "Xbox 360", 0}};
    game.See(InPlay());
    CHECK(w.pads[0].npad == 0);
    w.pads.push_back({1, 31, "Xbox 360", 0});
    game.See(InPlay());
    CHECK(w.pads[0].npad == 0);
    CHECK(w.pads[1].npad == 1);
}

TEST_CASE("local game off: the step runs only with no session and never while co-op is refused for a code mod") {
    using CoopLocalGame::OffFrame;
    CHECK(OffFrame::Runs(false, false));
    CHECK_FALSE(OffFrame::Runs(true, false));    // the session's frame does it
    CHECK_FALSE(OffFrame::Runs(false, true));    // issue 136: refused, local co-op stays off too
    CHECK_FALSE(OffFrame::Runs(true, true));
}

TEST_CASE("local game off: solo reads light and publishes nothing, seats publish, the last seat leaving publishes once") {
    CoopLocalGame::OffFrame step;
    // Solo: position and age only, no Director.
    for (int i = 0; i < 3; i++) {
        CHECK_FALSE(step.FullRead(false));
        CHECK_FALSE(step.Publish(false));
    }
    // A seat comes in during this frame's step: light read before, publish after (the hook reads in full then).
    CHECK_FALSE(step.FullRead(false));
    CHECK(step.Publish(true));
    // While seated: full read and publish every frame.
    CHECK(step.FullRead(true));
    CHECK(step.Publish(true));
    // The last seat leaves in this frame's step: one more publish (no targets: the Director deletes its Player).
    CHECK(step.FullRead(true));
    CHECK(step.Publish(false));
    // Left before the step (seen at the read): still the full read and that last publish, then quiet.
    CoopLocalGame::OffFrame other;
    CHECK(other.Publish(true));
    CHECK(other.FullRead(false));
    CHECK(other.Publish(false));
    CHECK_FALSE(other.FullRead(false));
    CHECK_FALSE(other.Publish(false));
}

TEST_CASE("local game off: the last publish gives the Director no target for the seat that left") {
    World w;
    CoopLocalGame::Game game(w.Deps());
    CoopLocalGame::OffFrame step;
    game.See(InPlay());
    CHECK_FALSE(game.HasSeats());
    REQUIRE(game.Add(1, SeatOn(1)));
    CHECK(game.HasSeats());
    CHECK(step.Publish(game.HasSeats()));
    w.Live(17, 0x7000);
    REQUIRE(game.Added(1) == CoopLocal::Game::Made::Yes);
    game.Remove(1);
    CHECK_FALSE(game.HasSeats());
    REQUIRE(step.Publish(game.HasSeats()));
    CoopPuppet::Input input;
    game.AddTargets(input);
    CHECK(input.targets.empty());
    CHECK_FALSE(step.Publish(game.HasSeats()));
}

// ---- Phase 1: each Link reads its own controller (coop_local_pad.h, Hookshot patch 0024) --------------------------

#include "coop_local_pad.h"

namespace {

// Guest memory of any size, byte by byte; anything not set is unmapped.
struct PadMemory {
    std::map<std::uint64_t, std::uint8_t> b;
    void Put(std::uint64_t at, const void* in, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) b[at + i] = static_cast<const std::uint8_t*>(in)[i];
    }
    void U64(std::uint64_t at, std::uint64_t v) { Put(at, &v, 8); }
    void U32(std::uint64_t at, std::uint32_t v) { Put(at, &v, 4); }
    void U8(std::uint64_t at, std::uint8_t v) { Put(at, &v, 1); }
    void F32(std::uint64_t at, float v) { Put(at, &v, 4); }
    bool Read(std::uint64_t at, void* out, std::size_t n) const {
        for (std::size_t i = 0; i < n; i++) {
            const auto it = b.find(at + i);
            if (it == b.end()) return false;
            static_cast<std::uint8_t*>(out)[i] = it->second;
        }
        return true;
    }
    CoopLocalPad::Read Fn() const {
        return [this](std::uint64_t at, void* out, std::size_t n) { return Read(at, out, n); };
    }
};

// A controller manager at 0x1000 with controllers 0 to 4 (0x2000 + 0x200 * i), each connected or not, nothing
// pressed; two Players' input components: player 1's (0x5000, actor 0x7100) and player 2's (0x5800, actor 0x7200).
struct Pads {
    static constexpr std::uint64_t kManager = 0x1000, kComp1 = 0x5000, kComp2 = 0x5800, kActor1 = 0x7100,
                                   kActor2 = 0x7200;
    static constexpr std::uint64_t Ctl(std::uint32_t i) { return 0x2000 + 0x200ull * i; }
    PadMemory mem;
    CoopLocalInput::Players players;
    explicit Pads(std::array<std::uint8_t, 5> connected = {1, 1, 0, 0, 0}) {
        for (std::uint32_t i = 0; i < 5; i++) {
            mem.U64(kManager + CoopLocalInput::ControllerSlot(i), Ctl(i));
            mem.U8(Ctl(i) + CoopLocalPad::addr::kConnected, connected[i]);
            mem.U32(Ctl(i) + CoopLocalPad::addr::kPressed, 0);
            for (int k = 0; k < 4; k++) mem.F32(Ctl(i) + CoopLocalPad::addr::kSticks + 4 * k, 0.0f);
        }
        mem.U64(kComp1 + CoopLocalPad::addr::kComponentActor, kActor1);
        mem.U64(kComp2 + CoopLocalPad::addr::kComponentActor, kActor2);
    }
    static CoopLocalPad::Seats Seat2(bool lost = false) {
        CoopLocalPad::Seats s{};
        s[0] = {true, lost};
        return s;
    }
    std::uint64_t Link(const CoopLocalPad::Router& r, std::uint64_t comp,
                       CoopLocalPad::Site site = CoopLocalPad::Site::LinkButtons) const {
        return r.Choose(site, comp, kManager, Ctl(0), players, mem.Fn());
    }
    std::uint64_t Menu(const CoopLocalPad::Router& r, CoopLocalPad::Site site = CoopLocalPad::Site::Menu) const {
        return r.Choose(site, 0, kManager, Ctl(0), players, mem.Fn());
    }
};

}  // namespace

TEST_CASE("local pads: each Link reads its own controller, player 1's and remote Links keep controller 0") {
    Pads p;
    CoopLocalPad::Router r;
    p.players.Set(1, Pads::kActor2);
    const CoopLocalPad::Plan plan = r.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    CHECK(plan.route[0] == Pads::Ctl(1));
    CHECK_FALSE(plan.idle[0]);
    CHECK_FALSE(plan.follows_first[0]);
    CHECK(p.Link(r, Pads::kComp2) == Pads::Ctl(1));
    CHECK(p.Link(r, Pads::kComp2, CoopLocalPad::Site::LinkSticks) == Pads::Ctl(1));
    CHECK(p.Link(r, Pads::kComp1) == Pads::Ctl(0));
    CHECK(p.Link(r, 0x6000) == Pads::Ctl(0));   // (a component whose actor cannot be read)
    CHECK(r.TurnedAt(0) == 1);
    CHECK(r.TurnedAt(1) == 1);
    CHECK(r.KeptAt(0) == 2);
}

TEST_CASE("local pads: nothing changes before a plan, for another manager, with no extra player or switched off") {
    Pads p;
    p.players.Set(1, Pads::kActor2);
    CoopLocalPad::Router before;
    CHECK(p.Link(before, Pads::kComp2) == Pads::Ctl(0));   // (no Step yet)
    CoopLocalPad::Router r;
    r.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    CHECK(r.Choose(CoopLocalPad::Site::LinkButtons, Pads::kComp2, 0x9000, Pads::Ctl(0), p.players, p.mem.Fn()) ==
          Pads::Ctl(0));
    CHECK(r.Choose(static_cast<CoopLocalPad::Site>(9), Pads::kComp2, Pads::kManager, Pads::Ctl(0), p.players,
                   p.mem.Fn()) == Pads::Ctl(0));
    CoopLocalInput::Players none;
    CHECK(r.Choose(CoopLocalPad::Site::LinkButtons, Pads::kComp2, Pads::kManager, Pads::Ctl(0), none, p.mem.Fn()) ==
          Pads::Ctl(0));
    CoopLocalPad::Switches off;
    off.own_pads = false;
    CoopLocalPad::Router r_off(off);
    r_off.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    CHECK(p.Link(r_off, Pads::kComp2) == Pads::Ctl(0));
}

TEST_CASE("local pads: a lost pad's Link reads the idle controller, a free one with no pad on it") {
    Pads p;   // (controllers 2 to 4 have no pad)
    p.players.Set(1, Pads::kActor2);
    CoopLocalPad::Router r;
    const CoopLocalPad::Plan plan = r.Step(Pads::kManager, Pads::Seat2(true), p.mem.Fn());
    CHECK(plan.idle[0]);
    CHECK(plan.route[0] == Pads::Ctl(3));   // (from the top)
    CHECK(p.Link(r, Pads::kComp2) == Pads::Ctl(3));
    // Its pad back: its own controller again.
    r.Step(Pads::kManager, Pads::Seat2(false), p.mem.Fn());
    CHECK(p.Link(r, Pads::kComp2) == Pads::Ctl(1));
    // Switched off: a lost pad's Link keeps its own controller.
    CoopLocalPad::Switches off;
    off.idle = false;
    CoopLocalPad::Router r_off(off);
    r_off.Step(Pads::kManager, Pads::Seat2(true), p.mem.Fn());
    CHECK(p.Link(r_off, Pads::kComp2) == Pads::Ctl(1));
}

TEST_CASE("local pads: the idle controller is never one in use or one with a pad, and may not exist") {
    using CoopLocalPad::IdleIndex;
    const auto conn = [](std::array<int, 4> c) {
        return [c](std::uint32_t i) -> std::optional<std::uint8_t> {
            if (c[i] < 0) return std::nullopt;
            return static_cast<std::uint8_t>(c[i]);
        };
    };
    CHECK(IdleIndex({true, true, false, false}, conn({1, 1, 0, 0})) == 3u);
    CHECK(IdleIndex({true, true, false, false}, conn({1, 1, 0, 1})) == 2u);   // (a third pad on Npad No.4)
    CHECK(IdleIndex({true, true, false, true}, conn({1, 1, 0, 0})) == 2u);
    CHECK(IdleIndex({true, true, true, true}, conn({1, 1, 0, 0})) == std::nullopt);
    CHECK(IdleIndex({true, true, false, false}, conn({1, 1, -1, -1})) == std::nullopt);
    CHECK(IdleIndex({true, false, false, false}, conn({1, 0, 1, 1})) == 1u);   // (never 0: player 1's)
}

TEST_CASE("local pads: with no controller of its own and no idle one, the Link follows player 1 and the plan says so") {
    Pads p({1, 1, 1, 1, 1});   // (every controller has a pad: no idle one)
    p.mem.U64(Pads::kManager + CoopLocalInput::ControllerSlot(1), 0);   // (and no controller 1)
    p.players.Set(1, Pads::kActor2);
    CoopLocalPad::Router r;
    const CoopLocalPad::Plan plan = r.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    CHECK(plan.follows_first[0]);
    CHECK(plan.route[0] == 0);
    CHECK(p.Link(r, Pads::kComp2) == Pads::Ctl(0));
    // A seat that is not wanted plans nothing.
    CoopLocalPad::Router r2;
    const CoopLocalPad::Plan none = r2.Step(Pads::kManager, CoopLocalPad::Seats{}, p.mem.Fn());
    CHECK(none.route[0] == 0);
    CHECK_FALSE(none.follows_first[0]);
}

TEST_CASE("local pads: a menu read takes player 1's buttons first, else player 2's, and says whose") {
    Pads p;
    p.players.Set(1, Pads::kActor2);
    CoopLocalPad::Router r;
    r.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    CHECK(p.Menu(r) == Pads::Ctl(0));   // (nobody pressed anything)
    p.mem.U32(Pads::Ctl(1) + CoopLocalPad::addr::kPressed, 1u << 10);   // (player 2: the pause button)
    CHECK(p.Menu(r) == Pads::Ctl(1));
    CHECK(r.MenuBy() == 1);
    p.mem.U32(Pads::Ctl(0) + CoopLocalPad::addr::kPressed, 1u << 9);    // (both: player 1 wins)
    CHECK(p.Menu(r) == Pads::Ctl(0));
    CHECK(r.MenuBy() == 0);
    p.mem.U32(Pads::Ctl(0) + CoopLocalPad::addr::kPressed, 0);
    // A Link reading is not a menu: player 2's Link still reads its own, player 1's still controller 0.
    CHECK(p.Link(r, Pads::kComp1) == Pads::Ctl(0));
    // Player 2's Link not in play (a scene change): its buttons do not reach the menus.
    p.players.Set(1, 0);
    p.players.Set(2, 0x7300);   // (some other extra player, so Any() holds)
    CHECK(p.Menu(r) == Pads::Ctl(0));
}

TEST_CASE("local pads: menu merging is switched off, skips a lost or unplugged pad, and the extra sites need their switch") {
    Pads p;
    p.players.Set(1, Pads::kActor2);
    p.mem.U32(Pads::Ctl(1) + CoopLocalPad::addr::kPressed, 1);
    CoopLocalPad::Switches no_menu;
    no_menu.menu = false;
    CoopLocalPad::Router off(no_menu);
    off.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    CHECK(p.Menu(off) == Pads::Ctl(0));
    CoopLocalPad::Router r;
    r.Step(Pads::kManager, Pads::Seat2(true), p.mem.Fn());   // (lost)
    CHECK(p.Menu(r) == Pads::Ctl(0));
    r.Step(Pads::kManager, Pads::Seat2(false), p.mem.Fn());
    p.mem.U8(Pads::Ctl(1) + CoopLocalPad::addr::kConnected, 0);   // (no pad on it any more)
    CHECK(p.Menu(r) == Pads::Ctl(0));
    p.mem.U8(Pads::Ctl(1) + CoopLocalPad::addr::kConnected, 1);
    CHECK(p.Menu(r) == Pads::Ctl(1));
    // Sites 3 to 5: off unless LICHII_COOP_LOCAL_MENU_MORE=1; then a stick counts too.
    p.mem.U32(Pads::Ctl(1) + CoopLocalPad::addr::kPressed, 0);
    p.mem.F32(Pads::Ctl(1) + CoopLocalPad::addr::kSticks + 12, 0.9f);
    CHECK(p.Menu(r, CoopLocalPad::Site::MenuMore1) == Pads::Ctl(0));
    CHECK(p.Menu(r) == Pads::Ctl(0));   // (site 2 tests buttons only)
    CoopLocalPad::Switches more;
    more.menu_more = true;
    CoopLocalPad::Router rm(more);
    rm.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    CHECK(p.Menu(rm, CoopLocalPad::Site::MenuMore3) == Pads::Ctl(1));
}

TEST_CASE("local pads: the switches come from the environment, each on unless it is 0, the extra menu sites the other way") {
    const auto with = [](std::map<std::string, std::string> env) {
        return CoopLocalPad::Switches::FromEnv([env](const char* n) -> const char* {
            const auto it = env.find(n);
            return it == env.end() ? nullptr : it->second.c_str();
        });
    };
    const CoopLocalPad::Switches none = with({});
    CHECK(none.own_pads);
    CHECK(none.menu);
    CHECK(none.idle);
    CHECK_FALSE(none.menu_more);
    const CoopLocalPad::Switches all = with({{"LICHII_COOP_LOCAL_OWN_PADS", "0"}, {"LICHII_COOP_LOCAL_MENU", "0"},
                                             {"LICHII_COOP_LOCAL_IDLE", "0"}, {"LICHII_COOP_LOCAL_MENU_MORE", "1"}});
    CHECK_FALSE(all.own_pads);
    CHECK_FALSE(all.menu);
    CHECK_FALSE(all.idle);
    CHECK(all.menu_more);
    CHECK(with({{"LICHII_COOP_LOCAL_OWN_PADS", "1"}}).own_pads);
}

TEST_CASE("local pads: an open pause menu belongs to its opener, and to player 1 again if the opener's pad is lost") {
    Pads p;
    p.players.Set(1, Pads::kActor2);
    CoopLocalPad::Router r;
    r.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    r.See({});
    // Player 2 presses the pause button: the menu read takes player 2's controller, then the menu opens.
    p.mem.U32(Pads::Ctl(1) + CoopLocalPad::addr::kPressed, 1u << 10);
    CHECK(p.Menu(r) == Pads::Ctl(1));
    r.See({true, false, false});
    CHECK(r.MenuOwner() == 1);
    // While it is open, player 1's buttons do nothing in it; player 2's controller is read even with nothing pressed.
    p.mem.U32(Pads::Ctl(1) + CoopLocalPad::addr::kPressed, 0);
    p.mem.U32(Pads::Ctl(0) + CoopLocalPad::addr::kPressed, 1);
    CHECK(p.Menu(r) == Pads::Ctl(1));
    // Player 2's pad is lost while it is open: player 1 gets the menu.
    r.Step(Pads::kManager, Pads::Seat2(true), p.mem.Fn());
    r.See({true, false, false});
    CHECK(r.MenuOwner() == 0);
    CHECK(p.Menu(r) == Pads::Ctl(0));
    // Closed: no owner; the merge rule again.
    r.Step(Pads::kManager, Pads::Seat2(false), p.mem.Fn());
    r.See({});
    CHECK(r.MenuOwner() == -1);
    // Player 1 opens one: player 2's buttons do nothing in it.
    CHECK(p.Menu(r) == Pads::Ctl(0));
    r.See({true, false, false});
    CHECK(r.MenuOwner() == 0);
    p.mem.U32(Pads::Ctl(0) + CoopLocalPad::addr::kPressed, 0);
    p.mem.U32(Pads::Ctl(1) + CoopLocalPad::addr::kPressed, 1);
    CHECK(p.Menu(r) == Pads::Ctl(0));
}

TEST_CASE("local pads: a talk, its text and its choices, belongs to whoever pressed last before it opened") {
    Pads p;
    p.players.Set(1, Pads::kActor2);
    CoopLocalPad::Router r;
    r.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    r.See({});
    // Player 2's Link presses A (its own controller, at the Link's button read), then a talk opens.
    p.mem.U32(Pads::Ctl(1) + CoopLocalPad::addr::kPressed, 1);
    CHECK(p.Link(r, Pads::kComp2) == Pads::Ctl(1));
    p.mem.U32(Pads::Ctl(1) + CoopLocalPad::addr::kPressed, 0);
    r.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    r.See({false, true, false});
    CHECK(r.TalkOwner() == 1);
    // Plain text: only the talker, even when player 1 presses and player 2 does not.
    p.mem.U32(Pads::Ctl(0) + CoopLocalPad::addr::kPressed, 1);
    CHECK(p.Menu(r) == Pads::Ctl(1));
    // A choice: only the talker too.
    r.See({false, true, true});
    CHECK(p.Menu(r) == Pads::Ctl(1));
    // The talker's pad is lost mid-talk: player 1 gets the text, so it cannot get stuck.
    r.Step(Pads::kManager, Pads::Seat2(true), p.mem.Fn());
    r.See({false, true, false});
    CHECK(r.TalkOwner() == 0);
    CHECK(p.Menu(r) == Pads::Ctl(0));
    r.Step(Pads::kManager, Pads::Seat2(false), p.mem.Fn());
    r.See({});
    CHECK(r.TalkOwner() == -1);
    // No talk: the merge rule (player 1's press first).
    CHECK(p.Menu(r) == Pads::Ctl(0));
    // A press too long before the talk does not count: player 1 is the talker.
    for (std::uint32_t i = 0; i < CoopLocalPad::kTalkWindow + 2; i++) r.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    p.mem.U32(Pads::Ctl(0) + CoopLocalPad::addr::kPressed, 0);
    r.See({false, true, true});
    CHECK(r.TalkOwner() == 0);
    CHECK(p.Menu(r) == Pads::Ctl(0));
    // Switched off: no owners.
    CoopLocalPad::Switches off;
    off.locks = false;
    CoopLocalPad::Router r_off(off);
    r_off.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    r_off.See({true, true, true});
    CHECK(r_off.MenuOwner() == -1);
    CHECK(r_off.TalkOwner() == -1);
}

#include "coop_local_bind.h"

namespace {
CoopLocalBind::PadNow BindPad(int slot, std::uint32_t serial, std::string name, int npad = 0, bool used = false) {
    return {slot, serial, std::move(name), npad, used};
}
}  // namespace

TEST_CASE("local bind: the first pad player 1 presses is player 1's, every other free pad is parked") {
    CoopLocalBind::Binder b;
    std::vector<CoopLocalBind::PadNow> pads{BindPad(1, 11, "Pad A"), BindPad(2, 12, "Pad B"), BindPad(3, 13, "Pad C")};
    // Player 2 holds pad B (Npad No.2). Nothing pressed: nothing bound, nothing parked (as today).
    pads[1].npad = 1;
    CHECK(b.Step(pads, {12}, {}).empty());
    CHECK_FALSE(b.Bound());
    // Player 1 presses pad C: it is player 1's; pad A is parked; pad B stays player 2's.
    pads[2].used = true;
    const auto takes = b.Step(pads, {12}, {});
    CHECK(b.Bound() == 13u);
    REQUIRE(takes.size() == 1);
    CHECK(takes[0] == CoopLocalBind::Take{1, 11, CoopLocalBind::kParked});
    b.Took(takes[0], true);
    pads[0].npad = CoopLocalBind::kParked;
    pads[2].used = false;
    CHECK(b.Step(pads, {12}, {}).empty());   // (steady)
    // A new pad appears: parked; one with the name a lost seat waits for: left free.
    pads.push_back(BindPad(4, 14, "Pad D"));
    pads.push_back(BindPad(5, 15, "Pad B"));
    const auto more = b.Step(pads, {}, {"Pad B"});
    REQUIRE(more.size() == 1);
    CHECK(more[0] == CoopLocalBind::Take{4, 14, CoopLocalBind::kParked});
}

TEST_CASE("local bind: player 1's pad gone gives every parked pad back, and the next one pressed is player 1's") {
    CoopLocalBind::Binder b;
    std::vector<CoopLocalBind::PadNow> pads{BindPad(1, 11, "Pad A", 0, true), BindPad(2, 12, "Pad B")};
    auto t = b.Step(pads, {}, {});
    REQUIRE(t.size() == 1);
    b.Took(t[0], true);
    pads[1].npad = CoopLocalBind::kParked;
    pads[0].used = false;
    // Pad A unplugged.
    pads.erase(pads.begin());
    t = b.Step(pads, {}, {});
    CHECK_FALSE(b.Bound());
    CHECK(b.LostSince());
    REQUIRE(t.size() == 1);
    CHECK(t[0] == CoopLocalBind::Take{2, 12, 0});
    pads[0].npad = 0;
    pads[0].used = true;
    t = b.Step(pads, {}, {});
    CHECK(b.Bound() == 12u);
    // Release (local co-op stops): parked pads back.
    pads.push_back(BindPad(3, 13, "Pad C", CoopLocalBind::kParked));
    const auto back = b.Release(pads);
    REQUIRE(back.size() == 1);
    CHECK(back[0] == CoopLocalBind::Take{3, 13, 0});
    CHECK_FALSE(b.Bound());
}

TEST_CASE("local bind: without patch 0025 one stray pad goes to Npad No.4, more stay with player 1, off does nothing") {
    CoopLocalBind::Binder b;
    std::vector<CoopLocalBind::PadNow> pads{BindPad(1, 11, "A", 0, true), BindPad(2, 12, "B"), BindPad(3, 13, "C")};
    auto t = b.Step(pads, {}, {});
    REQUIRE(t.size() == 2);
    b.Took(t[0], false);   // (the exe refuses npad 4: no patch 0025)
    CHECK(b.Failed());
    pads[0].used = false;
    t = b.Step(pads, {}, {});
    REQUIRE(t.size() == 1);
    CHECK(t[0] == CoopLocalBind::Take{2, 12, CoopLocalBind::kFallback});
    b.Took(t[0], true);
    pads[1].npad = CoopLocalBind::kFallback;
    CHECK(b.Step(pads, {}, {}).empty());
    CoopLocalBind::Binder off(false);
    CHECK(off.Step(pads, {}, {}).empty());
}

#include "coop_local_away.h"

TEST_CASE("local away: a lost pad shows the message at once, hides after 30 s, and comes back with the arrival") {
    CoopLocalAway::Seat s;
    CHECK(s.Step(0.0, {}) == CoopLocalAway::Out{});
    auto o = s.Step(1.0, {true, false});
    CHECK(o.message);
    CHECK_FALSE(o.hidden);
    o = s.Step(30.9, {true, false});
    CHECK_FALSE(o.hidden);
    o = s.Step(31.0, {true, false});
    CHECK(o.hidden);
    CHECK(o.why == CoopLocalAway::Why::lost_pad);
    o = s.Step(40.0, {false, false});   // (back)
    CHECK(o.arrive);
    CHECK_FALSE(o.hidden);
    CHECK_FALSE(o.message);
    CHECK_FALSE(s.Step(41.0, {}).arrive);
    // Back before 30 s: it only stood still, no arrival.
    s.Step(50.0, {true, false});
    CHECK_FALSE(s.Step(60.0, {false, false}).arrive);
}

TEST_CASE("local away: a cutscene hides at once and the end brings it back beside player 1, switched off it stays") {
    CoopLocalAway::Seat s;
    auto o = s.Step(0.0, {false, true});
    CHECK(o.hidden);
    CHECK(o.why == CoopLocalAway::Why::cutscene);
    CHECK(s.Step(5.0, {false, false}).arrive);
    // Lost long enough during a cutscene: still hidden after it, back when the pad is.
    s.Step(10.0, {true, true});
    o = s.Step(45.0, {true, false});
    CHECK(o.hidden);
    CHECK(o.why == CoopLocalAway::Why::lost_pad);
    CHECK(s.Step(46.0, {false, false}).arrive);
    CoopLocalAway::Seat off(false);
    CHECK_FALSE(off.Step(0.0, {false, true}).hidden);
    CHECK(off.Step(100.0, {true, false}).message);
    CHECK_FALSE(off.Step(200.0, {true, false}).hidden);
    CHECK(CoopLocalAway::AwayOn(nullptr));
    CHECK_FALSE(CoopLocalAway::AwayOn("0"));
}

TEST_CASE("local pads: an extra player's walking stick is turned to its own camera, player 1's never, switches") {
    Pads p;
    p.players.Set(1, Pads::kActor2);
    CoopLocalPad::Router r;
    r.Step(Pads::kManager, Pads::Seat2(), p.mem.Fn());
    float a[2] = {0.0f, 1.0f}, b[2] = {0.5f, 0.0f};
    r.Turn(Pads::kComp2, a, b, p.players, p.mem.Fn());   // (no turn set: as it was)
    CHECK(a[1] == 1.0f);
    r.SetTurn(1, 3.14159265f / 2.0f);   // (a quarter turn: up becomes left)
    r.Turn(Pads::kComp2, a, b, p.players, p.mem.Fn());
    CHECK(a[0] == doctest::Approx(-1.0f).epsilon(1e-5));
    CHECK(a[1] == doctest::Approx(0.0f).epsilon(1e-5));
    CHECK(b[0] == 0.5f);   // (the other stick: left alone)
    float p1[2] = {0.0f, 1.0f}, p1b[2] = {0.0f, 0.0f};
    r.Turn(Pads::kComp1, p1, p1b, p.players, p.mem.Fn());
    CHECK(p1[1] == 1.0f);
    CoopLocalPad::Switches sb;
    sb.turn_b = true;
    CoopLocalPad::Router rb(sb);
    rb.SetTurn(1, 3.14159265f);
    float c[2] = {1.0f, 0.0f}, d[2] = {1.0f, 0.0f};
    rb.Turn(Pads::kComp2, c, d, p.players, p.mem.Fn());
    CHECK(c[0] == 1.0f);
    CHECK(d[0] == doctest::Approx(-1.0f).epsilon(1e-5));
    CoopLocalPad::Switches off;
    off.turn = false;
    CoopLocalPad::Router ro(off);
    ro.SetTurn(1, 1.0f);
    float e[2] = {0.0f, 1.0f}, f[2] = {};
    ro.Turn(Pads::kComp2, e, f, p.players, p.mem.Fn());
    CHECK(e[1] == 1.0f);
}

#include "coop_local_split.h"

TEST_CASE("local split: player 2's follow camera sits behind and above, turns with the right stick, recentres on ZL") {
    using namespace CoopLocalSplit;
    FollowCam cam;
    CamIn in;
    in.feet = {10.0, 0.0, -5.0};
    in.facing = 0.0;
    CamOut o = cam.Step(1.0 / 30, in);
    CHECK(o.target[1] == doctest::Approx(1.1));
    CHECK(o.eye[2] > o.target[2]);   // (behind: yaw 0 looks down -z)
    CHECK(o.eye[1] > o.target[1]);   // (above)
    CHECK(YawOf(o.eye, o.target) == doctest::Approx(0.0).epsilon(1e-6));
    // Right stick right for 0.5 s: the camera turns (yaw falls), pitch stays in range.
    in.stick_x = 1.0f;
    for (int i = 0; i < 15; i++) o = cam.Step(1.0 / 30, in);
    CHECK(o.yaw < -1.0);
    in.stick_x = 0.0f;
    // ZL: behind the Link's facing again within 0.15 s.
    in.facing = 0.5;
    in.recentre = true;
    cam.Step(1.0 / 30, in);
    in.recentre = false;
    for (int i = 0; i < 6; i++) o = cam.Step(1.0 / 30, in);
    CHECK(o.yaw == doctest::Approx(0.5).epsilon(1e-3));
    // Walking with the stick at rest for more than 1 s: it swings toward the walking direction.
    in.moving = true;
    in.heading = 1.5;
    for (int i = 0; i < 60; i++) o = cam.Step(1.0 / 30, in);
    CHECK(o.yaw > 0.6);
    // The target follows the Link smoothly, without overshoot.
    in.moving = false;
    in.feet = {12.0, 0.0, -5.0};
    double last = o.target[0];
    for (int i = 0; i < 60; i++) {
        o = cam.Step(1.0 / 30, in);
        CHECK(o.target[0] >= last - 1e-9);
        CHECK(o.target[0] <= 12.0 + 1e-6);
        last = o.target[0];
    }
    CHECK(o.target[0] == doctest::Approx(12.0).epsilon(1e-3));
}

TEST_CASE("local split: the stick turn, the HUD's fit into a view, and the split picture's upscaler") {
    using namespace CoopLocalSplit;
    CHECK(TurnFor(1.0, 0.25) == doctest::Approx(0.75f));
    CHECK(TurnFor(3.0, -3.0) == doctest::Approx(static_cast<float>(6.0 - 2 * kPi)));   // (the short way round)
    CHECK(TurnFor(1.0, 0.25, -1) == doctest::Approx(-0.75f));
    const Fit whole = HudFit({0, 0, 1280, 720}, 1280, 720);
    CHECK(whole.sx == 1.0);
    CHECK(whole.tx == 0.0);
    const Fit left = HudFit({0, 0, 640, 720}, 1280, 720);
    CHECK(left.sx == 0.5);
    CHECK(left.sy == 1.0);
    CHECK(left.tx == doctest::Approx(-0.5));
    CHECK(left.ty == doctest::Approx(0.0));
    const Fit bottom = HudFit({0, 360, 1280, 360}, 1280, 720);
    CHECK(bottom.sy == 0.5);
    CHECK(bottom.ty == doctest::Approx(-0.5));
    CHECK(PictureFor(Picture::Fsr4, false, false).upscaler == Upscaler::AsChosen);
    CHECK(PictureFor(Picture::Fsr4, true, true).upscaler == Upscaler::Fsr4TwoCameras);
    CHECK(PictureFor(Picture::Fsr4, true, false).upscaler == Upscaler::GamesOwn);
    CHECK(PictureFor(Picture::Smooth, true, true).upscaler == Upscaler::GamesOwn);
    CHECK(PictureFor(Picture::Smooth, true, true).view_scale == 85);
}

TEST_CASE("local split: the HUD's rows are fitted into player 1's view, only for the game's UI projection") {
    using namespace CoopLocalSplit;
    float r0[4] = {2.0f / 3840.0f, 0.0f, 0.0f, -1.0f}, r1[4] = {0.0f, 2.0f / 2160.0f, 0.0f, -1.0f};
    CHECK(IsHudProjection(r1));
    CHECK_FALSE(KeepsWhole(0x80020000 + 0x1234));
    CHECK(KeepsWhole(0x80020000 + 0x4be4fb0));
    ApplyFit(r0, r1, HudFit({0, 0, 640, 720}, 1280, 720));
    // The grid's left edge (x = 0) lands at clip -1 and its right edge (x = 3840) at clip 0: the left half.
    CHECK(r0[0] * 0.0f + r0[3] == doctest::Approx(-1.0f));
    CHECK(r0[0] * 3840.0f + r0[3] == doctest::Approx(0.0f));
    CHECK(r1[1] * 2160.0f + r1[3] == doctest::Approx(1.0f));   // (rows: y unchanged in side by side)
    float s0[4] = {0.0f, 0.0f, 0.0f, 0.0f}, s1[4] = {0.0f, 1.0f, 0.0f, 0.0f};
    CHECK_FALSE(IsHudProjection(s1));
    (void)s0;
}

#include "coop_local_divider.h"

TEST_CASE("local divider: a bar on player 1's view's right or bottom edge, none for the whole picture") {
    using CoopLocalDivider::Bar;
    using CoopLocalDivider::For;
    CHECK_FALSE(For(0, 0, 1280, 720, 1920, 1080));
    const auto side = For(0, 0, 640, 720, 1920, 1080);
    REQUIRE(side);
    CHECK(*side == Bar{956, 0, 964, 1080});
    const auto stacked = For(0, 0, 1280, 360, 1920, 1080);
    REQUIRE(stacked);
    CHECK(*stacked == Bar{0, 536, 1920, 544});
    CHECK_FALSE(For(0, 0, 640, 360, 1920, 1080));   // (a quarter: later)
    CHECK_FALSE(For(0, 0, 0, 0, 1920, 1080));
    // From guest memory: renderer -> layer array -> layer 0 -> rect.
    PadMemory m;
    m.U64(0x80020000 + 0x4e81cf0, 0x9000);
    m.U64(0x9000 + 0x28, 0x9100);
    m.U64(0x9100, 0x9200);
    for (int i = 0; i < 4; i++) m.F32(0x9200 + 0x30 + 4 * i, std::array<float, 4>{0, 0, 640, 720}[i]);
    const auto now = CoopLocalDivider::Now(0x80020000, m.Fn(), 1280, 720);
    REQUIRE(now);
    CHECK(now->x0 == 638);   // (5 px at 720 lines, centred on x = 640)
    CHECK_FALSE(CoopLocalDivider::Now(0, m.Fn(), 1280, 720));
    CHECK(CoopLocalDivider::On(nullptr));
    CHECK_FALSE(CoopLocalDivider::On("0"));
}

TEST_CASE("local split: each half's projection is its own shape, squeezed into its rect, and only the world view's") {
    using namespace CoopLocalSplit;
    CHECK_FALSE(XformFor({0, 0, 1280, 720}, 1280, 720).on);
    const ViewXform left = XformFor({0, 0, 640, 720}, 1280, 720);
    REQUIRE(left.on);
    CHECK(left.fw == 0.5f);
    CHECK(left.fh == 1.0f);
    CHECK(left.cx == doctest::Approx(-0.5f));
    CHECK(left.cy == doctest::Approx(0.0f));
    CHECK(left.ratio_scale == doctest::Approx(0.5f));
    const ViewXform top = XformFor({0, 0, 1280, 360}, 1280, 720);
    CHECK(top.cy == doctest::Approx(0.5f));
    CHECK(top.ratio_scale == doctest::Approx(2.0f));
    // A 16:9 perspective row pair; the view's ratio made 8:9 on the CPU side: P00 doubles.
    const float f = 1.0f / std::tan(0.39f);
    float r0[4] = {f / (8.0f / 9.0f), 0, 0, 0}, r1[4] = {0, f, 0, 0}, r3[4] = {0, 0, -1, 0};
    CHECK(PerspectiveW(r3));
    CHECK(HasRatio(r0, r1, 8.0f / 9.0f));
    CHECK_FALSE(HasRatio(r0, r1, 16.0f / 9.0f));
    // Squeezed: a point on the view's centre line (x_clip 0) lands at the left half's centre (x/w = -0.5); its right
    // edge (x_clip = w) at the picture's centre.
    ApplyRow(r0, left.fw, left.cx);
    const float w = 5.0f;   // (clip w = -z for a point 5 m ahead)
    CHECK((r0[2] * -w) / w == doctest::Approx(-0.5f));
    CHECK((0.5f * w + r0[2] * -w) / w == doctest::Approx(0.0f));   // (x_clip = w before: 0.5 * w after the scale)
    float s3[4] = {0, 0, -1, 1};
    CHECK_FALSE(PerspectiveW(s3));
}

TEST_CASE("local split: a keep-whole canvas this frame or the last means a menu is open") {
    using CoopLocalSplit::MenuWatch;
    MenuWatch m;
    CHECK_FALSE(m.Open(10));
    m.Canvas(0x80020000 + 0x1234, 10);   // (the HUD: not a menu)
    CHECK_FALSE(m.Open(10));
    m.Canvas(0x80020000 + 0x4be4fb0, 10);
    CHECK(m.Open(10));
    CHECK(m.Open(11));
    CHECK_FALSE(m.Open(13));
}

// ---- Round M8: the HUD's stored matrices, the press that goes whole, player 2's camera over the foliage ----------
#include <map>
#include <string_view>
#include "coop_local_cam2.h"

namespace {
// A full-screen UI product as f_80794330 stores it: M (column-major) at +8, the y-flipped copy at +72.
CoopLocalSplit::CanvasMtx HudStored() {
    CoopLocalSplit::CanvasMtx m{};
    const float M[4][4] = {{2.0f / 3840.0f, 0, 0, -1.0f}, {0, 2.0f / 2160.0f, 0, -1.0f}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            m[j * 4 + i] = M[i][j];
            m[16 + j * 4 + i] = i == 1 ? -M[i][j] : M[i][j];
        }
    return m;
}
struct M8Guest {
    std::map<std::uint64_t, std::uint8_t> bytes;
    void Put(std::uint64_t a, const void* p, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) bytes[a + i] = static_cast<const std::uint8_t*>(p)[i];
    }
    bool Get(std::uint64_t a, void* p, std::size_t n) const {
        for (std::size_t i = 0; i < n; i++) {
            const auto it = bytes.find(a + i);
            if (it == bytes.end()) return false;
            static_cast<std::uint8_t*>(p)[i] = it->second;
        }
        return true;
    }
};
}  // namespace

TEST_CASE("local split M8: the stored HUD product is fitted like its projection rows, the flipped copy too") {
    using namespace CoopLocalSplit;
    const CanvasMtx m = HudStored();
    CHECK(FlipOf(m) == 1);
    CHECK(Affine(m));
    const Fit f = HudFit({0, 0, 640, 720}, 1280, 720);
    const CanvasMtx o = FitStored(m, f, 1);
    // x = 0 -> clip -1, x = 3840 -> clip 0 (M row 0 . (x, y, 0, 1))
    const auto row = [&](int base, int i, float x, float y) { return o[base + 0 * 4 + i] * x + o[base + 1 * 4 + i] * y + o[base + 3 * 4 + i]; };
    CHECK(row(0, 0, 0.0f, 0.0f) == doctest::Approx(-1.0f));
    CHECK(row(0, 0, 3840.0f, 0.0f) == doctest::Approx(0.0f));
    CHECK(row(16, 0, 3840.0f, 0.0f) == doctest::Approx(0.0f));
    CHECK(row(0, 1, 0.0f, 2160.0f) == doctest::Approx(1.0f));
    CHECK(row(16, 1, 0.0f, 2160.0f) == doctest::Approx(-1.0f));   // (the copy stays the flip of M)
    CHECK(FlipOf(o) == 1);
    CanvasMtx odd = m;
    odd[16 + 5] = 3.0f;
    CHECK(FlipOf(odd) == 0);
}

TEST_CASE("local split M8: noted HUD canvases are written each frame, and left alone once freed or changed") {
    using namespace CoopLocalSplit;
    M8Guest g;
    const std::uint64_t canvas = 0x10001b8, vt = 0x84c10348;
    g.Put(canvas - kCanvasScreen, &vt, 8);
    const CanvasMtx m = HudStored();
    g.Put(canvas + kCanvasMtx, m.data(), sizeof m);
    const auto rd = [&](std::uint64_t a, void* o, std::size_t n) { return g.Get(a, o, n); };
    const auto wr = [&](std::uint64_t a, const void* p, std::size_t n) { g.Put(a, p, n); return true; };
    HudCanvases h;
    CHECK(h.Note(canvas, vt, 10));
    CHECK_FALSE(h.Note(canvas, vt, 10));
    const Fit f = HudFit({0, 0, 640, 720}, 1280, 720);
    CHECK(h.Step(true, f, 11, rd, wr) == 0);   // (not settled yet: the store comes after the site)
    CHECK(h.Step(true, f, 12, rd, wr) == 1);
    CanvasMtx now{};
    g.Get(canvas + kCanvasMtx, now.data(), sizeof now);
    CHECK(SameBits(now, FitStored(m, f, 1)));
    CHECK(h.Step(true, f, 13, rd, wr) == 0);   // (already so)
    CHECK(h.Step(false, f, 14, rd, wr) == 1);  // whole: the game's own again
    g.Get(canvas + kCanvasMtx, now.data(), sizeof now);
    CHECK(SameBits(now, m));
    // Something else wrote a non-2D matrix there: left alone.
    CanvasMtx other = m;
    other[15] = 7.0f;
    g.Put(canvas + kCanvasMtx, other.data(), sizeof other);
    CHECK(h.Step(true, f, 15, rd, wr) == 0);
    // The screen is gone (another vtable): dropped.
    const std::uint64_t vt2 = 0x1234;
    g.Put(canvas - kCanvasScreen, &vt2, 8);
    CHECK(h.Step(true, f, 16, rd, wr) == 0);
    CHECK(h.Size() == 0);
    CHECK(h.Counts()[1] == 1);
}

TEST_CASE("local split M8: plus or minus pressed makes the picture whole for a moment") {
    using namespace CoopLocalSplit;
    CHECK(MenuPressed(1ull << 10, 0));
    CHECK(MenuPressed(1ull << 11, 1ull << 0));
    CHECK_FALSE(MenuPressed(1ull << 10, 1ull << 10));   // (held: not a new press)
    CHECK_FALSE(MenuPressed(1ull << 0, 0));
    CHECK(PressWhole(1000, 1000));
    CHECK(PressWhole(1500, 1000));
    CHECK_FALSE(PressWhole(1000 + kPressWholeMs, 1000));
    CHECK_FALSE(PressWhole(1000, 0));
}

TEST_CASE("local split M8: player 2's camera keeps its eye above the foliage, by looking down more") {
    using namespace CoopLocalSplit;
    CamParams p;
    p.distance = 3.0;
    p.pitch0 = 18.0 * kPi / 180.0;
    p.clear = 2.4;
    FollowCam cam(p);
    CamIn in;
    in.feet = {0, 10, 0};
    const CamOut o = cam.Step(1.0 / 30.0, in);
    CHECK(o.eye[1] >= 12.4 - 1e-6);
    const double d = std::sqrt((o.eye[0] - o.target[0]) * (o.eye[0] - o.target[0]) + (o.eye[1] - o.target[1]) * (o.eye[1] - o.target[1]) +
                               (o.eye[2] - o.target[2]) * (o.eye[2] - o.target[2]));
    CHECK(d == doctest::Approx(3.0));
    CamParams q = p;
    q.clear = 0.0;   // off: as before
    FollowCam cam2(q);
    const CamOut o2 = cam2.Step(1.0 / 30.0, in);
    CHECK(o2.eye[1] == doctest::Approx(10 + 1.1 + std::sin(p.pitch0) * 3.0));
    CHECK(CoopLocalCam2::Switches::FromEnv([](const char* n) { return std::string_view(n) == "LICHII_COOP_LOCAL_CAM2_CLEAR" ? "0" : nullptr; }).clear == 0.0);
    CHECK(CoopLocalCam2::Switches::FromEnv([](const char*) -> const char* { return nullptr; }).clear == doctest::Approx(0.0));
    CHECK(CoopLocalCam2::Switches::FromEnv([](const char* n) { return std::string_view(n) == "LICHII_COOP_LOCAL_CAM2_FULL_ROM" ? "0" : nullptr; }).clear == doctest::Approx(2.5));
}
