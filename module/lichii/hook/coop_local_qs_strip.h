// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the quick item swap's item row in a player's half, as arithmetic. Where the carousel's box goes in
// the opener's view, where each item of the game's row lands in it, which items the game shows whole, and how the
// game's own scroll brings every item to the middle. Credit: ChaoticSPARTAN1.
//
// The game's row (measured on the game's own whole-window carousel, round saa1r2 `adult-qs-both-fsr4-1-both-open.png`,
// and on the per-half stills of round sak12, `kid-qs-p*-own-1-open.png`, `kid-qspick-p1-b-2-moved.png`):
//  - The PICKED item is always in the middle of the layout; a stick or d-pad step moves the whole row by one item
//    (sak12: player 1's two steps left turned Empty Bottle into Deku Nut, the row moved, the Deku Stick that was hidden
//    came on screen). At the row's ends a step moves nothing (sak12: player 2's two steps right from the last item, the
//    Empty Bottle, changed nothing). So every item can be picked, and a picked item is always whole and in the middle.
//  - The row has a soft edge of its own near the layout's left and right sides (about 45 px of a 1920 px window): the
//    4th item each side of the picked one is half under it and the 5th is not drawn. The game's whole-window carousel
//    shows the same cut item at its left edge (saa1r2). In a half, the layout is fitted whole (F3), so that cut item
//    sits about 24 px from the divider (1080p): it is the game's own edge, not something pushed out of the half.
//
// What this file adds to F3 (the carousel in its opener's half, coop_local_quickswap.h), each with its own switch:
//  F3b LICHII_COOP_LOCAL_QS_KEEPIN=0   off: today's box. On (default): the carousel's box never leaves the opener's
//                                      view. At the default size this is the same box as today (the layout fitted as
//                                      large as fits is inside the view already); it caps the test size switch
//                                      LICHII_COOP_LOCAL_QS_SCALE over 100 and the margin below at what fits, so no
//                                      part of the carousel is ever drawn in the other player's half.
//  F3c LICHII_COOP_LOCAL_QS_MARGIN=<0..20>  OFF unless asked (0): percent of the view's width kept free at each side,
//                                      so the game's own edge of the row is not next to the divider. The carousel gets
//                                      smaller by that much (6: about 12 % smaller, the cut item 80 px from the divider
//                                      at 1080p).
// Standard C++ only, so the tests build it (tests/lichii/local_qs_strip_test.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "coop_local_hud_anchor.h"
#include "coop_local_layout.h"

namespace CoopLocalQsStrip {

// ---- The game's carousel, in the HUD's layout units (the 3840 x 2160 grid, origin in the middle, y up) -------------
inline constexpr float kLayoutW = 3840.0f, kLayoutH = 2160.0f;
inline constexpr float kPitch = 460.0f;              // from one item's middle to the next
inline constexpr float kItemW = 292.0f, kItemH = 290.0f;   // an item's box
inline constexpr float kPickW = 320.0f, kPickH = 320.0f;   // the picked item's white frame
inline constexpr float kRowY = 64.0f;                // the row's middle (above the layout's middle)
inline constexpr float kEdgeX = 1824.0f;             // the game's own soft edge of the row (|x| past it: not drawn)

// A rectangle of the layout (x0 < x1, y0 < y1, y up).
struct LRect {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
// The carousel's other parts (measured, generous): every one must land in the opener's view.
struct Part {
    const char* name;
    LRect r;
};
inline constexpr Part kParts[] = {
    {"By Type / Sort", {-300.0f, 440.0f, 300.0f, 680.0f}},
    {"left arrow", {-260.0f, 10.0f, -190.0f, 120.0f}},
    {"right arrow", {190.0f, 10.0f, 260.0f, 120.0f}},
    {"item name", {-900.0f, -440.0f, 900.0f, -320.0f}},
    {"Select hint", {-220.0f, -640.0f, 220.0f, -560.0f}},
    {"Back hint", {1600.0f, -1060.0f, 1840.0f, -980.0f}},
};

// ---- The game's row: which item is where ---------------------------------------------------------------------------
// Item i's middle when item `picked` is picked.
inline float ItemX(int picked, int i) { return static_cast<float>(i - picked) * kPitch; }
inline LRect ItemRect(int picked, int i) {
    const float x = ItemX(picked, i), w = (i == picked ? kPickW : kItemW) * 0.5f, h = (i == picked ? kPickH : kItemH) * 0.5f;
    return {x - w, kRowY - h, x + w, kRowY + h};
}
enum class Seen { whole, edge, hidden };
// What the game shows of item i: whole, partly (under its own soft edge), or nothing.
inline Seen SeenOf(int picked, int i) {
    const LRect r = ItemRect(picked, i);
    if (r.x0 >= -kEdgeX && r.x1 <= kEdgeX) return Seen::whole;
    if (r.x1 <= -kEdgeX || r.x0 >= kEdgeX) return Seen::hidden;
    return Seen::edge;
}
// The part of item i the game draws (its box cut at the soft edge); empty (x0 >= x1) when hidden.
inline LRect DrawnRect(int picked, int i) {
    LRect r = ItemRect(picked, i);
    r.x0 = std::max(r.x0, -kEdgeX), r.x1 = std::min(r.x1, kEdgeX);
    return r;
}
// How many items each side of the picked one the game shows whole (3 with the measured row).
inline int WholeEachSide() {
    int k = 0;
    while (SeenOf(0, k + 1) == Seen::whole) k++;
    return k;
}
// One stick or d-pad step of the game's row (`dir` < 0 left, > 0 right): stops at the ends, never wraps.
inline int Step(int picked, int count, int dir) {
    if (count <= 0) return 0;
    const int next = picked + (dir < 0 ? -1 : dir > 0 ? 1 : 0);
    return std::clamp(next, 0, count - 1);
}

// ---- The carousel's box in a view ----------------------------------------------------------------------------------
struct Opts {
    int scale_pct = 100;   // LICHII_COOP_LOCAL_QS_SCALE
    bool keep_in = true;   // F3b
    int margin_pct = 0;    // F3c
};
// The box the whole layout is fitted into, in the window's pixels. keep_in off and margin 0: exactly the box F3 has
// always used (the layout as large as fits, in the middle of the view, times scale_pct about its own middle).
inline CoopLocalHudAnchor::Box CarouselBox(const CoopLocalLayout::Rect& view, int whole_w, int whole_h, const Opts& o) {
    using namespace CoopLocalHudAnchor;
    Box room = BoxOf(view);
    const int margin = std::clamp(o.margin_pct, 0, 20);
    if (margin > 0) {
        const float m = room.w * static_cast<float>(margin) / 100.0f;
        room.x += m, room.w -= 2.0f * m;
    }
    Box b = AnchoredBox(room, static_cast<float>(whole_w), static_cast<float>(whole_h), Anchor{V::Middle, H::Middle});
    if (!(b.w > 0) || !(b.h > 0)) return {};
    float k = static_cast<float>(o.scale_pct) / 100.0f;
    if (o.keep_in) k = std::min(k, std::min(room.w / b.w, room.h / b.h));
    const float cx = b.x + b.w * 0.5f, cy = b.y + b.h * 0.5f;
    b.w *= k, b.h *= k;
    b.x = cx - b.w * 0.5f, b.y = cy - b.h * 0.5f;
    if (o.keep_in) {   // (float rounding: never a part of a pixel past the view's sides)
        const float vx = static_cast<float>(view.x), vy = static_cast<float>(view.y);
        b.x = std::clamp(b.x, vx, std::max(vx, vx + static_cast<float>(view.w) - b.w));
        b.y = std::clamp(b.y, vy, std::max(vy, vy + static_cast<float>(view.h) - b.h));
    }
    return b;
}

// A layout rectangle in the window's pixels, under a box (y down).
struct PxRect {
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    double W() const { return x1 - x0; }
    double H() const { return y1 - y0; }
};
inline PxRect ToWindow(const CoopLocalHudAnchor::Box& b, const LRect& r) {
    const double sx = b.w / kLayoutW, sy = b.h / kLayoutH;
    const double mx = b.x + b.w * 0.5, my = b.y + b.h * 0.5;
    return {mx + r.x0 * sx, my - r.y1 * sy, mx + r.x1 * sx, my - r.y0 * sy};
}
inline bool Inside(const PxRect& r, const CoopLocalLayout::Rect& v, double slack = 1e-3) {
    return r.x0 >= v.x - slack && r.y0 >= v.y - slack && r.x1 <= v.x + v.w + slack && r.y1 <= v.y + v.h + slack;
}

// ---- One look at a carousel: is everything of it in the opener's view ----------------------------------------------
struct Look {
    bool ok = false;              // a usable box
    bool picked_inside = false;   // the picked item's frame is whole in the view
    bool picked_middle = false;   // ... and in the middle of the view across (within a pixel)
    bool items_inside = false;    // what the game draws of every item is in the view
    bool parts_inside = false;    // the name, the hints, the arrows, the sort row are in the view
    bool layout_inside = false;   // the whole layout box is in the view (nothing of the carousel can cross)
    int whole_left = 0, whole_right = 0, edge_left = 0, edge_right = 0, hidden = 0;
    double pick_px = 0;           // the picked frame's width in pixels
    bool All() const { return ok && picked_inside && picked_middle && items_inside && parts_inside && layout_inside; }
};
inline Look LookAt(const CoopLocalLayout::Rect& view, int whole_w, int whole_h, const Opts& o, int count, int picked) {
    Look k;
    const CoopLocalHudAnchor::Box b = CarouselBox(view, whole_w, whole_h, o);
    if (!(b.w > 0) || !(b.h > 0) || count <= 0 || picked < 0 || picked >= count) return k;
    k.ok = true;
    const PxRect whole = ToWindow(b, {-kLayoutW * 0.5f, -kLayoutH * 0.5f, kLayoutW * 0.5f, kLayoutH * 0.5f});
    k.layout_inside = Inside(whole, view);
    const PxRect pick = ToWindow(b, ItemRect(picked, picked));
    k.picked_inside = Inside(pick, view);
    k.picked_middle = std::fabs((pick.x0 + pick.x1) * 0.5 - (view.x + view.w * 0.5)) <= 1.0;
    k.pick_px = pick.W();
    k.items_inside = true;
    for (int i = 0; i < count; i++) {
        const Seen s = SeenOf(picked, i);
        if (s == Seen::hidden) {
            k.hidden++;
            continue;
        }
        if (i != picked) {
            int& n = s == Seen::whole ? (i < picked ? k.whole_left : k.whole_right) : (i < picked ? k.edge_left : k.edge_right);
            n++;
        }
        if (!Inside(ToWindow(b, DrawnRect(picked, i)), view)) k.items_inside = false;
    }
    k.parts_inside = true;
    for (const Part& p : kParts)
        if (!Inside(ToWindow(b, p.r), view)) k.parts_inside = false;
    return k;
}

// The log line for a carousel's first frame in a half (the round reads it): its box, the view, the picked frame.
inline std::string Describe(int seat, const CoopLocalLayout::Rect& view, int whole_w, int whole_h, const Opts& o) {
    const CoopLocalHudAnchor::Box b = CarouselBox(view, whole_w, whole_h, o);
    if (!(b.w > 0) || !(b.h > 0)) return "quick swap: player " + std::to_string(seat + 1) + "'s view has no room for the carousel";
    const PxRect whole = ToWindow(b, {-kLayoutW * 0.5f, -kLayoutH * 0.5f, kLayoutW * 0.5f, kLayoutH * 0.5f});
    const PxRect pick = ToWindow(b, ItemRect(0, 0));
    char line[320];
    std::snprintf(line, sizeof line,
                  "quick swap: player %d's carousel box %.0f,%.0f %.0fx%.0f in their view %d,%d %dx%d (%s); picked frame "
                  "%.0f,%.0f %.0fx%.0f; %d whole items each side, the next under the game's own edge (keep-in %s, margin %d %%, size %d %%)",
                  seat + 1, b.x, b.y, b.w, b.h, view.x, view.y, view.w, view.h,
                  Inside(whole, view) ? "inside" : "CROSSES THE VIEW'S SIDE", pick.x0, pick.y0, pick.W(), pick.H(),
                  WholeEachSide(), o.keep_in ? "on" : "off", std::clamp(o.margin_pct, 0, 20), o.scale_pct);
    return line;
}

}  // namespace CoopLocalQsStrip
