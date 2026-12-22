// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op (split screen): parallel read-only duplicate of Player 1's native AttentionSystem
// (main+0x4e24b28) for Player 2+ (Saria). Credit: ChaoticSPARTAN1.
//
// Why this exists:
// - The game keeps ONE global AttentionSystem singleton (0x84e44b28 = main+0x4e24b28). Its calc()
//   (f_8022ffc0 -> f_807a9600) caches only Player 1's "Main" camera frustum (+0xc18..+0xe80) and
//   drives Cursor_LockOn (+0xbb8/+0xbf4), Cursor_NextLockOnTarget (+0xbc8), and Navi exclusively
//   from mPlayerActorLink (+0xb38 = Player 1).
// - Mutating AttentionSystem or calling f_807a9600/f_8022ffc0 for Player 2 would corrupt P1's
//   shared AttentionSenderClient flags (+0x10/+0x20), global cursor handles, and P1's camera check.
// - Instead, this header implements a strictly READ-ONLY parallel evaluator for Player 2+:
//   1. Walks the live LockOn AttentionSenderClient OffsetList at [AttentionSystem + 0x848]
//      (mOffset = 0x80), filtering to mAttentionType == 1, IsAttentionEnable (mFlags & 1), alive
//      owner actor ((actor+0x30 & 0x50000) == 0), and not self.
//   2. Evaluates each client's AttentionCheck array (client+0x58/+0x60) in C++ with zero writes:
//      - AttentionCheckFrustum (vtable 0x84b49eb0): exact 4-plane + near/far sphere test against
//        PLAYER 2's OWN split-screen camera frustum (skipped when already locked, matching f_82c77390).
//      - AttentionCheckFan (0x84b49cc0 / 0x84b4a5e8): exact port of f_82c74430 (receiver local frame,
//        actor AABB or override extent, fan radius/angle/top/bottom, lock-on hysteresis margins,
//        mSkipAngleWhenLockedOn).
//      - AttentionCheckSphere (0x84b49c58), Cylinder (0x84b49d30), Box (0x84b49d98).
//   3. Scores passing candidates with the game's exact f_807a9200 priority formula:
//        score = (minPri + lockedBonus) + (exp2(-0.1 * max(0, dist - distOff)) *
//                pow(0.45 * cos(angle) + 0.55, 0.1)) * (maxPri - minPri)
//      and sorts descending by score.
//   4. Runs P1's exact 4-state ZL lock-on FSM (f_80608d00: Idle -> LockedHold -> LockedSustained,
//      with TargetSwitchWindow on ZL release when >= 2 targets exist so quick ZL re-press cycles
//      targets), publishing:
//      - hover:  pre-lock preview arrow target (like P1's Idle Cursor_LockOn)
//      - locked: active locked target (drives P2's camera framing, fairy, and full-bright arrow)
//      - next:   next-switch target while locked (like P1's Cursor_NextLockOnTarget)
//
// Zero writes to guest memory. Player 1's AttentionSystem, Navi, and lock-on are never touched.
// Off-switch: LICHII_COOP_LOCAL_ATTENTION=0 (falls back to legacy name-prefix target scanning).
// Plain logic only (no emulator dependency): tests/lichii/local_attention_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_fairy_sense.h"
#include "coop_local_mark_point.h"

namespace CoopLocalAttention {

using Vec3 = std::array<float, 3>;
using Vec3d = std::array<double, 3>;
using Mat3 = std::array<float, 9>;  // row-major 3x3 (actor+0x328)

inline constexpr int kMostPlayers = 3;   // local extra seats 1..3 (P2..P4)
inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kDegToRad = kPi / 180.0f;
inline constexpr std::uint32_t kNanWord = 0x7fc00000u;

struct Switches {
    bool on = true;       // LICHII_COOP_LOCAL_ATTENTION=0: off (legacy scanner)
    bool hover = true;    // LICHII_COOP_LOCAL_ATTENTION_HOVER=0: hide pre-lock hover arrow
    bool next = true;     // LICHII_COOP_LOCAL_ATTENTION_NEXT=0: hide next-target switch arrow
    bool log = false;     // LICHII_COOP_LOCAL_ATTENTION_LOG=1: verbose target/FSM trace

    static Switches Parse(std::string_view on_v, std::string_view hover_v = {}, std::string_view next_v = {},
                          std::string_view log_v = {}) {
        Switches s;
        s.on = on_v != "0" && on_v != "off";
        s.hover = s.on && hover_v != "0" && hover_v != "off";
        s.next = s.on && next_v != "0" && next_v != "off";
        s.log = s.on && (log_v == "1" || log_v == "on");
        return s;
    }
};

inline const Switches& TheSwitches() {
    static const Switches s = [] {
        const auto env = [](const char* name) {
            const char* v = std::getenv(name);
            return std::string(v != nullptr ? v : "");
        };
        return Switches::Parse(env("LICHII_COOP_LOCAL_ATTENTION"), env("LICHII_COOP_LOCAL_ATTENTION_HOVER"),
                               env("LICHII_COOP_LOCAL_ATTENTION_NEXT"), env("LICHII_COOP_LOCAL_ATTENTION_LOG"));
    }();
    return s;
}

inline std::uint64_t NowMs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

// Verified OoT 1.1.1 offsets (main_base = 0x80020000, image.bin base = 0x80000000).
namespace addr {
inline constexpr std::uint64_t kMainBaseRef = 0x80020000ull;
inline constexpr std::uint64_t kMinPtr = 0x1000000ull;

// AttentionSystem singleton (0x84e44b28 = main + 0x4e24b28).
inline constexpr std::uint64_t kAttentionSystemPtr = 0x4e24b28ull;
inline constexpr std::uint64_t kBucket0Head = 0x848ull;       // sead::OffsetList for AttentionType 1 (LockOn) & 2 (LookAt)
inline constexpr std::uint64_t kListNext = 0x08ull;           // OffsetList head+8 = mNext; node+8 = mNext
inline constexpr std::uint64_t kClientNodeOffset = 0x80ull;   // client = node - 0x80

// AttentionSenderClient fields.
inline constexpr std::uint64_t kClientActor = 0x08ull;            // Actor*
inline constexpr std::uint64_t kClientFlags = 0x20ull;            // uint16: bit 0 = IsAttentionEnable
inline constexpr std::uint16_t kClientFlagEnable = 0x0001u;
inline constexpr std::uint64_t kClientType = 0x30ull;             // int32: 1 = LockOn
inline constexpr std::int32_t kTypeLockOn = 1;
inline constexpr std::uint64_t kClientMinPri = 0x44ull;           // float
inline constexpr std::uint64_t kClientMaxPri = 0x48ull;           // float
inline constexpr std::uint64_t kClientPriDistOff = 0x4cull;       // float
inline constexpr std::uint64_t kClientLockedBonus = 0x54ull;      // float
inline constexpr std::uint64_t kClientCheckCount = 0x58ull;       // int32
inline constexpr std::uint64_t kClientChecks = 0x60ull;           // AttentionCheck**
inline constexpr std::uint64_t kClientCheckMtxCount = 0x68ull;    // int32
inline constexpr std::uint64_t kClientCheckMatrices = 0x70ull;    // Matrix34f* (stride 0x30)
inline constexpr std::uint64_t kCheckMtxStride = 0x30ull;

// Actor fields.
inline constexpr std::uint64_t kActorId = 0x18ull;                // uint32
inline constexpr std::uint64_t kActorFlags = 0x30ull;             // uint32: alive when (flags & 0x50000) == 0
inline constexpr std::uint32_t kActorDeadMask = 0x50000u;
inline constexpr std::uint64_t kActorName = 0x260ull;             // const char* (matches CoopFairy::addr::kActorName)
inline constexpr std::uint64_t kActorParts = 0x270ull;            // component table
inline constexpr std::uint64_t kPartsAttnPos = 0x128ull;          // AttentionPos provider
inline constexpr std::uint64_t kPartsAttnRecv = 0x158ull;         // AttentionReceiverComponent
inline constexpr std::uint64_t kAttnCursorPoint = 0x2cull;        // Vec3f cursor display point (NaN if unset)
inline constexpr std::uint64_t kAttnPos = 0x5cull;                // Vec3f AttentionPos (NaN if unset)
inline constexpr std::uint64_t kActorPos = 0x31cull;              // Vec3f feet
inline constexpr std::uint64_t kActorRot = 0x328ull;              // Mat3 (9 floats row-major)
inline constexpr std::uint64_t kActorScale = 0x34cull;            // Vec3f scale
inline constexpr std::uint64_t kActorAabb = 0x3b8ull;             // 6 floats: minX, minY, minZ, maxX, maxY, maxZ

// AttentionReceiverComponent timer params (read-only).
inline constexpr std::uint64_t kRecvHoldParam = 0xbcull;          // float mLockOnHoldTimerParam
inline constexpr std::uint64_t kRecvSwitchParam = 0xc0ull;        // float mSwitchWindowTimerParam

// AttentionCheck vtables (offsets relative to main_base = 0x80020000).
inline constexpr std::uint64_t kVtFan = 0x84b49cc0ull - kMainBaseRef;
inline constexpr std::uint64_t kVtFanAir = 0x84b4a5e8ull - kMainBaseRef;
inline constexpr std::uint64_t kVtSphere = 0x84b49c58ull - kMainBaseRef;
inline constexpr std::uint64_t kVtCylinder = 0x84b49d30ull - kMainBaseRef;
inline constexpr std::uint64_t kVtBox = 0x84b49d98ull - kMainBaseRef;
inline constexpr std::uint64_t kVtFrustum = 0x84b49eb0ull - kMainBaseRef;
inline constexpr std::uint64_t kVtRayLos = 0x84b49e58ull - kMainBaseRef;
inline constexpr std::uint64_t kVtWallLos = 0x84b4a0c0ull - kMainBaseRef;

// Common AttentionCheckShape header offsets.
inline constexpr std::uint64_t kChkInvert = 0x10ull;              // uint8: 1 = sender->receiver
inline constexpr std::uint64_t kChkIgnoreAabb = 0x39ull;          // uint8
inline constexpr std::uint64_t kChkUseSenderFrame = 0x3aull;      // uint8

// Fan check (0x84b49cc0 / 0x84b4a5e8).
inline constexpr std::uint64_t kFanSkipAngleLocked = 0x60ull;     // uint8
inline constexpr std::uint64_t kFanHalfAngleDeg = 0x64ull;        // float
inline constexpr std::uint64_t kFanRadius = 0x68ull;              // float
inline constexpr std::uint64_t kFanTop = 0x6cull;                 // float
inline constexpr std::uint64_t kFanBottom = 0x70ull;              // float
inline constexpr std::uint64_t kFanUseOverride = 0x74ull;         // uint8
inline constexpr std::uint64_t kFanUseHeightSpan = 0x75ull;       // uint8
inline constexpr std::uint64_t kFanOverrideRad = 0x78ull;         // float
inline constexpr std::uint64_t kFanOverrideTop = 0x7cull;         // float
inline constexpr std::uint64_t kFanOverrideBot = 0x80ull;         // float
inline constexpr std::uint64_t kFanUseCustomLock = 0x84ull;       // uint8
inline constexpr std::uint64_t kFanCustomLockRad = 0x88ull;       // float
inline constexpr std::uint64_t kFanCustomLockTop = 0x8cull;       // float
inline constexpr std::uint64_t kFanCustomLockBot = 0x90ull;       // float
inline constexpr std::uint64_t kFanDefaultLockRad = 0xa0ull;      // float (0x94 + 0x0c for type==1)
inline constexpr std::uint64_t kFanDefaultLockTop = 0xa4ull;      // float (0x94 + 0x10)
inline constexpr std::uint64_t kFanDefaultLockBot = 0xa8ull;      // float (0x94 + 0x14)

// Sphere check (0x84b49c58).
inline constexpr std::uint64_t kSphRadius = 0x60ull;              // float
inline constexpr std::uint64_t kSphUseCustomLock = 0x6cull;       // uint8
inline constexpr std::uint64_t kSphCustomLockRad = 0x70ull;       // float
inline constexpr std::uint64_t kSphDefaultLockRad = 0x78ull;      // float

// Cylinder check (0x84b49d30).
inline constexpr std::uint64_t kCylRadius = 0x60ull;              // float (fallback if present; uses AABB + margin)
inline constexpr std::uint64_t kCylTopMargin = 0x70ull;           // float
inline constexpr std::uint64_t kCylBotMargin = 0x74ull;           // float
inline constexpr std::uint64_t kCylHasHeight = 0x78ull;           // uint8
inline constexpr std::uint64_t kCylTop = 0x80ull;                 // float
inline constexpr std::uint64_t kCylBot = 0x84ull;                 // float

// Box check (0x84b49d98).
inline constexpr std::uint64_t kBoxPad = 0x60ull;                 // 4 floats
inline constexpr std::uint64_t kBoxUseOverride = 0x78ull;         // uint8
inline constexpr std::uint64_t kBoxOverride = 0x7cull;            // 6 floats: minX..maxZ

// Frustum check (0x84b49eb0).
inline constexpr std::uint64_t kFrustumSphereRad = 0x60ull;       // float

inline constexpr std::size_t kMaxClients = 256;
inline constexpr int kMaxChecks = 16;
}  // namespace addr

// --- Pure geometry, scoring, and 4-state FSM (100% unit-testable) -------------------------------------------------

struct Aabb {
    std::array<float, 6> bounds{};   // minX, minY, minZ, maxX, maxY, maxZ
    Vec3 scale{1.0f, 1.0f, 1.0f};
    bool valid = false;

    float RadiusXZ() const {
        if (!valid) return 0.0f;
        const float rx = std::max(std::fabs(bounds[0]), std::fabs(bounds[3])) * std::fabs(scale[0]);
        const float rz = std::max(std::fabs(bounds[2]), std::fabs(bounds[5])) * std::fabs(scale[2]);
        return std::max(rx, rz);
    }
    float MaxY() const { return valid ? bounds[4] * std::fabs(scale[1]) : 0.0f; }
    float MinY() const { return valid ? bounds[1] * std::fabs(scale[1]) : 0.0f; }
};

struct Mat34 {
    Mat3 rot{1, 0, 0, 0, 1, 0, 0, 0, 1};
    Vec3 pos{};
};

struct Receiver {
    std::uint64_t actor = 0;
    Vec3 feet{};
    Vec3 attn_pos{};
    Mat3 rot{1, 0, 0, 0, 1, 0, 0, 0, 1};
    Aabb aabb;
    std::optional<CoopLocalFairySense::View> view;
    float hold_timer_param = 0.20f;
    float switch_timer_param = 0.35f;
};

struct FanSpec {
    bool skip_angle_locked = false;
    bool invert_roles = false;
    bool ignore_aabb = false;
    bool use_sender_frame = false;
    bool use_height_span = false;
    float half_angle_deg = 180.0f;
    float radius = 12.0f;
    float top = 3.0f;
    float bottom = 3.0f;
    bool use_override = false;
    float override_rad = 0.0f;
    float override_top = 0.0f;
    float override_bot = 0.0f;
    float lock_rad_bonus = 2.0f;
    float lock_top_bonus = 1.0f;
    float lock_bot_bonus = 1.0f;
};

struct SphereSpec {
    bool ignore_aabb = false;
    float radius = 12.0f;
    float lock_rad_bonus = 2.0f;
};

struct CylinderSpec {
    bool ignore_aabb = false;
    bool has_height = false;
    float radius = 12.0f;
    float top_margin = 2.0f;
    float bot_margin = 2.0f;
    float top = 2.0f;
    float bot = -2.0f;
};

struct BoxSpec {
    bool ignore_aabb = false;
    bool use_override = false;
    std::array<float, 4> pad{};
    std::array<float, 6> box{};
};

// Transform world vector `d` into local space of row-major orthogonal matrix `rot`.
inline Vec3 ToLocal(const Mat3& rot, const Vec3& d) {
    return Vec3{
        rot[0] * d[0] + rot[3] * d[1] + rot[6] * d[2],
        rot[1] * d[0] + rot[4] * d[1] + rot[7] * d[2],
        rot[2] * d[0] + rot[5] * d[1] + rot[8] * d[2],
    };
}

inline bool Finite3(const Vec3& v) { return std::isfinite(v[0] + v[1] + v[2]); }

// Exact port of AttentionCheckFrustum (f_82c77390), evaluated against PLAYER 2's OWN split-screen View.
inline bool PassFrustum(const std::optional<CoopLocalFairySense::View>& view, const Vec3& pos, float sphere_radius,
                        bool is_locked) {
    if (is_locked) return true;   // f_82c77390 (0x82c773c8): already locked targets bypass frustum check
    if (!view || !Finite3(pos)) return true;
    const double bx = view->eye[0] - view->target[0];
    const double by = view->eye[1] - view->target[1];
    const double bz = view->eye[2] - view->target[2];
    const double flat = std::hypot(bx, bz);
    if (!(flat + std::fabs(by) > 1e-6) || !(view->aspect > 0.0) || !(view->fov_deg > 0.0)) return true;
    const double yaw = std::atan2(bx, bz);
    const double pitch = std::atan2(by, flat);
    const double sy = std::sin(yaw), cy = std::cos(yaw);
    const double sp = std::sin(pitch), cp = std::cos(pitch);
    const Vec3d right{cy, 0.0, -sy};
    const Vec3d up{-sp * sy, cp, -sp * cy};
    const Vec3d fwd{-cp * sy, -sp, -cp * cy};
    const Vec3d p{static_cast<double>(pos[0]) - view->eye[0], static_cast<double>(pos[1]) - view->eye[1],
                  static_cast<double>(pos[2]) - view->eye[2]};
    const auto dot = [](const Vec3d& a, const Vec3d& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const double cx = dot(right, p);
    const double cy_v = dot(up, p);
    const double cz = dot(fwd, p);
    const double r = std::clamp(std::isfinite(sphere_radius) ? static_cast<double>(sphere_radius) : 0.0, 0.0, 10.0);
    if (cz + r < 0.3 || cz - r > 300.0) return false;
    const double half_v = view->fov_deg * 0.5 * 3.14159265358979323846 / 180.0;
    const double tan_v = std::tan(half_v);
    const double sec_v = 1.0 / std::max(0.05, std::cos(half_v));
    const double tan_h = tan_v * view->aspect;
    const double sec_h = std::sqrt(1.0 + tan_h * tan_h);
    if (std::fabs(cy_v) > cz * tan_v + r * sec_v) return false;
    if (std::fabs(cx) > cz * tan_h + r * sec_h) return false;
    return true;
}

// Exact port of AttentionCheckShape::check (f_809c2b30) / f_807a9600 (0x807a9f74..0x807aaba0) localPos transform:
// - invert_roles == 0 (default): sender-centric frame using client->mCheckMatrices[i] (fallback send_rot + send_pos),
//   testing receiver's AttentionPos relative to sender's check matrix: local = ToLocal(mtx.rot, recv.attn_pos - mtx.pos).
// - invert_roles == 1 (player-facing): receiver-centric frame using recv.rot & recv.feet (actor+0x31c),
//   testing sender's AttentionPos (or check_mtx.pos if use_sender_frame) relative to receiver's feet:
//   local = ToLocal(recv.rot, target - recv.feet).
inline Vec3 ComputeShapeLocal(bool invert_roles, bool use_sender_frame, const std::optional<Mat34>& check_mtx,
                              const Receiver& recv, const Vec3& send_pos, const Mat3& send_rot) {
    if (!invert_roles) {
        const Mat3& basis = check_mtx ? check_mtx->rot : send_rot;
        const Vec3& origin = check_mtx ? check_mtx->pos : send_pos;
        const Vec3 d{recv.attn_pos[0] - origin[0], recv.attn_pos[1] - origin[1], recv.attn_pos[2] - origin[2]};
        return ToLocal(basis, d);
    }
    const Vec3& target = (use_sender_frame && check_mtx) ? check_mtx->pos : send_pos;
    const Vec3 d{target[0] - recv.feet[0], target[1] - recv.feet[1], target[2] - recv.feet[2]};
    return ToLocal(recv.rot, d);
}

// Exact port of AttentionCheckFan::checkShape (f_82c74430) operating on localPos from AttentionCheckShape::check.
inline bool PassFanLocal(const FanSpec& spec, const Vec3& local, const Aabb& owner_aabb, bool is_locked) {
    if (!Finite3(local)) return false;
    if (!std::isfinite(spec.radius) || !std::isfinite(spec.top) || !std::isfinite(spec.bottom) ||
        !std::isfinite(spec.half_angle_deg)) {
        return true;
    }

    float ext_rad = 0.0f, ext_top = 0.0f, ext_bot = 0.0f;
    if (spec.use_override) {
        ext_rad = std::max(0.0f, spec.override_rad);
        ext_top = spec.override_top;
        ext_bot = spec.override_bot;
    } else if (!spec.ignore_aabb && owner_aabb.valid) {
        ext_rad = owner_aabb.RadiusXZ();
        if (spec.use_height_span) {
            const float half_span = 0.5f * (owner_aabb.MaxY() - owner_aabb.MinY());
            ext_top = half_span;
            ext_bot = -half_span;
        } else {
            ext_top = owner_aabb.MaxY();
            ext_bot = owner_aabb.MinY();
        }
    }

    const float top_bonus = is_locked ? std::max(0.0f, spec.lock_top_bonus) : 0.0f;
    const float bot_bonus = is_locked ? std::max(0.0f, spec.lock_bot_bonus) : 0.0f;
    const float rad_bonus = is_locked ? std::max(0.0f, spec.lock_rad_bonus) : 0.0f;

    // Height bounds.
    const float hi = ext_top + spec.top + top_bonus;
    const float lo = ext_bot - spec.bottom - bot_bonus;
    if (local[1] > hi || local[1] < lo) return false;

    // Horizontal radius bound.
    const float max_r = std::max(0.0f, ext_rad + spec.radius + rad_bonus);
    const float xz2 = local[0] * local[0] + local[2] * local[2];
    if (xz2 > max_r * max_r) return false;

    // Horizontal fan angle.
    if (is_locked && spec.skip_angle_locked) return true;
    const float half_deg = std::clamp(spec.half_angle_deg, 0.0f, 180.0f);
    if (half_deg >= 179.9f) return true;
    const float half_rad = half_deg * kDegToRad;
    const float z_off = is_locked ? rad_bonus : 0.0f;
    const float ang = std::atan2(local[0], local[2] + z_off);
    if (std::fabs(ang) > half_rad) return false;
    if (half_rad < kPi * 0.5f && z_off > 1e-5f) {
        if (std::fabs(std::atan2(local[0], local[2])) > kPi * 0.5f) return false;
    }
    return true;
}

// Convenience wrapper matching AttentionCheckShape::check + AttentionCheckFan::checkShape.
inline bool PassFan(const FanSpec& spec, const Vec3& recv_pos, const Mat3& recv_rot, const Vec3& send_pos,
                    const Mat3& send_rot, const Aabb& owner_aabb, bool is_locked,
                    const std::optional<Mat34>& check_mtx = std::nullopt) {
    if (!Finite3(recv_pos) || !Finite3(send_pos)) return false;
    Receiver r;
    r.feet = recv_pos;
    r.attn_pos = recv_pos;
    r.rot = recv_rot;
    const Vec3 local = ComputeShapeLocal(spec.invert_roles, spec.use_sender_frame, check_mtx, r, send_pos, send_rot);
    return PassFanLocal(spec, local, owner_aabb, is_locked);
}

// Exact port of AttentionCheckSphere::checkShape (f_82c73e20) on localPos.
inline bool PassSphereLocal(const SphereSpec& spec, const Vec3& local, const Aabb& owner_aabb, bool is_locked) {
    if (!Finite3(local)) return false;
    const float ext = (!spec.ignore_aabb && owner_aabb.valid) ? owner_aabb.RadiusXZ() : 0.0f;
    const float bonus = is_locked ? std::max(0.0f, spec.lock_rad_bonus) : 0.0f;
    const float max_r = std::max(0.0f, spec.radius + ext + bonus);
    return local[0] * local[0] + local[1] * local[1] + local[2] * local[2] <= max_r * max_r;
}

inline bool PassSphere(const SphereSpec& spec, const Vec3& recv_pos, const Vec3& send_pos, const Aabb& send_aabb,
                       bool is_locked) {
    if (!Finite3(recv_pos) || !Finite3(send_pos)) return false;
    const Vec3 local{recv_pos[0] - send_pos[0], recv_pos[1] - send_pos[1], recv_pos[2] - send_pos[2]};
    return PassSphereLocal(spec, local, send_aabb, is_locked);
}

// Exact port of AttentionCheckCylinder::checkShape (f_809c37a0) on localPos.
inline bool PassCylinderLocal(const CylinderSpec& spec, const Vec3& local, const Aabb& owner_aabb, bool is_locked) {
    if (!Finite3(local)) return false;
    const float bonus_y = is_locked ? 1.0f : 0.0f;
    if (spec.has_height) {
        const float sy = owner_aabb.valid ? std::fabs(owner_aabb.scale[1]) : 1.0f;
        const float hi = spec.top * sy + spec.top_margin + bonus_y;
        const float lo = spec.bot * sy - spec.bot_margin - bonus_y;
        if (local[1] > hi || local[1] < lo) return false;
    }
    const float ext = (!spec.ignore_aabb && owner_aabb.valid) ? owner_aabb.RadiusXZ() : 0.0f;
    const float max_r = std::max(0.0f, spec.radius + ext + (is_locked ? 2.0f : 0.0f));
    return local[0] * local[0] + local[2] * local[2] <= max_r * max_r;
}

// Exact port of AttentionCheckBox::checkShape (f_82c765d0) on localPos.
inline bool PassBoxLocal(const BoxSpec& spec, const Vec3& local, const Aabb& owner_aabb, bool is_locked) {
    if (!Finite3(local)) return false;
    std::array<float, 6> b{};
    if (spec.use_override) {
        b = spec.box;
    } else if (!spec.ignore_aabb && owner_aabb.valid) {
        b = {owner_aabb.bounds[0] * owner_aabb.scale[0], owner_aabb.bounds[1] * owner_aabb.scale[1],
             owner_aabb.bounds[2] * owner_aabb.scale[2], owner_aabb.bounds[3] * owner_aabb.scale[0],
             owner_aabb.bounds[4] * owner_aabb.scale[1], owner_aabb.bounds[5] * owner_aabb.scale[2]};
    } else {
        return true;
    }
    const float lock_pad = is_locked ? 1.5f : 0.0f;
    const float px = std::max(0.0f, spec.pad[0]) + lock_pad;
    const float py_lo = std::max(0.0f, spec.pad[1]) + lock_pad;
    const float py_hi = std::max(0.0f, spec.pad[2]) + lock_pad;
    const float pz = std::max(0.0f, spec.pad[3]) + lock_pad;
    return local[0] >= b[0] - px && local[0] <= b[3] + px && local[1] >= b[1] - py_lo && local[1] <= b[4] + py_hi &&
           local[2] >= b[2] - pz && local[2] <= b[5] + pz;
}

// Exact port of AttentionSystem::calcCandidateScore (f_807a9200).
inline float ScoreCandidate(const Vec3& recv_pos, const Mat3& recv_rot, const Vec3& send_pos, float min_pri,
                            float max_pri, float pri_dist_offset, float locked_bonus, bool is_locked) {
    const float dx = send_pos[0] - recv_pos[0];
    const float dy = send_pos[1] - recv_pos[1];
    const float dz = send_pos[2] - recv_pos[2];
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    const float eff_dist = std::max(0.0f, dist - pri_dist_offset);
    const float dist_term = std::exp2(-0.1f * eff_dist);

    // Body forward XZ from receiver's 3x3 matrix: m02 = rot[2], m22 = rot[8].
    const float fx = recv_rot[2];
    const float fz = recv_rot[8];
    const float dot_xz = fx * dx + fz * dz;
    const float cross_y = fx * dz - fz * dx;
    const float angle = (dot_xz == 0.0f && cross_y == 0.0f) ? 0.0f : std::atan2(std::fabs(cross_y), dot_xz);
    const float angle_term = std::pow(std::max(0.0001f, 0.45f * std::cos(angle) + 0.55f), 0.1f);

    const float bonus = is_locked ? locked_bonus : 0.0f;
    return (min_pri + bonus) + (dist_term * angle_term) * (max_pri - min_pri);
}

struct Target {
    std::uint64_t client = 0;   // AttentionSenderClient*
    std::uint64_t actor = 0;    // mOwnerActor
    std::uint32_t actor_id = 0;
    Vec3 feet{};                // actor+0x31c
    Vec3 attn_pos{};            // att+0x5c (or feet)
    std::optional<Vec3> cursor_pos;  // att+0x2c (exact game lock-on cursor point, if set)
    float score = 0.0f;
    std::string name;
};

enum class State : std::uint8_t {
    Idle = 0,
    SwitchWindow = 1,
    LockedHold = 2,
    LockedSustained = 3,
};

struct Snapshot {
    State state = State::Idle;
    std::optional<Target> locked;   // active lock-on target (State 2 or 3)
    std::optional<Target> hover;    // pre-lock preview target (State 0 or 1, like P1 Idle Cursor_LockOn)
    std::optional<Target> next;     // next-switch target (State 2 or 3 with >= 2 targets, like Cursor_NextLockOnTarget)
    bool active = false;            // true when parallel AttentionSystem read succeeded this frame
    std::uint64_t ms = 0;
};

// Exact port of AttentionReceiverComponent::calcLockOn (f_80608d00) 4-state ZL lock-on FSM.
class Fsm {
public:
    std::uint64_t LockedClient() const {
        return (state_ == State::LockedHold || state_ == State::LockedSustained) && !list_.empty() ? list_[0].client : 0;
    }
    State CurrentState() const { return state_; }

    void Reset() {
        state_ = State::Idle;
        list_.clear();
        timer_ = 0.0f;
        zl_was_ = false;
    }

    // `sorted`: current frame's passing LockOn candidates sorted descending by score (evaluated with
    // `isLocked = (client == LockedClient())`).
    Snapshot Step(bool zl, float dt, const std::vector<Target>& sorted, float hold_param = 0.20f,
                  float switch_param = 0.35f, std::uint64_t now_ms = 0) {
        const float clamped_dt = std::clamp(std::isfinite(dt) ? dt : 0.0f, 0.0f, 0.1f);
        const bool pressed = zl && !zl_was_;
        const bool released = !zl && zl_was_;
        zl_was_ = zl;

        const auto find_in_sorted = [&](std::uint64_t client) -> const Target* {
            for (const Target& t : sorted) {
                if (t.client == client) return &t;
            }
            return nullptr;
        };

        // Rebuild tail of lock_list from current passing sorted candidates while keeping list_[0] at front.
        const auto refresh_tail = [&]() {
            if (list_.empty()) return;
            std::vector<Target> next_list;
            next_list.reserve(sorted.size());
            next_list.push_back(list_[0]);
            for (const Target& t : sorted) {
                if (t.client != list_[0].client) next_list.push_back(t);
            }
            list_ = std::move(next_list);
        };

        switch (state_) {
        case State::Idle: {
            list_.clear();
            if (pressed && !sorted.empty()) {
                list_ = sorted;
                state_ = State::LockedHold;
                timer_ = std::max(0.05f, hold_param);
            }
            break;
        }
        case State::SwitchWindow: {
            // Keep only still-valid entries in list_ (with updated positions).
            std::vector<Target> pruned;
            pruned.reserve(list_.size());
            for (const Target& old : list_) {
                if (const Target* fresh = find_in_sorted(old.client)) pruned.push_back(*fresh);
            }
            list_ = std::move(pruned);
            timer_ -= clamped_dt;
            if (pressed) {
                if (list_.size() >= 2) {
                    std::rotate(list_.begin(), list_.begin() + 1, list_.end());
                    state_ = State::LockedHold;
                    timer_ = std::max(0.05f, hold_param);
                } else if (!sorted.empty()) {
                    list_ = sorted;
                    state_ = State::LockedHold;
                    timer_ = std::max(0.05f, hold_param);
                } else {
                    state_ = State::Idle;
                    list_.clear();
                }
            } else if (timer_ <= 0.0f || list_.size() < 2) {
                state_ = State::Idle;
                list_.clear();
            }
            break;
        }
        case State::LockedHold:
        case State::LockedSustained: {
            const Target* kept = !list_.empty() ? find_in_sorted(list_[0].client) : nullptr;
            if (kept == nullptr) {
                // Target died, disabled, or left lock-on-relaxed bounds: break lock immediately.
                state_ = State::Idle;
                list_.clear();
                break;
            }
            list_[0] = *kept;
            refresh_tail();
            if (!zl || released) {
                if (list_.size() >= 2) {
                    state_ = State::SwitchWindow;
                    timer_ = std::max(0.05f, switch_param);
                } else {
                    state_ = State::Idle;
                    list_.clear();
                }
            } else if (state_ == State::LockedHold) {
                timer_ -= clamped_dt;
                if (timer_ <= 0.0f) state_ = State::LockedSustained;
            }
            break;
        }
        }

        Snapshot out;
        out.state = state_;
        out.active = true;
        out.ms = now_ms == 0 ? 1 : now_ms;
        if (state_ == State::LockedHold || state_ == State::LockedSustained) {
            if (!list_.empty()) out.locked = list_[0];
            if (list_.size() >= 2) out.next = list_[1];
        } else if (state_ == State::SwitchWindow) {
            if (list_.size() >= 2) out.hover = list_[1];
            else if (!sorted.empty()) out.hover = sorted[0];
        } else {
            if (!sorted.empty()) out.hover = sorted[0];
        }
        return out;
    }

private:
    State state_ = State::Idle;
    std::vector<Target> list_;
    float timer_ = 0.0f;
    bool zl_was_ = false;
};

// --- Thread-safe Board (calc thread -> camera, present/fairy thread, draw thread) ---------------------------------

class Board {
public:
    static constexpr std::uint64_t kFreshMs = 500;

    void Publish(int player, const Snapshot& snap) {
        if (!Ok(player)) return;
        std::lock_guard lock(mutex_);
        ones_[I(player)] = snap;
    }
    void ClearPlayer(int player) {
        if (!Ok(player)) return;
        std::lock_guard lock(mutex_);
        ones_[I(player)] = Snapshot{};
    }
    void Clear() {
        std::lock_guard lock(mutex_);
        for (Snapshot& s : ones_) s = Snapshot{};
    }
    std::optional<Snapshot> Get(int player, std::uint64_t now_ms) const {
        if (!Ok(player)) return std::nullopt;
        std::lock_guard lock(mutex_);
        const Snapshot& s = ones_[I(player)];
        if (!s.active || s.ms == 0 || now_ms - std::min(now_ms, s.ms) > kFreshMs) return std::nullopt;
        return s;
    }
    std::optional<Target> Locked(int player, std::uint64_t now_ms) const {
        const auto s = Get(player, now_ms);
        return s ? s->locked : std::nullopt;
    }

private:
    static constexpr bool Ok(int player) { return player >= 1 && player <= kMostPlayers; }
    static constexpr std::size_t I(int player) { return static_cast<std::size_t>(player - 1); }
    mutable std::mutex mutex_;
    std::array<Snapshot, kMostPlayers> ones_{};
};

inline Board& TheBoard() {
    static Board board;
    return board;
}

// --- Read-only guest reader (calc thread) -------------------------------------------------------------------------

template <typename R, typename T>
inline bool ReadPod(R&& read, std::uint64_t at, T& out) {
    return at >= addr::kMinPtr && read(at, &out, sizeof(T));
}

template <typename R>
inline std::optional<Vec3> ReadVec3NonNan(R&& read, std::uint64_t at) {
    std::array<std::uint32_t, 3> raw{};
    if (!ReadPod(read, at, raw) || raw[0] == kNanWord) return std::nullopt;
    Vec3 v{};
    std::memcpy(v.data(), raw.data(), sizeof(v));
    if (!Finite3(v)) return std::nullopt;
    return v;
}

template <typename R>
inline std::string ReadActorName(R&& read, std::uint64_t actor) {
    std::uint64_t text = 0;
    std::array<char, 48> buf{};
    if (!ReadPod(read, actor + addr::kActorName, text) || text < addr::kMinPtr) return {};
    for (const std::size_t n : {buf.size() - 1, std::size_t{16}}) {
        if (read(text, buf.data(), n)) {
            buf[n] = '\0';
            return std::string(buf.data());
        }
    }
    return {};
}

template <typename R>
inline Aabb ReadActorAabb(R&& read, std::uint64_t actor) {
    Aabb a;
    if (!ReadPod(read, actor + addr::kActorAabb, a.bounds)) return a;
    for (float v : a.bounds) {
        if (!std::isfinite(v)) return Aabb{};
    }
    // Exact check from f_82c745dc..0x82c74608 / f_82c76630..0x82c7665c: empty/inverted sead::BoundBox3f (min > max)
    // is ignored (uses 0 extent instead of rejecting valid targets with -FLT_MAX).
    if (a.bounds[0] > a.bounds[3] || a.bounds[1] > a.bounds[4] || a.bounds[2] > a.bounds[5]) return Aabb{};
    Vec3 sc{1.0f, 1.0f, 1.0f};
    if (ReadPod(read, actor + addr::kActorScale, sc) && Finite3(sc)) a.scale = sc;
    a.valid = true;
    return a;
}

template <typename R>
inline std::optional<Mat34> ReadCheckMatrix(R&& read, std::uint64_t mtx_base, int mtx_count, int idx) {
    if (mtx_base < addr::kMinPtr || mtx_count <= 0) return std::nullopt;
    const int use_idx = (idx >= 0 && idx < mtx_count) ? idx : 0;
    std::array<float, 12> raw{};
    if (!ReadPod(read, mtx_base + static_cast<std::uint64_t>(use_idx) * addr::kCheckMtxStride, raw)) return std::nullopt;
    for (float v : raw) {
        if (!std::isfinite(v)) return std::nullopt;
    }
    Mat34 m;
    m.rot = {raw[0], raw[1], raw[2], raw[4], raw[5], raw[6], raw[8], raw[9], raw[10]};
    m.pos = {raw[3], raw[7], raw[11]};
    return m;
}

template <typename R>
inline bool ReadActorAttnPositions(R&& read, std::uint64_t actor, Vec3& feet, Vec3& attn_pos,
                                   std::optional<Vec3>& cursor_pos) {
    if (!ReadPod(read, actor + addr::kActorPos, feet) || !Finite3(feet)) return false;
    attn_pos = feet;
    cursor_pos.reset();
    std::uint64_t parts = 0, att = 0;
    if (ReadPod(read, actor + addr::kActorParts, parts) && parts >= addr::kMinPtr &&
        ReadPod(read, parts + addr::kPartsAttnPos, att) && att >= addr::kMinPtr) {
        if (const auto ap = ReadVec3NonNan(read, att + addr::kAttnPos)) attn_pos = *ap;
        if (const auto cp = ReadVec3NonNan(read, att + addr::kAttnCursorPoint)) {
            if (CoopLocalMarkPoint::Sane(*cp, feet)) cursor_pos = *cp;
        }
    }
    return true;
}

template <typename R>
inline bool EvaluateChecks(R&& read, std::uint64_t main_base, std::uint64_t client, const Receiver& recv,
                           const Vec3& send_pos, const Mat3& send_rot, const Aabb& send_aabb, bool is_locked) {
    std::int32_t count = 0;
    std::uint64_t checks_ptr = 0;
    if (!ReadPod(read, client + addr::kClientCheckCount, count) || count < 0) return false;
    if (count > addr::kMaxChecks) count = addr::kMaxChecks;
    if (count == 0) {
        // Fallback safety distance cap if a client has 0 checks.
        const float dx = send_pos[0] - recv.attn_pos[0];
        const float dy = send_pos[1] - recv.attn_pos[1];
        const float dz = send_pos[2] - recv.attn_pos[2];
        const float cap = is_locked ? 24.0f : 18.0f;
        return dx * dx + dy * dy + dz * dz <= cap * cap;
    }
    if (!ReadPod(read, client + addr::kClientChecks, checks_ptr) || checks_ptr < addr::kMinPtr) return false;

    std::int32_t mtx_count = 0;
    std::uint64_t mtx_ptr = 0;
    ReadPod(read, client + addr::kClientCheckMtxCount, mtx_count);
    ReadPod(read, client + addr::kClientCheckMatrices, mtx_ptr);
    if (mtx_count < 0 || mtx_count > addr::kMaxChecks) mtx_count = 0;

    bool saw_shape = false;
    for (int i = 0; i < count; ++i) {
        std::uint64_t chk = 0, vt = 0;
        if (!ReadPod(read, checks_ptr + static_cast<std::uint64_t>(i) * 8ull, chk) || chk < addr::kMinPtr) continue;
        if (!ReadPod(read, chk, vt) || vt < main_base) continue;
        const std::uint64_t vt_off = vt - main_base;

        if (vt_off == addr::kVtFrustum) {
            float rad = 0.0f;
            ReadPod(read, chk + addr::kFrustumSphereRad, rad);
            if (!PassFrustum(recv.view, send_pos, rad, is_locked)) return false;
            continue;
        }
        if (vt_off == addr::kVtFan || vt_off == addr::kVtFanAir) {
            saw_shape = true;
            FanSpec s;
            std::uint8_t b_inv = 0, b_ign = 0, b_sf = 0, b_skip = 0, b_ovr = 0, b_span = 0, b_cust = 0;
            ReadPod(read, chk + addr::kChkInvert, b_inv);
            ReadPod(read, chk + addr::kChkIgnoreAabb, b_ign);
            ReadPod(read, chk + addr::kChkUseSenderFrame, b_sf);
            ReadPod(read, chk + addr::kFanSkipAngleLocked, b_skip);
            ReadPod(read, chk + addr::kFanHalfAngleDeg, s.half_angle_deg);
            ReadPod(read, chk + addr::kFanRadius, s.radius);
            ReadPod(read, chk + addr::kFanTop, s.top);
            ReadPod(read, chk + addr::kFanBottom, s.bottom);
            ReadPod(read, chk + addr::kFanUseOverride, b_ovr);
            ReadPod(read, chk + addr::kFanUseHeightSpan, b_span);
            ReadPod(read, chk + addr::kFanUseCustomLock, b_cust);
            s.invert_roles = b_inv != 0;
            s.ignore_aabb = b_ign != 0;
            s.use_sender_frame = b_sf != 0;
            s.skip_angle_locked = b_skip != 0;
            s.use_override = b_ovr != 0;
            s.use_height_span = b_span != 0;
            if (s.use_override) {
                ReadPod(read, chk + addr::kFanOverrideRad, s.override_rad);
                ReadPod(read, chk + addr::kFanOverrideTop, s.override_top);
                ReadPod(read, chk + addr::kFanOverrideBot, s.override_bot);
            }
            if (b_cust != 0) {
                ReadPod(read, chk + addr::kFanCustomLockRad, s.lock_rad_bonus);
                ReadPod(read, chk + addr::kFanCustomLockTop, s.lock_top_bonus);
                ReadPod(read, chk + addr::kFanCustomLockBot, s.lock_bot_bonus);
            } else {
                ReadPod(read, chk + addr::kFanDefaultLockRad, s.lock_rad_bonus);
                ReadPod(read, chk + addr::kFanDefaultLockTop, s.lock_top_bonus);
                ReadPod(read, chk + addr::kFanDefaultLockBot, s.lock_bot_bonus);
            }
            const auto check_mtx = ReadCheckMatrix(read, mtx_ptr, mtx_count, i);
            const Vec3 local = ComputeShapeLocal(s.invert_roles, s.use_sender_frame, check_mtx, recv, send_pos, send_rot);
            const Aabb& owner_aabb = s.invert_roles ? recv.aabb : send_aabb;
            if (!PassFanLocal(s, local, owner_aabb, is_locked)) return false;
            continue;
        }
        if (vt_off == addr::kVtSphere) {
            saw_shape = true;
            SphereSpec s;
            std::uint8_t b_inv = 0, b_ign = 0, b_sf = 0, b_cust = 0;
            ReadPod(read, chk + addr::kChkInvert, b_inv);
            ReadPod(read, chk + addr::kChkIgnoreAabb, b_ign);
            ReadPod(read, chk + addr::kChkUseSenderFrame, b_sf);
            ReadPod(read, chk + addr::kSphRadius, s.radius);
            ReadPod(read, chk + addr::kSphUseCustomLock, b_cust);
            s.ignore_aabb = b_ign != 0;
            ReadPod(read, chk + (b_cust != 0 ? addr::kSphCustomLockRad : addr::kSphDefaultLockRad), s.lock_rad_bonus);
            const auto check_mtx = ReadCheckMatrix(read, mtx_ptr, mtx_count, i);
            const Vec3 local = ComputeShapeLocal(b_inv != 0, b_sf != 0, check_mtx, recv, send_pos, send_rot);
            const Aabb& owner_aabb = b_inv != 0 ? recv.aabb : send_aabb;
            if (!PassSphereLocal(s, local, owner_aabb, is_locked)) return false;
            continue;
        }
        if (vt_off == addr::kVtCylinder) {
            saw_shape = true;
            CylinderSpec s;
            std::uint8_t b_inv = 0, b_ign = 0, b_sf = 0, b_h = 0;
            ReadPod(read, chk + addr::kChkInvert, b_inv);
            ReadPod(read, chk + addr::kChkIgnoreAabb, b_ign);
            ReadPod(read, chk + addr::kChkUseSenderFrame, b_sf);
            ReadPod(read, chk + addr::kCylRadius, s.radius);
            ReadPod(read, chk + addr::kCylTopMargin, s.top_margin);
            ReadPod(read, chk + addr::kCylBotMargin, s.bot_margin);
            ReadPod(read, chk + addr::kCylHasHeight, b_h);
            ReadPod(read, chk + addr::kCylTop, s.top);
            ReadPod(read, chk + addr::kCylBot, s.bot);
            s.ignore_aabb = b_ign != 0;
            s.has_height = b_h != 0;
            const auto check_mtx = ReadCheckMatrix(read, mtx_ptr, mtx_count, i);
            const Vec3 local = ComputeShapeLocal(b_inv != 0, b_sf != 0, check_mtx, recv, send_pos, send_rot);
            const Aabb& owner_aabb = b_inv != 0 ? recv.aabb : send_aabb;
            if (!PassCylinderLocal(s, local, owner_aabb, is_locked)) return false;
            continue;
        }
        if (vt_off == addr::kVtBox) {
            saw_shape = true;
            BoxSpec s;
            std::uint8_t b_inv = 0, b_ign = 0, b_sf = 0, b_ovr = 0;
            ReadPod(read, chk + addr::kChkInvert, b_inv);
            ReadPod(read, chk + addr::kChkIgnoreAabb, b_ign);
            ReadPod(read, chk + addr::kChkUseSenderFrame, b_sf);
            ReadPod(read, chk + addr::kBoxPad, s.pad);
            ReadPod(read, chk + addr::kBoxUseOverride, b_ovr);
            s.ignore_aabb = b_ign != 0;
            s.use_override = b_ovr != 0;
            if (s.use_override) ReadPod(read, chk + addr::kBoxOverride, s.box);
            const auto check_mtx = ReadCheckMatrix(read, mtx_ptr, mtx_count, i);
            const Vec3 local = ComputeShapeLocal(b_inv != 0, b_sf != 0, check_mtx, recv, send_pos, send_rot);
            const Aabb& owner_aabb = b_inv != 0 ? recv.aabb : send_aabb;
            if (!PassBoxLocal(s, local, owner_aabb, is_locked)) return false;
            continue;
        }
        // Havok RayCast LOS (kVtRayLos) / Wall LOS (kVtWallLos) / unknown custom check:
        // Skipped in read-only path (never touches AttentionSystem or Havok world mutexes).
    }

    if (!saw_shape) {
        const float dx = send_pos[0] - recv.attn_pos[0];
        const float dy = send_pos[1] - recv.attn_pos[1];
        const float dz = send_pos[2] - recv.attn_pos[2];
        const float cap = is_locked ? 24.0f : 18.0f;
        if (dx * dx + dy * dy + dz * dz > cap * cap) return false;
    }
    return true;
}

// Read-only evaluation of Bucket 0 ([AttentionSystem + 0x848]) for `recv`.
// Returns false if AttentionSystem singleton is unavailable (caller may fall back to legacy scan).
template <typename R>
inline bool EvaluateBucket0(R&& read, std::uint64_t main_base, const Receiver& recv, std::uint64_t locked_client,
                            std::vector<Target>& out_sorted, std::uint64_t now_ms) {
    out_sorted.clear();
    if (main_base == 0 || recv.actor < addr::kMinPtr) return false;

    std::uint64_t attn_sys = 0;
    if (!ReadPod(read, main_base + addr::kAttentionSystemPtr, attn_sys) || attn_sys < addr::kMinPtr) return false;

    const std::uint64_t head = attn_sys + addr::kBucket0Head;
    std::uint64_t node = 0;
    if (!ReadPod(read, head + addr::kListNext, node) || node < addr::kMinPtr) return false;

    for (std::size_t n = 0; node != 0 && node != head && n < addr::kMaxClients; ++n) {
        std::uint64_t next = 0;
        if (!ReadPod(read, node + addr::kListNext, next)) break;
        const std::uint64_t client = node - addr::kClientNodeOffset;
        node = next;

        std::int32_t type = 0;
        std::uint16_t flags = 0;
        std::uint64_t actor = 0;
        if (!ReadPod(read, client + addr::kClientType, type) || type != addr::kTypeLockOn) continue;
        if (!ReadPod(read, client + addr::kClientFlags, flags) || (flags & addr::kClientFlagEnable) == 0) continue;
        if (!ReadPod(read, client + addr::kClientActor, actor) || actor < addr::kMinPtr || actor == recv.actor) continue;

        std::uint32_t actor_flags = 0, actor_id = 0;
        if (!ReadPod(read, actor + addr::kActorFlags, actor_flags) || (actor_flags & addr::kActorDeadMask) != 0) continue;
        ReadPod(read, actor + addr::kActorId, actor_id);

        Vec3 feet{}, attn_pos{};
        std::optional<Vec3> cursor_pos;
        if (!ReadActorAttnPositions(read, actor, feet, attn_pos, cursor_pos)) continue;

        Mat3 send_rot{1, 0, 0, 0, 1, 0, 0, 0, 1};
        ReadPod(read, actor + addr::kActorRot, send_rot);
        const Aabb send_aabb = ReadActorAabb(read, actor);

        const bool is_locked = (locked_client != 0 && client == locked_client);
        if (!EvaluateChecks(read, main_base, client, recv, attn_pos, send_rot, send_aabb, is_locked)) continue;

        float min_pri = 0.0f, max_pri = 1.0f, dist_off = 0.0f, lock_bonus = 0.0f;
        ReadPod(read, client + addr::kClientMinPri, min_pri);
        ReadPod(read, client + addr::kClientMaxPri, max_pri);
        ReadPod(read, client + addr::kClientPriDistOff, dist_off);
        ReadPod(read, client + addr::kClientLockedBonus, lock_bonus);

        Target t;
        t.client = client;
        t.actor = actor;
        t.actor_id = actor_id;
        t.feet = feet;
        t.attn_pos = attn_pos;
        t.cursor_pos = cursor_pos;
        t.score = ScoreCandidate(recv.attn_pos, recv.rot, attn_pos, min_pri, max_pri, dist_off, lock_bonus, is_locked);
        t.name = ReadActorName(read, actor);

        // Keep CoopLocalMarkPoint board warm so P2's marker always uses the exact game cursor point.
        if (cursor_pos) {
            CoopLocalMarkPoint::TheBoard().Note(actor, feet, CoopLocalMarkPoint::Read{*cursor_pos, CoopLocalMarkPoint::Why::ok},
                                                now_ms);
        }
        out_sorted.push_back(std::move(t));
    }

    std::stable_sort(out_sorted.begin(), out_sorted.end(),
                     [](const Target& a, const Target& b) { return a.score > b.score; });
    return true;
}

// Read receiver state (feet, AttentionPos, rotation, timer params) for a local player's actor.
template <typename R>
inline bool ReadReceiver(R&& read, std::uint64_t actor, const std::optional<CoopLocalFairySense::View>& view,
                         Receiver& out) {
    out = Receiver{};
    out.actor = actor;
    out.view = view;
    std::optional<Vec3> unused_cursor;
    if (!ReadActorAttnPositions(read, actor, out.feet, out.attn_pos, unused_cursor)) return false;
    if (!ReadPod(read, actor + addr::kActorRot, out.rot)) out.rot = Mat3{1, 0, 0, 0, 1, 0, 0, 0, 1};
    out.aabb = ReadActorAabb(read, actor);
    std::uint64_t parts = 0, recv_comp = 0;
    if (ReadPod(read, actor + addr::kActorParts, parts) && parts >= addr::kMinPtr &&
        ReadPod(read, parts + addr::kPartsAttnRecv, recv_comp) && recv_comp >= addr::kMinPtr) {
        float h = 0.0f, sw = 0.0f;
        if (ReadPod(read, recv_comp + addr::kRecvHoldParam, h) && std::isfinite(h) && h > 0.01f && h < 2.0f)
            out.hold_timer_param = h;
        if (ReadPod(read, recv_comp + addr::kRecvSwitchParam, sw) && std::isfinite(sw) && sw > 0.01f && sw < 2.0f)
            out.switch_timer_param = sw;
    }
    return true;
}

}  // namespace CoopLocalAttention
