// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, ledger B022: the calc thread's side of coop_local_p1map_probe.h. Reads only (the game's GameData flags
// through coop::host::GameFlags, player 1's Link through PlayerReader), logs the probe line on a change, and says
// when player 2's own minimap toggle flips. Called from CoopLocalHud::Frame before its player-2 checks, so the probe
// can also run while she has no seat (LICHII_COOP_LOCAL_P1MAP_PROBE=always, round only).
// Credit: ChaoticSPARTAN1. Stream rc2-b022.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_draw_budget.h"   // (the module's overlay picture budget, B105: read only)
#include "coop_local_game.h"
#include "coop_local_map_marks.h"
#include "coop_local_p1map_probe.h"
#include "coop_local_p1map_seen.h"   // (rc2ui-hud2: MapMenu_00 drawn, noted at the HUD site)

namespace CoopLocalP1MapGame {

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

inline void Frame(coop::host::GameMemory& memory, const std::function<void(const std::string&)>& log) {
    namespace P = CoopLocalP1MapProbe;
    static const P::ProbeMode mode = P::ProbeModeFrom();
    static const bool toggle_on = P::P2ToggleFrom();
    static const bool merge_ls = P::MergeLsFrom();
    const bool seated = CoopLocalGame::HasSeats();
    // (fix B) Her own toggle: said on each flip; her next seat starts shown.
    static int flips_said = 0;
    static bool was_seated = false;
    if (toggle_on) {
        const int flips = P::TheBoard().P2Flips();
        if (flips != flips_said) {
            flips_said = flips;
            if (log && flips <= 60)
                log(std::string("local co-op: player 2's minimap ") + (P::TheBoard().P2Hidden() ? "HIDDEN" : "shown again") +
                    " by her own left-stick push (her own toggle, as the game's is player 1's; LICHII_COOP_LOCAL_P2MAP_TOGGLE=0 off)");
        }
        if (was_seated && !seated) P::TheBoard().P2Reset();
    }
    was_seated = seated;
    if (mode == P::ProbeMode::off) return;
    static P::Key said;
    static bool started = false;
    static int lines = 0;
    static std::optional<bool> toggle_was;
    static int pace = 0;
    if (mode == P::ProbeMode::split && !seated) {
        started = false, toggle_was.reset();   // (her next seat says the first line again)
        return;
    }
    if (++pace < 15) return;   // (about 4 times a second)
    pace = 0;
    coop::host::GameFlags flags(memory);
    P::Facts f;
    f.seated = seated;
    f.split = P::TheBoard().SplitNow();
    f.canvas = P::TheBoard().CanvasNow();
    f.toggle = flags.get_bool(P::kToggle);
    f.mode = flags.get_enum(P::kDisplayMode);
    f.area = flags.get_int(P::kFieldArea);   // (an Int or a UInt flag: its type is not known)
    if (!f.area)
        if (const auto u = flags.get_uint(P::kFieldArea)) f.area = static_cast<std::int32_t>(*u);
    f.map_type = flags.get_enum(P::kMapType);
    f.hider = flags.get_bool(P::kAreaHider);
    f.child = flags.get_bool(P::kChildhood);
    f.dm_time_temple_65 = flags.get_bool(P::kDmTimeTemple0065);
    f.screen = CoopLocalP1MapSeen::The().ScreenUp();
    {
        const CoopDrawBudget::Budget& budget = CoopDrawBudget::The();
        f.pictures = budget.Used(), f.pictures_cap = budget.Cap(), f.pictures_refused = budget.Refused();
    }
    coop::host::PlayerReader p1(memory);
    f.event = p1.read_event_running();
    // Publish P1's live native minimap visibility gate for the unified flicker-free P1 module minimap.
    const bool p1_hide = f.toggle.value_or(false) || f.hider.value_or(false) || f.event.value_or(false) ||
                         (f.mode && *f.mode == P::kModePro);
    CoopLocalMapMarks::P1Hidden().store(p1_hide, std::memory_order_relaxed);
    if (const auto scene = p1.read_scene()) f.scene = *scene;
    if (!f.scene.empty()) f.visited = flags.get_bool(P::VisitHash(f.scene));
    if (const auto pos = p1.read_position())
        f.pos = std::array<float, 3>{static_cast<float>((*pos)[0]), static_cast<float>((*pos)[1]), static_cast<float>((*pos)[2])};
    const std::int64_t now = NowMs();
    const P::Press p1_push = P::TheBoard().Last(0), p2_push = P::TheBoard().Last(1);
    if (!log) return;
    // Who flipped the game's toggle (said for every flip, 40 at most).
    static int flips_told = 0;
    if (f.toggle && toggle_was && *f.toggle != *toggle_was && flips_told < 40) {
        flips_told++;
        log(std::string("local co-op: minimap probe (B022): the game's left-stick minimap toggle went ") +
            (*f.toggle ? "ON (his minimap hidden)" : "off (his minimap shown)") + ": " +
            P::WhoText(P::WhoFlipped(p1_push, p2_push, now)) +
            (merge_ls ? " (LICHII_COOP_LOCAL_MERGE_LS=1: her push may merge into his pad)" : ""));
    }
    if (f.toggle) toggle_was = f.toggle;
    const P::Key k = P::KeyOf(f);
    if (started && k == said) return;
    if (lines >= 120) return;
    lines++;
    started = true;
    said = k;
    log(P::Line(f, p1_push, p2_push, P::TheBoard().KeptOut(), now));
}

}  // namespace CoopLocalP1MapGame
