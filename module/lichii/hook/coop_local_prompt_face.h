// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: live button prompt face and glyph selection (per seat, following longshot_options.ini and each player's
// connected controller) so HUD prompts never stay stuck on a startup keyboard face or mismatch the game's live controls.
// Matches Longshot's host/prompts.c and nx2/prompt_assets.py codepoint tables (PAD_BASE 0xF700, STICK_GAME 0xF8D0).
// Credit: ChaoticSPARTAN1.
//
// Standard C++ only, so the tests build it.
#pragma once

#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>

#include "coop_local_guides.h"

namespace CoopLocalPromptFace {

// Matches Longshot's HOS_PROMPT_* order (host/prompts.c faces[]).
enum class Face : int {
    Switch = 0,
    Xbox = 1,
    Ps4 = 2,
    Ps5 = 3,
    SteamDeck = 4,
    Keyboard = 5,
};

inline const char* FaceName(Face f) {
    switch (f) {
    case Face::Switch: return "switch";
    case Face::Xbox: return "xbox";
    case Face::Ps4: return "ps4";
    case Face::Ps5: return "ps5";
    case Face::SteamDeck: return "steamdeck";
    case Face::Keyboard: return "keyboard";
    }
    return "switch";
}

// Case-insensitive substring check matching Longshot's host/prompts.c face_of_name().
inline bool ContainsCi(std::string_view hay, std::string_view needle) {
    if (needle.empty() || needle.size() > hay.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool ok = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            const unsigned char a = static_cast<unsigned char>(hay[i + j]);
            const unsigned char b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

// Auto face from an SDL controller name (empty -> Keyboard; matches host/prompts.c auto_face / face_of_name).
inline Face FaceOfName(std::string_view name) {
    if (name.empty()) return Face::Keyboard;
    if (ContainsCi(name, "dualsense") || ContainsCi(name, "ps5")) return Face::Ps5;
    if (ContainsCi(name, "dualshock") || ContainsCi(name, "ps4") || ContainsCi(name, "playstation")) return Face::Ps4;
    if (ContainsCi(name, "steam deck") || ContainsCi(name, "steam controller")) return Face::SteamDeck;
    if (ContainsCi(name, "nintendo") || ContainsCi(name, "switch") || ContainsCi(name, "joy-con")) return Face::Switch;
    return Face::Xbox;
}

// HOS_SW_* order (16 buttons): A B X Y LS RS L R ZL ZR Plus Minus Left Up Right Down.
// HOS_PAD_* values (0..16): 0 south, 1 east, 2 west, 3 north, 4 back, 5 guide, 6 start, 7 lstick, 8 rstick,
// 9 lshoulder, 10 rshoulder, 11 up, 12 down, 13 left, 14 right, 15 ltrigger, 16 rtrigger.
inline constexpr int kSwCount = 16;
inline constexpr int kPadArtCount = 17;
inline constexpr char32_t kPadBase = 0xF700u;
inline constexpr char32_t kFaceCodes = 32u;
inline constexpr char32_t kStaticAt = 24u;
inline constexpr char32_t kStickGame = 0xF8D0u;

// Default Switch-button -> pad-input mapping matching Longshot gpu/vk/menu/bindings.cpp:
//   0 = Nintendo (Def):  A=East(1), B=South(0), X=North(3), Y=West(2)
//   1 = Xbox / PC:       A=South(0), B=East(1), X=West(2), Y=North(3)
//   2 = Swap Face:       A=South(0), B=East(1), X=North(3), Y=West(2)
//   3 = Switch 2 Pro:    same as Nintendo (all buttons own)
inline constexpr std::array<int, kSwCount> kPresetNintendo = {
    1, 0, 3, 2, 7, 8, 9, 10, 15, 16, 6, 4, 13, 11, 14, 12,
};
inline constexpr std::array<int, kSwCount> kPresetXbox = {
    0, 1, 2, 3, 7, 8, 9, 10, 15, 16, 6, 4, 13, 11, 14, 12,
};
inline constexpr std::array<int, kSwCount> kPresetSwapFace = {
    0, 1, 3, 2, 7, 8, 9, 10, 15, 16, 6, 4, 13, 11, 14, 12,
};
inline std::array<int, kSwCount> PresetPads(int preset) {
    if (preset == 1) return kPresetXbox;
    if (preset == 2) return kPresetSwapFace;
    return kPresetNintendo;   // 0 (Nintendo Def), 3 (Switch 2 Pro), or fallback
}

struct Binds {
    int button_prompts = 0;   // 0 Auto, 1..6 Switch..Keyboard
    int layout_preset = 0;    // 0 Nintendo, 1 Xbox / PC, 2 Swap Face, 3 Switch 2 Pro, 4 Custom
    std::array<int, kSwCount> pad = kPresetNintendo;

    static Binds ParseIni(std::string_view text, int seat = 0) {
        Binds b;
        std::array<int, kSwCount> explicit_pad{};
        explicit_pad.fill(-2);   // -2 = absent from ini
        const std::string prefix = (seat >= 1 && seat <= 3) ? ("p" + std::to_string(seat + 1) + "_") : std::string{};
        const std::string k_prompts = prefix + "button_prompts";
        const std::string k_preset = prefix + "layout_preset";
        const std::string k_pad_prefix = prefix + "pad_";
        std::size_t pos = 0;
        while (pos < text.size()) {
            const std::size_t nl = text.find('\n', pos);
            std::string_view line = nl == std::string_view::npos ? text.substr(pos) : text.substr(pos, nl - pos);
            pos = nl == std::string_view::npos ? text.size() : nl + 1;
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            const std::size_t eq = line.find('=');
            if (eq == std::string_view::npos) continue;
            const std::string_view k = line.substr(0, eq);
            const std::string_view v = line.substr(eq + 1);
            int val = 0;
            const auto [ptr, ec] = std::from_chars(v.data(), v.data() + v.size(), val);
            if (ec != std::errc{} || ptr == v.data()) continue;
            if (k == k_prompts) {
                b.button_prompts = val;
            } else if (k == k_preset) {
                b.layout_preset = val;
            } else if (k.size() > k_pad_prefix.size() && k.substr(0, k_pad_prefix.size()) == k_pad_prefix) {
                const std::string_view suffix = k.substr(k_pad_prefix.size());
                static constexpr std::array<std::string_view, kSwCount> kSuffixes = {
                    "a", "b", "x", "y", "ls", "rs", "l", "r",
                    "zl", "zr", "plus", "minus", "left", "up", "right", "down",
                };
                for (int i = 0; i < kSwCount; ++i) {
                    if (suffix == kSuffixes[static_cast<std::size_t>(i)]) {
                        explicit_pad[static_cast<std::size_t>(i)] = val;
                        break;
                    }
                }
            }
        }
        b.pad = PresetPads(b.layout_preset);
        for (int i = 0; i < kSwCount; ++i) {
            const int v = explicit_pad[static_cast<std::size_t>(i)];
            if (v >= 0 && v < kPadArtCount) b.pad[static_cast<std::size_t>(i)] = v;
        }
        return b;
    }

    Face ResolveFace(std::string_view controller_name) const {
        if (button_prompts >= 1 && button_prompts <= 6) return static_cast<Face>(button_prompts - 1);
        return FaceOfName(controller_name);
    }
};

inline std::string Utf8(char32_t c) {
    if (c < 0x800u || c > 0xFFFFu) return {};
    return std::string{static_cast<char>(0xE0u | (c >> 12)), static_cast<char>(0x80u | ((c >> 6) & 0x3Fu)),
                       static_cast<char>(0x80u | (c & 0x3Fu))};
}

// Live glyph UTF-8 in External.bfotf for a GuideKey name ("A", "B", "ZR", "LS_Down", ...), given the resolved Face and Binds.
// For controller faces (Switch..SteamDeck), addresses the face's glyph directly at U+F700 + 32*face + pad (and U+F8D0+i
// for controller sticks), so live controller plug-ins and menu changes take effect immediately even when the cached
// External.bfotf.zs on disk was written at startup with another face (e.g. Keyboard).
inline std::string GlyphFor(std::string_view key, Face face, const Binds& binds) {
    if (face == Face::Keyboard) return CoopLocalGuides::KeyGlyph(key);
    const char32_t base = kPadBase + kFaceCodes * static_cast<char32_t>(static_cast<int>(face));

    struct SwKey {
        std::string_view name;
        int sw;
    };
    static constexpr SwKey kSwKeys[] = {
        {"A", 0},       {"B", 1},          {"B_OptionX", 1}, {"X", 2},      {"X_OptionB", 2},
        {"Y", 3},       {"LS_Push", 4},    {"RS_Push", 5},   {"L", 6},      {"R", 7},
        {"ZL", 8},      {"ZR", 9},         {"Plus", 10},     {"Minus", 11}, {"Left", 12},
        {"Up", 13},     {"Right", 14},     {"Down", 15},
    };
    for (const SwKey& s : kSwKeys) {
        if (s.name != key) continue;
        int pad = binds.pad[static_cast<std::size_t>(s.sw)];
        if (pad < 0 || pad >= kPadArtCount) pad = kPresetNintendo[static_cast<std::size_t>(s.sw)];
        return Utf8(base + static_cast<char32_t>(pad));
    }

    // D-pad axis icons (STATIC_AT + 1 = UpDown 0xE064, STATIC_AT + 2 = LeftRight 0xE065).
    if (key == "UpDown") return Utf8(base + kStaticAt + 1u);
    if (key == "LeftRight") return Utf8(base + kStaticAt + 2u);

    // Controller stick icons at STICK_GAME (0xF8D0 + index in host/prompts.c stick_code[]).
    struct StickKey {
        std::string_view name;
        char32_t idx;
    };
    static constexpr StickKey kStickKeys[] = {
        {"LS_Down", 0},      {"LS_Up", 1},         {"LS_LeftRight", 2}, {"LS_Right", 3},
        {"LS_Left", 4},      {"LS_UpDown", 5},     {"LS", 6},           {"RS_Down", 7},
        {"RS_Up", 8},        {"RS_LeftRight", 9},  {"RS_Right", 10},    {"RS_Left", 11},
        {"RS_UpDown", 12},   {"RS", 13},
    };
    for (const StickKey& st : kStickKeys) {
        if (st.name == key) return Utf8(kStickGame + st.idx);
    }

    return CoopLocalGuides::KeyGlyph(key);
}

// Translates a GuideKey UTF-8 codepoint produced by CoopLocalGuides::KeyGlyph (0xE040..0xE065) into the live face glyph.
inline std::string TranslateGuideGlyph(std::string_view utf8, Face face, const Binds& binds) {
    if (face == Face::Keyboard || utf8.size() != 3) return std::string(utf8);
    const unsigned char b0 = static_cast<unsigned char>(utf8[0]);
    const unsigned char b1 = static_cast<unsigned char>(utf8[1]);
    const unsigned char b2 = static_cast<unsigned char>(utf8[2]);
    if ((b0 & 0xF0u) != 0xE0u || (b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) return std::string(utf8);
    const char32_t cp = ((static_cast<char32_t>(b0 & 0x0Fu) << 12) | (static_cast<char32_t>(b1 & 0x3Fu) << 6) |
                         static_cast<char32_t>(b2 & 0x3Fu));
    struct Map {
        char32_t cp;
        std::string_view name;
    };
    static constexpr Map kMap[] = {
        {0xE040, "A"},       {0xE041, "B"},          {0xE042, "X"},        {0xE043, "Y"},
        {0xE044, "L"},       {0xE045, "R"},          {0xE046, "ZL"},       {0xE047, "ZR"},
        {0xE04B, "Plus"},    {0xE04C, "Minus"},      {0xE050, "LS_Down"},  {0xE051, "RS_Down"},
        {0xE052, "LS_Up"},   {0xE053, "RS_Up"},      {0xE054, "LS_LeftRight"}, {0xE055, "RS_LeftRight"},
        {0xE056, "LS_Push"}, {0xE057, "RS_Push"},    {0xE058, "LS_Right"}, {0xE059, "RS_Right"},
        {0xE05A, "LS_Left"}, {0xE05B, "RS_Left"},    {0xE05C, "LS_UpDown"}, {0xE05D, "RS_UpDown"},
        {0xE05E, "LS"},      {0xE05F, "RS"},         {0xE060, "Up"},       {0xE061, "Down"},
        {0xE062, "Left"},    {0xE063, "Right"},      {0xE064, "UpDown"},   {0xE065, "LeftRight"},
    };
    for (const Map& m : kMap) {
        if (m.cp == cp) return GlyphFor(m.name, face, binds);
    }
    return std::string(utf8);
}

}  // namespace CoopLocalPromptFace
