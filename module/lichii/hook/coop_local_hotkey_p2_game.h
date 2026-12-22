// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the game's side of coop_local_hotkey_p2.h (each player's d-pad up / down hotkey on their own
// character). Called from the hook's local frame (coop_hook.cpp LocalFrameOff) after the Ocarina's. Reads guest
// memory only; the one write is the strip at patch 0024's Link sites (coop_local_game.cpp PadCtl), which takes the
// game bits out of HER controller for her Player's read and puts them back at its stick read. Credit: ChaoticSPARTAN1.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_game.h"
#include "coop_local_hotkey_p2.h"
#include "coop_local_qs_padswap.h"   // (rc2r1-quickswap: no learning while controller 0 and hers are traded)
#include "coop_local_input.h"
#include "coop_local_ocarina_p2.h"
#include "coop_unequip_pad.h"

namespace CoopLocalHotkeyP2Game {

namespace H = CoopLocalHotkeyP2;

struct Glue {
    H::Live live{H::TheSwitches()};
    CoopUnequipPad::BitLearner bits;   // (only the d-pad up / down are fed)
    std::array<bool, 2> bit_said{};
    std::uint32_t frame = 0;
    int said = 0;
};
inline Glue& G() {
    static Glue g;
    return g;
}

// (for player 2's HUD, e.g. rc2hud-2's d-pad slots; the frame thread, after Frame) Her own worn pieces, and the
// up / down slot's shared piece [guess, coop_local_hotkey_p2.h].
inline H::Own OwnOf(int player) { return G().live.Of(player); }
inline std::string SlotPiece(bool up) { return up ? G().live.Slots().Up() : G().live.Slots().Down(); }

inline void ClearStrip() {
    for (int k = 1; k < H::kSeats; ++k) H::TheStrip().SetMask(k, 0);
}
inline void Clear() {
    ClearStrip();
    H::TheBoard().Set({});
}
// Her puppet's dress: her own pieces for every seat still asked for (also while her Player is being made and over a
// load, so her puppet never takes the shared flag's mask or boots for a frame; review round 2).
inline void Dress(const H::Live& live) {
    std::array<std::optional<H::Own>, H::kSeats> dress{};
    for (int k = 1; k < H::kSeats; ++k)
        if (live.Dresses(k)) dress[static_cast<std::size_t>(k)] = live.Of(k);
    H::TheBoard().Set(dress);
}

inline void Frame(coop::host::GameMemory& memory, bool in_game, bool adult,
                  const std::function<void(const std::string&)>& log = {}) {
    Glue& g = G();
    const H::Switches& sw = g.live.Switch();
    if (sw.mode == H::Mode::off) return;   // (nothing read, nothing written)
    const auto say = [&](const std::string& line) {
        if (log && g.said < 300) g.said++, log("local co-op: " + line);
    };
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    H::Live::In in;
    const bool seats = game != nullptr && CoopLocalGame::HasSeats();
    std::array<std::uint64_t, H::kSeats> actor{};
    // (review round 2, B1) A seat that is still asked for keeps her own pieces: her Player being made again (actor 0:
    // a door, a load, a cutscene hide) and frames with player 1's Player unread (in_game false) are gaps, not "left".
    in.game = in_game;
    if (seats) {
        for (const CoopLocalGame::SeatNow& s : CoopLocalGame::Seats()) {
            if (s.player < 1 || s.player > CoopLocalInput::kMostExtra) continue;
            H::Live::SeatIn& si = in.seat[static_cast<std::size_t>(s.player - 1)];
            si.listed = true;
            in.local = true;
            if (!in_game) continue;   // (a gap: only who is asked for)
            si.in_play = s.actor != 0;
            actor[static_cast<std::size_t>(s.player)] = s.actor;
            std::int32_t st[4] = {};
            si.pad = game->ReadPad(s.player, &si.buttons, st);
        }
    }
    if (!in.local) {
        const H::Live::Out o = g.live.Step(in);
        for (const std::string& n : o.notes) say(n);
        Clear();
        return;
    }
    if (!in_game) {
        // a gap: her pieces and the slot memo kept (Live::Step), the strip lifted, her puppet's dress kept
        const H::Live::Out o = g.live.Step(in);
        for (const std::string& n : o.notes) say(n);
        ClearStrip();
        Dress(g.live);
        return;
    }
    in.split = game->SplitNow();
    in.merge = game->MergeOn();
    in.adult = adult;
    {
        const auto& session = game->QuickSwap().TheSession();
        in.qs_owner = session.Active() ? session.Owner() : -1;
    }
    in.oc_owner = CoopLocalOcarinaP2::The().Owner();
    in.p1 = CoopLocalOcarinaP2::The().P1Raw();
    in.p1_pad = true;
    // the save's flags: every frame while a press is watched, else about 6 times a second
    g.frame++;
    const bool look = g.live.NeedsLook(in);
    if (look || g.frame % 10 == 0 || !g.live.Slots().Seen()) {
        coop::host::GameFlags flags(memory);
        const auto head = flags.get_string64(H::kEquipHeadArmor);
        const auto boot = flags.get_string64(H::kEquipBoot);
        if (head && boot)
            in.shared = H::Shared{*head, *boot, flags.get_string64(H::kUnnamedA).value_or(""),
                                  flags.get_string64(H::kUnnamedB).value_or("")};
    }
    if (look) {
        in.look.shared = in.shared;
        coop::host::PlayerReader p1(memory);   // (no actor set: player 1's Link)
        if (const auto a = p1.read_animation()) in.look.p1_anim = a->name;
        for (int k = 1; k < H::kSeats; ++k) {
            if (actor[static_cast<std::size_t>(k)] == 0) continue;
            coop::host::PlayerReader r(memory);
            r.set_actor(actor[static_cast<std::size_t>(k)]);
            if (const auto a = r.read_animation()) in.look.anim[static_cast<std::size_t>(k - 1)] = a->name;
        }
    }
    // the game's own bits of the d-pad up / down: from each player's pad beside their controller's words, while that
    // seat's read is clean (nothing of this file's taken out; player 1 with no pad of another player in his controller)
    std::array<int, 2> learned{g.bits.Bit(H::kUpButton), g.bits.Bit(H::kDownButton)};
    if ((!sw.game_up && learned[0] < 0) || (!sw.game_down && learned[1] < 0)) {
        std::uint64_t manager = 0;
        if (!CoopLocalQsPadSwap::The().Swap().Active() &&
            game->Read(memory.main_base() + CoopLocalInput::addr::kControllerManager, &manager, 8) && manager != 0) {
            for (int k = 0; k < H::kSeats; ++k) {
                std::uint64_t npad = 0;
                if (k == 0) {
                    if (in.merge || in.qs_owner >= 1 || in.oc_owner >= 1) continue;
                    npad = in.p1;
                } else {
                    const H::Live::SeatIn& si = in.seat[static_cast<std::size_t>(k - 1)];
                    if (!si.in_play || !si.pad || H::TheStrip().Mask(k) != 0) continue;
                    npad = si.buttons;
                }
                std::uint64_t ctl = 0;
                std::uint32_t w8 = 0, w114 = 0;
                if (!game->Read(manager + CoopLocalInput::ControllerSlot(CoopLocalInput::ControllerFor(k)), &ctl, 8) || ctl == 0 ||
                    !game->Read(ctl + CoopUnequipPad::kLearnHeld, &w8, 4) || !game->Read(ctl + CoopUnequipPad::kLearn114, &w114, 4))
                    continue;
                // (only the cross's bits: a bit outside it is never a d-pad)
                g.bits.See(k, npad & H::kHotkeys, w8 & H::kCross, w114 & H::kCross);
            }
        }
        learned = {g.bits.Bit(H::kUpButton), g.bits.Bit(H::kDownButton)};
    }
    const std::uint32_t up = H::GameBit(sw.game_up, learned[0]), down = H::GameBit(sw.game_down, learned[1]);
    for (int i = 0; i < 2; ++i) {
        const std::uint32_t b = i == 0 ? up : down;
        if (b != 0 && !g.bit_said[static_cast<std::size_t>(i)]) {
            g.bit_said[static_cast<std::size_t>(i)] = true;
            say(std::string("hotkeys: the game's own bit for the d-pad ") + (i == 0 ? "up" : "down") + ": " + H::Live::Hex(b) +
                ((i == 0 ? sw.game_up : sw.game_down) ? " (LICHII_COOP_LOCAL_HOTKEY_GAME_" + std::string(i == 0 ? "UP" : "DOWN") + ")"
                                                      : " (read from the players' pads, " +
                                                            std::to_string(g.bits.Presses(i == 0 ? H::kUpButton : H::kDownButton)) + " presses)"));
        }
    }
    g.live.SetGameBits(up, down);
    const H::Live::Out o = g.live.Step(in);
    for (const std::string& n : o.notes) say(n);
    for (int k = 1; k < H::kSeats; ++k) H::TheStrip().SetMask(k, o.strip[static_cast<std::size_t>(k)]);
    Dress(g.live);
}

}  // namespace CoopLocalHotkeyP2Game
