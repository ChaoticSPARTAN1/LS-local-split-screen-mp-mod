// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-2): the d-pad's up (mask) and down (boots) slots (lichii/hook/coop_local_dpad_ud.h),
// drawn with player 2's d-pad row (coop_local_hud2_draw.h DrawDpadRow, the draw thread, inside hos_coop_draw2), and
// with player 1's module row of stream rc2hud-1 (coop_local_p1_dpad_draw.h calls P1RowState and DrawP1Row: same box,
// same gates, same row line; without rc2hud-1 his half has none, as the game hides its row there, ledger B030).
// Credit: ChaoticSPARTAN1. Only included by coop_local_hud2_draw.h (after the log, CoopDraw and the HUD pack). Its
// pictures are optional ones of the picture budget (rc2ui-hud2 review S1): without room a slot shows without them.
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_dpad_row.h"
#include "coop_local_dpad_ud.h"
#include "coop_local_hud.h"
#include "coop_local_hud_draw.h"

namespace CoopLocalDpadUdDraw {

using PictureFn = std::function<int(const std::filesystem::path&, bool optional)>;

// The slots now (none: switched off, nothing read lately, or nothing to show). Logs each change (30 times at most).
inline CoopLocalDpadUd::Slots Now() {
    static const CoopLocalDpadUd::Mode mode = CoopLocalDpadUd::ModeFrom();
    if (mode == CoopLocalDpadUd::Mode::off) return {};
    const auto r = CoopLocalDpadUd::TheBoard().Get();
    if (!r) return {};
    const CoopLocalDpadUd::Slots s = CoopLocalDpadUd::SlotsOf(*r, mode);
    static std::mutex m;
    static std::optional<CoopLocalDpadUd::Reads> said;
    static int times = 0;
    std::lock_guard lock(m);
    if ((!said || !(*said == *r)) && times < 30) {
        times++;
        said = *r;
        LOG_INFO(Core, "coop: local co-op: d-pad slots (LICHII_COOP_LOCAL_DPAD_UD={}): {}", CoopLocalDpadUd::NameOf(mode),
                 CoopLocalDpadUd::Describe(s, *r));
    }
    return s;
}

// The magic bar's push of a row that shows these slots (LICHII_COOP_LOCAL_DPAD_MP_PUSH; review B4: 15, +10 with the up
// slot [guess]). Sibling rows placed from CoopLocalDpadRow::RowY (rc2hud-4's Stone of Agony) set the same value.
inline float RowPush(const CoopLocalDpadUd::Slots& s) {
    static const CoopLocalDpadUd::Push push = CoopLocalDpadUd::PushFrom();
    return CoopLocalDpadUd::MpRowPush(push, s.up.has_value());
}

inline void DrawPics(const HosCoopDraw& d, const std::filesystem::path& dir, const PictureFn& picture,
                     const std::vector<CoopLocalDpadUd::Pic>& pics) {
    for (const CoopLocalDpadUd::Pic& p : pics)
        if (const int id = picture(dir / p.file, true); id != 0) d.draw_image(d.user, id, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, p.tint);
}

// Slots over / under a drawn row's d-pad mark (`hud`: the box the row was placed on, `row_y`: its Row::y).
inline std::vector<CoopLocalDpadUd::Pic> DrawOnRow(const HosCoopDraw& d, const CoopLocalHud::Box& hud, float row_y,
                                                    const CoopLocalDpadUd::Slots& s, const std::filesystem::path& dir,
                                                    const PictureFn& picture) {
    static const bool glow = CoopLocalDpadUd::GlowFrom();
    static const bool badge = CoopLocalDpadUd::BadgeFrom();   // (RC3.0.1, B117: off; LICHII_COOP_LOCAL_DPAD_UD_BADGE=1 on)
    if (!s.Any()) return {};
    const float u = hud.h / CoopLocalHud::kGridH;
    auto pics = CoopLocalDpadUd::Place(hud, hud.x + CoopLocalDpadRow::kCrossX * u, row_y, s, glow, badge);
    DrawPics(d, dir, picture, pics);
    return pics;
}

// Player 2's slots, with her row (called right after her row is drawn, so only while it shows).
inline void DrawP2(const HosCoopDraw& d, const CoopLocalHud::Box& hud, float row_y, const CoopLocalDpadUd::Slots& s,
                   const std::filesystem::path& dir, const PictureFn& picture) {
    const auto pics = DrawOnRow(d, hud, row_y, s, dir, picture);
    static std::atomic<bool> said{false};
    if (!pics.empty() && !said.exchange(true))
        LOG_INFO(Core, "coop: local co-op: player 2's d-pad slots drawn in her half (first time: badge at {:.0f},{:.0f} "
                       "{:.0f}x{:.0f}; LICHII_COOP_LOCAL_DPAD_UD=0: none)",
                 pics.front().at.x, pics.front().at.y, pics.front().at.w, pics.front().at.h);
}

// ---- Player 1 (review B2): only through his module row (stream rc2hud-1, coop_local_p1_dpad_draw.h) ---------------
// His slots (none with LICHII_COOP_LOCAL_P1_DPAD_UD=0 or LICHII_COOP_LOCAL_DPAD_UD=0).
inline CoopLocalDpadUd::Slots P1Slots() {
    static const bool on = CoopLocalDpadUd::P1From();
    return on ? Now() : CoopLocalDpadUd::Slots{};
}
// His row's state before it is placed: the magic bar's push with his slots (the same rule as hers).
inline void P1RowState(CoopLocalDpadRow::State& s) { s.mp_push = RowPush(P1Slots()); }
// His slots, right after his row is drawn (so only while it shows: the Ocarina, his HUD up, no carousel, no menu), on
// the box his row was placed on.
inline void DrawP1Row(const HosCoopDraw& d, const CoopLocalHud::Box& hud, float row_y, const std::filesystem::path& dir,
                      const PictureFn& picture) {
    const auto pics = DrawOnRow(d, hud, row_y, P1Slots(), dir, picture);
    static std::atomic<bool> said{false};
    if (!pics.empty() && !said.exchange(true))
        LOG_INFO(Core, "coop: local co-op: player 1's d-pad slots drawn with his module row (first time: badge at "
                       "{:.0f},{:.0f} {:.0f}x{:.0f}; LICHII_COOP_LOCAL_P1_DPAD_UD=0: none)",
                 pics.front().at.x, pics.front().at.y, pics.front().at.w, pics.front().at.h);
}

}  // namespace CoopLocalDpadUdDraw
