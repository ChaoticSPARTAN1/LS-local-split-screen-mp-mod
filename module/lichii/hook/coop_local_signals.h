// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, the view manager's inputs (Coop/plans/split-architecture/03-plan-final.md sections 5.4, 8).
// Credit: ChaoticSPARTAN1.
//
// Everything the game tells the view manager in one calc frame, gathered in one place. The facts themselves are
// today's: CoopLocalMoments::In (coop_local_moments.h), MenuWatch (coop_local_split.h) and the pause / event reads
// of coop_local_game.cpp. This header only gathers; it decides nothing.
//
// Two ways to judge a frame:
// - Judge: runs its own CoopLocalMoments::Watch on the gathered facts (tests, and a later build where the manager
//   is the only writer);
// - JudgeFrom: takes the answer CoopLocalGame already made this frame (Game::MomentsNow), so that while the game
//   side still owns "whole now" there is one rule set and one state, not two that could drift.
// Plain data and plain logic: testable without a game.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

#include "coop_local_moments.h"   // Why, In, Out, Watch (kept as the rule set for "whole this frame")

namespace CoopLocalSignals {

// The few fields of CoopLocalGame::Facts this header needs, so it does not pull the game side in.
struct GameFacts {
    bool local_on = false, p2_in_play = false, link_in_play = false, p1_down = false;
    bool may_split = false;         // Local co-op is On and a save is loaded, or player 2 is joining
    std::string_view scene;
    std::optional<std::array<float, 3>> p1_place;
};

// One calc frame's facts. Filled by Gather() on the CALC thread only.
struct Frame {
    std::uint64_t frame = 0;        // the module's frame counter
    double dt = 0.0;                // seconds since the last calc frame (clamped 0..0.1)

    // --- who is here ---
    bool local_on = false;          // local co-op is on and player 2 has a seat
    bool p2_in_play = false;        // player 2's Player exists and is shown
    bool game = false;              // a Link in play and its scene known
    bool may_split = false;         // a split could start in this session (HosCoopViewState::may_split)

    // --- moments that want the whole picture (ChaoticSPARTAN1: cutscenes, menus, pause full screen) ---
    bool menu = false;              // a keep-whole canvas this frame or the one before (MenuWatch::Open)
    bool paused = false;            // the pause screen (either player paused: both pause)
    bool event = false;             // an event plays: cutscene or talk
    bool loading = false;           // Sequence_IsLoadingBanc
    bool p1_down = false;           // player 1's life is 0
    std::string_view scene;         // "": not known
    std::optional<std::array<float, 3>> p1_place;

    // --- output size, for rects ---
    int out_w = 0, out_h = 0;       // the picture in pixels (0: not known yet; the plan then keeps Whole)
};

// What the moments rule set says for this frame.
struct Moment {
    bool whole = true;
    CoopLocalMoments::Why why = CoopLocalMoments::Why::no_link;
    bool scene_changed = false;     // this frame: P2's camera must cut
    bool returned = false;          // this frame: first split frame after a whole moment
    // What kind of whole moment this is / the last one was. menu = pause, item wheel, system menu (the world is
    // paused: no cut on return, no Entering frame, not counted by the storm rule). event = cutscene, talk. load =
    // loading, door, scene change, no Link, a player not in play, settling.
    enum class Kind : std::uint8_t { none, menu, event, load } kind = Kind::none;
};

// The kind of a whole moment by its reason (Why::split: none).
constexpr Moment::Kind KindOf(CoopLocalMoments::Why why) {
    using CoopLocalMoments::Why;
    switch (why) {
    case Why::split: return Moment::Kind::none;
    case Why::menu: return Moment::Kind::menu;
    case Why::event: return Moment::Kind::event;
    default: return Moment::Kind::load;   // no_link, load, scene, p1_down, joining, settle
    }
}

// Reads that Gather needs from the game. All are plain reads on the calc thread; none may block.
struct Reads {
    std::uint64_t (*frame_no)() = nullptr;
    bool (*event_playing)() = nullptr;
    bool (*is_loading)() = nullptr;
    bool (*menu_open)(std::uint64_t frame) = nullptr;
    bool (*paused)() = nullptr;
    void (*output_size)(int* w, int* h) = nullptr;   // from the renderer's last report or the window; may give 0 0
};

class Gatherer {
public:
    explicit Gatherer(Reads reads = {}, CoopLocalMoments::Switches sw = {}) : reads_(reads), watch_(sw) {}

    // CALC thread, once per frame, before ViewManager::Step.
    // Post: returns this frame's facts; never throws; a null read counts as false / 0.
    Frame Gather(const GameFacts& facts, double dt) const {
        Frame f;
        f.frame = reads_.frame_no != nullptr ? reads_.frame_no() : 0;
        f.dt = std::clamp(dt == dt ? dt : 0.0, 0.0, 0.1);   // (a NaN reads as 0)
        f.local_on = facts.local_on;
        f.p2_in_play = facts.p2_in_play;
        f.game = facts.link_in_play;
        f.may_split = facts.may_split || facts.local_on;
        f.menu = reads_.menu_open != nullptr && reads_.menu_open(f.frame);
        f.paused = reads_.paused != nullptr && reads_.paused();
        f.event = reads_.event_playing != nullptr && reads_.event_playing();
        f.loading = reads_.is_loading != nullptr && reads_.is_loading();
        f.p1_down = facts.p1_down;
        f.scene = facts.scene;
        f.p1_place = facts.p1_place;
        if (reads_.output_size != nullptr) reads_.output_size(&f.out_w, &f.out_h);
        if (f.out_w <= 0 || f.out_h <= 0) f.out_w = f.out_h = 0;
        return f;
    }

    // CALC thread, right after Gather. Runs this object's own CoopLocalMoments::Watch on the facts.
    // Post: Moment::whole is true whenever any whole-picture moment holds, or facts are incomplete (out_w == 0,
    // !game, !p2_in_play). `returned` is true on exactly one frame per return to split.
    Moment Judge(const Frame& f, bool split_wanted) {
        CoopLocalMoments::In in;
        in.views = split_wanted && f.local_on;
        in.game = f.game;
        in.menu = f.menu || f.paused;
        in.event = f.event;
        in.loading = f.loading;
        in.scene = f.scene;
        in.players_live = f.p2_in_play;
        in.p1_down = f.p1_down;
        in.first = f.p1_place;
        return JudgeFrom(f, watch_.Step(in));
    }

    // The same from an answer the game side already made this frame (one rule set, one state).
    Moment JudgeFrom(const Frame& f, const CoopLocalMoments::Out& out) {
        using CoopLocalMoments::Why;
        Moment m;
        m.whole = out.whole;
        m.why = out.why;
        m.scene_changed = out.scene_changed;
        if (!m.whole) {   // (incomplete facts keep the picture whole whatever the rule set said)
            if (!f.game) m.whole = true, m.why = Why::no_link;
            else if (!f.p2_in_play) m.whole = true, m.why = Why::joining;
            else if (f.out_w <= 0 || f.out_h <= 0) m.whole = true, m.why = Why::settle;
        }
        if (m.whole) last_kind_ = KindOf(m.why);
        m.kind = last_kind_;
        m.returned = was_whole_ && !m.whole;
        was_whole_ = m.whole;
        return m;
    }

private:
    Reads reads_;
    CoopLocalMoments::Watch watch_;
    bool was_whole_ = true;
    Moment::Kind last_kind_ = Moment::Kind::load;   // (before anything: as after a load)
};

}  // namespace CoopLocalSignals
