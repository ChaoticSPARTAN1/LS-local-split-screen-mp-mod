// SPDX-License-Identifier: GPL-3.0-or-later
// Unit tests for B110 module-only Hookshot/Longshot DetectorAimHitInfo::detect fix (coop_local_hook_detect.h).
// Credit: ChaoticSPARTAN1.
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_hook_detect.h"

namespace {

struct FakeMem {
    std::map<std::uint64_t, std::vector<std::uint8_t>> mem;
    void Alloc(std::uint64_t base, std::size_t size) { mem[base].assign(size, 0); }
    bool Write(std::uint64_t a, const void* in, std::size_t n) {
        for (auto& [base, v] : mem)
            if (a >= base && a + n <= base + v.size()) {
                std::memcpy(v.data() + (a - base), in, n);
                return true;
            }
        return false;
    }
    bool Read(std::uint64_t a, void* out, std::size_t n) const {
        for (const auto& [base, v] : mem)
            if (a >= base && a + n <= base + v.size()) {
                std::memcpy(out, v.data() + (a - base), n);
                return true;
            }
        return false;
    }
    template <class T>
    void Put(std::uint64_t a, const T& val) {
        Write(a, &val, sizeof(T));
    }
    template <class T>
    T Get(std::uint64_t a) const {
        T val{};
        Read(a, &val, sizeof(T));
        return val;
    }
    CoopLocalHookDetect::ReadFn Reader() const {
        return [this](std::uint64_t a, void* out, std::size_t n) { return Read(a, out, n); };
    }
    CoopLocalHookDetect::WriteFn Writer() {
        return [this](std::uint64_t a, const void* in, std::size_t n) { return Write(a, in, n); };
    }
};

constexpr std::uint64_t kMain = 0x80020000ull;

struct Fixture {
    FakeMem m;
    std::uint64_t actor = 0x100000;
    std::uint64_t parts = 0x110000;
    std::uint64_t pcomp = 0x120000;
    std::uint64_t pa = 0x130000;
    std::uint64_t entries = 0x140000;
    std::uint64_t detector = 0x150000;
    std::uint64_t fake_vt = 0x160000;
    std::uint64_t cam_cell = 0x168000;
    std::uint64_t cam_mgr = 0x170000;
    std::uint64_t cam_holder = 0x178000;
    std::uint64_t cam_actor = 0x17c000;
    std::uint64_t cam_parts = 0x17e000;
    std::uint64_t cam_part = 0x180000;

    Fixture() {
        // Real vtable in main image.
        m.Alloc(kMain + CoopLocalHookDetect::addr::kVtable, 72);
        for (std::size_t i = 0; i < 9; i++) m.Put<std::uint64_t>(kMain + CoopLocalHookDetect::addr::kVtable + i * 8, 0x900000 + i * 0x10);
        m.Put<std::uint64_t>(kMain + CoopLocalHookDetect::addr::kVtable + 0x40, kMain + CoopLocalHookDetect::addr::kDetectFn);

        // CameraMgr singleton -> slot 0 handle -> cam_actor -> cam_parts -> cam_part (eye/look at +0xaa8/+0xab4).
        m.Alloc(kMain + CoopLocalHookAim::addr::kSlotManagerCell, 8);
        m.Put<std::uint64_t>(kMain + CoopLocalHookAim::addr::kSlotManagerCell, cam_cell);
        m.Alloc(cam_cell, 16);
        m.Put<std::uint64_t>(cam_cell, cam_mgr);
        m.Alloc(cam_mgr, 0x400);
        const std::uint64_t slot0 = cam_mgr + CoopLocalHookAim::addr::kSlotTable;
        m.Put<std::uint64_t>(slot0 + CoopLocalHookAim::addr::kSlotHolder, cam_holder);
        m.Put<std::uint32_t>(slot0 + CoopLocalHookAim::addr::kSlotId, 42);
        m.Alloc(cam_holder, 0x80);
        m.Put<std::uint64_t>(cam_holder + CoopLocalHookAim::addr::kHolderActor, cam_actor);
        m.Put<std::uint32_t>(cam_holder + CoopLocalHookAim::addr::kHolderId, 42);
        m.Alloc(cam_actor, 0x400);
        m.Put<std::uint32_t>(cam_actor + CoopLocalHookAim::addr::kActorState, 1);
        m.Put<std::uint64_t>(cam_actor + CoopLocalHookAim::addr::kActorParts, cam_parts);
        m.Alloc(cam_parts, 0x400);
        m.Put<std::uint64_t>(cam_parts + CoopLocalHookAim::addr::kPartsAimCamera, cam_part);
        m.Alloc(cam_part, 0xc00);
        const std::array<float, 6> p1_cam{1.0f, 2.0f, 3.0f, 10.0f, 2.0f, 3.0f};
        m.Write(cam_part + CoopLocalHookAim::addr::kCamEye, p1_cam.data(), sizeof p1_cam);

        // Extra Player actor -> parts -> pcomp + PA -> detector.
        m.Alloc(actor, 0x400);
        m.Alloc(parts, 0x400);
        m.Alloc(pcomp, 0x100);
        m.Alloc(pa, 0x100);
        m.Alloc(entries, 0x100);
        m.Alloc(detector, 0x80);
        m.Alloc(fake_vt, 72);

        m.Put<std::uint64_t>(actor + CoopLocalHookDetect::addr::kActorParts, parts);
        m.Put<std::uint64_t>(parts + CoopLocalHookDetect::addr::kPartsPlayerComp, pcomp);
        m.Put<std::uint64_t>(parts + CoopLocalHookDetect::addr::kPartsPa, pa);
        m.Put<std::uint64_t>(pa + CoopLocalHookDetect::addr::kPaEntries, entries);
        m.Put<std::uint32_t>(pa + CoopLocalHookDetect::addr::kPaCap, 4);
        m.Put<std::uint32_t>(entries + 16 * 2, CoopLocalHookDetect::addr::kHookDetectorHash);
        m.Put<std::uint64_t>(entries + 16 * 2 + 8, detector);
        m.Put<std::uint64_t>(detector, kMain + CoopLocalHookDetect::addr::kVtable);
        m.Put<std::uint8_t>(pcomp + CoopLocalHookDetect::addr::kPlayerCompAimByte, 0x20);
    }
};

}  // namespace

TEST_SUITE("local hook detect B110") {

TEST_CASE("FindDetector resolves PA hash 0xfddbd693 and checks aiming bit 0x20") {
    Fixture f;
    const auto lk = CoopLocalHookDetect::FindDetector(f.m.Reader(), f.actor, kMain + CoopLocalHookDetect::addr::kVtable, 0);
    CHECK(lk.pcomp == f.pcomp);
    CHECK(lk.detector == f.detector);
    CHECK(lk.aiming);

    f.m.Put<std::uint8_t>(f.pcomp + CoopLocalHookDetect::addr::kPlayerCompAimByte, 0x00);
    CHECK_FALSE(CoopLocalHookDetect::FindDetector(f.m.Reader(), f.actor, kMain + CoopLocalHookDetect::addr::kVtable, 0).aiming);
}

TEST_CASE("BuildFakeVtable clones 9 slots and replaces only +0x40 with ret") {
    Fixture f;
    REQUIRE(CoopLocalHookDetect::BuildFakeVtable(f.m.Reader(), f.m.Writer(), kMain, f.fake_vt));
    CHECK(f.m.Get<std::uint64_t>(f.fake_vt + 0x00) == 0x900000);
    CHECK(f.m.Get<std::uint64_t>(f.fake_vt + 0x08) == 0x900010);
    CHECK(f.m.Get<std::uint64_t>(f.fake_vt + 0x40) == kMain + CoopLocalHookDetect::addr::kRetFn);
}

TEST_CASE("Runner allocates vtable, patches detector, swaps slot 0, calls detect + update, restores slot 0 and vptr") {
    Fixture f;
    CoopLocalHookDetect::Runner runner(true);
    CoopLocalHookAim::Seats seats{};
    seats[0].first = f.actor;
    seats[0].second = CoopLocalHookAim::Look{{50.0f, 5.0f, 60.0f}, {70.0f, 6.0f, 80.0f}, true, 1000};
    const CoopLocalHookAim::Look p1_view{{1.0f, 2.0f, 3.0f}, {10.0f, 2.0f, 3.0f}, true, 1000};

    // Frame 1: lazy alloc of 72-byte cloned vtable.
    std::string log;
    auto c = runner.Step(kMain, seats, p1_view, 1010, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopPuppet::addr::kMalloc);
    CHECK(c->x[0] == 72);
    // Complete malloc -> builds fake vtable.
    c = runner.Step(kMain, seats, p1_view, 1010, f.m.Reader(), f.m.Writer(), true, f.fake_vt, &log);
    CHECK_FALSE(c);
    CHECK(runner.FakeVtable() == f.fake_vt);

    // Frame 2: patches detector vptr, swaps slot 0 -> Saria's aim ray, calls kDetectFn(detector).
    c = runner.Step(kMain, seats, p1_view, 1020, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalHookDetect::addr::kDetectFn);
    CHECK(c->x[0] == f.detector);
    CHECK(f.m.Get<std::uint64_t>(f.detector) == f.fake_vt);
    // Slot 0 now holds Saria's eye & target!
    std::array<float, 6> during{};
    f.m.Read(f.cam_part + CoopLocalHookAim::addr::kCamEye, during.data(), sizeof during);
    CHECK(during[0] == doctest::Approx(50.0f));
    CHECK(during[3] == doctest::Approx(70.0f));

    // After kDetectFn: slot 0 immediately restored to P1, and kUpdateFn(pcomp) is queued.
    c = runner.Step(kMain, seats, p1_view, 1020, f.m.Reader(), f.m.Writer(), true, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalHookDetect::addr::kUpdateFn);
    CHECK(c->x[0] == f.pcomp);
    std::array<float, 6> restored{};
    f.m.Read(f.cam_part + CoopLocalHookAim::addr::kCamEye, restored.data(), sizeof restored);
    CHECK(restored[0] == doctest::Approx(1.0f));
    CHECK(restored[3] == doctest::Approx(10.0f));
    CHECK(runner.DetectCount() == 1);

    // Finish kUpdateFn.
    c = runner.Step(kMain, seats, p1_view, 1020, f.m.Reader(), f.m.Writer(), true, 0, &log);
    CHECK_FALSE(c);

    // Frame 3: Saria stops aiming -> detector vptr is restored to real vtable, Runner becomes inactive!
    f.m.Put<std::uint8_t>(f.pcomp + CoopLocalHookDetect::addr::kPlayerCompAimByte, 0x00);
    c = runner.Step(kMain, seats, p1_view, 1030, f.m.Reader(), f.m.Writer(), false, 0, &log);
    CHECK_FALSE(c);
    CHECK(f.m.Get<std::uint64_t>(f.detector) == kMain + CoopLocalHookDetect::addr::kVtable);
    CHECK_FALSE(runner.Active());

    // Frame 4: stale game_view does NOT patch detector vptr (fails safe).
    f.m.Put<std::uint8_t>(f.pcomp + CoopLocalHookDetect::addr::kPlayerCompAimByte, 0x20);
    const CoopLocalHookAim::Look stale_view{{1.0f, 2.0f, 3.0f}, {10.0f, 2.0f, 3.0f}, true, 100};
    seats[0].second.at_ms = 2000;
    c = runner.Step(kMain, seats, stale_view, 2010, f.m.Reader(), f.m.Writer(), false, 0, &log);
    CHECK_FALSE(c);
    CHECK(f.m.Get<std::uint64_t>(f.detector) == kMain + CoopLocalHookDetect::addr::kVtable);

    // Frame 5: if after_call is missed mid-detect, next !after_call defensively restores slot 0 AND actor change
    // clears patched_ without dereferencing freed detector memory.
    const CoopLocalHookAim::Look fresh_view{{1.0f, 2.0f, 3.0f}, {10.0f, 2.0f, 3.0f}, true, 2000};
    c = runner.Step(kMain, seats, fresh_view, 2010, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(runner.Active());
    // Simulate missed after_call + seat gone (actor == 0): slot 0 restored, old detector NOT touched, Active() false.
    seats[0].first = 0;
    c = runner.Step(kMain, seats, fresh_view, 2020, f.m.Reader(), f.m.Writer(), false, 0, &log);
    CHECK_FALSE(c);
    CHECK_FALSE(runner.Active());
    f.m.Read(f.cam_part + CoopLocalHookAim::addr::kCamEye, restored.data(), sizeof restored);
    CHECK(restored[0] == doctest::Approx(1.0f));
    CHECK(restored[3] == doctest::Approx(10.0f));
    CHECK(f.m.Get<std::uint64_t>(f.detector) == f.fake_vt);   // stale detector untouched when actor changed!

    // Off-switch disables everything.
    CHECK(CoopLocalHookDetect::AllowedFrom(nullptr, nullptr));
    CHECK_FALSE(CoopLocalHookDetect::AllowedFrom("0", nullptr));
    CHECK_FALSE(CoopLocalHookDetect::AllowedFrom(nullptr, "0"));
}

}  // namespace
