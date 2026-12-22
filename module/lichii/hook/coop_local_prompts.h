// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: when each HUD screen came on screen, so a message a player's item press raised ("You don't have any
// arrows", the item's help box) is drawn in THAT player's half (coop_local_quickswap.h F6b). Credit: ChaoticSPARTAN1.
//
// Round saa2: "You don't have any arrows" came up in player 1's half while player 2 aimed. Its screen's vtable is not
// known (it is one of the "not in the table" screens of the HUD's vtable lines), so it cannot be named the way
// ActionGuide_00 is. What is known: it was not drawn before her press and was drawn right after it. The HUD site
// (patch 0024, Game::HudFit) calls Note for every canvas it draws; RunStart says since which frame a screen has been
// drawn without a break (two frames at most between draws), so the prompt rule can ask "did it come up after that
// player's press".
//
// Threads: Note on the canvas thread, RunStart on the calc thread; relaxed atomics only (a lost race costs one frame).
// Standard C++ only (tests/lichii/local_ocarina_p2_test.cpp).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>

namespace CoopLocalPrompts {

inline constexpr std::uint64_t kBreakFrames = 2;   // not drawn for more than this: its run ended
inline constexpr std::size_t kScreens = 128;       // screens kept (a scene has about 40)

class Appear {
public:
    // The canvas thread: screen `vtable` is drawn in calc frame `frame`.
    void Note(std::uint64_t vtable, std::uint64_t frame) {
        if (vtable == 0) return;
        Entry* e = Find(vtable, true);
        if (e == nullptr) return;
        const std::uint64_t last = e->last.load(std::memory_order_relaxed);
        if (last == 0 || last + kBreakFrames < frame + 1) e->start.store(frame + 1, std::memory_order_relaxed);
        e->last.store(frame + 1, std::memory_order_relaxed);
    }
    // The calc thread: the frame its current run began, if it is drawn now (seen within kBreakFrames of `now`).
    std::optional<std::uint64_t> RunStart(std::uint64_t vtable, std::uint64_t now) const {
        const Entry* e = const_cast<Appear*>(this)->Find(vtable, false);
        if (e == nullptr) return std::nullopt;
        const std::uint64_t last = e->last.load(std::memory_order_relaxed);
        if (last == 0 || last + kBreakFrames < now + 1) return std::nullopt;
        const std::uint64_t start = e->start.load(std::memory_order_relaxed);
        if (start == 0) return std::nullopt;
        return start - 1;
    }
    void Reset() {
        for (Entry& e : table_) e.vt.store(0), e.last.store(0), e.start.store(0);
    }

private:
    struct Entry {
        std::atomic<std::uint64_t> vt{0}, last{0}, start{0};   // last / start: frame + 1 (0: never)
    };
    Entry* Find(std::uint64_t vtable, bool add) {
        std::size_t i = static_cast<std::size_t>((vtable >> 3) * 0x9e3779b97f4a7c15ull >> 57) % kScreens;
        for (std::size_t n = 0; n < kScreens; n++, i = (i + 1) % kScreens) {
            const std::uint64_t v = table_[i].vt.load(std::memory_order_relaxed);
            if (v == vtable) return &table_[i];
            if (v == 0) {
                if (!add) return nullptr;
                table_[i].vt.store(vtable, std::memory_order_relaxed);   // (one writer: the canvas thread)
                return &table_[i];
            }
        }
        return nullptr;   // (full: never seen as fresh)
    }
    std::array<Entry, kScreens> table_{};
};

inline Appear& The() {
    static Appear a;
    return a;
}

}  // namespace CoopLocalPrompts
