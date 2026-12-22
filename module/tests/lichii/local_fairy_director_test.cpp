// Tests for the Director's local-Saria switch (CoopPuppet::Director::SetLocalSaria, lichii/hook/coop_puppet.h).
// Local split's Saria steps (her voice's user, her Player's Link hidden, the pause close-up and its one call a
// frame) keep one state for the whole game, so with two Directors in a frame (the puppets', then the fairies' once a
// local Saria has a fairy: coop_local_fairy.h) only the puppets' may run them. Here: they run once a frame with both
// Directors, and the fairies' Director leaves that state as the puppets' Director left it. No emulator code: guest
// memory is a map of fake bytes.
#include <doctest/doctest.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "coop_link_sound.h"
#include "coop_local_pause_saria.h"
#include "coop_local_saria.h"
#include "coop_puppet.h"

namespace {

namespace S = CoopLocalSaria;
namespace P = CoopLocalPauseSaria;
namespace addr = CoopPuppet::addr;
using CoopPuppet::Call;
using CoopPuppet::Director;
using CoopPuppet::Target;

class Memory : public CoopPuppet::Guest {
public:
    void Map(std::uint64_t address, std::size_t size) {
        for (std::uint64_t i = 0; i < size; ++i) bytes_[address + i];
    }
    bool Read(std::uint64_t address, void* out, std::size_t size) override {
        auto* o = static_cast<std::uint8_t*>(out);
        for (std::size_t i = 0; i < size; ++i) {
            const auto it = bytes_.find(address + i);
            if (it == bytes_.end()) return false;
            o[i] = it->second;
        }
        return true;
    }
    bool Write(std::uint64_t address, const void* in, std::size_t size) override {
        const auto* p = static_cast<const std::uint8_t*>(in);
        for (std::size_t i = 0; i < size; ++i) {
            const auto it = bytes_.find(address + i);
            if (it == bytes_.end()) return false;
            it->second = p[i];
        }
        return true;
    }
    template <typename T>
    void Put(std::uint64_t address, const T& value) {
        Map(address, sizeof(T));
        Write(address, &value, sizeof(T));
    }
    template <typename T>
    T Get(std::uint64_t address) {
        T value{};
        Read(address, &value, sizeof(T));
        return value;
    }
    void Text(std::uint64_t address, const std::string& text) {
        Map(address, (text.size() + 1 + 7) & ~std::size_t{7});
        Write(address, text.c_str(), text.size() + 1);
    }

private:
    std::map<std::uint64_t, std::uint8_t> bytes_;
};

constexpr std::uint64_t kBase = 0x80000000;    // main
constexpr std::uint64_t kHeap = 0x200000000;   // what the fake malloc gives
constexpr std::uint64_t kManager = 0x300000000;
constexpr std::uint64_t kDefault = kBase + 0x3ee4f8c;
constexpr std::uint64_t kOwner = 0x500000, kPouch = 0x600000;   // the pouch manager, through its owner

// What a Director's cave has of the game: the actor manager, the walker's default, a heap block, the pouch manager.
struct Game {
    Memory guest;
    Game() {
        guest.Put<std::uint64_t>(kBase + addr::kActorManagerPtr, kManager);
        guest.Put<std::uint64_t>(kBase + addr::kGotCreateDefault, kDefault);
        guest.Map(kHeap, 0x1000);
        guest.Map(kManager, 0x200);
        guest.Put<std::uint64_t>(kBase + P::pouch::kOwnerPtr, kOwner);
        guest.Put<std::uint64_t>(kOwner + P::pouch::kManager, kPouch);
        guest.Map(kPouch, 0x400);
    }
};

// One frame of the cave for one Director, the game's functions faked (a create is taken and never finishes).
std::vector<Call> Frame(Director& d, Game& g, std::uint64_t now_ms) {
    std::vector<Call> calls;
    auto call = d.Step(g.guest, false, 0, now_ms);
    while (call) {
        calls.push_back(*call);
        const std::uint64_t result = call->function == kBase + addr::kMalloc ? kHeap : 1;
        call = d.Step(g.guest, true, result, now_ms);
        REQUIRE(calls.size() < 16);
    }
    return calls;
}

// The fairies' input of a split frame: one fairy for player 2's Saria, as CoopLocalFairy::Pick cuts her target down
// (her number, no source Player).
CoopPuppet::Input FairyInput() {
    Target t;
    t.number = S::NumberFor(1);
    t.actor = "Dm_Npc_Navi";
    t.position = {1.0f, 2.0f, 3.0f};
    CoopPuppet::Input in;
    in.main_base = kBase;
    in.scene = "KokiriForest_Child";
    in.targets.push_back(std::move(t));
    return in;
}
CoopPuppet::Input PuppetsInput() {
    CoopPuppet::Input in;
    in.main_base = kBase;
    in.scene = "KokiriForest_Child";
    return in;
}

// The fairies' Director as coop_fairy.cpp makes it; `local_saria` true: as it was before the switch (review B1).
struct Fairies {
    std::vector<std::string> lines;
    Director director{[this](const std::string& l) { lines.push_back(l); }};
    explicit Fairies(bool local_saria = false) {
        director.SetMatrixCall(true);
        director.SetLocalSaria(local_saria);
        director.SetInput(FairyInput());
    }
};

// Player 2's Player with its model (the hide mask), its SLink user, an empty EquipmentUser; her puppet's block.
struct World {
    Memory m;
    static constexpr std::uint64_t kActor = 0x10000, kParts = 0x20000, kModel = 0x30000, kEu = 0x40000;
    static constexpr std::uint64_t kXLink = 0x50000, kUser = 0x51000, kBlock = 0x60000, kPuppet = 0x70000;
    World() {
        m.Put<std::uint32_t>(kActor + addr::kActorState, 4);
        m.Put<std::uint64_t>(kActor + 0x270, kParts);
        m.Put<std::uint64_t>(kParts + 0x260, kModel);
        m.Put<std::uint8_t>(kModel + S::hide::kMask, 0);
        m.Put<std::uint32_t>(kModel + S::hide::kDirty, 0);
        m.Put<std::uint64_t>(kParts + 0x68, kXLink);
        m.Put<std::uint64_t>(kXLink + 0x78, kUser);
        // A separate, loaded SLink user and asset accessor on Saria's visible actor.
        m.Put<std::uint64_t>(0x70000 + 0x270, 0x71000);
        m.Put<std::uint64_t>(0x71000 + 0x68, 0x72000);
        m.Put<std::uint64_t>(0x72000 + 0x78, 0x73000);
        m.Put<std::uint64_t>(0x73000 + 0x58, 0x74000);
        m.Put<std::uint64_t>(0x74000 + 0x18, 0x75000);
        m.Put<std::uint64_t>(kParts + addr::kPartsEquipmentUser, kEu);
        for (std::uint64_t i = 0; i < 8; ++i)
            m.Put<std::uint32_t>(kEu + addr::kEquipSlots + 0x18 * i + 0x10, 0xFFFFFFFFu);
        for (std::uint64_t i = 0; i < addr::kArmorLinkCount; ++i)
            m.Put<std::uint32_t>(kEu + addr::kArmorLinks + 0x18 * i + 0x10, 0xFFFFFFFFu);
        m.Put<std::uint64_t>(kBlock + S::kZeroCell, 0);
    }
    std::uint8_t Mask() { return m.Get<std::uint8_t>(kModel + S::hide::kMask); }
    // What the puppets' Director hands CoopLocalSaria::CaveFrame while her puppet is live and shown.
    S::Driven Driven() const { return {S::NumberFor(1), kActor, kPuppet, kBlock, true, true}; }
};

int Count(const std::vector<std::string>& lines, std::string_view part) {
    int n = 0;
    for (const auto& l : lines) n += l.find(part) != std::string::npos ? 1 : 0;
    return n;
}

// An emit of one of Link's voice keys on `user`: the cell the game is given instead (0: the call as it is).
std::uint64_t EmitVoice(std::uint64_t user) {
    Memory names;
    names.Put<std::uint64_t>(0x100, 0x200);
    names.Put<std::uint64_t>(0x200, 0x300);
    names.Text(0x300, "SwordAttack_M_01");
    const CoopLinkSound::Read read = [&names](std::uint64_t a, void* out, std::size_t n) { return names.Read(a, out, n); };
    const std::uint64_t cell = S::TheVoice().OnEmit(user, 0x100, read);
    S::TheVoice().Take(1, 0);   // (the kept name: not left for another test)
    return cell;
}

// A pouch actor at `at` named `name`, present, with its model and an empty EquipmentUser.
void PouchActor(Memory& m, std::uint64_t at, const std::string& name) {
    m.Put<std::uint32_t>(at + addr::kActorState, 4);
    m.Put<std::uint64_t>(at + 0x260, at + 0x800);
    m.Text(at + 0x800, name);
    m.Put<std::uint64_t>(at + 0x270, at + 0x400);
    m.Put<std::uint64_t>(at + 0x400 + 0x260, at + 0x600);
    m.Put<std::uint8_t>(at + 0x600 + S::hide::kMask, 0);
    m.Put<std::uint32_t>(at + 0x600 + S::hide::kDirty, 0);
    m.Map(at + 0x600 + 0x100, 0x100);   // (the model's flag words and matrix)
    const std::uint64_t eu = at + 0x2000;
    m.Put<std::uint64_t>(at + 0x400 + addr::kPartsEquipmentUser, eu);
    for (std::uint64_t i = 0; i < 8; ++i)
        m.Put<std::uint32_t>(eu + addr::kEquipSlots + 0x18 * i + 0x10, 0xFFFFFFFFu);
    for (std::uint64_t i = 0; i < addr::kArmorLinkCount; ++i)
        m.Put<std::uint32_t>(eu + addr::kArmorLinks + 0x18 * i + 0x10, 0xFFFFFFFFu);
}

bool IsPauseMalloc(const Call& c) {
    return c.function == kBase + addr::kMalloc && c.x[0] == P::manager::kBlockSize;
}
bool AnyPauseMalloc(const std::vector<Call>& calls) {
    for (const Call& c : calls)
        if (IsPauseMalloc(c)) return true;
    return false;
}

}  // namespace

TEST_CASE("director local saria: on by default, and the fairies' Director is told off") {
    Director puppets;
    CHECK(puppets.LocalSaria());
    CHECK(puppets.LocalSariaFrames() == 0);
    Fairies fairies;
    CHECK_FALSE(fairies.director.LocalSaria());
    Fairies as_before(true);
    CHECK(as_before.director.LocalSaria());
}

TEST_CASE("director local saria: with both Directors the steps run once a frame, in the puppets' Director only") {
    P::ResetManager();
    P::ResetCave();
    Game g;
    Director puppets;
    Fairies fairies;
    puppets.SetInput(PuppetsInput());
    constexpr std::uint64_t kFrames = 12;
    for (std::uint64_t f = 1; f <= kFrames; ++f) {
        // The caller list's order in the game: the puppets' Director, then the fairies'.
        Frame(puppets, g, 1000 + 33 * f);
        Frame(fairies.director, g, 1000 + 33 * f);
        CHECK(puppets.LocalSariaFrames() + fairies.director.LocalSariaFrames() == f);   // one a frame, never two
    }
    CHECK(puppets.Frames() == kFrames);
    CHECK(fairies.director.Frames() == kFrames);
    CHECK(puppets.LocalSariaFrames() == kFrames);
    CHECK(fairies.director.LocalSariaFrames() == 0);
    // The fairies' Director still does its own work: it made a slot for her fairy and asked the game for it.
    const auto slots = fairies.director.Slots();
    REQUIRE(slots.size() == 1);
    CHECK(slots[0].number == S::NumberFor(1));
    CHECK(slots[0].phase != CoopPuppet::Phase::no_block);
    // Not one line of local Saria's from the fairies' Director (the round's log check: 'fairy ... local Saria:' is 0).
    CHECK(Count(fairies.lines, "local Saria:") == 0);
}

TEST_CASE("director local saria: as it was (the switch left on in both) the steps ran twice a frame") {
    P::ResetManager();
    P::ResetCave();
    Game g;
    Director puppets;
    Fairies as_before(true);
    puppets.SetInput(PuppetsInput());
    for (std::uint64_t f = 1; f <= 5; ++f) {
        Frame(puppets, g, 1000 + 33 * f);
        Frame(as_before.director, g, 1000 + 33 * f);
    }
    CHECK(puppets.LocalSariaFrames() + as_before.director.LocalSariaFrames() == 10);   // review B1: two a frame
}

TEST_CASE("director local saria: a frame with no game runs none of it in either Director") {
    Game g;
    Director puppets;
    Fairies fairies;
    CoopPuppet::Input none;   // (main_base 0)
    puppets.SetInput(none);
    fairies.director.SetInput(none);
    Frame(puppets, g, 1000);
    Frame(fairies.director, g, 1000);
    CHECK(puppets.LocalSariaFrames() == 0);
    CHECK(fairies.director.LocalSariaFrames() == 0);
}

TEST_CASE("director local saria: the fairies' Director leaves her voice and her Link's hide as the puppets' set them") {
    World w;
    Game g;
    const std::vector<std::uint64_t> players{World::kActor};
    std::vector<std::string> lines;
    const auto log = [&lines](const std::string& l) { lines.push_back(l); };
    // The puppets' Director's call of the frame (her puppet live and shown): Link hidden, her voice's user set.
    S::CaveFrame(w.m, {w.Driven()}, players, 1000, log);
    REQUIRE(w.Mask() == S::hide::kOurs);
    REQUIRE(Count(lines, "hidden") == 1);
    REQUIRE(EmitVoice(World::kUser) == World::kBlock + S::kZeroCell);

    Fairies fairies;
    for (std::uint64_t f = 1; f <= 6; ++f) {
        const std::uint64_t now = 1000 + 33 * f;
        Frame(fairies.director, g, now);   // (after the puppets' Director, as in the game)
        // Her voice is still hers between the two Directors' frames (the emit thread reads it at any time).
        CHECK(EmitVoice(World::kUser) == World::kBlock + S::kZeroCell);
        S::CaveFrame(w.m, {w.Driven()}, players, now + 33, log);   // the puppets' Director, the next frame
        CHECK(w.Mask() == S::hide::kOurs);
    }
    // Hidden once per join, never said again; and the entry is still there to take the hide off when she goes.
    CHECK(Count(lines, "hidden") == 1);
    Frame(fairies.director, g, 2000);
    S::CaveFrame(w.m, {}, players, 2033, log);   // (player 2 picks Link: no Saria target any more)
    CHECK(w.Mask() == 0);
    CHECK(Count(lines, "drawn again") == 1);
    CHECK(EmitVoice(World::kUser) == 0);
}

TEST_CASE("director local saria: as it was, the second Director took her voice off and forgot the hidden Link") {
    // The same frames with the switch left on in the fairies' Director: what review B1 read in the code.
    World w;
    Game g;
    const std::vector<std::uint64_t> players{World::kActor};
    std::vector<std::string> lines;
    const auto log = [&lines](const std::string& l) { lines.push_back(l); };
    S::CaveFrame(w.m, {w.Driven()}, players, 1000, log);
    REQUIRE(Count(lines, "hidden") == 1);
    REQUIRE(EmitVoice(World::kUser) == World::kBlock + S::kZeroCell);
    Fairies as_before(true);
    Frame(as_before.director, g, 1033);
    CHECK(EmitVoice(World::kUser) == 0);                         // Link's voice on player 2's Player again
    S::CaveFrame(w.m, {w.Driven()}, players, 1066, log);
    CHECK(Count(lines, "hidden") == 2);                          // said again: one line a frame in the game
    Frame(as_before.director, g, 1099);
    S::CaveFrame(w.m, {}, players, 1133, log);                   // she goes: nothing left to take the hide off
    CHECK(w.Mask() == S::hide::kOurs);
    CHECK(Count(lines, "drawn again") == 0);
    // (tidy the shared state for the other tests: hidden once more by the one Director, then she goes)
    S::CaveFrame(w.m, {w.Driven()}, players, 1166, log);
    S::CaveFrame(w.m, {}, players, 1200, log);
    CHECK(w.Mask() == 0);
    EmitVoice(World::kUser);
}

TEST_CASE("director local saria: the fairies' Director does not flip the pause close-up's show edge") {
    constexpr std::uint64_t kPreview = 0x100000, kHer = 0x200000, kHerBlock = 0x300000;
    P::ResetCave();
    Memory m;
    PouchActor(m, kPreview, "PouchPlayer_Child");
    PouchActor(m, kHer, "CoopPouchSaria_Child");
    P::Switches sw;
    sw.mode = P::Switches::Mode::owner;
    sw.debug = true;   // (one "show N:" line per show edge)
    std::vector<std::string> lines;
    const auto log = [&lines](const std::string& l) { lines.push_back(l); };
    const S::Driven shown{P::kNumber, kPreview, kHer, kHerBlock, true, true};
    Game g;
    // Her close-up open over several frames, the fairies' Director running after each of the puppets' frames.
    Fairies fairies;
    for (std::uint64_t f = 0; f < 5; ++f) {
        P::CaveFrame(m, {shown}, 1000 + 33 * f, log, sw);
        Frame(fairies.director, g, 1000 + 33 * f);
    }
    CHECK(Count(lines, "show 1:") == 1);
    CHECK(Count(lines, "show 2:") == 0);                        // opened once: one show
    CHECK(m.Get<std::uint8_t>(kPreview + 0x600 + S::hide::kMask) == S::hide::kOurs);
    P::CaveFrame(m, {}, 1200, log, sw);                          // closed: the close-up's Link drawn again
    CHECK(m.Get<std::uint8_t>(kPreview + 0x600 + S::hide::kMask) == 0);

    // As it was: each of the second Director's frames ends the show, so every frame is a new one.
    P::ResetCave();
    lines.clear();
    Fairies as_before(true);
    for (std::uint64_t f = 0; f < 3; ++f) {
        P::CaveFrame(m, {shown}, 2000 + 33 * f, log, sw);
        Frame(as_before.director, g, 2000 + 33 * f);
    }
    CHECK(Count(lines, "show 3:") == 1);
    P::CaveFrame(m, {}, 2200, log, sw);
    P::ResetCave();
}

TEST_CASE("director local saria: only the puppets' Director asks the pause close-up's call") {
    const P::Switches& sw = P::TheSwitches();
    if (sw.way != P::Switches::Way::manager || sw.mode == P::Switches::Mode::off) return;   // (switched off by the environment)
    P::ResetManager();
    P::ResetCave();
    Game g;
    P::Wish wish;
    wish.on = true;   // a seat plays Saria: the manager way wants its block first (one malloc)
    P::Publish(wish);
    Fairies fairies;
    for (std::uint64_t f = 1; f <= 4; ++f) {
        CHECK_FALSE(AnyPauseMalloc(Frame(fairies.director, g, 1000 + 33 * f)));
    }
    // Nobody asked yet: the call is still there for the puppets' Director, which makes it first in its frame.
    Director puppets;
    puppets.SetInput(PuppetsInput());
    const auto calls = Frame(puppets, g, 2000);
    REQUIRE_FALSE(calls.empty());
    CHECK(IsPauseMalloc(calls[0]));
    // As it was, the fairies' Director would have taken it.
    P::ResetManager();
    P::Publish(wish);
    Fairies as_before(true);
    CHECK(AnyPauseMalloc(Frame(as_before.director, g, 3000)));
    P::ResetManager();
    P::ResetCave();
}
