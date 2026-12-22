// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: no quick item swap while the split is coming back after a load, and a carousel nobody owns is never
// worked by another player's pad. Credit: ChaoticSPARTAN1.
//
// Bug (round saa9, 11:55:28-11:55:35, stills adult-qsx-p1-2b-ref / -2c-other-B / -2d-*): right after a load the views
// stay whole for a few seconds ("a new scene, player 1 not settled yet", "an extra player is not in play yet",
// "settling after a load", coop_local_moments.h). The quick swap's session (coop_local_quickswap.h) can only start
// while the views are split (Live::In::can_start needs the HUD fit), so in that time:
//   - player 1's L / R went straight to the game (no session, no guard): the game's carousel opened with its own
//     whole-picture matrices (full screen, full-size hearts, the place card blurred under it), and with the world
//     stopped under it player 2 could not be made again, so her half stayed away for as long as it was held;
//   - the stopped world turned the menu merge on (coop_local_menu_merge.h), which ORs every extra pad into controller 0:
//     player 2's B closed player 1's carousel (11:55:34.986);
//   - player 2's own L / R opened nothing (only a session routes an extra player's L / R).
//
// What this file does, each part with its own switch, only in local co-op with the split wanted:
//  S1  LICHII_COOP_LOCAL_QS_SETTLE=0        (all of this file off: as before)
//      While the views are whole for one of those three load moments, every player's L / R is held back from the
//      game, so no carousel opens on the whole picture. The wait lasts until the quick swap's own guard is back on
//      (its session can start again: the views are split and nothing else is up), so no frame between the split coming
//      back and the session's guard lets a press through. A pause or minus press, a cutscene or talk, or another
//      keep-whole screen (the pause, a system menu, a fade) ends the wait at once: the pause screen's own L / R pages
//      work as before. With no Link in play (the title, file select) there is no wait.
//  S2  LICHII_COOP_LOCAL_QS_SETTLE_LATE=0   (on by default) a press held through the wait opens that player's carousel,
//      in their own half, as soon as the split is back: the quick swap's session is shown the button as not held during
//      the wait, so it sees a fresh press when the wait ends. Off: the hold is stale then and a new press is needed.
//  S3  LICHII_COOP_LOCAL_QS_SETTLE_OWNER=0  (on by default) a carousel with no session (the world stopped while player
//      1's own L / R is held, and no quick swap session, no pause or minus press, cutscene, menu canvas or fade) is
//      player 1's alone: the other players' pads are not merged into controller 0 for it, so their B cannot close it.
//      The general menu merge is untouched for the pause and the other menus. It follows the quick swap's own owner
//      rule: with LICHII_COOP_LOCAL_QS_OWNER=0 (anyone works a carousel) S3 does nothing.
//  S4  LICHII_COOP_LOCAL_QS_SETTLE_CAP=0    (on by default) a wait never lasts more than 8000 ms: if the split is still
//      not back by then (player 2 not made again in some scene), L / R go to the game as before until the next load.
//      Off: the wait lasts as long as the load moment does.
// The wait (S1) only runs while the quick swap itself runs (Runs: local co-op and at least one of its switches on), as
// only the quick swap publishes the guard that ends it. With every quick swap switch off (its rollback) there is no
// wait at all, as before.
//
// Threads: Step on the calc thread (Game::See, before the quick swap's own Step), Pad / Extra on the calc thread, P1 / Word /
// NoMerge on the game's input thread (Game::MenuMerge). They share atomics only. Standard C++ only, so the tests build
// it (tests/lichii/local_qs_settle_test.cpp).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "coop_local_moments.h"
#include "coop_local_quickswap.h"

namespace CoopLocalQsSettle {

inline constexpr std::uint64_t kOpenButtons = CoopLocalQuickSwap::kOpenButtons;   // L | R, the quick select
inline constexpr int kSeats = CoopLocalQuickSwap::kSeats;

struct Switches {
    bool on = true;      // S1: LICHII_COOP_LOCAL_QS_SETTLE=0 off (S2 and S3 with it)
    bool late = true;    // S2: LICHII_COOP_LOCAL_QS_SETTLE_LATE=0 off
    bool owner = true;   // S3: LICHII_COOP_LOCAL_QS_SETTLE_OWNER=0 off
    bool cap = true;     // S4: LICHII_COOP_LOCAL_QS_SETTLE_CAP=0 off
    std::int64_t cap_ms = 8000;

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        Switches s;
        s.on = !off("LICHII_COOP_LOCAL_QS_SETTLE");
        s.late = s.on && !off("LICHII_COOP_LOCAL_QS_SETTLE_LATE");
        s.owner = s.on && !off("LICHII_COOP_LOCAL_QS_SETTLE_OWNER");
        s.cap = s.on && !off("LICHII_COOP_LOCAL_QS_SETTLE_CAP");
        return s;
    }
};

// The load moments the quick swap waits out: a Link is in play, but the split is not back yet.
inline bool LoadLike(CoopLocalMoments::Why w) {
    using W = CoopLocalMoments::Why;
    return w == W::scene || w == W::joining || w == W::settle;
}

// Whether the wait may run at all: local co-op (CoopLocalQuickSwap::Live::In::local) with the quick swap running. Only
// the quick swap publishes the guard that ends the wait; with every one of its switches off it never does.
inline bool Runs(bool local, const CoopLocalQuickSwap::Switches& qs) { return local && qs.Any(); }

// What the calc thread knows when the quick swap steps (before its own Step).
struct In {
    bool local = false;      // Runs: local co-op with a Link in play, the split wanted, and the quick swap running
    bool load = false;       // the views were whole last frame for a load moment (LoadLike)
    const char* why = "";    // its words, for the log
    bool other = false;      // plus / minus pressed, a cutscene or talk, another keep-whole screen (Live::In::stop)
    bool screen = false;     // another keep-whole screen (the pause, a system menu, a fade) was drawn in the last 2 frames
    bool guard = false;      // the quick swap's published guard (CoopLocalQuickSwap::Live::Now().guard): it can start now
    bool owner_rule = true;  // the quick swap's own owner rule (F4a, LICHII_COOP_LOCAL_QS_OWNER): S3 follows it
    std::int64_t now_ms = 0; // the calc thread's clock (S4)
};
struct Out {
    bool wait = false;       // L / R are held back now
    bool began = false, ended = false;
    bool capped = false;     // S4 ended it this frame
    std::vector<std::string> notes;   // for the log
};

class Live {
public:
    explicit Live(Switches sw = Switches::FromEnv()) : sw_(sw) {}
    const Switches& Switch() const { return sw_; }

    // The calc thread, each frame, before the quick swap's own Step.
    Out Step(const In& in) {
        Out o;
        polls_.store(0, std::memory_order_relaxed);
        const bool was = wait_;
        bool capped_now = false;
        if (!sw_.on || !in.local || in.other) wait_ = false, capped_ = false;
        else if (capped_) wait_ = false, capped_ = in.load;   // (S4: no new wait until this load moment is over)
        else if (in.load) wait_ = true;
        else if (wait_ && in.guard) wait_ = false;   // (the quick swap's own guard holds the next press back now)
        if (wait_ && !was) since_ms_ = in.now_ms;
        if (wait_ && sw_.cap && sw_.cap_ms > 0 && in.now_ms - since_ms_ >= sw_.cap_ms)
            wait_ = false, capped_ = in.load, capped_now = true;
        o.capped = capped_now;
        load_ = sw_.on && in.local && !in.other && in.load && !capped_;
        const bool merge_ok = !sw_.owner || !in.owner_rule || !in.local || in.screen || in.other;
        state_.store((wait_ ? kWait : 0u) | (load_ ? kLoad : 0u) | (merge_ok ? kMergeOk : 0u) | (in.local ? kLocal : 0u),
                     std::memory_order_relaxed);
        o.wait = wait_;
        if (wait_ && !was) {
            o.began = true;
            held_back_.fill(0);
            p1_held_back_.store(0, std::memory_order_relaxed);
            if (said_ < kMostSaid)
                said_++, o.notes.push_back(std::string("quick swap: waits until the split is back (") + in.why +
                                           "): L and R are held back" +
                                           (sw_.late ? ", a press still held then opens that player's own carousel" : ""));
        } else if (!wait_ && was) {
            o.ended = true;
            held_back_[0] = p1_held_back_.exchange(0, std::memory_order_relaxed);
            std::string presses;
            for (int s = 0; s < kSeats; s++)
                if (held_back_[static_cast<std::size_t>(s)] > 0)
                    presses += (presses.empty() ? "" : ", ") + std::string("player ") + std::to_string(s + 1) + " " +
                               std::to_string(held_back_[static_cast<std::size_t>(s)]);
            if (said_ < kMostSaid)
                said_++, o.notes.push_back(std::string("quick swap: the wait is over (") +
                                           (in.other    ? std::string("a pause, a menu or a cutscene")
                                            : capped_now ? "the split is not back after " + std::to_string(sw_.cap_ms) +
                                                               " ms: L and R go to the game as before until the next load"
                                            : in.local   ? std::string("the split is back")
                                                         : std::string("no split")) +
                                           "), L and R work again; presses held back: " + (presses.empty() ? "none" : presses));
            held_back_.fill(0);
        }
        // (S3: said once per stretch)
        const std::uint32_t kept = no_merge_.exchange(0, std::memory_order_relaxed);
        if (kept > 0 && !kept_said_ && said_ < kMostSaid)
            said_++, kept_said_ = true,
                     o.notes.push_back("quick swap: player 1's carousel has no session (the world stopped with player 1's L or R "
                                       "held): the other players' pads are not merged in, only player 1's works it");
        if (kept == 0) kept_said_ = false;
        return o;
    }

    // The calc thread, after Step: an extra player's buttons as the quick swap's session sees them (S2: no L / R while
    // waiting, so a hold through the wait is a fresh press when it ends).
    std::uint64_t Extra(std::uint64_t buttons) const {
        return sw_.late && wait_ ? buttons & ~kOpenButtons : buttons;
    }
    // The calc thread, after Step, as each extra player's pad is read (`seat` 1..kSeats-1, `there`: the pad was read):
    // a press held back is counted for the log, and the buttons are given back as Extra has them.
    std::uint64_t Pad(int seat, bool there, std::uint64_t buttons) {
        if (seat >= 1 && seat < kSeats) {
            const std::size_t i = static_cast<std::size_t>(seat);
            const bool held = there && (buttons & kOpenButtons) != 0;
            if (wait_ && held && !extra_was_[i]) held_back_[i]++;
            extra_was_[i] = held;
        }
        return Extra(buttons);
    }

    // The game's input thread. `guard`: the quick swap's guard as published now. Waiting: the calc thread's wait, until
    // the guard is seen (a load moment itself always waits).
    bool Waiting(bool guard) const {
        // (the calc thread stopped stepping, as the quick swap's own kStalePolls: nothing is held back then)
        if (polls_.load(std::memory_order_relaxed) > kStalePolls) return false;
        const std::uint32_t s = state_.load(std::memory_order_relaxed);
        return (s & kWait) != 0 && ((s & kLoad) != 0 || !guard);
    }
    // Player 1's own word, at the top of Game::MenuMerge (S2: before the quick swap reads it, so its session sees the
    // hold as fresh once the wait is over). Without S2 the word is left for Word.
    std::uint64_t P1(std::uint64_t word, bool guard) const {
        if (!sw_.on) return word;
        polls_.fetch_add(1, std::memory_order_relaxed);
        const bool wait = Waiting(guard);
        const std::uint64_t was = p1_was_.exchange(wait ? word & kOpenButtons : 0, std::memory_order_relaxed);
        if (wait && (word & kOpenButtons & ~was) != 0) p1_held_back_.fetch_add(1, std::memory_order_relaxed);
        return sw_.late && wait ? word & ~kOpenButtons : word;
    }
    // Controller 0's word as the game gets it, at Game::MenuMerge's end: no L / R while waiting (also an extra pad's
    // merged in by the menu merge, and an extra player's from her session).
    std::uint64_t Word(std::uint64_t word, bool guard) const {
        return sw_.on && Waiting(guard) ? word & ~kOpenButtons : word;
    }
    // S3, the game's input thread: whether the menu merge is to be left out this poll. `word`: controller 0's word
    // before the merge; `owner`: the quick swap session's owner (-1: none); `merge_on`: the merge would run.
    bool NoMerge(std::uint64_t word, int owner, bool merge_on) const {
        if (!sw_.owner || !merge_on || owner >= 0 || (word & kOpenButtons) == 0) return false;
        const std::uint32_t s = state_.load(std::memory_order_relaxed);
        if ((s & kLocal) == 0 || (s & kMergeOk) != 0) return false;
        no_merge_.fetch_add(1, std::memory_order_relaxed);
        return true;
    }

    bool Now() const { return wait_; }
    void Reset() {
        wait_ = load_ = false, kept_said_ = false, capped_ = false, since_ms_ = 0;
        state_.store(0, std::memory_order_relaxed);
        p1_was_.store(0, std::memory_order_relaxed), p1_held_back_.store(0, std::memory_order_relaxed);
        no_merge_.store(0, std::memory_order_relaxed), polls_.store(0, std::memory_order_relaxed);
        held_back_.fill(0), extra_was_ = {};
    }

private:
    static constexpr std::uint32_t kWait = 1, kLoad = 2, kMergeOk = 4, kLocal = 8;
    static constexpr int kMostSaid = 400;
    static constexpr std::uint32_t kStalePolls = CoopLocalQuickSwap::kStalePolls;   // pad polls with no calc frame
    Switches sw_;
    bool wait_ = false, load_ = false, kept_said_ = false, capped_ = false;
    std::int64_t since_ms_ = 0;   // (S4: when this wait began)
    int said_ = 0;
    std::array<std::uint32_t, kSeats> held_back_{};
    std::array<bool, kSeats> extra_was_{};
    std::atomic<std::uint32_t> state_{0};
    mutable std::atomic<std::uint64_t> p1_was_{0};
    mutable std::atomic<std::uint32_t> p1_held_back_{0};
    mutable std::atomic<std::uint32_t> no_merge_{0};
    mutable std::atomic<std::uint32_t> polls_{0};
};

// The game's one (calc thread steps it; the input thread reads it).
inline Live& The() {
    static Live live;
    return live;
}

}  // namespace CoopLocalQsSettle
