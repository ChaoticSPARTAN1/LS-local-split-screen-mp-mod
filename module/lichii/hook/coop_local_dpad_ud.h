// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the d-pad's UP slot (the mask, a kid's) and DOWN slot (the Iron or Hover Boots, an adult's) of the d-pad
// shortcut row, in each half for its own player (stream rc2hud-2, HUD-INVENTORY H04/H05, ledger B031, 2026-11-21).
// Credit: ChaoticSPARTAN1. Composes on rc2ui-hud2's row (coop_local_dpad_row.h): same row, same place, same gate.
//
// What the game has (romfs Common layouts, read 2026-11-21):
//  - PlayerStatus_00 > Pa_GuideCross_00 (PaGuideCross_00): N_Up_00 > Pa_Up_00 and N_Down_00 > Pa_Down_00, both the
//    part PaGuideCrossItem_00; states IsHeadVisible / IsBootVisible. The part: N_Scale_00 (P_BaseSh_00, P_Base_00,
//    P_Base_01, P_Using_00, P_Using_01; pictures SelectEquipBase_00 = the shield-shaped badge, SelectEquipBase_01 =
//    its outline, SelectEquipBaseGlow_00 = a glow) and N_Item_01 > Pa_ReplaceIcon_00 (the item's UI/Tex/Icon picture,
//    scale 0.38, at +1, -6); states IsUsing, IsInvalid, IsMp, IsVisible, ItemChange.
//  - Places, layout units (3 per unit of the 1280 x 720 HUD grid; y up): the d-pad mark T_ShortCutUD_00 at x -84,
//    y 48 (the row's line: the Ocarina at y 44); Pa_Up_00 at x -84, y 40 + 134 = 174; Pa_Down_00 at x -84,
//    y 36 - 134 = -98. So the up slot's middle is 42.7 grid units ABOVE the row, the down slot's 48 BELOW it, both
//    straight over / under the d-pad mark. The badge pane is 192 x 208 (64 x 69.3 grid).
//  - ChaoticSPARTAN1's photo 2 (REFERENCE-HARDWARE-HUD-2.jpg, kid, Bunny Hood in the up slot): the dark shield badge with the mask in
//    it right above the d-pad mark, 43 grid units above the row [measured]; badge 48.5 x 53 seen (its picture's shape
//    fills 0.80 of the pane: so the pane is drawn at 0.95, N_Scale_00's animated scale [inferred]); the mask icon 38
//    across (the Bunny Hood fills 0.57 of its square: so a 66-unit square). The badge is plain dark, near black, no
//    outline and no glow. Link is NOT wearing the hood there (crop scratch/review/photo2-link-head.png: his Kokiri cap's
//    tip, no ears; fix round 1, review B1), and the hood is muted (less bright, less yellow, no pink inner ears) where
//    our full-colour icon at the same place is not (scratch/mock-up-slot-vs-photo2.png). So the slot holds the piece
//    ASSIGNED to the d-pad (ChaoticSPARTAN1: "the hotkey-assignable slots"), worn or not, and a piece not worn has a muted look.
//
// WHAT DECIDES THE SLOT (the game's code for IsHeadVisible / IsBootVisible was not read):
//  - A WORN mask (EquipHeadArmor, String64 0x59d9c7b3) fills the up slot (upstream, coop_saria_mask.h: a mask worn
//    through PlayerStatus.EquipHeadArmor, "the HUD shows the mask"); worn boots (EquipBoot 0xd107a85d) the down slot
//    [inferred]. A piece assigned but NOT worn (photo 2's state, the usual one) is kept somewhere else: GameDataList has
//    no named head/boot shortcut flag (no hash of ~600 candidate names hits), but PlayerStatus has two saved, unnamed
//    String64 members right after the Equip* ones (member 0xb4e36229 = full key 0xa1f7ee2b, member 0x70e3594c =
//    0x2342b619), empty in all 411 test-save copies (no save ever had a mask or boots) [guess: the remembered head /
//    boot shortcut; unproven until the probe in BUILD-READY.md, steps P1 and P2]. The default "auto" fills the slot
//    from the worn piece, else from a mask/boot name in those two; "worn" uses the worn flags only.
//  - The not-worn look: the icon multiplied by kNotWornTint, measured from photo 2's hood against our icon at the same
//    place (R 0.82, G 0.86, B 1.03 clamped to 1; brightness 0.86, saturation 0.43 against 0.54) [guess: one photo,
//    camera response unknown; the game's own not-in-use colour is not read]. A worn piece: the full-colour icon on the
//    plain badge (the in-use glow, P_Using_00/01, only with LICHII_COOP_LOCAL_DPAD_UD_GLOW=1: never seen yet).
//  - Age: a mask is a kid's only, boots an adult's only (the game keeps an adult's flags when Link goes back to being
//    a child, docs/puppet.md: a kid with EquipBoot 'Armor_Adult_HoverBoot' wears nothing on the feet). So a kid never
//    gets the down slot and an adult never the up slot.
//  - One game, one PlayerStatus: masks and boots are shared items (ChaoticSPARTAN1's decision 8) and the flags are the game's one
//    value, for both players (Saria's puppet wears EquipHeadArmor's piece: coop_puppet's Director). So both halves show
//    the same slot, each in its own HUD, with player 1's and player 2's shared max life and magic [inferred: shared].
//
// The two halves (fix round 1, review B2):
//  - Player 2's half: drawn with her row (rc2ui-hud2-a, coop_local_hud2_draw.h), after it, only when it shows (her row
//    needs the Ocarina, as the game's; masks and boots come after it in the story).
//  - Player 1's half: the game's own Pa_Up_00 / Pa_Down_00 are children of PaGuideCross_00, which the game hides in his
//    half in split (rc2hud-1, ledger B030). So his slots come ONLY with the module's row of stream rc2hud-1
//    (coop_local_p1_dpad_draw.h), on the same box, behind the same gates, at the same row line: rc2hud-1's draw calls
//    P1RowState() and DrawP1Row() (coop_local_dpad_ud_draw.h; the 3-line glue patch rc2hud-2-p1.after-rc2hud-1.patch).
//    Without rc2hud-1 his half has no slot (as RC2). Order: rc2ui-hud, hud2-a, hud2-b, rc2hud-2, rc2hud-1, the glue.
//
// The magic bar and the row (fix round 1, review B4): photo 1 (no magic, no mask) has the row 96 grid units under the
// hearts, photo 2 (magic AND the up slot) 121: 25 = the magic bar plus the up slot together, not the bar alone. The
// default keeps rc2ui-hud2's reviewed 15 for the bar and adds 10 only while the up slot shows (both photos fit
// exactly; the states neither photo shows keep hud2's row) [guess: which of the two pushes how much is not measured].
//
// Switches (read once):
//   LICHII_COOP_LOCAL_DPAD_UD         unset/"auto": the worn piece, else a remembered one from the two unnamed
//                                     String64s [guess], not worn = muted; "worn": the worn flags only; "0": no slot at
//                                     all, in either half, and no extra push (rc2ui-hud2's row exactly as before).
//   LICHII_COOP_LOCAL_P1_DPAD_UD      unset: player 1's slots with his module row (rc2hud-1), whenever it shows;
//                                     "0": none in his half (her slots stay).
//   LICHII_COOP_LOCAL_DPAD_UD_GLOW=1  a worn piece's badge gets the game's glow and outline (P_Using / SelectEquipBase_01,
//                                     colours a guess); default off: the plain dark badge of photo 2.
//   LICHII_COOP_LOCAL_DPAD_MP_PUSH    unset/"slot": the bar pushes the row 15 (+10 while the up slot shows) [guess];
//                                     "old": 15 always; "25": 25 always (the first round's reading).
//
// Standard C++ only, so the tests build it (tests/lichii/local_dpad_ud_test.cpp).
#pragma once

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_hud.h"

namespace CoopLocalDpadUd {

using CoopLocalHud::Box;

// ---- Switches ------------------------------------------------------------------------------------------------------
enum class Mode : std::uint8_t { off, worn, automatic };
inline Mode ModeFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_DPAD_UD")) {
    if (value != nullptr && std::strcmp(value, "0") == 0) return Mode::off;
    if (value != nullptr && std::strcmp(value, "worn") == 0) return Mode::worn;
    return Mode::automatic;   // (fix round 1, review B1: photo 2 shows an assigned mask that is not worn)
}
inline const char* NameOf(Mode m) { return m == Mode::off ? "0" : m == Mode::worn ? "worn" : "auto"; }
// Player 1's slots with his module row (rc2hud-1): on unless "0".
inline bool P1From(const char* value = std::getenv("LICHII_COOP_LOCAL_P1_DPAD_UD")) {
    return value == nullptr || std::strcmp(value, "0") != 0;
}
inline bool GlowFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_DPAD_UD_GLOW")) {
    return value != nullptr && std::strcmp(value, "1") == 0;
}
// (RC3.0.1, ledger B117) The dark shield badge behind the mask / boots (the game's SelectEquipBase_00 from the HUD pack,
// tinted black at 0.8). The B117 audit found no picture that loses its alpha: the dark block ChaoticSPARTAN1 saw behind the mask
// and the boots ("an opaque background") is this badge, drawn as a solid near-square shape. ChaoticSPARTAN1 asked for the icon
// without it, so it is OFF by default now: the icon alone, see-through around it. "1": the badge again (his photo 2 of
// the real hardware shows a dark badge there; RC3.0's look).
inline bool BadgeFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_DPAD_UD_BADGE")) {
    return value != nullptr && std::strcmp(value, "1") == 0;
}
// The magic bar's push of the row (grid units; coop_local_dpad_row.h RowY adds it only while the bar shows).
enum class Push : std::uint8_t { slot, old, fixed25 };
inline Push PushFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_DPAD_MP_PUSH")) {
    if (value != nullptr && std::strcmp(value, "old") == 0) return Push::old;
    if (value != nullptr && std::strcmp(value, "25") == 0) return Push::fixed25;
    return Push::slot;
}
inline constexpr float kMpPushOld = CoopLocalHud::kMpGap + CoopLocalHud::kMpH;   // 15: rc2ui-hud2's (reviewed)
inline constexpr float kUpSlotPush = 10.0f;   // photo 2 (magic + up slot) 121 - photo 1 96 - 15 [guess: split not measured]
inline float MpRowPush(Push p, bool up_slot) {
    if (p == Push::fixed25) return kMpPushOld + kUpSlotPush;
    if (p == Push::slot && up_slot) return kMpPushOld + kUpSlotPush;
    return kMpPushOld;
}

// ---- What fills a slot --------------------------------------------------------------------------------------------
inline constexpr std::uint32_t kEquipHeadArmor = 0x59d9c7b3;   // PlayerStatus.EquipHeadArmor (docs/items.md)
inline constexpr std::uint32_t kEquipBoot = 0xd107a85d;        // PlayerStatus.EquipBoot
// PlayerStatus's two saved, unnamed String64 members (GameDataList struct 0x060890b0, members 0xb4e36229, 0x70e3594c):
// read and logged; used in "auto" mode (the default) [guess: a remembered head / boot shortcut].
inline constexpr std::uint32_t kUnnamedA = 0xa1f7ee2b, kUnnamedB = 0x2342b619;

// The pieces the slots show, each with its icon in the HUD pack (icons/<name>.png, UI/Tex/Icon/<name>).
inline bool IsMask(std::string_view n) {
    static constexpr std::string_view kMasks[] = {
        "Armor_Child_Mask_Bunny",  "Armor_Child_Mask_Gerudo", "Armor_Child_Mask_Goron",   "Armor_Child_Mask_Keaton",
        "Armor_Child_Mask_Skull",  "Armor_Child_Mask_Spooky", "Armor_Child_Mask_Truth",   "Armor_Child_Mask_Zora",
        "Armor_Child_Mask_Amiibo0", "Armor_Child_Mask_Amiibo1"};
    for (const std::string_view m : kMasks)
        if (n == m) return true;
    return false;
}
inline bool IsBoot(std::string_view n) { return n == "Armor_Adult_HoverBoot" || n == "Armor_Adult_HeavyBoot"; }

enum class Kind : std::uint8_t { up, down };
struct Slot {
    Kind kind = Kind::up;
    std::string piece;   // the actor name (its icon's name)
    bool worn = false;   // the piece is the one worn now (the game's IsUsing [inferred])
    bool operator==(const Slot&) const = default;
};

// What the calc thread reads (one game's flags; nothing: "" ).
struct Reads {
    std::string head, boot;   // EquipHeadArmor, EquipBoot
    std::string a, b;         // the two unnamed String64s
    bool adult = false;
    bool operator==(const Reads&) const = default;
};

// The slot of one kind, or none. Worn first; in "auto" a remembered piece of the right kind from the unnamed pair.
inline std::optional<Slot> SlotOf(Kind k, const Reads& r, Mode m) {
    if (m == Mode::off) return std::nullopt;
    const bool up = k == Kind::up;
    if (up == r.adult) return std::nullopt;   // (a mask for a kid only, boots for an adult only)
    const auto fits = [up](std::string_view n) { return up ? IsMask(n) : IsBoot(n); };
    const std::string& worn = up ? r.head : r.boot;
    if (fits(worn)) return Slot{k, worn, true};
    if (m == Mode::automatic) {
        if (fits(r.a)) return Slot{k, r.a, false};
        if (fits(r.b)) return Slot{k, r.b, false};
    }
    return std::nullopt;
}
struct Slots {
    std::optional<Slot> up, down;
    bool Any() const { return up.has_value() || down.has_value(); }
    bool operator==(const Slots&) const = default;
};
inline Slots SlotsOf(const Reads& r, Mode m) { return {SlotOf(Kind::up, r, m), SlotOf(Kind::down, r, m)}; }

// ---- Where they go (the HUD grid, 1280 x 720; x of the d-pad mark and the row's middle from the row) ---------------
inline constexpr float kUpAbove = (174.0f - 46.0f) / 3.0f;     // 42.7: the up slot's middle above the row's
inline constexpr float kDownBelow = (46.0f + 98.0f) / 3.0f;    // 48: the down slot's middle below it
inline constexpr float kBadgeScale = 0.95f;                    // N_Scale_00 (photo 2)
inline constexpr float kBadgeW = 192.0f / 3.0f * kBadgeScale;  // 60.8
inline constexpr float kBadgeH = 208.0f / 3.0f * kBadgeScale;  // 65.9
inline constexpr float kIconPx = 66.0f;                        // the icon's square (photo 2)
inline constexpr float kIconDx = 1.0f / 3.0f, kIconDy = 6.0f / 3.0f;   // Pa_ReplaceIcon_00 at +1, -6 (y down here: +2)
inline constexpr std::uint32_t kBadgeTint = 0xCC000000u;       // the badge: black at 0.8 (photo 2: 18,23,24 over 98,68,44)
inline constexpr std::uint32_t kGlowTint = 0xC860E6FFu;        // (glow switch) warm yellow [guess]
inline constexpr std::uint32_t kRimTint = 0xFFFFFFFFu;         // (glow switch) the outline, white [guess]
// A piece assigned but not worn: the icon muted as photo 2's hood (R 0.82, G 0.86, B 1.0; IM_COL32 order) [guess]
inline constexpr std::uint32_t kNotWornTint = 0xFFFFDBD1u;

struct Pic {
    std::string file;   // the HUD pack's file
    Box at;
    std::uint32_t tint = 0xFFFFFFFFu;
    bool operator==(const Pic&) const = default;
};
// The pictures of both slots, back to front: per slot the badge (and with `glow` for a worn piece: the glow and the
// outline), then the icon (full colour when worn, kNotWornTint when not). `cross_x` / `row_y`: the d-pad mark's middle and the row's middle in window pixels.
// (RC3.0.1, B117) `badge_on` false (the default now; LICHII_COOP_LOCAL_DPAD_UD_BADGE=1 turns it on): no badge (nor its
// glow), the icon alone. The default argument keeps the old call (badge on) for the tests.
inline std::vector<Pic> Place(const Box& hud, float cross_x, float row_y, const Slots& s, bool glow, bool badge_on = true) {
    std::vector<Pic> out;
    if (!(hud.w > 0) || !(hud.h > 0)) return out;
    const float u = hud.h / CoopLocalHud::kGridH;
    const auto one = [&](const Slot& slot, float cy) {
        const Box badge{cross_x - kBadgeW * 0.5f * u, cy - kBadgeH * 0.5f * u, kBadgeW * u, kBadgeH * u};
        if (badge_on) out.push_back({"dpad-slot-base.png", badge, kBadgeTint});
        if (badge_on && glow && slot.worn) {
            out.push_back({"dpad-slot-glow.png", badge, kGlowTint});
            out.push_back({"dpad-slot-rim.png", badge, kRimTint});
        }
        const float ix = cross_x + kIconDx * u, iy = cy + kIconDy * u;
        out.push_back({"icons/" + slot.piece + ".png", Box{ix - kIconPx * 0.5f * u, iy - kIconPx * 0.5f * u, kIconPx * u, kIconPx * u},
                       slot.worn ? 0xFFFFFFFFu : kNotWornTint});
    };
    if (s.up) one(*s.up, row_y - kUpAbove * u);
    if (s.down) one(*s.down, row_y + kDownBelow * u);
    return out;
}

// The log's words for a change.
inline std::string Describe(const Slots& s, const Reads& r) {
    const auto slot = [](const std::optional<Slot>& o) {
        return o ? "'" + o->piece + "'" + (o->worn ? " (worn)" : " (not worn: an unnamed String64's, muted)") : std::string("none");
    };
    return "up " + slot(s.up) + ", down " + slot(s.down) + " (" + (r.adult ? "adult" : "kid") + "; EquipHeadArmor '" +
           r.head + "', EquipBoot '" + r.boot + "', String64 0xa1f7ee2b '" + r.a + "', 0x2342b619 '" + r.b + "')";
}

// ---- From the calc thread to the draw thread ----------------------------------------------------------------------
class Board {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    using Clock = std::chrono::steady_clock;
    void Set(const Reads& r, Clock::time_point now = Clock::now()) {
        std::lock_guard lock(m_);
        r_ = r, at_ = now, has_ = true;
    }
    std::optional<Reads> Get(Clock::time_point now = Clock::now()) const {
        std::lock_guard lock(m_);
        if (!has_ || now - at_ > std::chrono::milliseconds(kStaleMs)) return std::nullopt;
        return r_;
    }

private:
    mutable std::mutex m_;
    Reads r_;
    Clock::time_point at_{};
    bool has_ = false;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

}  // namespace CoopLocalDpadUd
