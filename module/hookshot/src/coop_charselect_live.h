// SPDX-License-Identifier: GPL-3.0-or-later
// The character selector in the module (coop_charselect.h has the rules; lichii/hook/coop_character.h the shared
// choice). What calls it:
//   - hos_coop_pad: PadBefore before the title's own pad step (CoopTitle::OnPad), PadAfter after it (AutoLoad's A);
//   - hos_coop_frame (the game's frame): Frame, for the files, the local players who join, and the save slot;
//   - the co-op menu's Character row (coop_pause.cpp): OpenFromMenu;
//   - the picture (hos_coop_draw2): Wanted and Draw, in the game's font and the game's own pictures (the HUD pack's
//     charselect/ folder, tools/puppet_pack/charselect_art.py).
// LICHII_COOP_CHARSELECT=0 turns all of it off (the game exactly as before); =split only with local co-op.
// LICHII_COOP_CHARSELECT_BADGE=0: no Co-op badge on the title. LICHII_COOP_CHARSELECT_JOIN=0: a local player who
// joins during play is not asked (keeps the last choice).
#pragma once

#include <cstdint>

#include "coop_draw.h"
#include "hos_coop_draw.h"

namespace CoopCharSelectLive {

// At the module's start: the switches, said in the log.
void Init();
// Player 1's pad before the title's pad step: what that step gets.
std::uint64_t PadBefore(std::uint64_t buttons, std::int32_t stick[4]);
// After it: `buttons` as the title's step left them, `before` what PadBefore gave it. What the game gets.
std::uint64_t PadAfter(std::uint64_t buttons, std::uint64_t before, std::int32_t stick[4]);
// The game's frame (hos_coop_frame, HOS_COOP_SITE_FRAME).
void Frame();
// The co-op menu's Character row: the selector opens for every local player once the menu has closed.
void OpenFromMenu();
// Whether the co-op menu offers the Character row (the selector is not off).
bool MenuRow();
// Whether there is something to draw now, and the drawing (the draw thread).
bool Wanted();
void Draw(const HosCoopDraw& d, const CoopDraw::Look& look);

}  // namespace CoopCharSelectLive
