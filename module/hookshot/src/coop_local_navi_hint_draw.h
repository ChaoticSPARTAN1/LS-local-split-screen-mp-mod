// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-3): the fairy icon of each half's d-pad row in the game's two looks, at rest and with a
// hint (lichii/hook/coop_local_navi_hint.h), drawn in place of the row's own body + disc: player 2's fairy in her row
// (coop_local_hud2_draw.h, DrawDpadRow), and, with the joint patch on rc2hud-1, player 1's Navi in his row
// (coop_local_p1_dpad_draw.h). The draw thread, inside hos_coop_draw2. Credit: ChaoticSPARTAN1.
// Only included by those draw headers (after their includes: the log, fmt, CoopDraw, CoopDrawBudget, the HUD pack).
// Each player has its own fade and its own log lines (review B1: one Fade for both would mix the halves).
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <utility>

#include "coop_local_navi_hint.h"
#include "coop_draw_budget.h"   // (RC2.1 build: CoopDrawBudget used below; the header no longer relies on its includer)

namespace CoopLocalNaviHintDraw {

using PictureFn = std::function<int(const std::filesystem::path&, bool optional)>;

inline int Slot(int player) { return player == 0 ? 0 : 1; }

// Whether this file draws `player`'s icon now: its switch on and the pack has the rest picture (else the row's own
// drawing stays: an older pack keeps the row's look, logged once per player). (Player 1 with rc2hud-1's row: the rest
// picture is that row's too, so this also says his row's rest look is there to draw the hint over.)
inline bool Ready(int player, const std::filesystem::path& dir, const PictureFn& picture) {
    if (!CoopLocalNaviHint::IconOn(player, CoopLocalNaviHint::TheSwitches())) return false;
    if (picture(dir / "fairy-rest.png", true) != 0) return true;
    static std::array<std::atomic<bool>, 2> said{};
    if (!said[Slot(player)].exchange(true))
        LOG_INFO(Core, "coop: local co-op: {}: the HUD pack has no fairy-rest.png (an older pack, or the picture budget): "
                       "the row's own look kept", CoopLocalNaviHint::Whose(player));
    return false;
}

// `player`'s icon at `at`, tinted `tint` (player 2: her fairy's colour; player 1: kP1Tint). `with_rest` false: only the
// hint look (over a rest look its row draws itself, rc2hud-1's player 1 row).
inline void Fairy(const HosCoopDraw& d, int player, const CoopLocalNaviHint::Spot& at, std::uint32_t tint,
                  const std::filesystem::path& dir, const PictureFn& picture, bool with_rest = true) {
    const CoopLocalNaviHint::Switches& sw = CoopLocalNaviHint::TheSwitches();
    const int k = Slot(player);
    const std::int64_t now_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const auto game = CoopLocalNaviHint::TheBoard().Get();
    const CoopLocalNaviHint::Glow glow = CoopLocalNaviHint::DecideFor(k, sw, game);
    static std::array<CoopLocalNaviHint::Fade, 2> fade;
    const float a = fade[k].Step(glow.up, now_ms);
    const float phase = CoopLocalNaviHint::FollowsGame(k, sw) && glow.up ? glow.phase : CoopLocalNaviHint::OwnPhase(now_ms);
    static std::array<std::atomic<int>, 2> said{-1, -1};   // (0 at rest, 1 hint: said when it changes, 20 times each)
    static std::array<std::atomic<int>, 2> times{};
    if (said[k].exchange(glow.up ? 1 : 0) != (glow.up ? 1 : 0) && times[k].fetch_add(1) < 20)
        LOG_INFO(Core, "coop: local co-op: {}: {} ({}; the game's hint {}; module pictures in use {})", CoopLocalNaviHint::Whose(k),
                 glow.up ? "the hint look (glowing)" : "the rest look (flat, as on the hardware without advice)",
                 k == 0 ? fmt::format("LICHII_COOP_LOCAL_P1_NAVI_ICON={}", CoopLocalNaviHint::Name(sw.p1))
                        : fmt::format("LICHII_COOP_LOCAL_P2_NAVI_HINT={}", CoopLocalNaviHint::Name(sw.hint)),
                 game ? (game->up ? "up" : "down") : "not known", CoopDrawBudget::The().Used());
    for (const CoopLocalNaviHint::Layer& l : with_rest ? CoopLocalNaviHint::Layers(at.cx, at.cy, at.px, a, phase, tint)
                                                       : CoopLocalNaviHint::HintLayers(at.cx, at.cy, at.px, a, phase, tint))
        if (const int id = picture(dir / l.file, true); id != 0)
            d.draw_image(d.user, id, l.at.x, l.at.y, l.at.x + l.at.w, l.at.y + l.at.h, l.tint);
}

// Runs `f` when it goes out of scope: player 1's hint look, set up in his row's draw (rc2hud-1's
// coop_local_p1_dpad_draw.h, the joint patch), is drawn when that draw ends, over everything his row drew (its rest
// look, the d-pad, rc2hud-2's slots), so the joint patch touches no line the other streams touch there.
struct AtEnd {
    std::function<void()> f;
    explicit AtEnd(std::function<void()> fn) : f(std::move(fn)) {}
    AtEnd(const AtEnd&) = delete;
    AtEnd& operator=(const AtEnd&) = delete;
    ~AtEnd() {
        if (f) f();
    }
};

// Player 2's icon is drawn after her whole row (review S3: over the d-pad's dots, as rc2ui-hud2's disc was): her row
// leaves it here, CoopLocalHud2Draw::Draw draws it right after the row. One frame's, the draw thread only.
struct Later {
    std::optional<CoopLocalNaviHint::Spot> at;
    std::uint32_t tint = 0xFFFFFFFFu;
};
inline Later& TheLater() {
    static Later later;
    return later;
}
inline void DrawLater(const HosCoopDraw& d, const std::filesystem::path& dir, const PictureFn& picture) {
    Later& l = TheLater();
    if (l.at) Fairy(d, 1, *l.at, l.tint, dir, picture);
    l.at.reset();
}

}  // namespace CoopLocalNaviHintDraw
