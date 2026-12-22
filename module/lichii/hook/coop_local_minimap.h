// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's own minimap, at the bottom right of her half, as player 1's is in his (the game's
// MapMenu_00). Credit: ChaoticSPARTAN1. Stream rc2ui-hud.
//
// The game draws one minimap, for player 1 (round sak12: P1's half had it, P2's half none). Player 2's is drawn by the
// module, with the game's own minimap picture of the area (UI/CustomTex/Map/Field/Mini_<Location>_<Child|Adult>_00:
// square, no glow; the same picture as player 1's minimap in round sak12, Kokiri Forest, checked by eye) and her
// Link's place on it, from Game/MapCaptureInfo's camera above each area (coop_maps.txt, coop/overlay/map_icons.hpp).
// The Mini picture is the area's full map picture (2000 x 1440, `height` metres top to bottom) made square: the same
// width in metres (height * 2000 / 1440, kSpanPerHeight) across AND down, the same middle (Kokiri Forest: the area
// is 315 of 355 px across in Mini, 440 of 500 in the full picture, both the same metres) [measured on Kokiri only]. Her arrow points the way her Link faces, in the game's arrow red with a dark rim (drawn as
// the co-op map arrows are: the overlay cannot turn a picture).
//
// The picture's place, measured on player 1's minimap in round sak12 (960 x 1080 half, HUD box scale 1/4): its middle
// 1384 units right of and 760 below the middle of the game's 3840 x 2160 layout, 988 units across and down (about
// 247 px there; its see-through rim runs past the window's bottom, as the game's does).
//
// Not yet: dungeons (their minimap is a floor picture with its own masks: no minimap for her there, logged once), the
// area pictures' later states (_01: the withered Deku Tree and the like; the _00 picture is used), other players'
// icons on her minimap. LICHII_COOP_LOCAL_P2MAP=0: no minimap for player 2 (as before).
//
// Standard C++ only, so the tests build it (tests/lichii/local_guides_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "coop/overlay/map_icons.hpp"
#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_map_icons.h"   // (rc2hud-7: SpanPerHeight, the measured map rule)
#include "coop_local_minimap_scale.h"   // (RC3.0.1, B118)

namespace CoopLocalMinimap {

inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_P2MAP")) { return !CoopLocalHud::Off(value); }

// The pack's picture of an area's map (tools/puppet_pack/hud.py writes maps/<Location>_<Child|Adult>_00.png).
inline std::string MapFile(std::string_view location, bool adult) {
    if (location.empty()) return {};
    return "maps/Mini_" + std::string(location) + (adult ? "_Adult_00.png" : "_Child_00.png");
}

// The window in the game's layout (units from the layout's middle, y down) and the picture's box in it.
inline constexpr float kLayoutW = 3840.0f, kLayoutH = 2160.0f;
inline constexpr float kWinX = 1384.0f, kWinY = 760.0f, kWinW = 988.0f, kWinH = 988.0f;
// Metres across (and down) the Mini picture per metre of the capture's `height` (the full picture's 2000 / 1440).
// (rc2hud-7) Not what the game's minimap shows: its icons in ChaoticSPARTAN1's photo 2 and round sak12 sit where 1.0 puts them
// (coop_local_map_icons.h). ArrowOn uses CoopLocalMapIcons::SpanPerHeight() (default 1.0; LICHII_COOP_LOCAL_P2MAP_SPAN
// sets it, 1.3889 = this first rule).
inline constexpr float kSpanPerHeight = 2000.0f / 1440.0f;
// `pic_w` x `pic_h`: the picture's pixels. Empty for an unusable view or picture.
inline CoopLocalHud::Box PictureBox(const CoopLocalHud::Box& view, float whole_w, float whole_h, float pic_w, float pic_h) {
    using namespace CoopLocalHudAnchor;
    if (!(pic_w > 0) || !(pic_h > 0)) return {};
    const CoopLocalHud::Box box = AnchoredBox(view, whole_w, whole_h, Anchor{V::Bottom, H::Right});
    if (!(box.w > 0) || !(box.h > 0)) return {};
    const float u = box.h / kLayoutH;
    const float s = std::min(kWinW / pic_w, kWinH / pic_h);   // layout units per picture pixel
    const float w = pic_w * s * u, h = pic_h * s * u;
    const float cx = box.x + (kLayoutW * 0.5f + kWinX) * u, cy = box.y + (kLayoutH * 0.5f + kWinY) * u;
    return {cx - w * 0.5f, cy - h * 0.5f, w, h};
}
// (rc2-auto-7) The same with `full`: in the box at the whole picture's size (coop_local_hud_anchor.h FullBox), as the
// game's minimap is then in player 1's half. Not `full`: PictureBox above. (A second function, so the one above stays.)
inline CoopLocalHud::Box PictureBox(const CoopLocalHud::Box& view, float whole_w, float whole_h, float pic_w, float pic_h,
                                    bool full) {
    using namespace CoopLocalHudAnchor;
    if (!full) return PictureBox(view, whole_w, whole_h, pic_w, pic_h);
    if (!(pic_w > 0) || !(pic_h > 0)) return {};
    const CoopLocalHud::Box box = FullBox(view, whole_w, whole_h, Anchor{V::Bottom, H::Right});
    if (!(box.w > 0) || !(box.h > 0)) return {};
    const float u = box.h / kLayoutH;
    const float s = std::min(kWinW / pic_w, kWinH / pic_h);   // layout units per picture pixel
    const float w = pic_w * s * u, h = pic_h * s * u;
    const float cx = box.x + (kLayoutW * 0.5f + kWinX) * u, cy = box.y + (kLayoutH * 0.5f + kWinY) * u;
    return {cx - w * 0.5f, cy - h * 0.5f, w, h};
}
// (RC3.0.1, ledger B118) The same, the map's whole box first shrunk to `scale` toward the half's bottom right corner
// (coop_local_minimap_scale.h: LICHII_COOP_LOCAL_MINIMAP_SCALE, 50 % by default), the way player 1's MapMenu_00 canvas
// is (coop_local_hud_anchor.h P1FitFor), so marks drawn over his map stay on it. `scale` 1: the overload above.
inline CoopLocalHud::Box PictureBox(const CoopLocalHud::Box& view, float whole_w, float whole_h, float pic_w, float pic_h,
                                    bool full, float scale) {
    using namespace CoopLocalHudAnchor;
    if (!(scale > 0.0f) || !(scale < 1.0f)) return PictureBox(view, whole_w, whole_h, pic_w, pic_h, full);
    if (!(pic_w > 0) || !(pic_h > 0)) return {};
    const CoopLocalHud::Box whole = full ? FullBox(view, whole_w, whole_h, Anchor{V::Bottom, H::Right})
                                         : AnchoredBox(view, whole_w, whole_h, Anchor{V::Bottom, H::Right});
    if (!(whole.w > 0) || !(whole.h > 0)) return {};
    const CoopLocalHud::Box box = CoopLocalMinimapScale::TowardBottomRight(whole, scale);
    const float u = box.h / kLayoutH;
    const float s = std::min(kWinW / pic_w, kWinH / pic_h);   // layout units per picture pixel
    const float w = pic_w * s * u, h = pic_h * s * u;
    const float cx = box.x + (kLayoutW * 0.5f + kWinX) * u, cy = box.y + (kLayoutH * 0.5f + kWinY) * u;
    return {cx - w * 0.5f, cy - h * 0.5f, w, h};
}

// Her arrow on the picture: its middle (kept inside the picture), its size and the way it points (radians, 0 right,
// pi/2 down; none: a dot).
struct Arrow {
    float x = 0, y = 0, r = 0;
    std::optional<float> angle;
    bool clamped = false;
};
inline std::optional<Arrow> ArrowOn(const CoopLocalHud::Box& pic, const coop::overlay::map::Capture& c,
                                    const std::array<float, 3>& pos, const std::optional<std::array<float, 4>>& rot) {
    if (!(pic.w > 0) || !(pic.h > 0) || !(c.height > 0) || !std::isfinite(pos[0]) || !std::isfinite(pos[2]))
        return std::nullopt;
    // (world +X right, +Z down, as every map picture: map_icons.hpp to_picture, over a square span)
    const float span = c.height * CoopLocalMapIcons::SpanPerHeight();   // (rc2hud-7; was kSpanPerHeight)
    const std::array<float, 2> at{pic.x + ((pos[0] - c.centre_x) / span + 0.5f) * pic.w,
                                  pic.y + ((pos[2] - c.centre_z) / span + 0.5f) * pic.h};
    Arrow a;
    a.r = std::max(4.0f, pic.h * 0.045f);   // (round sak12: player 1's arrow about 18 px on a 247 px picture)
    a.x = std::clamp(at[0], pic.x + a.r, pic.x + pic.w - a.r);
    a.y = std::clamp(at[1], pic.y + a.r, pic.y + pic.h - a.r);
    a.clamped = a.x != at[0] || a.y != at[1];
    if (rot) a.angle = coop::overlay::map::map_angle(*rot);
    return a;
}

// The game's arrow red (MapIconPlayer_00 is a white mask the game tints; player 1's arrow in round sak12) and its rim.
inline constexpr std::uint32_t kArrowFill = 0xFF1C1CD8u;   // IM_COL32(216, 28, 28, 255)
inline constexpr std::uint32_t kArrowRim = 0xC8000000u;    // IM_COL32(0, 0, 0, 200)
// The arrow's three corners at size k (1: the fill, 1.35: the rim), as coop_draw.cpp draws the co-op map arrows.
inline std::array<float, 6> ArrowCorners(const Arrow& a, float k) {
    const float ang = a.angle.value_or(-1.5707964f);   // (no facing: pointing up)
    const float ca = std::cos(ang), sa = std::sin(ang), r = a.r;
    return {a.x + ca * r * k,
            a.y + sa * r * k,
            a.x - ca * r * 0.7f * k - sa * r * 0.75f * k,
            a.y - sa * r * 0.7f * k + ca * r * 0.75f * k,
            a.x - ca * r * 0.7f * k + sa * r * 0.75f * k,
            a.y - sa * r * 0.7f * k - ca * r * 0.75f * k};
}

// ---- Her place, from the calc thread to the draw thread ------------------------------------------------------------
struct Place {
    std::array<float, 3> pos{};
    std::optional<std::array<float, 4>> rot;
    std::string scene;
    bool adult = false;
};
class Board {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    using Clock = std::chrono::steady_clock;
    void Set(const Place& p, Clock::time_point now = Clock::now()) {
        std::lock_guard lock(m_);
        p_ = p, at_ = now, has_ = true;
    }
    void Clear() {
        std::lock_guard lock(m_);
        has_ = false;
    }
    std::optional<Place> Get(Clock::time_point now = Clock::now()) const {
        std::lock_guard lock(m_);
        if (!has_ || now - at_ > std::chrono::milliseconds(kStaleMs)) return std::nullopt;
        return p_;
    }

private:
    mutable std::mutex m_;
    Place p_;
    Clock::time_point at_{};
    bool has_ = false;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

}  // namespace CoopLocalMinimap
