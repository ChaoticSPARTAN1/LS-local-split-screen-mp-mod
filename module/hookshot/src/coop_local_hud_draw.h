// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's HUD drawn over the picture in player 2's view (lichii/hook/coop_local_hud.h), with the
// game's own art from the HUD pack (tools/puppet_pack/hud.py) and the game's font. Hookshot's draw thread.
// Game look only: with no pack (or an older Hookshot without hos_coop_draw2) nothing is drawn.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>

#include "coop_draw.h"
#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "hos_coop_draw.h"

namespace CoopLocalHudDraw {

// Player 2's HUD this frame, if any: the switch on, player 2's stats fresh, the views split (player 2's view in the
// window of w x h). Any thread.
struct Now {
    CoopLocalHud::Box hud;   // where the game's whole HUD goes in player 2's view (CoopLocalHud::HudBox)
    CoopLocalHud::Stats stats;
    // (hudfit, coop_local_hud_anchor.h) The box for the rupees in player 2's view (its bottom left; the top box with
    // LICHII_COOP_LOCAL_HUD_ANCHOR=0), and in player 1's view (none: not drawn, LICHII_COOP_LOCAL_P1_RUPEES=0).
    CoopLocalHud::Box low;
    std::optional<CoopLocalHud::Box> p1_low;
    // (coop_local_fairy_aim.h) Player 2's whole part of the picture: the marker over its own Z-target is placed in it.
    CoopLocalHud::Box view;
    // (rc2ui-hud) Player 1's whole part of the picture: player 1's own guide is drawn in it while the game's is hidden
    // (coop_local_guides.h). None when not known.
    std::optional<CoopLocalHud::Box> p1_view;
};
std::optional<Now> Find(std::uint64_t main_base, const CoopLocalHud::ReadFn& read, float w, float h);

// The HUD pack's file for a piece's art (heart pictures come from the look already): mp-base.png, mp-fill.png,
// rupee.png, item-base.png, key-b.png, icons/<name>.png.
std::filesystem::path ArtFile(const std::filesystem::path& dir, CoopLocalHud::Art art, const std::string& icon);

// Draws it (the draw thread, inside hos_coop_draw2). `look`: the game look as loaded (hearts and font); not On: nothing.
void Draw(const HosCoopDraw& d, const CoopDraw::Look& look, std::uint64_t main_base, const CoopLocalHud::ReadFn& read);

}  // namespace CoopLocalHudDraw
