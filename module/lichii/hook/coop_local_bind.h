// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op: player 1 is the keyboard and mouse plus ONE controller, the first one player 1 presses a button on
// (ChaoticSPARTAN1, 2026-11-15: "extra controllers lying around do nothing"). ChaoticSPARTAN1 plays with two controllers, pad 1 for
// player 1 and pad 2 for player 2; the keyboard and mouse keep working for player 1 as before.
//
// Today (Hookshot patch 0016) player 1 gets the keyboard and every pad no local player took (the merged pad). The
// Binder keeps that until player 1 presses a button on a pad: that pad is player 1's from then on, and every other pad
// nobody took is parked: left out of player 1's merged pad and no Npad of the game's (Hookshot patch 0025,
// hos_coop_pad_take with npad 4). A parked pad can still be read (hos_coop_pad_read), so "press a button to join"
// still sees it, and a seat may take it. If player 1's pad goes away, every parked pad is given back and the first
// one pressed is player 1's again.
//
// Without patch 0025 (the take of npad 4 fails) at most one stray pad is kept out, as Npad No.4 (controller 3), which
// no Link reads; more strays then stay in player 1's merged pad, as today.
//
// Plain logic over the pads' list, run on the calc thread after the seats followed their pads
// (CoopLocalGame::Game::See); the takes it returns are done by the caller. Tested without a game.
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace CoopLocalBind {

inline constexpr int kParked = 4;    // hos_coop_pad_take's npad for "parked" (patch 0025)
inline constexpr int kFallback = 3;  // without 0025: Npad No.4

struct PadNow {
    int slot = 0;                 // place in SDL's list, from 1
    std::uint32_t serial = 0;     // its opening (0: none)
    std::string name;
    int npad = 0;                 // 0 in player 1's merged pad, 1 to 3 a seat's Npad, kParked parked
    bool used = false;            // a button pressed (or a stick moved) this frame: hos_coop_pad_read
};

struct Take {
    int slot = 0;
    std::uint32_t serial = 0;
    int npad = 0;
    bool operator==(const Take&) const = default;
};

class Binder {
public:
    explicit Binder(bool on = true) : on_(on) {}
    bool On() const { return on_; }
    std::optional<std::uint32_t> Bound() const { return bound_; }
    // Pre-seed Player 1's known pad opening serial (e.g. from the join watch) before P2's seat takes a pad.
    void Seed(std::uint32_t serial) {
        if (on_ && !bound_ && serial != 0) bound_ = serial, lost_ = false;
    }

    // One frame. `seats`: the openings seats hold now; `waiting`: the names of pads lost seats wait for (never parked:
    // their own pad coming back must stay free for them). Returns the takes to do now, in order; the caller reports
    // each one's result with Took (a failed park means no patch 0025: the fallback from then on).
    std::vector<Take> Step(const std::vector<PadNow>& pads, const std::vector<std::uint32_t>& seats,
                           const std::vector<std::string>& waiting) {
        std::vector<Take> out;
        if (!on_) return out;
        const auto has = [](const auto& v, const auto& x) { return std::find(v.begin(), v.end(), x) != v.end(); };
        if (bound_) {
            const bool there = std::any_of(pads.begin(), pads.end(), [&](const PadNow& p) { return p.serial == *bound_; });
            if (!there || has(seats, *bound_)) {   // (gone, or a seat took it: player 1 picks again)
                bound_.reset();
                lost_ = true;
            }
        }
        if (!bound_) {
            for (const PadNow& p : pads)   // (every parked pad back first: the first one pressed is player 1's)
                if (p.serial != 0 && IsParkedHere(p)) out.push_back({p.slot, p.serial, 0});
            for (const PadNow& p : pads) {
                if (p.serial == 0 || !p.used || has(seats, p.serial) || (p.npad != 0 && !IsParkedHere(p))) continue;
                bound_ = p.serial;
                lost_ = false;
                break;
            }
            if (!bound_) return out;
        }
        int fallback_used = 0;
        for (const PadNow& p : pads)
            if (p.npad == kFallback && !has(seats, p.serial)) fallback_used++;
        for (const PadNow& p : pads) {
            if (p.serial == 0 || p.serial == *bound_ || has(seats, p.serial) || has(waiting, p.name)) continue;
            if (p.npad != 0) continue;   // (parked already, or some seat's Npad)
            if (!failed_) {
                out.push_back({p.slot, p.serial, kParked});
            } else if (fallback_used == 0 && !fallback_off_) {
                out.push_back({p.slot, p.serial, kFallback});
                fallback_used++;
            }
        }
        return out;
    }

    // The caller's answer for a take Step asked for: a failed park means no patch 0025 (the fallback from then on).
    void Took(const Take& t, bool ok) {
        if (t.npad == kParked && !ok) failed_ = true;
        if (ok && t.npad == kFallback) fallback_serials_.push_back(t.serial);
    }
    bool Failed() const { return failed_; }
    // Player 1's pad went away since the last call (said once in the log).
    bool LostSince() { return std::exchange(lost_, false); }
    // The fallback's Npad No.4 is wanted by a seat (a third player): stop using it.
    void FallbackOff() { fallback_off_ = true; }

    // Local co-op stops: every pad the Binder parked goes back to player 1's merged pad.
    std::vector<Take> Release(const std::vector<PadNow>& pads) {
        std::vector<Take> out;
        for (const PadNow& p : pads)
            if (p.serial != 0 && IsParkedHere(p)) out.push_back({p.slot, p.serial, 0});
        bound_.reset();
        fallback_serials_.clear();
        return out;
    }

private:
    bool IsParkedHere(const PadNow& p) const {
        return p.npad == kParked ||
               (p.npad == kFallback &&
                std::find(fallback_serials_.begin(), fallback_serials_.end(), p.serial) != fallback_serials_.end());
    }

    bool on_;
    std::optional<std::uint32_t> bound_;
    bool lost_ = false, failed_ = false, fallback_off_ = false;
    std::vector<std::uint32_t> fallback_serials_;
};

}  // namespace CoopLocalBind
