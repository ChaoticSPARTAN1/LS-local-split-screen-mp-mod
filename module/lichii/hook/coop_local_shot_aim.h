// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: Player 2's Bow (Normal/Fire/Ice/Light), Slingshot, and Hookshot Sight_Line fixes.
//  1. Bow & Slingshot aim redirect: in OoT 1.1.1, Weapon_Range_Bow and Weapon_Range_SlingShot raycast Camera Slot 0
//     (P1's camera) on release (main+0x2dcf960 -> main+0x2dcf820 -> main+0x2b8fa80) and copy the 248-byte ShootEntry
//     into ShootableComponent+0x168 (+0x260 |= 0x4) before the action. The seat-camera host asks for P2's private
//     view during the game's Slingshot camera read. When the matching actor entry confirms a release, keep the native
//     action and record the event owner. Other items and older hosts retain the earlier post-calc correction below.
//  2. Prepared NormalArrow carry & unhide: NormalArrow sets IsSyncModelViewShooterPrepared=True, so P2's hidden Link
//     hide mask (0x80) hides P2's nocked arrow (and its Fire/Ice/Light tip glow) while drawing the bow. FindPrepared
//     locates P2's nocked NormalArrow from ShooterComponent so CoopLocalGear can carry it to Saria's hand and unhide it.
//  3. Per-seat assignable-item override (PlayerComponent+0x7dc): when per-seat item mode is active, writes P2's own
//     AssignableItem enum index so P2's Fire/Ice/Light arrows never race with P1's global AssignableItem flag.
//  4. Hookshot Sight_Line emitter shift: after CoopLocalGear::Carry moves Weapon_Range_Hookshot/Longshot from hidden
//     Link's taller hand to Saria's hand, translates the live ELink2 Sight_Line emitter origin (HookshotComponent+0x5e8)
//     by the exact same carry transform while keeping the aim hitpoint locked to the reticle.
//
// Standard C++ only, so unit tests build it (tests/lichii/local_shot_aim_test.cpp). Credit: ChaoticSPARTAN1.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_haptics.h"
#include "coop_local_hook_aim.h"
#include "coop_local_lockon_aim.h"
#include "coop_puppet.h"

namespace CoopLocalShotAim {

using Vec3 = std::array<float, 3>;
using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
using WriteFn = std::function<bool(std::uint64_t, const void*, std::size_t)>;

// Verified offsets in OoT 1.1.1 build e0f3ccfaf50065ae (main_base = 0x80020000).
namespace addr {
inline constexpr std::uint64_t kActorName = 0x260;             // const char* actor name
inline constexpr std::uint64_t kActorParts = 0x270;
inline constexpr std::uint64_t kActorPosition = 0x31c;         // Vec3 actor world feet pos
inline constexpr std::uint64_t kPartsPlayerComp = 0x358;       // PlayerComponent*
inline constexpr std::uint64_t kPartsHookshotComp = 0x298;     // HookshotComponent* on Weapon_Range_Hookshot/Longshot
inline constexpr std::uint64_t kPartsShootableComp = 0x3d0;    // ShootableComponent* on NormalArrow/Shootable_DekuSeed
inline constexpr std::uint64_t kPartsShooterComp = 0x3d8;      // ShooterComponent* on Player

// PlayerComponent -> AssignableItemController per-Player override (read at main+0x3015110 before global PouchSystem).
inline constexpr std::uint64_t kPlayerAssignOverride = 0x7dc;  // s32, -1 = use global GameData

// ShooterComponent hash table of buckets (main+0x2eb2ab0..0x2eb2ebc).
inline constexpr std::uint64_t kShooterBuckets = 0x20;         // u64 ptr to 0x38-byte buckets
inline constexpr std::uint64_t kShooterCap = 0x2c;             // u32 bucket capacity
inline constexpr std::uint64_t kBucketStride = 0x38;
inline constexpr std::uint64_t kBucketKeyHash = 0x00;          // u32, 0 = empty
inline constexpr std::uint64_t kBucketCount = 0x08;            // u32 entry count
inline constexpr std::uint64_t kBucketEntries = 0x10;          // u64 ptr to 0xf8-byte ShootEntry array
inline constexpr std::uint64_t kEntryStride = 0xf8;
inline constexpr std::uint64_t kEntryLinkHolder = 0x28;        // ActorLink +0x08
inline constexpr std::uint64_t kEntryLinkId = 0x30;            // ActorLink +0x10 (0xFFFFFFFF = empty)
inline constexpr std::uint64_t kHolderActor = 0x40;
inline constexpr std::uint64_t kEntryShootDir = 0x7c;          // Vec3 ArrowInitialSpeed * unit_dir (Bow 1.875, Sling 1.0)
inline constexpr std::uint64_t kEntryMuzzlePos = 0x88;         // Vec3 (0,0,0 for Bow/Slingshot; do not subtract!)
inline constexpr std::uint64_t kEntryAimOrigin = 0xa0;         // Vec3 ray start at player depth
inline constexpr std::uint64_t kEntryAimTarget = 0xac;         // Vec3 aim hitpoint
inline constexpr std::uint64_t kEntryShootSerial = 0xd4;       // u32 monotonic shoot serial (main+0x2eb2db8)
inline constexpr std::uint64_t kEntryFlags = 0xd9;             // u8, bit 0x20 = aimTarget valid
inline constexpr std::uint8_t kFlagAimTargetValid = 0x20;
inline constexpr std::uint64_t kEntryStateA = 0xde;            // u8
inline constexpr std::uint64_t kEntryStateB = 0xdf;            // u8: 1 = prepared, 2 = launching
inline constexpr std::uint64_t kEntryStateC = 0xe0;            // u8: 1 = active

// ShootableComponent embedded copy of ShootEntry + active ShootableArrow action (main+0x2eab7d0, main+0x303df90).
inline constexpr std::uint64_t kShootableActiveAction = 0x30;  // ShootableArrow* (state ptr)
inline constexpr std::uint64_t kShootableEntry = 0x168;
inline constexpr std::uint64_t kShootableLaunchFlags = 0x260;  // u16, bit 0x4 = launch queued
inline constexpr std::uint16_t kLaunchQueuedBit = 0x4;
inline constexpr std::uint64_t kShootableVisualOffset = 0x6f4; // 24 bytes (cur + prev converge offset)

// ShootableArrow state object shared by NormalArrow & Shootable_DekuSeed (ShootableType 1499870550).
inline constexpr std::uint64_t kShootableArrowVtable = 0x4b6eea8; // main_base + this = 0x84b8eea8 (primary vtable)
inline constexpr std::uint64_t kShootableArrowEnter = 0x303df90;  // void (ShootableArrow* x0): pure physics/transform relaunch
inline constexpr std::uint64_t kActionSubstate = 0x6c;            // u32 substate (1 = converging)
inline constexpr std::uint64_t kActionStartPos = 0x70;            // Vec3 cached aimOrigin
inline constexpr std::uint64_t kActionConvergeOffset = 0x80;      // Vec3 muzzle_pos - startPos
inline constexpr std::uint64_t kActionFlags = 0x9c;               // u16, bit 0x1 = teleport body to startPos in enter
inline constexpr float kShoulderUp = 1.4f;                        // Adult shoulder height (0x83e60e30)
inline constexpr float kChildShoulderUp = 1.02f;                  // Child shoulder height (Slingshot)
inline constexpr float kOriginBackoff = 0.6f;                     // game constant (0x83e6055c)
inline constexpr float kBowDefaultSpeed = 1.875f;                 // Weapon_Range_Bow ArrowInitialSpeed
inline constexpr float kSlingDefaultSpeed = 1.0f;                 // Weapon_Range_SlingShot ArrowInitialSpeed
inline constexpr float kMaxConvergeDist = 2.5f;
inline constexpr float kConvergeFrame0Scale = 0.783225f;          // 0.885^2: matches sub_8305e720 at dist=0

// Weapon_Boomerang native AI arc redirect (ExecuteSetBoomerangLinearVelocity reads P1 Camera Slot 0 on enter and
// recomputes velocity from cached arc geometry every frame in update, overwriting direct RigidBody velocity writes).
inline constexpr std::uint32_t kBoomerangKeyHash = 869605110u;    // 0x33D58716 in Player_Child ShooterComponent
inline constexpr std::uint64_t kBoomLinVelVtA = 0x49d4cf8;        // ExecuteSetBoomerangLinearVelocity primary vtable
inline constexpr std::uint64_t kBoomLinVelVtB = 0x49d4d00;        // ExecuteSetBoomerangLinearVelocity secondary vtable
inline constexpr std::uint64_t kBoomLinVelCalcArc = 0x2840b70;    // void (node* x0): recomputes arc from StartPos/TargetPos
inline constexpr std::uint64_t kBoomNodeStartPos = 0x2c;          // Vec3 cached StartPos
inline constexpr std::uint64_t kBoomNodeReflected = 0xde;         // u8 IsReflected
inline constexpr std::uint64_t kBoomNodeTargetPlug = 0x100;       // ptr (& ~3ull) -> Vec3 TargetPos
inline constexpr float kBoomRange = 10.0f;                        // Item_Boomerang.game__player__Boomerang.bgyml Range

// HookshotComponent -> live ELink2 Sight_Line emitters (main+0x2e3b080..0x2e3b134).
// Handle 1 (+0x5e8) writes Matrix34f at emitter+0xe0 and dirty bits 0x28 at +0x1ac.
// Handle 2 (+0x5f0) writes Matrix34f at emitter+0x100 and dirty bit 0x1000 at +0xb8 and +0xbc.
inline constexpr std::uint64_t kHookSightHandle = 0x5e8;       // int8 poolIdx, u8 pad, int16 slotIdx, u32 uniqueId
inline constexpr std::uint64_t kHookSightHandle2 = 0x5f0;      // secondary Sight_Line handle (main+0x2e3b0e4..0x2e3b134)
inline constexpr std::uint64_t kVfxBaseTable = 0x4c7e260;      // u64* per poolIdx
inline constexpr std::uint64_t kVfxStrideTable = 0x4c7e268;    // u64* per poolIdx
inline constexpr std::uint64_t kEmitterUniqueId = 0x20;        // u32 validation
inline constexpr std::uint64_t kEmitterMtx34 = 0xe0;           // 12 floats row-major sead::Matrix34f (Handle 1)
inline constexpr std::uint64_t kEmitterFlags = 0x1ac;          // u32, |= 0x28 dirty (Handle 1)
inline constexpr std::uint32_t kEmitterDirtyBits = 0x28;
inline constexpr std::uint64_t kEmitter2Mtx34 = 0x100;         // 12 floats row-major sead::Matrix34f (Handle 2)
inline constexpr std::uint64_t kEmitter2FlagsA = 0xb8;         // u32, |= 0x1000 dirty (Handle 2)
inline constexpr std::uint64_t kEmitter2FlagsB = 0xbc;         // u32, |= 0x1000 dirty (Handle 2)
inline constexpr std::uint32_t kEmitter2DirtyBit = 0x1000;

inline constexpr std::uint64_t kMinPtr = 0x1000000ull;
inline constexpr std::uint32_t kMaxBuckets = 256;
inline constexpr std::uint32_t kMaxEntriesPerBucket = 32;
inline constexpr float kDefaultAimRange = 80.0f;
}  // namespace addr

struct Switches {
    bool shot_aim = true;      // LICHII_COOP_LOCAL_SHOT_AIM=0 off
    bool arrow_carry = true;   // LICHII_COOP_LOCAL_ARROW_CARRY=0 off
    bool sight_shift = true;   // LICHII_COOP_LOCAL_SIGHT_SHIFT=0 off
    bool assign_ov = true;     // LICHII_COOP_LOCAL_ASSIGN_OVERRIDE=0 off

    static bool IsOff(const char* v) {
        return v != nullptr && (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0 || std::strcmp(v, "false") == 0);
    }
    static Switches FromEnv() {
        Switches s;
        if (IsOff(std::getenv("LICHII_COOP_LOCAL_SHOT_AIM"))) s.shot_aim = false;
        if (IsOff(std::getenv("LICHII_COOP_LOCAL_ARROW_CARRY"))) s.arrow_carry = false;
        if (IsOff(std::getenv("LICHII_COOP_LOCAL_SIGHT_SHIFT"))) s.sight_shift = false;
        if (IsOff(std::getenv("LICHII_COOP_LOCAL_ASSIGN_OVERRIDE"))) s.assign_ov = false;
        return s;
    }
};

inline const Switches& TheSwitches() {
    static const Switches sw = Switches::FromEnv();
    return sw;
}

inline bool Finite3(const Vec3& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

inline std::optional<Vec3> Normalize(const Vec3& v) {
    if (!Finite3(v)) return std::nullopt;
    const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(len > 1e-4f)) return std::nullopt;
    return Vec3{v[0] / len, v[1] / len, v[2] / len};
}

// Maps PlayerStatus.AssignableItem enum name -> OoT AssignableItemController s32 index (main+0x30157a0).
// Returns -1 if not mapped (falls back to game global).
inline std::int32_t AssignableIndexOf(std::string_view name) {
    if (name == "Boomerang") return 3;
    if (name == "SlingShot") return 4;
    if (name == "Hookshot") return 5;
    if (name == "Longshot") return 6;
    if (name == "Bow") return 30;
    if (name == "FireArrow") return 46;
    if (name == "IceArrow") return 47;
    if (name == "LightArrow") return 48;
    return -1;
}

inline std::string ReadActorName(const ReadFn& read, std::uint64_t actor) {
    std::uint64_t ptr = 0;
    if (!read || actor < addr::kMinPtr || !read(actor + addr::kActorName, &ptr, 8) || ptr < addr::kMinPtr) return {};
    char buf[48]{};
    if (!read(ptr, buf, sizeof(buf) - 1)) return {};
    buf[sizeof(buf) - 1] = '\0';
    return std::string(buf);
}

// The private camera query is issued only at the native slot-0 view read.
// Match the live piece and its holder, never the current global inventory item.
struct SeatCamera {
    CoopLocalHookAim::AimOwner owner{};
    std::string piece;
    Vec3 feet{};
    const char* reason = "no owner";
    bool selected = false;
};
inline SeatCamera SelectSeatCamera(const ReadFn& read, std::uint64_t component,
                                   const CoopLocalHookAim::Seats& seats, std::uint64_t now_ms) {
    SeatCamera choice;
    if (!read || component < addr::kMinPtr) return choice;
    choice.owner = CoopLocalHookAim::ReadAimOwner(read, component);
    choice.piece = ReadActorName(read, choice.owner.piece);
    const auto& [actor, view] = seats[0];
    if (actor < addr::kMinPtr || choice.owner.player != actor) choice.reason = "not P2";
    else if (choice.piece != "Weapon_Range_SlingShot") choice.reason = "other piece";
    else if (!view.Fresh(now_ms)) choice.reason = "stale view";
    else if (!Finite3(view.eye) || !Finite3(view.target) || !view.Forward()) choice.reason = "invalid view";
    else {
        Vec3 feet{};
        if (!read(actor + addr::kActorPosition, feet.data(), sizeof feet) || !Finite3(feet) ||
            CoopLocalHookAim::Dist(feet, view.eye) > 12.0f) {
            choice.reason = "distant view";
        } else {
            choice.feet = feet;
            choice.reason = "P2";
            choice.selected = true;
        }
    }
    return choice;
}

// Writes OoT's built-in per-Player assignable-item override at PlayerComponent+0x7dc (-1 = use global).
inline bool WriteAssignOverride(const ReadFn& read, const WriteFn& write, std::uint64_t player_actor,
                                std::int32_t item_index) {
    if (!read || !write || player_actor < addr::kMinPtr) return false;
    std::uint64_t parts = 0, pcomp = 0;
    if (!read(player_actor + addr::kActorParts, &parts, 8) || parts < addr::kMinPtr) return false;
    if (!read(parts + addr::kPartsPlayerComp, &pcomp, 8) || pcomp < addr::kMinPtr) return false;
    return write(pcomp + addr::kPlayerAssignOverride, &item_index, sizeof item_index);
}

struct EntryInfo {
    std::uint64_t entry_addr = 0;
    std::uint64_t proj_actor = 0;
    std::uint64_t shootable = 0;
    std::uint32_t bucket_hash = 0;
    std::uint32_t shoot_serial = 0;
    bool prepared = false;
    bool launching = false;
    Vec3 muzzle{};
};

// Walks a Player actor's ShooterComponent (parts+0x3d8) and returns all live projectile ShootEntries.
inline std::vector<EntryInfo> ScanShooter(const ReadFn& read, std::uint64_t player_actor) {
    std::vector<EntryInfo> out;
    if (!read || player_actor < addr::kMinPtr) return out;
    std::uint64_t parts = 0, shooter = 0, buckets = 0;
    std::uint32_t cap = 0;
    if (!read(player_actor + addr::kActorParts, &parts, 8) || parts < addr::kMinPtr) return out;
    if (!read(parts + addr::kPartsShooterComp, &shooter, 8) || shooter < addr::kMinPtr) return out;
    if (!read(shooter + addr::kShooterBuckets, &buckets, 8) || buckets < addr::kMinPtr) return out;
    if (!read(shooter + addr::kShooterCap, &cap, 4) || cap == 0 || cap > addr::kMaxBuckets) return out;

    for (std::uint32_t b = 0; b < cap; ++b) {
        const std::uint64_t baddr = buckets + addr::kBucketStride * b;
        std::uint32_t key_hash = 0;
        if (!read(baddr + addr::kBucketKeyHash, &key_hash, 4) || key_hash == 0) continue;
        std::uint32_t count = 0;
        std::uint64_t entries = 0;
        if (!read(baddr + addr::kBucketCount, &count, 4) || count == 0 || count > addr::kMaxEntriesPerBucket) continue;
        if (!read(baddr + addr::kBucketEntries, &entries, 8) || entries < addr::kMinPtr) continue;

        for (std::uint32_t i = 0; i < count; ++i) {
            const std::uint64_t eaddr = entries + addr::kEntryStride * i;
            std::uint64_t holder = 0;
            std::uint32_t id = 0xFFFFFFFFu;
            if (!read(eaddr + addr::kEntryLinkHolder, &holder, 8) || holder < addr::kMinPtr) continue;
            if (!read(eaddr + addr::kEntryLinkId, &id, 4) || id == 0xFFFFFFFFu) continue;
            std::uint64_t proj = 0;
            if (!read(holder + addr::kHolderActor, &proj, 8) || proj < addr::kMinPtr) continue;

            std::uint8_t st[3]{};
            if (!read(eaddr + addr::kEntryStateA, st, sizeof st)) continue;
            const bool prepared = (st[2] == 1 && st[1] == 1) || st[0] == 1;
            const bool launching = (st[2] == 1 && st[1] == 2);

            std::uint64_t pparts = 0, shootable = 0;
            bool launch_queued = false;
            if (read(proj + addr::kActorParts, &pparts, 8) && pparts >= addr::kMinPtr &&
                read(pparts + addr::kPartsShootableComp, &shootable, 8) && shootable >= addr::kMinPtr) {
                std::uint16_t lflags = 0;
                if (read(shootable + addr::kShootableLaunchFlags, &lflags, 2)) {
                    launch_queued = (lflags & addr::kLaunchQueuedBit) != 0;
                }
            } else {
                shootable = 0;
            }

            if (!prepared && !launching && !launch_queued) continue;

            EntryInfo info;
            info.entry_addr = eaddr;
            info.proj_actor = proj;
            info.shootable = shootable;
            info.bucket_hash = key_hash;
            read(eaddr + addr::kEntryShootSerial, &info.shoot_serial, 4);
            info.prepared = prepared;
            info.launching = launching || launch_queued;
            read(eaddr + addr::kEntryMuzzlePos, info.muzzle.data(), sizeof info.muzzle);
            out.push_back(info);
        }
    }
    return out;
}

struct AimRay {
    Vec3 dir{};
    Vec3 origin{};
    Vec3 target{};
    float speed = 1.0f;
};

// Computes P2's aim ray projected to shooter depth (-0.6 m backoff, matching main+0x2b8fc3c..0x2b8fca0) and rewrites
// ShootEntry on both ShooterComponent and ShootableComponent+0x168 while preserving ArrowInitialSpeed (Bow 1.875, Sling 1.0).
inline bool RedirectEntryAim(const ReadFn& read, const WriteFn& write, const EntryInfo& e,
                             const CoopLocalHookAim::Look& her,
                             std::optional<Vec3> shooter_feet = std::nullopt,
                             float range = addr::kDefaultAimRange,
                             float fallback_speed = addr::kBowDefaultSpeed,
                             AimRay* out_ray = nullptr,
                             bool adult = true) {
    if (!read || !write || !her.valid || !Finite3(her.eye) || !Finite3(her.target)) return false;
    const auto cam_dir = Normalize(Vec3{her.target[0] - her.eye[0], her.target[1] - her.eye[1], her.target[2] - her.eye[2]});
    if (!cam_dir) return false;

    Vec3 aim_origin = her.eye;
    if (shooter_feet && Finite3(*shooter_feet)) {
        const float shoulder_up = adult ? addr::kShoulderUp : addr::kChildShoulderUp;
        const Vec3 shoulder{(*shooter_feet)[0], (*shooter_feet)[1] + shoulder_up, (*shooter_feet)[2]};
        const float proj = (shoulder[0] - her.eye[0]) * (*cam_dir)[0] +
                           (shoulder[1] - her.eye[1]) * (*cam_dir)[1] +
                           (shoulder[2] - her.eye[2]) * (*cam_dir)[2];
        const float t = std::max(0.0f, proj - addr::kOriginBackoff);
        aim_origin = {her.eye[0] + (*cam_dir)[0] * t,
                      her.eye[1] + (*cam_dir)[1] * t,
                      her.eye[2] + (*cam_dir)[2] * t};
    }
    const Vec3 aim_target{
        aim_origin[0] + (*cam_dir)[0] * range,
        aim_origin[1] + (*cam_dir)[1] * range,
        aim_origin[2] + (*cam_dir)[2] * range,
    };

    // Preserve ArrowInitialSpeed encoded in entry+0x7c (Bow = 1.875 -> 112.5 m/s, Slingshot = 1.0 -> 60.0 m/s).
    // Never subtract entry+0x88 (muzzlePos is always (0,0,0) for Bow/Slingshot).
    float speed = 0.0f;
    Vec3 old_vel{};
    const std::uint64_t vel_src = (e.shootable >= addr::kMinPtr) ? (e.shootable + addr::kShootableEntry) : e.entry_addr;
    if (read(vel_src + addr::kEntryShootDir, old_vel.data(), sizeof old_vel) && Finite3(old_vel)) {
        speed = std::sqrt(old_vel[0] * old_vel[0] + old_vel[1] * old_vel[1] + old_vel[2] * old_vel[2]);
    }
    if (!(speed > 1e-3f) || !std::isfinite(speed)) speed = fallback_speed;
    const Vec3 shoot_vel{(*cam_dir)[0] * speed, (*cam_dir)[1] * speed, (*cam_dir)[2] * speed};

    // Clear kFlagAimTargetValid (0x20) and mark aimTarget NaN so sub_8305e720 uses OoT's native 20 m convergence
    // curve (reaching visualOffset = 0 cleanly at 15.39 m) instead of freezing at 35.7% past 20 m and snapping on hit.
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const Vec3 nan_target{qnan, qnan, qnan};

    const auto patch_one = [&](std::uint64_t base) -> bool {
        if (base < addr::kMinPtr) return false;
        std::uint8_t flags = 0;
        if (!read(base + addr::kEntryFlags, &flags, 1)) return false;
        flags = static_cast<std::uint8_t>(flags & ~addr::kFlagAimTargetValid);
        bool ok = true;
        ok = write(base + addr::kEntryShootDir, shoot_vel.data(), sizeof(Vec3)) && ok;
        ok = write(base + addr::kEntryAimOrigin, aim_origin.data(), sizeof(Vec3)) && ok;
        ok = write(base + addr::kEntryAimTarget, nan_target.data(), sizeof(Vec3)) && ok;
        ok = write(base + addr::kEntryFlags, &flags, 1) && ok;
        return ok;
    };

    bool wrote = patch_one(e.entry_addr);
    if (e.shootable >= addr::kMinPtr) {
        wrote = patch_one(e.shootable + addr::kShootableEntry) || wrote;
    }
    if (wrote && out_ray) {
        out_ray->dir = *cam_dir;
        out_ray->origin = aim_origin;
        out_ray->target = aim_target;
        out_ray->speed = speed;
    }
    return wrote;
}

// Available to event attribution only after the P2 actor's native launch
// entry confirms a release. A view lookup alone cannot produce a release.
struct SeedRelease {
    std::uint64_t actor = 0, at_ms = 0, projectile = 0;
    Vec3 eye{}, target{}, feet{};
};

// Calc-thread / sead::MainThread runner driven by CoopCallers (order 54):
// A confirmed native P2 seat camera needs only haptics and event attribution.
// Otherwise use the original post-calc correction once per action and serial.
class Runner {
public:
    explicit Runner(bool on = TheSwitches().shot_aim) : on_(on) {}

    // A confirmed native P2 view supersedes one late correction only.
    void NoteSeatCamera(std::uint64_t actor, std::uint64_t now_ms, const CoopLocalHookAim::Look& view,
                        const Vec3& feet) {
        std::lock_guard<std::mutex> lk(mu_);
        pending_ = SeedRelease{actor, now_ms, 0, view.eye, view.target, feet};
        release_ = {};
    }

    // A concurrent P1 view makes event ownership ambiguous. Keep the P2
    // camera correction independent so the two players can act together.
    void CompetingCamera(std::uint64_t now_ms) {
        std::lock_guard<std::mutex> lk(mu_);
        competing_ms_ = std::max(competing_ms_, now_ms);
        release_ = {};
    }

    std::optional<SeedRelease> RecentP2Seed(std::uint64_t now_ms) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!release_.actor || !release_.projectile || now_ms < release_.at_ms ||
            now_ms - release_.at_ms > 800) return std::nullopt;
        return release_;
    }

    // Called by CoopLocalGear::AfterPose (or anywhere on sead::MainThread) with Saria's carried bow/slingshot hand pos.
    void NoteMuzzle(int seat_player, const Vec3& pos, std::int64_t now_ms) {
        if (seat_player < 1 || seat_player > 3 || !Finite3(pos)) return;
        std::lock_guard<std::mutex> lk(mu_);
        auto& h = muzzles_[static_cast<std::size_t>(seat_player - 1)];
        h.valid = true;
        h.pos = pos;
        h.at_ms = now_ms;
    }

    std::optional<CoopPuppet::Call> Step(std::uint64_t main_base, const CoopLocalHookAim::Seats& seats,
                                         std::int64_t now_ms, const ReadFn& read, const WriteFn& write,
                                         bool after_call, std::string* log_out = nullptr) {
        if (!on_ || main_base == 0 || !read || !write) return std::nullopt;
        if (!after_call) next_seat_ = 0;

        const std::uint64_t arrow_vt = main_base + addr::kShootableArrowVtable;
        while (next_seat_ < seats.size()) {
            const std::size_t si = next_seat_;
            const std::uint64_t seat_actor = seats[si].first;
            const CoopLocalHookAim::Look& her_look = seats[si].second;
            ++next_seat_;

            if (seat_actor < addr::kMinPtr || !her_look.Fresh(now_ms)) continue;
            const auto entries = ScanShooter(read, seat_actor);
            if (entries.empty()) continue;

            std::optional<Vec3> feet;
            Vec3 f{};
            if (read(seat_actor + addr::kActorPosition, f.data(), sizeof f) && Finite3(f)) feet = f;

            std::optional<Vec3> muzzle_hint;
            {
                std::lock_guard<std::mutex> lk(mu_);
                const auto& h = muzzles_[si];
                if (h.valid && now_ms >= h.at_ms && (now_ms - h.at_ms) <= 250) muzzle_hint = h.pos;
            }

            for (const EntryInfo& e : entries) {
                if (!e.launching) continue;

                // Boomerang (Weapon_Boomerang, KeyHash 869605110): patch ExecuteSetBoomerangLinearVelocity's cached
                // TargetPos plug ([node+0x100] & ~3) to P2's aim ray and re-invoke 0x2840b70(node) once on launch so
                // native update flies the entire curved arc, reflects off walls, and returns cleanly at any framerate.
                if (e.bucket_hash == addr::kBoomerangKeyHash) {
                    DoneRec* brec = FindDone(e.proj_actor, e.shoot_serial);
                    if (brec && brec->relaunched) continue;
                    const auto cam_dir = Normalize(Vec3{
                        her_look.target[0] - her_look.eye[0],
                        her_look.target[1] - her_look.eye[1],
                        her_look.target[2] - her_look.eye[2],
                    });
                    if (!cam_dir) continue;
                    const std::uint64_t ctrl = CoopLocalLockOnAim::ResolveAiController(read, e.proj_actor);
                    if (ctrl == 0) continue;
                    std::uint32_t ncnt = 0;
                    std::uint64_t narr = 0;
                    if (!read(ctrl + CoopLocalLockOnAim::addr::kAiNodeCount, &ncnt, 4) || ncnt == 0 ||
                        ncnt > CoopLocalLockOnAim::addr::kMaxNodes) {
                        continue;
                    }
                    if (!read(ctrl + CoopLocalLockOnAim::addr::kAiNodeArray, &narr, 8) || narr < addr::kMinPtr) {
                        continue;
                    }
                    const std::uint64_t vt_a = main_base + addr::kBoomLinVelVtA;
                    const std::uint64_t vt_b = main_base + addr::kBoomLinVelVtB;
                    std::uint64_t boom_node = 0;
                    for (std::uint32_t ni = 0; ni < ncnt; ++ni) {
                        std::uint64_t node = 0, vt = 0;
                        if (!read(narr + 8ull * ni, &node, 8) || node < addr::kMinPtr) continue;
                        if (!read(node, &vt, 8)) continue;
                        if (vt == vt_a || vt == vt_b) {
                            boom_node = node;
                            break;
                        }
                    }
                    if (boom_node == 0) continue;
                    std::uint64_t tplug = 0;
                    if (!read(boom_node + addr::kBoomNodeTargetPlug, &tplug, 8)) continue;
                    const std::uint64_t taddr = tplug & ~3ull;
                    if (taddr < addr::kMinPtr) continue;

                    Vec3 start_pos{};
                    if (!read(boom_node + addr::kBoomNodeStartPos, start_pos.data(), sizeof start_pos) ||
                        !Finite3(start_pos) ||
                        (start_pos[0] == 0.0f && start_pos[1] == 0.0f && start_pos[2] == 0.0f)) {
                        start_pos = feet ? Vec3{(*feet)[0], (*feet)[1] + 0.95f, (*feet)[2]} : her_look.eye;
                    }
                    const Vec3 want_target{
                        start_pos[0] + (*cam_dir)[0] * addr::kBoomRange,
                        start_pos[1] + (*cam_dir)[1] * addr::kBoomRange,
                        start_pos[2] + (*cam_dir)[2] * addr::kBoomRange,
                    };
                    if (!write(taddr, want_target.data(), sizeof want_target)) continue;
                    const std::uint8_t zero_ref = 0;
                    write(boom_node + addr::kBoomNodeReflected, &zero_ref, 1);

                    MarkDone(e.proj_actor, e.shoot_serial, true);
                    CoopLocalHaptics::The().Trigger(CoopLocalHaptics::Event::boom_throw);
                    if (log_out && said_ < 24) {
                        ++said_;
                        *log_out = "shot aim: redirected P" + std::to_string(si + 2) +
                                   " Boomerang AI arc (serial " + std::to_string(e.shoot_serial) +
                                   ") along her aim camera ray";
                    }
                    --next_seat_;
                    CoopPuppet::Call c;
                    c.function = main_base + addr::kBoomLinVelCalcArc;
                    c.x[0] = boom_node;
                    return c;
                }

                if (e.shootable < addr::kMinPtr) continue;
                DoneRec* rec = FindDone(e.proj_actor, e.shoot_serial);
                if (rec && rec->relaunched) continue;

                // Strictly filter to NormalArrow & Shootable_DekuSeed so Item_DekuNut, Shootable_Hook,
                // Shootable_HookLong, and ExpandFireField are NEVER corrupted by Bow/Slingshot aim writes.
                const std::string pname = ReadActorName(read, e.proj_actor);
                const bool is_arrow = (pname == "NormalArrow");
                const bool is_seed = (pname == "Shootable_DekuSeed");
                if (!pname.empty() && !is_arrow && !is_seed) continue;

                // Validate ShootableArrow vtable before patching/relaunching (handles both NormalArrow & Shootable_DekuSeed).
                std::uint64_t action = 0, vt = 0;
                const bool has_action = read(e.shootable + addr::kShootableActiveAction, &action, 8) &&
                                        action >= addr::kMinPtr && read(action, &vt, 8) && vt == arrow_vt;
                // If an active action exists with a DIFFERENT vtable (e.g. Shootable_Hook 0x4b6fa28), skip!
                if (action >= addr::kMinPtr && !has_action) continue;
                if (pname.empty() && !has_action) continue;

                if (si == 0 && is_seed && ConsumeSeatCamera(seat_actor, now_ms, e, read)) {
                    MarkDone(e.proj_actor, e.shoot_serial, true);
                    CoopLocalHaptics::The().Trigger(CoopLocalHaptics::Event::sling_release);
                    if (log_out && said_ < 24) {
                        ++said_;
                        *log_out = "shot aim: P2 native seat camera (serial " + std::to_string(e.shoot_serial) + ")";
                        if (RecentP2Seed(now_ms)) *log_out += ", isolated release confirmed";
                    }
                    continue;
                }

                const bool is_adult = !is_seed;
                const float fb_speed = is_seed ? addr::kSlingDefaultSpeed : addr::kBowDefaultSpeed;
                AimRay ray{};
                if (!RedirectEntryAim(read, write, e, her_look, feet, addr::kDefaultAimRange,
                                      fb_speed, &ray, is_adult)) {
                    continue;
                }

                if (!has_action) {
                    if (log_out && !rec && said_ < 24) {
                        ++said_;
                        *log_out = "shot aim: P" + std::to_string(si + 2) + " " + pname +
                                   " ShootEntry patched (pre-onEnter, serial " + std::to_string(e.shoot_serial) + ")";
                    }
                    MarkDone(e.proj_actor, e.shoot_serial, false);
                    continue;
                }

                // If we already patched ShootEntry before onEnter and onEnter consumed our exact aim_origin, skip relaunch.
                if (rec && !rec->relaunched) {
                    Vec3 cur_start{};
                    if (read(action + addr::kActionStartPos, cur_start.data(), sizeof cur_start) && Finite3(cur_start)) {
                        const float dx = cur_start[0] - ray.origin[0];
                        const float dy = cur_start[1] - ray.origin[1];
                        const float dz = cur_start[2] - ray.origin[2];
                        if (dx * dx + dy * dy + dz * dz < 0.0025f) {
                            rec->relaunched = true;
                            if (log_out && said_ < 24) {
                                ++said_;
                                *log_out = "shot aim: P" + std::to_string(si + 2) +
                                           " ShootableArrow consumed patched ShootEntry natively (serial " +
                                           std::to_string(e.shoot_serial) + ")";
                            }
                            continue;
                        }
                    }
                }

                // Compute visual convergence offset (muzzle -> aim_origin) so the shot & HistoricalStripe2 ribbon trail
                // sweep diagonally from Saria's carried hand into dead-center crosshair (non-zero parallax angle so the
                // trail is crisp and clearly visible on P2's own screen from Frame 0 onward!).
                Vec3 converge{0.0f, 0.0f, 0.0f};
                const float fallback_h = is_adult ? 1.35f : 0.98f;
                Vec3 mpos = muzzle_hint.value_or(
                    feet ? Vec3{(*feet)[0], (*feet)[1] + fallback_h, (*feet)[2]} : ray.origin);
                if (Finite3(mpos)) {
                    Vec3 diff{mpos[0] - ray.origin[0], mpos[1] - ray.origin[1], mpos[2] - ray.origin[2]};
                    const float dlen = std::sqrt(diff[0] * diff[0] + diff[1] * diff[1] + diff[2] * diff[2]);
                    if (std::isfinite(dlen) && dlen <= addr::kMaxConvergeDist) {
                        converge = diff;
                    }
                }

                std::uint16_t aflags = 0;
                if (!read(action + addr::kActionFlags, &aflags, 2)) continue;
                aflags |= 0x1u;
                const std::uint32_t substate = 1u;
                // Initialize both cur and prev visualOffset (+0x6f4) to 0.885^2 * converge (matching sub_8305e720 at
                // dist = 0) instead of zeroing it onto the camera ray, restoring P1-parity ribbon trail visibility on P2!
                const Vec3 vis0{converge[0] * addr::kConvergeFrame0Scale,
                                converge[1] * addr::kConvergeFrame0Scale,
                                converge[2] * addr::kConvergeFrame0Scale};
                const std::array<float, 6> init_vis{vis0[0], vis0[1], vis0[2], vis0[0], vis0[1], vis0[2]};

                bool ok = true;
                ok = write(action + addr::kActionSubstate, &substate, sizeof substate) && ok;
                ok = write(action + addr::kActionStartPos, ray.origin.data(), sizeof ray.origin) && ok;
                ok = write(action + addr::kActionConvergeOffset, converge.data(), sizeof converge) && ok;
                ok = write(action + addr::kActionFlags, &aflags, 2) && ok;
                ok = write(e.shootable + addr::kShootableVisualOffset, init_vis.data(), sizeof init_vis) && ok;
                if (!ok) continue;

                MarkDone(e.proj_actor, e.shoot_serial, true);
                CoopLocalHaptics::The().Trigger(
                    is_seed ? CoopLocalHaptics::Event::sling_release : CoopLocalHaptics::Event::bow_release);
                if (log_out && said_ < 24) {
                    ++said_;
                    *log_out = "shot aim: relaunched P" + std::to_string(si + 2) +
                               " ShootableArrow (serial " + std::to_string(e.shoot_serial) +
                               ", speed " + std::to_string(static_cast<int>(ray.speed * 100.0f + 0.5f)) +
                               "%) along her aim camera ray";
                }
                --next_seat_;
                CoopPuppet::Call c;
                c.function = main_base + addr::kShootableArrowEnter;
                c.x[0] = action;
                return c;
            }
        }
        return std::nullopt;
    }

private:
    struct MuzzleHint {
        bool valid = false;
        Vec3 pos{};
        std::int64_t at_ms = 0;
    };
    struct DoneRec {
        std::uint64_t proj = 0;
        std::uint32_t serial = 0;
        bool relaunched = false;
    };

    DoneRec* FindDone(std::uint64_t proj, std::uint32_t serial) {
        for (DoneRec& r : done_) {
            if (r.proj == proj && r.serial == serial) return &r;
        }
        return nullptr;
    }
    void MarkDone(std::uint64_t proj, std::uint32_t serial, bool relaunched) {
        if (DoneRec* r = FindDone(proj, serial)) {
            r->relaunched = r->relaunched || relaunched;
            return;
        }
        done_[done_next_ % done_.size()] = DoneRec{proj, serial, relaunched};
        ++done_next_;
    }

    bool ConsumeSeatCamera(std::uint64_t actor, std::uint64_t now_ms, const EntryInfo& entry, const ReadFn& read) {
        const auto live = CoopLocalHookAim::HandleActor(read, entry.entry_addr + addr::kEntryLinkHolder,
                                                        entry.entry_addr + addr::kEntryLinkId);
        std::lock_guard<std::mutex> lk(mu_);
        if (!actor || pending_.actor != actor || now_ms < pending_.at_ms ||
            now_ms - pending_.at_ms > CoopLocalHookAim::kFreshMs) return false;
        if (live && live == entry.proj_actor &&
            (!competing_ms_ || (pending_.at_ms > competing_ms_ && pending_.at_ms - competing_ms_ > 1000))) {
            release_ = pending_;
            release_.projectile = live;
            release_.at_ms = now_ms;
        }
        pending_ = {};
        return true;
    }

    SeedRelease pending_{}, release_{};
    std::uint64_t competing_ms_ = 0;
    bool on_ = true;
    std::size_t next_seat_ = 0;
    std::size_t done_next_ = 0;
    std::array<DoneRec, 16> done_{};
    int said_ = 0;
    std::mutex mu_;
    std::array<MuzzleHint, 3> muzzles_{};
};

inline Runner& TheRunner() {
    static Runner r;
    return r;
}

// Rebuilds a row-major sead::Matrix34f (12 floats) whose translation is `new_p0` and column 1 is `new_v = p_end - new_p0`,
// preserving length and constructing an orthonormal (X, Z) frame perpendicular to `new_v`.
inline bool RebuildBeamMatrix34(const std::array<float, 12>& old_m, const Vec3& new_p0, std::array<float, 12>& out_m) {
    for (float v : old_m)
        if (!std::isfinite(v)) return false;
    if (!Finite3(new_p0)) return false;

    const Vec3 old_p0{old_m[3], old_m[7], old_m[11]};
    const Vec3 old_v{old_m[1], old_m[5], old_m[9]};
    const Vec3 p_end{old_p0[0] + old_v[0], old_p0[1] + old_v[1], old_p0[2] + old_v[2]};
    const Vec3 new_v{p_end[0] - new_p0[0], p_end[1] - new_p0[1], p_end[2] - new_p0[2]};
    const auto y_unit = Normalize(new_v);
    if (!y_unit) return false;

    // Pick a reference axis not parallel to y_unit (prefer old X column to keep roll stable).
    Vec3 ref{old_m[0], old_m[4], old_m[8]};
    auto ref_u = Normalize(ref);
    if (!ref_u || std::fabs((*ref_u)[0] * (*y_unit)[0] + (*ref_u)[1] * (*y_unit)[1] + (*ref_u)[2] * (*y_unit)[2]) > 0.98f) {
        ref = std::fabs((*y_unit)[1]) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
        ref_u = Normalize(ref);
    }
    // z = normalize(ref x y_unit), x = y_unit x z
    const Vec3 z_raw{
        (*ref_u)[1] * (*y_unit)[2] - (*ref_u)[2] * (*y_unit)[1],
        (*ref_u)[2] * (*y_unit)[0] - (*ref_u)[0] * (*y_unit)[2],
        (*ref_u)[0] * (*y_unit)[1] - (*ref_u)[1] * (*y_unit)[0],
    };
    const auto z_u = Normalize(z_raw);
    if (!z_u) return false;
    const Vec3 x_u{
        (*y_unit)[1] * (*z_u)[2] - (*y_unit)[2] * (*z_u)[1],
        (*y_unit)[2] * (*z_u)[0] - (*y_unit)[0] * (*z_u)[2],
        (*y_unit)[0] * (*z_u)[1] - (*y_unit)[1] * (*z_u)[0],
    };

    out_m = {
        x_u[0], new_v[0], (*z_u)[0], new_p0[0],
        x_u[1], new_v[1], (*z_u)[1], new_p0[1],
        x_u[2], new_v[2], (*z_u)[2], new_p0[2],
    };
    return true;
}

struct SightShiftMemo {
    bool has_h1 = false;
    Vec3 h1_p0{};
    bool has_h2 = false;
    Vec3 h2_p0{};
    void Forget() { has_h1 = false, has_h2 = false; }
};

struct SightShiftReport {
    bool h1_shifted = false;
    bool h2_shifted = false;
    Vec3 old_p0{};
    Vec3 new_p0{};
    float beam_len = 0.0f;
};

// Shifts a Weapon_Range_Hookshot / Longshot actor's live ELink2 Sight_Line emitter origins (both Handle 1 at +0x5e8
// and Handle 2 at +0x5f0, main+0x2e3b080..0x2e3b134) by `transform_p0`, keeping the far hitpoint locked to the reticle.
// Uses optional `memo` to skip already-shifted emitters so standing still never double-shifts.
inline bool ShiftHookSightLine(std::uint64_t main_base, const ReadFn& read, const WriteFn& write,
                               std::uint64_t weapon_actor, const std::function<Vec3(const Vec3&)>& transform_p0,
                               SightShiftMemo* memo = nullptr, SightShiftReport* report = nullptr) {
    if (main_base == 0 || !read || !write || weapon_actor < addr::kMinPtr || !transform_p0) return false;
    std::uint64_t parts = 0, hc = 0;
    if (!read(weapon_actor + addr::kActorParts, &parts, 8) || parts < addr::kMinPtr) return false;
    if (!read(parts + addr::kPartsHookshotComp, &hc, 8) || hc < addr::kMinPtr) return false;

    std::uint64_t base_tbl = 0, stride_tbl = 0;
    if (!read(main_base + addr::kVfxBaseTable, &base_tbl, 8) || base_tbl < addr::kMinPtr) return false;
    if (!read(main_base + addr::kVfxStrideTable, &stride_tbl, 8) || stride_tbl < addr::kMinPtr) return false;

    struct Handle {
        std::int8_t pool_idx;
        std::uint8_t pad;
        std::int16_t slot_idx;
        std::uint32_t unique_id;
    };
    static_assert(sizeof(Handle) == 8);

    const auto same_p0 = [](const Vec3& a, const Vec3& b) -> bool {
        const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return (dx * dx + dy * dy + dz * dz) < 1e-6f;
    };

    const auto resolve_emitter = [&](std::uint64_t handle_off, std::uint64_t min_stride) -> std::uint64_t {
        Handle h{};
        if (!read(hc + handle_off, &h, sizeof h)) return 0;
        if (h.pool_idx < 0 || h.slot_idx < 0 || h.unique_id == 0) return 0;
        std::uint64_t pool_base = 0, pool_stride = 0;
        const std::uint64_t off = 8ull * static_cast<std::uint64_t>(h.pool_idx);
        if (!read(base_tbl + off, &pool_base, 8) || pool_base < addr::kMinPtr) return 0;
        if (!read(stride_tbl + off, &pool_stride, 8) || pool_stride < min_stride || pool_stride > 0x4000) return 0;
        const std::uint64_t emitter = pool_base + pool_stride * static_cast<std::uint64_t>(h.slot_idx);
        std::uint32_t live_id = 0;
        if (!read(emitter + addr::kEmitterUniqueId, &live_id, 4) || live_id != h.unique_id) return 0;
        return emitter;
    };

    bool any_shifted = false;

    // Handle 1 (+0x5e8): matrix at +0xe0, dirty bits 0x28 at +0x1ac.
    if (const std::uint64_t e1 = resolve_emitter(addr::kHookSightHandle, 0x1b0); e1 != 0) {
        std::array<float, 12> old_m{}, new_m{};
        if (read(e1 + addr::kEmitterMtx34, old_m.data(), sizeof old_m)) {
            const Vec3 old_p0{old_m[3], old_m[7], old_m[11]};
            const bool already = memo && memo->has_h1 && same_p0(old_p0, memo->h1_p0);
            if (!already && Finite3(old_p0)) {
                const Vec3 new_p0 = transform_p0(old_p0);
                if (RebuildBeamMatrix34(old_m, new_p0, new_m)) {
                    std::uint32_t flags = 0;
                    if (read(e1 + addr::kEmitterFlags, &flags, 4)) {
                        flags |= addr::kEmitterDirtyBits;
                        const bool ok1 = write(e1 + addr::kEmitterMtx34, new_m.data(), sizeof new_m);
                        const bool ok2 = write(e1 + addr::kEmitterFlags, &flags, sizeof flags);
                        if (ok1 && ok2) {
                            any_shifted = true;
                            if (memo) memo->has_h1 = true, memo->h1_p0 = new_p0;
                            if (report) {
                                report->h1_shifted = true;
                                report->old_p0 = old_p0;
                                report->new_p0 = new_p0;
                                report->beam_len = std::sqrt(new_m[1] * new_m[1] + new_m[5] * new_m[5] + new_m[9] * new_m[9]);
                            }
                        }
                    }
                }
            }
        }
    } else if (memo) {
        memo->has_h1 = false;
    }

    // Handle 2 (+0x5f0): matrix at +0x100, dirty bit 0x1000 at +0xb8 and +0xbc.
    if (const std::uint64_t e2 = resolve_emitter(addr::kHookSightHandle2, 0x130); e2 != 0) {
        std::array<float, 12> old_m{}, new_m{};
        if (read(e2 + addr::kEmitter2Mtx34, old_m.data(), sizeof old_m)) {
            const Vec3 old_p0{old_m[3], old_m[7], old_m[11]};
            const bool already = memo && memo->has_h2 && same_p0(old_p0, memo->h2_p0);
            if (!already && Finite3(old_p0)) {
                const Vec3 new_p0 = transform_p0(old_p0);
                if (RebuildBeamMatrix34(old_m, new_p0, new_m)) {
                    std::uint32_t fa = 0, fb = 0;
                    if (read(e2 + addr::kEmitter2FlagsA, &fa, 4) && read(e2 + addr::kEmitter2FlagsB, &fb, 4)) {
                        fa |= addr::kEmitter2DirtyBit;
                        fb |= addr::kEmitter2DirtyBit;
                        const bool ok1 = write(e2 + addr::kEmitter2Mtx34, new_m.data(), sizeof new_m);
                        const bool ok2 = write(e2 + addr::kEmitter2FlagsA, &fa, 4) && write(e2 + addr::kEmitter2FlagsB, &fb, 4);
                        if (ok1 && ok2) {
                            any_shifted = true;
                            if (memo) memo->has_h2 = true, memo->h2_p0 = new_p0;
                            if (report) {
                                report->h2_shifted = true;
                                if (!report->h1_shifted) {
                                    report->old_p0 = old_p0;
                                    report->new_p0 = new_p0;
                                    report->beam_len = std::sqrt(new_m[1] * new_m[1] + new_m[5] * new_m[5] + new_m[9] * new_m[9]);
                                }
                            }
                        }
                    }
                }
            }
        }
    } else if (memo) {
        memo->has_h2 = false;
    }

    return any_shifted;
}

struct ChainShiftMemo {
    std::array<Vec3, 2> last{};
    std::array<bool, 2> have{};
    void Forget() { have = {}; }
};

// Translates a live Shootable_Hook / Shootable_HookLong's chain base positions (entry+0xa0, shootable+0x208,
// written by ExecuteEquipmentUserUpdateHookshotShootableActorData from hidden Link's Weapon_L) by `delta`
// (her hand - hidden Link hand). Never touches shootable+0x6c0 (which is the wood latch hit surface normal!).
inline bool ShiftHookChainBase(const ReadFn& read, const WriteFn& write, const EntryInfo& e, const Vec3& delta,
                               ChainShiftMemo* memo = nullptr) {
    if (!read || !write || !Finite3(delta)) return false;
    const std::array<std::uint64_t, 2> targets{
        e.entry_addr >= addr::kMinPtr ? (e.entry_addr + addr::kEntryAimOrigin) : 0ull,
        e.shootable >= addr::kMinPtr ? (e.shootable + addr::kShootableEntry + addr::kEntryAimOrigin) : 0ull,
    };
    const auto same = [](const Vec3& a, const Vec3& b) -> bool {
        const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return (dx * dx + dy * dy + dz * dz) < 1e-6f;
    };
    bool any = false;
    for (std::size_t i = 0; i < targets.size(); ++i) {
        if (targets[i] < addr::kMinPtr) {
            if (memo) memo->have[i] = false;
            continue;
        }
        Vec3 pos{};
        if (!read(targets[i], pos.data(), sizeof pos) || !Finite3(pos)) continue;
        if (pos[0] == 0.0f && pos[1] == 0.0f && pos[2] == 0.0f) continue;
        if (memo && memo->have[i] && same(pos, memo->last[i])) continue;
        const Vec3 moved{pos[0] + delta[0], pos[1] + delta[1], pos[2] + delta[2]};
        if (!Finite3(moved)) continue;
        if (write(targets[i], moved.data(), sizeof moved)) {
            any = true;
            if (memo) memo->have[i] = true, memo->last[i] = moved;
        }
    }
    return any;
}

}  // namespace CoopLocalShotAim
