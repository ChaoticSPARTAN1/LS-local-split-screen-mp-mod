// Tests for coop_puppet_made.h (a handed-over actor is never left behind) and for the Director's use of it: the
// tunic change in the pause menu of round TS1 (2026-11-17). No emulator code: guest memory is a set of fake pages.
// Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "coop_puppet.h"
#include "coop_puppet_made.h"

namespace {

using CoopPuppet::Call;
using CoopPuppet::Director;
using CoopPuppet::Phase;
using CoopPuppet::Target;
using CoopPuppetMade::Keeper;
using CoopPuppetMade::Layout;
using CoopPuppetMade::Mode;
using CoopPuppetMade::Timeout;
namespace addr = CoopPuppet::addr;

constexpr std::uint64_t kBase = 0x80000000;
constexpr std::uint64_t kHeap = 0x200000000;
constexpr std::uint64_t kManager = 0x300000000;
constexpr std::uint64_t kRequests = 0x400000000;   // one request per create, 0x100 apart
constexpr std::uint64_t kActors = 0x500000000;     // one actor per create, 0x1000 apart
constexpr std::uint64_t kNames = 0x600000000;      // their names, 0x100 apart
constexpr std::uint64_t kVtable = kBase + 0x4000000;

class Pages : public CoopPuppet::Guest {
public:
    void Map(std::uint64_t address, std::size_t size) {
        for (std::uint64_t p = address & ~0xfffULL; p < address + size; p += 0x1000) pages_[p];
    }
    bool Read(std::uint64_t address, void* out, std::size_t size) override {
        auto* o = static_cast<std::uint8_t*>(out);
        for (std::size_t i = 0; i < size; ++i) {
            const auto it = pages_.find((address + i) & ~0xfffULL);
            if (it == pages_.end()) return false;
            o[i] = it->second[(address + i) & 0xfff];
        }
        return true;
    }
    bool Write(std::uint64_t address, const void* in, std::size_t size) override {
        const auto* p = static_cast<const std::uint8_t*>(in);
        for (std::size_t i = 0; i < size; ++i) {
            const auto it = pages_.find((address + i) & ~0xfffULL);
            if (it == pages_.end()) return false;
            it->second[(address + i) & 0xfff] = p[i];
        }
        ++writes;
        return true;
    }
    template <typename T>
    T Get(std::uint64_t address) {
        T v{};
        REQUIRE(Read(address, &v, sizeof(T)));
        return v;
    }
    template <typename T>
    void Set(std::uint64_t address, const T& v) {
        REQUIRE(Write(address, &v, sizeof(T)));
    }
    int writes = 0;

private:
    std::map<std::uint64_t, std::array<std::uint8_t, 0x1000>> pages_;
};

CoopPuppetMade::Memory MemoryOf(Pages& pages) {
    return {[&pages](std::uint64_t a, void* out, std::size_t n) { return pages.Read(a, out, n); },
            [&pages](std::uint64_t a, const void* in, std::size_t n) { return pages.Write(a, in, n); }};
}

// A game that makes actors as the real one does: a create gives a request, the request hands its actor over
// (state 3, being made), and only an unfrozen world finishes it (state 4). A delete makes it state 7.
struct Game {
    Pages guest;
    bool frozen = false;   // the pause menu: handed-over actors are not finished
    struct Made {
        std::string name;
        std::uint64_t request = 0;
        std::uint64_t actor = 0;
        bool deleted = false;
    };
    std::vector<Made> made;
    Game() {
        guest.Map(kBase + addr::kActorManagerPtr, 8);
        guest.Map(kBase + addr::kGotCreateDefault, 8);
        guest.Map(kHeap, 0x1000);
        guest.Map(kManager, 0x200);
        guest.Set(kBase + addr::kActorManagerPtr, kManager);
        guest.Set(kBase + addr::kGotCreateDefault, kBase + 0x3ee4f8c);
    }
    // The game's create: a request in the handle slot, ready at once, with the actor in state 3.
    void Create(std::uint64_t name_cell, std::uint64_t handle) {
        const std::size_t i = made.size();
        Made m;
        char text[64] = {};
        guest.Read(guest.Get<std::uint64_t>(name_cell), text, 63);
        m.name = text;
        m.request = kRequests + 0x100 * i;
        m.actor = kActors + 0x1000 * i;
        guest.Map(m.request, 0x30);
        guest.Map(m.actor, 0x400);
        guest.Map(kNames + 0x100 * i, 0x100);
        guest.Write(kNames + 0x100 * i, text, 64);
        guest.Set(m.actor, kVtable);
        guest.Set(m.actor + addr::kActorState, std::uint32_t{3});
        guest.Set(m.actor + 0x260, kNames + 0x100 * i);
        const std::array<float, 3> at = guest.Get<std::array<float, 3>>(kHeap + CoopPuppet::block::kCreateArg);
        guest.Set(m.actor + addr::kActorPosition, at);
        guest.Set(m.request, std::uint32_t{0x10000 | addr::kRequestReady});
        guest.Set(m.request + addr::kRequestActor, m.actor);
        guest.Set(handle, m.request);
        made.push_back(m);
    }
    // One game frame: an unfrozen world finishes what it was making.
    void Tick() {
        if (frozen) return;
        for (const Made& m : made) {
            if (guest.Get<std::uint32_t>(m.actor + addr::kActorState) == 3)
                guest.Set(m.actor + addr::kActorState, std::uint32_t{addr::kStatePresent});
        }
    }
    void Delete(std::uint64_t actor) {
        for (Made& m : made) {
            if (m.actor == actor) {
                m.deleted = true;
                guest.Set(actor + addr::kActorState, std::uint32_t{7});
            }
        }
    }
    std::uint32_t State(std::size_t i) { return guest.Get<std::uint32_t>(made[i].actor + addr::kActorState); }
    // Actors the game still has that are present (drawn somewhere).
    std::vector<std::string> Present() {
        std::vector<std::string> out;
        for (std::size_t i = 0; i < made.size(); ++i)
            if (State(i) == addr::kStatePresent) out.push_back(made[i].name);
        return out;
    }
};

// One frame of the cave's loop, with the game's functions faked; the game ticks after it.
std::vector<Call> Frame(Director& d, Game& g, std::uint64_t now_ms) {
    std::vector<Call> calls;
    auto call = d.Step(g.guest, false, 0, now_ms);
    while (call) {
        calls.push_back(*call);
        std::uint64_t result = 0;
        if (call->function == kBase + addr::kMalloc) {
            result = kHeap;
        } else if (call->function == kBase + addr::kCreate) {
            g.Create(call->x[1], call->x[3]);
            result = 1;
        } else if (call->function == kBase + addr::kRequestDelete) {
            g.Delete(call->x[0]);
            result = 1;
        } else if (call->function == kBase + addr::kTakeCreated) {
            REQUIRE(g.guest.Read(call->x[0] + addr::kRequestActor, &result, 8));
        } else {
            result = 1;
        }
        call = d.Step(g.guest, true, result, now_ms);
        REQUIRE(calls.size() < 16);
    }
    g.Tick();
    return calls;
}

CoopPuppet::Input Wants(const std::string& actor, bool keep_made) {
    CoopPuppet::Input in;
    in.main_base = kBase;
    in.scene = "KokiriForest_Adult";
    in.keep_made = keep_made;
    Target t;
    t.number = 20;
    t.actor = actor;
    t.position = {198.31f, 163.15f, 309.95f};
    in.targets.push_back(t);
    return in;
}

int Count(const std::vector<std::string>& log, const std::string& part) {
    return static_cast<int>(
        std::count_if(log.begin(), log.end(), [&](const std::string& l) { return l.find(part) != std::string::npos; }));
}

// Round TS1's pause: Goron equipped (a frozen world), 16 s later Zora, 25 s later unpaused. Returns the time.
std::uint64_t PauseAndChangeTunicTwice(Director& d, Game& g, bool keep_made) {
    d.SetInput(Wants("CoopSaria_Adult", keep_made));
    std::uint64_t t = 0;
    for (; t < 1000; t += 50) Frame(d, g, t);
    REQUIRE(d.Slots().size() == 1);
    REQUIRE(d.Slots()[0].phase == Phase::live);
    REQUIRE(g.Present() == std::vector<std::string>{"CoopSaria_Adult"});
    g.frozen = true;
    d.SetInput(Wants("CoopSaria_Adult_Goron", keep_made));
    for (; t < 17000; t += 50) Frame(d, g, t);
    d.SetInput(Wants("CoopSaria_Adult_Zora", keep_made));
    for (; t < 42000; t += 50) Frame(d, g, t);
    g.frozen = false;
    for (; t < 50000; t += 50) Frame(d, g, t);
    return t;
}

}  // namespace

TEST_CASE("puppet made: the switch, on by default only with local co-op") {
    CHECK(CoopPuppetMade::ModeFrom(nullptr) == Mode::local);
    CHECK(CoopPuppetMade::ModeFrom("") == Mode::local);
    CHECK(CoopPuppetMade::ModeFrom("0") == Mode::off);
    CHECK(CoopPuppetMade::ModeFrom("off") == Mode::off);
    CHECK(CoopPuppetMade::ModeFrom("1") == Mode::on);
    CHECK(CoopPuppetMade::ModeFrom("on") == Mode::on);
    CHECK(CoopPuppetMade::ModeFrom("what") == Mode::local);
    CHECK(CoopPuppetMade::On(Mode::local, true));
    CHECK_FALSE(CoopPuppetMade::On(Mode::local, false));   // the normal co-op launch: as before
    CHECK(CoopPuppetMade::On(Mode::on, false));
    CHECK_FALSE(CoopPuppetMade::On(Mode::off, true));
    CHECK_FALSE(CoopPuppet::Input{}.keep_made);
}

TEST_CASE("puppet made: what a timed-out create does") {
    // Nothing handed over, or the switch off: as before.
    CHECK(Keeper::OnTimeout(true, false, 0, false, 10001) == Timeout::retry);
    CHECK(Keeper::OnTimeout(false, true, 3, false, 10001) == Timeout::retry);
    // The game deleted it meanwhile: nothing to wait for or keep.
    CHECK(Keeper::OnTimeout(true, true, 7, false, 10001) == Timeout::retry);
    // The game has it and is still making it: waited for, up to kStuckMs.
    CHECK(Keeper::OnTimeout(true, true, 3, false, 10001) == Timeout::wait);
    CHECK(Keeper::OnTimeout(true, true, 3, false, Keeper::kStuckMs) == Timeout::wait);
    CHECK(Keeper::OnTimeout(true, true, 3, false, Keeper::kStuckMs + 1) == Timeout::give_up);
    // A tunic actor's fallback timeout counts as before, but its actor is kept in mind.
    CHECK(Keeper::OnTimeout(true, true, 3, true, 10001) == Timeout::give_up);
}

TEST_CASE("puppet made: an actor given up on is parked and deleted when the game has finished it") {
    Pages pages;
    const std::uint64_t actor = 0x1000, name = 0x3000;
    pages.Map(actor, 0x400);
    pages.Map(name, 0x100);
    pages.Set(actor, kVtable);
    pages.Set(actor + 0x2c, std::uint32_t{3});
    pages.Set(actor + 0x260, name);
    pages.Write(name, "CoopSaria_Adult_Goron", 22);
    pages.Set(actor + 0x31c, std::array<float, 3>{1, 2, 3});
    std::vector<std::string> log;
    const auto say = [&log](const std::string& l) { log.push_back(l); };
    Keeper k;
    k.GiveUp(MemoryOf(pages), {}, 20, "CoopSaria_Adult_Goron", actor, kVtable, 0, say);
    k.GiveUp(MemoryOf(pages), {}, 20, "CoopSaria_Adult_Goron", actor, kVtable, 0, say);   // (once only)
    CHECK(k.Size() == 1);
    CHECK(k.Holds(actor));

    // Still being made: nothing is written and nothing is deleted.
    pages.writes = 0;
    for (std::uint64_t t = 0; t < 30000; t += 100) {
        k.Frame(MemoryOf(pages), {}, {}, t, say);
        CHECK_FALSE(k.NextDelete(t).has_value());
    }
    CHECK(pages.writes == 0);
    CHECK(k.Size() == 1);

    // Finished: under the floor that same frame (both the place and its request), then one delete.
    pages.Set(actor + 0x2c, std::uint32_t{4});
    k.Frame(MemoryOf(pages), {}, {}, 30000, say);
    CHECK(pages.Get<std::array<float, 3>>(actor + 0x31c) == std::array<float, 3>{1, 2 - 500.0f, 3});
    CHECK(pages.Get<std::array<float, 3>>(actor + 0x358) == std::array<float, 3>{1, 2 - 500.0f, 3});
    const auto del = k.NextDelete(30000);
    REQUIRE(del.has_value());
    CHECK(*del == actor);
    CHECK_FALSE(k.NextDelete(30000).has_value());   // (one call at a time)
    k.Asked(1, say);
    CHECK_FALSE(k.NextDelete(30100).has_value());   // (asked: not again at once)
    // The game moved it back up meanwhile: it is held down, not parked twice as deep.
    pages.Set(actor + 0x31c, std::array<float, 3>{1, 2, 3});
    k.Frame(MemoryOf(pages), {}, {}, 30100, say);
    CHECK(pages.Get<std::array<float, 3>>(actor + 0x31c) == std::array<float, 3>{1, 2 - 500.0f, 3});
    pages.Set(actor + 0x2c, std::uint32_t{7});
    k.Frame(MemoryOf(pages), {}, {}, 30200, say);
    CHECK(k.Size() == 0);
    CHECK(Count(log, "kept in mind") == 1);
    CHECK(Count(log, "parked under the floor and deleted") == 1);
    CHECK(Count(log, "delete requested (returned 0x1)") == 1);
    CHECK(Count(log, "is deleted (state 7)") == 1);
}

TEST_CASE("puppet made: a freed address, another actor there, or a slot's own actor is never written or deleted") {
    for (int what = 0; what < 4; ++what) {
        CAPTURE(what);
        Pages pages;
        const std::uint64_t actor = 0x1000, name = 0x3000;
        pages.Map(actor, 0x400);
        pages.Map(name, 0x100);
        pages.Set(actor, kVtable);
        pages.Set(actor + 0x2c, std::uint32_t{3});
        pages.Set(actor + 0x260, name);
        pages.Write(name, "CoopSaria_Adult_Zora", 21);
        std::vector<std::string> log;
        const auto say = [&log](const std::string& l) { log.push_back(l); };
        Keeper k;
        k.GiveUp(MemoryOf(pages), {}, 20, "CoopSaria_Adult_Zora", actor, kVtable, 0, say);
        REQUIRE(k.Size() == 1);
        std::vector<std::uint64_t> in_use;
        pages.Set(actor + 0x2c, std::uint32_t{4});   // (present, whatever it is now)
        if (what == 0) pages.Set(actor, kVtable + 0x100);                     // freed and reused: another class
        if (what == 1) pages.Write(name, "Npc_Kokiri_WC_Saria\0", 21);        // the same class, another actor
        if (what == 2) in_use.push_back(actor);                               // a slot of the Director's has it
        if (what == 3) pages.Set(actor + 0x260, std::uint64_t{0x900000});     // its name cannot be read
        pages.writes = 0;
        k.Frame(MemoryOf(pages), {}, in_use, 100, say);
        CHECK(k.Size() == 0);
        CHECK(pages.writes == 0);
        CHECK_FALSE(k.NextDelete(100).has_value());
        CHECK(Count(log, what == 0 ? "is gone (the game freed it)" : "another actor now; left alone") == 1);
    }
    // No actor, no vtable: nothing kept.
    Pages pages;
    Keeper k;
    k.GiveUp(MemoryOf(pages), {}, 20, "X", 0, kVtable, 0, {});
    k.GiveUp(MemoryOf(pages), {}, 20, "X", 0x1000, 0, 0, {});
    CHECK(k.Size() == 0);
}

TEST_CASE("puppet made: a delete call not made is asked again, a delete not acted on three times at most") {
    Pages pages;
    const std::uint64_t actor = 0x1000;
    pages.Map(actor, 0x400);
    pages.Set(actor, kVtable);
    pages.Set(actor + 0x2c, std::uint32_t{4});
    std::vector<std::string> log;
    const auto say = [&log](const std::string& l) { log.push_back(l); };
    Keeper k;
    k.GiveUp(MemoryOf(pages), {}, 3, "CoopPuppet_Child", actor, kVtable, 0, say);   // (its name not readable: unnamed)
    k.Frame(MemoryOf(pages), {}, {}, 0, say);
    REQUIRE(k.NextDelete(0).has_value());
    k.NotAsked();   // the cave's own limit
    k.Frame(MemoryOf(pages), {}, {}, 20, say);
    REQUIRE(k.NextDelete(20).has_value());   // asked again next frame
    k.Asked(0, say);
    int asked = 1;
    for (std::uint64_t t = 40; t < 40000; t += 20) {
        k.Frame(MemoryOf(pages), {}, {}, t, say);
        if (k.NextDelete(t)) {
            ++asked;
            k.Asked(0, say);
        }
    }
    CHECK(asked == Keeper::kAsks);
    CHECK(k.Size() == 0);
    CHECK(Count(log, "did not delete it after 3 asks") == 1);
    // It is still held under the floor where it was parked.
    CHECK(pages.Get<std::array<float, 3>>(actor + 0x31c)[1] == doctest::Approx(-500.0f));
}

TEST_CASE("puppet made: a tunic change in the pause menu leaves no actor behind (round TS1)") {
    Game g;
    std::vector<std::string> log;
    Director d([&](const std::string& line) { log.push_back(line); });
    std::uint64_t t = PauseAndChangeTunicTwice(d, g, true);

    // One Goron actor was made in the pause and waited for, not a second and a third one beside it; on unpause it
    // was deleted and the Zora one made. Every actor the game handed over is the live puppet or deleted.
    REQUIRE(g.made.size() == 3);
    CHECK(g.made[0].name == "CoopSaria_Adult");
    CHECK(g.made[1].name == "CoopSaria_Adult_Goron");
    CHECK(g.made[2].name == "CoopSaria_Adult_Zora");
    CHECK(g.made[0].deleted);
    CHECK(g.made[1].deleted);
    CHECK_FALSE(g.made[2].deleted);
    CHECK(g.Present() == std::vector<std::string>{"CoopSaria_Adult_Zora"});
    REQUIRE(d.Slots().size() == 1);
    CHECK(d.Slots()[0].phase == Phase::live);
    CHECK(d.Slots()[0].actor == g.made[2].actor);
    CHECK(Count(log, "still making it") == 1);
    CHECK(Count(log, "trying again in 5 s") == 0);
    // The late Goron one was never drawn where it was made: under the floor from the frame it was finished.
    CHECK(g.guest.Get<std::array<float, 3>>(g.made[1].actor + addr::kActorPosition)[1] ==
          doctest::Approx(163.15f - Director::kHideDrop));
    // She stands where she is wanted.
    CHECK(g.guest.Get<std::array<float, 3>>(g.made[2].actor + addr::kActorPosition)[1] == doctest::Approx(163.15f));

    // Back to her own outfit in play: one more, and still only one present.
    d.SetInput(Wants("CoopSaria_Adult", true));
    for (const std::uint64_t end = t + 5000; t < end; t += 50) Frame(d, g, t);
    REQUIRE(g.made.size() == 4);
    CHECK(g.made[2].deleted);
    CHECK(g.Present() == std::vector<std::string>{"CoopSaria_Adult"});
}

TEST_CASE("puppet made: the switch off is the fault as it was, two actors left standing") {
    Game g;
    std::vector<std::string> log;
    Director d([&](const std::string& line) { log.push_back(line); });
    PauseAndChangeTunicTwice(d, g, false);
    // (as round TS1's log: a Goron and a Zora actor "not spawned ... trying again", then forgotten)
    CHECK(Count(log, "trying again in 5 s") >= 2);
    const auto present = g.Present();
    CHECK(present.size() >= 3);
    CHECK(std::count(present.begin(), present.end(), "CoopSaria_Adult_Goron") >= 1);
    int forgotten = 0;
    for (const auto& m : g.made)
        if (!m.deleted && m.actor != d.Slots()[0].actor) ++forgotten;
    CHECK(forgotten >= 2);
}

TEST_CASE("puppet made: an actor unfinished for a minute is given up on, and deleted when it is finished after all") {
    Game g;
    std::vector<std::string> log;
    Director d([&](const std::string& line) { log.push_back(line); });
    d.SetInput(Wants("CoopSaria_Adult", true));
    g.frozen = true;
    std::uint64_t t = 0;
    for (; t < Keeper::kStuckMs + 1000; t += 50) Frame(d, g, t);
    // Waited a minute for the first; then given up on, kept in mind, and after the usual 5 s one more is made.
    CHECK(g.made.size() == 1);
    CHECK(Count(log, "kept in mind") == 1);
    CHECK(Count(log, "trying again in 5 s") == 1);
    for (; t < Keeper::kStuckMs + 8000; t += 50) Frame(d, g, t);
    REQUIRE(g.made.size() == 2);
    g.frozen = false;
    for (const std::uint64_t end = t + 2000; t < end; t += 50) Frame(d, g, t);
    CHECK(g.made[0].deleted);
    CHECK_FALSE(g.made[1].deleted);
    CHECK(g.Present() == std::vector<std::string>{"CoopSaria_Adult"});
    CHECK(d.Slots()[0].phase == Phase::live);
    CHECK(d.Slots()[0].actor == g.made[1].actor);
    CHECK(Count(log, "parked under the floor and deleted") == 1);
}

TEST_CASE("puppet made: a tunic actor's fallback timeouts count as before, and its actors are deleted") {
    Game g;
    g.frozen = true;
    std::vector<std::string> log;
    Director d([&](const std::string& line) { log.push_back(line); });
    auto in = Wants("CoopPuppet_Adult_Blue", true);
    d.SetInput(in);
    std::uint64_t t = 0;
    for (; t < 2 * (Director::kCreateTimeoutMs + 5000) + 2000; t += 250) Frame(d, g, t);
    CHECK(d.FailedTunics() == std::vector<std::string>{"CoopPuppet_Adult_Blue"});
    CHECK(Count(log, "kept in mind") >= 2);
    g.frozen = false;
    for (const std::uint64_t end = t + 3000; t < end; t += 50) Frame(d, g, t);
    int standing = 0;
    for (const auto& m : g.made)
        if (!m.deleted && m.actor != d.Slots()[0].actor) ++standing;
    CHECK(standing == 0);
}
