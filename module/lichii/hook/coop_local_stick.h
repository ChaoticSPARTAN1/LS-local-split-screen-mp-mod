// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>

namespace CoopLocalStick {
// Both the source and the visible puppet can ignite. A joint burnout consumes
// two units from one pouch. Observe the actual pair on the pose thread.
inline std::atomic<std::uint64_t> last_pair_ms{};
inline std::uint64_t Now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Stock {
    std::uint64_t owner = 0, changed = 0, seen = 0;
    int high = -1;
    // Only fold two closely spaced charges for the same pair. Never change
    // a pickup, one ordinary use, or concurrent use by the other player.
    std::optional<int> Step(std::uint64_t player, std::uint64_t now, std::uint64_t pair,
                            std::optional<int> count, bool link_using) {
        if (!player || !pair || now - pair > 350 || !count || *count < 0 || link_using) {
            *this = {};
            return {};
        }
        const int n = *count;
        if (owner != player || now - seen > 350 || n > high || (changed && now - changed > 250)) {
            high = n;
            changed = 0;
        }
        owner = player;
        seen = now;
        if (n == high - 2) {
            *this = {};
            return n + 1;
        }
        if (n == high - 1 && !changed) changed = now;
        if (n < high - 2) *this = {};
        return {};
    }
};
}  // namespace CoopLocalStick
