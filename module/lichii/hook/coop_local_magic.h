// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op: shared magic pool (PlayerComponent::MpController at [[actor+0x270]+0x358]+0x1bbc).
// Every Player actor pulls PlayerStatus.MP from GameDataMgr only at init, receives PouchSystemActor 0x2f4d0000
// messages only on player 1 (+0x468), and pushes its own mMP back to GameDataMgr::PlayerStatus.MP every frame.
// Without pooling, unlocking Magic (0 -> 240), Double Magic (240 -> 480), picking up Magic Jars, drinking Green/Blue
// Potions, or casting spells / Magic Arrows / Spin Attack / Lens of Truth desyncs player 2 and overwrites
// GameDataMgr::PlayerStatus.MP back down every frame.
//
// Pooling runs on the calc thread (Game::StepMoments), mirroring CoopLocalHearts::Pool: each frame sums every
// active Player's frame-to-frame mMP delta plus any extra Lens-of-Truth drain, clamps to [0, mp_max], and writes
// the shared pool back to every Player whose mMP differs.
// Off-switch: LICHII_COOP_LOCAL_SHARED_MAGIC=0. Credit: ChaoticSPARTAN1.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <vector>

namespace CoopLocalMagic {

namespace addr {
inline constexpr std::uint64_t kActorComponents = 0x270;   // actor -> component table
inline constexpr std::uint64_t kComponentPlayer = 0x358;   // component table -> PlayerComponent
inline constexpr std::uint64_t kMpValue = 0x1bbc;          // s32 mMP (MpController at +0x1b78, +0x44)
inline constexpr std::int32_t kMaxMpCap = 480;             // Double Magic cap (normal = 240, double = 480)
}  // namespace addr

using Read = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;

inline bool AllowedFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_SHARED_MAGIC")) {
    return !(value != nullptr && (std::strcmp(value, "0") == 0 || std::strcmp(value, "off") == 0));
}

struct Mp {
    std::uint64_t mp_addr = 0;   // PlayerComponent + kMpValue (s32)
    std::int32_t mp = 0;
};

inline std::optional<Mp> MpOf(const Read& read, std::uint64_t actor) {
    if (actor == 0 || !read) return std::nullopt;
    std::uint64_t table = 0, pcomp = 0;
    if (!read(actor + addr::kActorComponents, &table, 8) || table == 0) return std::nullopt;
    if (!read(table + addr::kComponentPlayer, &pcomp, 8) || pcomp == 0) return std::nullopt;
    Mp out;
    out.mp_addr = pcomp + addr::kMpValue;
    if (!read(out.mp_addr, &out.mp, 4)) return std::nullopt;
    if (out.mp < 0 || out.mp > addr::kMaxMpCap) return std::nullopt;
    return out;
}

struct Seat {
    int player = 0;   // 0 = player 1, 1..3 = extra local players
    std::int32_t mp = 0;
};

struct Write {
    int player = 0;
    std::int32_t mp = 0;
    bool operator==(const Write&) const = default;
};

struct Out {
    std::vector<Write> writes;
    std::optional<std::int32_t> pool;
    bool started = false;
};

// Bridge for CoopLocalLensGame's second-lens drain: queues negative delta (in MP units) applied inside Pool::Step
// instead of writing GameFlags::PlayerStatus.MP (which MpController::step overwrites every frame).
class LensDrain {
public:
    void Add(std::int32_t delta) {
        if (delta != 0) pending_.fetch_add(delta, std::memory_order_relaxed);
    }
    std::int32_t Take() { return pending_.exchange(0, std::memory_order_relaxed); }

private:
    std::atomic<std::int32_t> pending_{0};
};

inline LensDrain& TheLensDrain() {
    static LensDrain d;
    return d;
}

class Pool {
public:
    // `on`: shared magic enabled and local split active. `mp_max`: GameDataMgr PlayerStatus.MPMax (0..480).
    // `seats`: player 1 first, then each active extra player. `extra_delta`: e.g. negative Lens 2x drain.
    Out Step(bool on, std::int32_t mp_max, const std::vector<Seat>& seats, std::int32_t extra_delta = 0) {
        Out o;
        const Seat* first = seats.empty() || seats.front().player != 0 ? nullptr : &seats.front();
        if (!on || first == nullptr || seats.size() < 2 || mp_max < 0 || mp_max > addr::kMaxMpCap) {
            last_.clear();
            pool_.reset();
            last_max_ = -1;
            return o;
        }
        bool same = pool_.has_value() && last_.size() == seats.size();
        for (std::size_t i = 0; same && i < seats.size(); i++) same = last_[i].player == seats[i].player;
        std::int32_t pool = 0;
        if (!same) {
            pool = std::clamp(first->mp, 0, mp_max);
            o.started = true;
        } else {
            pool = *pool_;
            for (std::size_t i = 0; i < seats.size(); i++) pool += seats[i].mp - last_[i].mp;
            pool += extra_delta;
            // If MPMax just rose (Magic 0->240 or Double Magic 240->480) and P1's refill message hasn't arrived yet
            // or already filled P1 to mp_max, ensure pool reflects P1's refill cleanly and stays within [0, mp_max].
            if (last_max_ >= 0 && mp_max > last_max_ && first->mp > pool) pool = first->mp;
            pool = std::clamp(pool, 0, mp_max);
        }
        last_.clear();
        for (const Seat& s : seats) {
            if (pool != s.mp) o.writes.push_back({s.player, pool});
            last_.push_back({s.player, pool});
        }
        pool_ = pool;
        last_max_ = mp_max;
        o.pool = pool;
        return o;
    }

    std::optional<std::int32_t> Now() const { return pool_; }

private:
    std::vector<Seat> last_;
    std::optional<std::int32_t> pool_;
    std::int32_t last_max_ = -1;
};

}  // namespace CoopLocalMagic
