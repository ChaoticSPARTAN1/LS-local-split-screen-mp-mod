// SPDX-License-Identifier: GPL-3.0-or-later
// Local split (module-only): Routes P2's ExecutePlayerLockOnWait & ExecutePlayerLockOnMove camera reads to P2's AimCam
// on sead::MainThread (CoopCallers order 53), preventing LockOnTurn from spinning P2 toward P1's Camera Slot 0 when
// aiming Hookshot, Longshot, Bow, Slingshot, or Boomerang. Credit: ChaoticSPARTAN1.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>

#include "coop_local_hook_aim.h"
#include "coop_puppet.h"

namespace CoopLocalLockOnAim {

namespace addr {
inline constexpr std::uint64_t kActorParts = 0x270;
inline constexpr std::uint64_t kPartsAiHolder = 0x48;
inline constexpr std::uint64_t kAiHolderIdx = 0x10;
inline constexpr std::uint64_t kAiHolderSet = 0x28;
inline constexpr std::uint64_t kAiSetArray = 0x08;
inline constexpr std::uint64_t kAiEntryCtrl = 0x18;
inline constexpr std::uint64_t kAiCtrlOwnerWrap = 0x08;
inline constexpr std::uint64_t kAiOwnerActor = 0x1f0;
inline constexpr std::uint64_t kAiNodeCount = 0x60;
inline constexpr std::uint64_t kAiNodeArray = 0x68;
inline constexpr std::uint64_t kAiActiveCount = 0x90;
inline constexpr std::uint64_t kAiActiveArray = 0x98;
inline constexpr std::uint64_t kAiActiveStride = 0x10;
inline constexpr std::uint32_t kAiStateRunning = 3;

// Verified in OoT 1.1.1 (main_base = 0x80020000):
inline constexpr std::uint64_t kWaitVtable = 0x49c5108;     // ExecutePlayerLockOnWait vtable
inline constexpr std::uint64_t kWaitUpdate = 0x973150;      // ExecutePlayerLockOnWait::update (slot +0xf0)
inline constexpr std::uint64_t kMoveVtable = 0x49c4fb8;     // ExecutePlayerLockOnMove vtable
inline constexpr std::uint64_t kMoveUpdate = 0x9366b0;      // ExecutePlayerLockOnMove::update (slot +0xf0)
inline constexpr std::uint64_t kRetFn = 0x2ff0180;          // 1-instruction ret
inline constexpr std::size_t kVtableSlots = 40;             // 320 bytes (>= +0x100)
inline constexpr std::size_t kUpdateSlot = 30;              // +0xf0

// CameraSlotManager -> active LookAtCamera (main+0x4c7e888 -> +0x248 -> +0x08):
// +0x28..+0x34 = -camForward, +0x38..+0x44 = camEye.
inline constexpr std::uint64_t kCamSlotMgrGot = 0x4c7e888;
inline constexpr std::uint64_t kCamActiveWrap = 0x248;
inline constexpr std::uint64_t kCamLookAt = 0x08;
inline constexpr std::uint64_t kCamNegFwd = 0x28;           // 32-byte save/restore window (+0x28..+0x48)

inline constexpr std::uint64_t kMinPtr = 0x1000000ull;
inline constexpr std::uint32_t kMaxNodes = 2048;
inline constexpr std::uint32_t kMaxActive = 128;
}  // namespace addr

using ReadFn = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;
using WriteFn = std::function<bool(std::uint64_t address, const void* in, std::size_t size)>;

inline bool AllowedFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_LOCKON_AIM")) {
    if (value != nullptr && (std::strcmp(value, "0") == 0 || std::strcmp(value, "off") == 0)) return false;
    return true;
}

inline std::uint64_t ResolveSlot0LookAt(const ReadFn& read, std::uint64_t main_base) {
    std::uint64_t got_ptr = 0, mgr = 0, wrap = 0, cam = 0;
    if (!read(main_base + addr::kCamSlotMgrGot, &got_ptr, 8) || got_ptr < addr::kMinPtr) return 0;
    if (!read(got_ptr, &mgr, 8) || mgr < addr::kMinPtr) return 0;
    if (!read(mgr + addr::kCamActiveWrap, &wrap, 8) || wrap < addr::kMinPtr) return 0;
    if (!read(wrap + addr::kCamLookAt, &cam, 8) || cam < addr::kMinPtr) return 0;
    return cam;
}

struct AiPair {
    std::uint64_t outer = 0;
    std::uint64_t inner = 0;
};

inline AiPair ResolveAiPair(const ReadFn& read, std::uint64_t actor) {
    if (!read || actor < addr::kMinPtr) return {};
    std::uint64_t parts = 0, holder = 0, set = 0, arr = 0;
    std::uint32_t set_cnt = 0;
    if (!read(actor + addr::kActorParts, &parts, 8) || parts < addr::kMinPtr) return {};
    if (!read(parts + addr::kPartsAiHolder, &holder, 8) || holder < addr::kMinPtr) return {};
    if (!read(holder + addr::kAiHolderSet, &set, 8) || set < addr::kMinPtr) return {};
    if (!read(set + addr::kAiSetArray, &arr, 8) || arr < addr::kMinPtr) return {};
    read(set, &set_cnt, 4);
    if (set_cnt == 0 || set_cnt > 64) set_cnt = 16;

    const auto check_idx = [&](std::int32_t idx) -> AiPair {
        if (idx < 0 || idx >= 64) return {};
        std::uint64_t entry = 0, outer = 0, inner = 0, ow = 0, owner = 0;
        if (!read(arr + 8ull * static_cast<std::uint64_t>(idx), &entry, 8) || entry < addr::kMinPtr) return {};
        if (!read(entry + addr::kAiEntryCtrl, &outer, 8) || outer < addr::kMinPtr) return {};
        if (!read(outer + addr::kAiCtrlOwnerWrap, &inner, 8) || inner < addr::kMinPtr) return {};
        // Real OoT 1.1.1 (0x800e9878 / 0x800e98fc): inner = [outer + 0x08], owner = [[inner + 0x08] + 0x1f0].
        if (read(inner + addr::kAiCtrlOwnerWrap, &ow, 8) && ow >= addr::kMinPtr &&
            read(ow + addr::kAiOwnerActor, &owner, 8) && owner == actor) {
            return {outer, inner};
        }
        // Fallback (flat mock / direct inner): owner = [inner + 0x1f0].
        if (read(inner + addr::kAiOwnerActor, &owner, 8) && owner == actor) {
            return {outer, outer};
        }
        return {};
    };

    std::int32_t idx10 = -1, idx1c = -1;
    if (read(holder + addr::kAiHolderIdx, &idx10, 4)) {
        if (const AiPair p = check_idx(idx10); p.inner != 0) return p;
    }
    if (read(holder + 0x1cull, &idx1c, 4) && idx1c != idx10) {
        if (const AiPair p = check_idx(idx1c); p.inner != 0) return p;
    }
    for (std::uint32_t i = 0; i < set_cnt; ++i) {
        if (static_cast<std::int32_t>(i) == idx10 || static_cast<std::int32_t>(i) == idx1c) continue;
        if (const AiPair p = check_idx(static_cast<std::int32_t>(i)); p.inner != 0) return p;
    }
    return {};
}

inline std::uint64_t ResolveAiController(const ReadFn& read, std::uint64_t actor) {
    return ResolveAiPair(read, actor).inner;
}

inline bool CloneVtable(const ReadFn& read, const WriteFn& write, std::uint64_t main_base,
                        std::uint64_t real_vt_off, std::uint64_t expected_update_off, std::uint64_t dst) {
    std::array<std::uint64_t, addr::kVtableSlots> tbl{};
    if (!read(main_base + real_vt_off, tbl.data(), sizeof tbl)) return false;
    if (tbl[addr::kUpdateSlot] != main_base + expected_update_off) return false;
    tbl[addr::kUpdateSlot] = main_base + addr::kRetFn;
    return write(dst, tbl.data(), sizeof tbl);
}

class Runner {
public:
    explicit Runner(bool on = AllowedFrom()) : on_(on) {}

    // `seat_aiming`: per-seat bool (seats 0..2 = P2..P4) whether that seat is actively aiming with AimCam.
    std::optional<CoopPuppet::Call> Step(std::uint64_t main_base, const CoopLocalHookAim::Seats& seats,
                                         const std::array<bool, 3>& seat_aiming, std::int64_t now_ms,
                                         const ReadFn& read, const WriteFn& write, bool after_call,
                                         std::uint64_t call_result, std::string* log_out = nullptr) {
        if (!on_ || main_base == 0 || !read || !write) return std::nullopt;
        const std::uint64_t real_wait = main_base + addr::kWaitVtable;
        const std::uint64_t real_move = main_base + addr::kMoveVtable;

        if (after_call) {
            if (phase_ == Phase::alloc_vt) {
                phase_ = Phase::idle;
                const std::uint64_t w_dst = call_result;
                const std::uint64_t m_dst = call_result + addr::kVtableSlots * 8ull;
                const std::uint64_t c_dst = call_result + addr::kVtableSlots * 16ull;
                const std::uint64_t p_dst = c_dst + 32ull;
                std::array<std::uint32_t, 8> ctx{};
                const float dt = 1.0f / 30.0f;
                std::memcpy(&ctx[2], &dt, sizeof dt);  // [ctx + 0x08] = dt
                if (call_result >= addr::kMinPtr &&
                    CloneVtable(read, write, main_base, addr::kWaitVtable, addr::kWaitUpdate, w_dst) &&
                    CloneVtable(read, write, main_base, addr::kMoveVtable, addr::kMoveUpdate, m_dst) &&
                    write(c_dst, ctx.data(), sizeof ctx)) {
                    fake_wait_vt_ = w_dst;
                    fake_move_vt_ = m_dst;
                    ctx_buf_ = c_dst;
                    proxy_buf_ = p_dst;
                    if (log_out) *log_out = "lockon aim: cloned LockOnWait/Move vtables ready";
                } else {
                    alloc_failed_ = true;
                    if (log_out) *log_out = "lockon aim: vtable clone failed, leaving game default";
                }
                return std::nullopt;
            }
            if (phase_ == Phase::call_update) {
                if (saved_cam_addr_ != 0) {
                    write(saved_cam_addr_ + addr::kCamNegFwd, saved_cam_.data(), sizeof saved_cam_);
                    saved_cam_addr_ = 0;
                }
                phase_ = Phase::idle;
                // Fall through to finish any remaining seats/nodes on this frame.
            } else {
                return std::nullopt;
            }
        } else {
            if (saved_cam_addr_ != 0) {
                write(saved_cam_addr_ + addr::kCamNegFwd, saved_cam_.data(), sizeof saved_cam_);
                saved_cam_addr_ = 0;
            }
            next_seat_ = 0;
            phase_ = Phase::idle;
        }

        if (alloc_failed_) return std::nullopt;

        while (next_seat_ < seats.size()) {
            const std::size_t idx = next_seat_++;
            const std::uint64_t actor = seats[idx].first;
            const CoopLocalHookAim::Look& her = seats[idx].second;
            const bool want = seat_aiming[idx] && actor >= addr::kMinPtr &&
                              her.Fresh(static_cast<std::uint64_t>(now_ms));

            auto& sp = patched_[idx];
            const auto unpatch = [&]() {
                if (sp.count == 0) return;
                if (actor != 0 && actor == sp.actor && fake_wait_vt_ != 0) {
                    for (std::size_t k = 0; k < sp.count; ++k) {
                        std::uint64_t vt = 0;
                        const std::uint64_t fvt = sp.is_move[k] ? fake_move_vt_ : fake_wait_vt_;
                        const std::uint64_t rvt = sp.is_move[k] ? real_move : real_wait;
                        if (read(sp.nodes[k], &vt, 8) && vt == fvt) write(sp.nodes[k], &rvt, 8);
                    }
                }
                sp = SeatPatch{};
            };

            if (sp.count > 0 && (sp.actor != actor || !want)) unpatch();
            if (!want) continue;

            const AiPair ai = ResolveAiPair(read, actor);
            const std::uint64_t ctrl = ai.inner;
            if (ctrl == 0) continue;

            if (fake_wait_vt_ == 0) {
                phase_ = Phase::alloc_vt;
                CoopPuppet::Call c;
                c.function = main_base + CoopPuppet::addr::kMalloc;
                c.x[0] = addr::kVtableSlots * 16ull + 96ull;   // 2 vtables + 32B ctx + 64B audio proxy Matrix34f
                return c;
            }

            // Discover & patch ONLY P2's ExecutePlayerLockOnWait / ExecutePlayerLockOnMove nodes once per aim session.
            std::uint32_t ncnt = 0;
            std::uint64_t narr = 0;
            if (!read(ctrl + addr::kAiNodeCount, &ncnt, 4) || ncnt == 0 || ncnt > addr::kMaxNodes) continue;
            if (!read(ctrl + addr::kAiNodeArray, &narr, 8) || narr < addr::kMinPtr) continue;
            if (sp.count == 0) {
                sp.actor = actor;
                for (std::uint32_t i = 0; i < ncnt && sp.count < sp.nodes.size(); ++i) {
                    std::uint64_t node = 0, vt = 0;
                    if (!read(narr + 8ull * i, &node, 8) || node < addr::kMinPtr) continue;
                    if (!read(node, &vt, 8)) continue;
                    if (vt == real_wait || vt == fake_wait_vt_) {
                        if (vt == real_wait && !write(node, &fake_wait_vt_, 8)) continue;
                        sp.nodes[sp.count] = node;
                        sp.is_move[sp.count] = false;
                        ++sp.count;
                    } else if (vt == real_move || vt == fake_move_vt_) {
                        if (vt == real_move && !write(node, &fake_move_vt_, 8)) continue;
                        sp.nodes[sp.count] = node;
                        sp.is_move[sp.count] = true;
                        ++sp.count;
                    }
                }
            }
            if (sp.count == 0) continue;

            // Find if any patched LockOnWait/Move node is currently active:
            // Primary (real OoT 1.1.1, 0x800e981c..0x800e988c): active index table at [ctrl_inner + 0x10].
            std::uint64_t run_node = 0;
            bool run_is_move = false;
            const auto match_patched = [&](std::uint64_t cand) {
                for (std::size_t k = 0; k < sp.count; ++k) {
                    if (sp.nodes[k] == cand) {
                        run_node = cand;
                        run_is_move = sp.is_move[k];
                        return true;
                    }
                }
                return false;
            };
            if (ai.outer != ai.inner) {
                std::uint64_t tbl = 0, st_arr = 0, idx_base = 0;
                std::uint16_t st_idx = 0;
                if (read(ctrl + 0x10ull, &tbl, 8) && tbl >= addr::kMinPtr &&
                    read(ai.outer + 0x1cull, &st_idx, 2) &&
                    read(tbl + 0x48ull, &st_arr, 8) && st_arr >= addr::kMinPtr &&
                    read(tbl + 0x10ull, &idx_base, 8) && idx_base >= addr::kMinPtr) {
                    std::int32_t st_off = 0;
                    if (read(st_arr + static_cast<std::uint64_t>(st_idx) * 0x3cull + 0x14ull, &st_off, 4)) {
                        const std::uint64_t x22 = static_cast<std::uint64_t>(static_cast<std::int64_t>(idx_base) + st_off);
                        std::uint8_t ac = 0, astart = 0;
                        if (x22 >= addr::kMinPtr && read(x22 + 0x94ull, &ac, 1) && read(x22 + 0x95ull, &astart, 1) && ac > 0) {
                            const std::uint64_t x25 = x22 + 0xa4ull;
                            for (std::uint32_t i = 0; i < ac && run_node == 0; ++i) {
                                std::int32_t sidx = -1;
                                std::uint16_t nidx = 0xffff;
                                std::uint64_t cand = 0;
                                if (!read(x25 + 4ull * (static_cast<std::uint64_t>(astart) + i), &sidx, 4) || sidx < 0) continue;
                                if (!read(idx_base + 2ull * static_cast<std::uint64_t>(sidx), &nidx, 2) || nidx >= ncnt) continue;
                                if (read(narr + 8ull * nidx, &cand, 8) && cand >= addr::kMinPtr) match_patched(cand);
                            }
                        }
                    }
                }
            }
            // Secondary (legacy / unit-test ActiveSlot array at ctrl + 0x90/+0x98).
            if (run_node == 0) {
                std::uint32_t acnt = 0;
                std::uint64_t aarr = 0;
                if (read(ctrl + addr::kAiActiveCount, &acnt, 4) && acnt > 0 && acnt <= addr::kMaxActive &&
                    read(ctrl + addr::kAiActiveArray, &aarr, 8) && aarr >= addr::kMinPtr) {
                    for (std::uint32_t i = 0; i < acnt && run_node == 0; ++i) {
                        std::uint64_t anode = 0;
                        std::uint32_t astate = 0;
                        if (!read(aarr + addr::kAiActiveStride * i, &anode, 8)) continue;
                        if (!read(aarr + addr::kAiActiveStride * i + 8, &astate, 4)) continue;
                        if (astate == addr::kAiStateRunning) match_patched(anode);
                    }
                }
            }
            if (run_node == 0) continue;

            // Compute P2's normalized -forward & eye and swap into slot0_cam + 0x28..0x48 for this single call.
            const float dx = her.target[0] - her.eye[0];
            const float dy = her.target[1] - her.eye[1];
            const float dz = her.target[2] - her.eye[2];
            const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (!std::isfinite(len) || !(len > 1e-4f)) continue;

            const std::uint64_t cam_addr = ResolveSlot0LookAt(read, main_base);
            if (cam_addr == 0) continue;
            if (!read(cam_addr + addr::kCamNegFwd, saved_cam_.data(), sizeof saved_cam_)) continue;

            std::array<float, 8> patched_cam = saved_cam_;
            patched_cam[0] = -dx / len;
            patched_cam[1] = -dy / len;
            patched_cam[2] = -dz / len;
            // [3] = pad/preserved
            patched_cam[4] = her.eye[0];
            patched_cam[5] = her.eye[1];
            patched_cam[6] = her.eye[2];
            if (!write(cam_addr + addr::kCamNegFwd, patched_cam.data(), sizeof patched_cam)) continue;

            saved_cam_addr_ = cam_addr;
            phase_ = Phase::call_update;
            ++routed_count_;
            if (routed_count_ == 1 && log_out) {
                *log_out = "lockon aim: routing P" + std::to_string(idx + 2) +
                           " LockOnTurn/Move to her AimCam (independent of P1 camera)";
            }
            CoopPuppet::Call c;
            c.function = main_base + (run_is_move ? addr::kMoveUpdate : addr::kWaitUpdate);
            c.x[0] = run_node;
            c.x[1] = ctx_buf_;
            return c;
        }
        return std::nullopt;
    }

    bool Active() const {
        if (saved_cam_addr_ != 0 || phase_ != Phase::idle) return true;
        for (const auto& s : patched_)
            if (s.count > 0) return true;
        return false;
    }
    std::uint64_t RoutedCount() const { return routed_count_; }
    std::uint64_t ProxyBuf() const { return proxy_buf_; }

private:
    enum class Phase : std::uint8_t { idle, alloc_vt, call_update };
    struct SeatPatch {
        std::uint64_t actor = 0;
        std::array<std::uint64_t, 8> nodes{};
        std::array<bool, 8> is_move{};
        std::size_t count = 0;
    };

    bool on_ = true;
    bool alloc_failed_ = false;
    Phase phase_ = Phase::idle;
    std::size_t next_seat_ = 0;
    std::uint64_t fake_wait_vt_ = 0;
    std::uint64_t fake_move_vt_ = 0;
    std::uint64_t ctx_buf_ = 0;
    std::uint64_t proxy_buf_ = 0;
    std::uint64_t saved_cam_addr_ = 0;
    std::array<float, 8> saved_cam_{};
    std::array<SeatPatch, 3> patched_{};
    std::uint64_t routed_count_ = 0;
};

inline Runner& TheRunner() {
    static Runner r;
    return r;
}

}  // namespace CoopLocalLockOnAim
