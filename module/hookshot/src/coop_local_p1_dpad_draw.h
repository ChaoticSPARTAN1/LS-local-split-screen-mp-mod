// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-1): player 1's d-pad shortcut row in his half (lichii/hook/coop_local_p1_dpad.h), drawn
// with player 2's HUD (coop_local_hud_draw.cpp, the draw thread, inside hos_coop_draw2), right after her row
// (coop_local_hud2_draw.h, the same builder and the same HUD pack pictures). Credit: ChaoticSPARTAN1.
// Only included by coop_local_hud_draw.cpp (after its own includes: the log, CoopDraw and the HUD pack).
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

#include "coop_local_dpad_row.h"
#include "coop_local_dpad_ud_draw.h"   // (rc2hud-2: his d-pad up / down slots with this row)
#include "coop_local_hud2_gate.h"
#include "coop_local_hud_draw.h"
#include "coop_local_p1_dpad.h"
#include "coop_map_page.h"
#include "hos_coop_draw.h"
#include "coop_local_navi_hint_draw.h"   // (rc2hud-3 joint: his Navi's hint look)

namespace CoopLocalP1DpadDraw {

// (a picture of the HUD pack; `optional`: made only while the budget keeps its reserve, CoopDrawBudget)
using PictureFn = std::function<int(const std::filesystem::path&, bool optional)>;

inline void Draw(const HosCoopDraw& d, const CoopLocalHudDraw::Now& now, const std::filesystem::path& dir,
                 const PictureFn& picture) {
    static const CoopLocalP1Dpad::Mode mode = CoopLocalP1Dpad::ModeFrom();
    if (mode == CoopLocalP1Dpad::Mode::off || !now.p1_view) return;
    CoopLocalP1Dpad::In in;
    in.mode = mode;
    in.ocarina = CoopLocalDpadRow::TheBoard().Get().value_or(std::string());
    in.game = CoopLocalP1DpadProbe::TheBoard().Get();   // (review round 1, B1: the game's own row, the probe's verdict)
    in.carousel_free = CoopLocalHud2Gate::FreeNow(0);
    const auto menu = CoopMapPage::MenuState();
    in.menu_open = menu && menu->menu_open;
    in.box = CoopLocalP1Dpad::TheStatusFit().Get() != CoopLocalP1Dpad::StatusFit::away;
    in.screen = CoopLocalP1Dpad::Status().ScreenUp();
    in.away = CoopLocalP1Dpad::Status().EventNow();
    const CoopLocalP1Dpad::Why why = CoopLocalP1Dpad::WhyOf(in);
    CoopLocalDpadRow::State s = CoopLocalP1Dpad::StateOf(in.ocarina, now.stats.max_life, now.stats.mp_max);
    CoopLocalDpadUdDraw::P1RowState(s);   // (rc2hud-2: the magic bar's push with his slots, as hers)
    const CoopLocalDpadRow::Row row = CoopLocalP1Dpad::Place(*now.p1_view, d.width, d.height, s);
    static std::atomic<int> said{-1};   // (said when the answer changes, 40 times at most: the round's evidence)
    static std::atomic<int> times{0};
    if (said.exchange(static_cast<int>(why)) != static_cast<int>(why) && times.fetch_add(1) < 40)
        LOG_INFO(Core, "coop: local co-op: player 1's d-pad row {} (LICHII_COOP_LOCAL_P1_DPAD={}, Ocarina '{}', probe {}, {} box, "
                       "his max life {}{})",
                 CoopLocalP1Dpad::NameOf(why), CoopLocalP1Dpad::NameOf(mode), in.ocarina, CoopLocalP1DpadProbe::NameOf(in.game),
                 CoopLocalP1Dpad::TheStatusFit().Get() == CoopLocalP1Dpad::StatusFit::full ? "full-size" : "half-size", s.max_life,
                 why == CoopLocalP1Dpad::Why::up
                     ? fmt::format(", by the module in his half, middle at {:.0f},{:.0f}; two rows there = the game's is back: "
                                   "set LICHII_COOP_LOCAL_P1_DPAD=0", row.pics.empty() ? 0.0f : row.pics.front().at.x, row.y)
                     : std::string());
    if (why != CoopLocalP1Dpad::Why::up) return;
    // (rc2hud-3 joint, coop_local_navi_hint.h) His Navi is the game's: while the game's hint is seen, the hint look
    // goes over this row's own rest look, fading in and out (LICHII_COOP_LOCAL_P1_NAVI_ICON=rest or 0: never).
    // (at the rest picture this row placed this frame: the same box, never a second read of the fit board)
    const auto navi = s.fairy && CoopLocalNaviHintDraw::Ready(0, dir, picture)
                          ? CoopLocalNaviHint::SpotIn(row, CoopLocalP1Dpad::kRestFile)
                          : std::nullopt;
    const CoopLocalNaviHintDraw::AtEnd navi_hint{[&] {   // (drawn when this draw ends: over his whole row)
        if (navi) CoopLocalNaviHintDraw::Fairy(d, 0, *navi, CoopLocalNaviHint::kP1Tint, dir, picture, false);
    }};
    if (d.circle)
        for (const CoopLocalDpadRow::Dot& o : row.dots) d.circle(d.user, o.x, o.y, o.r, o.rgba, 0.0f);
    for (const CoopLocalDpadRow::Pic& p : row.pics)
        if (const int id = picture(dir / p.file, true); id != 0) d.draw_image(d.user, id, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, p.tint);
    // (rc2hud-2) his d-pad up (mask) / down (boots) slots on this row's box (LICHII_COOP_LOCAL_P1_DPAD_UD=0: none)
    CoopLocalDpadUdDraw::DrawP1Row(d, CoopLocalP1Dpad::HudBoxOf(*now.p1_view, d.width, d.height), row.y, dir, picture);
}

}  // namespace CoopLocalP1DpadDraw
