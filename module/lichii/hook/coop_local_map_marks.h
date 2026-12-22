// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: BOTH players on BOTH minimaps, each with an arrow the way their Link faces and a cone the way their own
// camera looks, as the game's minimap shows its one player (stream rc2ui-hud2, 2026-11-21). Credit: ChaoticSPARTAN1.
// Builds on stream rc2ui-hud's player 2 minimap (coop_local_minimap.h: her picture, its place, her arrow).
//
// ChaoticSPARTAN1 (2026-11-21, hardware photo): the minimap at the bottom right in both halves, "accurate for both players
// showing each icons and positions arrow and view direction cones". The game's own minimap (MapMenu_00, player 1's
// half) shows player 1's red arrow (MapIconPlayer_00) and a pale cone the way the camera looks (MapFovy_00): round
// sak12, kid-qs-p2-own-0-before.png.
//  - Player 2's half (the module's minimap, rc2ui-hud): Link's red arrow and white cone, then her own GREEN arrow and
//    green cone on top (Saria's marker is hers alone: the game's red is player 1's). LICHII_COOP_LOCAL_MAP_MARKS=0: her
//    red arrow alone, as rc2ui-hud draws it.
//  - Player 1's half (the game's own minimap): her green arrow and cone over it, at her place on the same picture
//    (the game's Mini picture fills the window rc2ui-hud measured on player 1's minimap: PictureBox).
//    Review B1: OFF unless LICHII_COOP_LOCAL_P1MAP_MARKS=1, and then only while his minimap is known to be up
//    (coop_local_p1map_seen.h: his MapMenu_00 drawn, no event of his, no carousel of his, no game menu). Round saa6
//    showed no game minimap in his half in adult areas that have a map picture, so "a picture exists" is not enough.
//  - Review B2: none of these marks over a quick swap carousel (her minimap is not drawn under hers: rc2ui-hud's
//    gate; her marker in his half is not drawn under his: coop_local_hud2_gate.h).
//  - The cones: LICHII_COOP_LOCAL_MAP_CONES=0: arrows only.
// The other player is shown only when on the same map picture (the same area); never in a dungeon (no minimap of the
// module's there yet). Positions: each Link's own (PlayerReader; player 1's is the game's Link). View directions: player
// 1's camera is the game's (hos_coop_view, the eye's yaw from its target), player 2's is the module's own camera
// (coop_local_cam2.h, the look it gives her view); a yaw older than kStaleMs is not drawn.
// [guess] The game's minimap does not turn with the camera (north up: every map picture is world +X right, +Z down)
// and shows the whole Mini picture (measured once, Kokiri Forest, rc2ui-hud). The game does show no minimap in some
// areas that have a map picture (saa6, adult): hence the opt-in and the gate above.
//
// Standard C++ only, so the tests build it (tests/lichii/local_map_marks_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "coop/overlay/map_icons.hpp"
#include "coop_local_hud.h"
#include "coop_local_minimap.h"

namespace CoopLocalMapMarks {

using CoopLocalHud::Box;

// ---- Switches ------------------------------------------------------------------------------------------------------
inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_MAP_MARKS")) { return !CoopLocalHud::Off(value); }
// (review B1) Her marker over player 1's game minimap: opt-in ("1") until a real visibility signal exists.
inline bool P1On(const char* value = std::getenv("LICHII_COOP_LOCAL_P1MAP_MARKS")) {
    return value != nullptr && std::strcmp(value, "1") == 0;
}
inline bool ConesOn(const char* value = std::getenv("LICHII_COOP_LOCAL_MAP_CONES")) { return !CoopLocalHud::Off(value); }
// (review S4) Whether the camera sites publish their yaws at all: only for a cone that may be drawn.
inline bool CamsWanted(bool on, bool p1_on, bool cones) { return (on || p1_on) && cones; }
inline bool CamsWantedNow() {
    static const bool wanted = CamsWanted(On(), P1On(), ConesOn());
    return wanted;
}

// ---- Looks ---------------------------------------------------------------------------------------------------------
// Player 1 (Link): red arrow and matching translucent red cone. Player 2 (Saria): green arrow and green cone.
inline constexpr std::uint32_t kLinkFill = CoopLocalMinimap::kArrowFill;   // IM_COL32(216, 28, 28, 255)
inline constexpr std::uint32_t kSariaFill = 0xFF3CC846u;                    // IM_COL32(70, 200, 60, 255)
inline constexpr std::uint32_t kRim = CoopLocalMinimap::kArrowRim;
inline constexpr std::uint32_t kLinkCone = 0x5A5858FFu;                     // IM_COL32(255, 88, 88, 90) (ABGR: red)
inline constexpr std::uint32_t kSariaCone = 0x5A8CFF8Cu;                    // IM_COL32(140, 255, 140, 90)
inline bool P1UnifiedOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P1MAP_UNIFIED")) { return !CoopLocalHud::Off(value); }
inline std::atomic<bool>& P1Hidden() {
    static std::atomic<bool> hidden{false};
    return hidden;
}
inline constexpr float kConeLength = 3.2f;     // the cone's reach in arrow sizes (the game's: about three, round sak12)
inline constexpr float kConeHalf = 0.55f;      // half its opening, radians (about 63 degrees across)
inline constexpr int kConeSegments = 8;

// ---- A camera's view on the picture --------------------------------------------------------------------------------
// `yaw`: the eye's direction from its target, atan2(eye.x - target.x, eye.z - target.z) (hos_coop_view,
// CoopLocalSplit::YawOf). The camera looks the other way, from the eye to the target: (-sin yaw, -cos yaw) in x, z.
// On a map picture (world +X right, +Z down) as an angle: 0 right, pi/2 down (map_icons.hpp map_angle's sense).
inline float ViewAngle(double yaw) { return static_cast<float>(std::atan2(-std::cos(yaw), -std::sin(yaw))); }

// The two cameras' yaws, from where they are made (player 1: the view thread's hos_coop_view; player 2: the calc
// thread's camera step) to the draw thread.
class Cams {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    using Clock = std::chrono::steady_clock;
    void Set(int player, double yaw, Clock::time_point now = Clock::now()) {
        if (player < 0 || player > 1 || !std::isfinite(yaw)) return;
        std::lock_guard lock(m_);
        yaw_[static_cast<std::size_t>(player)] = yaw, at_[static_cast<std::size_t>(player)] = now,
        has_[static_cast<std::size_t>(player)] = true;
    }
    std::optional<double> Get(int player, Clock::time_point now = Clock::now()) const {
        if (player < 0 || player > 1) return std::nullopt;
        std::lock_guard lock(m_);
        const auto i = static_cast<std::size_t>(player);
        if (!has_[i] || now - at_[i] > std::chrono::milliseconds(kStaleMs)) return std::nullopt;
        return yaw_[i];
    }

private:
    mutable std::mutex m_;
    std::array<double, 2> yaw_{};
    std::array<Clock::time_point, 2> at_{};
    std::array<bool, 2> has_{};
};
inline Cams& TheCams() {
    static Cams cams;
    return cams;
}
// Player 1's place (player 2's is rc2ui-hud's CoopLocalMinimap::TheBoard()), from the calc thread.
inline CoopLocalMinimap::Board& TheP1Board() {
    static CoopLocalMinimap::Board board;
    return board;
}

// ---- One player's mark on a picture --------------------------------------------------------------------------------
struct Mark {
    CoopLocalMinimap::Arrow arrow;
    std::optional<float> view;   // the cone's direction (none: no cone)
    std::uint32_t fill = 0, cone = 0;
    int player = 0;              // 0: player 1 (Link), 1: player 2 (Saria)
};
// `pic`: the Mini picture's box; `place`: the player's Link; `yaw`: their camera's (none: no cone).
inline std::optional<Mark> MarkOn(const Box& pic, const coop::overlay::map::Capture& cap,
                                  const CoopLocalMinimap::Place& place, std::optional<double> yaw, int player) {
    const auto arrow = CoopLocalMinimap::ArrowOn(pic, cap, place.pos, place.rot);
    if (!arrow) return std::nullopt;
    Mark m;
    m.arrow = *arrow;
    if (yaw && std::isfinite(*yaw)) m.view = ViewAngle(*yaw);
    m.player = player;
    m.fill = player == 1 ? kSariaFill : kLinkFill;
    m.cone = player == 1 ? kSariaCone : kLinkCone;
    return m;
}

// The cone as a fan of triangles from the arrow's middle (x0, y0, x1, y1, x2, y2 each). None without a view.
inline std::vector<std::array<float, 6>> Cone(const Mark& m, int segments = kConeSegments) {
    std::vector<std::array<float, 6>> out;
    if (!m.view || segments < 1 || !(m.arrow.r > 0)) return out;
    const float len = m.arrow.r * kConeLength, a0 = *m.view - kConeHalf, step = 2.0f * kConeHalf / static_cast<float>(segments);
    for (int i = 0; i < segments; i++) {
        const float a = a0 + step * static_cast<float>(i), b = a + step;
        out.push_back({m.arrow.x, m.arrow.y, m.arrow.x + std::cos(a) * len, m.arrow.y + std::sin(a) * len,
                       m.arrow.x + std::cos(b) * len, m.arrow.y + std::sin(b) * len});
    }
    return out;
}

// Whether two players' scenes are on the same map picture (the same capture: by its location or one of its scenes).
inline bool SameMap(const coop::overlay::map::Capture* a, const coop::overlay::map::Capture* b) {
    return a != nullptr && b != nullptr && (a == b || a->location == b->location);
}

// What a half draws on its minimap, in order: the cones under the arrows, the other player under the half's own.
// `own`: the half's player (0 or 1); `marks`: up to one per player (others left out).
struct Shape {
    std::array<float, 6> p{};
    std::uint32_t rgba = 0;
};
inline std::vector<Shape> Shapes(int own, const std::vector<Mark>& marks, bool cones) {
    std::vector<const Mark*> order;
    for (const Mark& m : marks)
        if (m.player != own) order.push_back(&m);
    for (const Mark& m : marks)
        if (m.player == own) order.push_back(&m);
    std::vector<Shape> out;
    if (cones)
        for (const Mark* m : order)
            for (const auto& t : Cone(*m)) out.push_back({t, m->cone});
    for (const Mark* m : order) {
        out.push_back({CoopLocalMinimap::ArrowCorners(m->arrow, 1.35f), kRim});
        out.push_back({CoopLocalMinimap::ArrowCorners(m->arrow, 1.0f), m->fill});
    }
    return out;
}

// A PNG's size from its first 24 bytes (the signature, then IHDR's width and height). None for anything else.
inline std::optional<std::pair<int, int>> PngSize(const unsigned char* b, std::size_t n) {
    static constexpr unsigned char kSig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (b == nullptr || n < 24 || !std::equal(kSig, kSig + 8, b) || b[12] != 'I' || b[13] != 'H' || b[14] != 'D' || b[15] != 'R')
        return std::nullopt;
    const auto be = [b](std::size_t i) {
        return (static_cast<std::uint32_t>(b[i]) << 24) | (static_cast<std::uint32_t>(b[i + 1]) << 16) |
               (static_cast<std::uint32_t>(b[i + 2]) << 8) | static_cast<std::uint32_t>(b[i + 3]);
    };
    const std::uint32_t w = be(16), h = be(20);
    if (w == 0 || h == 0 || w > 16384 || h > 16384) return std::nullopt;
    return std::pair<int, int>{static_cast<int>(w), static_cast<int>(h)};
}

}  // namespace CoopLocalMapMarks
