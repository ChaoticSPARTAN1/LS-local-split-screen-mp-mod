// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the Lens of Truth per player (coop_local_lens.h), the game's side. Credit: ChaoticSPARTAN1 (stream
// rc2hud-24).
//  - Frame (the calc thread; coop_hook.cpp LocalFrameOff, right after its EmulatorMemory is made, before
//    CoopLocalGame::Frame: so it sees last frame's seats): reads whether the lens is had (IsGet.Armor_GlassTruth), the
//    game's one lens Bool, the MP, each Player's lens piece and the GlassTruth controller (the chain walked again every
//    calc frame while anything is on or fading, every 2 s otherwise); sets each player's own eased rate on the board;
//    with both lenses on and the game draining once, sets the MP lower by the second lens's share (through the game's
//    own Int queue, as the quick swap's item write does).
//  - OnBuild (the view-build thread; coop_hookshot.cpp AltView, the alternate route's gameplay builds while split):
//    walks the chain again itself (PlanBuild) and, only if it still ends at the controller the calc frame found and
//    that controller looks right now, sets its shown rate (+24) to that build's player's own (never above the game's).
// Nothing is read without player 2 in the game; nothing more without the lens had; nothing written while no lens is on
// or fading. LICHII_COOP_LOCAL_LENS=0: none of it.
#pragma once

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"

#include "coop_local_game.h"
#include "coop_local_hud_game.h"
#include "coop_local_lens.h"
#include "coop_local_magic.h"

namespace CoopLocalLensGame {

using LogFn = std::function<void(const std::string&)>;

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

inline std::string PieceText(const std::optional<CoopLocalLens::Piece>& p) {
    if (!p) return "no lens piece";
    return p->name + " in " + (p->armor ? "armor link " : "hand slot ") + std::to_string(p->index);
}

struct CalcState {
    CoopLocalLens::Ramp ramp[2];
    CoopLocalLens::DrainKeeper drain;
    CoopLocalLens::PieceSense sense;
    std::uint64_t controller = 0;
    std::int64_t controller_ms = -1000000;
    bool busy = false;   // (last calc frame: anything on or fading; the chain is then walked every frame)
    int cleared_said = 0;
    int frame = 0;
    std::optional<CoopLocalLens::Piece> piece[2];
    bool was_seated = false;
    std::string said;
    int said_n = 0, writes_said = 0;
};
inline CalcState& Calc() {
    static CalcState s;
    return s;
}
inline CoopLocalLens::Timing& TheTiming() {
    static CoopLocalLens::Timing t;
    return t;
}

inline void Frame(coop::host::WritableGameMemory& memory, const LogFn& log = {}) {
    using namespace CoopLocalLens;
    const Switches& sw = TheSwitches();
    if (!sw.on) return;
    CalcState& c = Calc();
    Board& board = TheBoard();
    const std::uint64_t p2 = CoopLocalHud::P2Actor();
    if (p2 == 0) {   // (solo play: nothing read; once more on the frame the last one left)
        if (c.was_seated) {
            board.Clear();
            board.SetGlow(0.0f);
            c = CalcState{};
        }
        return;
    }
    if (!c.was_seated && log && sw.probe) log("local co-op: lens: " + SwitchText(sw));
    c.was_seated = true;
    coop::host::GameFlags flags(memory);
    const bool owned = flags.get_bool(hash::kOwned).value_or(false);
    const std::optional<bool> game_on = flags.get_bool(hash::kActive);
    if (!owned && !game_on.value_or(false)) {   // (no lens had: nothing more read)
        board.Clear();
        board.SetGlow(0.0f);
        return;
    }
    const ReadFn read = [&memory](std::uint64_t a, void* out, std::size_t n) {
        return memory.read(a, std::span<std::uint8_t>(static_cast<std::uint8_t*>(out), n));
    };
    const std::int64_t now = NowMs();
    // The pieces: every third calc frame (two EquipmentUser walks), the rates every frame.
    if (c.frame++ % 3 == 0) {
        coop::host::PlayerReader p1r(memory);
        c.piece[0] = FindLens(read, p1r.find_player_actor().value_or(0));
        c.piece[1] = FindLens(read, p2);
    }
    c.sense.Note(c.piece[0].has_value(), c.piece[1].has_value(), game_on.value_or(false), now);
    const bool count = c.sense.Reliable();
    const Users users = UsersOf(count && c.piece[0].has_value(), count && c.piece[1].has_value(), game_on.value_or(false));
    c.ramp[0].Set(users.p1, now, sw.ramp_ms);
    c.ramp[1].Set(users.p2, now, sw.ramp_ms);
    const float own0 = c.ramp[0].At(now, sw.ramp_ms), own1 = c.ramp[1].At(now, sw.ramp_ms);
    // The controller: the whole chain walked again (and its numbers checked) on every calc frame while any lens is on or
    // fading, or was last frame; every 2 s otherwise, only to see whether the game's view is fading. Scene changes may
    // make the graphics module again [guess], and nothing may be written at an address read earlier.
    const std::uint64_t main_base = memory.main_base();
    const bool lens_up = own0 > 0.001f || own1 > 0.001f || game_on.value_or(false);
    const bool walk = lens_up || c.busy || now - c.controller_ms >= 2000;
    std::optional<ControllerNow> ctl;
    if (walk) {
        ctl = ReadController(read, main_base);
        c.controller = ctl ? ctl->at : 0;
        c.controller_ms = now;
    }
    const bool readable = ctl.has_value();   // (only a controller walked to THIS frame counts)
    const float rate = readable ? ctl->rate : 0.0f, shown = readable ? ctl->shown : 0.0f;
    const bool busy = lens_up || (readable && shown > 0.001f);
    c.busy = busy;
    board.Set(own0, own1, busy && readable ? ctl->at : 0, busy && sw.view, main_base);
    board.SetGlow(sw.glow ? own1 : 0.0f);
    if (busy && readable && sw.probe) {
        Timing& t = TheTiming();
        if (t.Note('c', rate, shown) && log)
            log("local co-op: lens: timing (c = the module's calc step, 1/2 = a view build of player 1/2; rate +20 / "
                "shown +24 as read there, before any write): " + t.Text());
    }
    // The second lens's magic.
    std::optional<int> mp;
    if (sw.drain || sw.probe) mp = flags.get_int(hash::kMP);
    bool set = true;
    std::optional<int> wrote;
    if (sw.drain) {
        const DrainKeeper::Out d = c.drain.Step(users.Count(), mp, now, sw.mp_per_s);
        if (d.write) {
            wrote = d.write;
            static const bool shared_magic = CoopLocalMagic::AllowedFrom();
            if (shared_magic && mp) {
                CoopLocalMagic::TheLensDrain().Add(*d.write - *mp);
                set = true;
            } else {
                set = coop::host::GameFlags::set_int(memory, hash::kMP, *d.write);
            }
        }
    }
    if (!log || !sw.probe) return;
    const std::string line =
        std::string("player 1 ") + (users.p1 ? "ON" : "off") + " (" + (users.unseen ? "the game's lens on, no piece counted: given to player 1" : PieceText(c.piece[0])) +
        "), player 2 " + (users.p2 ? "ON" : "off") + " (" + PieceText(c.piece[1]) + "), the game's one lens " +
        (game_on ? (*game_on ? "ON" : "off") : "unread") + ", controller " + (c.controller != 0 ? "found" : "NOT found") +
        ", drain: " + DrainText(c.drain.Mode()) +
        (count ? std::string() : std::string(", pieces are worn with the lens off, so they are no sign of use"));
    if (c.sense.Cleared() > c.cleared_said) {
        c.cleared_said = c.sense.Cleared();
        log("local co-op: lens: no lens piece on either Player for 1 s: pieces count again (latched " +
            std::to_string(c.sense.Latches()) + " time(s), cleared " + std::to_string(c.sense.Cleared()) + ")");
    }
    if (line != c.said && c.said_n < 80) {
        c.said_n++;
        c.said = line;
        log("local co-op: lens: " + line + ", magic " + (mp ? std::to_string(*mp) : std::string("unread")) +
            (c.drain.SingleRate() > 0 ? ", one lens drains " + std::to_string(c.drain.SingleRate()).substr(0, 4) + " MP/s" : std::string()));
    }
    if (wrote && c.writes_said < 40) {
        c.writes_said++;
        log("local co-op: lens: both lenses on and the game drains once: magic " + (mp ? std::to_string(*mp) : std::string("?")) +
            " set to " + std::to_string(*wrote) + " for the second lens" + (set ? "" : " (NOT set: the game's queue refused it)") +
            " (LICHII_COOP_LOCAL_LENS_DRAIN=0: left alone)");
    }
}

// A gameplay view build of `player` (0 or 1) on the alternate route, while the picture is split.
inline void OnBuild(int player, const CoopLocalLens::ReadFn& read, const CoopLocalLens::WriteFn& write, const LogFn& log = {}) {
    using namespace CoopLocalLens;
    const Switches& sw = TheSwitches();
    if (!sw.on || (player != 0 && player != 1) || !read) return;
    const Board& board = TheBoard();
    if (!board.Busy()) return;   // (no lens on or fading anywhere: not even a read)
    // The chain walked again here, checked against what this calc frame found (PlanBuild): a remade or freed graphics
    // module is never written to.
    const BuildPlan plan = PlanBuild(read, board.MainBase(), board.Controller(), board.Own(player));
    if (plan.skip != BuildPlan::Skip::none) {
        static std::atomic<int> skips_said{0};
        if (log && sw.probe && plan.skip != BuildPlan::Skip::no_controller && skips_said.fetch_add(1) < 10)
            log(std::string("local co-op: lens: player ") + std::to_string(player + 1) + "'s view build: " +
                (plan.skip == BuildPlan::Skip::moved ? "the GlassTruth controller moved since the calc step"
                                                     : "the GlassTruth controller cannot be read or looks wrong") +
                ": nothing written");
        return;
    }
    const float rate = plan.rate, game = plan.game;
    if (sw.probe) {
        Timing& t = TheTiming();
        if (t.Note(player == 0 ? '1' : '2', rate, game) && log)
            log("local co-op: lens: timing (c = the module's calc step, 1/2 = a view build of player 1/2; rate +20 / "
                "shown +24 as read there, before any write): " + t.Text());
    }
    if (!sw.view || !write || !plan.write) return;
    const float want = *plan.write;
    const bool ok = write(plan.at + addr::kShown, &want, sizeof want);
    static std::atomic<int> said{0};
    static std::atomic<int> last_kind{-1};   // (said again when whose build is changed, or how, changes)
    const int kind = player * 2 + (want < game ? 0 : 1);
    if (log && sw.probe && said.load() < 30 && last_kind.exchange(kind) != kind) {
        said.fetch_add(1);
        log("local co-op: lens: player " + std::to_string(player + 1) + "'s view build shows the lens at " +
            std::to_string(want).substr(0, 5) + " (the game's " + std::to_string(game).substr(0, 5) + ")" +
            (ok ? "" : ": NOT written") + " (LICHII_COOP_LOCAL_LENS_VIEW=0: the game's in both halves)");
    }
}

// The view-build hook's call (hookshot/src/coop_hookshot.cpp hos_coop_view): `player` 1 for the alternate route's
// player-2 builds, 0 for every other gameplay build; only while that route splits the picture with player 2 seated.
inline void OnAltBuild(int player, const CoopLocalLens::ReadFn& read, const CoopLocalLens::WriteFn& write, const LogFn& log = {}) {
    if (!CoopLocalLens::TheSwitches().on || !CoopLocalLens::TheBoard().Busy()) return;
    const CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (game == nullptr || !game->SplitNow()) return;   // works in both Route::Alt and Route::Native split
    OnBuild(player, read, write, log);
}

}  // namespace CoopLocalLensGame
