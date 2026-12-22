// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: each HUD piece at its own corner of the player's view (stream hudfit, 2026-11-17).
//
// Why: the keep fit (coop_local_hud.h KeepFit / HudBox) puts the game's whole 16:9 HUD in a view as one box, as large
// as fits, at the view's top. Side by side, a view is 960 x 1080 of 1920 x 1080, so the box is 960 x 540 and fills only
// the top half of the view. Pieces the game puts at the bottom of the picture land in the middle of the view instead:
// P1's minimap (MapMenu_00, bottom right) sat about halfway down the left half (round M8b c2-16), and player 2's
// rupees, placed at the bottom of the same box, sat halfway down the right half (rounds M10a and M11a, x 1010, y 492).
// Each of the game's HUD screens has a canvas of its own (HudCanvases, one per screen), so each screen can take its own
// box: the same scale, moved to the side of the view its pieces are on in the game's layout.
//
// The game's HUD screens, by the screen's vtable (the guest address the HUD site notes, as kKeepCanvases), and where
// their pieces are in the game's 3840 x 2160 layout (UI/Layout2Archive/Common.Product...blarc, `<name>.buil`, pane
// positions from the centre, y up; read 2026-11-17). Which vtable is which layout: the pane names each screen's code
// asks for (static scan of the screen's virtual functions and their callees).
//  - PlayerStatus_00 0x84c0b710: hearts, magic, d-pad items (N_ScaleL_00 at -1920, 1078) and the item buttons
//    (N_ScaleR_00 at 1920, 1078): the top, both sides. Top, as before.
//  - MapMenu_00 0x84c08300: the minimap (N_MiniMapCap_00 1470, -544; N_VRS_00 1536, -690) and the small keys: bottom
//    right.
//  - DoCommand_00 0x84c05a50: the action buttons (N_PosType_00 234, -660): bottom, middle.
//  - CtrlGuide_00 0x84c05318 (0, -938) and HorseGauge_00 0x84c07400 (0, -792): bottom, middle.
//  - SaveLoadIcon_00 0x84c0c5d0 (-1720, -938): bottom left. EventSkip_00 0x84c068f8 (1796, -1018): bottom right.
//  - Location_00 0x84c07ec8 (the place name, from the middle), ActionGuide_00 0x84c02d48 and ActionGuideTips_00
//    0x84c030e0 (around 0, -100): the middle.
//  Any other screen keeps the top box (as before). [guess] DoCommand_00's, HorseGauge_00's and the guides' vtables
//  are matched by their pane names only; PlayerStatus_00's and MapMenu_00's names are unique to them.
//
// The game has no rupee counter of its own in play (PlayerStatus_00 has none; NumDisplay_00 is a counter that slides in
// at the top right when a number changes; full-screen stills show hearts only). The co-op module draws the rupees for
// player 2 already; player 1 gets the same counter, bottom left of its view (LICHII_COOP_LOCAL_P1_RUPEES=0: not).
//
// LICHII_COOP_LOCAL_HUD_ANCHOR=0: every screen and player 2's rupees in the top box, as before.
// Nothing here acts unless the views are split, so the normal co-op launch is unchanged.
//
// Full size (stream rc2-auto-7, ledger bug 7, 2026-11-21; credit ChaoticSPARTAN1): side by side the box above is
// 960 x 540, half the whole picture's HUD, so every piece drew at about 45% of the real hardware's size (rc2r1
// s-02-split: hearts 16 px against 38 px in the whole picture, saa9). Each half is the full 1080 lines tall, so a screen
// whose pieces keep to one side or to the bottom (FullFor) takes the WHOLE picture's scale (FullBox: the view's height
// over the picture's, at most 1), placed at its side of the view; the part of that box past the view holds none of its
// pieces. PlayerStatus_00 (hearts left, item right) gets full size in coop_local_hud_full.h (its left group moved);
// the middle screens (Location_00's frame, ActionGuide*: wider than a half at full size) and unknown top screens keep
// the box above. Player 2's module HUD (P2Hud / P2HudRight): its left pieces in a full-size box at the view's left,
// its item buttons in one at the view's right. Only where a half is narrower than the picture's shape (side by side);
// stacked, the full-scale box is the box above already. `full` is an argument (false: as before) so the tests and
// other callers keep the old boxes. Switches: LICHII_COOP_LOCAL_HUD_FULL=0 (all of it), _FULL_SIDES=0 (player 1's side
// and bottom screens), _FULL_P2=0 (player 2's HUD), _FULL_STATUS=0 (PlayerStatus_00, coop_local_hud_full.h).
//
// Standard C++ only, so the tests build it.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>

#include "coop_local_hud.h"
#include "coop_local_layout.h"
#include "coop_local_minimap_scale.h"   // (RC3.0.1, B118)
#include "coop_local_split.h"

namespace CoopLocalHudAnchor {

using CoopLocalHud::Box;

inline bool AnchorOn(const char* value = std::getenv("LICHII_COOP_LOCAL_HUD_ANCHOR")) {
    return !CoopLocalHud::Off(value);
}
inline bool P1RupeesOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P1_RUPEES")) {
    return !CoopLocalHud::Off(value);
}
// (rc2-auto-7) Full-size HUD pieces in split screen: on unless "0"; a part (`part`) on unless it or the whole is "0".
inline bool FullFrom(const char* full) { return !CoopLocalHud::Off(full); }
inline bool FullPartFrom(const char* full, const char* part) { return FullFrom(full) && !CoopLocalHud::Off(part); }
inline bool SidesOn() {
    static const bool on = FullPartFrom(std::getenv("LICHII_COOP_LOCAL_HUD_FULL"), std::getenv("LICHII_COOP_LOCAL_HUD_FULL_SIDES"));
    return on;
}
inline bool P2FullOn() {
    static const bool on = FullPartFrom(std::getenv("LICHII_COOP_LOCAL_HUD_FULL"), std::getenv("LICHII_COOP_LOCAL_HUD_FULL_P2"));
    return on;
}
// (review 2) Player 1's side and bottom screens ARE at full size: their switch, with the anchors on and the keep fit
// (P1FitFor gives a full box only then). For a module piece drawn over one of them (her marker over his minimap).
inline bool P1SidesFull(bool sides_on, bool anchor_on, CoopLocalHud::FitMode mode) {
    return sides_on && anchor_on && mode == CoopLocalHud::FitMode::Keep;
}
inline bool P1SidesFullNow() {
    static const bool on = P1SidesFull(SidesOn(), AnchorOn(), CoopLocalHud::FitFrom());
    return on;
}

// Which side of the view a screen's pieces keep to. Across, only a view wider than the box has room to move (stacked);
// side by side the box is the view's width already.
enum class V : std::uint8_t { Top, Middle, Bottom };
enum class H : std::uint8_t { Left, Middle, Right };
struct Anchor {
    V v = V::Top;
    H h = H::Middle;
    bool operator==(const Anchor&) const = default;
};
inline constexpr Anchor kTop{V::Top, H::Middle};   // (the keep fit's own box: unknown screens, and anchors off)

struct Screen {
    std::uint64_t vtable;
    const char* layout;
    Anchor at;
};
inline constexpr std::array<Screen, 10> kScreens{{
    {0x84c0b710, "PlayerStatus_00", {V::Top, H::Middle}},
    {0x84c08300, "MapMenu_00", {V::Bottom, H::Right}},
    {0x84c05a50, "DoCommand_00", {V::Bottom, H::Middle}},
    {0x84c05318, "CtrlGuide_00", {V::Bottom, H::Middle}},
    {0x84c07400, "HorseGauge_00", {V::Bottom, H::Middle}},
    {0x84c0c5d0, "SaveLoadIcon_00", {V::Bottom, H::Left}},
    {0x84c068f8, "EventSkip_00", {V::Bottom, H::Right}},
    {0x84c07ec8, "Location_00", {V::Middle, H::Middle}},
    {0x84c02d48, "ActionGuide_00", {V::Middle, H::Middle}},
    {0x84c030e0, "ActionGuideTips_00", {V::Middle, H::Middle}},
}};
inline const Screen* ScreenOf(std::uint64_t vtable) {
    for (const Screen& s : kScreens)
        if (s.vtable == vtable) return &s;
    return nullptr;
}
inline Anchor AnchorOf(std::uint64_t vtable) {
    const Screen* s = ScreenOf(vtable);
    return s ? s->at : kTop;
}

// The game's whole HUD (whole_w x whole_h) in `view`, as large as fits, keeping its shape (the keep fit's scale), at
// the view's side `a`. With kTop it is CoopLocalHud::HudBox. Empty for an unusable view.
inline Box AnchoredBox(const Box& view, float whole_w, float whole_h, Anchor a) {
    const Box b = CoopLocalHud::HudBox(view, whole_w, whole_h);
    if (!(b.w > 0) || !(b.h > 0)) return {};
    Box o = b;
    const float room_x = view.w - b.w, room_y = view.h - b.h;
    o.x = view.x + (a.h == H::Left ? 0.0f : a.h == H::Right ? room_x : room_x * 0.5f);
    o.y = view.y + (a.v == V::Top ? 0.0f : a.v == V::Bottom ? room_y : room_y * 0.5f);
    return o;
}

// (rc2-auto-7) Which screens take the full size: those keeping to a side or to the bottom of the view. Not the top
// middle (PlayerStatus_00 spans both sides; unknown screens) nor the middle (Location_00, ActionGuide*).
inline bool FullFor(Anchor a) { return a.h != H::Middle || a.v == V::Bottom; }
// The game's whole HUD at the whole picture's scale in `view` (the view's height over the picture's, at most 1), at its
// side `a`. Side by side it is wider than the view: it runs past the view on the side away from `a` (both ways for the
// middle). Where that scale fits the view's width (stacked) it is AnchoredBox. Empty for an unusable view.
inline Box FullBox(const Box& view, float whole_w, float whole_h, Anchor a) {
    if (!(view.w > 0) || !(view.h > 0) || !(whole_w > 0) || !(whole_h > 0)) return {};
    const float s = std::min(1.0f, view.h / whole_h);
    if (!(whole_w * s > view.w + 0.5f)) return AnchoredBox(view, whole_w, whole_h, a);
    Box o{0, 0, whole_w * s, whole_h * s};
    const float room_x = view.w - o.w, room_y = view.h - o.h;
    o.x = view.x + (a.h == H::Left ? 0.0f : a.h == H::Right ? room_x : room_x * 0.5f);
    o.y = view.y + (a.v == V::Top ? 0.0f : a.v == V::Bottom ? room_y : room_y * 0.5f);
    return o;
}
// The box a screen at side `a` takes: full size (`full` and FullFor), else AnchoredBox's.
inline Box BoxFor(const Box& view, float whole_w, float whole_h, Anchor a, bool full) {
    return full && FullFor(a) ? FullBox(view, whole_w, whole_h, a) : AnchoredBox(view, whole_w, whole_h, a);
}

// That box as the HUD canvas's fit (clip-space scale and centre, as CoopLocalHud::KeepFit).
inline CoopLocalSplit::Fit FitOf(const Box& b, int whole_w, int whole_h) {
    CoopLocalSplit::Fit f;
    if (whole_w <= 0 || whole_h <= 0 || !(b.w > 0) || !(b.h > 0)) return f;
    f.sx = static_cast<double>(b.w) / whole_w;
    f.sy = static_cast<double>(b.h) / whole_h;
    f.tx = (b.x + b.w * 0.5) / whole_w * 2.0 - 1.0;
    f.ty = 1.0 - (b.y + b.h * 0.5) / whole_h * 2.0;
    return f;
}
inline Box BoxOf(const CoopLocalLayout::Rect& r) {
    return {static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.w), static_cast<float>(r.h)};
}

// Player 1's fit for one HUD screen (by its vtable). The stretch fit, or anchors off: the one fit for every screen, as
// before (CoopLocalHud::P1Fit). (rc2-auto-7) `full`: the screens FullFor takes at full size (FullBox).
// (RC3.0.1, ledger B118) `map_scale` (coop_local_minimap_scale.h Factor(), 0.5 by default; 1: as before): MapMenu_00's
// box (his minimap) shrunk to that share toward his half's bottom right corner; every other screen as before.
inline constexpr std::uint64_t kMapMenuScreen = 0x84c08300;   // MapMenu_00 (kScreens)
inline CoopLocalSplit::Fit P1FitFor(const CoopLocalLayout::Rect& view, int whole_w, int whole_h,
                                    CoopLocalHud::FitMode mode, std::uint64_t vtable, bool anchor_on, bool full = false,
                                    float map_scale = 1.0f) {
    if (!anchor_on || mode == CoopLocalHud::FitMode::Stretch) return CoopLocalHud::P1Fit(view, whole_w, whole_h, mode);
    Box b = BoxFor(BoxOf(view), static_cast<float>(whole_w), static_cast<float>(whole_h), AnchorOf(vtable), full);
    if (vtable == kMapMenuScreen) b = CoopLocalMinimapScale::TowardBottomRight(b, map_scale);
    return FitOf(b, whole_w, whole_h);
}
// (RC3.0.1, B118) The share each split minimap is drawn at: the switch's, where his screens take their anchored boxes
// (anchors on, the keep fit: P1FitFor's own condition), else 1 (both maps as before). For the game's canvas fits
// (coop_local_game.cpp), the module's marks over his map (coop_local_map_marks_draw.h) and her map
// (coop_local_hud_draw.cpp) alike, so the two halves always match.
inline float P1MapScale(bool anchor_on, CoopLocalHud::FitMode mode, float factor) {
    return anchor_on && mode == CoopLocalHud::FitMode::Keep ? factor : 1.0f;
}
inline float P1MapScaleNow() {
    static const float s = P1MapScale(AnchorOn(), CoopLocalHud::FitFrom(), CoopLocalMinimapScale::Factor());
    return s;
}

// Where the rupees go: the box at the view's bottom left (the original game's place, and the side of the picture the
// game's own bottom pieces keep to). Anchors off: the top box, as before. (rc2-auto-7) `full` (anchors on): full size.
inline Box RupeeBox(const Box& view, float whole_w, float whole_h, bool anchor_on, bool full = false) {
    return anchor_on ? BoxFor(view, whole_w, whole_h, Anchor{V::Bottom, H::Left}, full) : AnchoredBox(view, whole_w, whole_h, kTop);
}

// (rc2-auto-7) Player 2's module HUD (CoopLocalHud::Place): `full`, the hearts, magic bar and rupees in a full-size box
// at the view's left (P2Hud) and the item buttons in one at its right (P2HudRight). Not `full` (or stacked): both are
// CoopLocalHud::HudBox, as before.
inline Box P2HudAt(const Box& view, float whole_w, float whole_h, bool full, H side) {
    const Box b = full ? FullBox(view, whole_w, whole_h, Anchor{V::Top, side}) : Box{};
    return b.w > view.w + 0.5f ? b : CoopLocalHud::HudBox(view, whole_w, whole_h);
}
inline Box P2Hud(const Box& view, float whole_w, float whole_h, bool full) { return P2HudAt(view, whole_w, whole_h, full, H::Left); }
inline Box P2HudRight(const Box& view, float whole_w, float whole_h, bool full) {
    return P2HudAt(view, whole_w, whole_h, full, H::Right);
}
// Player 2's module HUD in those two boxes: CoopLocalHud::Place for the hearts, magic bar and rupees in `hud`, and once
// more in `right` for the item buttons only (nothing else in it). The same box twice: Place once, as before.
inline CoopLocalHud::Layout PlaceP2(const Box& hud, const Box& right, const CoopLocalHud::Stats& s, bool buttons,
                                    float button_top, const Box* low) {
    if (right == hud || !(right.w > 0) || !(right.h > 0)) return CoopLocalHud::Place(hud, s, buttons, button_top, low);
    CoopLocalHud::Layout out = CoopLocalHud::Place(hud, s, false, button_top, low);
    if (buttons) {
        CoopLocalHud::Stats only = s;   // (no hearts, magic or rupees in the right box)
        only.life = only.max_life = only.mp = only.mp_max = only.rupees = -1;
        CoopLocalHud::Layout b = CoopLocalHud::Place(right, only, true, button_top);
        out.pieces.insert(out.pieces.end(), b.pieces.begin(), b.pieces.end());
        out.texts.insert(out.texts.end(), b.texts.begin(), b.texts.end());
    }
    return out;
}
// (rc2-auto-7) Player 2's module HUD in her view (coop_local_hud_draw.cpp Draw; after the view and the window's size,
// the same arguments as CoopLocalHud::Place): Place as before while her item buttons' box is her HUD box (not full,
// stacked); at full size side by side PlaceP2, the buttons in P2HudRight's box with its own ButtonTop (`button_top`
// was made for `hud`).
inline CoopLocalHud::Layout PlaceIn(const Box& view, float window_w, float window_h, const Box& hud, const CoopLocalHud::Stats& s,
                                    bool buttons, float button_top, const Box* low, bool full = P2FullOn()) {
    const Box right = P2HudRight(view, window_w, window_h, full);
    if (right == hud) return CoopLocalHud::Place(hud, s, buttons, button_top, low);
    return PlaceP2(hud, right, s, buttons, CoopLocalHud::ButtonTop(right, window_w), low);
}
// (rc2-auto-7, review 1 B3) The width player 2's notice line is fitted into (coop_local_hud_draw.cpp DrawNotice, given
// her HUD box; `px` its text size): the part of that box on the window. At full size her HUD box (P2Hud) is the whole
// picture's width and runs past the window's right edge; what is on the window is her half (she is always the right
// or the lower view, so her half ends at the window's right edge). Not full: the box, as before. None: the window.
inline float NoticeRoom(const Box* box, float window_w, float px) {
    const float w = box != nullptr && box->w > 0.0f ? std::min(box->w, window_w - box->x) : window_w;
    return w - 2.0f * px;
}

// Player 1's view in the window (w x h), from its rect in the world layer's pixels (CoopLocalHud::LayerRect): only
// while split in two (beside or below player 2's, as CoopLocalHud::P2View).
inline std::optional<Box> P1View(float min_x, float min_y, float max_x, float max_y, float w, float h) {
    if (!CoopLocalHud::P2View(min_x, min_y, max_x, max_y, w, h)) return std::nullopt;
    const float x0 = std::max(0.0f, min_x / CoopLocalHud::kLayerW * w), y0 = std::max(0.0f, min_y / CoopLocalHud::kLayerH * h);
    const float x1 = std::min(w, max_x / CoopLocalHud::kLayerW * w), y1 = std::min(h, max_y / CoopLocalHud::kLayerH * h);
    if (x1 - x0 < 1.0f || y1 - y0 < 1.0f) return std::nullopt;
    return Box{x0, y0, x1 - x0, y1 - y0};
}

}  // namespace CoopLocalHudAnchor

// (rc2-auto-7) PlayerStatus_00 at full size (its plan, the Mover and the two threads' handshake) for the files that use
// the anchors, coop_local_game.cpp among them. Included last: it uses the anchors above (this file is #pragma once).
#include "coop_local_hud_full.h"
