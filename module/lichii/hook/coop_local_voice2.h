// SPDX-License-Identifier: GPL-3.0-or-later
// QA for two native Links. P2 keeps his own voice clips, emitter, volume
// and animation timing. Change only the group in a private request copy.
#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace CoopLocalVoice2 {

inline bool Enabled() {
    static const bool enabled = [] {
        const auto* s = std::getenv("LICHII_COOP_QA_VOICE2");
        return s && std::strcmp(s, "1") == 0;
    }();
    return enabled;
}

class Board {
    // One persistent cell per distinct resolved voice. The game keeps the
    // call entry after returning. Never recycle or edit a published entry.
    struct Slot {
        std::uint64_t cell;
        std::array<std::uint64_t, 6> call;
        std::array<std::uint32_t, 12> params;
    };
    static constexpr std::size_t kMax = 1024;
    static constexpr std::uint32_t kPlayerVoice = 0x010379d6;   // Product.111
    static constexpr std::uint32_t kSecondVoice = 0x0108f885;   // generated co-op group
    std::mutex mutex_;
    std::unordered_map<std::uint64_t, std::uint64_t> aliases_;
    std::atomic<std::uint64_t> first_{0}, player_{0}, source_{0}, storage_{0};
    bool requested_ = false;

    template <typename Read>
    static std::uint64_t User(std::uint64_t actor, const Read& read) {
        for (const auto offset : {0x270, 0x68, 0x78}) {
            std::uint64_t next{};
            if (!actor || !read(actor + offset, &next, sizeof next)) return 0;
            actor = next;
        }
        return actor;
    }

public:
    static constexpr std::size_t kBytes = kMax * sizeof(Slot);
    // Called once per local gameplay frame.
    template <typename Read>
    void Observe(std::uint64_t first, std::uint64_t second, const Read& read) {
        std::uint64_t user = 0;
        if (first && second && first != second) {
            const auto a = User(first, read), b = User(second, read);
            if (a && b && a != b) user = b;
        }
        first_.store(user ? first : 0);
        player_.store(user ? second : 0);
        source_.store(user);
    }
    bool Request() {
        if (!source_.load() || requested_) return false;
        requested_ = true;
        return true;
    }
    void Allocated(std::uint64_t address) {
        if (address >= 0x1000000 && !(address & 7)) storage_.store(address);
    }
    bool Matches(std::uint64_t user) const { return user && source_.load() == user && storage_.load(); }

    template <typename Read, typename Write>
    std::uint64_t Copy(std::uint64_t user, std::uint64_t request, const Read& read, const Write& write) {
        if (!request || !Matches(user)) return 0;
        std::lock_guard guard(mutex_);
        const auto first = User(first_.load(), read);
        if (!first || first == user || User(player_.load(), read) != user || !Matches(user)) return 0;
        std::uint32_t flags{};
        std::uint64_t asset{};
        if (!read(user + 0x18, &flags, 4) || (flags & 0x1000) || !read(request, &asset, 8) || !asset) return 0;
        Slot row{};
        if (!read(asset, row.call.data(), sizeof row.call) || !row.call[0] || !row.call[4]) return 0;
        std::uint64_t mask{};
        if (!read(row.call[4], &mask, sizeof mask) || (mask & 7) != 7 || std::popcount(mask) > 10) return 0;
        if (!read(row.call[4], row.params.data(), 8 + std::popcount(mask) * 4) ||
            row.params[4] != kPlayerVoice || row.params[2] >> 24 != 1 || row.params[3] >> 24 != 1) return 0;
        if (row.call[0] <= (row.params[2] & 0xffffffu)) return 0;
        const auto names = row.call[0] - (row.params[2] & 0xffffffu);
        // Missing or older metadata must leave the original request intact.
        char original[sizeof("PlayerVoice")]{}, slot[sizeof("CoopSariaVoice")]{}, clip[5]{};
        if (!read(names + (kPlayerVoice & 0xffffffu), original, sizeof original) ||
            std::memcmp(original, "PlayerVoice", sizeof original) ||
            !read(names + (kSecondVoice & 0xffffffu), slot, sizeof slot) ||
            std::memcmp(slot, "CoopSariaVoice", sizeof slot) ||
            !read(names + (row.params[3] & 0xffffffu), clip, sizeof clip) ||
            std::memcmp(clip, "Vo_Pl", sizeof clip)) return 0;
        const auto it = aliases_.find(asset);
        if (it == aliases_.end() && aliases_.size() >= kMax) return 0;
        const auto address = it == aliases_.end() ? storage_.load() + aliases_.size() * sizeof row : it->second;
        row.cell = address + offsetof(Slot, call);
        row.call[4] = address + offsetof(Slot, params);
        row.params[4] = kSecondVoice;
        if (it != aliases_.end()) {
            // An address reused by a different asset must never deliver an old clip.
            Slot old{};
            if (!read(address, &old, sizeof old) || old.cell != row.cell ||
                old.call != row.call || old.params != row.params) return 0;
            return address;
        }
        if (!write(address, &row, sizeof row)) return 0;
        aliases_.emplace(asset, address);
        return address;
    }
};
inline Board& The() {
    static Board board;
    return board;
}
}  // namespace CoopLocalVoice2
