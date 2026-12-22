// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op (split screen): per-seat rising/falling button-edge rescue at PlayerController::calc
// (patch 0024 Site 0 LinkButtons -> Site 1 LinkSticks). Credit: ChaoticSPARTAN1.
//
// Why this exists (verified live in last-run-log-coop-split.txt #99/#100 f=7943->7944 and
// #107/#108 f=7981->7982):
// - sead::ControllerMgr::calc() (0x8038a140 -> ControllerBase::calc 0x8038a220) updates each
//   controller's mHold (+0x114) and writes 1-frame pulses mTrig = newHold & ~oldHold (+0x8) and
//   mRelease = oldHold & ~newHold (+0xc).
// - When Player 1 and Player 2 press buttons near the same time in split screen, ControllerMgr::calc()
//   can advance to the next tick after one player's PlayerController::calc (Site 0) has read its
//   controller but BEFORE the other player's Site 0 reads its controller. The second player's Site 0
//   then sees mHold transition 0 -> bit with mTrig == 0, silently dropping that button press across
//   EVERY action button (Jump X, Action A, Sword B, Item Y, ZL, ZR, L, R, D-Pad).
//
// How this fixes it for ALL seats (P1..P4) and ALL buttons with zero double-triggers:
// - Each seat independently remembers the mHold (+0x114) word last seen by its OWN Site 0 read.
// - At Site 0 (AFTER any P2 bit-strippers so intentionally stripped bits stay 0):
//     missed_trig = (hold & ~prev_hold) & ~trig
//     missed_rel  = (prev_hold & ~hold) & ~rel
//   If non-zero, those exact missed bits are OR'd into +0x8 / +0xc for this PlayerController::calc
//   call and cleared back out at Site 1 (strict LIFO before P2 bit-strippers restore).
// - Re-primes silently (injects nothing) on first call, controller pointer change (Quick Swap / idle),
//   NotifySkipped (Quick Swap / Talk hold), or >250 ms gap (pause menu / scene load).
// - Off-switch: LICHII_COOP_EDGE_RESCUE=0.
// Plain C++ only (no emulator dependency): tests/lichii/local_edge_rescue_test.cpp.
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#include "coop_local_input.h"

namespace CoopLocalEdgeRescue {

inline constexpr int kSeats = CoopLocalInput::kMostExtra + 1;  // 0 = P1, 1..3 = P2..P4
inline constexpr std::uint64_t kGapMs = 250;                   // re-prime after pause/load gaps

namespace addr {
inline constexpr std::uint64_t kMinPtr = 0x1000000ull;
inline constexpr std::uint64_t kComponentActor = 0x18ull;
inline constexpr std::uint64_t kCtlTrig = 0x8ull;
inline constexpr std::uint64_t kCtlRel = 0xcull;
inline constexpr std::uint64_t kCtlHold = 0x114ull;
}  // namespace addr

inline bool EnabledFrom(const char* v) {
    return v == nullptr || (std::strcmp(v, "0") != 0 && std::strcmp(v, "off") != 0);
}

inline bool Enabled() {
    static const bool on = EnabledFrom(std::getenv("LICHII_COOP_EDGE_RESCUE"));
    return on;
}

inline std::uint64_t NowMs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

struct Result {
    std::uint32_t rescued_trig = 0;
    std::uint32_t rescued_rel = 0;
    bool restored = false;
};

class Rescuer {
public:
    explicit Rescuer(bool on = true) : on_(on) {}

    bool On() const { return on_; }

    // Call when a seat's Site 0 is bypassed (e.g., Quick Swap / Talk idle hold) so the next live read re-primes.
    void NotifySkipped(int seat) {
        if (!on_ || seat < 0 || seat >= kSeats) return;
        Slot& s = slots_[static_cast<std::size_t>(seat)];
        std::lock_guard lock(s.mutex);
        s.primed = false;
        s.active_ctl = 0;
        s.added_trig = 0;
        s.added_rel = 0;
    }

    void Reset() {
        for (int i = 0; i < kSeats; ++i) NotifySkipped(i);
    }

    // Patch 0024 Link sites (any game thread).
    // - site 0 (LinkButtons): call AFTER P2 bit-strippers (GuardLink, HotkeyP2, UnequipPad).
    // - site 1 (LinkSticks):  call BEFORE P2 bit-strippers restore (strict LIFO).
    // `seat`: 0 for P1, 1..3 for P2..P4. `chosen`: final controller passed to PlayerController::calc.
    // `first`: original controller 0 loaded by the game (extra seats never mutate `first`).
    template <typename R, typename W>
    Result OnLinkRead(int site, int seat, std::uint64_t chosen, std::uint64_t first, std::uint64_t now_ms, R&& read,
                      W&& write) {
        Result out{};
        if (!on_ || seat < 0 || seat >= kSeats || (site != 0 && site != 1)) return out;
        Slot& s = slots_[static_cast<std::size_t>(seat)];
        std::lock_guard lock(s.mutex);

        if (site == 1) {
            if (s.active_ctl != 0) {
                if (s.added_trig != 0) {
                    std::uint32_t w = 0;
                    if (read(s.active_ctl + addr::kCtlTrig, &w, sizeof(w))) {
                        const std::uint32_t clean = w & ~s.added_trig;
                        write(s.active_ctl + addr::kCtlTrig, &clean, sizeof(clean));
                    }
                }
                if (s.added_rel != 0) {
                    std::uint32_t w = 0;
                    if (read(s.active_ctl + addr::kCtlRel, &w, sizeof(w))) {
                        const std::uint32_t clean = w & ~s.added_rel;
                        write(s.active_ctl + addr::kCtlRel, &clean, sizeof(clean));
                    }
                }
                s.active_ctl = 0;
                s.added_trig = 0;
                s.added_rel = 0;
                out.restored = true;
            }
            return out;
        }

        // Site 0: clear any un-restored state from an abnormal early exit before Site 1.
        if (s.active_ctl != 0) {
            s.active_ctl = 0;
            s.added_trig = 0;
            s.added_rel = 0;
            dropped_.fetch_add(1, std::memory_order_relaxed);
        }

        // Extra seats must never write to player 1's shared controller 0 (e.g. own_pads=0 mirror mode).
        if (chosen < addr::kMinPtr || (seat >= 1 && chosen == first)) {
            s.primed = false;
            return out;
        }

        std::uint32_t trig = 0, rel = 0, hold = 0;
        if (!read(chosen + addr::kCtlTrig, &trig, sizeof(trig)) ||
            !read(chosen + addr::kCtlRel, &rel, sizeof(rel)) ||
            !read(chosen + addr::kCtlHold, &hold, sizeof(hold))) {
            s.primed = false;
            return out;
        }

        const bool gap = s.primed && now_ms > s.last_ms && (now_ms - s.last_ms) > kGapMs;
        if (!s.primed || s.last_ctl != chosen || gap) {
            s.primed = true;
            s.last_ctl = chosen;
            s.last_ms = now_ms;
            s.prev_hold = hold;
            return out;
        }

        const std::uint32_t missed_trig = (hold & ~s.prev_hold) & ~trig;
        const std::uint32_t missed_rel = (s.prev_hold & ~hold) & ~rel;
        s.prev_hold = hold;
        s.last_ms = now_ms;

        if (missed_trig == 0 && missed_rel == 0) return out;

        if (missed_trig != 0) {
            const std::uint32_t patched = trig | missed_trig;
            if (write(chosen + addr::kCtlTrig, &patched, sizeof(patched))) {
                s.added_trig = missed_trig;
                out.rescued_trig = missed_trig;
                trig_rescued_[static_cast<std::size_t>(seat)].fetch_add(1, std::memory_order_relaxed);
            }
        }
        if (missed_rel != 0) {
            const std::uint32_t patched = rel | missed_rel;
            if (write(chosen + addr::kCtlRel, &patched, sizeof(patched))) {
                s.added_rel = missed_rel;
                out.rescued_rel = missed_rel;
                rel_rescued_[static_cast<std::size_t>(seat)].fetch_add(1, std::memory_order_relaxed);
            }
        }
        if (s.added_trig != 0 || s.added_rel != 0) {
            s.active_ctl = chosen;
        }
        return out;
    }

    std::uint64_t TrigRescued(int seat) const {
        return seat >= 0 && seat < kSeats ? trig_rescued_[static_cast<std::size_t>(seat)].load(std::memory_order_relaxed)
                                          : 0;
    }
    std::uint64_t RelRescued(int seat) const {
        return seat >= 0 && seat < kSeats ? rel_rescued_[static_cast<std::size_t>(seat)].load(std::memory_order_relaxed)
                                          : 0;
    }
    std::uint64_t Dropped() const { return dropped_.load(std::memory_order_relaxed); }

private:
    struct Slot {
        std::mutex mutex;
        bool primed = false;
        std::uint64_t last_ctl = 0;
        std::uint64_t last_ms = 0;
        std::uint32_t prev_hold = 0;
        std::uint64_t active_ctl = 0;
        std::uint32_t added_trig = 0;
        std::uint32_t added_rel = 0;
    };

    bool on_ = true;
    std::array<Slot, kSeats> slots_{};
    std::array<std::atomic<std::uint64_t>, kSeats> trig_rescued_{};
    std::array<std::atomic<std::uint64_t>, kSeats> rel_rescued_{};
    std::atomic<std::uint64_t> dropped_{0};
};

inline Rescuer& The() {
    static Rescuer rescuer(Enabled());
    return rescuer;
}

template <typename R, typename W, typename Log>
inline void OnLinkSite(int site, std::uint64_t component, std::uint64_t chosen, std::uint64_t first,
                       const CoopLocalInput::Players& players, R&& read, W&& write, Log&& log) {
    if (!Enabled() || !players.Any() || component == 0 || (site != 0 && site != 1)) return;
    std::uint64_t actor = 0;
    if (!read(component + addr::kComponentActor, &actor, sizeof(actor)) || actor == 0) return;
    const int k = players.Of(actor);
    const int seat = k >= 1 ? k : 0;
    const Result r = The().OnLinkRead(site, seat, chosen, first, NowMs(), read, write);
    if (r.rescued_trig != 0 || r.rescued_rel != 0) {
        static std::atomic<int> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 8) {
            char buf[160];
            std::snprintf(buf, sizeof(buf),
                          "edge-rescue: player %d recovered dropped button edge (trig=%#x rel=%#x; "
                          "LICHII_COOP_EDGE_RESCUE=0: off)",
                          seat + 1, r.rescued_trig, r.rescued_rel);
            log(std::string(buf));
        }
    }
}

}  // namespace CoopLocalEdgeRescue
