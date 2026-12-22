// SPDX-License-Identifier: GPL-3.0-or-later
// Local split (ledger B110, module-only): Adult Saria's Hookshot / Longshot aim raycast fix.
// In Longshot v3.1, Player_Adult computes its Hookshot/Longshot aim hit via virtual DetectorAimHitInfo::detect
// (main+0x2fec340, vtable main+0x4b6b440 slot +0x40), looked up in PerimeterAnalyserComponent (parts+0x338) under
// hash 0xfddbd693, which reads camera slot 0 (P1's PlayerCamera) and writes ShooterComponent+0x30 via f_80629fa0.
//
// How this fixes B110 with zero exe rebuild and zero worker-thread races (runs via CoopCallers on sead::MainThread,
// between parallel actor-calc jobs):
//   1. Allocates one 72-byte cloned DetectorAimHitInfo vtable (kMalloc) where ONLY slot +0x40 is replaced by
//      main+0x2ff0180 (1-instruction ret). Real destructors (+0x00, +0x08) stay intact.
//   2. While an extra seat is aiming Hookshot/Longshot (PlayerComponent+0x22 bit 0x20) with a fresh aim camera on
//      CoopLocalHookAimGame::TheBoard():
//      - Patches ONLY that extra seat's DetectorHookshotAimInfo vptr -> cloned vtable (so worker threads don't
//        overwrite D with P1's camera ray).
//      - Temporarily writes Saria's (eye, target) into camera slot 0 (after verifying slot 0 matches P1's GameView),
//        calls main+0x2fec340(D), immediately restores slot 0 in after_call, then calls main+0x609fa0(pcomp) so
//        ShooterComponent+0x30 gets her fresh hit result on the exact same frame.
//   3. When not aiming / seat changes: restores D->vptr back to main+0x4b6b440.
// Off-switch: LICHII_COOP_LOCAL_HOOK_DETECT=0 (also respects LICHII_COOP_LOCAL_HOOK_AIM=0). Credit: ChaoticSPARTAN1.
#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>

#include "coop_local_hook_aim.h"
#include "coop_puppet.h"

namespace CoopLocalHookDetect {

namespace addr {
inline constexpr std::uint64_t kActorParts = 0x270;
inline constexpr std::uint64_t kPartsPa = 0x338;            // PerimeterAnalyserComponent*
inline constexpr std::uint64_t kPartsPlayerComp = 0x358;    // PlayerComponent*
inline constexpr std::uint64_t kPaEntries = 0x20;           // open-addressed table: {u32 hash, u32 pad, u64 ptr}
inline constexpr std::uint64_t kPaCap = 0x2c;               // u32 capacity (power of 2)
inline constexpr std::uint32_t kHookDetectorHash = 0xfddbd693u;
inline constexpr std::uint64_t kPlayerCompAimByte = 0x22;   // u8, bit 0x20 = aiming Hookshot/Longshot
inline constexpr std::uint8_t kAimBit = 0x20;

// main_base = 0x80020000 offsets verified in Game-Longshot-v31/image.bin and Coop-v3/rc3.0.2/data/game/longshot.
inline constexpr std::uint64_t kVtable = 0x4b6b440;         // 0x84b8b440 (9 qwords = 72 bytes)
inline constexpr std::size_t kVtableSlots = 9;
inline constexpr std::size_t kDetectSlot = 8;               // +0x40
inline constexpr std::uint64_t kDetectFn = 0x2fec340;       // 0x8300c340 DetectorAimHitInfo::detect
inline constexpr std::uint64_t kRetFn = 0x2ff0180;          // 0x83010180 1-instruction ret
inline constexpr std::uint64_t kUpdateFn = 0x609fa0;        // 0x80629fa0 copies D -> ShooterComponent+0x30
inline constexpr std::uint32_t kMaxPaCap = 512;
}  // namespace addr

using ReadFn = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;
using WriteFn = std::function<bool(std::uint64_t address, const void* in, std::size_t size)>;

inline bool AllowedFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_HOOK_DETECT"),
                        const char* aim = std::getenv("LICHII_COOP_LOCAL_HOOK_AIM")) {
    if (value != nullptr && (std::strcmp(value, "0") == 0 || std::strcmp(value, "off") == 0)) return false;
    if (aim != nullptr && (std::strcmp(aim, "0") == 0 || std::strcmp(aim, "off") == 0)) return false;
    return true;
}

struct Lookup {
    std::uint64_t pcomp = 0;
    std::uint64_t detector = 0;
    bool aiming = false;
};

// Resolves PlayerComponent + DetectorHookshotAimInfo (PA hash 0xfddbd693) for an actor.
inline Lookup FindDetector(const ReadFn& read, std::uint64_t actor, std::uint64_t real_vtable,
                           std::uint64_t fake_vtable) {
    Lookup out;
    if (!read || actor == 0) return out;
    std::uint64_t parts = 0, pcomp = 0, pa = 0;
    if (!read(actor + addr::kActorParts, &parts, 8) || parts == 0) return out;
    if (!read(parts + addr::kPartsPlayerComp, &pcomp, 8) || pcomp == 0) return out;
    if (!read(parts + addr::kPartsPa, &pa, 8) || pa == 0) return out;
    std::uint64_t entries = 0;
    std::uint32_t cap = 0;
    if (!read(pa + addr::kPaEntries, &entries, 8) || entries == 0) return out;
    if (!read(pa + addr::kPaCap, &cap, 4) || cap == 0 || cap > addr::kMaxPaCap) return out;
    std::uint64_t det = 0;
    for (std::uint32_t i = 0; i < cap; i++) {
        std::uint32_t h = 0;
        if (!read(entries + 16ull * i, &h, 4)) break;
        if (h == addr::kHookDetectorHash) {
            if (!read(entries + 16ull * i + 8, &det, 8)) return out;
            break;
        }
    }
    if (det == 0) return out;
    std::uint64_t vt = 0;
    if (!read(det, &vt, 8)) return out;
    if (vt != real_vtable && (fake_vtable == 0 || vt != fake_vtable)) return out;
    std::uint8_t aim_b = 0;
    if (!read(pcomp + addr::kPlayerCompAimByte, &aim_b, 1)) return out;
    out.pcomp = pcomp;
    out.detector = det;
    out.aiming = (aim_b & addr::kAimBit) != 0;
    return out;
}

// Clones DetectorAimHitInfo's 9-slot vtable into `dst`, replacing only slot +0x40 with `ret_fn`.
inline bool BuildFakeVtable(const ReadFn& read, const WriteFn& write, std::uint64_t main_base, std::uint64_t dst) {
    if (!read || !write || main_base == 0 || dst == 0) return false;
    std::array<std::uint64_t, addr::kVtableSlots> tbl{};
    if (!read(main_base + addr::kVtable, tbl.data(), sizeof tbl)) return false;
    // Sanity check: slot +0x40 must be DetectorAimHitInfo::detect (main + kDetectFn).
    if (tbl[addr::kDetectSlot] != main_base + addr::kDetectFn) return false;
    tbl[addr::kDetectSlot] = main_base + addr::kRetFn;
    return write(dst, tbl.data(), sizeof tbl);
}

// State machine stepped on sead::MainThread via CoopCallers (order 55).
class Runner {
public:
    explicit Runner(bool on = AllowedFrom()) : on_(on) {}

    std::optional<CoopPuppet::Call> Step(std::uint64_t main_base, const CoopLocalHookAim::Seats& seats,
                                         const CoopLocalHookAim::Look& game_view, std::int64_t now_ms,
                                         const ReadFn& read, const WriteFn& write, bool after_call,
                                         std::uint64_t call_result, std::string* log_out = nullptr) {
        if (!on_ || main_base == 0 || !read || !write) return std::nullopt;
        const std::uint64_t real_vt = main_base + addr::kVtable;

        // 1. Handle completion of a call we just issued this frame.
        if (after_call) {
            if (phase_ == Phase::alloc_vt) {
                phase_ = Phase::idle;
                if (call_result != 0 && BuildFakeVtable(read, write, main_base, call_result)) {
                    fake_vtable_ = call_result;
                    if (log_out) *log_out = "hook detect (B110): cloned DetectorAimHitInfo vtable ready";
                } else {
                    alloc_failed_ = true;
                    if (log_out) *log_out = "hook detect (B110): vtable clone failed, leaving game default";
                }
                return std::nullopt;
            }
            if (phase_ == Phase::detect) {
                // Immediately restore slot-0 camera to P1's saved (eye, look).
                if (saved_part_ != 0) {
                    write(saved_part_ + CoopLocalHookAim::addr::kCamEye, saved_cam_.data(), sizeof saved_cam_);
                    saved_part_ = 0;
                }
                const std::uint64_t pcomp = pending_pcomp_;
                pending_pcomp_ = 0;
                phase_ = Phase::update;
                // Copy D's freshly-computed result into ShooterComponent+0x30 on the exact same frame.
                if (pcomp != 0) {
                    CoopPuppet::Call c;
                    c.function = main_base + addr::kUpdateFn;
                    c.x[0] = pcomp;
                    return c;
                }
                phase_ = Phase::idle;
                return std::nullopt;
            }
            if (phase_ == Phase::update) {
                phase_ = Phase::idle;
                // Continue scanning any remaining seats (3P/4P) on the same frame.
            } else {
                return std::nullopt;
            }
        } else {
            // Defensively restore slot-0 camera if a prior frame's detect call never delivered after_call.
            if (saved_part_ != 0) {
                write(saved_part_ + CoopLocalHookAim::addr::kCamEye, saved_cam_.data(), sizeof saved_cam_);
                saved_part_ = 0;
            }
            pending_pcomp_ = 0;
            next_seat_ = 0;
            phase_ = Phase::idle;
        }

        if (alloc_failed_) return std::nullopt;

        // 2. Scan extra seats 1..3.
        while (next_seat_ < seats.size()) {
            const std::size_t idx = next_seat_++;
            const std::uint64_t actor = seats[idx].first;
            const CoopLocalHookAim::Look& her = seats[idx].second;
            const Lookup lk = FindDetector(read, actor, real_vt, fake_vtable_);

            const auto unpatch = [&](std::size_t i) {
                if (patched_[i] == 0) return;
                // Only dereference/restore while the same live actor owns that detector (never touch freed memory).
                if (actor != 0 && actor == patched_actor_[i] && fake_vtable_ != 0) {
                    std::uint64_t cur_vt = 0;
                    if (read(patched_[i], &cur_vt, 8) && cur_vt == fake_vtable_) write(patched_[i], &real_vt, 8);
                }
                patched_[i] = 0;
                patched_actor_[i] = 0;
            };

            // Restore previously patched detector if seat stopped aiming or actor changed.
            if (patched_[idx] != 0 && (patched_actor_[idx] != actor || patched_[idx] != lk.detector || !lk.aiming))
                unpatch(idx);

            if (!lk.aiming || lk.detector == 0 || !her.Fresh(static_cast<std::uint64_t>(now_ms))) continue;

            // Validate slot-0 camera and P1's GameView BEFORE patching detector vptr so a mismatch fails safe.
            if (!game_view.Fresh(static_cast<std::uint64_t>(now_ms))) {
                unpatch(idx);
                continue;
            }
            const CoopLocalHookAim::SlotCam slot0 = CoopLocalHookAim::ReadSlotCam(read, main_base, 0);
            if (!slot0.ok || slot0.part == 0) {
                unpatch(idx);
                continue;
            }
            const CoopLocalHookAim::Match m =
                CoopLocalHookAim::SlotMatchesView(slot0, game_view, CoopLocalHookAim::TheSwitches().match_deg);
            if (!m.yes) {
                unpatch(idx);
                continue;
            }

            // Lazy one-time guest vtable allocation on first Hookshot/Longshot aim.
            if (fake_vtable_ == 0) {
                phase_ = Phase::alloc_vt;
                CoopPuppet::Call c;
                c.function = main_base + CoopPuppet::addr::kMalloc;
                c.x[0] = addr::kVtableSlots * sizeof(std::uint64_t);
                return c;
            }

            // Patch ONLY this extra seat's detector vptr so worker threads won't overwrite D with P1's ray.
            if (patched_[idx] != lk.detector) {
                if (!write(lk.detector, &fake_vtable_, 8)) continue;
                patched_[idx] = lk.detector;
                patched_actor_[idx] = actor;
            }

            // Save slot-0 (eye, look), write Saria's (eye, target), invoke detect(D).
            if (!read(slot0.part + CoopLocalHookAim::addr::kCamEye, saved_cam_.data(), sizeof saved_cam_)) continue;
            std::array<float, 6> her_cam{her.eye[0], her.eye[1], her.eye[2], her.target[0], her.target[1], her.target[2]};
            if (!write(slot0.part + CoopLocalHookAim::addr::kCamEye, her_cam.data(), sizeof her_cam)) continue;

            saved_part_ = slot0.part;
            pending_pcomp_ = lk.pcomp;
            phase_ = Phase::detect;
            detect_count_++;
            if (detect_count_ == 1 && log_out)
                *log_out = "hook detect (B110): active for player " + std::to_string(idx + 2) +
                           " (DetectorAimHitInfo::detect routed to her aim camera)";
            CoopPuppet::Call c;
            c.function = main_base + addr::kDetectFn;
            c.x[0] = lk.detector;
            return c;
        }
        return std::nullopt;
    }

    bool Active() const {
        if (saved_part_ != 0 || phase_ != Phase::idle) return true;
        for (std::uint64_t p : patched_)
            if (p != 0) return true;
        return false;
    }
    std::uint64_t DetectCount() const { return detect_count_; }
    std::uint64_t FakeVtable() const { return fake_vtable_; }

private:
    enum class Phase : std::uint8_t { idle, alloc_vt, detect, update };
    bool on_ = true;
    bool alloc_failed_ = false;
    Phase phase_ = Phase::idle;
    std::size_t next_seat_ = 0;
    std::uint64_t fake_vtable_ = 0;
    std::uint64_t saved_part_ = 0;
    std::uint64_t pending_pcomp_ = 0;
    std::array<float, 6> saved_cam_{};
    std::array<std::uint64_t, 3> patched_{};
    std::array<std::uint64_t, 3> patched_actor_{};
    std::uint64_t detect_count_ = 0;
};

inline Runner& TheRunner() {
    static Runner r;
    return r;
}

}  // namespace CoopLocalHookDetect
