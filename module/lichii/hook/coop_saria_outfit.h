// SPDX-License-Identifier: GPL-3.0-or-later
// Saria's outfit and the pieces of Link's gear she wears or does not (local co-op's Saria, later solo).
// Credit: ChaoticSPARTAN1.
//
// 1. The row "Saria outfit" (Home > Multiplayer > Local co-op, under Player 2; coop-options.ini
//    `local_saria_outfit`): Match tunic (the default: exactly as before the row), Kokiri green, Goron red, Zora blue.
//    These are OUR outfits only: her own clothes recoloured by tools/puppet_pack/saria.py from the player's own game
//    files (the pack's CoopSaria_<Age>[_Goron|_Zora], the close-up's CoopPouchSaria_<Age>[_Goron|_Zora]).
//    One helper, Suffix, says which of them she wears; the figure in play (Planner::DressSaria) and the pause
//    close-up (coop_pause_tunic.h, PauseTunic below) both ask it, so the two can never disagree.
//    Switches (read once):
//      LICHII_COOP_SARIA_OUTFIT=auto|green|goron|zora   counts over the row (the row is shown fixed)
//      LICHII_COOP_SARIA_OUTFIT_ROW=0                    no row, and always auto: as before the row
// 2. Link's gear on her own skeleton (she is her own model, 249 bones, not Link's):
//      masks   every mask but the Bunny Hood is one rigid piece on Link's bone Head_2, which she lacks. The pack
//              gives her a stand-in (one spare leaf bone renamed Head_2, tools: saria_mask_bone.py) and the pose code
//              holds it where Link's is (coop_pose.cpp, mounts), sized with her head. The Bunny Hood's ears are
//              skinned to two more bones of Link's (BunnyEar_L / _R): it is not put on her.
//              LICHII_COOP_SARIA_MASKS   unset, 1, on: as above;  0, off: as before (nothing held, nothing taken
//                                        off);  hide: no mask is put on her;  all: the Bunny Hood too (a test)
//              The bone is held only in a run where local co-op has had a Saria seat (LocalSariaSeen).
//              LICHII_COOP_SARIA_MASK_SCALE=<0.3..3>   the mask's size on her, on top of her head's (default 1)
//      boots   the Iron and Hover Boots are skinned to about 16 bones of Link's she lacks (Ph_Boots_*, Ring_*,
//              Wing_*): they are not put on her, as his tunics are not; her own shoes show, and the boots still
//              work (the sinking and the hover are her player's, the pose shows them).
//              LICHII_COOP_SARIA_BOOTS   unset, strip: as above;  keep: as before (the game's boots on her)
// The ideas of a Saria whose outfit follows the tunic slot and who wears Link's masks were first shown in Playable
// Saria Mod 1.0 by Kurosu169; nothing of that mod is used here: no file, no model, no texture, no code.
//
// Header only, no game and no files: any part of the module, the menu and the tests can use it.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

#include "coop_character.h"

namespace CoopSariaOutfit {

using CoopCharacter::Outfit;

// The row's words for an outfit.
constexpr std::string_view Label(Outfit o) {
    switch (o) {
    case Outfit::green: return "Kokiri green";
    case Outfit::goron: return "Goron red";
    case Outfit::zora: return "Zora blue";
    case Outfit::match: break;
    }
    return "Match tunic";
}
// The row's next value, either way round (step < 0: back).
constexpr Outfit Next(Outfit o, int step) {
    const std::size_t n = CoopCharacter::kOutfits.size();
    const std::size_t at = static_cast<std::size_t>(o) % n;
    return CoopCharacter::kOutfits[(at + (step < 0 ? n - 1 : 1)) % n];
}

inline constexpr std::string_view kGoronTunic = "Armor_Adult_Goron", kZoraTunic = "Armor_Adult_Zora";

// THE helper: which of her outfits she wears, as the ending of her actor's name ("" her green one, "_Goron",
// "_Zora"), for the outfit chosen and the tunic her player wears (the armor actor's name; "" none or not known).
// match follows the tunic, as before the row; the others never look at it.
constexpr std::string_view Suffix(Outfit pick, std::string_view worn_tunic) {
    switch (pick) {
    case Outfit::green: return "";
    case Outfit::goron: return "_Goron";
    case Outfit::zora: return "_Zora";
    case Outfit::match: break;
    }
    if (worn_tunic == kGoronTunic) return "_Goron";
    if (worn_tunic == kZoraTunic) return "_Zora";
    return "";
}
// The same as an index for the pause close-up (coop_pause_tunic.h's Tunic: 0 her green one, 1 Goron, 2 Zora).
// `adult` false: a kid wears no adult tunic, so match is her green one whatever the flag still holds from the
// future (as before); a chosen outfit counts for a kid too.
constexpr std::size_t PauseTunic(Outfit pick, std::string_view worn_tunic, bool adult) {
    const std::string_view s = Suffix(pick, pick == Outfit::match && !adult ? std::string_view() : worn_tunic);
    return s == "_Goron" ? 1 : s == "_Zora" ? 2 : 0;
}

struct Switches {
    std::optional<Outfit> forced;   // LICHII_COOP_SARIA_OUTFIT: counts over the row
    bool row = true;                // LICHII_COOP_SARIA_OUTFIT_ROW (0, off: no row, always match)
    static Switches From(const char* outfit, const char* row) {
        Switches s;
        if (outfit != nullptr) s.forced = CoopCharacter::OutfitFrom(outfit);   // (another word: not forced)
        if (row != nullptr) {
            const std::string_view r(row);
            s.row = !(r == "0" || r == "off");
        }
        return s;
    }
    static Switches FromEnv() {
        return From(std::getenv("LICHII_COOP_SARIA_OUTFIT"), std::getenv("LICHII_COOP_SARIA_OUTFIT_ROW"));
    }
    bool operator==(const Switches&) const = default;
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}
// The outfit that counts: the start's (forced), else match with the row off, else the row's.
constexpr Outfit Effective(const Switches& sw, Outfit row) {
    if (sw.forced) return *sw.forced;
    return sw.row ? row : Outfit::match;
}
// The outfit of the seat's Saria now (seat 1: player 2): asked only for a seat that plays her (also one made Saria
// by the start's switch, which has no pick: the seat's row outfit counts, not the pick's copy of it).
inline Outfit Now(int seat) { return Effective(TheSwitches(), CoopCharacter::RowOutfit(seat)); }

// What the Local co-op page shows (hookshot/src/coop_pause_menu.cpp): the row only while the seat plays Saria and
// the row is not switched off; fixed when the start chose.
struct Row {
    bool shown = false, fixed = false;
    Outfit value = Outfit::match;
    bool operator==(const Row&) const = default;
};
constexpr Row RowFor(const Switches& sw, bool seat_is_saria, Outfit saved) {
    Row r;
    r.shown = seat_is_saria && sw.row;
    r.fixed = sw.forced.has_value();
    r.value = Effective(sw, saved);
    return r;
}

// ---- Link's gear on her ------------------------------------------------------------------------------------------

enum class Masks : std::uint8_t { show, before, hide, all };
struct Gear {
    Masks masks = Masks::show;   // LICHII_COOP_SARIA_MASKS (show = all masks including Bunny Hood)
    bool strip_boots = false;    // LICHII_COOP_SARIA_BOOTS (strip: true; default false = wear Iron/Hover Boots)
    float mask_scale = 1.0f;     // LICHII_COOP_SARIA_MASK_SCALE
    static Gear From(const char* masks, const char* boots, const char* scale) {
        Gear g;
        if (masks != nullptr) {
            const std::string_view m(masks);
            if (m == "0" || m == "off") g.masks = Masks::before;
            else if (m == "hide") g.masks = Masks::hide;
            else if (m == "all") g.masks = Masks::all;
        }
        if (boots != nullptr) g.strip_boots = std::string_view(boots) == "strip";
        if (scale != nullptr) {
            const float v = std::strtof(scale, nullptr);
            if (v > 0.3f && v < 3.0f) g.mask_scale = v;
        }
        return g;
    }
    static Gear FromEnv() {
        return From(std::getenv("LICHII_COOP_SARIA_MASKS"), std::getenv("LICHII_COOP_SARIA_BOOTS"),
                    std::getenv("LICHII_COOP_SARIA_MASK_SCALE"));
    }
    bool operator==(const Gear&) const = default;
};
inline const Gear& TheGear() {
    static const Gear g = Gear::FromEnv();
    return g;
}

inline constexpr std::string_view kMaskPrefix = "Armor_Child_Mask_";
inline constexpr std::string_view kBunnyHood = "Armor_Child_Mask_Bunny";
inline constexpr std::array<std::string_view, 2> kLinkOnlyBoots{"Armor_Adult_HeavyBoot", "Armor_Adult_HoverBoot"};
// Link's bone every mask is bound to; her pack's stand-in has its name (coop_pose.cpp holds it at his).
inline constexpr std::string_view kMaskBone = "Head_2";

constexpr bool IsMask(std::string_view piece) { return piece.substr(0, kMaskPrefix.size()) == kMaskPrefix; }
// The head piece is not put on her (and one the game put on her itself is taken off).
constexpr bool HidesHead(const Gear& g, std::string_view piece) {
    if (!IsMask(piece)) return false;
    switch (g.masks) {
    case Masks::hide: return true;
    case Masks::show:   // Bunny Hood's ears are its own Phive spring bones under Head_2; all masks show on Head_2
    case Masks::before:
    case Masks::all: break;
    }
    return false;
}
// The boots are not put on her.
constexpr bool StripsBoots(const Gear& g, std::string_view piece) {
    if (!g.strip_boots) return false;
    for (const std::string_view b : kLinkOnlyBoots)
        if (piece == b) return true;
    return false;
}
// Local co-op has had a Saria seat in this run (coop_local_saria.cpp's glue sets it, nothing clears it). Only then
// is her mask bone held: a game with no local co-op (single player, normal co-op) is exactly as before, whatever
// pack is installed.
inline std::atomic<bool>& LocalSariaSeen() {
    static std::atomic<bool> seen{false};
    return seen;
}
// The stand-in bone is held at Link's Head_2 (false: left where her model has it, as before).
constexpr bool HoldsMaskBone(const Gear& g, bool local_saria_seen) {
    return local_saria_seen && g.masks != Masks::before;
}
// The mask's size on her: her head's own draw size (1 for a kid; the adult look's head scale) times the switch.
constexpr float MaskScale(const Gear& g, float head_scale) { return g.mask_scale * head_scale; }

}  // namespace CoopSariaOutfit
