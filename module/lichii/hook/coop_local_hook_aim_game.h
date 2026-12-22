// SPDX-License-Identifier: GPL-3.0-or-later
// Local split (stream rc2r1-hookshot, ledger B110): the game side of coop_local_hook_aim.h. Credit: ChaoticSPARTAN1.
//  - TheBoard(): her camera of this frame (the calc thread, coop_hookshot.cpp right after player 2's camera step) and
//    player 1's gameplay view (the view thread, hos_coop_view, as the game built it).
//  - Wrap(): wrap 26 (Hookshot patch 0119) on the game's aim compute, phase 0 and 1 (the game's own thread).
//  - Probe(): the read-only probe on the frame thread (coop_hook.cpp, after the shot probe).
// Nothing runs unless player 2's Player is seated (local split) and LICHII_COOP_LOCAL_HOOK_AIM is not 0.
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#if defined(__linux__)
#include <pthread.h>
#endif
#include <string>
#include <utility>
#include <vector>

#include "coop_fairy.h"
#include "coop_local_hook_aim.h"
#include "coop_puppet.h"

namespace CoopLocalHookAimGame {

namespace H = CoopLocalHookAim;
using LogFn = std::function<void(const std::string&)>;

class Board {
public:
    // The calc thread: player k's (1..3) Player and the camera its half is drawn from this frame (null: none). Stamped
    // with the steady clock: a Look older than H::kFreshMs is stale and never written (review blocker 2).
    void SetHer(int player, std::uint64_t actor, const double* eye, const double* target) {
        if (player < 1 || player > 3 || !H::TheSwitches().Reads()) return;
        std::lock_guard lk(mu_);
        auto& [seat_actor, look] = seats_[static_cast<std::size_t>(player - 1)];
        seat_actor = actor;
        look = H::Look{};
        look.at_ms = H::NowMs();
        look.valid = eye != nullptr && target != nullptr;
        if (look.valid)
            for (std::size_t i = 0; i < 3; ++i) look.eye[i] = static_cast<float>(eye[i]), look.target[i] = static_cast<float>(target[i]);
        look.valid = look.valid && H::Finite(look.eye) && H::Finite(look.target);
        AnyRecount();
    }
    // The frame site (every frame, calc thread): the extra players' Players as seated now (index = player 1..3 minus
    // 1; 0 = not seated). A seat whose player left or whose Player changed is cleared, so a stale camera can never be
    // matched to a new actor at the same address (review blocker 2).
    void Frame(const std::array<std::uint64_t, 3>& seated) {
        if (!any_.load(std::memory_order_acquire)) return;
        std::lock_guard lk(mu_);
        for (std::size_t i = 0; i < 3; ++i)
            if (seats_[i].first != 0 && seats_[i].first != seated[i]) seats_[i] = {0, H::Look{}};
        AnyRecount();
    }
    void Clear() {
        std::lock_guard lk(mu_);
        seats_ = {};
        AnyRecount();
    }
    // Any seat at all (no lock: wrap 26's quick way out when nobody is seated).
    bool AnySeat() const { return any_.load(std::memory_order_acquire); }
    // The view thread: player 1's gameplay view as the game built it (before any answer of ours).
    void SetGameView(const double* eye, const double* target) {
        if (eye == nullptr || target == nullptr || !H::TheSwitches().Reads()) return;
        H::Look l;
        for (std::size_t i = 0; i < 3; ++i) l.eye[i] = static_cast<float>(eye[i]), l.target[i] = static_cast<float>(target[i]);
        l.valid = H::Finite(l.eye) && H::Finite(l.target);
        l.at_ms = H::NowMs();
        std::lock_guard lk(mu_);
        game_view_ = l;
    }
    H::Seats Seats() const {
        std::lock_guard lk(mu_);
        return seats_;
    }
    H::Look GameView() const {
        std::lock_guard lk(mu_);
        return game_view_;
    }
    void Count(const H::Counters& c) {
        std::lock_guard lk(mu_);
        counters_.calls += c.calls, counters_.swapped += c.swapped, counters_.skipped += c.skipped;
        counters_.restored += c.restored, counters_.restore_skipped += c.restore_skipped;
        counters_.watched += c.watched, counters_.watch_clean += c.watch_clean, counters_.watch_written += c.watch_written;
        counters_.waits += c.waits, counters_.overlaps += c.overlaps, counters_.busy += c.busy;
    }
    H::Counters Counters() const {
        std::lock_guard lk(mu_);
        return counters_;
    }

private:
    void AnyRecount() {   // (under mu_)
        bool any = false;
        for (const auto& s : seats_) any = any || s.first != 0;
        any_.store(any, std::memory_order_release);
    }
    mutable std::mutex mu_;
    H::Seats seats_{};
    std::atomic<bool> any_{false};
    H::Look game_view_;
    H::Counters counters_;
};
inline Board& TheBoard() {
    static Board b;
    return b;
}
inline H::Shared& TheShared() {
    static H::Shared s(H::TheSwitches().qualify);
    return s;
}

// This thread's name (for the line that says which thread runs the aim compute; "?" when not known).
inline std::string ThreadName() {
#if defined(__linux__)
    char b[32] = {};
    if (pthread_getname_np(pthread_self(), b, sizeof b) == 0 && b[0] != '\0') return b;
#endif
    return "?";
}

// Wrap 26, phase 0 / 1 (x[0] = the hookshot component). The game's function always runs (returns 0).
inline int Wrap(int phase, const std::uint64_t* x, const H::ReadFn& read, const H::WriteFn& write, std::uint64_t main_base,
                const LogFn& log) {
    const H::Switches& sw = H::TheSwitches();
    if (!sw.Reads() || x == nullptr) return 0;
    static std::atomic<bool> said_first{false};
    if (!said_first.exchange(true) && log)   // (the deciding line for review blocker 1: which thread runs it)
        log("local co-op: hook aim: wrap 26 first called on thread '" + ThreadName() + "' (phase " + std::to_string(phase) + ")");
    thread_local H::Caller caller;
    if (!TheBoard().AnySeat() && caller.Holds() == H::Caller::Role::none) return 0;   // (nobody seated: no lock, nothing)
    H::Counters c;
    H::Shared& sh = TheShared();
    H::Event e;
    if (phase == 0) {
        e = caller.Phase0(sw, read, write, main_base, x[0], TheBoard().Seats(), TheBoard().GameView(), H::NowMs(), sh, c);
        static std::atomic<int> said_act{-1};
        static std::atomic<int> lines{0};
        if (e.act != H::Act::not_hers && e.act != H::Act::none && said_act.exchange(static_cast<int>(e.act)) != static_cast<int>(e.act) &&
            lines.fetch_add(1) < 40 && log) {
            const H::Match& m = caller.Win().LastMatch();
            log("local co-op: hook aim: wrap 26: " + std::string(H::Text(e.act)) + " (thread '" + ThreadName() + "', piece " +
                H::Hex(caller.Win().LastOwner().piece) + ", slot 0 against player 1's view: dir " + H::Fixed(m.dir_deg, 1) +
                " deg, eye " + H::Fixed(m.eye_m) + " m)");
        }
        static std::atomic<int> said_wait{0};
        if (e.waited && said_wait.fetch_add(1) < 3 && log)
            log("local co-op: hook aim: wrap 26: another aim compute (thread '" + ThreadName() + "') came while hers ran: " +
                (e.overlap ? "timed out (OVERLAP)" : sh.guard.Armed() ? "it waited" : "counted (nothing written yet)"));
    } else {
        e = caller.Phase1(read, write, sh, c);
    }
    if (e.armed_now && log)
        log("local co-op: hook aim: swap ARMED after " + std::to_string(sh.guard.CleanWindows()) +
            " clean watch windows (nobody wrote slot 0's camera during her aim compute)");
    if (e.latched_now && log)
        log(std::string("local co-op: hook aim: swap OFF for this session: ") + e.latch_why + " (thread '" + ThreadName() + "')");
    TheBoard().Count(c);
    return 0;
}

// The extra player's Player holds a hookshot / longshot in a hand slot: its name, "" none.
inline std::string HeldHook(CoopPuppet::Guest& g, std::uint64_t player) {
    const H::ReadFn read = [&g](std::uint64_t a, void* out, std::size_t n) { return g.Read(a, out, n); };
    std::uint64_t parts = 0, eu = 0;
    if (!H::ReadAt(read, player + H::addr::kActorParts, parts) || parts == 0 || !H::ReadAt(read, parts + 0x200, eu) || eu == 0)
        return {};
    for (std::uint64_t i = 0; i < 8; ++i) {
        const std::uint64_t link = eu + 0x20 + 0x18 * i;   // (CoopPuppet::addr kEquipSlots / Stride / SlotHolder / SlotId)
        const std::uint64_t piece = H::HandleActor(read, link + 0x8, link + 0x10);
        if (piece == 0) continue;
        for (const char* n : {"Weapon_Range_Hookshot", "Weapon_Range_Longshot"})
            if (CoopFairy::ActorNamed(g, piece, n)) return n;
    }
    return {};
}

// The probe, every kProbeMs on the frame thread. Reads only. `p1`: player 1's Link (feet). Wrap 26 counts as in this
// game executable once it was called (the game runs the aim compute every frame a hookshot / longshot is in a hand).
inline void Probe(CoopPuppet::Guest& g, std::uint64_t main_base, const std::optional<H::V3>& p1, const LogFn& log) {
    const H::Switches& sw = H::TheSwitches();
    if (!sw.probe_lines || main_base == 0) return;
    static H::TipTracker tips;
    static std::uint64_t next_ms = 0, said_ms = 0;
    static std::string said_key;
    static bool said_wrap = false;
    static std::uint64_t held_since = 0;   // (the wrap line waits 1 s of holding: the game's aim compute ran by then)
    const auto seats = TheBoard().Seats();
    const std::uint64_t her = seats[0].first;   // (player 2)
    const bool fresh = seats[0].second.Fresh(H::NowMs());
    if (her == 0) {
        if (tips.Tracks() != 0) tips.Forget();
        return;
    }
    const std::uint64_t now_ms = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    if (now_ms < next_ms) return;
    next_ms = now_ms + H::kProbeMs;
    const H::ReadFn read = [&g](std::uint64_t a, void* out, std::size_t n) { return g.Read(a, out, n); };

    H::Sample s;
    s.p1 = p1;
    H::V3 at{};
    if (H::ReadAt(read, her + H::addr::kActorPosition, at) && H::Finite(at)) s.p2 = at;
    H::Look look = seats[0].second;
    look.valid = look.valid && fresh;
    s.her_dir = look.Forward();
    const H::SlotCam slot = H::ReadSlotCam(read, main_base);
    s.slot_dir = slot.Forward();
    CoopFairy::WalkActors(g, main_base, [&](std::uint64_t actor) {
        if (s.tips.size() >= H::kMostTips || !CoopFairy::ActorPresent(g, actor)) return false;
        const char* name = CoopFairy::ActorNamed(g, actor, "Shootable_Hook")       ? "Shootable_Hook"
                           : CoopFairy::ActorNamed(g, actor, "Shootable_HookLong") ? "Shootable_HookLong"
                                                                                   : nullptr;
        if (name == nullptr) return false;
        H::TipSeen t;
        t.actor = actor, t.name = name;
        if (!H::ReadAt(read, actor + H::addr::kActorPosition, t.at)) return false;
        std::uint64_t parts = 0, model = 0;
        std::uint8_t mask = 0;
        if (H::ReadAt(read, actor + H::addr::kActorParts, parts) && H::ReadAt(read, parts + H::addr::kPartsModel, model) &&
            H::ReadAt(read, model + H::addr::kModelMask, mask))
            t.mask = mask;
        s.tips.push_back(t);
        return false;
    });
    for (const std::string& line : tips.Step(now_ms, s))
        if (log) log("local co-op: hook aim: " + line);

    const std::string held = HeldHook(g, her);
    if (held.empty()) held_since = 0;
    if (held.empty() || !log) return;
    if (held_since == 0) held_since = now_ms;
    const bool has_wrap = TheBoard().Counters().calls > 0;
    if (!said_wrap && now_ms - held_since >= 1000) {
        said_wrap = true;
        log(std::string("local co-op: hook aim: wrap 26 (Hookshot patch 0119) in this game executable: ") +
            (has_wrap ? "yes (called): player 2's aim uses her own camera (LICHII_COOP_LOCAL_HOOK_AIM=" + std::string(H::Text(sw.mode)) + ")"
                      : "NOT CALLED: player 2's hookshot / longshot still aims along player 1's camera (B110; needs the game "
                        "executable rebuilt with patch 0119)"));
    }
    const H::Match m = H::SlotMatchesView(slot, TheBoard().GameView(), sw.match_deg);
    const float off = H::AngleDeg(s.her_dir, s.slot_dir);
    const std::string key = held + (m.yes ? "1" : "0") + (look.valid ? "1" : "0");
    if (key == said_key && now_ms - said_ms < H::kSayMs) return;
    said_key = key, said_ms = now_ms;
    const H::Counters c = TheBoard().Counters();
    log("local co-op: hook aim: player 2 holds the " + held + ": slot 0 camera " + H::Hex(slot.actor) +
        (slot.ok ? " eye " + H::VText(slot.eye) + " look " + H::VText(slot.look) : std::string(" not read")) +
        ": player 1's view: " + (m.yes ? "yes" : "NO") + " (dir off " + H::Fixed(m.dir_deg, 1) + " deg, eye off " +
        H::Fixed(m.eye_m) + " m); her camera " + (look.valid ? H::Fixed(off, 1) + " deg off slot 0's" : std::string("not known")) +
        "; wrap 26 " + (has_wrap ? "yes" : "no") + ": calls " + std::to_string(c.calls) + ", swaps " + std::to_string(c.swapped) +
        ", skipped " + std::to_string(c.skipped) + ", restored " + std::to_string(c.restored) + ", restore skipped " +
        std::to_string(c.restore_skipped) + "; watch windows " + std::to_string(c.watched) + " (clean " + std::to_string(c.watch_clean) +
        ", written " + std::to_string(c.watch_written) + "), waits " + std::to_string(c.waits) + ", overlaps " +
        std::to_string(c.overlaps) + ", busy " + std::to_string(c.busy) + "; swap " +
        (TheShared().guard.Latched() ? "OFF (latched)" : TheShared().guard.Armed() ? "armed" : "qualifying " +
            std::to_string(TheShared().guard.CleanWindows()) + "/" + std::to_string(TheShared().guard.Qualify())));
}

}  // namespace CoopLocalHookAimGame
