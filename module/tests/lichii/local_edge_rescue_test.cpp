// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <map>

#include "coop_local_edge_rescue.h"

namespace {

using namespace CoopLocalEdgeRescue;

struct FakeCtlMem {
    std::map<std::uint64_t, std::uint32_t> words;

    void Set(std::uint64_t ctl, std::uint32_t trig, std::uint32_t rel, std::uint32_t hold) {
        words[ctl + addr::kCtlTrig] = trig;
        words[ctl + addr::kCtlRel] = rel;
        words[ctl + addr::kCtlHold] = hold;
    }

    std::uint32_t Trig(std::uint64_t ctl) const {
        const auto it = words.find(ctl + addr::kCtlTrig);
        return it != words.end() ? it->second : 0;
    }
    std::uint32_t Rel(std::uint64_t ctl) const {
        const auto it = words.find(ctl + addr::kCtlRel);
        return it != words.end() ? it->second : 0;
    }
    std::uint32_t Hold(std::uint64_t ctl) const {
        const auto it = words.find(ctl + addr::kCtlHold);
        return it != words.end() ? it->second : 0;
    }

    bool Read(std::uint64_t a, void* out, std::size_t n) const {
        if (n != 4) return false;
        const auto it = words.find(a);
        const std::uint32_t v = it != words.end() ? it->second : 0;
        std::memcpy(out, &v, 4);
        return true;
    }
    bool Write(std::uint64_t a, const void* in, std::size_t n) {
        if (n != 4) return false;
        std::uint32_t v = 0;
        std::memcpy(&v, in, 4);
        words[a] = v;
        return true;
    }
};

}  // namespace

TEST_CASE("local edge rescue: reproduces and fixes live #99/#100 & #107/#108 dropped P1 jump trigger") {
    constexpr std::uint64_t kCtl0 = 0x10000000ull;
    constexpr std::uint64_t kCtl1 = 0x10001000ull;
    FakeCtlMem mem;
    const auto rd = [&](std::uint64_t a, void* o, std::size_t n) { return mem.Read(a, o, n); };
    const auto wr = [&](std::uint64_t a, const void* i, std::size_t n) { return mem.Write(a, i, n); };

    Rescuer r(true);

    // Frame 7980: prime both P1 (seat 0) and P2 (seat 1) idle (0/0).
    mem.Set(kCtl0, 0, 0, 0);
    mem.Set(kCtl1, 0, 0, 0);
    CHECK(r.OnLinkRead(0, 0, kCtl0, kCtl0, 1000, rd, wr).rescued_trig == 0);
    CHECK(r.OnLinkRead(1, 0, kCtl0, kCtl0, 1000, rd, wr).restored == false);
    CHECK(r.OnLinkRead(0, 1, kCtl1, kCtl0, 1000, rd, wr).rescued_trig == 0);
    CHECK(r.OnLinkRead(1, 1, kCtl1, kCtl0, 1000, rd, wr).restored == false);

    // Frame 7981: P2 runs Site 0 while c1=(0x8, 0x8) -> normal trigger, nothing rescued.
    mem.Set(kCtl1, 0x8u, 0, 0x8u);
    CHECK(r.OnLinkRead(0, 1, kCtl1, kCtl0, 1016, rd, wr).rescued_trig == 0);
    CHECK(mem.Trig(kCtl1) == 0x8u);
    CHECK(r.OnLinkRead(1, 1, kCtl1, kCtl0, 1016, rd, wr).restored == false);

    // ControllerMgr::calc runs next tick BEFORE P1's Site 0 -> c0=(0, 0x8) (mTrig=0x8 LOST!).
    mem.Set(kCtl0, 0, 0, 0x8u);
    const Result s0 = r.OnLinkRead(0, 0, kCtl0, kCtl0, 1033, rd, wr);
    CHECK(s0.rescued_trig == 0x8u);
    CHECK(s0.rescued_rel == 0u);
    // PlayerController::calc (between Site 0 and Site 1) now sees mTrig == 0x8!
    CHECK(mem.Trig(kCtl0) == 0x8u);
    CHECK(mem.Hold(kCtl0) == 0x8u);

    // Site 1 restores c0->mTrig cleanly back to 0.
    const Result s1 = r.OnLinkRead(1, 0, kCtl0, kCtl0, 1033, rd, wr);
    CHECK(s1.restored);
    CHECK(mem.Trig(kCtl0) == 0u);

    // Frame 7983: Jump button still held (0, 0x8) -> MUST NOT double-trigger!
    const Result next = r.OnLinkRead(0, 0, kCtl0, kCtl0, 1050, rd, wr);
    CHECK(next.rescued_trig == 0u);
    CHECK(mem.Trig(kCtl0) == 0u);
    CHECK(r.TrigRescued(0) == 1);
}

TEST_CASE("local edge rescue: works for ALL buttons and missed releases without double-triggering") {
    constexpr std::uint64_t kCtl0 = 0x10000000ull;
    FakeCtlMem mem;
    const auto rd = [&](std::uint64_t a, void* o, std::size_t n) { return mem.Read(a, o, n); };
    const auto wr = [&](std::uint64_t a, const void* i, std::size_t n) { return mem.Write(a, i, n); };

    Rescuer r(true);
    mem.Set(kCtl0, 0, 0, 0);
    r.OnLinkRead(0, 0, kCtl0, kCtl0, 100, rd, wr);
    r.OnLinkRead(1, 0, kCtl0, kCtl0, 100, rd, wr);

    // Multi-button press: A(0x1) | B(0x2) | ZL(0x4) | X(0x8) | Y(0x10) | ZR(0x20) | L(1<<13) | R(1<<14) | D-Pad(0xf<<16)
    constexpr std::uint32_t kAll = 0x000f603fu;
    // Suppose only A (0x1) kept its native mTrig while the rest lost mTrig.
    mem.Set(kCtl0, 0x1u, 0, kAll);
    const Result press = r.OnLinkRead(0, 0, kCtl0, kCtl0, 116, rd, wr);
    CHECK(press.rescued_trig == (kAll & ~0x1u));
    CHECK(mem.Trig(kCtl0) == kAll);
    // Site 1 clears ONLY the rescued bits, leaving native 0x1 intact!
    CHECK(r.OnLinkRead(1, 0, kCtl0, kCtl0, 116, rd, wr).restored);
    CHECK(mem.Trig(kCtl0) == 0x1u);

    // Next frame: all released, mRelease dropped (0) -> missed_rel rescues all!
    mem.Set(kCtl0, 0, 0, 0);
    const Result rel = r.OnLinkRead(0, 0, kCtl0, kCtl0, 133, rd, wr);
    CHECK(rel.rescued_trig == 0u);
    CHECK(rel.rescued_rel == kAll);
    CHECK(mem.Rel(kCtl0) == kAll);
    CHECK(r.OnLinkRead(1, 0, kCtl0, kCtl0, 133, rd, wr).restored);
    CHECK(mem.Rel(kCtl0) == 0u);

    // Subsequent idle frame: nothing rescued.
    CHECK(r.OnLinkRead(0, 0, kCtl0, kCtl0, 150, rd, wr).rescued_rel == 0u);
}

TEST_CASE("local edge rescue: safe re-prime on first call, gap, controller swap, NotifySkipped, and off-switch") {
    constexpr std::uint64_t kCtl0 = 0x10000000ull;
    constexpr std::uint64_t kCtl1 = 0x10001000ull;
    FakeCtlMem mem;
    const auto rd = [&](std::uint64_t a, void* o, std::size_t n) { return mem.Read(a, o, n); };
    const auto wr = [&](std::uint64_t a, const void* i, std::size_t n) { return mem.Write(a, i, n); };

    Rescuer r(true);

    // 1. First call while button already held -> re-primes, no false trigger.
    mem.Set(kCtl0, 0, 0, 0x8u);
    CHECK(r.OnLinkRead(0, 0, kCtl0, kCtl0, 1000, rd, wr).rescued_trig == 0u);

    // Release -> prime 0.
    mem.Set(kCtl0, 0, 0x8u, 0);
    r.OnLinkRead(0, 0, kCtl0, kCtl0, 1016, rd, wr);

    // 2. Gap > 250ms (e.g. pause menu) with button held -> re-primes, no false trigger.
    mem.Set(kCtl0, 0, 0, 0x4u);
    CHECK(r.OnLinkRead(0, 0, kCtl0, kCtl0, 1400, rd, wr).rescued_trig == 0u);

    // 3. Controller pointer swap (e.g. Quick Swap pad swap) -> re-primes, no false trigger.
    mem.Set(kCtl1, 0, 0, 0x1u);
    CHECK(r.OnLinkRead(0, 0, kCtl1, kCtl0, 1416, rd, wr).rescued_trig == 0u);

    // 4. NotifySkipped (Quick Swap / Talk idle hold) -> re-primes on return.
    mem.Set(kCtl0, 0, 0, 0);
    r.OnLinkRead(0, 0, kCtl0, kCtl0, 1432, rd, wr);
    r.NotifySkipped(0);
    mem.Set(kCtl0, 0, 0, 0x2u);
    CHECK(r.OnLinkRead(0, 0, kCtl0, kCtl0, 1448, rd, wr).rescued_trig == 0u);

    // 5. Extra seat sharing controller 0 (own_pads=0 mirror mode) NEVER writes controller 0.
    mem.Set(kCtl0, 0, 0, 0);
    r.OnLinkRead(0, 1, kCtl0, kCtl0, 1464, rd, wr);
    mem.Set(kCtl0, 0, 0, 0x8u);
    CHECK(r.OnLinkRead(0, 1, kCtl0, kCtl0, 1480, rd, wr).rescued_trig == 0u);
    CHECK(mem.Trig(kCtl0) == 0u);

    // 6. Off-switch parsing.
    CHECK(EnabledFrom(nullptr));
    CHECK(EnabledFrom("1"));
    CHECK_FALSE(EnabledFrom("0"));
    CHECK_FALSE(EnabledFrom("off"));
}
