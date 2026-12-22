// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's item slot as the game's own (stream rc2hud-5, HUD-INVENTORY H08, ledger B024/B033/B069/B087,
// 2026-11-21). Credit: ChaoticSPARTAN1.
//
// What the game draws (single player, ChaoticSPARTAN1's photos Coop/work-split/rc2ui-hud2/REFERENCE-HARDWARE-HUD.png and -2.jpg, and
// player 1's half of every RC2 round, ev: Coop-v3/evidence/sak12/kid-it-Bomb-1-out-a, kid-it-DekuStick-2-walk): at the
// top right, once an item is assigned, PlayerStatus_00 > Pa_SelectItem_00 (the PaItemBtn_00 part, "Type" HUD):
//  - a dark square frame with a thin ornament and a soft shadow (P_HUDBg_00 / P_HUDDeco_01 / P_HUDBgSh_00 =
//    SelectItemBase_00 / SelectItemBase_01 / SelectItemBaseGlow_00);
//  - the item's icon (Pa_ReplaceIcon_00 > P_ReplaceIcon_00, 512 units), as large as its picture: a 341 px icon (bomb)
//    fills the frame, the 683 px Deku Stick reaches out of it (both seen in player 1's half and on the hardware);
//  - the ammo count at the frame's bottom right (N_Num_00 > T_ItemNum_00, shown by the "StockNum" state): cream, green
//    when the bag is full ("NumMax"), grey at 0 ("NumMin"; the quick swap's "0" in saa9 adult-qs-p1-own-1-open);
//  - the use button's label under the frame (T_Assign_00: ZR on the Switch, RT as this PC's game shows it);
//  - above the frame the quick swap button's label (N_Shortcut_00 > T_ShortCut_00: R / RB) between four page dots
//    (P_PageIcon_00..03: the outer two fainter).
// Player 2's half had none of that: the module drew a small round base with a bare icon, no count, no labels, no dots,
// and lower than player 1's (round M9's LICHII_COOP_LOCAL_P2HUD_BUTTONS_LOW). This draws her slot with the game's own
// pictures, places and colours, each for HER: her item (SeatItem with LICHII_COOP_LOCAL_ITEM_PER_SEAT=1, else the
// game's one value), the count of HER item's ammo (one game: the pouch both players use), dimmed while her own Link
// cannot use it (her B rules, coop_local_hud.h BOf) and gone in her event. Player 1's half stays the game's own.
//
// Places: the game's layouts (romfs UI/Layout2Archive/Common, PlayerStatus_00.buil + PaItemBtn_00.buil, read
// 2026-11-21 with title_menu.read_layout: pane record +0x10/+0x14 scale, +0x1c/+0x20 translate, +0x2c/+0x30 size) in
// the game's 3840 x 2160 HUD, y down from its top left; each checked against player 1's half of sak12 to the pixel
// (frame middle 886.5,64.5 of his 960 x 540 HUD box; dots at 865.5/874/899/907.5; RB at y 23; RT at y 105).
// [measured on stills, not in the layout as read]: the frame's look (the pictures' empty margins), the icon's 640 px
// full size, the count's right edge and letter height, the labels' sizes and the colours.
//
// The labels are the game's own button prompts: the glyphs player 1's half draws, from the button font Longshot serves
// to the game (cache/prompts/External.bfotf.zs in the game folder, Longshot's host/prompts.c: each Switch button's
// code point drawn as the face of the pad in use). U+E045 (R: the quick swap) over the frame, U+E047 (ZR: use) under
// it, so an Xbox pad shows RB / RT in her half exactly as in his. The font reading (a zstd frame of raw blocks, the
// .bfotf XOR, the em and baseline as Dear ImGui sizes a font) is rc2-auto-8's, tested there and here. Only when that
// font cannot be read (no file, not unpacked, Hookshot cannot load it) a cream key cap with the word is drawn instead,
// and the log says why (review 1 B1, 2026-11-21).
//
// Switches (each OFF unless split with player 2 in play, as all of her HUD):
//   LICHII_COOP_LOCAL_P2_SLOT=0         her old round button and bare icon (RC2), nothing of this
//   LICHII_COOP_LOCAL_P2_SLOT_KEYS      labels: default on (the game's glyphs; the fallback cap's words RB / RT),
//                                       "switch" (the fallback cap's words R / ZR, as the hardware), "0" no labels
//                                       (the dots stay). The glyphs follow the served font's face, not this switch.
//   LICHII_COOP_LOCAL_P2_SLOT_GLYPHS=0  never the served glyphs: always the drawn key caps (the review-1 look)
//   LICHII_COOP_LOCAL_P2_SLOT_FONT=path the served button font to read (default cache/prompts/External.bfotf.zs, from
//                                       the game folder the launcher starts the game in)
//   LICHII_COOP_LOCAL_P2_SLOT_LOW=1     the whole slot 240 units lower (under Longshot's FPS counter, as round M9's
//                                       buttons); default: the game's own place, the same height as player 1's
//   LICHII_COOP_LOCAL_P2_SLOT_COUNT=0   no count (the frame, icon and labels stay)
//
// Standard C++ and the protocol's flag_hash only (the glyph draw is a template over the draw table), so the tests
// build it (tests/lichii/local_item_slot_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "coop/protocol/codec.hpp"
#include "coop_local_hud.h"
#include "coop_local_slot_same.h"   // (rc2r1-itemslot, B099: the game's look for a worn piece on the item button)

namespace CoopLocalItemSlot {

using CoopLocalHud::Box;

// ---- Switches ------------------------------------------------------------------------------------------------------
inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_SLOT")) { return !CoopLocalHud::Off(value); }
enum class Keys : std::uint8_t { none, xbox, nx };
inline Keys KeysFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_SLOT_KEYS")) {
    if (value != nullptr && std::strcmp(value, "0") == 0) return Keys::none;
    if (value != nullptr && std::strcmp(value, "switch") == 0) return Keys::nx;
    return Keys::xbox;
}
inline bool LowFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_SLOT_LOW")) {
    return value != nullptr && std::strcmp(value, "1") == 0;
}
inline bool CountFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_SLOT_COUNT")) { return !CoopLocalHud::Off(value); }
inline bool GlyphsFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_SLOT_GLYPHS")) { return !CoopLocalHud::Off(value); }
inline std::filesystem::path ServedFontPath(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_SLOT_FONT")) {
    if (value != nullptr && *value != '\0') return std::filesystem::path(value);
    return std::filesystem::path("cache") / "prompts" / "External.bfotf.zs";
}
// The fallback caps' words: [0] the quick swap button (T_ShortCut_00), [1] the use button (T_Assign_00).
inline std::array<std::string_view, 2> KeyWords(Keys k) {
    switch (k) {
    case Keys::xbox: return {"RB", "RT"};
    case Keys::nx: return {"R", "ZR"};
    default: return {"", ""};
    }
}

// ---- Her item's ammo ----------------------------------------------------------------------------------------------
// The count the game shows under an item, by the item's icon (CoopLocalHud::kItemIcons): its ammo's
// PouchData.<ammo>.StockNum and the ammo's capacity (Int struct 0xf80f8077's member, docs/items.md "Ammo capacity";
// 0: none known, never green). The elemental arrows show the arrows' count, as the original game's C buttons did.
struct AmmoRow {
    std::string_view icon;
    std::string_view ammo;   // the PouchData actor
    std::uint32_t capacity;  // its capacity flag (hash), 0: none
};
inline constexpr std::uint32_t kCapBomb = 0xe753508b, kCapSeed = 0xae8cc742, kCapArrow = 0x418db791,
                               kCapStick = 0x457616b0, kCapNut = 0x735b00f7;
inline constexpr std::array<AmmoRow, 10> kAmmo{{
    {"Item_Bomb", "Item_Bomb", kCapBomb},
    {"Item_DekuStick", "Item_DekuStick", kCapStick},
    {"Item_DekuNut", "Item_DekuNut", kCapNut},
    {"Weapon_Range_SlingShot", "Item_DekuSeed", kCapSeed},
    {"Weapon_Range_Bow", "Item_Arrow_Normal", kCapArrow},
    {"Pouch_Range_BowAndArrow_Fire", "Item_Arrow_Normal", kCapArrow},
    {"Pouch_Range_BowAndArrow_Ice", "Item_Arrow_Normal", kCapArrow},
    {"Pouch_Range_BowAndArrow_Light", "Item_Arrow_Normal", kCapArrow},
    {"Item_Bombchu", "Item_Bombchu", kCapBomb},
    {"Item_MagicBean", "Item_MagicBean", 0},
}};
inline const AmmoRow* AmmoOf(std::string_view icon) {
    for (const AmmoRow& r : kAmmo)
        if (r.icon == icon) return &r;
    return nullptr;
}
inline std::uint32_t StockHash(std::string_view ammo) {
    return coop::protocol::flag_hash("PouchData." + std::string(ammo) + ".StockNum");
}

struct Count {
    int n = -1;     // the count; -1: the item has none (no count drawn)
    int max = 0;    // the bag's capacity; 0: not known
    bool operator==(const Count&) const = default;
};
// Her item's count from the game's flags (`get_int`: a flag's Int by hash). An item without ammo, or a count not read:
// none.
inline Count Sample(std::string_view icon, const std::function<std::optional<std::int32_t>(std::uint32_t)>& get_int) {
    Count c;
    const AmmoRow* row = AmmoOf(icon);
    if (row == nullptr || !get_int) return c;
    const auto n = get_int(StockHash(row->ammo));
    if (!n || *n < 0) return c;
    c.n = std::min<int>(*n, 999);
    if (row->capacity != 0)
        if (const auto m = get_int(row->capacity); m && *m > 0) c.max = *m;
    return c;
}

// How the count shows (PaItemBtn_00's NumMax / NumMin states).
enum class NumLook : std::uint8_t { normal, full, empty };
inline NumLook LookOf(const Count& c) {
    if (c.n <= 0) return NumLook::empty;
    if (c.max > 0 && c.n >= c.max) return NumLook::full;
    return NumLook::normal;
}
// IM_COL32 (red in the low byte).
constexpr std::uint32_t Rgba(std::uint32_t r, std::uint32_t g, std::uint32_t b, std::uint32_t a) {
    return r | (g << 8) | (b << 16) | (a << 24);
}
// The layout's colours are linear (the anim's normal 1.0/0.988/0.776 shows as 255/255/232 in player 1's half, the
// empty 0.176/0.161/0.137 as 112/107/99): these are them made sRGB. Full: 0.412/0.859/0.0.
inline constexpr std::uint32_t kNumNormal = Rgba(255, 253, 228, 255), kNumFull = Rgba(172, 238, 0, 255),
                               kNumEmpty = Rgba(117, 112, 104, 255);
inline std::uint32_t NumColour(NumLook l) {
    return l == NumLook::full ? kNumFull : l == NumLook::empty ? kNumEmpty : kNumNormal;
}

// ---- Where everything goes ----------------------------------------------------------------------------------------
// The game's HUD units (3840 x 2160, y down). The slot's middle and scale: N_ScaleR_00 (1920,1078) + Pa_SelectItem_00
// (-294,-258) x 0.85, from the layout's middle (y up).
inline constexpr float kHudH = 2160.0f;
inline constexpr float kSlotX = 3546.0f, kSlotY = 258.0f, kSlotScale = 0.85f;
inline constexpr float kFramePane = 380.0f;       // P_HUDBg_00 / P_HUDDeco_01 / P_HUDBgSh_00 (the pictures' own margins)
inline constexpr float kIconPane = 512.0f;        // P_ReplaceIcon_00
inline constexpr float kIconFullPx = 640.0f;      // [measured] a picture this wide (or wider) fills the icon pane
inline constexpr float kNumRight = 104.0f;        // [measured] the count's right edge right of the middle (N_Num_00 x 126)
inline constexpr float kNumMidY = 104.0f * kSlotScale;   // its letters' middle under the middle (N_Num_00 y -104)
inline constexpr float kNumCap = 46.0f;           // [measured] its letters' height
inline constexpr float kAssignY = 192.0f * kSlotScale;   // T_Assign_00 under the middle
inline constexpr float kShortY = 92.0f;           // T_ShortCut_00 (N_Shortcut_00 y 988 from the middle)
inline constexpr float kDotY = 104.0f;            // P_PageIcon_00..03 (12 lower)
inline constexpr std::array<float, 4> kDotX{-84.0f, -50.0f, 50.0f, 84.0f};
inline constexpr float kDotPx = 20.0f;
// [measured] the key caps (the game's own button glyphs, as player 1's half shows them): a bumper cap and a trigger cap.
inline constexpr float kCapW = 69.0f, kBumperH = 46.0f, kTriggerH = 61.0f, kCapRound = 12.0f, kCapLetters = 17.5f,
                       kCapPad = 16.0f;
// The game's button glyphs (the served font's code points, Longshot's prompt_assets.py SWITCH: R E045, ZR E047) and
// their em in HUD units, measured on player 1's RB / RT (Xbox face: the glyphs 0.61 and 0.58 em high, drawn 11 and
// 14 px high in a 1920 x 1080 window, rc2-auto-8's 25.3 and 32 grid units). A glyph's middle sits kGlyphMid em over
// its baseline (every face's R and ZR glyphs in the served font: 0.30 to 0.33).
inline constexpr char kGlyphR[] = "\xEE\x81\x85";
inline constexpr char kGlyphZR[] = "\xEE\x81\x87";
inline constexpr float kShortEm = 75.9f, kAssignEm = 96.0f, kGlyphMid = 0.315f;
inline constexpr float kLowShift = 240.0f;        // LICHII_COOP_LOCAL_P2_SLOT_LOW (round M9's 80 grid units lower)
// [measured] colours in player 1's half: the cap (232,231,208) and its letters (43,46,51); the dots the cap's colour,
// the inner two at about 82 % and the outer two at 48 %; the frame near black (21,21,21) with a brown ornament (48,39,31).
inline constexpr std::uint32_t kCapFill = Rgba(232, 231, 208, 255), kCapText = Rgba(43, 46, 51, 255);
inline constexpr std::uint32_t kDotInner = Rgba(232, 231, 208, 209), kDotOuter = Rgba(232, 231, 208, 122);
inline constexpr std::uint32_t kShadowTint = Rgba(0, 0, 0, 255), kBaseTint = Rgba(24, 24, 24, 255),
                               kDecoTint = Rgba(84, 64, 46, 255);
inline constexpr std::uint32_t kFallbackFrame = Rgba(21, 21, 21, 235);   // no slot pictures in the HUD pack
// (PaItemBtn_00's IsInvalid: the count at 40 %; the icon greyed by its own Invalid state) [inference: the original
// game's rule, her B button's: swimming, climbing, carrying...]
inline constexpr float kInvalidAlpha = 0.4f;

enum class Art : std::uint8_t { shadow, base, deco, icon };
struct Pic {
    Art art = Art::base;
    Box at;
    std::uint32_t tint = 0xFFFFFFFFu;
};
struct Cap {
    float x = 0, y = 0;   // its middle
    float h = 0;          // the fallback cap's height (the width follows its word: CapBox)
    float letters = 0;    // the fallback cap's letters' height
    std::string word;     // the fallback cap's word
    float em = 0;         // the game's glyph: its em (window px) and its UTF-8 code point in the served font
    std::string glyph;
};
struct Dot {
    Box at;
    std::uint32_t rgba = 0;
};
struct NumText {
    float right = 0, mid_y = 0, cap = 0;   // the right edge, the letters' middle and height
    std::string s;
    std::uint32_t rgba = 0;
    float alpha = 1.0f;
};
struct Slot {
    std::vector<Pic> pics;   // drawn in order: shadow, base, deco, then the icon (after the use label)
    std::vector<Dot> dots;
    std::optional<Cap> short_cut, assign;
    std::optional<NumText> num;
    Box frame;               // the frame pane (for the log and the fallback)
};

// What her slot shows.
struct State {
    std::string icon;               // her item's icon ("": none assigned: no slot, as the game's)
    Count count;
    CoopLocalHud::BLook b = CoopLocalHud::BLook::shown;   // her B rules: hidden = no slot, dim = invalid
    Keys keys = Keys::xbox;
    bool low = false;
    bool count_on = true;
    // (rc2r1-itemslot, B099) the game's slot for a worn piece (mask, lens, boots) or an unknown value: the frame, labels
    // and dots, no icon and no count (coop_local_slot_same.h; `icon` is then "")
    bool frame_only = false;
};

// A key cap's box from its middle, height and its word's width (text_w, window pixels; `u`: pixels per HUD unit).
inline Box CapBox(const Cap& c, float text_w, float u) {
    const float w = std::max(kCapW * u, text_w + 2.0f * kCapPad * u);
    return {c.x - w * 0.5f, c.y - c.h * 0.5f, w, c.h};
}

// Her slot in `hud` (the game's whole HUD in her view, CoopLocalHud::HudBox). `icon_px`: her icon picture's width (0 when
// not known yet: drawn as a 341 px one). Nothing when no item is assigned or her HUD is away (an event).
inline std::optional<Slot> Place(const Box& hud, const State& s, float icon_px) {
    if ((s.icon.empty() && !s.frame_only) || s.b == CoopLocalHud::BLook::hidden || !(hud.w > 0) || !(hud.h > 0))
        return std::nullopt;
    Slot out;
    const float u = hud.h / kHudH;
    const float dy = s.low ? kLowShift : 0.0f;
    const float cx = hud.x + kSlotX * u, cy = hud.y + (kSlotY + dy) * u;
    const auto square = [&](float x, float y, float side) { return Box{x - side * 0.5f, y - side * 0.5f, side, side}; };
    const bool invalid = s.b == CoopLocalHud::BLook::dim;
    // Above: the page dots, then the quick swap label.
    for (std::size_t i = 0; i < kDotX.size(); i++)
        out.dots.push_back({square(cx + kDotX[i] * u, hud.y + (kDotY + dy) * u, kDotPx * u),
                            i == 0 || i + 1 == kDotX.size() ? kDotOuter : kDotInner});
    const auto words = KeyWords(s.keys);
    if (!words[0].empty())
        out.short_cut = Cap{cx, hud.y + (kShortY + dy) * u, kBumperH * u, kCapLetters * u, std::string(words[0]), kShortEm * u, kGlyphR};
    // The frame.
    const float frame = kFramePane * kSlotScale * u;
    out.frame = square(cx, cy, frame);
    out.pics.push_back({Art::shadow, out.frame, kShadowTint});
    out.pics.push_back({Art::base, out.frame, kBaseTint});
    out.pics.push_back({Art::deco, out.frame, kDecoTint});
    if (!words[1].empty())
        out.assign = Cap{cx, cy + kAssignY * u, kTriggerH * u, kCapLetters * u, std::string(words[1]), kAssignEm * u, kGlyphZR};
    // The icon, as large as its picture (a 341 px one fills the frame, a 683 px one reaches out of it).
    if (s.icon.empty()) return out;   // (rc2r1-itemslot: the frame alone, as the game's for a worn piece)
    const float px = icon_px > 0 ? icon_px : 341.0f;
    const float side = kIconPane * kSlotScale * std::min(1.0f, px / kIconFullPx) * u;
    out.pics.push_back({Art::icon, square(cx, cy, side), invalid ? CoopLocalHud::Dimmed(0xFFFFFFFFu) : 0xFFFFFFFFu});
    if (s.count_on && s.count.n >= 0) {
        NumText t;
        t.right = cx + kNumRight * u;
        t.mid_y = cy + kNumMidY * u;
        t.cap = kNumCap * u;
        t.s = std::to_string(s.count.n);
        t.rgba = NumColour(LookOf(s.count));
        t.alpha = invalid ? kInvalidAlpha : 1.0f;
        out.num = t;
    }
    return out;
}

// ---- Her count, from the calc thread to the draw thread ------------------------------------------------------------
class Board {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    using Clock = std::chrono::steady_clock;
    void Set(const std::string& icon, const Count& c, Clock::time_point now = Clock::now()) {
        std::lock_guard lock(m_);
        icon_ = icon, c_ = c, at_ = now, has_ = true;
    }
    // Her count, when the last sample is fresh and was taken for `icon` (her item changed since: none until the next).
    std::optional<Count> Get(std::string_view icon, Clock::time_point now = Clock::now()) const {
        std::lock_guard lock(m_);
        if (!has_ || icon != icon_ || now - at_ > std::chrono::milliseconds(kStaleMs)) return std::nullopt;
        return c_;
    }

private:
    mutable std::mutex m_;
    std::string icon_;
    Count c_;
    Clock::time_point at_{};
    bool has_ = false;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

// ---- The game's button font, as Longshot serves it (ported from rc2-auto-8's coop_local_item_slot.h) ---------------

// A zstd frame of raw (and RLE) blocks, as Longshot writes the served font (host/prompts.c write_zstd_raw): its bytes,
// none for any other frame (compressed blocks are not decoded here) or more than `most` bytes.
inline std::optional<std::vector<std::uint8_t>> ZstdRaw(const std::vector<std::uint8_t>& b, std::size_t most = 8u << 20) {
    if (b.size() < 6 || b[0] != 0x28 || b[1] != 0xB5 || b[2] != 0x2F || b[3] != 0xFD) return std::nullopt;
    const std::uint8_t fhd = b[4];
    const bool single = (fhd >> 5) & 1, checksum = (fhd >> 2) & 1;
    static constexpr std::array<std::size_t, 4> kDict{0, 1, 2, 4};
    const std::size_t fcs_flag = fhd >> 6;
    const std::size_t fcs = fcs_flag == 0 ? (single ? 1 : 0) : fcs_flag == 1 ? 2 : fcs_flag == 2 ? 4 : 8;
    std::size_t at = 5 + (single ? 0 : 1) + kDict[fhd & 3] + fcs;
    if ((fhd >> 3) & 1) return std::nullopt;   // (a reserved bit)
    std::vector<std::uint8_t> out;
    for (;;) {
        if (at + 3 > b.size()) return std::nullopt;
        const std::uint32_t h = b[at] | (b[at + 1] << 8) | (b[at + 2] << 16);
        at += 3;
        const bool last = h & 1;
        const std::uint32_t type = (h >> 1) & 3, size = h >> 3;
        if (out.size() + size > most) return std::nullopt;
        if (type == 0) {
            if (at + size > b.size()) return std::nullopt;
            out.insert(out.end(), b.begin() + static_cast<std::ptrdiff_t>(at), b.begin() + static_cast<std::ptrdiff_t>(at + size));
            at += size;
        } else if (type == 1) {
            if (at + 1 > b.size()) return std::nullopt;
            out.insert(out.end(), size, b[at]);
            at += 1;
        } else {
            return std::nullopt;
        }
        if (last) break;
    }
    if (checksum && at + 4 > b.size()) return std::nullopt;
    return out;
}

// The plain OpenType font in a .bfotf: an 8-byte header (the magic 0x18029a7f and the font's size, big-endian, each XORed
// with the key), then the font XORed per little-endian word with the key (Longshot's prompts.c; the game's own fonts
// the same, tools/puppet_pack/hud.py FONT_KEY). None when it does not unpack to a font.
inline std::optional<std::vector<std::uint8_t>> Deobfuscate(const std::vector<std::uint8_t>& b) {
    if (b.size() < 12) return std::nullopt;
    const std::uint32_t first = b[0] | (b[1] << 8) | (b[2] << 16) | (static_cast<std::uint32_t>(b[3]) << 24);
    const std::uint32_t key = first ^ 0x18029a7fu;
    const std::array<std::uint8_t, 4> k{static_cast<std::uint8_t>(key), static_cast<std::uint8_t>(key >> 8),
                                        static_cast<std::uint8_t>(key >> 16), static_cast<std::uint8_t>(key >> 24)};
    const std::uint32_t size = static_cast<std::uint32_t>(b[4] ^ k[0]) << 24 | static_cast<std::uint32_t>(b[5] ^ k[1]) << 16 |
                               static_cast<std::uint32_t>(b[6] ^ k[2]) << 8 | static_cast<std::uint32_t>(b[7] ^ k[3]);
    if (size != b.size() - 8) return std::nullopt;
    std::vector<std::uint8_t> out(b.size() - 8);
    for (std::size_t i = 0; i < out.size(); i++) out[i] = b[8 + i] ^ k[i % 4];
    const bool otto = out[0] == 'O' && out[1] == 'T' && out[2] == 'T' && out[3] == 'O';
    const bool ttf = out[0] == 0 && out[1] == 1 && out[2] == 0 && out[3] == 0;
    if (!otto && !ttf) return std::nullopt;
    return out;
}

// The served font made into a plain font file Hookshot's font() can load: none when it cannot be read or unpacked.
inline std::optional<std::vector<std::uint8_t>> PlainFont(const std::vector<std::uint8_t>& served) {
    std::vector<std::uint8_t> b = served;
    if (b.size() >= 4 && b[0] == 0x28 && b[1] == 0xB5) {
        auto raw = ZstdRaw(b);
        if (!raw) return std::nullopt;
        b = std::move(*raw);
    }
    if (b.size() >= 4 && std::memcmp(b.data(), "OTTO", 4) == 0) return b;
    return Deobfuscate(b);
}

// What Dear ImGui does with a font `px` high (Hookshot's renderer: stb_truetype's ScaleForPixelHeight, hhea): the em
// is px * upem / (ascender - descender) and the baseline ascender / (ascender - descender) * px under the top.
struct Scale {
    float em_per_px = 1.0f;   // upem / (ascender - descender)
    float ascent = 0.7f;      // ascender / (ascender - descender)
    bool operator==(const Scale&) const = default;
};
inline std::optional<Scale> ScaleOf(const std::vector<std::uint8_t>& f) {
    const auto u16 = [&f](std::size_t o) { return static_cast<unsigned>(f[o] << 8 | f[o + 1]); };
    const auto s16 = [&](std::size_t o) { return static_cast<int>(static_cast<std::int16_t>(u16(o))); };
    if (f.size() < 12) return std::nullopt;
    const unsigned tables = u16(4);
    std::size_t head = 0, hhea = 0;
    for (unsigned i = 0; i < tables; i++) {
        const std::size_t r = 12 + 16 * static_cast<std::size_t>(i);
        if (r + 16 > f.size()) return std::nullopt;
        const std::size_t off = static_cast<std::size_t>(f[r + 8]) << 24 | f[r + 9] << 16 | f[r + 10] << 8 | f[r + 11];
        if (std::memcmp(&f[r], "head", 4) == 0) head = off;
        if (std::memcmp(&f[r], "hhea", 4) == 0) hhea = off;
    }
    if (head == 0 || hhea == 0 || head + 20 > f.size() || hhea + 8 > f.size()) return std::nullopt;
    const int upem = static_cast<int>(u16(head + 18)), asc = s16(hhea + 4), desc = s16(hhea + 6);
    if (upem <= 0 || asc <= 0 || asc - desc <= 0) return std::nullopt;
    return Scale{static_cast<float>(upem) / static_cast<float>(asc - desc), static_cast<float>(asc) / static_cast<float>(asc - desc)};
}

// The ImGui size and the top for a label's glyph whose middle goes to the label's middle (its em in px).
struct KeyText {
    float px = 0, top = 0;
    bool operator==(const KeyText&) const = default;
};
inline KeyText KeyTextFor(const Cap& c, const Scale& s) {
    const float px = c.em / s.em_per_px;
    return {px, c.y + kGlyphMid * c.em - s.ascent * px};
}

inline std::vector<std::uint8_t> ReadFile(const std::filesystem::path& p, std::size_t most = 8u << 20) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    std::vector<std::uint8_t> b;
    char buf[4096];
    while (in.read(buf, sizeof buf) || in.gcount() > 0) {
        b.insert(b.end(), buf, buf + in.gcount());
        if (b.size() > most) return {};
    }
    return b;
}

// The temporary file's name for a plain font: from its bytes (FNV-1a 64), so the same font is the same file in every
// load and every launch, and the copies do not pile up in the temporary folder.
inline std::string KeysFileName(const std::vector<std::uint8_t>& plain) {
    std::uint64_t h = 1469598103934665603ull;
    for (const std::uint8_t c : plain) h = (h ^ c) * 1099511628211ull;
    static constexpr char kHex[] = "0123456789abcdef";
    std::string name = "lichii-coop-keys-";
    for (int i = 15; i >= 0; i--) name += kHex[(h >> (4 * i)) & 0xF];
    return name + "-" + std::to_string(plain.size()) + ".otf";
}

// The served font, loaded through the draw table's font() (the draw thread only); looked at again every kRecheck
// draws, so a face or control change while the game runs (Longshot serves the font again) is followed. Each new font
// goes through a file of its own in the temporary folder, named by its bytes (the renderer keeps one font per path),
// written only when that file is not already there with the same size. At most kMostLoads loads per launch.
template <class D>
class KeysFont {
public:
    static constexpr int kRecheck = 120, kMostLoads = 16;
    explicit KeysFont(std::filesystem::path served) : served_(std::move(served)) {}
    // (the font's id, its scale) or none (the fallback caps then); `said`: how it went, or why not.
    std::optional<std::pair<int, Scale>> Get(const D& d, std::string* said) {
        auto r = Look(d);
        if (said) *said = status_;
        return r;
    }

private:
    std::optional<std::pair<int, Scale>> Look(const D& d) {
        std::string* said = &status_;
        if (n_++ % kRecheck != 0) return id_ != 0 ? std::optional(std::pair{id_, scale_}) : std::nullopt;
        std::error_code ec;
        const auto size = std::filesystem::file_size(served_, ec);
        if (ec) return Fail(said, "no served button font at " + served_.string());
        const auto when = std::filesystem::last_write_time(served_, ec);
        if (ec) return Fail(said, "no served button font at " + served_.string());
        if (id_ != 0 && size == size_ && when == when_) return std::pair{id_, scale_};
        if (d.font == nullptr) return Fail(said, "this Hookshot has no font loader");
        if (loads_ >= kMostLoads) return id_ != 0 ? std::optional(std::pair{id_, scale_}) : std::nullopt;
        const auto plain = PlainFont(ReadFile(served_));
        const auto scale = plain ? ScaleOf(*plain) : std::nullopt;
        if (!plain || !scale) return Fail(said, "the served button font " + served_.string() + " could not be unpacked");
        const std::filesystem::path dir = std::filesystem::temp_directory_path(ec);
        if (ec) return Fail(said, "no temporary folder for the button font");
        const std::filesystem::path file = dir / KeysFileName(*plain);
        const auto there = std::filesystem::file_size(file, ec);
        const bool wrote = ec || there != plain->size();
        if (wrote) {
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(plain->data()), static_cast<std::streamsize>(plain->size()));
            if (!out) return Fail(said, "the button font could not be written to " + file.string());
        }
        loads_++;
        const std::string path = file.string();
        const int id = d.font(d.user, path.c_str());
        if (id == 0) {
            if (wrote) std::filesystem::remove(file, ec);
            return Fail(said, "Hookshot could not load the button font");
        }
        // (the file stays: a renderer may read it again; one 55 KB file per served font, reused by later launches)
        id_ = id, scale_ = *scale, size_ = size, when_ = when;
        *said = "the game's button font (" + served_.string() + ", load " + std::to_string(loads_) + ")";
        return std::pair{id_, scale_};
    }
    std::optional<std::pair<int, Scale>> Fail(std::string* said, std::string why) {
        *said = std::move(why);
        return id_ != 0 ? std::optional(std::pair{id_, scale_}) : std::nullopt;
    }
    std::filesystem::path served_;
    std::string status_;
    int id_ = 0, loads_ = 0;
    unsigned n_ = 0;
    Scale scale_;
    std::uintmax_t size_ = 0;
    std::filesystem::file_time_type when_{};
};

// Draws a label as the game's glyph with the served font (`font`: its id and scale), centred on the label's middle.
// False when it cannot (no font, no glyph, or a draw table without text): the caller draws the fallback cap then.
template <class D>
bool DrawGlyph(const D& d, const std::optional<std::pair<int, Scale>>& font, const Cap& c, std::uint32_t rgba) {
    if (!font || font->first == 0 || c.glyph.empty() || !(c.em > 0) || d.text == nullptr || d.text_width == nullptr ||
        d.use_font == nullptr)
        return false;
    d.use_font(d.user, font->first);
    const KeyText t = KeyTextFor(c, font->second);
    const float w = d.text_width(d.user, t.px, c.glyph.c_str());
    d.text(d.user, c.x - w * 0.5f, t.top, t.px, rgba, c.glyph.c_str());
    d.use_font(d.user, 0);
    return true;
}

}  // namespace CoopLocalItemSlot
