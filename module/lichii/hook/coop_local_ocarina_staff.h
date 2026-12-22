// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the staff, notes and prompt of a local Saria's own Ocarina, placed in her half (ledger B047; the
// session is coop_local_ocarina_self.h). Credit: ChaoticSPARTAN1.
//
// Every number is the game's own layout Ocarina_00 and its note part PaOcarinaSingleNote_00 (romfs
// UI/Layout2Archive/Common...blarc; dumped in Coop/work-split/rc2-auto-21/scratch/re/layout-*.txt), in the layout's
// units: a 3840 x 2160 screen, the origin in its middle, y up.
//   P_OcarinaBG_00   the parchment (OcarinaBgLarge_01): 1880 x 800 at (0, -402)
//   Pa_Note_00..08   the notes: 130 apart, on the line y = -366; each button's picture (OcarinaButton<X>_00, 140 x 140
//                    at 0.7) sits at its note's height: L -150, R -90, A -30, Y 0, X +60
//   W_Bg_00          the prompt strip: 1880 x 152 at (0, -988); its text (T_Guide_00) is 72 high; its picture is
//                    CtrlGuideBG_00 (white, fading out at both ends; the layout tints it dark)
// Ours, not the game's: the eight notes are centred on the parchment (the game scrolls its row, N_MelodyScroll_00),
// and the prompt is one line: "Play a note" with the five note buttons, "Play a song" with her d-pad button (the
// hand-over to the game's own Ocarina, coop_local_ocarina_self.h point 7; left out with SONG=0) and "Cancel" with B.
// The d-pad key is the HUD's own cross (DoCommandCrossBase_A_00 and _B_00 laid over each other) with the one arm lit,
// put together by tools/puppet_pack/hud_ocarina.py. A line too wide for the strip is made smaller as a whole.
// The note buttons are the pictures of the game's own files, the Switch's L R Y X A B (OcarinaButton<X>_00: the only
// family the files have). The game's own strip on a PC pad writes LB RB with its font; the staff's notes are these
// same pictures there too.
// The screen itself goes where rc2-auto-9 puts the game's own Ocarina screen for her: the whole 16:9 screen scaled to
// her view's width, at her view's bottom.
//
// Standard C++ only, so the tests build it.
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_ocarina_self.h"

namespace CoopLocalOcarinaStaff {

struct Box {
    float x = 0, y = 0, w = 0, h = 0;
    bool operator==(const Box&) const = default;
};

inline constexpr float kUnitsW = 3840.0f, kUnitsH = 2160.0f;
inline constexpr float kStaffY = -402.0f, kStaffW = 1880.0f, kStaffH = 800.0f;
inline constexpr float kNoteLineY = -366.0f, kNoteStep = 130.0f, kNoteSize = 98.0f, kShadowSize = 100.0f;
inline constexpr float kBarY = -988.0f, kBarW = 1880.0f, kBarH = 152.0f;
inline constexpr float kTextUnits = 56.0f, kKeyUnits = 84.0f, kGapUnits = 14.0f, kGroupGapUnits = 90.0f;
inline constexpr float kPadKeyUnits = 104.0f;         // the d-pad key (a cross reads smaller than a round button)
inline constexpr float kBarFill = 0.92f;              // the line takes this much of the strip's width at most
inline constexpr std::uint32_t kBarTint = 0xB4000000u;   // the strip's picture drawn dark [the game's own tint is a guess]

enum class Art : std::uint8_t { Staff, KeyL, KeyR, KeyA, KeyY, KeyX, KeyB, Shadow, Bar, KeyPad, Count };
// The HUD pack's file for each (tools/puppet_pack/hud_ocarina.py), under coop_hud/. `open`: the d-pad button that
// takes her Ocarina out (CoopLocalOcarinaSelf::kLeft ...): the d-pad key's file has that arm lit.
inline const char* ArtFile(Art a, std::uint64_t open = CoopLocalOcarinaSelf::kLeft) {
    namespace self = CoopLocalOcarinaSelf;
    switch (a) {
    case Art::Bar: return "ocarina/bar.png";
    case Art::KeyPad:
        return open == self::kUp ? "ocarina/key-dpad-up.png" : open == self::kRight ? "ocarina/key-dpad-right.png"
             : open == self::kDown ? "ocarina/key-dpad-down.png" : "ocarina/key-dpad-left.png";
    case Art::Staff: return "ocarina/staff.png";
    case Art::KeyL: return "ocarina/key-l.png";
    case Art::KeyR: return "ocarina/key-r.png";
    case Art::KeyA: return "ocarina/key-a.png";
    case Art::KeyY: return "ocarina/key-y.png";
    case Art::KeyX: return "ocarina/key-x.png";
    case Art::KeyB: return "ocarina/key-b.png";
    case Art::Shadow: return "ocarina/shadow.png";
    default: return "";
    }
}
// A plain letter for a key whose picture is missing.
inline const char* ArtLetter(Art a) {
    switch (a) {
    case Art::KeyL: return "L";
    case Art::KeyR: return "R";
    case Art::KeyA: return "A";
    case Art::KeyY: return "Y";
    case Art::KeyX: return "X";
    case Art::KeyB: return "B";
    case Art::KeyPad: return "+";
    default: return "";
    }
}
// The GuideKey name in the game's served button font (CoopLocalGuides::KeyGlyph) for each key piece ("" for non-keys).
inline const char* ArtGlyphName(Art a, std::uint64_t open = CoopLocalOcarinaSelf::kLeft) {
    namespace self = CoopLocalOcarinaSelf;
    switch (a) {
    case Art::KeyL: return "L";
    case Art::KeyR: return "R";
    case Art::KeyA: return "A";
    case Art::KeyY: return "Y";
    case Art::KeyX: return "X";
    case Art::KeyB: return "B";
    case Art::KeyPad:
        return open == self::kUp ? "Up" : open == self::kRight ? "Right" : open == self::kDown ? "Down" : "Left";
    default: return "";
    }
}
inline Art KeyArt(std::uint64_t button) {
    namespace self = CoopLocalOcarinaSelf;
    return button == self::kL ? Art::KeyL : button == self::kR ? Art::KeyR : button == self::kA ? Art::KeyA
         : button == self::kY ? Art::KeyY : button == self::kX ? Art::KeyX : Art::KeyB;
}

struct Piece {
    Art art = Art::Staff;
    Box at;
    std::uint32_t tint = 0xFFFFFFFFu;   // Dear ImGui's colour order (alpha in the high byte)
};
struct Text {
    float x = 0, y = 0, px = 0;
    std::string s;
};
struct Layout {
    Box screen;                   // the Ocarina screen's 16:9 box in her view
    std::vector<Piece> pieces;    // in draw order
    std::optional<Box> bar;       // the prompt's dark strip
    std::vector<Text> texts;
};

// The game's whole screen in a view: one scale both ways, as wide as fits, centred across, at the view's bottom.
inline Box ScreenBox(const Box& view, float whole_w, float whole_h) {
    if (!(view.w > 0) || !(view.h > 0) || !(whole_w > 0) || !(whole_h > 0)) return {};
    const float s = std::min(view.w / whole_w, view.h / whole_h);
    const float w = whole_w * s, h = whole_h * s;
    return {view.x + (view.w - w) * 0.5f, view.y + view.h - h, w, h};
}
// A box of the layout (its middle and size in layout units) in pixels of `screen`.
inline Box Put(const Box& screen, float cx, float cy, float w, float h) {
    const float sx = screen.w / kUnitsW, sy = screen.h / kUnitsH;
    return {screen.x + (cx - w * 0.5f + kUnitsW * 0.5f) * sx, screen.y + (kUnitsH * 0.5f - cy - h * 0.5f) * sy, w * sx, h * sy};
}
// Where note `index` (0 to 7) sits across, in layout units.
inline float NoteX(int index) {
    return (static_cast<float>(index) - (CoopLocalOcarinaSelf::kStaffNotes - 1) * 0.5f) * kNoteStep;
}

using Measure = std::function<float(float px, const std::string& text)>;

// The staff of one open session in her view (`view` in pixels of a whole_w x whole_h window). Nothing while it is
// not open or the view is unusable. `measure`: a text's width in pixels (none: half its height for each letter).
inline Layout Place(const Box& view, float whole_w, float whole_h, const CoopLocalOcarinaSelf::Staff& staff,
                    const Measure& measure = {}) {
    Layout l;
    if (!staff.open) return l;
    l.screen = ScreenBox(view, whole_w, whole_h);
    if (!(l.screen.w > 0) || !(l.screen.h > 0)) return l;
    l.pieces.push_back({Art::Staff, Put(l.screen, 0.0f, kStaffY, kStaffW, kStaffH), 0xFFFFFFFFu});
    const int count = std::clamp(staff.count, 0, CoopLocalOcarinaSelf::kStaffNotes);
    for (int i = 0; i < count; i++) {
        const CoopLocalOcarinaSelf::StaffNote& n = staff.notes[static_cast<std::size_t>(i)];
        const float x = NoteX(i), y = kNoteLineY + static_cast<float>(CoopLocalOcarinaSelf::StaffHeight(n.note));
        l.pieces.push_back({Art::Shadow, Put(l.screen, x + 6.0f, y - 8.0f, kShadowSize, kShadowSize), 0x70000000u});
        l.pieces.push_back({KeyArt(n.button), Put(l.screen, x, y, kNoteSize, kNoteSize), 0xFFFFFFFFu});
    }
    if (!staff.ready) return l;
    // The prompt: "Play a note" L R Y X A, "Play a song" and her d-pad button (the hand-over, when it is on), then
    // "Cancel" B, one line centred in the strip.
    const Box bar = Put(l.screen, 0.0f, kBarY, kBarW, kBarH);
    l.bar = bar;
    const float unit = l.screen.h / kUnitsH;
    const std::string play = "Play a note", song = "Play a song", cancel = "Cancel";
    static constexpr Art kKeys[5] = {Art::KeyL, Art::KeyR, Art::KeyY, Art::KeyX, Art::KeyA};
    float scale = 1.0f, px = 0, key = 0, pad = 0, gap = 0, group = 0, total = 0;
    const auto width = [&](const std::string& s) {
        return measure ? measure(px, s) : px * 0.5f * static_cast<float>(s.size());
    };
    for (int pass = 0; pass < 2; pass++) {   // (the second pass: the whole line smaller, when it is wider than the strip)
        px = kTextUnits * unit * scale, key = kKeyUnits * unit * scale, pad = kPadKeyUnits * unit * scale;
        gap = kGapUnits * unit * scale, group = kGroupGapUnits * unit * scale;
        total = width(play) + 5.0f * (gap + key) + group + width(cancel) + gap + key;
        if (staff.song) total += width(song) + gap + pad + group;
        if (!(total > bar.w * kBarFill) || !(total > 0)) break;
        scale = bar.w * kBarFill / total;
    }
    float x = bar.x + (bar.w - total) * 0.5f;
    const float mid = bar.y + bar.h * 0.5f;
    l.texts.push_back({x, mid - px * 0.5f, px, play});
    x += width(play);
    for (const Art a : kKeys) {
        x += gap;
        l.pieces.push_back({a, {x, mid - key * 0.5f, key, key}, 0xFFFFFFFFu});
        x += key;
    }
    x += group;
    if (staff.song) {
        l.texts.push_back({x, mid - px * 0.5f, px, song});
        x += width(song) + gap;
        l.pieces.push_back({Art::KeyPad, {x, mid - pad * 0.5f, pad, pad}, 0xFFFFFFFFu});
        x += pad + group;
    }
    l.texts.push_back({x, mid - px * 0.5f, px, cancel});
    x += width(cancel) + gap;
    l.pieces.push_back({Art::KeyB, {x, mid - key * 0.5f, key, key}, 0xFFFFFFFFu});
    return l;
}

}  // namespace CoopLocalOcarinaStaff
