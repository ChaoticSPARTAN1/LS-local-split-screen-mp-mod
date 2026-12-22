// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: draws one of player 2's hearts with the game's own look and, at low health, the game's fading outline
// (lichii/hook/coop_local_heart_look.h; bug #11, stream rc2-auto-11). Hookshot's draw thread. Credit: ChaoticSPARTAN1.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>

#include "common/logging.h"
#include "coop_draw_budget.h"
#include "coop_local_heart_look.h"
#include "coop_local_hud.h"
#include "coop_png.h"
#include "hos_coop_draw.h"

namespace CoopLocalHeartDraw {

// The HUD pack's six heart pictures (heart-game-0..4.png, heart-ring.png; 5 with the outline off), made together and
// all or nothing (fix round 1, review B2): every file is read first, the pictures are made only when the budget has
// room for all of them, and they count as optional there (review S2: the old hearts are their fallback).
template <class Draw>
inline CoopLocalHeartLook::Pictures Make(const Draw& d, const std::filesystem::path& dir, bool ring_on,
                                         CoopDrawBudget::Budget& budget = CoopDrawBudget::The()) {
    namespace L = CoopLocalHeartLook;
    L::Pictures none;
    const int n = L::Count(ring_on);
    std::array<std::optional<CoopPng::Image>, L::kPictures> img;
    for (int i = 0; i < n; i++) {
        img[static_cast<std::size_t>(i)] = CoopPng::Load(dir / L::File(i));
        if (!img[static_cast<std::size_t>(i)]) {
            none.why = L::Why::NoFile;
            return none;
        }
    }
    if (!L::Room(budget.Cap(), CoopDrawBudget::kReserve, budget.Used(), n)) {
        none.why = L::Why::NoRoom;
        return none;
    }
    return L::Resolve(
        [&](int i) {
            const CoopPng::Image& m = *img[static_cast<std::size_t>(i)];
            return CoopDrawBudget::Make(d, m.width, m.height, m.rgba.data(), true, budget);
        },
        ring_on);
}

// Draws heart piece `p` (Art::Heart0..Heart4) of player 2 with the game's look, then the outline when health is low.
// Returns 0 when it drew; else `legacy` (the old picture's id) for the caller to draw as before: the look switched
// off, or the six pictures not all made (then for every heart, so a row never mixes the looks).
// `make(ring_on)` gives the pictures (Make above, or a test's); it is called once, on the first heart drawn.
template <class MakeFn>
inline int Heart(const HosCoopDraw& d, int legacy, const CoopLocalHud::Piece& p, const CoopLocalHud::Stats& s, MakeFn&& make) {
    namespace L = CoopLocalHeartLook;
    static const bool on = L::On();
    static const bool ring_on = L::RingOn();
    static const int period = L::PulseMs();
    static std::atomic<std::uint32_t> said{0};   // one bit per L::Why: each said once
    if (!on || d.draw_image == nullptr) {
        if (!on && L::FirstTime(said, static_cast<unsigned>(L::Why::Off)))
            LOG_INFO(Core, "coop: local co-op: player 2's hearts: {}", L::WhyText(L::Why::Off));
        return legacy;
    }
    static const L::Pictures pics = make(ring_on);
    if (L::FirstTime(said, static_cast<unsigned>(pics.why)))
        LOG_INFO(Core, "coop: local co-op: player 2's hearts: {}", L::WhyText(pics.why));
    if (!pics.Game()) return legacy;
    d.draw_image(d.user, pics.Heart(static_cast<int>(p.art)), p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, p.tint);
    if (pics.ring != 0 && L::LowHealth(s.life, s.max_life)) {
        const auto ms = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
        const std::uint32_t tint = L::RingTint(L::Pulse(ms, period), p.tint);
        if ((tint >> 24) != 0) d.draw_image(d.user, pics.ring, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, tint);
    }
    return 0;
}

}  // namespace CoopLocalHeartDraw
