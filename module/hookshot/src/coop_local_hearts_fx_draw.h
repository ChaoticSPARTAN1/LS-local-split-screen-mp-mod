// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the game's effects on player 2's hearts (lichii/hook/coop_local_hearts_fx.h) on Hookshot's draw thread,
// from coop_local_hud_draw.cpp's piece loop: Under() at its first piece, Over() after each piece is drawn. The heart
// pictures themselves are drawn by the loop as before (the old heart-<q>.png, or rc2-auto-11's heart-game-<q>.png): this
// file never draws a heart picture and never changes the loop's heart line, so the two streams compose. During "Born"
// it scales and fades the born heart's piece in place, so whichever picture the loop draws plays the animation.
// The game's own art from the HUD pack (tools/puppet_pack/hud_hearts_fx.py): heart-rim.png, heart-pinch.png,
// heart-born-glow-base.png, heart-born-glow.png, heart-kira.png. Each picture is optional for the overlay's picture
// budget; without one, that part is left out. Credit: ChaoticSPARTAN1.
#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "common/logging.h"
#include "coop_draw.h"
#include "coop_draw_budget.h"
#include "coop_hud.h"
#include "coop_local_hearts_fx.h"
#include "coop_local_hud.h"
#include "coop_png.h"
#include "hos_coop_draw.h"

namespace CoopLocalHeartsFxDraw {

// A pack picture by file name (the draw thread only): its id, 0 when missing or refused (not tried again).
inline int Pic(const HosCoopDraw& d, const char* name) {
    static std::map<std::string, int> loaded;
    static const std::optional<std::filesystem::path> dir = CoopHud::Folder();
    if (const auto it = loaded.find(name); it != loaded.end()) return it->second;
    int id = 0;
    if (dir)
        if (const auto img = CoopPng::Load(*dir / name); img && d.image)
            id = CoopDrawBudget::Make(d, img->width, img->height, img->rgba.data(), true);
    loaded.emplace(name, id);
    static std::atomic<int> said{0};
    if (id == 0 && said.fetch_add(1) < 8)
        LOG_INFO(Core, "coop: local co-op: hearts: no picture {} (make the HUD pack again, or no room left for pictures: "
                       "{} of {}): that part is left out",
                 name, CoopDrawBudget::The().Used(), CoopDrawBudget::The().Cap());
    return id;
}

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

inline bool IsHeart(const CoopLocalHud::Piece& p) {
    const int q = static_cast<int>(p.art);
    return q >= 0 && q <= static_cast<int>(CoopLocalHud::Art::Heart4);
}

// This frame's state, shared by Under and Over (the draw thread only).
struct State {
    CoopLocalHeartsFx::Frame frame;
    std::uint32_t born_tint = 0xFFFFFFFFu;   // the born heart's own tint before Under faded it
};
inline State& TheState() {
    static State state;
    return state;
}

inline void Put(const HosCoopDraw& d, int id, const CoopLocalHeartsFx::Rect& r, std::uint32_t tint) {
    if (id != 0 && (tint >> 24) != 0) d.draw_image(d.user, id, r.x, r.y, r.x + r.w, r.y + r.h, tint);
}

// At the piece loop's first piece, before it is drawn: this frame's state; "Born"'s glows under the born heart; the
// born heart's piece scaled and faded in place (the loop then draws its picture like that; the loop holds `p` by const
// reference into `l`, which is not const, so the change is seen). Hearts are counted in layout order.
inline void Under(const HosCoopDraw& d, CoopLocalHud::Layout& l, const CoopLocalHud::Stats& s) {
    namespace F = CoopLocalHeartsFx;
    static const bool on = F::AllOn();
    const F::Parts& parts = F::Now();
    State& st = TheState();
    st = State{};
    if (!on || !parts.Drawn() || !d.draw_image) return;
    static F::BornClock clock;
    const std::int64_t now = NowMs();
    const F::Shared shared = F::TheBoard().Get();
    st.frame = F::FrameFor(parts, shared, s.life, s.max_life, now, clock.Step(shared, now));
    const F::Frame& frame = st.frame;
    static std::atomic<bool> said_rim{false}, said_pinch{false}, said_born{false};
    if (frame.rim && !said_rim.exchange(true))
        LOG_INFO(Core, "coop: local co-op: hearts: player 2's double-defence rim drawn (first time)");
    if (frame.pinch > 0 && !said_pinch.exchange(true))
        LOG_INFO(Core, "coop: local co-op: hearts: player 2's low-life pulse drawn (first time, on {} hearts): life {} of {}",
                 frame.pinch_mode == F::Pinch::all ? "all" : "the filled", s.life, s.max_life);
    if (frame.born_index >= 0 && !said_born.exchange(true))
        LOG_INFO(Core, "coop: local co-op: hearts: player 2's new heart {} plays \"Born\" (first time)",
                 frame.born_index + 1);
    if (frame.born_index < 0) return;
    int i = 0;
    for (CoopLocalHud::Piece& p : l.pieces) {
        if (!IsHeart(p)) continue;
        if (i++ != frame.born_index) continue;
        const F::HeartLook h = F::LookOf(frame, frame.born_index, static_cast<int>(p.art));
        const F::Rect at = F::Scaled({p.at.x, p.at.y, p.at.w, p.at.h}, h.scale);
        Put(d, Pic(d, "heart-born-glow-base.png"), at, F::OverTint(0xFFFFFFFFu, h.glow_base, p.tint));
        Put(d, Pic(d, "heart-born-glow.png"), at, F::OverTint(0xFFFFFFFFu, h.glow, p.tint));
        st.born_tint = p.tint;
        p.at.x = at.x, p.at.y = at.y, p.at.w = at.w, p.at.h = at.h;
        p.tint = F::WithAlpha(p.tint, h.heart_alpha);
        break;
    }
}

// In the piece loop, just after piece `p` was drawn: when it is a heart, the double-defence rim, the low-life ring and
// "Born"'s sparkle over it. `l`: the layout `p` is in (for the heart's number).
inline void Over(const HosCoopDraw& d, const CoopLocalHud::Layout& l, const CoopLocalHud::Piece& p) {
    namespace F = CoopLocalHeartsFx;
    const State& st = TheState();
    const F::Frame& frame = st.frame;
    if (!IsHeart(p) || !d.draw_image || (!frame.rim && !(frame.pinch > 0) && frame.born_index < 0)) return;
    int index = 0;
    for (const CoopLocalHud::Piece& q : l.pieces) {
        if (&q == &p) break;
        if (IsHeart(q)) index++;
    }
    const F::HeartLook h = F::LookOf(frame, index, static_cast<int>(p.art));
    // (the born heart's box is already its "Born" one, and LookOf fades its overlays: use its tint from before Under)
    const F::Rect at{p.at.x, p.at.y, p.at.w, p.at.h};
    const std::uint32_t tint = index == frame.born_index ? st.born_tint : p.tint;
    if (h.rim > 0) Put(d, Pic(d, "heart-rim.png"), at, F::OverTint(0xFFFFFFFFu, h.rim, tint));
    if (h.pinch > 0) Put(d, Pic(d, "heart-pinch.png"), at, F::OverTint(F::kPinchRgb, h.pinch, tint));
    if (h.kira > 0) Put(d, Pic(d, "heart-kira.png"), F::KiraBox(at), F::OverTint(0xFFFFFFFFu, h.kira, tint));
}

}  // namespace CoopLocalHeartsFxDraw
