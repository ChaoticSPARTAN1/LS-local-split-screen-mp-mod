// SPDX-License-Identifier: GPL-3.0-or-later
// A worn mask drawn on Saria (and on every puppet), and her mask bone in a kid's pause close-up. Credit:
// ChaoticSPARTAN1 (rc2-masks-unequip; the root cause below was found and written up by the upstream multiplayer mod,
// oot-remake-multiplayer 0.11.6, issue #91, docs/puppet.md "Why no mask was drawn, and the fix").
//
// WHY NO MASK WAS EVER DRAWN (root cause, read from the game's lifted code by upstream; matches every log we have):
// - The EquipmentUser keeps one byte per armor link at +0x13c4 (link 0 = the head; the 8 hand slots' bytes are just
//   before it at +0x13bc + slot, the bytes coop_puppet.h kEquipSlotBits already reads). Its low two bits say whether
//   that link's piece is DRAWN: 2 shown, 1 not.
// - The equip call (0xe34c40, what the Director's `wears head` uses) and the GameData path (0x2df6c80) make the mask
//   actor and leave that byte alone. So the piece is made, the call returns 1, the HUD shows the mask, and nothing is
//   drawn: on every puppet since 2026-11-10 and on the player's own Link too when worn through the flag (wear-masks,
//   20261110-155536). Tunics are drawn without the byte, so they always showed.
// - The game sets the byte only where a mask is really put on: the ZR use (0x4b7b20: byte 2 then 0x4b84b0 to wear,
//   byte 1 then 0x4b8240 to take off) and the pause menu's equipment (0xa7aa60), which calls 0x33abfa0(owner):
//   eu = [owner + 0x470]; byte = (byte & ~3) | 2; then 0x4b84b0(eu) (the hair texture moved for the mask: MaskParam's
//   UV on Mt_Hairs).
// - The fix (coop_puppet.cpp, Director): after the equip call wears a head piece (non-zero), the game's own show call
//   0x33abfa0 is made with owner = a cell of the puppet's block that holds its EquipmentUser, minus 0x470 (as the pause
//   menu does it); after a head piece that was shown is taken off, 0x4b8240(eu) puts the hair back. The byte is read
//   back once after the show call: the log says `shows head ... (shown byte 0x..)`, and HeadShown below is the
//   round's first check (2 in the low bits = drawn).
// - Batch 6's two guesses (the model's hide byte, the actor's +0x4ac bit 0x10000) are NOT used: neither is the
//   game's draw gate for an armor link.
// - LICHII_COOP_MASK_SHOW (Switches below): Saria puppets only by default; `all` every puppet; 0 none (as RC1).
// Not known until a run: whether 0x4b84b0 on a puppet (no Player component) makes a null read; Linux reads 0 there
// (the same class of read as the puppet create's 0x4b8240, hookshot/src/coop_hookshot.h AllowLinkPuppets).
//
// HER KID CLOSE-UP (batch 6, unchanged): the pouch figure plays Link's pouch animation on her bones by name and is not
// mapped for a kid (coop_pause_body.h, `kid` off), so the Head_2 stand-in followed her boot's lace there and a drawn
// mask would sit at her left ankle (saria-outfit-masks BUILD-READY 0.9). CoopPose holds the stand-in alone on her head
// in a kid's close-up (HoldsKidCloseUp). LICHII_COOP_SARIA_MASK_KID_CLOSEUP=0: as RC1.
//
// Header only, no game: the module and the tests use it.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <string_view>

namespace CoopSariaMask {

// The game's calls and bytes (main offsets; read from the lifted code by upstream, see above).
inline constexpr std::uint64_t kShowHeadArmor = 0x33abfa0;     // (owner): eu = [owner + kShowHeadArmorEu]
inline constexpr std::uint64_t kShowBootsArmor = 0x33abfd0;    // (owner): eu = [owner + kShowHeadArmorEu]; sets eu+0x13c6
inline constexpr std::uint64_t kShowHeadArmorEu = 0x470;
inline constexpr std::uint64_t kHeadArmorHairBack = 0x4b8240;  // (eu): the hair as without a mask
inline constexpr std::uint64_t kArmorShownBytes = 0x13c4;      // eu + this + armor link: low two bits, 2 shown 1 not
inline constexpr std::uint64_t kBootsShownBytes = kArmorShownBytes + 2;  // armor link 2 = boots (0x13c6)
inline constexpr std::uint8_t kShownMask = 0x3, kShown = 0x2, kNotShown = 0x1;

// What the byte says about the head piece.
enum class Head { shown, not_shown, other };
constexpr Head HeadShown(std::uint8_t byte) {
    const std::uint8_t b = byte & kShownMask;
    return b == kShown ? Head::shown : b == kNotShown ? Head::not_shown : Head::other;
}
// The byte the game's show call leaves (the pause menu's own: low two bits 2, the rest kept).
constexpr std::uint8_t ShownByte(std::uint8_t byte) { return static_cast<std::uint8_t>((byte & ~kShownMask) | kShown); }
// Async finish-create (0x378ab0) writes 1 (hidden) to eu+0x13c6 whenever boots finish loading while P1 wears none.
constexpr bool NeedsBootsShow(std::uint8_t byte) { return HeadShown(byte) != Head::shown; }

// The show call's owner: a cell holding the EquipmentUser, minus the call's offset (the call reads [owner + 0x470]).
constexpr std::uint64_t ShowOwner(std::uint64_t eu_cell) { return eu_cell - kShowHeadArmorEu; }

// LICHII_COOP_MASK_SHOW: unset / 1 / saria = Saria puppets only (local split; normal co-op's Link puppets as before);
// all = every puppet (upstream 0.11.6's behaviour); 0 / off = none (RC1).
enum class Show { off, saria, all };
struct Switches {
    Show show = Show::saria;    // LICHII_COOP_MASK_SHOW (the game's show call after a head piece is worn)
    bool kid_closeup = true;    // LICHII_COOP_SARIA_MASK_KID_CLOSEUP
    static Switches From(const char* show, const char* kid) {
        Switches s;
        const auto off = [](const char* v) {
            return v != nullptr && (std::string_view(v) == "0" || std::string_view(v) == "off");
        };
        if (off(show)) s.show = Show::off;
        else if (show != nullptr && std::string_view(show) == "all") s.show = Show::all;
        s.kid_closeup = !off(kid);
        return s;
    }
    // Whether a puppet of this actor name gets the show call.
    bool ShowsOn(std::string_view actor_name) const {
        return show == Show::all || (show == Show::saria && actor_name.substr(0, 10) == "CoopSaria_");
    }
    static Switches FromEnv() {
        return From(std::getenv("LICHII_COOP_MASK_SHOW"), std::getenv("LICHII_COOP_SARIA_MASK_KID_CLOSEUP"));
    }
    bool operator==(const Switches&) const = default;
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// The Director's head piece, as one small state (calc thread): whether the show call or the hair call is due.
struct HeadState {
    bool show = false;       // the show call is due (a head piece was just worn)
    bool shown = false;      // the show call was made for the head piece worn
    bool hair_back = false;  // the hair call is due (a shown head piece was taken off)
    bool check = false;      // the byte is to be read back once (the line after the show call)
    // The equip call for the head answered `result` (non-zero: worn).
    void Worn(std::uint64_t result, bool on) {
        show = (result & 0xff) != 0 && on;
        hair_back = false;   // (the show call moves the hair for the new piece)
    }
    // The head piece was taken off (the take-off call returned non-zero).
    void TakenOff() {
        show = false;
        hair_back = shown;
        shown = false;
        check = false;
    }
    // The puppet is made again (a new actor): nothing due.
    void Reset() { *this = HeadState{}; }
    // Each Next: the head wanted empty again before the call was made: no show.
    void HeadEmpty() { show = false; }
    bool Due() const { return show || hair_back; }
    void ShowMade() {
        show = false;
        shown = true;
        check = true;
    }
    void HairMade() { hair_back = false; }
    // Async finish-create (0x378ab0) clobbers eu+0x13c4 from 2 back to 1 (Head::not_shown) whenever a head armor
    // (such as Bunny Hood, whose pack + animations take >1 frame to load) finishes spawning while P1 wears no mask.
    bool NeedsReshow(std::uint8_t byte) const {
        return shown && !show && !hair_back && HeadShown(byte) == Head::not_shown;
    }
    void RearmShow() { show = true; }
};

// Her kid close-up: hold her mask stand-in (Head_2) alone on her head. `mapped`: the close-up maps her whole body (an
// adult's look, or LICHII_COOP_LOCAL_P2_PAUSE_SARIA_BODY=all), which holds the stand-in already; `has_mount`: her
// retarget has the stand-in as a mount (the pack's Head_2 under another bone).
constexpr bool HoldsKidCloseUp(const Switches& sw, bool mapped, bool has_mount) {
    return sw.kid_closeup && !mapped && has_mount;
}

}  // namespace CoopSariaMask
