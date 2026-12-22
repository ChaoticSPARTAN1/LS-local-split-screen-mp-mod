// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen diagnostic: lightweight 4-stage P1/P2 simultaneous-input tracer (Raw Npad ->
// sead::Controller -> PlayerComponent -> AS command) to pinpoint asymmetric P2-first button drops.
// Zero guest writes; opt-in via LICHII_COOP_INPUT_TRACE=1. Only logs when P1 and P2 both press
// action buttons within 450 ms of each other (capped at 160 lines/session). Credit: ChaoticSPARTAN1.
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

#include "coop_local_input.h"

namespace CoopLocalInputTrace {

inline constexpr std::uint64_t kActionMask = 0x03cfULL;  // A,B,X,Y (0..3), L,R,ZL,ZR (6..9)
inline constexpr std::int64_t kOverlapMs = 450;
inline constexpr int kBurstFrames = 8;
inline constexpr int kMaxLines = 160;

namespace addr {
inline constexpr std::uint64_t kMinPtr = 0x1000000ULL;
inline constexpr std::uint64_t kMgrFlags = 0x15cULL;
inline constexpr std::uint64_t kMgrLock = 0x160ULL;    // 4 x u32 requester lock words
inline constexpr std::uint64_t kCtlTrig = 0x8ULL;
inline constexpr std::uint64_t kCtlRel = 0xcULL;
inline constexpr std::uint64_t kCtlHeld = 0x114ULL;
inline constexpr std::uint64_t kActorParts = 0x270ULL;
inline constexpr std::uint64_t kPartsPlayer = 0x358ULL;
inline constexpr std::uint64_t kPcWords = 0x28ULL;     // 4 x u32 button masks (+0x28..+0x34)
}  // namespace addr

inline bool Enabled() {
    static const bool on = [] {
        const char* v = std::getenv("LICHII_COOP_INPUT_TRACE");
        return v != nullptr && (std::strcmp(v, "1") == 0 || std::strcmp(v, "on") == 0);
    }();
    return on;
}

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

struct Site0Sample {
    std::uint64_t ctl = 0;
    std::uint32_t trig = 0;
    std::uint32_t held = 0;
    std::uint64_t frame = 0;
};

class Tracer {
public:
    // Any game thread (Game::PadCtl at Site::LinkButtons): record exact controller & words seen.
    template <typename R>
    void NoteSite0(int seat, std::uint64_t chosen_ctl, std::uint64_t frame, R&& read) {
        if (!Enabled() || (seat != 0 && seat != 1) || chosen_ctl < addr::kMinPtr) return;
        std::uint32_t trig = 0, held = 0;
        read(chosen_ctl + addr::kCtlTrig, &trig, 4);
        read(chosen_ctl + addr::kCtlHeld, &held, 4);
        const std::uint64_t packed = (static_cast<std::uint64_t>(trig) << 32) | static_cast<std::uint64_t>(held);
        const std::size_t idx = static_cast<std::size_t>(seat);
        site0_words_[idx].store(packed, std::memory_order_relaxed);
        site0_ctl_[idx].store(chosen_ctl, std::memory_order_relaxed);
        site0_frame_[idx].store(frame, std::memory_order_relaxed);
    }

    // Calc thread: returns a compact trace line when P1 and P2 press action buttons close in time.
    template <typename R>
    std::string Step(std::uint64_t frame, std::int64_t now_ms, std::uint64_t main_base, std::uint64_t p1_actor,
                     std::uint64_t p2_actor, std::uint64_t npad1, std::uint64_t npad2, std::string_view as1,
                     std::string_view as2, R&& read) {
        if (!Enabled() || lines_ >= kMaxLines || main_base == 0 || p1_actor < addr::kMinPtr ||
            p2_actor < addr::kMinPtr) {
            was1_ = npad1;
            was2_ = npad2;
            return {};
        }

        const std::uint64_t rise1 = (npad1 & ~was1_) & kActionMask;
        const std::uint64_t rise2 = (npad2 & ~was2_) & kActionMask;
        was1_ = npad1;
        was2_ = npad2;

        if (rise1 != 0) last_p1_ms_ = now_ms;
        if (rise2 != 0) last_p2_ms_ = now_ms;

        if ((rise1 != 0 || rise2 != 0) && last_p1_ms_ != 0 && last_p2_ms_ != 0) {
            const std::int64_t diff = last_p1_ms_ - last_p2_ms_;
            if (diff >= -kOverlapMs && diff <= kOverlapMs) {
                burst_ = kBurstFrames;
                last_dt_ = diff;
            }
        }
        if (burst_ <= 0) return {};
        --burst_;

        std::uint64_t mgr = 0, ctl0 = 0, ctl1 = 0;
        std::uint32_t mgr_flags = 0;
        std::array<std::uint32_t, 4> mgr_lk{};
        std::uint32_t c0_t = 0, c0_h = 0, c1_t = 0, c1_h = 0;
        if (read(main_base + CoopLocalInput::addr::kControllerManager, &mgr, 8) && mgr >= addr::kMinPtr) {
            read(mgr + addr::kMgrFlags, &mgr_flags, 4);
            read(mgr + addr::kMgrLock, mgr_lk.data(), sizeof mgr_lk);
            if (read(mgr + CoopLocalInput::ControllerSlot(0), &ctl0, 8) && ctl0 >= addr::kMinPtr) {
                read(ctl0 + addr::kCtlTrig, &c0_t, 4);
                read(ctl0 + addr::kCtlHeld, &c0_h, 4);
            }
            if (read(mgr + CoopLocalInput::ControllerSlot(CoopLocalInput::ControllerFor(1)), &ctl1, 8) &&
                ctl1 >= addr::kMinPtr) {
                read(ctl1 + addr::kCtlTrig, &c1_t, 4);
                read(ctl1 + addr::kCtlHeld, &c1_h, 4);
            }
        }

        const auto read_pc = [&](std::uint64_t actor) {
            std::array<std::uint32_t, 4> w{};
            std::uint64_t parts = 0, pc = 0;
            if (read(actor + addr::kActorParts, &parts, 8) && parts >= addr::kMinPtr &&
                read(parts + addr::kPartsPlayer, &pc, 8) && pc >= addr::kMinPtr) {
                read(pc + addr::kPcWords, w.data(), sizeof w);
            }
            return w;
        };
        const auto pc1 = read_pc(p1_actor);
        const auto pc2 = read_pc(p2_actor);

        const std::uint64_t s0_p1 = site0_words_[0].load(std::memory_order_relaxed);
        const std::uint64_t s0_p2 = site0_words_[1].load(std::memory_order_relaxed);
        const std::uint64_t s0_c1 = site0_ctl_[0].load(std::memory_order_relaxed);
        const std::uint64_t s0_c2 = site0_ctl_[1].load(std::memory_order_relaxed);

        ++lines_;
        char buf[512];
        std::snprintf(
            buf, sizeof buf,
            "input-trace #%d f=%llu dt_p1p2=%+lldms npad=(%#llx,%#llx) c0=(%#x,%#x) c1=(%#x,%#x) "
            "s0=(%#x/%#x@%d,%#x/%#x@%d) mgr=(%#x,%x/%x/%x/%x) pc1=(%#x,%#x,%#x,%#x) pc2=(%#x,%#x,%#x,%#x) as=(%.*s,%.*s)",
            lines_, static_cast<unsigned long long>(frame), static_cast<long long>(last_dt_),
            static_cast<unsigned long long>(npad1 & kActionMask), static_cast<unsigned long long>(npad2 & kActionMask),
            c0_t, c0_h, c1_t, c1_h, static_cast<unsigned>(s0_p1 >> 32), static_cast<unsigned>(s0_p1 & 0xffffffffu),
            s0_c1 == ctl0 ? 0 : (s0_c1 == ctl1 ? 1 : -1), static_cast<unsigned>(s0_p2 >> 32),
            static_cast<unsigned>(s0_p2 & 0xffffffffu), s0_c2 == ctl1 ? 1 : (s0_c2 == ctl0 ? 0 : -1), mgr_flags,
            mgr_lk[0], mgr_lk[1], mgr_lk[2], mgr_lk[3], pc1[0], pc1[1], pc1[2], pc1[3], pc2[0], pc2[1], pc2[2], pc2[3],
            static_cast<int>(as1.size()), as1.empty() ? "-" : as1.data(), static_cast<int>(as2.size()),
            as2.empty() ? "-" : as2.data());
        return buf;
    }

private:
    std::uint64_t was1_ = 0, was2_ = 0;
    std::int64_t last_p1_ms_ = 0, last_p2_ms_ = 0, last_dt_ = 0;
    int burst_ = 0;
    int lines_ = 0;
    std::array<std::atomic<std::uint64_t>, 2> site0_words_{};
    std::array<std::atomic<std::uint64_t>, 2> site0_ctl_{};
    std::array<std::atomic<std::uint64_t>, 2> site0_frame_{};
};

inline Tracer& The() {
    static Tracer tracer;
    return tracer;
}

}  // namespace CoopLocalInputTrace
