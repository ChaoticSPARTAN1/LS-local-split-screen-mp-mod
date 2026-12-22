// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the Ocarina that player 2's d-pad opens. Credit: ChaoticSPARTAN1.
//
// What the game does (round saa2, Coop-v3/SARIA-ITEMS.md): player 2's d-pad left reaches the game's menu read (patch
// 0024's site 2 hands her controller to the menus' opener), and the game starts its free Ocarina play on its FIRST
// Player, Link (player 1): the whole-screen Ocarina, Link's notes. The notes and the B that puts it away are then read
// by player 1's Link from controller 0 (the Player's own read), so her presses never reached it: her B could not
// close it and it stayed open into the next steps.
//
// What this file does, only while local co-op has a second player in play and only for an Ocarina SHE opened:
//   LICHII_COOP_LOCAL_OCARINA_P2=own (default)  the Ocarina is hers to play and to close: from the frame player 1's
//                                  Link plays an Ocarina command that her d-pad press started, controller 0's word
//                                  (hos_coop_pad) is her pad's Ocarina buttons (A, B, X, Y, L, R, ZL, ZR, the d-pad,
//                                  both sticks) and player 1's pad is left out but for plus and minus. Her B goes to
//                                  the game (the game puts the Ocarina away). Only once the input thread has really
//                                  passed her B on (b_sent_) and she let it go (or it was passed on for kBPolls polls)
//                                  is nothing of hers put in any more: player 1's pad is his again at once. If the
//                                  Ocarina is still up kRetryFrames calc frames after that (her B came too early for
//                                  the game, or was lost), her pad works it again and she can press B once more.
//   LICHII_COOP_LOCAL_OCARINA_P2=close  her d-pad opens nothing that stays: B is pressed on controller 0 for a few
//                                  polls as soon as the Ocarina is seen (up to 3 tries), so it goes away at once.
//   LICHII_COOP_LOCAL_OCARINA_P2=0  off: as before (Link's Ocarina, only player 1 can close it).
// Whose is it: player 2's d-pad press within kOwnWindow calc frames before the Ocarina command starts, later than
// any d-pad or item press of player 1's. An Ocarina player 1 opened (his d-pad, his item button) is never touched.
//
// RC2 (rc2-holds): round sak9 (kid) logged no `ocarina:` line at all: nothing showed whether her d-pad press was
// seen and the game opened nothing. Now a press of hers that no Ocarina command follows within kOwnWindow frames is
// said once (up to kNothingNotes): `ocarina: player 2's d-pad <dir> opened nothing in 45 frames (player 1's Link
// plays '<anim>')`. A kid whose Fairy Ocarina was only flagged in mid-scene has no Ocarina piece yet (sak9's
// HeldList names no Item_Ocarina_*); the round asks player 1's own d-pad first (BUILD-READY.md).
//
// Not done here (needs the game's code): her OWN Player playing the Ocarina in her half. Link plays it; the picture is
// the game's whole-screen Ocarina, as when player 1 plays.
//
// Threads: Step on the calc thread; OnPad on the game's input thread (hos_coop_pad). They share atomics only.
// Standard C++ only, so the tests build it (tests/lichii/local_ocarina_p2_test.cpp).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_input.h"
#include "coop_local_minigame.h"
#include "coop_local_ocarina_self.h"   // (a local Saria's own Ocarina: her d-pad never opens the game's)

namespace CoopLocalOcarinaP2 {

inline constexpr int kSeats = CoopLocalInput::kMostExtra + 1;
// Switch NpadButton bits (hos_coop_pad's word).
inline constexpr std::uint64_t kB = 1ull << 1, kZR = 1ull << 9, kPlus = 1ull << 10, kMinus = 1ull << 11;
inline constexpr std::uint64_t kDpad = 0xfull << 12;
inline constexpr std::uint64_t kMenuButtons = kPlus | kMinus;
// What the Ocarina may need of its player's pad: A, B, X, Y, L, R, ZL, ZR, the d-pad, both sticks as buttons. Never
// plus, minus or the stick clicks.
inline constexpr std::uint64_t kOcarinaButtons = 0xfull | (0xfull << 6) | kDpad | (0xffull << 16);
inline constexpr std::uint32_t kOwnWindow = 45;      // calc frames between her press and the Ocarina command
inline constexpr std::uint32_t kEndFrames = 3;       // frames with no Ocarina command before it counts as gone
inline constexpr std::uint32_t kClosePolls = 4;      // (close) polls B is held on controller 0
inline constexpr std::uint32_t kCloseRetry = 60;     // (close) calc frames before B is tried again
inline constexpr int kCloseTries = 3;
inline constexpr std::uint32_t kBPolls = 4;          // (own) polls her B is passed on before it counts, even held
inline constexpr std::uint32_t kRetryFrames = 30;    // (own) calc frames still up after her B: her pad works it again
inline constexpr int kNothingNotes = 8;              // (RC2) "opened nothing" lines at most
inline const char* DpadName(std::uint64_t bits) {
    return (bits & (1ull << 12)) ? "left" : (bits & (1ull << 13)) ? "up" : (bits & (1ull << 14)) ? "right" : (bits & (1ull << 15)) ? "down" : "?";
}

enum class Mode : std::uint8_t { off, own, close };

struct Switches {
    Mode mode = Mode::own;
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        Switches s;
        const char* v = get("LICHII_COOP_LOCAL_OCARINA_P2");
        if (v != nullptr && std::strcmp(v, "0") == 0) s.mode = Mode::off;
        else if (v != nullptr && std::strcmp(v, "close") == 0) s.mode = Mode::close;
        return s;
    }
};

// Player 1's Link plays the Ocarina (its AS command, as CoopOcarina::HandBind::Playing reads a puppet's).
inline bool PlaysOcarina(std::optional<std::string_view> anim) {
    return anim && anim->find("Ocarina") != std::string_view::npos;
}

// What the calc thread tells the input thread.
struct Snapshot {
    bool on = false;      // local co-op with a second player in play
    int owner = -1;       // the seat whose Ocarina is up (own: her pad works it); -1 none
    bool closing = false; // her B went to the game: nothing of hers is put in any more
    std::uint32_t close_seq = 0;   // (close) a new value: hold B on controller 0 for kClosePolls polls
    std::uint32_t Pack() const {
        return (on ? 1u : 0u) | (closing ? 2u : 0u) | (static_cast<std::uint32_t>(owner + 1) << 8) | ((close_seq & 0xffu) << 16);
    }
    static Snapshot Unpack(std::uint32_t v) {
        Snapshot s;
        s.on = v & 1u, s.closing = v & 2u;
        s.owner = static_cast<int>((v >> 8) & 0xffu) - 1;
        if (s.owner >= kSeats) s.owner = -1;
        s.close_seq = (v >> 16) & 0xffu;
        return s;
    }
};

class Live {
public:
    explicit Live(Switches sw = {}) : sw_(sw) {}
    const Switches& Switch() const { return sw_; }
    // (coop_local_hotkey_p2.h) Player 1's Npad word as the input thread last gave it (before this file's change).
    std::uint64_t P1Raw() const { return p1_raw_.load(std::memory_order_relaxed); }

    struct In {
        bool local = false;                         // local co-op with an extra player in play, in a game
        std::optional<std::string_view> p1_anim;    // player 1's Link's AS command (none: not read)
        std::array<std::uint64_t, CoopLocalInput::kMostExtra> extra{};   // each extra player's pad now (0: none)
        std::array<bool, CoopLocalInput::kMostExtra> in_play{};
    };
    struct Out {
        int owner = -1;
        std::vector<std::string> notes;
    };

    // The calc thread, each frame.
    Out Step(const In& in) {
        Out o;
        frame_++;
        p1_anim_.assign(in.p1_anim ? *in.p1_anim : std::string_view());   // (rc2-auto-9: coop_local_ocarina_half.h)
        if (sw_.mode == Mode::off || !in.local) {
            if (owner_ >= 0 || snap_.load(std::memory_order_relaxed) != 0) owner_ = -1, closing_ = false;
            b_sent_.store(0, std::memory_order_relaxed);
            snap_.store(0, std::memory_order_relaxed);
            was_ = {}, last_ = {}, up_ = false, gone_ = 0, wait_ = {};
            return o;
        }
        // presses: player 1's from the input thread's raw word, the extra players' from their own pads
        const std::uint64_t p1 = p1_raw_.load(std::memory_order_relaxed);
        std::array<std::uint64_t, kSeats> now{};
        now[0] = p1 & (kDpad | kZR);
        for (int k = 1; k < kSeats; k++)
            now[I(k)] = in.in_play[I(k - 1)] ? in.extra[I(k - 1)] & (kDpad | kB) : 0;
        for (int s = 0; s < kSeats; s++) {
            const std::uint64_t rise = now[I(s)] & ~was_[I(s)];
            const std::uint64_t opens = s == 0 ? (kDpad | kZR) : kDpad;
            if ((rise & opens) != 0) last_[I(s)] = frame_;
            if (s >= 1 && (rise & kDpad) != 0) wait_[I(s)] = frame_, wait_dir_[I(s)] = rise & kDpad;   // (RC2)
        }
        was_ = now;
        const bool up = PlaysOcarina(in.p1_anim);
        if (up && !up_ && owner_ < 0) {   // (the Ocarina command starts: whose press was it)
            int who = 0;
            std::uint64_t best = last_[0];
            for (int k = 1; k < kSeats; k++)
                if (in.in_play[I(k - 1)] && last_[I(k)] != 0 && last_[I(k)] > best && last_[I(k)] + kOwnWindow >= frame_)
                    who = k, best = last_[I(k)];
            if (who >= 1) {
                owner_ = who, closing_ = false, tries_ = 0, asked_at_ = 0;
                // (the snapshot still says no owner, so OnPad does not write b_sent_ now)
                b_sent_.store(0, std::memory_order_relaxed);
                o.notes.push_back("ocarina: player " + std::to_string(who + 1) + "'s d-pad opened Link's Ocarina: " +
                                  (sw_.mode == Mode::own ? "her pad plays it and her B puts it away (player 1's pad waits)"
                                                         : "it is put away at once (B on controller 0)"));
                if (sw_.mode == Mode::close) Ask(o);
            }
        }
        // (RC2) her press that nothing followed
        for (int k = 1; k < kSeats; k++) {
            if (wait_[I(k)] == 0) continue;
            if (up || owner_ >= 0) wait_[I(k)] = 0;
            else if (frame_ > wait_[I(k)] + kOwnWindow) {
                wait_[I(k)] = 0;
                if (nothing_said_ < kNothingNotes) {
                    nothing_said_++;
                    o.notes.push_back("ocarina: player " + std::to_string(k + 1) + "'s d-pad " + DpadName(wait_dir_[I(k)]) +
                                      " opened nothing in " + std::to_string(kOwnWindow) + " frames (player 1's Link plays '" +
                                      std::string(in.p1_anim ? *in.p1_anim : std::string_view("?")) + "')");
                }
            }
        }
        if (up) gone_ = 0;
        else if (up_ || gone_ > 0) gone_++;
        up_ = up;
        if (owner_ >= 0) {
            if (!in.in_play[I(owner_ - 1)]) {
                o.notes.push_back("ocarina: player " + std::to_string(owner_ + 1) + " left: the Ocarina is player 1's");
                owner_ = -1;
            } else if (!up && gone_ >= kEndFrames && !CoopLocalMinigame::The().P2Owns()) {
                o.notes.push_back("ocarina: Link's Ocarina is put away (player " + std::to_string(owner_ + 1) + "'s)");
                owner_ = -1;
            } else if (sw_.mode == Mode::own && !closing_) {
                // her B counts only once the input thread passed it on to controller 0 (never on Step's own read
                // of her pad: the next poll may come after this step), and she let it go or it went out kBPolls times
                const std::uint32_t sent = b_sent_.load(std::memory_order_relaxed);
                if (sent > 0 && ((now[I(owner_)] & kB) == 0 || sent >= kBPolls)) {
                    closing_ = true, closed_at_ = frame_;
                    o.notes.push_back("ocarina: player " + std::to_string(owner_ + 1) + " pressed B: the game puts it away");
                }
            } else if (sw_.mode == Mode::own && closing_ && up && frame_ - closed_at_ >= kRetryFrames) {
                // still up: her B came too early for the game (or was lost). OnPad does not write b_sent_ while
                // closing, so it can be reset before the publish below.
                closing_ = false;
                b_sent_.store(0, std::memory_order_relaxed);
                o.notes.push_back("ocarina: still up " + std::to_string(kRetryFrames) + " frames after player " +
                                  std::to_string(owner_ + 1) + "'s B: her pad works it again (press B once more)");
            } else if (sw_.mode == Mode::close && up && frame_ - asked_at_ >= kCloseRetry) {
                if (tries_ < kCloseTries) Ask(o);
                else if (tries_ == kCloseTries) {
                    tries_++;
                    o.notes.push_back("ocarina: still up after " + std::to_string(kCloseTries) +
                                      " B presses: left to the players");
                    closing_ = true;
                }
            }
        }
        if (owner_ < 0) closing_ = false;
        Snapshot s;
        s.on = true, s.owner = owner_, s.closing = closing_, s.close_seq = seq_;
        snap_.store(s.Pack(), std::memory_order_relaxed);
        o.owner = owner_;
        return o;
    }

    // The game's input thread (hos_coop_pad): player 1's word and sticks as the game gets them. `alone`: the general
    // menu merge must not run on this poll.
    std::uint64_t OnPad(std::uint64_t p1, std::int32_t p1_stick[4],
                        const std::function<bool(int, std::uint64_t*, std::int32_t*)>& read_extra, bool* alone,
                        const CoopLocalOcarinaSelf::Live& self = CoopLocalOcarinaSelf::The(), std::int64_t now_ms = 0) const {
        p1_raw_.store(p1, std::memory_order_relaxed);
        // (coop_local_ocarina_self.h point 7: a local Saria hands her own Ocarina over: her press is held on controller
        // 0 for a moment and the game opens its own. After p1_raw_ is kept: the press is hers, not player 1's)
        p1 = self.OnFirstPad(p1, now_ms != 0 ? now_ms : CoopLocalOcarinaSelf::NowMs());
        if (alone) *alone = false;
        const Snapshot s = Snapshot::Unpack(snap_.load(std::memory_order_relaxed));
        if (!s.on) return p1;
        if (sw_.mode == Mode::close) {
            const std::uint32_t seen = seq_seen_.load(std::memory_order_relaxed);
            if (s.close_seq != seen) {
                seq_seen_.store(s.close_seq, std::memory_order_relaxed);
                hold_.store(kClosePolls, std::memory_order_relaxed);
            }
            std::uint32_t h = hold_.load(std::memory_order_relaxed);
            if (h > 0) {
                hold_.store(h - 1, std::memory_order_relaxed);
                return p1 | kB;
            }
            return p1;
        }
        if (s.owner < 1 || s.closing || !read_extra) return p1;
        std::uint64_t b = 0;
        std::int32_t st[4] = {};
        if (!read_extra(s.owner, &b, st)) return p1;   // (her pad is gone: player 1's again)
        if (alone) *alone = true;
        if (p1_stick != nullptr) std::memcpy(p1_stick, st, sizeof st);
        if (sw_.mode == Mode::own && (b & kB) != 0) b_sent_.fetch_add(1, std::memory_order_relaxed);   // (her B is out)
        return (p1 & kMenuButtons) | (b & kOcarinaButtons);
    }

    int Owner() const { return owner_; }
    // (rc2-auto-9, coop_local_ocarina_half.h) The extra player whose d-pad press waits for an Ocarina command now (newer
    // than player 1's last d-pad or ZR press, within kOwnWindow frames; -1: none), and player 1's command as the last
    // Step read it ("": not read). The calc thread.
    int Pending() const {
        int who = -1;
        std::uint64_t best = 0;
        for (int k = 1; k < kSeats; k++)
            if (wait_[I(k)] != 0 && last_[I(k)] > last_[0] && frame_ <= wait_[I(k)] + kOwnWindow && wait_[I(k)] > best)
                who = k, best = wait_[I(k)];
        return who;
    }
    const std::string& P1Anim() const { return p1_anim_; }
    Snapshot Now() const { return Snapshot::Unpack(snap_.load(std::memory_order_relaxed)); }

private:
    static std::size_t I(int i) { return static_cast<std::size_t>(i); }
    void Ask(Out& o) {
        tries_++, asked_at_ = frame_, seq_ = (seq_ + 1) & 0xffu;
        if (seq_ == 0) seq_ = 1;
        o.notes.push_back("ocarina: B pressed for player " + std::to_string(owner_ + 1) + " (try " + std::to_string(tries_) + ")");
    }

    Switches sw_;
    std::uint64_t frame_ = 0;
    std::array<std::uint64_t, kSeats> was_{}, last_{}, wait_{}, wait_dir_{};
    int nothing_said_ = 0;
    std::string p1_anim_;   // (rc2-auto-9)
    bool up_ = false, closing_ = false;
    std::uint32_t gone_ = 0;
    int owner_ = -1, tries_ = 0;
    std::uint64_t asked_at_ = 0, closed_at_ = 0;
    std::uint32_t seq_ = 0;
    mutable std::atomic<std::uint64_t> p1_raw_{0};
    mutable std::atomic<std::uint32_t> seq_seen_{0}, hold_{0};
    mutable std::atomic<std::uint32_t> b_sent_{0};   // (own) polls that passed her B on since she owns it / since the retry
    std::atomic<std::uint32_t> snap_{0};
};

// The process's (the module's calc and input threads).
inline Live& The() {
    static Live live(Switches::FromEnv());
    return live;
}

}  // namespace CoopLocalOcarinaP2
