// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: every control guide of the game (CtrlGuide_00, the strip at the bottom middle: "Throw ZR",
// "Swing ZR / Put Away B", "Shoot Seed ZR"...) for each player in their own half, worked out from their own Link.
// Credit: ChaoticSPARTAN1. Stream rc2hud-10-a (HUD-INVENTORY H18, ledger B037 and the "Shoot Arrow" part of B084), from
// the rc2hud-11 draft, on RC2.1 (rc2hud-10's routing: the guide is one of its "two writers" screens, drawn per player).
//
// What was wrong (proven from the code and the RC2.1 round log):
//  - The game has ONE guide screen and both Players write it, so before rc2ui-hud player 1's half showed whoever wrote
//    last (round sak12: player 2's swim guide in his half, kid-it-SlingShot-2-aim; round saa6: her "Shoot Arrow" with
//    the bow in his half, adult-it-Bow-7-walk-held).
//  - rc2ui-hud (coop_local_guides.h) hides the game's guide for the whole split (LICHII_COOP_LOCAL_GUIDES_HIDE=always,
//    the RC2.1 default) and draws each player's MODELLED guide in their half, but it modelled swimming only: every other
//    state is "unknown" and draws nothing. The RC2.1 round log says so on every sample: "guides (hide always): player 1
//    unknown (LiftStand) ... the game's guide HIDDEN" (rounds/rc2.1r1c/last-run-log.txt), also for WeaponEquipOn,
//    DekuNutThrow, LiftPut... So "Throw ZR" (ChaoticSPARTAN1's photo 2), the Deku Stick's "Swing / Put Away", bombs and aiming
//    were shown in neither half.
//
// What this file adds (the same mechanism, more of the game's table; nothing else is hidden or moved):
//  - Each player's guide from their OWN Link: the AS command of every animation slot (the main one says swim, ride,
//    climb or hang; another slot may say carry while the legs walk), and what is out in each hand slot
//    (PlayerReader::read_equipment: the actor in the slot and its drawn bit).
//  - The guide sets themselves (words, keys) are the game's: coop_local_guides.h EntriesOf; the words come from the
//    HUD pack's guides.json (every CtrlGuide_00 label is already in it: no pack change), the keys from the game's
//    served button font (rc2hud-5's KeysFont), so they show the face of the pad in use as the game's guide does.
//  - A carried bomb is told from a pot by the command that took it out (WeaponEquipOnBomb*), kept while it is carried.
//
// Which states are modelled, and how sure (LICHII_COOP_LOCAL_GUIDE_SETS; OFF unless split with player 2 in play, as
// every guide of rc2ui-hud's; single player and the normal co-op launch never come here):
//    all   (unset, the default) every set below.
//    seen  only the guides seen on screen in this game: swimming (round sak12), the Deku Stick (round sak12, "Swing /
//          Put Away" with her stick out), carrying (ChaoticSPARTAN1's hardware photo 2, "Throw ZR") and the bow held (round saa6,
//          "Shoot Arrow" with the bow in her hand while she walked). Every other state stays unknown: not drawn.
//    0     off: rc2ui-hud's swim-only model, exactly as RC2.1.
//  [inference] for the rest of "all": the slingshot / boomerang / hookshot / hammer set while that item is in hand (as
//  the bow's), the bomb / bombchu set while one is carried, the horse set while riding, the climb set on ladders and
//  vines, "Let Go" while hanging from a ledge, "Move Shield" while guarding. [guess] the bottle sets by content
//  (BottleGuide). The command names are the game's own (AS/Player_Child, Player_Adult), the sets the game's table's.
//  Not modelled (stay unknown, so not drawn, as RC2.1): the fishing rod and lure, Z-target, jumping, Navi, the
//  start-of-game "Move / Change View", the Deku Nut (thrown at once), anything this file does not know.
//  The probe lines (coop_local_hud_game.h: "guides: player N's state ...") say what each player's Link really had when
//  a guide was first chosen, and every unknown state's commands, so the next round decides the guesses.
//
// Standard C++ only, so the tests build it (tests/lichii/local_guide_sets_test.cpp).
#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_guides.h"
#include "coop_local_hud.h"

namespace CoopLocalGuideSets {

using CoopLocalGuides::Guide;
using CoopLocalHud::StartsWith;

enum class Mode : std::uint8_t { off, seen, all };
inline Mode ModeOf(const char* value = std::getenv("LICHII_COOP_LOCAL_GUIDE_SETS")) {
    if (value == nullptr || *value == 0) return Mode::all;
    if (CoopLocalHud::Off(value)) return Mode::off;
    if (std::strcmp(value, "seen") == 0) return Mode::seen;
    return Mode::all;
}
inline const char* NameOf(Mode m) { return m == Mode::off ? "off" : m == Mode::seen ? "seen" : "all"; }

// The game's button glyphs for the keys (LICHII_COOP_LOCAL_GUIDE_GLYPHS=0: never; the A / B / X / Y key pictures then,
// and no key for ZR and the sticks). Read by the draw side.
inline bool GlyphsOn(const char* value = std::getenv("LICHII_COOP_LOCAL_GUIDE_GLYPHS")) { return !CoopLocalHud::Off(value); }

// The guides seen on screen in this game (the "seen" mode keeps only these).
inline bool Seen(Guide g) {
    return g == Guide::swim || g == Guide::deku_stick || g == Guide::bow;
}

// ---- What a Link is doing ---------------------------------------------------------------------------------------

// What is out in a Link's hand slots (PlayerReader::read_equipment): `drawn` bit i = slot i in hand; `names[i]` the
// actor in slot i ("" empty or not read). Slot 0 the sword hand, 1 the Deku Stick, bottles and the hammer, 3 the
// slingshot, bow, hookshot and longshot, 4 the shield (round rc2.1r1 attach lines: Weapon_DekuStick, Weapon_Bottle,
// Weapon_Bottle_RedPotion, Weapon_Hammer in slot 1; Weapon_Range_SlingShot, Weapon_Range_Bow, Weapon_Range_Hookshot,
// Weapon_Range_Longshot in slot 3). The boomerang was never seen in a slot (B095), so every slot is looked at.
struct Hand {
    std::uint8_t drawn = 0;
    std::array<std::string, 7> names{};
};

// A bottle's guide by its content [guess: the four unresolved bottle sets; the empty bottle swings to catch: Use; a
// potion or milk: Drink; Ruto's letter: Read; anything else in it (a fairy, a bug, a fish, blue fire, a Poe): Take Out].
inline Guide BottleGuide(std::string_view name) {
    const auto has = [name](std::string_view p) { return name.find(p) != std::string_view::npos; };
    if (name == "Weapon_Bottle" || name == "Weapon_Bottle_Empty") return Guide::bottle_use;
    if (has("Potion") || has("Milk")) return Guide::bottle_drink;
    if (has("Letter")) return Guide::bottle_read;
    return Guide::bottle_take_out;
}

// The guide of the item in a hand slot, from its actor's name; none for a name that has no guide of its own (a sword,
// a shield: SwordOrShield) or that this file does not know.
inline Guide ItemGuide(std::string_view name) {
    const auto has = [name](std::string_view p) { return name.find(p) != std::string_view::npos; };
    if (has("DekuStick")) return Guide::deku_stick;
    if (has("SlingShot") || has("Slingshot")) return Guide::slingshot;
    if (has("Hookshot") || has("HookShot") || has("Longshot") || has("LongShot")) return Guide::hookshot;
    if (has("Boomerang")) return Guide::boomerang;
    if (has("Hammer")) return Guide::hammer;
    if (has("Arrow") || has("Pouch")) return Guide::none;   // (arrows, quivers: not the bow in hand)
    if (has("Range_Bow") || (name.size() >= 4 && name.substr(name.size() - 4) == "_Bow")) return Guide::bow;
    if (StartsWith(name, "Weapon_Bottle")) return BottleGuide(name);
    return Guide::none;
}
// A sword or shield in hand: no guide of its own (the game shows none with the sword drawn: round rc2.1r1 kid-sw stills).
inline bool SwordOrShield(std::string_view name) {
    return StartsWith(name, "Weapon_Sword") || StartsWith(name, "Weapon_Shield") || StartsWith(name, "Weapon_Sheath");
}

// Carrying something over the head: the game's carry commands (AS/Player_Child: LiftUp, LiftWait, LiftStand,
// LiftReady; round rc2.1r1c: LiftStand while a bomb was held over the head). LiftThrow, LiftPut, LiftDrop and LiftFail
// are the object leaving the hands.
inline bool Carrying(std::string_view c) {
    return c == "LiftUp" || c == "LiftWait" || c == "LiftStand" || c == "LiftReady";
}
// On Epona (as coop_local_hud.h BOf rides; getting on and walking up to her are on foot).
inline bool Riding(std::string_view c) {
    if (StartsWith(c, "HorseAccess") || StartsWith(c, "HorseRideOn") || StartsWith(c, "HorseDead") || StartsWith(c, "Dismoun"))
        return false;
    return StartsWith(c, "Horse") || StartsWith(c, "Courbette") || StartsWith(c, "RideJump");
}
// On a ladder or a climbable wall or vines (ClimbWait, ClimbMove, LadderUp, LadderWait...). ClimbJump / ClimbBackFall
// leave it.
inline bool Climbing(std::string_view c) {
    if (StartsWith(c, "ClimbJump") || StartsWith(c, "ClimbBackFall") || StartsWith(c, "LadderJump") || StartsWith(c, "LadderLand"))
        return false;
    return StartsWith(c, "Climb") || StartsWith(c, "Ladder");
}
// Hanging from a ledge (CliffHold, CliffHoldBack; falling or jumping off it is not hanging).
inline bool Hanging(std::string_view c) {
    return StartsWith(c, "CliffHold") && c.find("Fall") == std::string_view::npos && c.find("Jump") == std::string_view::npos;
}
// Holding the shield up (ShieldGuard, CrouchGuard, CrouchGuardChild).
inline bool Guarding(std::string_view c) { return c == "ShieldGuard" || StartsWith(c, "CrouchGuard"); }
inline bool Swimming(std::string_view c) { return StartsWith(c, "Swim") || StartsWith(c, "EvtSwim") || StartsWith(c, "Float"); }
// The boomerang's own commands (AS: BoomerangSt, BoomerangCharge, BoomerangThrow, BoomerangCatch, BoomerangAimCatch):
// it is in hand then, although no hand slot was ever seen to hold it (B095).
inline bool BoomerangCommand(std::string_view c) { return StartsWith(c, "Boomerang"); }

// What a carried object is: a pot or rock (the carry set), or a bomb / bombchu, told by the command that took it out
// of the item slot (WeaponEquipOnBombSelf, WeaponEquipOnBombChuSelf), kept until the carry ends. A take-out that the
// 10-a-second sample misses gives the carry set ("Throw ZR", the bomb set's first entry).
class CarryKind {
public:
    Guide Step(const std::vector<std::string>& cmds) {
        bool carrying = false, taking = false;
        for (const std::string& c : cmds) {
            if (StartsWith(c, "WeaponEquipOnBombChu")) kind_ = Guide::bombchu, taking = true;
            else if (StartsWith(c, "WeaponEquipOnBomb")) kind_ = Guide::bomb, taking = true;
            if (Carrying(c)) carrying = true;
        }
        if (carrying) return kind_;
        if (!taking) kind_ = Guide::carry;   // (not carrying and no take-out playing: the next carry is a plain one)
        return Guide::none;
    }
    void Reset() { kind_ = Guide::carry; }

private:
    Guide kind_ = Guide::carry;
};

// A player's guide. `cmds`: the AS command of each of their Link's animation slots, the main slot first (empty, or an
// empty first one: not read). `hand`: what is out (nothing: not read). `carried`: CarryKind's answer for these commands
// (none: not carrying). An event: none (the game's HUD is away). A state not modelled: unknown (never drawn).
inline Guide GuideOf(bool event, const std::vector<std::string>& cmds, const std::optional<Hand>& hand, Guide carried,
                     Mode mode = Mode::all) {
    if (event) return Guide::none;
    if (cmds.empty() || cmds[0].empty()) return Guide::unknown;
    const auto keep = [mode](Guide g) { return mode == Mode::seen && !Seen(g) ? Guide::unknown : g; };
    const std::string_view main = cmds[0];
    if (Swimming(main)) return Guide::swim;
    if (carried != Guide::none) return keep(carried);
    if (Riding(main)) return keep(Guide::horse);
    if (Climbing(main)) return keep(Guide::climb);
    if (Hanging(main)) return keep(Guide::let_go);
    for (const std::string& c : cmds)
        if (BoomerangCommand(c)) return keep(Guide::boomerang);
    if (!hand) return Guide::unknown;
    bool other = false;
    for (std::size_t i = 0; i < hand->names.size(); i++) {
        if (i == 4 || (hand->drawn & (1u << i)) == 0) continue;   // (slot 4: the shield, see Guarding)
        const std::string& n = hand->names[i];
        if (const Guide g = ItemGuide(n); g != Guide::none) return keep(g);
        if (n.empty() || !SwordOrShield(n)) other = true;   // (an item with no modelled guide, or one not read)
    }
    if (other) return Guide::unknown;
    for (const std::string& c : cmds)
        if (Guarding(c)) return keep(Guide::move_shield);
    return CoopLocalGuides::PlainMove(main) ? Guide::none : Guide::unknown;
}

// ---- Reading every AS slot's command (read only) -----------------------------------------------------------------
// The walk is the one PlayerReader::read_animation makes for the main slot (coop/host/src/addresses.hpp: actor +0x270
// components, +0x40 AS, +0x18, +0x18 the controller; s32 slot count at +0x18, the slot array at +0x20, 0x48 bytes an
// entry whose first 8 bytes point to the slot; the slot's command char* at +0x10). Every slot, up to kMaxSlots; a slot
// that cannot be read, or plays nothing, gives "". Nothing at all (empty) when the controller cannot be read.
inline constexpr std::uint64_t kActorComponents = 0x270, kComponentsAs = 0x40, kAsInner = 0x18, kAsController = 0x18;
inline constexpr std::uint64_t kSlotCount = 0x18, kSlotArray = 0x20, kSlotStride = 0x48, kSlotCommand = 0x10;
inline constexpr int kMaxSlots = 8;
inline constexpr std::size_t kMaxName = 48;
inline std::vector<std::string> Commands(const CoopLocalHud::ReadFn& read, std::uint64_t actor) {
    std::vector<std::string> out;
    if (!read || actor == 0) return out;
    const auto ptr = [&read](std::uint64_t at) -> std::uint64_t {
        std::uint64_t v = 0;
        return read(at, &v, 8) ? v : 0;
    };
    std::uint64_t at = ptr(actor + kActorComponents);
    for (const std::uint64_t off : {kComponentsAs, kAsInner, kAsController}) at = at ? ptr(at + off) : 0;
    if (at == 0) return out;
    std::int32_t count = 0;
    if (!read(at + kSlotCount, &count, 4) || count <= 0) return out;
    const std::uint64_t array = ptr(at + kSlotArray);
    if (array == 0) return out;
    const int n = count < kMaxSlots ? count : kMaxSlots;
    for (int i = 0; i < n; i++) {
        std::string name;
        const std::uint64_t slot = ptr(array + static_cast<std::uint64_t>(i) * kSlotStride);
        std::uint64_t s = slot ? ptr(slot + kSlotCommand) : 0;
        // (16-byte reads that never cross a 16-byte boundary, as read_animation reads)
        bool ok = false;
        while (s != 0 && name.size() <= kMaxName) {
            char chunk[16] = {};
            const std::size_t size = 16 - static_cast<std::size_t>(s & 15);
            if (!read(s, chunk, size)) break;
            std::size_t k = 0;
            for (; k < size && chunk[k] != 0; k++) name.push_back(chunk[k]);
            if (k < size) {
                ok = true;
                break;
            }
            s += size;
        }
        bool printable = ok && name.size() <= kMaxName;
        for (const char c : name)
            if (c < 0x20 || c > 0x7e) printable = false;
        out.push_back(printable ? name : std::string());
    }
    return out;
}

// For the log: "Wait, LiftWait" (the slots that play something), and the hand: "slot 1 Weapon_DekuStick".
inline std::string Said(const std::vector<std::string>& cmds, const std::optional<Hand>& hand) {
    std::string s;
    for (const std::string& c : cmds)
        if (!c.empty()) s += (s.empty() ? "" : ", ") + c;
    if (s.empty()) s = "no command";
    if (!hand) return s + "; hand not read";
    for (std::size_t i = 0; i < hand->names.size(); i++)
        if ((hand->drawn & (1u << i)) != 0)
            s += "; slot " + std::to_string(i) + " " + (hand->names[i].empty() ? std::string("?") : hand->names[i]);
    return s;
}

// ---- The probe (decides the guesses in the next round) -------------------------------------------------------------
// One line the first time each player gets each guide (what their Link had then), and one line for each new unknown
// state (its main command and what is in hand), kMostUnknown per player at most. The plan's own log line (rc2ui-hud)
// stops after 60 lines; these do not repeat, so a whole round's states are seen.
class Probe {
public:
    static constexpr int kMostUnknown = 40;
    // The line to log for this sample of `player` (1 or 2), or none.
    std::optional<std::string> Step(int player, Guide g, Mode mode, const std::string& said, std::string_view main) {
        if (player < 1 || player > 2) return std::nullopt;
        PerPlayer& p = of_[static_cast<std::size_t>(player - 1)];
        if (g == Guide::unknown) {
            const std::string key(main);
            if (p.unknown_said >= kMostUnknown || !p.unknown.insert(key).second) return std::nullopt;
            p.unknown_said++;
            return "local co-op: guides: player " + std::to_string(player) + "'s state not modelled (sets " + NameOf(mode) +
                   "), no guide drawn: " + said;
        }
        const unsigned bit = 1u << static_cast<unsigned>(g);
        if ((p.guides & bit) != 0) return std::nullopt;
        p.guides |= bit;
        return "local co-op: guides: player " + std::to_string(player) + "'s state gives the " + CoopLocalGuides::NameOf(g) +
               " guide (sets " + NameOf(mode) + ", first time): " + said;
    }

private:
    struct PerPlayer {
        std::uint32_t guides = 0;
        std::set<std::string> unknown;
        int unknown_said = 0;
    };
    std::array<PerPlayer, 2> of_{};
};

}  // namespace CoopLocalGuideSets
