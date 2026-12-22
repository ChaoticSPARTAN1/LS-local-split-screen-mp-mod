// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the Z-target darkening over the targeting player's whole half, down to its bottom edge (stream
// rc2ui-zvig, ChaoticSPARTAN1 2026-11-21: "check the targeting dark mode vignette overlay - ensure that goes down all the way to
// bottom of screens like the quick swap darkening does", both halves, kid and adult, only in the half of the player who
// is targeting; Coop/PARALLEL-RULES.md "Z-target darkening vignette"). Credit: ChaoticSPARTAN1.
//
// What is there today (read 2026-11-21, static and from the rounds' logs; nothing here was run):
//  - Player 2's Z-target is the module's own (coop_local_fairy_aim.h: her fairy, her camera, the yellow marker). The
//    game draws NO darkening for her at all, in any part of the picture (sak12 zd-p2only / zd-both stills).
//  - Player 1's Z-target is the game's own lock-on. Its 2D screen is UIAttentionLockOnScreen (vtable 0x84c03f50; panes
//    N_PosRoot_00 / T_Name_00, animations LockOn / LockOff / OffsetPattern). Every game screen not in
//    coop_local_hud_anchor.h's table is fitted by the HUD's canvas fit into player 1's TOP 16:9 box (side by side at
//    1080p: 960 x 540 at y 0..540 of the left half), the same path that stops the quick swap's backdrop at y 810
//    (stream rc2ui-dim). No round ever showed his lock-on in split (rc2-linkz: not decided), and no round's
//    "HUD: screen vtable" lines name 0x84c03f50: whatever darkening the game draws for him in split was never seen.
//    The game also has a post-process vignette (gsys "Vignetting*" parameters, per world draw); if the lock-on darkening
//    is that one, it is drawn per view by the game already.
// So the darkening the rule asks for is drawn by the module, like the quick swap's backdrop fix (rc2ui-dim): over the
// picture (hos_coop_draw), in the targeting player's view only, the whole view to its bottom edge:
//  - a vignette: clear in the middle, darker toward every edge, as dark at the bottom edge as at the top and the sides
//    (an elliptical ramp from LICHII_COOP_LOCAL_ZVIG_INNER % of the half-size out to the edge, then flat to the corners);
//  - drawn as one picture stretched over the view (Hookshot's draw_image; smooth, no steps), or, with an older Hookshot
//    with no pictures, as rectangular rings of filled rectangles (Rings);
//  - eased in and out (LICHII_COOP_LOCAL_ZVIG_FADE_MS), as the game's own screen animates.
// "Targeting" (the overlay's thread reads it each frame): player 1: ZL held on the game's first controller (+0x114 bit
// 2, as rc2-linkz's FirstZl; proven held in sak12: "the held word (+0x114) in 380"); player 2: ZL held on her own pad
// (CoopLocalGame::ReadPad, as coop_fairy.cpp LookForLocalTargets). Z held with nothing to lock on darkens too, as the
// original game's letterbox does on a Z press.
// Only while the picture is split in two (the world layer's rect, as the divider and player 2's HUD read it): menus, the
// pause screen, cutscenes and the title make the views whole, and then nothing is drawn.
//
// Switches (each restores today's picture when off):
//  LICHII_COOP_LOCAL_ZVIG=0                  nothing drawn, nothing read (today)
//  LICHII_COOP_LOCAL_ZVIG_P1=0               none for player 1 (say the round shows the game's own over his half)
//  LICHII_COOP_LOCAL_ZVIG_P2=0               none for player 2
//  LICHII_COOP_LOCAL_ZVIG_ALPHA=<0..255>     black at the edges (102, about 0.4; 0 draws nothing)
//  LICHII_COOP_LOCAL_ZVIG_BASE=<0..255>      black over the whole view, the middle too (0)
//  LICHII_COOP_LOCAL_ZVIG_INNER=<0..95>      where the ramp starts, % of the way from the middle to an edge (40)
//  LICHII_COOP_LOCAL_ZVIG_FADE_MS=<0..1000>  in and out over this long (120; 0: at once)
//  LICHII_COOP_LOCAL_ZVIG_RINGS=1            the rings even when Hookshot has pictures (to compare)
// [guess until the round: the look's numbers; ChaoticSPARTAN1's stills decide them]
//
// Threads: all of it on Hookshot's draw thread (hos_coop_draw / hos_coop_draw2), drawn first in DrawLocalDivider so it
// sits under the divider, player 2's HUD and every other piece of ours. Standard C++ only, so the tests build it
// (tests/lichii/local_zvig_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <vector>

#include "coop_local_hud.h"

namespace CoopLocalZVig {

using CoopLocalHud::Box;

struct Switches {
    bool on = true;
    bool p1 = true, p2 = true;
    int alpha = 102;      // black at the edges (0..255)
    int base = 0;         // black over the whole view (0..255)
    int inner_pct = 40;   // the ramp starts here (% from the middle to an edge)
    int fade_ms = 120;
    bool rings = false;   // the rings even with pictures

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto num = [&](const char* n, int otherwise, int low, int high) {
            const char* v = get(n);
            if (v == nullptr || *v == '\0') return otherwise;
            char* end = nullptr;
            const long x = std::strtol(v, &end, 10);
            return end == v ? otherwise : static_cast<int>(std::clamp<long>(x, low, high));
        };
        const auto zero = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        Switches s;
        s.on = !zero("LICHII_COOP_LOCAL_ZVIG");
        s.p1 = !zero("LICHII_COOP_LOCAL_ZVIG_P1");
        s.p2 = !zero("LICHII_COOP_LOCAL_ZVIG_P2");
        s.alpha = num("LICHII_COOP_LOCAL_ZVIG_ALPHA", 102, 0, 255);
        s.base = num("LICHII_COOP_LOCAL_ZVIG_BASE", 0, 0, 255);
        s.inner_pct = num("LICHII_COOP_LOCAL_ZVIG_INNER", 40, 0, 95);
        s.fade_ms = num("LICHII_COOP_LOCAL_ZVIG_FADE_MS", 120, 0, 1000);
        const char* r = get("LICHII_COOP_LOCAL_ZVIG_RINGS");
        s.rings = r != nullptr && std::strcmp(r, "1") == 0;
        return s;
    }
    // Anything to draw at all.
    bool Draws() const { return on && (p1 || p2) && std::max(alpha, base) > 0; }
};
inline const Switches& TheSwitches() {
    static const Switches sw = Switches::FromEnv();
    return sw;
}

// ---- Where: each player's view in the window -------------------------------------------------------------------

// Player 1's and player 2's views in a window of w x h, from player 1's view rect in the world layer's 1280 x 720
// pixels (CoopLocalHud::LayerRect; the divider and player 2's HUD read the same). Only while split in two (beside or
// below each other); none for the whole picture, a quarter or a rect that is no use. An edge within a pixel of the
// window's edge is put on it (so the bottom row is never left out).
struct Views {
    std::array<Box, 2> of{};
    bool operator==(const Views&) const = default;
};
inline float Snap(float v, float edge) { return std::fabs(v - edge) < 1.0f ? edge : v; }
inline std::optional<Views> ViewsOf(const std::array<float, 4>& r, float w, float h) {
    const std::optional<Box> p2 = CoopLocalHud::P2View(r[0], r[1], r[2], r[3], w, h);
    if (!p2) return std::nullopt;
    using CoopLocalHud::kLayerH;
    using CoopLocalHud::kLayerW;
    const float x0 = Snap(r[0] / kLayerW * w, 0.0f), y0 = Snap(r[1] / kLayerH * h, 0.0f);
    const float x1 = Snap(Snap(r[2] / kLayerW * w, w), p2->x), y1 = Snap(Snap(r[3] / kLayerH * h, h), p2->y);
    Views v;
    v.of[0] = {x0, y0, x1 - x0, y1 - y0};
    v.of[1] = {p2->x, p2->y, Snap(p2->x + p2->w, w) - p2->x, Snap(p2->y + p2->h, h) - p2->y};
    if (!(v.of[0].w > 0) || !(v.of[0].h > 0) || !(v.of[1].w > 0) || !(v.of[1].h > 0)) return std::nullopt;
    return v;
}

// ---- What: the darkening's shape ---------------------------------------------------------------------------------

// Black's alpha (0..1) at a point of a view, u and v from -1 (left, top) to 1 (right, bottom), 0 the middle: the base,
// then the ramp from `inner` of the way to the edge (smoothstep), the full value at the edge (u or v = 1, the bottom
// edge's middle included) and beyond it in the corners.
inline float AlphaAt(float u, float v, const Switches& sw) {
    const float base = static_cast<float>(sw.base) / 255.0f, edge = static_cast<float>(std::max(sw.alpha, sw.base)) / 255.0f;
    const float inner = static_cast<float>(sw.inner_pct) / 100.0f;
    const float d = std::sqrt(u * u + v * v);
    float t = d <= inner ? 0.0f : d >= 1.0f ? 1.0f : (d - inner) / (1.0f - inner);
    t = t * t * (3.0f - 2.0f * t);
    return base + (edge - base) * t;
}

// The picture stretched over a view: n x n, black, its alpha AlphaAt with the first and last rows and columns ON the
// view's edges (texel i at u = 2 i / (n - 1) - 1), so the bottom row is the bottom edge's value: as dark as the top.
inline constexpr int kPictureSize = 128;
inline std::vector<std::uint8_t> Picture(const Switches& sw, int n = kPictureSize) {
    std::vector<std::uint8_t> rgba;
    if (n < 2) return rgba;
    rgba.assign(static_cast<std::size_t>(n) * static_cast<std::size_t>(n) * 4u, 0);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            const float u = 2.0f * static_cast<float>(x) / static_cast<float>(n - 1) - 1.0f;
            const float v = 2.0f * static_cast<float>(y) / static_cast<float>(n - 1) - 1.0f;
            const long a = std::lround(std::clamp(AlphaAt(u, v, sw), 0.0f, 1.0f) * 255.0f);
            rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x)) * 4u + 3u] =
                static_cast<std::uint8_t>(a);
        }
    return rgba;
}
// Dear ImGui's IM_COL32 (red in the low byte, alpha in the high one).
inline std::uint32_t White(float fade) {
    const long a = std::lround(std::clamp(fade, 0.0f, 1.0f) * 255.0f);
    return (static_cast<std::uint32_t>(a) << 24) | 0x00FFFFFFu;
}
inline std::uint32_t Black(float alpha) {
    const long a = std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
    return static_cast<std::uint32_t>(a) << 24;
}

// One filled rectangle (window pixels, y down) and its black's alpha (0..1).
struct Band {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float alpha = 0;
};
// With no pictures: rectangular rings, each made of four rectangles that do not overlap, from the outermost (the view's
// own edges, the bottom one included) in; ring k is the points whose larger of |u|, |v| is in [1 - (k + 1) s, 1 - k s),
// at AlphaAt of its middle along an axis (so the ramp is the same as the picture's along the middle lines). The middle
// rectangle (inside the ramp's start) is drawn only with a base. `fade` scales it all.
inline constexpr int kRings = 24;
inline std::vector<Band> Rings(const Box& view, const Switches& sw, float fade, int rings = kRings) {
    std::vector<Band> out;
    if (!(view.w > 0) || !(view.h > 0) || !(fade > 0) || rings < 1) return out;
    const float inner = static_cast<float>(sw.inner_pct) / 100.0f;
    const float cx = view.x + view.w * 0.5f, cy = view.y + view.h * 0.5f, hw = view.w * 0.5f, hh = view.h * 0.5f;
    const float step = (1.0f - inner) / static_cast<float>(rings);
    const auto add = [&](float x0, float y0, float x1, float y1, float a) {
        if (a * fade > 0.5f / 255.0f && x1 - x0 > 0.01f && y1 - y0 > 0.01f) out.push_back({x0, y0, x1, y1, a * fade});
    };
    for (int k = 0; k < rings; k++) {
        const float outer_d = 1.0f - static_cast<float>(k) * step, inner_d = 1.0f - static_cast<float>(k + 1) * step;
        const float a = AlphaAt(0.0f, (outer_d + inner_d) * 0.5f, sw);
        // (the ring's outer and inner rectangles; the outermost ring's outer one is the view itself)
        const float ox0 = k == 0 ? view.x : cx - hw * outer_d, ox1 = k == 0 ? view.x + view.w : cx + hw * outer_d;
        const float oy0 = k == 0 ? view.y : cy - hh * outer_d, oy1 = k == 0 ? view.y + view.h : cy + hh * outer_d;
        const float ix0 = cx - hw * inner_d, ix1 = cx + hw * inner_d, iy0 = cy - hh * inner_d, iy1 = cy + hh * inner_d;
        add(ox0, oy0, ox1, iy0, a);   // top, full width
        add(ox0, iy1, ox1, oy1, a);   // bottom, full width (the outermost one ends on the view's bottom edge)
        add(ox0, iy0, ix0, iy1, a);   // left, between them
        add(ix1, iy0, ox1, iy1, a);   // right, between them
    }
    const float d = 1.0f - static_cast<float>(rings) * step;   // (= inner)
    add(cx - hw * d, cy - hh * d, cx + hw * d, cy + hh * d, AlphaAt(0.0f, 0.0f, sw));
    return out;
}

// ---- When: eased in and out --------------------------------------------------------------------------------------

class Fade {
public:
    // Each draw: the darkening's strength now (0..1) for Z held (`on`) or not.
    float Step(bool on, std::int64_t now_ms, int fade_ms) {
        const float target = on ? 1.0f : 0.0f;
        if (fade_ms <= 0) {
            value_ = target;
        } else if (last_ms_ >= 0) {   // (the first step only notes the time)
            const float dt = static_cast<float>(std::clamp<std::int64_t>(now_ms - last_ms_, 0, 1000));
            const float d = dt / static_cast<float>(fade_ms);
            value_ = on ? std::min(1.0f, value_ + d) : std::max(0.0f, value_ - d);
        }
        last_ms_ = now_ms;
        return value_;
    }
    float Value() const { return value_; }

private:
    float value_ = 0.0f;
    std::int64_t last_ms_ = -1;
};

// ---- Who: the player who holds Z ----------------------------------------------------------------------------------

// Player 1's controller (the game's first, CoopLocalInput::ControllerSlot(0)): its held word and ZL's bit there
// (coop_local_fairy_flight.h kPadHeld / kPadZl, rc2-linkz; coop_hookshot.cpp checks they are the same).
inline constexpr std::uint64_t kPadHeld = 0x114;
inline constexpr std::uint32_t kPadZl = 1u << 2;
using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
inline bool P1ZHeld(std::uint64_t main_base, std::uint64_t manager_at, std::uint64_t slot, const ReadFn& read) {
    std::uint64_t manager = 0, pad = 0;
    std::uint32_t held = 0;
    return main_base != 0 && read && read(main_base + manager_at, &manager, 8) && manager != 0 &&
           read(manager + slot, &pad, 8) && pad != 0 && read(pad + kPadHeld, &held, 4) && (held & kPadZl) != 0;
}

// The two players' strengths this draw: the fades stepped with each one's Z (only the switched-on players; none while
// not split), so a half goes dark only for its own player.
struct Now {
    std::optional<Views> views;
    std::array<float, 2> fade{};
};
inline Now Step(std::array<Fade, 2>& fades, const std::optional<Views>& views, bool z1, bool z2, const Switches& sw,
                std::int64_t now_ms) {
    Now n;
    n.views = views;
    const bool live = sw.Draws() && views.has_value();
    n.fade[0] = fades[0].Step(live && sw.p1 && z1, now_ms, sw.fade_ms);
    n.fade[1] = fades[1].Step(live && sw.p2 && z2, now_ms, sw.fade_ms);
    if (!live) n.fade = {0.0f, 0.0f};
    return n;
}

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

}  // namespace CoopLocalZVig
