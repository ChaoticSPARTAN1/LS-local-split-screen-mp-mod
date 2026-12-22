// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-4): player 2's Stone of Agony indicator (lichii/hook/coop_local_agony.h), drawn with
// player 2's HUD (coop_local_hud_draw.cpp, the draw thread, inside hos_coop_draw2), from the HUD pack's pictures of the
// game's own (agony-base.png, agony-outline.png, agony-halo.png, agony-glow.png, icons/Item_AgonyStone.png; all
// optional pictures of the budget). Player 1's half is the game's own indicator (coop_local_agony_game.h keeps its
// value on his state). Credit: ChaoticSPARTAN1.
// Only included by coop_local_hud_draw.cpp, after coop_local_hud2_draw.h (its PictureFn, rc2ui-hud2's carousel gate).
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>

#include "coop_local_agony.h"
#include "coop_local_hud.h"
#include "coop_local_hud2_draw.h"
#include "coop_local_hud2_gate.h"
#include "coop_local_hud_draw.h"

namespace CoopLocalAgonyDraw {

inline void Draw(const HosCoopDraw& d, const CoopLocalHudDraw::Now& now, const std::optional<std::filesystem::path>& dir,
                 const CoopLocalHud2Draw::PictureFn& picture) {
    static const CoopLocalAgony::Mode mode = CoopLocalAgony::ModeFrom();
    static const CoopLocalAgony::At at = CoopLocalAgony::AtFrom();
    static CoopLocalAgony::Anim anim;
    if (mode == CoopLocalAgony::Mode::off || !dir) return;
    CoopLocalAgony::State s;
    if (const auto shared = CoopLocalAgony::TheBoard().Get()) s.owned = shared->owned, s.p2 = shared->p2;
    s.b = now.stats.b;
    s.max_life = now.stats.max_life, s.mp_max = now.stats.mp_max;
    const CoopLocalAgony::Response target = CoopLocalAgony::Target(s);
    const CoopLocalAgony::Look look = anim.Step(target, CoopLocalHud2Draw::NowMs());   // (stepped under a carousel too)
    static std::atomic<int> said{-1};
    static std::atomic<int> times{0};
    const int shown = static_cast<int>(target);
    if (said.exchange(shown) != shown && times.fetch_add(1) < 30)
        LOG_INFO(Core, "coop: local co-op: player 2's Stone of Agony indicator: {} (stone {}, her stone {}, B {})",
                 target == CoopLocalAgony::Response::none ? "not shown" : CoopLocalAgony::NameOf(target),
                 s.owned ? "had" : "not had", CoopLocalAgony::NameOf(s.p2),
                 s.b == CoopLocalHud::BLook::hidden ? "hidden" : s.b == CoopLocalHud::BLook::dim ? "dimmed" : "shown");
    if (!look.Visible() || !CoopLocalHud2Gate::FreeNow(1)) return;   // (her carousel is up: rc2ui-hud's gate)
    for (const CoopLocalAgony::Pic& p : CoopLocalAgony::Place(now.hud, s, look, at))
        if (const int id = picture(*dir / p.file, true); id != 0)
            d.draw_image(d.user, id, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, p.tint);
}

}  // namespace CoopLocalAgonyDraw
