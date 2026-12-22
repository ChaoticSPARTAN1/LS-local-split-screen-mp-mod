// SPDX-License-Identifier: GPL-3.0-or-later
// Local split's own sword and shield take-off (coop_unequip.h), part three: players 2 to 4's sword and shield buttons
// kept from their own Link, in the module alone (no game build, no kit patch 0118). Credit: ChaoticSPARTAN1.
//
// Why here: player 1's buttons are cleared in hos_coop_pad, before the game gets them (coop_unequip_block.h). The
// extra players' pads never pass through the module that way. But each extra player's Link reads its controller in
// the Player's pad read (main+0x574ab0), whose controller load is patch 0024's site 0 (hos_coop_local_ctl,
// coop_local_pad.h); right after that load it calls the controller's slot 4 and reads the words +0x8 (held), +0xc and
// +0x114 once (main+0x574b88, +0x574b8c), then loads the controller again at site 1 for the sticks (main+0x574f20),
// on the same thread (fairy-full's listing scratch/re2/a_80594ab0.txt; the round-3 Z guard, coop_local_fairy_aim.h,
// works the same way and passed its rounds). So, while that player's sword or shield is off and the picture is split
// (the Gate's rule, coop_unequip_block.h):
//   - at site 0 the blocked game bits are cleared in those words of THAT player's own controller (never player 1's,
//     never the controller the game loaded), and
//   - at site 1 the very bits that were cleared are put back.
// The window is the Player's own read: the menus, player 1 and everything else see the controller as the game made
// it. The AI nodes' copies (wraps 20 and 21, coop_local_game.cpp NodeWrap) get the same mask.
//
// The game's bits (the controller's own order, read from the same listing: A 0, B 1, ZL 2, X 3, Y 4, ZR 5, ...):
//   sword  bit 1 (B) [inferred from the code: bits 0 and 1 of +0x8 go straight into the Player's hold mask bits 0, 1];
//   shield NOT known (Ocarina of Time's R; which of the controller's bits 6, 13, 14 is R is not proven).
// BitLearner reads them from the game: each frame of split play, for each player whose pad is not blocked, the Npad
// buttons held (their pad, as the module reads it) beside that player's controller words +0x8 and +0x114. A game bit
// that is set on at least 90 % of the clean frames an Npad button is held and on at most 5 % of the clean frames it is
// not, after 3 presses, is that button's bit (one log line). A clean frame: the button the same as on the frame
// before (a pad read and the game's controller update can be a frame apart). A learned bit wins over the sword's
// default. LICHII_COOP_UNEQUIP_GAME_SWORD / _SHIELD (0x-hex game bits, or `npad` = the Npad bit itself) win over both.
// Until the shield's bit is known the shield is not blocked for players 2 to 4 (one log line says so); player 1's is
// blocked from the start (hos_coop_pad works in Npad bits).
//
// Switches (read once; the master stays LICHII_COOP_UNEQUIP, and LICHII_COOP_UNEQUIP_BLOCK=0 turns the whole block off):
//   LICHII_COOP_UNEQUIP_PAD_STRIP=0       players 2 to 4 are not blocked (their controllers are never written)
//   LICHII_COOP_UNEQUIP_GAME_SWORD=0x<hex> the game's bits of the sword's buttons (or `npad`); unset: learned, else 0x2
//   LICHII_COOP_UNEQUIP_GAME_SHIELD=0x<hex> the same for the shield; unset: learned, else none
//
// Header only, no game: the module and the tests use it.
#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string_view>

namespace CoopUnequipPad {

inline constexpr int kSeats = 4;          // player 1 and three extra players (coop_unequip.h kSeats)
inline constexpr int kNpadButtons = 16;   // coop_unequip_block.h npad::kButtons

// The controller's button words the Player's pad read takes (main+0x574b88, +0x574b8c): all three lose the bits.
inline constexpr std::array<std::uint64_t, 3> kWords{0x8, 0xc, 0x114};
// The words the learner compares with the pad (held-like; +0xc never passes the 90 % on a press of a few frames).
inline constexpr std::uint64_t kLearnHeld = 0x8, kLearn114 = 0x114;
inline constexpr std::uint64_t kComponentActor = 0x18;   // as CoopLocalPad::addr::kComponentActor
// The sword's game bit before any is learned (B: bit 1, see above).
inline constexpr std::uint32_t kSwordDefault = 1u << 1;

// "0x2", "0x4000", "npad", "NPAD": a game-bit mask for a piece; nullopt for anything else (learned then). The 0x is
// required, so a button's name ("B") is never read as hex.
struct GameBits {
    bool npad = false;          // the Npad bit itself
    std::uint32_t mask = 0;     // or these game bits
    bool operator==(const GameBits&) const = default;
};
inline std::optional<GameBits> GameBitsFrom(const char* text) {
    if (text == nullptr || *text == 0) return std::nullopt;
    const std::string_view v(text);
    if (v == "npad" || v == "NPAD") return GameBits{true, 0};
    if (v.size() < 3 || v[0] != '0' || (v[1] != 'x' && v[1] != 'X')) return std::nullopt;
    const std::string_view h = v.substr(2);
    if (h.size() > 8) return std::nullopt;
    std::uint32_t m = 0;
    for (const char c : h) {
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return std::nullopt;
        m = m * 16 + static_cast<std::uint32_t>(d);
    }
    return GameBits{false, m};
}

struct Switches {
    bool strip = true;                   // LICHII_COOP_UNEQUIP_PAD_STRIP
    std::optional<GameBits> sword;       // LICHII_COOP_UNEQUIP_GAME_SWORD
    std::optional<GameBits> shield;      // LICHII_COOP_UNEQUIP_GAME_SHIELD
    static Switches From(const char* strip, const char* sword, const char* shield) {
        Switches s;
        if (strip != nullptr) s.strip = !(std::string_view(strip) == "0" || std::string_view(strip) == "off");
        s.sword = GameBitsFrom(sword);
        s.shield = GameBitsFrom(shield);
        return s;
    }
    static Switches FromEnv() {
        return From(std::getenv("LICHII_COOP_UNEQUIP_PAD_STRIP"), std::getenv("LICHII_COOP_UNEQUIP_GAME_SWORD"),
                    std::getenv("LICHII_COOP_UNEQUIP_GAME_SHIELD"));
    }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// Which game bit each Npad button is, read from the game (calc thread only).
class BitLearner {
public:
    static constexpr int kPresses = 3;       // separate presses needed
    static constexpr int kOnFrames = 6;      // clean frames held needed
    static constexpr int kOffFrames = 30;    // clean frames not held needed
    // One player's frame: the Npad buttons held (before any block) and that player's controller words +0x8, +0x114.
    // Returns the Npad bits whose game bit was read THIS frame.
    std::uint64_t See(int seat, std::uint64_t npad_held, std::uint32_t held, std::uint32_t w114) {
        if (seat < 0 || seat >= kSeats) return 0;
        const auto k = static_cast<std::size_t>(seat);
        std::uint64_t learned_now = 0;
        if (primed_[k]) {
            const std::uint32_t words[2] = {held, w114};
            for (int i = 0; i < kNpadButtons; ++i) {
                Stat& s = stats_[static_cast<std::size_t>(i)];
                if (s.bit >= 0) continue;
                const bool now = (npad_held >> i) & 1u, was = (prev_[k] >> i) & 1u;
                if (now && !was) ++s.presses;
                if (now != was) continue;   // (an edge: the game's update may be a frame off)
                if (now) ++s.on; else ++s.off;
                for (int w = 0; w < 2; ++w)
                    for (int j = 0; j < 32; ++j)
                        if ((words[w] >> j) & 1u) {
                            if (now) ++s.on_set[static_cast<std::size_t>(w)][static_cast<std::size_t>(j)];
                            else ++s.off_set[static_cast<std::size_t>(w)][static_cast<std::size_t>(j)];
                        }
                if (s.presses < kPresses || s.on < kOnFrames || s.off < kOffFrames) continue;
                std::uint32_t cand = 0;
                for (int w = 0; w < 2; ++w)
                    for (int j = 0; j < 32; ++j) {
                        const std::uint32_t on = s.on_set[static_cast<std::size_t>(w)][static_cast<std::size_t>(j)];
                        const std::uint32_t off = s.off_set[static_cast<std::size_t>(w)][static_cast<std::size_t>(j)];
                        if (on * 10 >= s.on * 9 && off * 20 <= s.off) cand |= 1u << j;
                    }
                if (std::popcount(cand) == 1) {
                    s.bit = std::countr_zero(cand);
                    learned_now |= 1ull << i;
                } else if (cand != 0) {
                    ambiguous_ |= 1ull << i;   // (two game bits follow it, two buttons held together: more frames)
                }
            }
        }
        prev_[k] = npad_held;
        primed_[k] = true;
        return learned_now;
    }
    // The game bit of Npad button `i`, -1 not read yet.
    int Bit(int i) const { return i >= 0 && i < kNpadButtons ? stats_[static_cast<std::size_t>(i)].bit : -1; }
    // The game bits of the Npad buttons in `npad`; `unknown` gets those not read yet.
    std::uint32_t GameMask(std::uint64_t npad, std::uint64_t* unknown = nullptr) const {
        std::uint32_t m = 0;
        std::uint64_t u = 0;
        for (int i = 0; i < kNpadButtons; ++i) {
            if (((npad >> i) & 1u) == 0) continue;
            const int b = Bit(i);
            if (b >= 0) m |= 1u << b; else u |= 1ull << i;
        }
        if (unknown != nullptr) *unknown = u;
        return m;
    }
    std::uint64_t Ambiguous() const { return ambiguous_; }
    int Presses(int i) const { return i >= 0 && i < kNpadButtons ? stats_[static_cast<std::size_t>(i)].presses : 0; }

private:
    struct Stat {
        int bit = -1;
        int presses = 0;
        std::uint32_t on = 0, off = 0;
        std::array<std::array<std::uint32_t, 32>, 2> on_set{}, off_set{};
    };
    std::array<Stat, kNpadButtons> stats_{};
    std::array<std::uint64_t, kSeats> prev_{};
    std::array<bool, kSeats> primed_{};
    std::uint64_t ambiguous_ = 0;
};

// The game bits for one piece's Npad buttons: the variable's (`npad`: the Npad bits themselves, as game bits), else
// the learned ones, else `fallback` for the Npad buttons not read yet (0 for none). `unknown`: the Npad buttons left
// unblocked (not read and no fallback).
inline std::uint32_t PieceMask(const std::optional<GameBits>& set, std::uint64_t npad, const BitLearner& learned,
                               std::uint32_t fallback, std::uint64_t* unknown) {
    if (unknown != nullptr) *unknown = 0;
    if (npad == 0) return 0;
    if (set) return set->npad ? static_cast<std::uint32_t>(npad & 0xffffu) : set->mask;
    std::uint64_t u = 0;
    std::uint32_t m = learned.GameMask(npad, &u);
    if (u != 0 && fallback != 0) {
        m |= fallback;
        u = 0;
    }
    if (unknown != nullptr) *unknown = u;
    return m;
}

// The strip itself (any game thread at patch 0024's Link sites; the calc thread sets the masks). Lock-free masks; one
// small lock for what was taken out (a Link's two sites run on one thread, two Links may run at once).
class Strip {
public:
    // Calc thread, each frame: the game bits seat k's Link must not get (0: nothing taken).
    void SetMask(int seat, std::uint32_t game_mask) {
        if (seat >= 1 && seat < kSeats) masks_[static_cast<std::size_t>(seat)].store(game_mask, std::memory_order_relaxed);
        std::uint32_t any = 0;
        for (int k = 1; k < kSeats; ++k) any |= masks_[static_cast<std::size_t>(k)].load(std::memory_order_relaxed);
        any_.store(any != 0, std::memory_order_relaxed);
    }
    std::uint32_t Mask(int seat) const {
        return seat >= 1 && seat < kSeats ? masks_[static_cast<std::size_t>(seat)].load(std::memory_order_relaxed) : 0;
    }
    // The cheap first check of every Link read: nothing taken out and nothing to put back.
    bool Idle() const { return !any_.load(std::memory_order_relaxed) && pending_.load(std::memory_order_relaxed) == 0; }

    // Patch 0024's Link sites. `site` 0: the buttons (take out), 1: the sticks (put back). `seat` the reading Link's
    // player (1 to 3; 0 or a remote Link: nothing). `controller`: what this read takes; `first`: what the game loaded
    // (player 1's controller 0: never written). `read` / `write`: guest memory, (address, bytes, size) -> bool.
    template <typename R, typename W>
    void OnLinkRead(int site, int seat, std::uint64_t controller, std::uint64_t first, R&& read, W&& write) {
        if (seat < 1 || seat >= kSeats || (site != 0 && site != 1)) return;
        std::lock_guard lock(mutex_);
        Saved& s = saved_[static_cast<std::size_t>(seat)];
        if (site == 1) {
            PutBack(s, read, write);
            return;
        }
        if (s.controller != 0) {
            // No stick read came after the last take-out: the game has filled the controller anew since.
            s = Saved{};
            pending_.fetch_sub(1, std::memory_order_relaxed);
            dropped_.fetch_add(1, std::memory_order_relaxed);
        }
        const std::uint32_t mask = Mask(seat);
        if (mask == 0 || controller == 0 || controller == first) return;
        Saved now;
        bool any = false;
        for (std::size_t i = 0; i < kWords.size(); ++i) {
            std::uint32_t word = 0;
            if (!read(controller + kWords[i], &word, sizeof(word)) || (word & mask) == 0) continue;
            const std::uint32_t taken = word & mask;
            const std::uint32_t left = word & ~mask;
            if (!write(controller + kWords[i], &left, sizeof(left))) continue;
            now.removed[i] = taken;
            any = true;
        }
        if (any) {
            now.controller = controller;
            s = now;
            pending_.fetch_add(1, std::memory_order_relaxed);
            taken_[static_cast<std::size_t>(seat)].fetch_add(1, std::memory_order_relaxed);
        }
    }
    // Reads of seat k with a blocked bit taken out; put back at the stick read; left without one (counts, the log).
    std::uint64_t Taken(int seat) const { return Count(taken_, seat); }
    std::uint64_t GivenBack() const { return given_back_.load(std::memory_order_relaxed); }
    std::uint64_t Dropped() const { return dropped_.load(std::memory_order_relaxed); }

private:
    struct Saved {
        std::uint64_t controller = 0;
        std::array<std::uint32_t, kWords.size()> removed{};
    };
    template <typename R, typename W>
    void PutBack(Saved& s, R&& read, W&& write) {
        if (s.controller == 0) return;
        for (std::size_t i = 0; i < kWords.size(); ++i) {
            std::uint32_t word = 0;
            if (s.removed[i] == 0 || !read(s.controller + kWords[i], &word, sizeof(word))) continue;
            word |= s.removed[i];
            write(s.controller + kWords[i], &word, sizeof(word));
        }
        s = Saved{};
        pending_.fetch_sub(1, std::memory_order_relaxed);
        given_back_.fetch_add(1, std::memory_order_relaxed);
    }
    static std::uint64_t Count(const std::array<std::atomic<std::uint64_t>, kSeats>& a, int seat) {
        return seat >= 0 && seat < kSeats ? a[static_cast<std::size_t>(seat)].load(std::memory_order_relaxed) : 0;
    }
    std::array<std::atomic<std::uint32_t>, kSeats> masks_{};
    std::atomic<bool> any_{false};
    std::atomic<int> pending_{0};
    std::mutex mutex_;
    std::array<Saved, kSeats> saved_{};
    std::array<std::atomic<std::uint64_t>, kSeats> taken_{};
    std::atomic<std::uint64_t> given_back_{0}, dropped_{0};
};

inline Strip& TheStrip() {
    static Strip s;
    return s;
}

// coop_local_game.cpp, Game::PadCtl, after the router chose: a Link site's read. `players.Of(actor)`: the local
// player whose Player that actor is (0: player 1's or a remote one's). Cheap when nothing is blocked.
template <typename Players, typename R, typename W>
void OnLinkSite(int site, std::uint64_t component, std::uint64_t chosen, std::uint64_t first, const Players& players,
                R&& read, W&& write) {
    Strip& strip = TheStrip();
    if ((site != 0 && site != 1) || component == 0 || strip.Idle()) return;
    std::uint64_t actor = 0;
    if (!read(component + kComponentActor, &actor, sizeof(actor))) return;
    const int seat = players.Of(actor);
    if (seat == 0) return;
    strip.OnLinkRead(site, seat, chosen, first, read, write);
}

}  // namespace CoopUnequipPad
