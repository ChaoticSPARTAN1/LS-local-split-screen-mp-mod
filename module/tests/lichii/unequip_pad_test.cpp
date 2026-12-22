// SPDX-License-Identifier: GPL-3.0-or-later
// Local split's own sword and shield take-off, players 2 to 4 at their Link's read (lichii/hook/coop_unequip_pad.h).
// Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <cstring>
#include <map>
#include <vector>

#include "coop_unequip_pad.h"

namespace {
namespace P = CoopUnequipPad;

// Guest memory: little words at addresses, nothing else mapped.
struct Mem {
    std::map<std::uint64_t, std::uint8_t> bytes;
    int writes = 0;
    void Put32(std::uint64_t at, std::uint32_t v) {
        for (int i = 0; i < 4; ++i) bytes[at + static_cast<std::uint64_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
    }
    std::uint32_t Get32(std::uint64_t at) const {
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(bytes.at(at + static_cast<std::uint64_t>(i))) << (8 * i);
        return v;
    }
    void Put64(std::uint64_t at, std::uint64_t v) {
        for (int i = 0; i < 8; ++i) bytes[at + static_cast<std::uint64_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
    }
    bool Read(std::uint64_t at, void* out, std::size_t n) const {
        auto* p = static_cast<std::uint8_t*>(out);
        for (std::size_t i = 0; i < n; ++i) {
            const auto it = bytes.find(at + i);
            if (it == bytes.end()) return false;
            p[i] = it->second;
        }
        return true;
    }
    bool Write(std::uint64_t at, const void* in, std::size_t n) {
        const auto* p = static_cast<const std::uint8_t*>(in);
        for (std::size_t i = 0; i < n; ++i) {
            if (bytes.find(at + i) == bytes.end()) return false;
            bytes[at + i] = p[i];
        }
        ++writes;
        return true;
    }
};
// The controller words of one controller.
void Controller(Mem& m, std::uint64_t c, std::uint32_t held, std::uint32_t pressed, std::uint32_t w114) {
    m.Put32(c + 0x8, held);
    m.Put32(c + 0xc, pressed);
    m.Put32(c + 0x114, w114);
}
struct Players {
    std::map<std::uint64_t, int> of;
    int Of(std::uint64_t actor) const {
        const auto it = of.find(actor);
        return it == of.end() ? 0 : it->second;
    }
};
constexpr std::uint64_t kCtl0 = 0x1000, kCtl1 = 0x2000, kCtl2 = 0x3000;
constexpr std::uint32_t kGameB = 1u << 1, kGameZl = 1u << 2, kGameR = 1u << 14;
constexpr std::uint64_t kNpadB = 1ull << 1, kNpadR = 1ull << 7, kNpadA = 1ull << 0;
}  // namespace

TEST_CASE("unequip pad: switches: strip on by default, game bits as hex or npad") {
    const P::Switches def = P::Switches::From(nullptr, nullptr, nullptr);
    CHECK(def.strip);
    CHECK_FALSE(def.sword);
    CHECK_FALSE(def.shield);
    const P::Switches s = P::Switches::From("0", "0x2", "npad");
    CHECK_FALSE(s.strip);
    REQUIRE(s.sword);
    CHECK(*s.sword == P::GameBits{false, 0x2});
    REQUIRE(s.shield);
    CHECK(s.shield->npad);
    CHECK(P::Switches::From("off", nullptr, nullptr).strip == false);
    CHECK(P::Switches::From("1", nullptr, nullptr).strip);
    CHECK(P::GameBitsFrom("0x4000")->mask == 0x4000u);
    CHECK_FALSE(P::GameBitsFrom("4000"));   // (0x required)
    CHECK_FALSE(P::GameBitsFrom("0x"));
    CHECK_FALSE(P::GameBitsFrom("0xZ"));
    CHECK(P::GameBitsFrom("0X80")->mask == 0x80u);
    CHECK_FALSE(P::GameBitsFrom("B"));
    CHECK_FALSE(P::GameBitsFrom(""));
    CHECK_FALSE(P::GameBitsFrom("0x123456789"));
}

TEST_CASE("unequip pad: the learner reads a button's game bit from presses beside the controller's words") {
    P::BitLearner l;
    // R on Npad bit 7 is the game's bit 14; B (Npad 1) is the game's bit 1; A (Npad 0) the game's 0.
    const auto frame = [&](int seat, std::uint64_t npad) {
        std::uint32_t game = 0;
        if (npad & kNpadB) game |= kGameB;
        if (npad & kNpadR) game |= kGameR;
        if (npad & kNpadA) game |= 1u;
        return l.See(seat, npad, game, game);
    };
    std::uint64_t learned = 0;
    for (int press = 0; press < 3; ++press) {
        for (int f = 0; f < 12; ++f) learned |= frame(1, 0);
        for (int f = 0; f < 4; ++f) learned |= frame(1, kNpadR);
    }
    for (int f = 0; f < 12; ++f) learned |= frame(1, 0);
    CHECK((learned & kNpadR) != 0);
    CHECK(l.Bit(7) == 14);
    CHECK(l.Bit(1) == -1);   // B never pressed: not read
    std::uint64_t unknown = 0;
    CHECK(l.GameMask(kNpadR | kNpadB, &unknown) == kGameR);
    CHECK(unknown == kNpadB);
}

TEST_CASE("unequip pad: the learner is not fooled by one frame of lag or by a button always held with another") {
    P::BitLearner l;
    // The game's word follows the pad one frame late: the edge frames are not counted, so it still learns.
    std::uint64_t prev = 0;
    const auto lagged = [&](std::uint64_t npad) {
        const std::uint32_t game = (prev & kNpadB) ? kGameB : 0;
        prev = npad;
        return l.See(2, npad, game, 0);
    };
    for (int press = 0; press < 4; ++press) {
        for (int f = 0; f < 10; ++f) lagged(0);
        for (int f = 0; f < 3; ++f) lagged(kNpadB);
    }
    for (int f = 0; f < 10; ++f) lagged(0);
    CHECK(l.Bit(1) == 1);

    // R always held together with A: two game bits follow it, so it is not read (ambiguous), never a wrong one.
    P::BitLearner both;
    for (int press = 0; press < 5; ++press) {
        for (int f = 0; f < 10; ++f) both.See(1, 0, 0, 0);
        for (int f = 0; f < 5; ++f) both.See(1, kNpadR | kNpadA, kGameR | 1u, 0);
    }
    for (int f = 0; f < 10; ++f) both.See(1, 0, 0, 0);
    CHECK(both.Bit(7) == -1);
    CHECK((both.Ambiguous() & kNpadR) != 0);

    // A bit that is set when the button is NOT held too (a held other button) is no candidate.
    P::BitLearner noisy;
    for (int press = 0; press < 4; ++press) {
        for (int f = 0; f < 10; ++f) noisy.See(1, 0, kGameZl, 0);   // ZL held all along
        for (int f = 0; f < 5; ++f) noisy.See(1, kNpadB, kGameZl | kGameB, 0);
    }
    for (int f = 0; f < 10; ++f) noisy.See(1, 0, kGameZl, 0);
    CHECK(noisy.Bit(1) == 1);
}

TEST_CASE("unequip pad: the learner needs 3 presses and enough frames, seats keep their own last frame") {
    P::BitLearner l;
    for (int press = 0; press < 2; ++press) {
        for (int f = 0; f < 40; ++f) l.See(1, 0, 0, 0);
        for (int f = 0; f < 20; ++f) l.See(1, kNpadB, kGameB, 0);
    }
    for (int f = 0; f < 40; ++f) l.See(1, 0, 0, 0);
    CHECK(l.Bit(1) == -1);   // only 2 presses
    CHECK(l.Presses(1) == 2);
    // A third press on another seat counts too (one game layout for every controller).
    for (int f = 0; f < 3; ++f) l.See(2, 0, 0, 0);
    for (int f = 0; f < 3; ++f) l.See(2, kNpadB, kGameB, 0);
    CHECK(l.Bit(1) == 1);
    CHECK(l.See(9, kNpadB, kGameB, 0) == 0);   // (no such seat)
}

TEST_CASE("unequip pad: a piece's game bits: the variable, else learned, else the sword's default") {
    P::BitLearner l;
    std::uint64_t unknown = 9;
    CHECK(P::PieceMask(std::nullopt, 0, l, P::kSwordDefault, &unknown) == 0u);   // nothing of it off
    CHECK(unknown == 0);
    CHECK(P::PieceMask(std::nullopt, kNpadB, l, P::kSwordDefault, &unknown) == kGameB);   // the default (bit 1)
    CHECK(unknown == 0);
    CHECK(P::PieceMask(std::nullopt, kNpadR, l, 0, &unknown) == 0u);   // the shield: no default, not read yet
    CHECK(unknown == kNpadR);
    CHECK(P::PieceMask(P::GameBits{false, 0x4000}, kNpadR, l, 0, &unknown) == 0x4000u);
    CHECK(unknown == 0);
    CHECK(P::PieceMask(P::GameBits{true, 0}, kNpadR, l, 0, &unknown) == static_cast<std::uint32_t>(kNpadR));
    // learned wins over the default
    for (int press = 0; press < 3; ++press) {
        for (int f = 0; f < 12; ++f) l.See(1, 0, 0, 0);
        for (int f = 0; f < 4; ++f) l.See(1, kNpadB, 1u << 9, 0);
    }
    for (int f = 0; f < 12; ++f) l.See(1, 0, 0, 0);
    CHECK(P::PieceMask(std::nullopt, kNpadB, l, P::kSwordDefault, &unknown) == (1u << 9));
}

TEST_CASE("unequip pad: the strip takes the bits out of HER controller at site 0 and puts them back at site 1") {
    Mem m;
    Controller(m, kCtl0, kGameB, kGameB, kGameB);
    Controller(m, kCtl1, kGameB | kGameZl | 1u, kGameB, kGameB | 1u);
    P::Strip s;
    CHECK(s.Idle());
    s.SetMask(1, kGameB);
    CHECK_FALSE(s.Idle());
    const auto rd = [&](std::uint64_t a, void* o, std::size_t n) { return m.Read(a, o, n); };
    const auto wr = [&](std::uint64_t a, const void* i, std::size_t n) { return m.Write(a, i, n); };
    s.OnLinkRead(0, 1, kCtl1, kCtl0, rd, wr);
    CHECK(m.Get32(kCtl1 + 0x8) == (kGameZl | 1u));   // B out, ZL and A kept
    CHECK(m.Get32(kCtl1 + 0xc) == 0u);
    CHECK(m.Get32(kCtl1 + 0x114) == 1u);
    CHECK(m.Get32(kCtl0 + 0x8) == kGameB);           // player 1's never touched
    CHECK(s.Taken(1) == 1);
    s.OnLinkRead(1, 1, kCtl1, kCtl0, rd, wr);
    CHECK(m.Get32(kCtl1 + 0x8) == (kGameB | kGameZl | 1u));
    CHECK(m.Get32(kCtl1 + 0xc) == kGameB);
    CHECK(m.Get32(kCtl1 + 0x114) == (kGameB | 1u));
    CHECK(s.GivenBack() == 1);
    // only the bits that were there are put back: a word without B stays without it
    Controller(m, kCtl1, 0, kGameB, 0);
    s.OnLinkRead(0, 1, kCtl1, kCtl0, rd, wr);
    s.OnLinkRead(1, 1, kCtl1, kCtl0, rd, wr);
    CHECK(m.Get32(kCtl1 + 0x8) == 0u);
    CHECK(m.Get32(kCtl1 + 0xc) == kGameB);
    CHECK(m.Get32(kCtl1 + 0x114) == 0u);
}

TEST_CASE("unequip pad: never player 1's controller, never a seat with nothing off, never a remote Link") {
    Mem m;
    Controller(m, kCtl0, kGameB, kGameB, kGameB);
    Controller(m, kCtl2, kGameB, kGameB, kGameB);
    P::Strip s;
    const auto rd = [&](std::uint64_t a, void* o, std::size_t n) { return m.Read(a, o, n); };
    const auto wr = [&](std::uint64_t a, const void* i, std::size_t n) { return m.Write(a, i, n); };
    s.SetMask(1, kGameB);
    // seat 1 reading controller 0 (no pad of its own: it follows player 1's): not written
    s.OnLinkRead(0, 1, kCtl0, kCtl0, rd, wr);
    CHECK(m.Get32(kCtl0 + 0x8) == kGameB);
    // seat 2 has nothing off
    s.OnLinkRead(0, 2, kCtl2, kCtl0, rd, wr);
    CHECK(m.Get32(kCtl2 + 0x8) == kGameB);
    // seat 0 (player 1 or a remote Link) and seats past 3: nothing
    s.OnLinkRead(0, 0, kCtl2, kCtl0, rd, wr);
    s.OnLinkRead(0, 4, kCtl2, kCtl0, rd, wr);
    CHECK(m.Get32(kCtl2 + 0x8) == kGameB);
    CHECK(m.writes == 0);
    // closed again: idle
    s.SetMask(1, 0);
    CHECK(s.Idle());
}

TEST_CASE("unequip pad: a button read without its stick read is dropped, never put back into a new frame") {
    Mem m;
    Controller(m, kCtl0, 0, 0, 0);
    Controller(m, kCtl1, kGameB, 0, 0);
    P::Strip s;
    const auto rd = [&](std::uint64_t a, void* o, std::size_t n) { return m.Read(a, o, n); };
    const auto wr = [&](std::uint64_t a, const void* i, std::size_t n) { return m.Write(a, i, n); };
    s.SetMask(1, kGameB);
    s.OnLinkRead(0, 1, kCtl1, kCtl0, rd, wr);
    CHECK(m.Get32(kCtl1 + 0x8) == 0u);
    // the game fills the controller anew (B let go), and the next read comes with no stick read between
    Controller(m, kCtl1, 0, 0, 0);
    s.OnLinkRead(0, 1, kCtl1, kCtl0, rd, wr);
    CHECK(s.Dropped() == 1);
    s.OnLinkRead(1, 1, kCtl1, kCtl0, rd, wr);
    CHECK(m.Get32(kCtl1 + 0x8) == 0u);   // nothing put back: B is not pressed now
    // the mask cleared while a take-out waits: still put back (not idle until then)
    Controller(m, kCtl1, kGameB, 0, 0);
    s.OnLinkRead(0, 1, kCtl1, kCtl0, rd, wr);
    s.SetMask(1, 0);
    CHECK_FALSE(s.Idle());
    s.OnLinkRead(1, 1, kCtl1, kCtl0, rd, wr);
    CHECK(m.Get32(kCtl1 + 0x8) == kGameB);
    CHECK(s.Idle());
}

TEST_CASE("unequip pad: OnLinkSite finds the reading Link's seat, and does nothing while idle") {
    Mem m;
    constexpr std::uint64_t kComponent = 0x9000, kHerActor = 0x7700, kHisActor = 0x6600;
    m.Put64(kComponent + P::kComponentActor, kHerActor);
    m.Put64(kComponent + 0x100 + P::kComponentActor, kHisActor);
    Controller(m, kCtl0, kGameB, 0, 0);
    Controller(m, kCtl1, kGameB, 0, 0);
    Players players;
    players.of[kHerActor] = 1;
    const auto rd = [&](std::uint64_t a, void* o, std::size_t n) { return m.Read(a, o, n); };
    const auto wr = [&](std::uint64_t a, const void* i, std::size_t n) { return m.Write(a, i, n); };
    P::Strip& s = P::TheStrip();
    s.SetMask(1, 0);
    s.SetMask(2, 0);
    s.SetMask(3, 0);
    P::OnLinkSite(0, kComponent, kCtl1, kCtl0, players, rd, wr);
    CHECK(m.Get32(kCtl1 + 0x8) == kGameB);   // idle: not even the actor read
    s.SetMask(1, kGameB);
    P::OnLinkSite(2, kComponent, kCtl1, kCtl0, players, rd, wr);   // (a menu site: nothing)
    CHECK(m.Get32(kCtl1 + 0x8) == kGameB);
    P::OnLinkSite(0, kComponent + 0x100, kCtl0, kCtl0, players, rd, wr);   // player 1's Link
    CHECK(m.Get32(kCtl0 + 0x8) == kGameB);
    P::OnLinkSite(0, kComponent, kCtl1, kCtl0, players, rd, wr);
    CHECK(m.Get32(kCtl1 + 0x8) == 0u);
    P::OnLinkSite(1, kComponent, kCtl1, kCtl0, players, rd, wr);
    CHECK(m.Get32(kCtl1 + 0x8) == kGameB);
    s.SetMask(1, 0);
    CHECK(s.Idle());
}
