// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the bar between the views (PLAN-local-splitscreen.md, phase 3b "Divider").
//
// Found from the world layer's rect alone (coop_local_view.h: +0x30, in the layer's 1280 x 720 pixels): while player
// 1's view is the left (or top) part of the picture, a bar sits on its right (or bottom) edge, in the window's pixels.
// So it needs nothing from the calc thread: Hookshot's draw thread reads the rect and draws.
//
// PLACEHOLDER LOOK: a plain dark bar, for the first test pictures only. ChaoticSPARTAN1's rule: all new UI uses the game's own
// art style (frames, colours) and gets an art review against the game's menus before it ships.
// LICHII_COOP_LOCAL_DIVIDER=0: no bar.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>

namespace CoopLocalDivider {

struct Bar {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // window pixels
    bool operator==(const Bar&) const = default;
};

inline constexpr float kLayerW = 1280.0f, kLayerH = 720.0f;   // (the world layer's whole rect, docs/local-coop.md)
inline constexpr float kThickness1080 = 8.0f;                 // (px at 1080 lines)
inline constexpr std::uint32_t kColour = 0xF0080503u;         // IM_COL32(3, 5, 8, 240): near black

inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_DIVIDER")) {
    return value == nullptr || std::strcmp(value, "0") != 0;
}

// The bar for player 1's view rect (min x, min y, max x, max y in the layer's pixels) in a window of w x h; none when
// the view is the whole picture (or not a usable rect).
inline std::optional<Bar> For(float min_x, float min_y, float max_x, float max_y, float w, float h) {
    if (!(std::isfinite(min_x) && std::isfinite(min_y) && std::isfinite(max_x) && std::isfinite(max_y)) || w <= 0 ||
        h <= 0 || max_x - min_x < 4 || max_y - min_y < 4)
        return std::nullopt;
    const float t = std::max(2.0f, std::round(kThickness1080 * h / 1080.0f));
    const bool narrow = max_x < kLayerW - 1.0f, short_ = max_y < kLayerH - 1.0f;
    if (narrow && !short_) {   // (side by side: on player 1's right edge)
        const float x = max_x / kLayerW * w;
        return Bar{std::round(x - t / 2), 0, std::round(x - t / 2) + t, h};
    }
    if (short_ && !narrow) {   // (stacked: on its bottom edge)
        const float y = max_y / kLayerH * h;
        return Bar{0, std::round(y - t / 2), w, std::round(y - t / 2) + t};
    }
    return std::nullopt;   // (the whole picture, or a quarter: three or four players come later)
}

// (tests: LICHII_COOP_LOCAL_COVER=1) The part of the picture that is player 2's view, filled while player 2 has no view
// drawn yet (phase 3b): beyond the bar. A placeholder, as the bar.
inline bool CoverOn(const char* value = std::getenv("LICHII_COOP_LOCAL_COVER")) {
    return value != nullptr && std::strcmp(value, "1") == 0;
}
inline Bar CoverFor(const Bar& bar, float w, float h) {
    return bar.y0 <= 0.0f && bar.y1 >= h ? Bar{bar.x1, 0, w, h} : Bar{0, bar.y1, w, h};
}

// The bar now, from guest memory (any thread): the world layer [[[main+0x4e81cf0]+0x28]] (coop_local_view.h), its rect.
inline std::optional<Bar> Now(std::uint64_t main_base,
                              const std::function<bool(std::uint64_t, void*, std::size_t)>& read, float w, float h) {
    std::uint64_t renderer = 0, array = 0, layer = 0;
    float r[4] = {};
    if (main_base == 0 || !read(main_base + 0x4e81cf0, &renderer, 8) || renderer == 0 ||
        !read(renderer + 0x28, &array, 8) || array == 0 || !read(array, &layer, 8) || layer == 0 ||
        !read(layer + 0x30, r, sizeof r))
        return std::nullopt;
    return For(r[0], r[1], r[2], r[3], w, h);
}

}  // namespace CoopLocalDivider
