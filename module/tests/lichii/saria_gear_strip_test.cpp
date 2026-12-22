// SPDX-License-Identifier: GPL-3.0-or-later
// Saria's puppet and the game's own boots or mask (lichii/hook/coop_puppet.cpp, Director::Equip; the rules are
// coop_saria_outfit.h's): a piece the puppet put on itself from the local game's flags is taken off with the game's
// call when the target says it is not hers to wear (Target::saria_off), and never without that.
// No emulator code: guest memory is a set of fake pages, as in puppet_test.cpp. Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <array>
#include <map>
#include <string>
#include <vector>

#include "coop_puppet.h"
#include "coop_saria_outfit.h"

namespace {

using CoopPuppet::Call;
using CoopPuppet::Director;
using CoopPuppet::Phase;
using CoopPuppet::Target;
namespace addr = CoopPuppet::addr;

constexpr std::uint64_t kBase = 0x80000000;
constexpr std::uint64_t kHeap = 0x200000000;
constexpr std::uint64_t kManager = 0x300000000;
constexpr std::uint64_t kDefault = kBase + 0x3ee4f8c;
constexpr std::uint64_t kRequest = 0x400000000;
constexpr std::uint64_t kActor = 0x400002000;
constexpr std::uint64_t kVtable = kBase + 0x4000000;
constexpr std::uint64_t kParts = 0x500000000;
constexpr std::uint64_t kEu = kParts + 0x800;
constexpr std::uint32_t kNone = 0xFFFFFFFFu;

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
        return true;
    }
    template <typename T>
    void Set(std::uint64_t address, const T& v) {
        REQUIRE(Write(address, &v, sizeof(T)));
    }

private:
    std::map<std::uint64_t, std::array<std::uint8_t, 0x1000>> pages_;
};

struct Game {
    Pages guest;
    std::uint64_t unequip_result = 1;
    Game() {
        guest.Map(kBase + addr::kActorManagerPtr, 8);
        guest.Map(kBase + addr::kGotCreateDefault, 8);
        guest.Map(kHeap, 0x1000);
        guest.Map(kManager, 0x200);
        guest.Map(kRequest, 0x30);
        guest.Map(kActor, 0x400);
        guest.Map(kParts, 0x1000);
        guest.Set(kBase + addr::kActorManagerPtr, kManager);
        guest.Set(kBase + addr::kGotCreateDefault, kDefault);
    }
    void Spawn(std::uint64_t handle) {
        guest.Set(kRequest, std::uint32_t{0x10000 | addr::kRequestReady});
        guest.Set(handle, kRequest);
        guest.Set(kRequest + addr::kRequestActor, kActor);
        guest.Set(kActor, kVtable);
        guest.Set(kActor + addr::kActorState, std::uint32_t{4});
    }
    // The puppet's own equipment: what the game put in each armor link when it made the actor (kNone: nothing).
    void Links(std::uint32_t head, std::uint32_t tunic, std::uint32_t boots) {
        guest.Set(kActor + addr::kActorParts, kParts);
        guest.Set(kParts + addr::kPartsEquipmentUser, kEu);
        const std::uint32_t ids[4] = {head, tunic, boots, kNone};
        for (std::uint64_t i = 0; i < 4; ++i)
            guest.Set(kEu + addr::kArmorLinks + addr::kEquipSlotStride * i + addr::kEquipSlotId, ids[i]);
    }
};

Target Her(std::uint8_t off = 0) {
    Target t;
    t.number = 1;
    t.actor = "CoopSaria_Child";
    t.position = {4, 5, 6};
    for (auto& g : t.gear) g = std::string();   // (known, nothing worn: the puppet wears nothing of the player's)
    t.saria_off = off;
    return t;
}

CoopPuppet::Input Wants(Target t) {
    CoopPuppet::Input in;
    in.main_base = kBase;
    in.scene = "KokiriForest_Child";
    in.targets = {std::move(t)};
    return in;
}

std::vector<Call> Frame(Director& d, Game& g, std::uint64_t now_ms) {
    std::vector<Call> calls;
    auto call = d.Step(g.guest, false, 0, now_ms);
    while (call) {
        calls.push_back(*call);
        std::uint64_t result = 0;
        if (call->function == kBase + addr::kMalloc) result = kHeap;
        else if (call->function == kBase + addr::kCreate) result = 1;
        else if (call->function == kBase + addr::kUnequipArmor) result = g.unequip_result;
        else if (call->function == kBase + addr::kTakeCreated) REQUIRE(g.guest.Read(call->x[0] + addr::kRequestActor, &result, 8));
        call = d.Step(g.guest, true, result, now_ms);
        REQUIRE(calls.size() < 16);
    }
    return calls;
}

// Her puppet made and live, with nothing in its armor links yet.
void MakeLive(Director& d, Game& g, const Target& t) {
    d.SetInput(Wants(t));
    auto calls = Frame(d, g, 0);
    REQUIRE(calls.size() == 2);
    g.Spawn(calls[1].x[3]);
    g.Links(kNone, kNone, kNone);
    Frame(d, g, 10);
    Frame(d, g, 15);
    REQUIRE(d.Slots()[0].phase == Phase::live);
}

std::vector<Call> Unequips(const std::vector<Call>& calls) {
    std::vector<Call> out;
    for (const Call& c : calls)
        if (c.function == kBase + addr::kUnequipArmor) out.push_back(c);
    return out;
}

}  // namespace

TEST_CASE("saria gear: the game's own boots on her puppet stay without the target's bit, as before") {
    Game g;
    Director d;
    MakeLive(d, g, Her());
    g.Links(kNone, kNone, 7);                              // (the game put its boots on her when it made her)
    d.SetInput(Wants(Her()));
    CHECK(Unequips(Frame(d, g, 1000)).empty());
    CHECK(Unequips(Frame(d, g, 2000)).empty());
    g.Links(3, kNone, 7);                                  // (and a mask)
    CHECK(Unequips(Frame(d, g, 3000)).empty());
}

TEST_CASE("saria gear: the tunic comes off as before, then the boots and the mask the target names") {
    Game g;
    std::vector<std::string> log;
    Director d([&](const std::string& line) { log.push_back(line); }, false, true);
    MakeLive(d, g, Her());
    g.Links(3, 9, 7);                                      // (a mask, Link's tunic and his boots, all the game's own)
    d.SetInput(Wants(Her(0x04)));                          // (boots only: armor link 2)
    auto calls = Unequips(Frame(d, g, 1000));
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].x[0] == kEu);
    CHECK(calls[0].x[1] == 1u);                            // (the tunic first, as before the rules)
    g.Links(3, kNone, 7);                                  // (the game took it off)
    calls = Unequips(Frame(d, g, 1600));
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].x[0] == kEu);
    CHECK(calls[0].x[1] == 2u);                            // (the boots)
    CHECK(calls[0].x[2] == 0u);
    g.Links(3, kNone, kNone);
    CHECK(Unequips(Frame(d, g, 2200)).empty());            // (the mask is hers to wear: its bit is not set)
    d.SetInput(Wants(Her(0x05)));                          // (the Bunny Hood: the head link too)
    calls = Unequips(Frame(d, g, 2800));
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].x[1] == 0u);
    g.Links(kNone, kNone, kNone);
    CHECK(Unequips(Frame(d, g, 3400)).empty());            // (nothing left: nothing asked)
    CHECK(Unequips(Frame(d, g, 9000)).empty());
    int boots = 0, head = 0;
    for (const auto& line : log) {
        boots += line.find("(Saria) takes off the game's boots") != std::string::npos;
        head += line.find("(Saria) takes off the game's head") != std::string::npos;
    }
    CHECK(boots == 1);
    CHECK(head == 1);
}

TEST_CASE("saria gear: boots the game will not take off are asked for once, the other links still are") {
    Game g;
    std::vector<std::string> log;
    Director d([&](const std::string& line) { log.push_back(line); }, false, true);
    MakeLive(d, g, Her());
    g.Links(3, kNone, 7);
    g.unequip_result = 0;                                  // (refused)
    d.SetInput(Wants(Her(0x05)));
    auto calls = Unequips(Frame(d, g, 1000));
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].x[1] == 2u);
    g.unequip_result = 1;
    calls = Unequips(Frame(d, g, 1600));                   // (the boots are not asked again; the mask is)
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].x[1] == 0u);
    g.Links(kNone, kNone, 7);
    CHECK(Unequips(Frame(d, g, 2200)).empty());
    CHECK(Unequips(Frame(d, g, 9000)).empty());
    int refused = 0;
    for (const auto& line : log) refused += line.find("did not take its boots off; not asked again") != std::string::npos;
    CHECK(refused == 1);
}

TEST_CASE("saria gear: a Link puppet's boots are never touched, whatever the target says") {
    Game g;
    Director d;
    Target link = Her();
    link.actor = "CoopPuppet_Child";
    MakeLive(d, g, link);
    g.Links(3, 9, 7);
    link.saria_off = 0x05;                                 // (the planner never sets it for Link; even so)
    d.SetInput(Wants(link));
    CHECK(Unequips(Frame(d, g, 1000)).empty());
    CHECK(Unequips(Frame(d, g, 2000)).empty());
}
