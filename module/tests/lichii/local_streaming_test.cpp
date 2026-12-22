// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <cstring>
#include <map>
#include <vector>

#include "coop_local_streaming.h"
#include "coop_local_voidout.h"

namespace {

using namespace CoopLocalStreaming;

struct FakeMem {
    std::map<std::uint64_t, std::uint8_t> bytes;

    void PutU32(std::uint64_t a, std::uint32_t v) { Write(a, &v, sizeof v); }
    void PutU64(std::uint64_t a, std::uint64_t v) { Write(a, &v, sizeof v); }
    std::uint32_t GetU32(std::uint64_t a) const {
        std::uint32_t v = 0;
        Read(a, &v, sizeof v);
        return v;
    }
    std::uint64_t GetU64(std::uint64_t a) const {
        std::uint64_t v = 0;
        Read(a, &v, sizeof v);
        return v;
    }
    bool Read(std::uint64_t a, void* out, std::size_t n) const {
        auto* p = static_cast<std::uint8_t*>(out);
        for (std::size_t i = 0; i < n; ++i) {
            const auto it = bytes.find(a + i);
            if (it == bytes.end()) return false;
            p[i] = it->second;
        }
        return true;
    }
    bool Write(std::uint64_t a, const void* in, std::size_t n) {
        const auto* p = static_cast<const std::uint8_t*>(in);
        for (std::size_t i = 0; i < n; ++i) bytes[a + i] = p[i];
        return true;
    }
};

}  // namespace

TEST_CASE("CoopLocalStreaming multi-anchor PVS allocates once and registers P2 + P1 each frame") {
    constexpr std::uint64_t kMain = 0x80020000ull;
    constexpr std::uint64_t kPvsMgr = 0x20000000ull;
    constexpr std::uint64_t kScratch = 0x30000000ull;
    FakeMem mem;
    mem.PutU64(kMain + addr::kPreComputedCullingMgrPtr, kPvsMgr);

    Switches sw;
    sw.areacull_guard = false;
    Runner runner(sw);

    const ReadFn rf = [&](std::uint64_t a, void* o, std::size_t n) { return mem.Read(a, o, n); };
    const WriteFn wf = [&](std::uint64_t a, const void* i, std::size_t n) { return mem.Write(a, i, n); };

    Want w;
    w.active = true;
    w.p1 = {10.0f, 110.0f, 20.0f};
    w.p2 = {-126.0f, 114.5f, -36.8f};

    // Frame 1: allocates 32-byte scratch buffer, then immediately emits P2 & P1 PVS anchor calls.
    auto c0 = runner.Step(kMain, w, rf, wf, false, 0);
    REQUIRE(c0.has_value());
    CHECK(c0->function == kMain + CoopPuppet::addr::kMalloc);
    CHECK(c0->x[0] == addr::kScratchBytes);

    auto c1 = runner.Step(kMain, w, rf, wf, true, kScratch);
    REQUIRE(c1.has_value());
    CHECK(c1->function == kMain + addr::kAddPreComputedCullingBasePos);
    CHECK(c1->x[0] == kPvsMgr);
    CHECK(c1->x[1] == kScratch);

    // Check P2 torso anchor written at scratch+0 and P1 torso anchor at scratch+12.
    float anchors[6] = {};
    REQUIRE(mem.Read(kScratch, anchors, sizeof anchors));
    CHECK(anchors[0] == doctest::Approx(-126.0f));
    CHECK(anchors[1] == doctest::Approx(114.5f + addr::kAnchorEyeOffsetY));
    CHECK(anchors[2] == doctest::Approx(-36.8f));
    CHECK(anchors[3] == doctest::Approx(10.0f));
    CHECK(anchors[4] == doctest::Approx(110.0f + addr::kAnchorEyeOffsetY));
    CHECK(anchors[5] == doctest::Approx(20.0f));

    auto c2 = runner.Step(kMain, w, rf, wf, true, 0);
    REQUIRE(c2.has_value());
    CHECK(c2->function == kMain + addr::kAddPreComputedCullingBasePos);
    CHECK(c2->x[0] == kPvsMgr);
    CHECK(c2->x[1] == kScratch + 12);

    auto done = runner.Step(kMain, w, rf, wf, true, 0);
    CHECK_FALSE(done.has_value());
}

TEST_CASE("CoopLocalStreaming AreaCullingMgr guard validates vtable and engages only when separated") {
    constexpr std::uint64_t kMain = 0x80020000ull;
    constexpr std::uint64_t kScene = 0x21000000ull;
    constexpr std::uint64_t kComps = 0x22000000ull;
    constexpr std::uint64_t kArr = 0x23000000ull;
    constexpr std::uint64_t kAc = 0x24000000ull;
    FakeMem mem;
    mem.PutU64(kMain + addr::kSceneModulePtr, kScene);
    mem.PutU64(kScene + addr::kSceneComps, kComps);
    mem.PutU32(kComps + addr::kCompsCount, addr::kAreaCullingMinCount);
    mem.PutU64(kComps + addr::kCompsArray, kArr);
    mem.PutU64(kArr + addr::kAreaCullingSlotOff, kAc);
    mem.PutU64(kAc, kMain + addr::kAreaCullingMgrVtable);
    mem.PutU32(kAc + addr::kAreaCullingPos, 0x3f800000u);
    mem.PutU64(kAc + addr::kAreaCullingHeadCount, 3);

    Switches sw;
    sw.pvs_p2 = false;
    sw.areacull_dist = 15.0f;
    Runner runner(sw);

    const ReadFn rf = [&](std::uint64_t a, void* o, std::size_t n) { return mem.Read(a, o, n); };
    const WriteFn wf = [&](std::uint64_t a, const void* i, std::size_t n) { return mem.Write(a, i, n); };

    // Close together (5 m) -> untouched.
    Want w;
    w.active = true;
    w.p1 = {0, 110, 0};
    w.p2 = {5, 110, 0};
    std::string note;
    runner.Step(kMain, w, rf, wf, false, 0, &note);
    CHECK_FALSE(runner.AreaGuarded());
    CHECK(mem.GetU32(kAc + addr::kAreaCullingPos) == 0x3f800000u);
    CHECK(mem.GetU64(kAc + addr::kAreaCullingHeadCount) == 3);

    // Separated (130 m, B120 Kokiri scenario) -> writes engine NaN sentinel and clears active cull ring.
    w.p2 = {-126.0f, 114.5f, -36.8f};
    runner.Step(kMain, w, rf, wf, false, 0, &note);
    CHECK(runner.AreaGuarded());
    CHECK(mem.GetU32(kAc + addr::kAreaCullingPos) == addr::kNanSentinel);
    CHECK(mem.GetU64(kAc + addr::kAreaCullingHeadCount) == 0);
    CHECK_FALSE(note.empty());

    // Wrong vtable -> refuses to touch memory (crash-safe).
    mem.PutU64(kAc, 0xdeadbeefull);
    mem.PutU32(kAc + addr::kAreaCullingPos, 0x12345678u);
    Runner runner2(sw);
    runner2.Step(kMain, w, rf, wf, false, 0);
    CHECK_FALSE(runner2.AreaGuarded());
    CHECK(mem.GetU32(kAc + addr::kAreaCullingPos) == 0x12345678u);
}

TEST_CASE("CoopLocalStreaming FloorRescue catches sudden deep fall when far apart") {
    FloorRescue fr;
    FloorRescue::In in;
    in.active = true;
    in.scene = "HyruleField_Adult";
    in.p1 = {0.0f, 151.0f, 0.0f};
    in.p2 = {80.0f, 150.0f, 0.0f};

    // Establish grounded Y over 6 steady frames.
    for (int i = 0; i < 6; ++i) {
        auto out = fr.Step(in);
        CHECK_FALSE(out.warp_p2.has_value());
    }
    // Sudden 15 m vertical drop (same XZ) -> rescues P2 cleanly onto safe_p1 ground level (+0.05 m).
    in.safe_p1 = Vec3{1.5f, 149.3f, 0.0f};
    in.p2[1] = 134.0f;
    auto out = fr.Step(in);
    REQUIRE(out.warp_p2.has_value());
    CHECK((*out.warp_p2)[0] == doctest::Approx(1.5f));
    CHECK((*out.warp_p2)[1] == doctest::Approx(149.35f));
    CHECK_FALSE(out.note.empty());

    // Horizontal teleport > 8 m downhill must NOT falsely trigger floor rescue.
    FloorRescue fr2;
    FloorRescue::In in2;
    in2.active = true;
    in2.scene = "HyruleField_Adult";
    in2.p1 = {-98.0f, 152.0f, 130.0f};
    in2.p2 = {197.0f, 163.2f, 310.0f};
    for (int i = 0; i < 6; ++i) CHECK_FALSE(fr2.Step(in2).warp_p2.has_value());
    in2.p2 = {-14.0f, 150.0f, 160.0f};  // 260 m horizontal warp downhill by 13.2 m
    CHECK_FALSE(fr2.Step(in2).warp_p2.has_value());
}

TEST_CASE("CoopLocalStreaming leaves a distant P2 lava fall for the native contact event") {
    FloorRescue rescue;
    FloorRescue::In in;
    in.active = true;
    in.scene = "DeathMountainCrater_Adult";
    in.p1 = {16.5f, 131.9f, 59.4f};
    in.p2 = {-12.f, 122.6f, 25.f};
    const auto at = [&](float y) {
        in.p2[1] = y;
        in.approaching_lava = CoopLocalVoidOut::NearLava(in.scene, y, 18.f);
        return rescue.Step(in).warp_p2;
    };
    for (int i = 0; i < 6; ++i) CHECK_FALSE(at(122.6f));
    CHECK_FALSE(at(110.f));
    CHECK_FALSE(at(106.58f));
    CHECK(CoopLocalVoidOut::LavaCost(CoopLocalVoidOut::Kind::fall, in.scene, 110.f, false) == 0);
    CHECK(CoopLocalVoidOut::LavaCost(CoopLocalVoidOut::Kind::fall, in.scene, 106.58f, false) == 4);
    CHECK(at(104.f)); // collision genuinely missing
}

TEST_CASE("CoopLocalStreaming keeps ordinary rooms occupied by either player and restores them on release") {
    constexpr std::uint64_t manager = 0x21000000, records = 0x22000000, heads = 0x23000000;
    FakeMem mem;
    mem.PutU64(manager + 0x4e0, records);
    mem.PutU32(manager + 0x4f8, 2);
    mem.PutU64(manager + 0x500, heads);
    mem.PutU32(manager + 0x528, 7);
    mem.PutU32(heads, 0x00010000);
    const ReadFn read = [&](auto a, auto p, auto n) { return mem.Read(a, p, n); };
    const WriteFn write = [&](auto a, auto p, auto n) { return mem.Write(a, p, n); };
    const auto at = [](int i) { return records + 0x70 * i; };
    const auto flags = [&](int i) { return mem.GetU32(at(i) + 0x6c); };
    // A rotated ten-metre box, with a second room on another bucket and
    // two overlapping records that the game itself controls.
    const auto box = [&](int i, float x, int next, unsigned bits, unsigned condition = 0) {
        const float matrix[20] = {0.08f, 0, 0.06f, 0, 0, 0.1f, 0, 0, -0.06f, 0, 0.08f, 0,
                                  -0.08f * x, 0, -0.06f * x, 0, x, 0, 0, 0};
        const float radius2 = 75;
        mem.Write(at(i), matrix, sizeof matrix);
        mem.PutU64(at(i) + 0x50, i + 10);
        mem.PutU64(at(i) + 0x58, 0);
        mem.Write(at(i) + 0x60, &radius2, 4);
        mem.PutU32(at(i) + 0x64, next & 0xffff);
        mem.PutU32(at(i) + 0x68, condition);
        mem.PutU32(at(i) + 0x6c, bits);
    };
    box(0, 0, 2, 1);
    box(1, 60, -1, 0);
    box(2, 0, 3, 4, 12);
    box(3, 0, -1, 8);
    OccupiedRooms rooms;
    Want pair{true, {0, 0, 10}, {0, 0, 6.5f}};
    auto step = [&] { rooms.Step(manager, &pair, read, write, nullptr); };
    step();
    CHECK_FALSE(rooms.Held());
    CHECK(mem.GetU32(manager + 0x528) == 7);
    pair.p2[2] = 6;
    step();
    CHECK(rooms.Held());
    CHECK(flags(0) == 9);
    CHECK(flags(1) == 0);
    CHECK(flags(2) == 4);
    CHECK(flags(3) == 8);
    step();
    CHECK(mem.GetU32(manager + 0x528) == 8);
    pair.p1 = {60, 0, 0};
    step();
    CHECK(flags(0) == 9);
    CHECK(flags(1) == 8);
    std::swap(pair.p1, pair.p2);
    step();
    CHECK(mem.GetU32(manager + 0x528) == 9);
    mem.PutU32(at(0) + 0x6c, 11);  // The game changed another bit during the hold.
    pair.p1 = {0, 0, 10};
    step();
    CHECK(flags(0) == 3);
    CHECK(flags(1) == 8);
    rooms.Step(manager, nullptr, read, write, nullptr);
    CHECK_FALSE(rooms.Held());
    CHECK(flags(1) == 0);
    CHECK(mem.GetU32(manager + 0x528) == 11);
    // Reused slots, cyclic chains and malformed matrices cannot cause stale restores.
    box(1, 60, 1, 1);
    step();
    CHECK(flags(1) == 9);
    mem.PutU64(at(1) + 0x50, 123);
    rooms.Step(manager, nullptr, read, write, nullptr);
    CHECK(flags(1) == 9);
    CHECK_FALSE(rooms.Held());
    box(1, 60, 1000, 0);
    mem.PutU32(at(1), addr::kNanSentinel);
    step();
    CHECK(flags(1) == 0);
    box(1, 60, -1, 0);
    mem.PutU32(manager + 0x4f8, 100000);
    step();
    CHECK(flags(1) == 0);
}
