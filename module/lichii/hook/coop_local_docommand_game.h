// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, each player's own action button prompt (coop_local_docommand.h): the calc thread's sample, with player
// 2's HUD (coop_local_hud_game.h Frame, 10 a second). Reads only. Credit: ChaoticSPARTAN1. Stream rc2hud-10.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>

#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_docommand.h"
#include "coop_local_tandem.h"

namespace CoopLocalDoCommandGame {

// `p2_actor`: player 2's Link (not 0: the caller clears the board while there is none).
inline void Sample(coop::host::GameMemory& memory, std::uint64_t p2_actor,
                   const std::function<void(const std::string&)>& log = {}) {
    using namespace CoopLocalDoCommand;
    static const bool on = On();
    if (!on) return;
    static const HideMode mode = HideModeOf();
    static const bool gate_on = GateOn();
    const ReadFn read = [&memory](std::uint64_t a, void* out, std::size_t n) {
        return memory.read(a, std::span<std::uint8_t>(static_cast<std::uint8_t*>(out), n));
    };
    coop::host::PlayerReader p1(memory);
    // (the event flag and the gate below are one fact of the game's, read both ways; the gate's switch turns both off)
    const bool event = gate_on && p1.read_event_running().value_or(false);
    const std::uint64_t p1_actor = p1.find_player_actor().value_or(0);
    Miss why1 = Miss::none, why2 = Miss::none;
    const std::optional<int> c1 = ReadCommand(p1_actor, read, &why1);
    const std::optional<int> c2 = ReadCommand(p2_actor, read, &why2);
    const std::optional<bool> gate = gate_on ? ReadGate(memory.main_base(), read) : std::optional<bool>(false);
    const bool up = gate.value_or(false);
    static Steady s1, s2;
    const int n1 = s1.Step(PromptOf(event, up, c1));
    const int raw2 = PromptOf(event, up, c2);
    const bool tandem_mount = !event && !up && CoopLocalTandem::The().CanMount(1);
    const int n2 = s2.Step(raw2 > 0 ? raw2 : (tandem_mount ? 12 : raw2));
    // (review 1, B2) Only a fresh yes from the draw side hides the game's prompt: never "not looked yet".
    const std::int64_t now_ms = Board::NowMs();
    const bool art = TheArt().Can(now_ms), p1_can = TheArt().CanP1(now_ms);
    const Art::Lack art_why = TheArt().Why(now_ms);
    static const bool prove_on = ProveOn();
    static Proven proven;
    const bool was_proven = proven.Yes();
    const bool live = proven.Step(c1, c2) || tandem_mount || !prove_on;
    if (log && !was_proven && proven.Yes())
        log(std::string("local co-op: action prompts: the command word is live (first prompt read: player 1 ") +
            (c1 ? NameOfCommand(*c1) : "?") + ", player 2 " + (c2 ? NameOfCommand(*c2) : "?") +
            "): from now on the game's one prompt is hidden and each player's own is drawn");
    // (review 1, S2) a prompt of player 1's that the pack has no word for cannot be drawn: his stays the game's
    const bool p1_wordless = art && n1 > 0 && !HasWord(n1, WordMask().load(std::memory_order_relaxed));
    const Plan plan = PlanFor(true, art, p1_wordless ? kUnknown : n1, n2, mode, live, p1_can);
    TheBoard().Set(plan, now_ms);
    // (the log: each change of what the players' prompts are or of why nothing is hidden, 80 times at most)
    if (!log) return;
    static Plan said;
    static int said1 = 0, said2 = 0, times = 0;
    static Art::Lack said_why = Art::Lack::none;
    if ((!(plan == said) || n1 != said1 || n2 != said2 || art_why != said_why) && times < 80) {
        times++;
        said = plan, said1 = n1, said2 = n2, said_why = art_why;
        const auto one = [](int n, const std::optional<int>& c, Miss m) {
            if (n == kUnknown) return std::string("unknown (") + NameOf(m) + ")";
            std::string s = n > 0 ? std::string(NameOfCommand(n)) + " '" + LabelOf(n) + "'" : std::string("none");
            if (c && *c != n) s += std::string(" (word ") + NameOfCommand(*c) + ")";
            return s;
        };
        log(std::string("local co-op: action prompts (hide ") + NameOf(mode) + "): player 1 " + one(n1, c1, why1) +
            ", player 2 " + one(n2, c2, why2) + (event ? ", an event" : "") + (up ? ", the game's gate up" : "") +
            (!gate ? ", gate not read" : "") + ": the game's prompt " +
            (plan.hide_game ? "HIDDEN, each player's drawn in their own half" : "as the game draws it (player 1's half)") +
            (!live ? " (no prompt read yet: nothing is hidden until one is)" : "") +
            (p1_wordless ? " (the pack has no word for player 1's: the game's prompt is left alone)" : "") +
            (art_why != Art::Lack::none ? std::string(" (") + Art::NameOf(art_why) + ": the game's prompt is left alone)"
                                        : std::string()));
    }
}

}  // namespace CoopLocalDoCommandGame
