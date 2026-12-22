// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

#include "coop_local_attention.h"
#include "coop_local_cam2.h"
#include "coop_local_fairy_aim.h"

namespace {

using namespace CoopLocalAttention;

// Sparse fake guest memory (strictly read-only test harness).
struct FakeMem {
    std::map<std::uint64_t, std::uint8_t> bytes;

    template <typename T>
    void Write(std::uint64_t addr, const T& val) {
        std::array<std::uint8_t, sizeof(T)> raw{};
        std::memcpy(raw.data(), &val, sizeof(T));
        for (std::size_t i = 0; i < sizeof(T); ++i) bytes[addr + i] = raw[i];
    }

    void WriteStr(std::uint64_t addr, const char* s) {
        for (std::size_t i = 0;; ++i) {
            bytes[addr + i] = static_cast<std::uint8_t>(s[i]);
            if (s[i] == '\0') break;
        }
    }

    bool Read(std::uint64_t addr, void* out, std::size_t n) const {
        auto* dst = static_cast<std::uint8_t*>(out);
        for (std::size_t i = 0; i < n; ++i) {
            const auto it = bytes.find(addr + i);
            dst[i] = it != bytes.end() ? it->second : 0;
        }
        return true;
    }
};

constexpr Mat3 kIdentity{1, 0, 0, 0, 1, 0, 0, 0, 1};

}  // namespace

TEST_CASE("local attention: exact P1 scoring formula (f_807a9200)") {
    const Vec3 recv{0.0f, 0.0f, 0.0f};
    // Facing +Z (m02 = 0, m22 = 1).
    const Vec3 front_near{0.0f, 0.0f, 4.0f};
    const Vec3 front_far{0.0f, 0.0f, 10.0f};
    const Vec3 side_near{4.0f, 0.0f, 0.0f};

    const float s_near = ScoreCandidate(recv, kIdentity, front_near, 0.0f, 10.0f, 0.0f, 0.0f, false);
    const float s_far = ScoreCandidate(recv, kIdentity, front_far, 0.0f, 10.0f, 0.0f, 0.0f, false);
    const float s_side = ScoreCandidate(recv, kIdentity, side_near, 0.0f, 10.0f, 0.0f, 0.0f, false);

    CHECK(s_near == doctest::Approx(10.0f * std::exp2(-0.4f)).epsilon(1e-4));
    CHECK(s_near > s_far);
    CHECK(s_near > s_side);
    // angle = 90 deg -> cos = 0 -> angleTerm = 0.55^0.1
    CHECK(s_side == doctest::Approx(10.0f * std::exp2(-0.4f) * std::pow(0.55f, 0.1f)).epsilon(1e-4));

    // Locked-on bonus priority boosts current target.
    const float s_bonus = ScoreCandidate(recv, kIdentity, front_far, 0.0f, 10.0f, 0.0f, 5.0f, true);
    CHECK(s_bonus == doctest::Approx(s_far + 5.0f).epsilon(1e-4));

    // Higher min/max priority enemy outranks lower priority sign at same distance.
    const float s_enemy = ScoreCandidate(recv, kIdentity, front_far, 10.0f, 20.0f, 0.0f, 0.0f, false);
    const float s_sign = ScoreCandidate(recv, kIdentity, front_near, 0.0f, 5.0f, 0.0f, 0.0f, false);
    CHECK(s_enemy > s_sign);
}

TEST_CASE("local attention: P2 split-screen frustum check and lock hysteresis") {
    // P2 camera at (0, 2, -4) looking toward +Z (0, 1, 0).
    CoopLocalFairySense::View p2_view;
    p2_view.eye = {0.0, 2.0, -4.0};
    p2_view.target = {0.0, 1.0, 0.0};
    p2_view.aspect = 960.0 / 1080.0;
    p2_view.fov_deg = 45.0;

    // On P2's screen (ahead at +Z).
    CHECK(PassFrustum(p2_view, Vec3{0.0f, 1.0f, 5.0f}, 0.5f, false));
    // Behind P2's camera (-Z) -> rejected when unlocked.
    CHECK_FALSE(PassFrustum(p2_view, Vec3{0.0f, 1.0f, -8.0f}, 0.5f, false));
    // Far to the side (off P2's narrow split-screen half) -> rejected when unlocked.
    CHECK_FALSE(PassFrustum(p2_view, Vec3{12.0f, 1.0f, 2.0f}, 0.2f, false));
    // Exact P1 rule (f_82c77390): once locked, leaving frustum does NOT fail frustum check.
    CHECK(PassFrustum(p2_view, Vec3{0.0f, 1.0f, -8.0f}, 0.5f, true));
    CHECK(PassFrustum(p2_view, Vec3{12.0f, 1.0f, 2.0f}, 0.2f, true));
}

TEST_CASE("local attention: Fan check matches exact f_809c2b30 invert_roles, check_mtx, AABB, and lock hysteresis") {
    FanSpec fan;
    fan.invert_roles = true;  // player-facing fan: send - recv in recv.rot
    fan.half_angle_deg = 60.0f;
    fan.radius = 8.0f;
    fan.top = 2.0f;
    fan.bottom = 2.0f;
    fan.lock_rad_bonus = 3.0f;
    fan.lock_top_bonus = 1.5f;
    fan.lock_bot_bonus = 1.5f;
    fan.skip_angle_locked = true;

    const Aabb no_aabb;
    const Vec3 recv{0.0f, 0.0f, 0.0f};

    // Player-facing (invert_roles == 1): inside radius & 60 deg fan.
    CHECK(PassFan(fan, recv, kIdentity, Vec3{1.0f, 0.5f, 6.0f}, kIdentity, no_aabb, false));
    // Outside 60 deg fan (to the side) -> rejected unlocked, accepted locked (skip_angle_locked).
    CHECK_FALSE(PassFan(fan, recv, kIdentity, Vec3{5.0f, 0.0f, 0.0f}, kIdentity, no_aabb, false));
    CHECK(PassFan(fan, recv, kIdentity, Vec3{5.0f, 0.0f, 0.0f}, kIdentity, no_aabb, true));
    // Outside 8m radius (10m) -> rejected unlocked, accepted locked (8 + 3 = 11m), rejected at 12m even locked.
    CHECK_FALSE(PassFan(fan, recv, kIdentity, Vec3{0.0f, 0.0f, 10.0f}, kIdentity, no_aabb, false));
    CHECK(PassFan(fan, recv, kIdentity, Vec3{0.0f, 0.0f, 10.0f}, kIdentity, no_aabb, true));
    CHECK_FALSE(PassFan(fan, recv, kIdentity, Vec3{0.0f, 0.0f, 12.0f}, kIdentity, no_aabb, true));
    // Too high (3.0m > 2.0m) -> rejected unlocked, accepted locked (2.0 + 1.5 = 3.5m).
    CHECK_FALSE(PassFan(fan, recv, kIdentity, Vec3{0.0f, 3.0f, 4.0f}, kIdentity, no_aabb, false));
    CHECK(PassFan(fan, recv, kIdentity, Vec3{0.0f, 3.0f, 4.0f}, kIdentity, no_aabb, true));

    // Sender-centric (invert_roles == 0, default in OoT for NPCs/signs/enemies):
    // Sign/NPC at (0, 0, 6) facing -Z (180 deg Y rot) toward player at (0, 0, 0).
    FanSpec npc_fan = fan;
    npc_fan.invert_roles = false;
    const Mat3 face_neg_z{-1, 0, 0, 0, 1, 0, 0, 0, -1};
    Mat34 sign_mtx;
    sign_mtx.rot = face_neg_z;
    sign_mtx.pos = {0.0f, 0.0f, 6.0f};
    // Player standing in front of sign (at z=0, sign at z=6 facing -Z) -> local = (0, 0, +6) -> PASSES!
    CHECK(PassFan(npc_fan, recv, kIdentity, Vec3{0.0f, 0.0f, 6.0f}, face_neg_z, no_aabb, false, sign_mtx));
    // Player behind sign (at z=12) -> local = (0, 0, -6) -> REJECTED!
    CHECK_FALSE(PassFan(npc_fan, Vec3{0.0f, 0.0f, 12.0f}, kIdentity, Vec3{0.0f, 0.0f, 6.0f}, face_neg_z, no_aabb, false,
                        sign_mtx));
}

TEST_CASE("local attention: empty/inverted actor AABB is safely ignored and kActorName matches CoopFairy") {
    static_assert(addr::kActorName == 0x260ull);
    FakeMem mem;
    constexpr std::uint64_t kActor = 0x18000000ull;
    // Empty sead::BoundBox3f: min > max.
    mem.Write(kActor + addr::kActorAabb, std::array<float, 6>{1e30f, 1e30f, 1e30f, -1e30f, -1e30f, -1e30f});
    const auto rd = [&](std::uint64_t a, void* out, std::size_t n) { return mem.Read(a, out, n); };
    const Aabb empty = ReadActorAabb(rd, kActor);
    CHECK_FALSE(empty.valid);
    CHECK(empty.RadiusXZ() == 0.0f);
    CHECK(empty.MaxY() == 0.0f);
    CHECK(empty.MinY() == 0.0f);
}

TEST_CASE("local attention: 4-state ZL FSM (hover, lock, switch window, break)") {
    Fsm fsm;
    Target t1{0x2000000, 0x3000000, 1, {0, 0, 5}, {0, 1, 5}, std::nullopt, 15.0f, "Enemy_Bokoblin"};
    Target t2{0x2000100, 0x3000100, 2, {2, 0, 6}, {2, 1, 6}, std::nullopt, 12.0f, "Enemy_Keese"};
    const std::vector<Target> both{t1, t2};

    // Idle: shows pre-lock hover on t1, not locked.
    auto s = fsm.Step(false, 1.0f / 30.0f, both, 0.20f, 0.35f, 100);
    CHECK(s.state == State::Idle);
    REQUIRE(s.hover.has_value());
    CHECK(s.hover->actor == t1.actor);
    CHECK_FALSE(s.locked.has_value());

    // ZL press: locks onto t1 (LockedHold), exposes t2 as next-switch target.
    s = fsm.Step(true, 1.0f / 30.0f, both, 0.20f, 0.35f, 133);
    CHECK(s.state == State::LockedHold);
    REQUIRE(s.locked.has_value());
    CHECK(s.locked->actor == t1.actor);
    REQUIRE(s.next.has_value());
    CHECK(s.next->actor == t2.actor);
    CHECK(fsm.LockedClient() == t1.client);

    // Hold ZL past hold_param -> LockedSustained.
    for (int i = 0; i < 8; ++i) s = fsm.Step(true, 1.0f / 30.0f, both, 0.20f, 0.35f, 166 + i * 33);
    CHECK(s.state == State::LockedSustained);
    CHECK(s.locked->actor == t1.actor);

    // Release ZL with 2 targets -> enters SwitchWindow (hover previews t2).
    s = fsm.Step(false, 1.0f / 30.0f, both, 0.20f, 0.35f, 500);
    CHECK(s.state == State::SwitchWindow);
    CHECK_FALSE(s.locked.has_value());
    REQUIRE(s.hover.has_value());
    CHECK(s.hover->actor == t2.actor);

    // Quick re-press ZL inside switch window -> rotates and locks onto t2!
    s = fsm.Step(true, 1.0f / 30.0f, both, 0.20f, 0.35f, 533);
    CHECK(s.state == State::LockedHold);
    REQUIRE(s.locked.has_value());
    CHECK(s.locked->actor == t2.actor);
    REQUIRE(s.next.has_value());
    CHECK(s.next->actor == t1.actor);

    // t2 dies/disappears while ZL stays held -> breaks immediately to Idle (does NOT auto-relock t1).
    s = fsm.Step(true, 1.0f / 30.0f, std::vector<Target>{t1}, 0.20f, 0.35f, 566);
    CHECK(s.state == State::Idle);
    CHECK_FALSE(s.locked.has_value());
    REQUIRE(s.hover.has_value());
    CHECK(s.hover->actor == t1.actor);

    // Still holding ZL after break stays Idle until ZL is released and pressed again.
    s = fsm.Step(true, 1.0f / 30.0f, std::vector<Target>{t1}, 0.20f, 0.35f, 600);
    CHECK(s.state == State::Idle);
    CHECK_FALSE(s.locked.has_value());
}

TEST_CASE("local attention: read-only Bucket 0 walk, P2 frustum filter, zero-lag camera & preview mark") {
    FakeMem mem;
    constexpr std::uint64_t kMain = 0x80020000ull;
    constexpr std::uint64_t kAttnSys = 0x10000000ull;
    constexpr std::uint64_t kP2Actor = 0x11000000ull;
    constexpr std::uint64_t kEnemyOn = 0x12000000ull;
    constexpr std::uint64_t kEnemyOff = 0x13000000ull;
    constexpr std::uint64_t kDisabled = 0x14000000ull;
    constexpr std::uint64_t kDead = 0x15000000ull;

    mem.Write(kMain + addr::kAttentionSystemPtr, kAttnSys);

    auto setup_actor = [&](std::uint64_t a, std::uint32_t id, std::uint32_t flags, Vec3 feet, Vec3 attn_pos,
                           std::optional<Vec3> cursor_pos, const char* name) {
        const std::uint64_t parts = a + 0x1000;
        const std::uint64_t att = a + 0x2000;
        const std::uint64_t name_addr = a + 0x3000;
        mem.Write(a + addr::kActorId, id);
        mem.Write(a + addr::kActorFlags, flags);
        mem.Write(a + addr::kActorName, name_addr);
        mem.WriteStr(name_addr, name);
        mem.Write(a + addr::kActorParts, parts);
        mem.Write(parts + addr::kPartsAttnPos, att);
        mem.Write(att + addr::kAttnPos, attn_pos);
        if (cursor_pos) {
            mem.Write(att + addr::kAttnCursorPoint, *cursor_pos);
        } else {
            mem.Write(att + addr::kAttnCursorPoint, kNanWord);
        }
        mem.Write(a + addr::kActorPos, feet);
        mem.Write(a + addr::kActorRot, kIdentity);
        mem.Write(a + addr::kActorScale, Vec3{1.0f, 1.0f, 1.0f});
        mem.Write(a + addr::kActorAabb, std::array<float, 6>{-0.4f, 0.0f, -0.4f, 0.4f, 1.5f, 0.4f});
    };

    setup_actor(kP2Actor, 1, 0, {0, 0, 0}, {0, 1.0f, 0}, std::nullopt, "Player");
    // On P2's screen (+Z), 6m away.
    setup_actor(kEnemyOn, 10, 0, {0, 0, 6}, {0, 1.2f, 6}, Vec3{0, 2.1f, 6}, "Enemy_Stalfos");
    // Behind P2 (-Z), 4m away (closer than kEnemyOn, but outside P2's frustum!).
    setup_actor(kEnemyOff, 11, 0, {0, 0, -4}, {0, 1.2f, -4}, Vec3{0, 2.0f, -4}, "Enemy_Keese");
    // On P2's screen but disabled (IsAttentionEnable == 0).
    setup_actor(kDisabled, 12, 0, {0, 0, 3}, {0, 1.2f, 3}, std::nullopt, "Enemy_Hidden");
    // On P2's screen but dead (flags & 0x50000).
    setup_actor(kDead, 13, 0x10000u, {0, 0, 3}, {0, 1.2f, 3}, std::nullopt, "Enemy_Dead");

    // Shared Frustum + Fan checks.
    constexpr std::uint64_t kChkFrustum = 0x20000000ull;
    constexpr std::uint64_t kChkFan = 0x20001000ull;
    constexpr std::uint64_t kChkArr = 0x20002000ull;
    mem.Write(kChkFrustum, kMain + addr::kVtFrustum);
    mem.Write(kChkFrustum + addr::kFrustumSphereRad, 0.5f);
    mem.Write(kChkFan, kMain + addr::kVtFan);
    mem.Write(kChkFan + addr::kFanHalfAngleDeg, 180.0f);
    mem.Write(kChkFan + addr::kFanRadius, 12.0f);
    mem.Write(kChkFan + addr::kFanTop, 4.0f);
    mem.Write(kChkFan + addr::kFanBottom, 4.0f);
    mem.Write(kChkFan + addr::kFanDefaultLockRad, 3.0f);
    mem.Write(kChkArr + 0, kChkFrustum);
    mem.Write(kChkArr + 8, kChkFan);

    // Link 4 clients into Bucket 0 OffsetList at kAttnSys + 0x848 (mOffset = 0x80).
    const std::array<std::uint64_t, 4> clients{0x30000000ull, 0x30001000ull, 0x30002000ull, 0x30003000ull};
    const std::array<std::uint64_t, 4> actors{kEnemyOn, kEnemyOff, kDisabled, kDead};
    const std::array<std::uint16_t, 4> cflags{1, 1, 0, 1};
    const std::uint64_t head = kAttnSys + addr::kBucket0Head;
    mem.Write(head + addr::kListNext, clients[0] + addr::kClientNodeOffset);
    for (std::size_t i = 0; i < clients.size(); ++i) {
        const std::uint64_t c = clients[i];
        mem.Write(c + addr::kClientActor, actors[i]);
        mem.Write(c + addr::kClientFlags, cflags[i]);
        mem.Write(c + addr::kClientType, addr::kTypeLockOn);
        mem.Write(c + addr::kClientMinPri, 1.0f);
        mem.Write(c + addr::kClientMaxPri, 10.0f);
        mem.Write(c + addr::kClientCheckCount, std::int32_t{2});
        mem.Write(c + addr::kClientChecks, kChkArr);
        const std::uint64_t next_node = (i + 1 < clients.size()) ? (clients[i + 1] + addr::kClientNodeOffset) : head;
        mem.Write(c + addr::kClientNodeOffset + addr::kListNext, next_node);
    }

    const auto read_fn = [&](std::uint64_t a, void* out, std::size_t n) { return mem.Read(a, out, n); };
    CoopLocalFairySense::View p2_view;
    p2_view.eye = {0.0, 2.0, -3.5};
    p2_view.target = {0.0, 1.0, 0.0};
    p2_view.aspect = 960.0 / 1080.0;
    p2_view.fov_deg = 45.0;

    Receiver recv;
    REQUIRE(ReadReceiver(read_fn, kP2Actor, p2_view, recv));
    std::vector<Target> sorted;
    REQUIRE(EvaluateBucket0(read_fn, kMain, recv, 0, sorted, 1000));
    REQUIRE(sorted.size() == 1);
    CHECK(sorted[0].actor == kEnemyOn);
    CHECK(sorted[0].name == "Enemy_Stalfos");
    REQUIRE(sorted[0].cursor_pos.has_value());
    CHECK((*sorted[0].cursor_pos)[1] == doctest::Approx(2.1f));

    // Verify preview mark sits strictly inside P2's right half (960..1920, 0..1080).
    const std::uint64_t now = CoopLocalFairyAim::NowMs();
    Fsm fsm;
    const Snapshot idle_snap = fsm.Step(false, 1.0f / 30.0f, sorted, 0.2f, 0.35f, now);
    REQUIRE(idle_snap.hover.has_value());
    const CoopLocalFairyAim::Look look{p2_view.eye, p2_view.target};
    const CoopLocalFairyAim::Box p2_box{960.0f, 0.0f, 960.0f, 1080.0f};
    const auto hover_mark = CoopLocalFairyAim::PlacePreviewMark(look, *idle_snap.hover, p2_box, 45.0f, now, false);
    REQUIRE(hover_mark.has_value());
    CHECK(hover_mark->x0 >= p2_box.x);
    CHECK(hover_mark->x1 <= p2_box.x + p2_box.w);
    CHECK(hover_mark->tint == CoopLocalFairyAim::kHoverMarkTint);

    // Clean up global board state after test.
    TheBoard().Clear();
    CoopLocalMarkPoint::TheBoard().Clear();
}
