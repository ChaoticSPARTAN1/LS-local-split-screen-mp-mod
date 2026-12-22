// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the game's place-name card ("Kokiri Forest") in player 2's half too (ledger B071, same bug as B040 and
// B081; stream rc2-auto-10). Credit: ChaoticSPARTAN1.
//
// The bug (rounds tc2 h2/h6/h8/h10/h12, saa9 adult-qsx-p1-2c-other-B): on an area arrival the game's card is drawn in
// player 1's half only, mid left; player 2's half never gets one. The game has ONE Location_00 screen, fitted into player
// 1's view like every HUD screen (coop_local_hud_anchor.h), and its canvas is set up once at the start (the HUD site
// noted canvas 0x107e3da718 once in every round's log), so there is no per-frame draw to copy.
//
// The fix: while the game's own card is up, the module draws a copy in player 2's view, with the game's own letters
// (the card's font, ZeldaGlyphDeco: Nin-ZeldaGlyphs-v3-Deco) and line art (LocationDecoLine_00/_01 and their shadows),
// placed where the same screen lands in player 1's view, faded by the game's own animation frame. Both halves show the
// same card at the same moment, because it IS the game's card that decides.
//
// What the game's Location_00 screen holds (static read of main, 2026-11-21; vtable 0x84c07ec8, object 0x2e8 bytes; the
// screen is the canvas - 0x1b8, coop_local_split.h kCanvasScreen):
//  - its set-up (vtable slot 93, 0x833fe640) looks up four layout animations: +0x2b0 "LocationIn", +0x2b8 "Size",
//    +0x2c0 "ForceOut", +0x2c8 "RegionType"; and two text panes: +0x2d0 T_Location_00 (large), +0x2d8 T_Small_00.
//  - an animation's frame: its controller [anim + 0x20]; the frame, a float at controller + 0x18 (0x802f2b70); the frame
//    count, a u32 at [controller] + 0x28 (0x802f1340, compared as u16).
//  - its update (slot 96, 0x833fe820): a show delay (float +0x2e0, counted down, -1 when none) starts LocationIn; when
//    LocationIn (or ForceOut) reaches its last frame it stops both (frame back to 0, 0x802f0fe0) and closes the screen.
//    So the card is up exactly while 0 < LocationIn frame < its count, as long as that update runs. ForceOut fades it
//    early; [guess] which events start ForceOut (a menu? a load?): not read, and nothing here relies on it.
//  - its show (0x833fe960): Size's frame 0 or 1 (by a flag), RegionType's frame = the region (field / dungeon).
//  [guess] which Size frame is the small card: 1 (the bottom-left card of every round's stills; the large one is the
//  centred title with the corner frames). LICHII_COOP_LOCAL_P2_PLACE_CARD_SIZE=small|large forces one. RegionType 0 =
//  field art (_00), else dungeon art (_01) [guess]. Both are said in the log the first times, for the round to check.
//
// The words: the game's own text, read from its text pane once a pointer in the pane is seen to hold the same words as
// the place name of the scene (places.json, CoopHud::PlaceName); until then, and when that never happens, the scene's
// place name. So places that are areas of one scene (Lon Lon Ranch, Lake Hylia in Hyrule Field) get the game's words
// once the pane's place is known. LICHII_COOP_LOCAL_P2_PLACE_CARD_TEXT=0: the scene's place name only.
//
// Fix round 1 (review 2026-11-21 16:50):
//  - B1, the words again (B081): player 2's HUD, and so the copy, is not drawn while the picture is whole (a load, a
//    menu) or while player 2 has no fresh sample. When the old place's card is still up as a load starts and the new
//    place's card is up when the copy is drawn again, the run looks unbroken and the copy would keep the OLD words.
//    Fresh reads the words again after such a gap, or when LocationIn's frame went back (a new card). (The same defect
//    was found by the draft stream rc2-auto-20; this replaces its draft.) LICHII_COOP_LOCAL_P2_PLACE_CARD_REREAD=0:
//    once per run only, as before.
//  - B2, a frozen card: if the game stops updating Location_00 mid-card some other way than its own end (a load or
//    return to title with no ForceOut, a cutscene) the frame would stay between 0 and the count and the copy would stay
//    up for ever. Stuck hides the copy while the frame has not moved for kStuckMs of drawn frames, and after a gap
//    until the frame has moved once; it shows it again as soon as the frame moves. [guess] that a live card's frame
//    never holds still for a second (a hold would only hide player 2's copy until it moves again).
//    LICHII_COOP_LOCAL_P2_PLACE_CARD_STUCK=0: no such guard, as before.
//
// LICHII_COOP_LOCAL_P2_PLACE_CARD=0: no copy (as before). Nothing here acts unless player 2's HUD is drawn (the views
// split), so the normal co-op launch and single player are unchanged.
//
// Standard C++ only (tests/lichii/local_place_card_test.cpp).
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"

namespace CoopLocalPlaceCard {

using CoopLocalHud::Box;
using CoopLocalHud::ReadFn;

// ---- Switches ------------------------------------------------------------------------------------------------------

inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_PLACE_CARD")) { return !CoopLocalHud::Off(value); }
inline bool PaneTextOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_PLACE_CARD_TEXT")) {
    return !CoopLocalHud::Off(value);
}
enum class SizeMode : std::uint8_t { Auto, Small, Large };
inline bool RereadOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_PLACE_CARD_REREAD")) {
    return !CoopLocalHud::Off(value);
}
inline bool StuckOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_PLACE_CARD_STUCK")) {
    return !CoopLocalHud::Off(value);
}
inline SizeMode SizeFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_PLACE_CARD_SIZE")) {
    if (value == nullptr) return SizeMode::Auto;
    if (std::strcmp(value, "small") == 0) return SizeMode::Small;
    if (std::strcmp(value, "large") == 0) return SizeMode::Large;
    return SizeMode::Auto;
}

// ---- The game's screen ---------------------------------------------------------------------------------------------

namespace addr {
inline constexpr std::uint64_t kLocationScreen = 0x84c07ec8;   // Location_00's vtable (coop_local_hud_anchor.h kScreens)
inline constexpr std::uint64_t kCanvasScreen = 0x1b8;          // the screen this far before its canvas
inline constexpr std::uint64_t kAnimIn = 0x2b0, kAnimSize = 0x2b8, kAnimOut = 0x2c0, kAnimRegion = 0x2c8;
inline constexpr std::uint64_t kPaneLarge = 0x2d0, kPaneSmall = 0x2d8;
inline constexpr std::uint64_t kDelay = 0x2e0;
inline constexpr std::uint64_t kAnimCtrl = 0x20, kCtrlFrame = 0x18, kResFrames = 0x28;
}  // namespace addr

// Where the screen is: the HUD site (Game::HudFit, the canvas thread) notes the canvas whose screen is Location_00;
// any thread reads it.
class Watch {
public:
    void Canvas(std::uint64_t canvas, std::uint64_t vtable) {
        if (vtable == addr::kLocationScreen && canvas > addr::kCanvasScreen) canvas_.store(canvas, std::memory_order_relaxed);
    }
    // The HUD site's call for any canvas: its screen's vtable read here (one guest read; none for the canvas already
    // noted).
    void Note(std::uint64_t canvas, const ReadFn& read) {
        if (canvas <= addr::kCanvasScreen || !read || canvas == canvas_.load(std::memory_order_relaxed)) return;
        std::uint64_t vt = 0;
        if (read(canvas - addr::kCanvasScreen, &vt, 8)) Canvas(canvas, vt);
    }
    std::uint64_t Screen() const {
        const std::uint64_t c = canvas_.load(std::memory_order_relaxed);
        return c != 0 ? c - addr::kCanvasScreen : 0;
    }

private:
    std::atomic<std::uint64_t> canvas_{0};
};
inline Watch& TheWatch() {
    static Watch watch;
    return watch;
}

struct Anim {
    float frame = 0;
    int frames = 0;
};
struct Card {
    Anim in, size, out, region;
    float delay = -1;
};

enum class ReadWhy : std::uint8_t { ok, no_screen, screen_gone, no_anim, bad_values };
inline const char* WhyText(ReadWhy w) {
    switch (w) {
    case ReadWhy::ok: return "read";
    case ReadWhy::no_screen: return "the game's Location_00 screen was never noted (no HUD site line for vtable 0x84c07ec8)";
    case ReadWhy::screen_gone: return "the noted screen is not Location_00 any more (freed or set up elsewhere)";
    case ReadWhy::no_anim: return "an animation of the screen could not be read";
    default: return "the screen's animation frames are not sensible numbers";
    }
}

inline std::optional<Anim> ReadAnim(const ReadFn& read, std::uint64_t screen, std::uint64_t at) {
    std::uint64_t anim = 0, ctrl = 0, res = 0;
    float frame = 0;
    std::uint32_t frames = 0;
    if (!read || !read(screen + at, &anim, 8) || anim == 0 || !read(anim + addr::kAnimCtrl, &ctrl, 8) || ctrl == 0 ||
        !read(ctrl + addr::kCtrlFrame, &frame, 4) || !read(ctrl, &res, 8) || res == 0 ||
        !read(res + addr::kResFrames, &frames, 4))
        return std::nullopt;
    return Anim{frame, static_cast<int>(frames & 0xFFFFu)};
}
inline bool Sensible(const Anim& a) { return std::isfinite(a.frame) && a.frame >= -1.0f && a.frame <= 100000.0f; }

inline ReadWhy ReadCard(std::uint64_t screen, const ReadFn& read, Card& out) {
    if (screen == 0) return ReadWhy::no_screen;
    std::uint64_t vt = 0;
    if (!read || !read(screen, &vt, 8) || vt != addr::kLocationScreen) return ReadWhy::screen_gone;
    const auto in = ReadAnim(read, screen, addr::kAnimIn), size = ReadAnim(read, screen, addr::kAnimSize);
    const auto out_ = ReadAnim(read, screen, addr::kAnimOut), region = ReadAnim(read, screen, addr::kAnimRegion);
    if (!in || !size || !out_ || !region) return ReadWhy::no_anim;
    if (!Sensible(*in) || !Sensible(*size) || !Sensible(*out_) || !Sensible(*region) || in->frames <= 0)
        return ReadWhy::bad_values;
    out.in = *in, out.size = *size, out.out = *out_, out.region = *region;
    float delay = -1;
    if (read(screen + addr::kDelay, &delay, 4) && std::isfinite(delay)) out.delay = delay;
    return ReadWhy::ok;
}

// The game's card is up: LocationIn between its first and last frame (the update stops it, back to 0, at the last).
inline bool Up(const Card& c) {
    return c.in.frames > 0 && c.in.frame > 0.0f && c.in.frame < static_cast<float>(c.in.frames);
}

// How opaque the copy is, 0 to 1, from the game's frame: in over kFadeIn frames, out from kOutFrom (the screen's own
// "past frame 180" test, 0x833feb60; three quarters of the count for a shorter one) to the last frame, and faster while
// ForceOut plays. [guess] the curve's shape (the layout's keys are not read); the start and the end are the game's.
inline constexpr float kFadeIn = 20.0f, kOutFrom = 180.0f;
inline float AlphaOf(const Card& c) {
    if (!Up(c)) return 0.0f;
    const float n = static_cast<float>(c.in.frames), f = c.in.frame;
    float a = std::min(1.0f, f / kFadeIn);
    const float from = n > kOutFrom + 1.0f ? kOutFrom : n * 0.75f;
    if (f > from) a = std::min(a, (n - f) / (n - from));
    if (c.out.frames > 0 && c.out.frame > 0.0f)
        a *= std::clamp(1.0f - c.out.frame / static_cast<float>(c.out.frames), 0.0f, 1.0f);
    return std::clamp(a, 0.0f, 1.0f);
}

enum class Variant : std::uint8_t { Small, Large };
inline Variant VariantOf(const Card& c, SizeMode m) {
    if (m == SizeMode::Small) return Variant::Small;
    if (m == SizeMode::Large) return Variant::Large;
    return c.size.frame >= 0.5f ? Variant::Small : Variant::Large;   // [guess] see the top
}
inline int RegionOf(const Card& c) { return c.region.frame >= 0.5f ? 1 : 0; }   // 0 field art, 1 dungeon art [guess]

// Run edges, for the log (the draw thread).
class Runs {
public:
    enum class Edge : std::uint8_t { none, began, ended };
    Edge Step(bool up) {
        const bool was = up_;
        up_ = up;
        return up == was ? Edge::none : up ? Edge::began : Edge::ended;
    }

private:
    bool up_ = false;
};

// The copy is drawn once a presented frame (16 to 33 ms); a load or a menu that makes the picture whole is far longer.
inline constexpr std::uint64_t kGapMs = 250;

// B1: when the words must be read again although Runs saw no new run. One call per draw (and one with `up` false when
// the card is down or could not be read); `now_ms` from a steady clock.
class Fresh {
public:
    static constexpr float kBackFrames = 1.0f;   // LocationIn only counts up within one card
    enum class Why : std::uint8_t { none, first, gap, restart };
    Why Step(bool up, float frame, std::uint64_t now_ms) {
        const bool had = seen_ && up_;
        const std::uint64_t last = last_ms_;
        seen_ = true, last_ms_ = now_ms;
        if (!up) {
            up_ = false;
            return Why::none;
        }
        Why why = Why::none;
        if (!had) why = Why::first;
        else if (now_ms > last + kGapMs || now_ms < last) why = Why::gap;
        else if (frame + kBackFrames < frame_) why = Why::restart;
        up_ = true, frame_ = frame;
        return why;
    }
    static bool Again(Why w) { return w == Why::gap || w == Why::restart; }

private:
    bool seen_ = false, up_ = false;
    std::uint64_t last_ms_ = 0;
    float frame_ = 0;
};
inline const char* FreshText(Fresh::Why w) {
    switch (w) {
    case Fresh::Why::gap: return "the copy was not drawn for a while: a load or a menu made the picture whole";
    case Fresh::Why::restart: return "the game's card started again: its LocationIn frame went back";
    case Fresh::Why::first: return "a new card";
    default: return "-";
    }
}

// B2: the copy is held back while the game's LocationIn frame does not move: after kStuckMs of drawn frames with no
// move (time across a gap does not count), and after a gap until the frame has moved once. Shown again when it moves.
class Stuck {
public:
    static constexpr std::uint64_t kStuckMs = 1000;
    struct Answer {
        bool hide = false;
        bool stuck_now = false;   // this call found it stuck (for the log)
        bool moved_again = false; // this call saw a stuck frame move again (for the log)
    };
    Answer Step(bool up, float frame, std::uint64_t now_ms) {
        const bool had = seen_ && up_;
        const std::uint64_t last = last_ms_;
        seen_ = true, last_ms_ = now_ms;
        if (!up) {
            up_ = false, stuck_ = false, wait_ = false, still_ms_ = 0;
            return {};
        }
        Answer a;
        const bool moved = frame != frame_;
        frame_ = frame;
        if (!had) {   // a new card: its frame has just left 0
            up_ = true, stuck_ = false, wait_ = false, still_ms_ = 0;
            return a;
        }
        if (moved) {
            a.moved_again = stuck_;
            stuck_ = false, wait_ = false, still_ms_ = 0;
            return a;
        }
        if (now_ms > last + kGapMs || now_ms < last) {
            wait_ = true;   // not moved across a gap: held back until it moves (a paused game moves on at once)
        } else {
            still_ms_ += now_ms - last;
            if (!stuck_ && still_ms_ >= kStuckMs) stuck_ = true, a.stuck_now = true;
        }
        a.hide = stuck_ || wait_;
        return a;
    }
    bool IsStuck() const { return stuck_; }

private:
    bool seen_ = false, up_ = false, stuck_ = false, wait_ = false;
    std::uint64_t last_ms_ = 0, still_ms_ = 0;
    float frame_ = 0;
};

// ---- Where the copy goes -------------------------------------------------------------------------------------------

// The box the game's Location_00 screen takes in a view (the same as player 1's: coop_local_hud_anchor.h P1FitFor), in
// window pixels: anchors on, its own anchor; off, the keep fit's top box; the stretch fit, the whole view.
inline Box CardBox(const Box& view, float whole_w, float whole_h, bool anchor_on, CoopLocalHud::FitMode mode) {
    if (mode == CoopLocalHud::FitMode::Stretch) return view;
    return CoopLocalHudAnchor::AnchoredBox(view, whole_w, whole_h,
                                           anchor_on ? CoopLocalHudAnchor::AnchorOf(addr::kLocationScreen)
                                                     : CoopLocalHudAnchor::kTop);
}

// The layout's grid (UI/Layout2Archive Location_00.buil, 3840 x 2160 from the centre, y up) and the card's places in it.
// Small: N_SmallDisplay_00 at (-1720, -760), the words' left edge there and their capitals centred on it; the line
// (P_DecoLine_00, 96 high) under them, its stroke at y -860. Measured on saa9 adult-qsx-p1-2c-other-B (the game's own
// card at 960 x 540 of the HUD box): letters 1004 grid units across for "Kokiri Forest", capitals 128 high, so an em
// of 196 (the font's capitals are 0.64 of its em); the line starts 40 left of the words and ends 136 right of them.
// Large: N_Text_00 at (0, -746), centred, a 220-high box (a 236 em) [guess: the large card was not seen in a round].
inline constexpr float kGridW = 3840.0f, kGridH = 2160.0f;
inline constexpr float kSmallLeft = -1720.0f, kSmallMid = -756.0f, kSmallEm = 196.0f;
inline constexpr float kLineBefore = 40.0f, kLineAfter = 136.0f, kLineY = -860.0f, kLineH = 96.0f;
inline constexpr float kLargeMid = -746.0f, kLargeEm = 236.0f;
// The line picture (277 x 64): its stroke at row 36.5, drawn from column 16, its flourish from column 185 (split there
// by tools/puppet_pack/place_card.py: the bar part is stretched to the words, the flourish keeps its shape).
inline constexpr float kLineTexW = 277.0f, kLineTexH = 64.0f, kLineStroke = 36.5f, kLineFirst = 16.0f, kLineSplit = 185.0f;

struct Placed {
    float x = 0, y = 0, px = 0;   // the words' top left and size, window pixels (y: the top for the text call)
    bool line = false;
    Box bar, end;                 // the line's two pictures
};
// `text_w`: the words' width at `px` = 1 (the font's width per pixel of size). `ascent`, `cap`: the font's metrics as
// fractions of its size (CoopDraw::FontMetrics).
inline Placed Place(const Box& box, Variant v, float text_w, float ascent, float cap) {
    Placed p;
    if (!(box.w > 0) || !(box.h > 0)) return p;
    const float u = box.w / kGridW;
    const auto gx = [&](float x) { return box.x + (x + kGridW * 0.5f) * u; };
    const auto gy = [&](float y) { return box.y + (kGridH * 0.5f - y) * u; };
    const float em = (v == Variant::Small ? kSmallEm : kLargeEm);
    p.px = em * u;
    const float width = std::max(0.0f, text_w) * p.px;
    const float mid = gy(v == Variant::Small ? kSmallMid : kLargeMid);
    p.y = mid - (ascent - cap * 0.5f) * p.px;
    if (v == Variant::Large) {
        p.x = gx(0.0f) - width * 0.5f;
        return p;
    }
    p.x = gx(kSmallLeft);
    p.line = true;
    const float k = kLineH / kLineTexH * u;   // window pixels per picture pixel
    const float left = p.x - kLineBefore * u - kLineFirst * k, right = p.x + width + kLineAfter * u + (kLineTexW - 265.0f) * k;
    const float top = gy(kLineY) - kLineStroke * k, h = kLineH * u;
    const float end_w = (kLineTexW - kLineSplit) * k;
    p.end = {right - end_w, top, end_w, h};
    p.bar = {left, top, std::max(0.0f, right - end_w - left), h};
    return p;
}

// ---- The game's words ----------------------------------------------------------------------------------------------

// A UTF-16LE string (to its first NUL) as UTF-8, when it looks like a place name: 2 to 48 letters, digits, spaces and
// the marks names have; nothing else (a pointer to anything else is not the pane's text).
inline std::optional<std::string> PlaceText(const std::uint8_t* b, std::size_t n) {
    std::string out;
    std::size_t chars = 0;
    bool letter = false;
    for (std::size_t i = 0; i + 1 < n; i += 2) {
        const std::uint32_t c = b[i] | (static_cast<std::uint32_t>(b[i + 1]) << 8);
        if (c == 0) {
            if (chars < 2 || !letter) return std::nullopt;
            return out;
        }
        if (++chars > 48) return std::nullopt;
        const bool ascii_letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        const bool latin = c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7;
        const bool mark = c == ' ' || c == '\'' || c == '-' || c == '.' || c == ',' || c == '&' || c == '!' || c == 0x2019;
        if (!(ascii_letter || latin || mark || (c >= '0' && c <= '9'))) return std::nullopt;
        letter = letter || ascii_letter || latin;
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return std::nullopt;   // (no end within n bytes)
}

// The text pane's words. Until a pointer at some offset of the pane is seen to hold the scene's place name (`expected`),
// each lookup scans the pane's pointers once and answers `expected`; from then on that offset is read (locked).
class PaneText {
public:
    static constexpr std::uint64_t kScan = 0x300;     // pane bytes scanned for pointers
    static constexpr std::size_t kTextBytes = 98;     // 48 UTF-16 letters and the NUL
    struct Answer {
        std::string text;
        bool from_pane = false;
        bool locked_now = false;   // this call found and locked the offset
    };
    Answer Words(std::uint64_t pane, const ReadFn& read, const std::string& expected) {
        Answer a{expected, false, false};
        if (pane == 0 || !read) return a;
        if (locked_) {
            if (const auto t = At(pane, *locked_, read)) a.text = *t, a.from_pane = true;
            return a;
        }
        if (expected.empty()) return a;
        for (std::uint64_t off = 0; off < kScan; off += 8) {
            const auto t = At(pane, off, read);
            if (t && *t == expected) {
                locked_ = off;
                a.from_pane = true, a.locked_now = true;
                return a;
            }
        }
        return a;
    }
    std::optional<std::uint64_t> Locked() const { return locked_; }

private:
    static std::optional<std::string> At(std::uint64_t pane, std::uint64_t off, const ReadFn& read) {
        std::uint64_t p = 0;
        if (!read(pane + off, &p, 8) || p < 0x10000 || (p & 1) != 0) return std::nullopt;
        std::uint8_t buf[kTextBytes]{};
        if (!read(p, buf, sizeof buf)) return std::nullopt;
        return PlaceText(buf, sizeof buf);
    }
    std::optional<std::uint64_t> locked_;
};

}  // namespace CoopLocalPlaceCard
