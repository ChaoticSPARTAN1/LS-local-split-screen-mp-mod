// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op: shared hearts (the Local co-op page's Hearts row, coop-options.ini local_hearts = shared, or
// LICHII_COOP_LOCAL_HEARTS=shared). One pool of hearts for every local player: a hit on any Link takes from it, a heart
// picked up by any Link adds to it, and every Link shows it. Own hearts (the default) handle each player separately.
//
// How (the calc thread, each frame the views step, CoopLocalGame::Game::StepMoments): each Link's life entry is read
// (CoopLocalMoments::LifeOf, the Life component's +0x1c10 entry); what each one changed since the last frame is added
// to the pool; the pool is written back to every entry that differs. Player 1's entry is the game's own (the save's
// hearts, its game over). The extra players' Links never go to 0 here (their death is not the game's: moments' guard
// holds their last quarter heart back): a lethal hit on one of them empties the pool through player 1, so the game's
// own game over comes, as if player 1 had taken it.
// - The pool starts (and starts again after an extra Link is made again: a scene change, a respawn) from player 1's
//   hearts: a Link made with full hearts heals nobody.
// - Each Link's own most (its heart containers): the pool counts up to player 1's; an extra Link shows at most its own.
// - [guess] A change the game makes between the read and the write of one frame is lost (the Life step runs on game
//   threads); the window is a few microseconds.
// Off-switches: the Hearts row (own by default); LICHII_COOP_LOCAL_SHARED_HEARTS=0: never shared, whatever is saved.
// Standard C++ only, so the tests build it.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <vector>

namespace CoopLocalHearts {

inline bool AllowedFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_SHARED_HEARTS")) {
    return !(value != nullptr && (std::strcmp(value, "0") == 0 || std::strcmp(value, "off") == 0));
}

// The native constructor gives a replacement P2 the save's P1 life. Only
// undo that exact copy once, on an accepted transfer or P2's own void-out.
// Ordinary hits on a live actor remain authoritative, even during a fade.
class RetainedLife {
public:
    void Clear() { *this = {}; }
    void Transfer(bool passage = false) {
        if (life_ <= 0) return;
        pending_ = true;
        passage_ |= passage;
        settled_ = 0;
    }
    void PassageBegan() {
        if (!passage_) Clear();  // generic title/file-select load
    }
    void Absent() {
        if (pending_) gone_ = true; // the engine can reuse both addresses
        else Clear();
    }
    std::optional<int> Replacement(std::uint64_t actor, std::uint64_t entry, int first, int life, int most) {
        if (!pending_ || (!gone_ && actor == actor_ && entry == entry_)) return {};
        const int previous = life_;
        const bool copy = actor && entry && life > 0 && life == first && most == most_ && life != previous;
        Clear();
        return copy ? std::optional<int>{previous} : std::nullopt;
    }
    void Remember(std::uint64_t actor, std::uint64_t entry, int life, int most, bool settled) {
        if (!actor || !entry || life <= 0 || life > most || most > 80) return Clear();
        if (pending_ && settled && ++settled_ >= 4) Clear(); // no replacement after all
        actor_ = actor;
        entry_ = entry;
        life_ = life;
        most_ = most;
    }

private:
    std::uint64_t actor_ = 0, entry_ = 0;
    int life_ = 0, most_ = 0, settled_ = 0;
    bool pending_ = false, passage_ = false, gone_ = false;
};

// A get-item event awards the container to its initiator. The native gauge
// waits on P1. Only accept a P2 rise from a known, matching pair of live
// max-life entries during that event. A stale actor after a load is not a grant.
class PartnerContainer {
public:
    bool Step(bool live, bool item, std::uint64_t first, int max1, std::uint64_t second, int max2) {
        if (!live || !first || !second || first == second || max1 < 4 || max1 > 80 || max1 % 4) {
            *this = {};
            return false;
        }
        if (max1 == max2) {
            first_ = first;
            second_ = second;
            common_ = max1;
            return false;
        }
        if (item && first == first_ && second == second_ && max1 == common_ &&
            max2 == common_ + 4 && max2 <= 80) return true;
        *this = {};
        return false;
    }
private:
    std::uint64_t first_ = 0, second_ = 0;
    int common_ = 0;
};

inline bool ContainersAllowedFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_HEART_CONTAINERS")) {
    return !(value != nullptr && (std::strcmp(value, "0") == 0 || std::strcmp(value, "off") == 0));
}

struct ContainerOut {
    std::optional<std::int32_t> write_most;   // new max_life (quarter hearts) for extra's most_entry
    std::optional<std::int32_t> write_life;   // new life (quarter hearts) for extra's entry (Own Hearts full heal)
    bool operator==(const ContainerOut&) const = default;
};

inline ContainerOut SyncContainer(bool on, bool shared_hearts, bool extra_up,
                                  std::uint64_t first_entry, std::uint64_t first_most_entry, std::int32_t first_most,
                                  std::uint64_t extra_entry, std::uint64_t extra_most_entry,
                                  std::int32_t extra_life, std::int32_t extra_most) {
    ContainerOut o;
    if (!on || first_most <= 0 || first_most > 80) return o;
    if (extra_most_entry == 0 || extra_most_entry == first_most_entry) return o;
    if (first_most <= extra_most) return o;
    o.write_most = first_most;
    if (!shared_hearts && extra_up && extra_entry != 0 && extra_entry != first_entry && extra_life < first_most)
        o.write_life = first_most;
    return o;
}

// Tracks PouchData.Obj_Heart_Piece.StockNum (0..3) so Heart Pieces 1-3 also heal extra players to full in Own Hearts
// (PouchSystemActor sends the piece 1-3 full heal only to player 1). Off-switch: LICHII_COOP_LOCAL_HEART_CONTAINERS=0.
class HeartPieceTracker {
public:
    bool Step(bool on, std::int32_t pieces) {
        if (!on || pieces < 0 || pieces > 3) {
            last_ = -1;
            return false;
        }
        const bool gained = (last_ >= 0 && pieces > last_);
        last_ = pieces;
        return gained;
    }
    void Reset() { last_ = -1; }

private:
    std::int32_t last_ = -1;
};

// The actor walk runs every second frame. A native heal can arrive on either side of a disappearance.
// Match positive life deltas once, then supply only the missing quarters after two more frames.
// Restart on a new life entry, a load or a death so a late heal never follows a respawn.
class Recovery {
public:
    int Step(std::uint64_t entry, int life, int most, int pickup) {
        if (!entry || life <= 0 || life >= most || entry_ != entry) {
            *this = {};
            entry_ = entry;
            last_ = life;
            return life;
        }
        if (age_ > 0 && --age_ == 0) credit_ = 0;
        if (life > last_) {
            credit_ += life - last_;
            age_ = 6;
        }
        if (pickup > 0) {
            if (!pending_) wait_ = 3;
            pending_ = std::min(most, pending_ + pickup);
        }
        const int matched = std::min(credit_, pending_);
        credit_ -= matched;
        pending_ -= matched;
        if (pending_ && --wait_ == 0) {
            life = std::min(most, life + pending_);
            pending_ = 0;
        }
        last_ = life;
        return life;
    }
private:
    std::uint64_t entry_ = 0;
    int last_ = 0, credit_ = 0, age_ = 0, pending_ = 0, wait_ = 0;
};

// Dm_SY_Get can award a recovery heart while the actor still exists and
// move both players together at exit. Save which player was alone beside
// the heart before the event. Require a matching disappearance, unchanged
// actors and entries, and at most one exact native award per player.
class FirstHeart {
public:
    struct Player {
        std::uint64_t actor = 0, entry = 0;
        int life = 0, most = 0;
    };
    struct Match {
        int collector = -1;
        bool received = false;
        int partner_before = 0;
        const char* canceled = nullptr;
    };
    bool Active() const { return !hearts_.empty(); }
    int Collector() const { return Active() ? collector_ : -1; }
    void Begin(int seat, const std::vector<std::uint64_t>& hearts) {
        *this = {};
        if (seat != 0 && seat != 1) return;
        collector_ = seat;
        hearts_ = hearts;
    }
    Match Step(const std::array<Player, 2>& players, bool event, std::int64_t now,
               int total, std::uint64_t removed) {
        const auto cancel = [this](const char* reason) {
            *this = {};
            Match m;
            m.canceled = reason;
            return m;
        };
        if (!Active()) return {};
        // Scene and actor replacement are checked independently. Give the
        // item scanner a short chance to report the removal after the event.
        if (!event && ++after_ > 16) return cancel("no removal after tutorial");
        if (players[0].entry == players[1].entry || players[0].actor == players[1].actor ||
            players[0].most != players[1].most) return cancel("invalid pair of life entries");
        if (!start_[0].entry) start_ = players;
        for (std::size_t i = 0; i < 2; ++i) {
            const auto& p = players[i];
            const auto& initial = start_[i];
            if (!p.actor || !p.entry || p.entry != initial.entry || p.actor != initial.actor ||
                p.most != initial.most) return cancel("actor, entry or capacity changed");
            if (p.life <= 0 || p.life < initial.life) return cancel("lost life");
            if (p.life == initial.life) {
                if (gain_[i]) return cancel("gain reversed");
                continue;
            }
            if (p.life != std::min(initial.life + 4, p.most)) return cancel("unexpected life delta");
            if (!gain_[i]) gain_[i] = now;
        }
        if (!total) return {};
        if (total != 4) return cancel("multiple or different recoveries");
        if (!removed || std::find(hearts_.begin(), hearts_.end(), removed) == hearts_.end())
            return cancel("removed heart did not match contact");
        const auto seat = static_cast<std::size_t>(collector_);
        // The same disappearing actor and exact gain prove that the collector
        // has already healed, even if the message stayed open. A subtraction
        // from the partner requires a recent gain as well.
        const auto other = gain_[1 - seat];
        const Match result{collector_, gain_[seat] != 0,
                           other && now - other <= 2500 ? start_[1 - seat].life : 0};
        *this = {};
        return result;
    }
private:
    int collector_ = -1, after_ = 0;
    std::vector<std::uint64_t> hearts_;
    std::array<Player, 2> start_{};
    std::array<std::int64_t, 2> gain_{};
};

// A single, isolated recovery heart can credit the other actor instead.
// Match only the exact native gain (including the health cap) in the two
// frames either side of the pickup queue. If the gain coincided with a
// sole contact and the exact same actor disappears, allow the same six
// recent frames as Recovery. Wait for a competing pickup.
// A hit, a max change, a new life entry or a second gain cancels the match.
class OtherHeart {
public:
    bool Pending() const { return waiting_ != 0; }
    bool Gained(int life) const { return last_ > 0 && life > last_; }
    // A partner moving closer after the engine credited this life entry
    // can fail the separation check at disappearance. Require the same
    // isolated contact at the original gain and the same nearest collector.
    bool MatchesContact(std::uint64_t removed, int total, int partner_share) const {
        return removed && contact_ == removed && total == 4 && partner_share == 4 &&
               before_ > 0 && age_ > 1 && !waiting_;
    }
    int Step(std::uint64_t entry, int life, int most, bool other, bool cancel, int tutorial_before = 0,
             std::uint64_t contact = 0, std::uint64_t removed = 0) {
        if (!entry || !entry_ || entry != entry_ || most != most_ || life <= 0 || life < last_ || cancel) {
            *this = {};
            entry_ = entry;
            most_ = most;
            last_ = life;
            return life;
        }
        if (age_ && --age_ == 0 && !waiting_) before_ = 0;
        if (life > last_) {
            if (last_ > 0 && !before_ && life == std::min(last_ + 4, most)) {
                before_ = last_;
                contact_ = contact;
                age_ = contact ? 6 : 3;
            } else {
                before_ = waiting_ = 0;
            }
        }
        if (other) {
            if (contact_ && contact_ != removed) before_ = 0;
            if (waiting_) before_ = waiting_ = 0;
            else {
                if (tutorial_before > 0 && tutorial_before < life && life == std::min(tutorial_before + 4, most))
                    before_ = tutorial_before;
                waiting_ = 3;
            }
        }
        if (waiting_ && --waiting_ == 0 && before_) {
            life = before_;
            before_ = 0;
        }
        last_ = life;
        return life;
    }
private:
    std::uint64_t entry_ = 0, contact_ = 0;
    int most_ = 0, last_ = 0, before_ = 0, age_ = 0, waiting_ = 0;
};

// One Link's hearts this frame (quarter hearts).
struct Seat {
    int player = 0;               // 0 player 1, k the local extra player k
    std::int32_t life = 0, most = 0;
    bool lethal = false;          // (an extra player) moments' guard held back a lethal hit since the last frame
};
struct Write {
    int player = 0;
    std::int32_t life = 0;
    bool operator==(const Write&) const = default;
};
struct Out {
    std::vector<Write> writes;
    std::optional<std::int32_t> pool;   // the pool now (nothing: not pooling)
    bool started = false;               // this frame the pool (re)started from player 1's hearts
    bool emptied = false;               // this frame a hit emptied the pool (player 1 written 0: the game over)
};

class Pool {
public:
    // `on`: shared hearts wanted and local co-op split in play. `seats`: player 1 first, then each extra player whose
    // Link is in play (any seat not read this frame: leave it out). Pools only with player 1 and one extra or more.
    Out Step(bool on, const std::vector<Seat>& seats, int pickup = 0) {
        Out o;
        const Seat* first = seats.empty() || seats.front().player != 0 ? nullptr : &seats.front();
        if (!on || first == nullptr || seats.size() < 2 || first->most <= 0) {
            last_.clear();
            pool_.reset();
            recovery_ = {};
            return o;
        }
        // A seat that came or went (made again, or another seat count): start again from player 1.
        bool same = pool_.has_value() && last_.size() == seats.size();
        for (std::size_t i = 0; same && i < seats.size(); i++) same = last_[i].player == seats[i].player;
        std::int32_t pool = 0;
        bool lethal = false;
        if (!same) {
            pool = std::clamp(first->life, 0, first->most);
            o.started = true;
            recovery_ = {};
        } else {
            pool = *pool_;
            for (std::size_t i = 0; i < seats.size(); i++) {
                pool += seats[i].life - last_[i].life;
                lethal = lethal || (seats[i].player != 0 && seats[i].lethal);
            }
            pool = std::clamp(pool, 0, first->most);
            if (lethal) pool = 0;
            o.emptied = pool == 0 && *pool_ > 0;
        }
        pool = recovery_.Step(1, pool, first->most, pickup);
        last_.clear();
        for (const Seat& s : seats) {
            std::int32_t want = std::min(pool, std::max(s.most, 0));
            if (s.player != 0) want = std::max(want, std::min<std::int32_t>(1, s.most));   // (never an extra's death)
            if (want != s.life) o.writes.push_back({s.player, want});
            last_.push_back({s.player, want, s.most, false});
        }
        pool_ = pool;
        o.pool = pool;
        return o;
    }
    std::optional<std::int32_t> Now() const { return pool_; }

private:
    std::vector<Seat> last_;   // each seat's life as written (or found) last frame
    std::optional<std::int32_t> pool_;
    Recovery recovery_;
};

}  // namespace CoopLocalHearts
