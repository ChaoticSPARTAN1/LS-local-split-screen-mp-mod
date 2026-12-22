// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2ui-hud2): the rupee counters as pop-ups (lichii/hook/coop_local_rupee_pop.h) and player 2's
// d-pad shortcut row (lichii/hook/coop_local_dpad_row.h), drawn with player 2's HUD (coop_local_hud_draw.cpp, the draw
// thread, inside hos_coop_draw2). Credit: ChaoticSPARTAN1.
// Only included by coop_local_hud_draw.cpp (after its own includes: the log, CoopDraw and the HUD pack).
// Review B2: no piece in a half whose player has a quick swap carousel up (coop_local_hud2_gate.h, rc2ui-hud's gate).
// Review S1: the row's pictures are optional (the budget's reserve stays for player 2's needed pieces).
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include "coop_local_navi_hint_draw.h"   // (rc2hud-3: her fairy icon's rest and hint looks)
#include <optional>
#include <string>

#include "coop_local_dpad_row.h"
#include "coop_local_dpad_ud_draw.h"   // (rc2hud-2: the d-pad's up / down slots)
#include "coop_local_hud.h"
#include "coop_local_hud2_gate.h"
#include "coop_local_hud_draw.h"
#include "coop_local_pickup.h"   // (rc2hud-9: the game's counts in her half)
#include "coop_local_rupee_pop.h"

namespace CoopLocalHud2Draw {

// (a picture of the HUD pack; `optional`: made only while the budget keeps its reserve, CoopDrawBudget)
using PictureFn = std::function<int(const std::filesystem::path&, bool optional)>;

// The game's HUD text (as coop_local_hud_draw.cpp GameText: the fill over a soft dark rim and a drop shadow), every
// colour's alpha times `alpha`.
inline void FadedText(const HosCoopDraw& d, float x, float y, float px, const char* s, float alpha) {
    const float o = std::max(1.0f, px / 16.0f);
    const auto a = [alpha](int v) { return static_cast<int>(static_cast<float>(v) * std::clamp(alpha, 0.0f, 1.0f) + 0.5f); };
    static constexpr float kAround[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (const auto& k : kAround) d.text(d.user, x + k[0] * o * 0.8f, y + k[1] * o * 0.8f, px, CoopDraw::Rgba(0, 0, 0, a(70)), s);
    d.text(d.user, x + o, y + o * 1.3f, px, CoopDraw::Rgba(0, 0, 0, a(150)), s);
    d.text(d.user, x, y, px, CoopDraw::Rgba(255, 255, 255, a(255)), s);
}

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The rupee pop-ups: player 2's in her half; player 1's (only with LICHII_COOP_LOCAL_P1_RUPEES=1) in his.
inline void DrawRupees(const HosCoopDraw& d, const CoopDraw::Look& look, const CoopLocalHudDraw::Now& now,
                       const std::filesystem::path& dir, const PictureFn& picture) {
    static CoopLocalRupeePop::Pop pop;
    static const CoopLocalRupeePop::At at = CoopLocalRupeePop::AtFrom();
    static const bool p1 = CoopLocalRupeePop::P1Module(true);
    const float alpha = pop.Step(now.stats.rupees, NowMs());   // (stepped under a carousel too: its timer runs on)
    if (!(alpha > 0.0f)) return;
    const bool p2_free = CoopLocalHud2Gate::FreeNow(1), p1_free = CoopLocalHud2Gate::FreeNow(0);
    // (rc2-auto-7) At full size `now.hud` keeps to her view's left: her top right pop-up goes in the box at her view's
    // right instead (P2HudRight; HudBox, so `now.hud` itself, when not full)
    static const bool full = CoopLocalHudAnchor::P2FullOn();
    const CoopLocalHud::Box p2_top = CoopLocalHudAnchor::P2HudRight(now.view, d.width, d.height, full);
    const auto one = [&](const CoopLocalHud::Box& box) {
        const auto s = CoopLocalRupeePop::Place(box == now.hud ? p2_top : box, pop.Count(), alpha, at);
        if (!s) return std::optional<CoopLocalHud::Box>{};
        if (const int id = picture(dir / "rupee.png", false); id != 0)
            d.draw_image(d.user, id, s->icon.at.x, s->icon.at.y, s->icon.at.x + s->icon.at.w, s->icon.at.y + s->icon.at.h, s->icon.tint);
        d.use_font(d.user, look.regular);
        FadedText(d, s->text.x, s->text.y, s->text.px, s->text.s.c_str(), s->alpha);
        d.use_font(d.user, 0);
        return std::optional<CoopLocalHud::Box>{s->icon.at};
    };
    std::optional<CoopLocalHud::Box> p2_at, p1_at;
    // (rc2hud-9, coop_local_pickup.h) her own pickup put the game's NumDisplay_00 (with its rupee row) in her half: the
    // module's counter would sit on it there, so it goes to his half, where the game's is not, for that time
    static const bool swap = CoopLocalPickup::RupeeSwapOn();
    const bool game_in_hers = swap && CoopLocalPickup::GameCountsInP2();
    if (p2_free && !game_in_hers) p2_at = one(at == CoopLocalRupeePop::At::top ? now.hud : now.low);
    if ((p1 || game_in_hers) && p1_free) {
        if (at == CoopLocalRupeePop::At::bottom && now.p1_low) {
            p1_at = one(*now.p1_low);
        } else if (const auto v = CoopLocalRupeePop::P1ViewFrom(now.view, d.width, d.height)) {
            p1_at = one(CoopLocalHudAnchor::P2HudRight(*v, d.width, d.height, full));   // (rc2-auto-7: HudBox when not full)
        }
    }
    if (!p2_at && !p1_at) return;   // (under a carousel: said when first drawn)
    static std::atomic<bool> swap_said{false};
    if (game_in_hers && p1_at && !swap_said.exchange(true))
        LOG_INFO(Core, "coop: local co-op: rupees: the game's own counter is in player 2's half (her pickup): the module's "
                       "pop-up drawn in player 1's half instead (first time; LICHII_COOP_LOCAL_PICKUP_RUPEE_SWAP=0: not)");
    static std::atomic<bool> said{false};
    if (!said.exchange(true))
        LOG_INFO(Core, "coop: local co-op: rupees: the count changed to {}: the counter pops up (first time) in player 2's half {}, "
                       "in player 1's half {} (shown {} ms after the last change; LICHII_COOP_LOCAL_RUPEES_POP=0: always on)",
                 pop.Count(), p2_at ? fmt::format("at {:.0f},{:.0f}", p2_at->x, p2_at->y) : std::string("nowhere"),
                 p1 ? (p1_at ? fmt::format("at {:.0f},{:.0f} (the module's)", p1_at->x, p1_at->y) : std::string("nowhere"))
                    : std::string("left to the game's own"),
                 CoopLocalRupeePop::kHoldMs);
}

// Player 2's d-pad row under her hearts.
inline void DrawDpadRow(const HosCoopDraw& d, const CoopLocalHudDraw::Now& now, const std::filesystem::path& dir,
                        const PictureFn& picture) {
    static const CoopLocalDpadRow::Mode mode = CoopLocalDpadRow::ModeFrom();
    static const bool fairy = CoopLocalDpadRow::FairyFrom();
    static const std::uint32_t tint = CoopLocalDpadRow::FairyTint();
    if (mode == CoopLocalDpadRow::Mode::off) return;
    CoopLocalDpadRow::State s;
    s.ocarina = CoopLocalDpadRow::TheBoard().Get().value_or(std::string());
    s.fairy = fairy;
    s.b = now.stats.b;
    s.max_life = now.stats.max_life, s.mp_max = now.stats.mp_max;
    // (rc2hud-2, coop_local_dpad_ud.h) the up (mask) / down (boots) slots, and the magic bar's push with them
    const CoopLocalDpadUd::Slots ud = CoopLocalDpadUdDraw::Now();
    s.mp_push = CoopLocalDpadUdDraw::RowPush(ud);
    static std::atomic<int> said{-1};   // (0: not shown, 1: shown; said when it changes, 20 times at most)
    static std::atomic<int> times{0};
    const bool shown = CoopLocalDpadRow::Shown(mode, s);
    if (said.exchange(shown ? 1 : 0) != (shown ? 1 : 0) && times.fetch_add(1) < 20)
        LOG_INFO(Core, "coop: local co-op: player 2's d-pad row {} (Ocarina '{}', her fairy {}, B {})", shown ? "shown" : "not shown",
                 s.ocarina, s.fairy ? "on" : "off",
                 s.b == CoopLocalHud::BLook::hidden ? "hidden" : s.b == CoopLocalHud::BLook::dim ? "dimmed" : "shown");
    if (!shown) return;
    if (!CoopLocalHud2Gate::FreeNow(1)) {   // (review B2: her carousel is up)
        static std::atomic<bool> qs_said{false};
        if (!qs_said.exchange(true))
            LOG_INFO(Core, "coop: local co-op: player 2's carousel is up: her d-pad row and rupee pop-up kept out of her half "
                           "(first time; LICHII_COOP_LOCAL_HUD2_QS_GATE=0: drawn over it)");
        return;
    }
    // (rc2hud-3, coop_local_navi_hint_draw.h) Her fairy in the game's two looks, drawn after the row (Draw, DrawLater);
    // with LICHII_COOP_LOCAL_P2_NAVI_ICON=0 or an older pack, the row's own body + disc as before.
    if (s.fairy && CoopLocalNaviHintDraw::Ready(1, dir, picture)) {
        CoopLocalNaviHintDraw::TheLater() = {CoopLocalNaviHint::SpotOf(now.hud, s), tint};
        s.fairy = false;
    }
    const CoopLocalDpadRow::Row row = CoopLocalDpadRow::Place(now.hud, s, tint);
    if (d.circle)
        for (const CoopLocalDpadRow::Dot& o : row.dots) d.circle(d.user, o.x, o.y, o.r, o.rgba, 0.0f);
    for (const CoopLocalDpadRow::Pic& p : row.pics)
        if (const int id = picture(dir / p.file, true); id != 0) d.draw_image(d.user, id, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, p.tint);
    CoopLocalDpadUdDraw::DrawP2(d, now.hud, row.y, ud, dir, picture);   // (rc2hud-2)
}

// Both, after the rest of player 2's HUD.
inline void Draw(const HosCoopDraw& d, const CoopDraw::Look& look, const CoopLocalHudDraw::Now& now,
                 const std::optional<std::filesystem::path>& dir, const PictureFn& picture) {
    if (!dir) return;
    DrawDpadRow(d, now, *dir, picture);
    CoopLocalNaviHintDraw::DrawLater(d, *dir, picture);   // (rc2hud-3: her fairy icon, over her row)
    static const bool pop_on = CoopLocalRupeePop::On();
    if (pop_on) DrawRupees(d, look, now, *dir, picture);
}

}  // namespace CoopLocalHud2Draw
