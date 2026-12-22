// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: a second copy of the game's shared screens in the other half: the autosave icon (ledger B050,
// HUD-INVENTORY H38), the challenge banner (B051, H22), the minigame timer, count, "Ready... Go!" and "Finished!" (B041,
// H34). Credit: ChaoticSPARTAN1. Stream rc2hud-10-b (follow-up of rc2hud-10, coop_local_route.h).
//
// The bug: the game has ONE of each of these screens, with one canvas. rc2hud-10 puts that one canvas into the half of
// the player it is for (the autosave icon in player 1's, the others in the half of the player who started the event),
// so the other half has none. One canvas cannot be drawn twice (its matrix is written once a frame, coop_local_split.h
// HudCanvases), so the other half's copy is drawn by the module, as the place-name card's (coop_local_place_card.h).
//
// What decides that the copy is up: the game's own draw test (static read of the game image, rc2hud-10-b
// tools/re.sh; handoff 2026-11-22_0125). All of these screens (and Location_00) share one base class: vtable slot 41,
// 0x8379bc90, is the screen's draw, and it draws the layout only when
//   [screen+0x1a8] == 1, ([screen+0x1a9] & 1) == 0, ([screen+0x1ae] & 0x10) != 0, ([screen+0x1ae] & 0x2000) == 0,
//   [screen+0x1a6] != 0 and [screen+0x1a7] != 2.
// [screen+0x1a6] is the screen's state: slot 72 (0x802eda10) sets 2 (open), slot 73 (0x802f8af0, plays "close") sets
// 3 (closing), slot 75 (0x80c80a10) sets 0 (closed); 1 = [guess] opening. So the copy is up on exactly the frames the
// game draws the original, whatever screen it is: no per-screen "is it up" guess.
//
// What the copy shows (each screen's setup, vtable slot 93, stores its layout animations; tools/re.sh dis):
//  AUTOSAVE  SaveLoadIcon_00: the game's icon (its ring SaveIcon_00 over its shadow SaveIconSh_00, from the HUD pack),
//            and "Saving..." (the game's word) while its EnableText animation (+0x2b0) is on.
//  READYGO   ReadyGo_00: "Ready..." while its L_00/Ready animation (+0x2b8) plays, "Go!" while L_00/Go (+0x2c0) plays
//            (the game's words, the game's ZeldaGlyphDeco font = the place card's font-place.otf).
//  FINISH    MiniGameFinish_00: SetType (0x833fc190) sets its Type animation (+0x2b8) to the type's number; the
//            layout's N_Type_01 holds "Cleared!" and N_Type_02 "Finished!" [inference: frame 1 Cleared!, 2 Finished!];
//            "New Record!" while IsNewRecords (+0x2b0) is on. Over the game's MiniGameFinishBg_00 band.
//  CHALLENGE ChallengeAttention_00, TIMER MiniGameTimer_00, MGCOUNT NumDisplayMiniGame_00: their words change at run
//            time (an event's name, the time, a count), so they are read from the screen's own text panes:
//            panes by name (FindPane 0x8045e1e0 -> 0x8045e300): R = [layout + 0x80], its map M = [R + 0xf8], names
//            [M + 0x20][i], count u32 [M + 0x38]; pane i = [R + 0x100] + i * 0xb0; a text box when [pane + 0xa8] &
//            0x3c00000 == 0x800000. Its text (SetText 0x8045b970 -> 0x80459520 -> 0x80459680): T = [[pane + 8] + 8],
//            the string [T + 0xf0], its length u32 [T + 0x124]. [guess] UTF-16LE; [unknown] whether a message's
//            arguments (the timer's "0000") are expanded there. Words that are not plain text (a tag, a button glyph)
//            are not drawn: that screen's copy is then left out and the log says why (the probe line has the bytes).
// Places: the copy is drawn in the same box as the original in its half (the screen's own side of the view,
// coop_local_route.h kElements `at`), at the layout's own grid places (rc2hud-10 tools/dump_layouts.py, scratch/lay):
// SaveLoadIcon N_InOut_00 (-1720, -938) + Pa_Load_00 (2, 2), the icon part at 0.8; MiniGameTimer N_All_00 (0, 904);
// NumDisplayMiniGame N_InOut_00 (0, 904) + N_PosPattern_00 (0, -150); ChallengeAttention N_Challenge_00 (660, 306);
// PaReadyGo N_All_00 (0, 114); MiniGameFinish N_All_00 (0, 144) + P_Bg_00 (0, 22). [guess] the sizes: a picture at its
// texture's size in grid units, the words' em per screen (kSpecs); LICHII_COOP_LOCAL_MIRROR_<KEY>_SCALE tunes one.
//
// Where the copy goes: every seated player's half that the original is NOT in. The original's half is the route's
// decision for that screen (coop_local_route.h Decide): left to the older rules = player 1's half; a seat = that
// seat's; "whole" (across both halves) = no copy. Never while the picture is whole; never in a half with a quick swap
// carousel up.
//
// Switches (read once):
//   LICHII_COOP_LOCAL_MIRROR=0              none of it (as RC2.1: one half only); not a guest read is made.
//   LICHII_COOP_LOCAL_MIRROR_<KEY>=0|on|probe   one screen: 0 no copy; probe the log lines only, no copy; on (default).
//   LICHII_COOP_LOCAL_MIRROR_<KEY>_SCALE=<0.25..4>  that copy's size (default 1).
//   LICHII_COOP_LOCAL_MIRROR_PROBE=0         no probe lines.
// Nothing here acts unless player 2's HUD is drawn (the views split with player 2 seated), so single player and the
// normal co-op launch are unchanged.
//
// Standard C++ only (tests/lichii/local_mirror_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_place_card.h"
#include "coop_local_route.h"

namespace CoopLocalMirror {

using CoopLocalHud::Box;
using CoopLocalHud::ReadFn;
using CoopLocalHudAnchor::Anchor;

inline constexpr int kSeats = 2;   // (two views: the copy goes into player 1's or player 2's half)

// ---- The screens ----------------------------------------------------------------------------------------------------
enum class Key : std::uint8_t { autosave, challenge, timer, mgcount, readygo, finish };
inline constexpr int kCount = 6;

// A picture of the copy: the HUD pack's file, its centre and size in the layout's grid (3840 x 2160, y up).
struct Pic {
    const char* file;   // nullptr: none
    float x, y, w, h;
    std::uint32_t tint;   // (straight RGBA as CoopDraw::Rgba: r | g << 8 | b << 16 | a << 24)
};
// A line of words: its centre and em in the grid; `left`: x is its left edge (else its centre).
struct Line {
    float x, y, em;
    bool left;
};
struct Spec {
    Key key;
    const char* name;        // LICHII_COOP_LOCAL_MIRROR_<name>; the same as coop_local_route.h's element key
    std::uint64_t vtable;    // the screen class's vtable (= coop_local_route.h kElements)
    const char* layout;
    const char* what;
    bool deco;               // the words in the game's ZeldaGlyphDeco (the place card's font), else the HUD font
    std::array<Pic, 2> pics; // drawn first, in order (shadow, then the picture)
    std::array<Line, 2> lines;
};
inline constexpr std::uint32_t Rgba(int r, int g, int b, int a) {
    return static_cast<std::uint32_t>(r) | static_cast<std::uint32_t>(g) << 8 | static_cast<std::uint32_t>(b) << 16 |
           static_cast<std::uint32_t>(a) << 24;
}
// The game's masks are white; its materials tint them. [guess] the tints (no still of these screens yet): the ring and
// words white, the shadows and bands dark and see-through as the game's other bands (the guide's 0x9C000000).
inline constexpr std::uint32_t kWhite = Rgba(255, 255, 255, 255);
inline constexpr std::uint32_t kShade = Rgba(0, 0, 0, 120);
inline constexpr std::uint32_t kBand = Rgba(0, 0, 0, 156);
inline constexpr Pic kNoPic{nullptr, 0, 0, 0, 0, 0};
inline constexpr std::array<Spec, kCount> kSpecs{{
    {Key::autosave, "AUTOSAVE", 0x84c0c5d0, "SaveLoadIcon_00", "autosave icon", false,
     {{{"mirror-saveicon-sh.png", -1718.0f, -936.0f, 102.4f, 102.4f, kShade},
       {"mirror-saveicon.png", -1718.0f, -936.0f, 102.4f, 102.4f, kWhite}}},
     {{{-1664.0f, -934.0f, 52.0f, true}, {0, 0, 0, false}}}},
    {Key::challenge, "CHALLENGE", 0x84bba110, "ChallengeAttention_00", "challenge banner", false,
     {{{"mirror-challenge-band.png", 660.0f, 306.0f, 813.0f, 208.0f, kBand}, kNoPic}},
     {{{660.0f, 336.0f, 64.0f, false}, {660.0f, 262.0f, 44.0f, false}}}},
    {Key::timer, "TIMER", 0x84c10348, "MiniGameTimer_00", "minigame timer", false,
     {{{"mirror-timer-band.png", 0.0f, 904.0f, 858.0f, 113.0f, kBand}, kNoPic}},
     {{{0.0f, 902.0f, 80.0f, false}, {0, 0, 0, false}}}},
    {Key::mgcount, "MGCOUNT", 0x84c09da8, "NumDisplayMiniGame_00", "minigame count", false,
     {{{"mirror-count-band.png", 0.0f, 754.0f, 280.0f, 80.0f, kBand}, kNoPic}},
     {{{0.0f, 754.0f, 60.0f, false}, {0, 0, 0, false}}}},
    {Key::readygo, "READYGO", 0x84c0c238, "ReadyGo_00", "ready / go", true,
     {{kNoPic, kNoPic}},
     {{{0.0f, 114.0f, 220.0f, false}, {0, 0, 0, false}}}},
    {Key::finish, "FINISH", 0x84c06c90, "MiniGameFinish_00", "minigame finish", true,
     {{{"mirror-finish-band.png", 0.0f, 166.0f, 2560.0f, 320.0f, kBand}, kNoPic}},
     {{{0.0f, 144.0f, 180.0f, false}, {0.0f, 367.0f, 64.0f, false}}}},
}};
inline int IndexOf(std::uint64_t vtable) {
    for (int i = 0; i < kCount; i++)
        if (kSpecs[static_cast<std::size_t>(i)].vtable == vtable) return i;
    return -1;
}
inline const Spec& SpecOf(Key k) { return kSpecs[static_cast<std::size_t>(k)]; }
// The screen's side of a view: the route's own (one table for both, so the copy sits where the original sits).
inline Anchor AnchorOf(const Spec& s) {
    if (const CoopLocalRoute::Element* e = CoopLocalRoute::ElementOf(s.vtable)) return e->at;
    return CoopLocalHudAnchor::kTop;
}

// ---- The switches ---------------------------------------------------------------------------------------------------
inline constexpr const char* kMaster = "LICHII_COOP_LOCAL_MIRROR";
inline std::string SwitchOf(const char* name, const char* tail = nullptr) {
    std::string s = std::string(kMaster) + "_" + name;
    if (tail != nullptr) s += std::string("_") + tail;
    return s;
}
enum class Mode : std::uint8_t { off, on, probe };
inline Mode ParseMode(const char* v) {
    if (v == nullptr || *v == '\0') return Mode::on;
    if (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0) return Mode::off;
    if (std::strcmp(v, "probe") == 0) return Mode::probe;
    return Mode::on;   // ("1", "on", anything else: the default)
}
inline float ParseScale(const char* v) {
    if (v == nullptr || *v == '\0') return 1.0f;
    char* end = nullptr;
    const float f = std::strtof(v, &end);
    if (end == v || !std::isfinite(f) || f < 0.25f || f > 4.0f) return 1.0f;
    return f;
}
using GetEnv = std::function<const char*(const char*)>;
struct Config {
    bool on = true;            // the master
    bool probe_lines = true;   // LICHII_COOP_LOCAL_MIRROR_PROBE
    std::array<Mode, kCount> mode{};
    std::array<float, kCount> scale{};
    static Config From(const GetEnv& get = [](const char* n) -> const char* { return std::getenv(n); }) {
        Config c;
        c.on = !CoopLocalHud::Off(get(kMaster));
        c.probe_lines = !CoopLocalHud::Off(get(SwitchOf("PROBE").c_str()));
        for (int i = 0; i < kCount; i++) {
            const Spec& s = kSpecs[static_cast<std::size_t>(i)];
            c.mode[static_cast<std::size_t>(i)] = c.on ? ParseMode(get(SwitchOf(s.name).c_str())) : Mode::off;
            c.scale[static_cast<std::size_t>(i)] = ParseScale(get(SwitchOf(s.name, "SCALE").c_str()));
        }
        if (!c.on) c.probe_lines = false;
        return c;
    }
    bool Any() const {
        for (Mode m : mode)
            if (m != Mode::off) return true;
        return false;
    }
};

// ---- The game's screen (static read, see the top) --------------------------------------------------------------------
namespace addr {
inline constexpr std::uint64_t kCanvasScreen = 0x1b8;   // the screen this far before its canvas (coop_local_split.h)
inline constexpr std::uint64_t kLayout = 0x28;
inline constexpr std::uint64_t kClose = 0x1a5, kState = 0x1a6, kStateB = 0x1a7, kEnabled = 0x1a8, kHold = 0x1a9;
inline constexpr std::uint64_t kFlags = 0x1ae;
inline constexpr std::uint16_t kFlagShown = 0x10, kFlagOff = 0x2000;
// the setups' animations (slot 93 of each)
inline constexpr std::uint64_t kSaveEnableText = 0x2b0;
inline constexpr std::uint64_t kReady = 0x2b8, kGo = 0x2c0;
inline constexpr std::uint64_t kFinishRecords = 0x2b0, kFinishType = 0x2b8;
// panes (FindPane) and their text (SetText)
inline constexpr std::uint64_t kRoot = 0x80, kMap = 0xf8, kNames = 0x20, kNameCount = 0x38, kPanes = 0x100;
inline constexpr std::uint64_t kPaneSize = 0xb0, kPaneType = 0xa8, kPaneExt = 8, kExtText = 8;
inline constexpr std::uint32_t kTypeMask = 0x3c00000, kTypeText = 0x800000;
inline constexpr std::uint64_t kTextString = 0xf0, kTextLength = 0x124;
inline constexpr std::uint32_t kMostPanes = 512, kMostChars = 64;
}  // namespace addr

struct Base {
    std::uint8_t close = 0, state = 0, state_b = 0, enabled = 0, hold = 0;
    std::uint16_t flags = 0;
};
// The screen's base fields; none when the screen is not the one asked for any more (freed, or another object).
inline std::optional<Base> ReadBase(const ReadFn& read, std::uint64_t screen, std::uint64_t vtable) {
    std::uint64_t vt = 0;
    std::uint8_t b[5]{};
    Base o;
    if (!read || screen == 0 || !read(screen, &vt, 8) || vt != vtable || !read(screen + addr::kClose, b, sizeof b) ||
        !read(screen + addr::kFlags, &o.flags, 2))
        return std::nullopt;
    o.close = b[0], o.state = b[1], o.state_b = b[2], o.enabled = b[3], o.hold = b[4];
    return o;
}
// The game draws the screen this frame: its base draw's own test (slot 41, 0x8379bc90).
inline bool GameDraws(const Base& b) {
    return b.enabled == 1 && (b.hold & 1) == 0 && (b.flags & addr::kFlagShown) != 0 && (b.flags & addr::kFlagOff) == 0 &&
           b.state != 0 && b.state_b != 2;
}
enum class Phase : std::uint8_t { closed, opening, open, closing, other };
inline Phase PhaseOf(const Base& b) {
    switch (b.state) {
    case 0: return Phase::closed;
    case 1: return Phase::opening;   // [guess]
    case 2: return Phase::open;
    case 3: return Phase::closing;
    default: return Phase::other;
    }
}
inline const char* PhaseName(Phase p) {
    switch (p) {
    case Phase::closed: return "closed";
    case Phase::opening: return "opening";
    case Phase::open: return "open";
    case Phase::closing: return "closing";
    default: return "other";
    }
}

// An animation's frame (the place card's read: [anim + 0x20] controller, frame at +0x18, count at [ctrl] + 0x28).
using CoopLocalPlaceCard::Anim;
inline std::optional<Anim> ReadAnim(const ReadFn& read, std::uint64_t screen, std::uint64_t at) {
    const auto a = CoopLocalPlaceCard::ReadAnim(read, screen, at);
    if (!a || !CoopLocalPlaceCard::Sensible(*a)) return std::nullopt;
    return a;
}
inline bool Playing(const Anim& a) { return a.frames > 0 && a.frame > 0.0f && a.frame < static_cast<float>(a.frames); }
inline bool Lit(const Anim& a) { return a.frame >= 0.5f; }   // (a two-key on/off animation: frame 1 = on)

// ---- The screen's panes and words --------------------------------------------------------------------------------
// A pane by name (the game's FindPane, without its hash: the names are walked in order). 0: none.
inline std::uint64_t PaneByName(const ReadFn& read, std::uint64_t layout, const char* name) {
    std::uint64_t root = 0, map = 0, names = 0, panes = 0;
    std::uint32_t n = 0;
    if (!read || layout == 0 || name == nullptr || !read(layout + addr::kRoot, &root, 8) || root == 0 ||
        !read(root + addr::kMap, &map, 8) || map == 0 || !read(map + addr::kNames, &names, 8) || names == 0 ||
        !read(map + addr::kNameCount, &n, 4) || n == 0 || n > addr::kMostPanes || !read(root + addr::kPanes, &panes, 8) ||
        panes == 0)
        return 0;
    const std::size_t want = std::strlen(name);
    if (want == 0 || want > 47) return 0;
    for (std::uint32_t i = 0; i < n; i++) {
        std::uint64_t p = 0;
        char buf[48]{};
        if (!read(names + 8ull * i, &p, 8) || p == 0 || !read(p, buf, want + 1)) continue;
        if (std::memcmp(buf, name, want) == 0 && buf[want] == '\0') return panes + addr::kPaneSize * i;
    }
    return 0;
}

struct Words {
    std::string text;    // UTF-8
    bool plain = false;  // only letters, digits, marks and spaces (no tag, no button glyph, no control)
    std::string bytes;   // the first bytes in hex, for the probe line
};
// UTF-16LE units to UTF-8; `plain` as above.
inline Words Decode(const std::uint16_t* u, std::size_t n) {
    Words w;
    bool plain = n > 0;
    char hx[8];
    for (std::size_t i = 0; i < n; i++) {
        if (i < 12) std::snprintf(hx, sizeof hx, "%04x ", u[i]), w.bytes += hx;
        std::uint32_t c = u[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n && u[i + 1] >= 0xDC00 && u[i + 1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (u[i + 1] - 0xDC00);
            i++;
        }
        if (c < 0x20 || (c >= 0x7F && c < 0xA0) || (c >= 0xD800 && c <= 0xDFFF) || (c >= 0xE000 && c <= 0xF8FF) || c >= 0xF0000)
            plain = false;
        if (c < 0x20) continue;   // (a tag's control unit: not drawn)
        if (c < 0x80) {
            w.text += static_cast<char>(c);
        } else if (c < 0x800) {
            w.text += static_cast<char>(0xC0 | (c >> 6)), w.text += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            w.text += static_cast<char>(0xE0 | (c >> 12)), w.text += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            w.text += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            w.text += static_cast<char>(0xF0 | (c >> 18)), w.text += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            w.text += static_cast<char>(0x80 | ((c >> 6) & 0x3F)), w.text += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    const bool any = w.text.find_first_not_of(' ') != std::string::npos;
    w.plain = plain && any;
    return w;
}
enum class TextWhy : std::uint8_t { ok, no_pane, not_text, no_object, no_string, too_long };
inline const char* TextWhyName(TextWhy w) {
    switch (w) {
    case TextWhy::ok: return "read";
    case TextWhy::no_pane: return "no such pane";
    case TextWhy::not_text: return "the pane is not a text box";
    case TextWhy::no_object: return "the pane has no text object";
    case TextWhy::no_string: return "no string";
    default: return "the length is not sensible";
    }
}
// A text pane's words (see the top). `why` says what failed.
inline std::optional<Words> TextOf(const ReadFn& read, std::uint64_t pane, TextWhy* why = nullptr) {
    const auto fail = [why](TextWhy w) -> std::optional<Words> {
        if (why) *why = w;
        return std::nullopt;
    };
    std::uint32_t type = 0, len = 0;
    std::uint64_t ext = 0, obj = 0, str = 0;
    if (!read || pane == 0) return fail(TextWhy::no_pane);
    if (!read(pane + addr::kPaneType, &type, 4) || (type & addr::kTypeMask) != addr::kTypeText) return fail(TextWhy::not_text);
    if (!read(pane + addr::kPaneExt, &ext, 8) || ext == 0 || !read(ext + addr::kExtText, &obj, 8) || obj == 0)
        return fail(TextWhy::no_object);
    if (!read(obj + addr::kTextString, &str, 8) || str == 0 || (str & 1) != 0) return fail(TextWhy::no_string);
    if (!read(obj + addr::kTextLength, &len, 4) || len > addr::kMostChars) return fail(TextWhy::too_long);
    std::array<std::uint16_t, addr::kMostChars> u{};
    if (len > 0 && !read(str, u.data(), len * 2ull)) return fail(TextWhy::no_string);
    std::size_t n = 0;
    while (n < len && u[n] != 0) n++;   // (to the first NUL, within the length)
    if (why) *why = TextWhy::ok;
    return Decode(u.data(), n);
}

// ---- What the copy shows ------------------------------------------------------------------------------------------
// The pack's words (mirror.json: the game's LayoutMsg words, "<layout>/<label>" -> word).
struct PackWords {
    std::string saving = "", ready = "", go = "", finished = "", cleared = "", record = "", slash = "/";
};
// The screen's state as the draw side read it this frame (anim frames, live words).
struct Live {
    std::optional<Anim> a, b, c;                    // per screen: AUTOSAVE a = EnableText; READYGO a = Ready, b = Go;
                                                    // FINISH a = Type, b = IsNewRecords
    std::array<std::optional<Words>, 3> words{};    // CHALLENGE title, text; TIMER number (T_NumLoop_00, T_Num_00);
                                                    // MGCOUNT number, total
};
struct Show {
    bool pics = false;                 // the screen's pictures
    std::array<std::string, 2> lines{};
    std::string why;                   // empty: shown; else why it is left out
};
// What the copy of `k` shows. `sticky`: READYGO's last word, kept while neither animation plays (the screen is drawn
// between them, or holds the last frame).
inline Show ShowOf(Key k, const Live& l, const PackWords& w, std::string* sticky = nullptr) {
    Show s;
    const auto plain = [](const std::optional<Words>& x) { return x && x->plain ? x->text : std::string(); };
    switch (k) {
    case Key::autosave:
        s.pics = true;
        if (l.a && Lit(*l.a) && !w.saving.empty()) s.lines[0] = w.saving;
        break;
    case Key::readygo: {
        std::string word;
        if (l.b && Playing(*l.b)) word = w.go;
        else if (l.a && Playing(*l.a)) word = w.ready;
        if (word.empty() && sticky) word = *sticky;
        if (sticky && !word.empty()) *sticky = word;
        if (word.empty()) s.why = "neither its Ready nor its Go animation plays (or the pack has no words)";
        s.lines[0] = word;
        break;
    }
    case Key::finish: {
        if (!l.a) {
            s.why = "its Type animation could not be read";
            break;
        }
        const int type = static_cast<int>(std::lround(l.a->frame));
        s.lines[0] = type == 1 ? w.cleared : type == 2 ? w.finished : std::string();
        if (s.lines[0].empty()) {
            s.why = "its Type is " + std::to_string(type) + " (1 Cleared!, 2 Finished! known) or the pack has no words";
            break;
        }
        s.pics = true;
        if (l.b && Lit(*l.b)) s.lines[1] = w.record;
        break;
    }
    case Key::challenge:
        s.lines[0] = plain(l.words[0]), s.lines[1] = plain(l.words[1]);
        if (s.lines[0].empty() && s.lines[1].empty()) s.why = "its words did not read as plain text";
        else s.pics = true;
        break;
    case Key::timer:
        s.lines[0] = plain(l.words[0]);
        if (s.lines[0].empty()) s.lines[0] = plain(l.words[1]);
        if (s.lines[0].empty()) s.why = "its number did not read as plain text";
        else s.pics = true;
        break;
    case Key::mgcount: {
        const std::string n = plain(l.words[0]), t = plain(l.words[1]);
        if (n.empty()) {
            s.why = "its count did not read as plain text";
            break;
        }
        s.lines[0] = t.empty() ? n : n + " " + w.slash + " " + t;
        s.pics = true;
        break;
    }
    }
    if (!s.why.empty()) s.pics = false, s.lines = {};
    return s;
}

// ---- Where the copies go ------------------------------------------------------------------------------------------
// The half the original is in: the route's decision for the screen (none: the older rules, player 1's half; whole:
// both halves, -1 = no copy). `seats`: how many halves there are.
inline int OriginalSeat(const CoopLocalRoute::Config& c, const CoopLocalRoute::Owners& o, std::uint64_t vtable, int seats) {
    const CoopLocalRoute::Decision d = CoopLocalRoute::Decide(c, o, vtable);
    switch (d.kind) {
    case CoopLocalRoute::Decision::Kind::none: return 0;
    case CoopLocalRoute::Decision::Kind::seat: return d.seat >= 0 && d.seat < seats ? d.seat : 0;
    default: return -1;   // (whole: across both; hidden: not one of these)
    }
}
// The halves (bit per seat) that get a copy.
inline std::uint32_t CopySeats(int original, int seats) {
    if (original < 0 || seats < 2) return 0;
    std::uint32_t m = 0;
    for (int s = 0; s < seats && s < kSeats; s++)
        if (s != original) m |= 1u << s;
    return m;
}

// The calc side's word for the draw side (the calc thread writes, the draw thread reads).
struct Plan {
    bool split = false;
    int seats = 1;
    std::array<int, kCount> original{};   // per screen: its half, -1 none
    std::int64_t ms = 0;
};
class Board {
public:
    static constexpr std::int64_t kFreshMs = 1000;
    void Set(const Plan& p) {
        std::lock_guard lk(mu_);
        plan_ = p, have_ = true;
    }
    std::optional<Plan> Get(std::int64_t now_ms) const {
        std::lock_guard lk(mu_);
        if (!have_ || now_ms < plan_.ms || now_ms - plan_.ms > kFreshMs) return std::nullopt;
        return plan_;
    }

private:
    mutable std::mutex mu_;
    Plan plan_;
    bool have_ = false;
};
inline Board& TheBoard() {
    static Board b;
    return b;
}

// The screens' canvases (the HUD site notes each; any thread reads them). One guest read per new canvas.
class Watch {
public:
    // (`miss_`: the last canvas that was none of them, so a canvas the site sees every frame costs no read; a screen
    // set up again at that address is noted when another canvas came in between, as every set-up does)
    void Note(std::uint64_t canvas, const ReadFn& read) {
        if (canvas <= addr::kCanvasScreen || !read || canvas == miss_.load(std::memory_order_relaxed)) return;
        for (const auto& c : canvas_)
            if (c.load(std::memory_order_relaxed) == canvas) return;
        std::uint64_t vt = 0;
        if (!read(canvas - addr::kCanvasScreen, &vt, 8)) return;
        const int i = IndexOf(vt);
        if (i >= 0) canvas_[static_cast<std::size_t>(i)].store(canvas, std::memory_order_relaxed);
        else miss_.store(canvas, std::memory_order_relaxed);
    }
    std::uint64_t Screen(int i) const {
        if (i < 0 || i >= kCount) return 0;
        const std::uint64_t c = canvas_[static_cast<std::size_t>(i)].load(std::memory_order_relaxed);
        return c != 0 ? c - addr::kCanvasScreen : 0;
    }

private:
    std::array<std::atomic<std::uint64_t>, kCount> canvas_{};
    std::atomic<std::uint64_t> miss_{0};
};
inline Watch& TheWatch() {
    static Watch w;
    return w;
}

// ---- The copy's look ----------------------------------------------------------------------------------------------
// How opaque the copy is: in over kInMs from its first drawn frame, out over kOutMs from the frame the game's state went
// to "closing" (the game plays its own "close" there). [guess] the times; the start and the end are the game's.
class Fade {
public:
    static constexpr std::int64_t kInMs = 120, kOutMs = 200;
    float Step(bool drawn, Phase p, std::int64_t now_ms) {
        if (!drawn) {
            up_ = false, closing_ = false;
            return 0.0f;
        }
        if (!up_) up_ = true, since_ = now_ms;
        if (p == Phase::closing && !closing_) closing_ = true, closing_ms_ = now_ms;
        if (p != Phase::closing) closing_ = false;
        float a = std::clamp(static_cast<float>(now_ms - since_) / kInMs, 0.0f, 1.0f);
        if (closing_) a = std::min(a, std::clamp(1.0f - static_cast<float>(now_ms - closing_ms_) / kOutMs, 0.0f, 1.0f));
        return a;
    }

private:
    bool up_ = false, closing_ = false;
    std::int64_t since_ = 0, closing_ms_ = 0;
};
inline std::uint32_t WithAlpha(std::uint32_t rgba, float a) {
    const float base = static_cast<float>((rgba >> 24) & 0xFFu);
    const auto out = static_cast<std::uint32_t>(std::clamp(base * a + 0.5f, 0.0f, 255.0f));
    return (rgba & 0x00FFFFFFu) | (out << 24);
}

// The copy's box in a view (window pixels): the original's box in its own half, the same side.
inline Box CopyBox(const Box& view, float whole_w, float whole_h, const Spec& s, bool anchors = true) {
    return CoopLocalHudAnchor::AnchoredBox(view, whole_w, whole_h, anchors ? AnchorOf(s) : CoopLocalHudAnchor::kTop);
}
// Grid to window: the layout's grid is 3840 x 2160 from its centre, y up; `scale` grows the copy about its own centre
// (`cx`, `cy` in the grid).
struct Grid {
    Box box;
    float scale = 1.0f, cx = 0.0f, cy = 0.0f;
    float U() const { return box.w / CoopLocalPlaceCard::kGridW; }
    float X(float x) const { return box.x + (cx + (x - cx) * scale + CoopLocalPlaceCard::kGridW * 0.5f) * U(); }
    float Y(float y) const { return box.y + (CoopLocalPlaceCard::kGridH * 0.5f - (cy + (y - cy) * scale)) * U(); }
    Box Of(const Pic& p) const {
        const float w = p.w * scale * U(), h = p.h * scale * U();
        return {X(p.x) - w * 0.5f, Y(p.y) - h * 0.5f, w, h};
    }
    float Px(float em) const { return em * scale * U(); }
};
inline Grid GridFor(const Box& box, const Spec& s, float scale) {
    Grid g;
    g.box = box, g.scale = scale;
    // (the copy's own centre: its first picture, else its first line)
    if (s.pics[0].file != nullptr) g.cx = s.pics[0].x, g.cy = s.pics[0].y;
    else g.cx = s.lines[0].x, g.cy = s.lines[0].y;
    return g;
}
// A line's top-left for the text call: `width` its width at that size, `ascent` / `cap` the font's (fractions of its
// size): the capitals centred on the line's y.
struct TextAt {
    float x = 0, y = 0, px = 0;
};
inline TextAt Place(const Grid& g, const Line& l, float width, float ascent, float cap) {
    TextAt t;
    t.px = g.Px(l.em);
    t.x = l.left ? g.X(l.x) : g.X(l.x) - width * 0.5f;
    t.y = g.Y(l.y) - (ascent - cap * 0.5f) * t.px;
    return t;
}

// ---- The probe -----------------------------------------------------------------------------------------------------
// One line when the game starts or stops drawing a screen (kProbeLines at most per screen), with what decides the copy.
inline constexpr int kProbeLines = 16;
inline std::string ProbeLine(const Spec& s, bool drawn, const Base& b, const Live& l, const Show& show, std::uint32_t seats,
                             int original) {
    const auto anim = [](const char* n, const std::optional<Anim>& a) {
        char buf[64];
        if (!a) std::snprintf(buf, sizeof buf, " %s -", n);
        else std::snprintf(buf, sizeof buf, " %s %.1f of %d", n, static_cast<double>(a->frame), a->frames);
        return std::string(buf);
    };
    const auto word = [](const char* n, const std::optional<Words>& w) {
        if (!w) return std::string(" ") + n + " -";
        return std::string(" ") + n + " '" + w->text + "'" + (w->plain ? "" : " (not plain)") + " [" + w->bytes + "]";
    };
    char head[220];
    std::snprintf(head, sizeof head, "mirror: the game %s its %s (%s; state %u %s, %u, enabled %u, hold %u, flags %#x)",
                  drawn ? "draws" : "stopped drawing", s.layout, s.what, b.state, PhaseName(PhaseOf(b)), b.state_b,
                  b.enabled, b.hold, b.flags);
    std::string line = head;
    switch (s.key) {
    case Key::autosave: line += anim("EnableText", l.a); break;
    case Key::readygo: line += anim("Ready", l.a) + anim("Go", l.b); break;
    case Key::finish: line += anim("Type", l.a) + anim("IsNewRecords", l.b); break;
    case Key::challenge: line += word("T_Title_00", l.words[0]) + word("T_ChallengeText_00", l.words[1]); break;
    case Key::timer: line += word("T_NumLoop_00", l.words[0]) + word("T_Num_00", l.words[1]); break;
    case Key::mgcount: line += word("T_Num_00", l.words[0]) + word("T_Total_00", l.words[1]); break;
    }
    if (drawn) {
        line += original < 0 ? std::string("; the original is across both halves: no copy")
                             : "; the original in player " + std::to_string(original + 1) + "'s half";
        if (original >= 0) {
            if (!show.why.empty()) line += "; no copy: " + show.why;
            else if (seats == 0) line += "; no other half";
            else
                for (int k = 0; k < kSeats; k++)
                    if (seats & (1u << k)) line += "; copy in player " + std::to_string(k + 1) + "'s half";
        }
    }
    return line;
}

}  // namespace CoopLocalMirror
