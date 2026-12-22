// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: each player takes off and puts back THEIR OWN sword and shield from THEIR OWN pause menu, with A on
// the piece they wear. Credit: ChaoticSPARTAN1. The idea of a pause-menu take-off, and the pause menu's call of the
// game's equip function as the place to see the press, were first shown in Playable Saria Mod 1.0 by Kurosu169; no
// file of that mod is used, the code below is ours and every number in it was read from the player's own game.
//
// The game keeps ONE worn sword and ONE worn shield for the whole save (PlayerStatus.EquipWeapon / EquipShield), and
// in split every Player wears them. So "player 2 wears no sword" cannot be that flag: the flag, the pouch and the
// item collection stay shared and are NEVER written here. What is each player's own is a small state kept by the
// module, one per seat: sword off, shield off.
//   - The press. The pause menu's Equipment page calls the game's equip function (main+0xa7acd0: x0 the pouch
//     manager, x1 a cell holding the piece's name) from main+0x33ba7b8 when A is pressed on a sword or a shield.
//     That function is wrapped (hos_coop_unequip.h, id 25) and only READ: the game's call always runs, as today.
//     When the call comes from that place and names the piece the save wears now, it is the menu owner's toggle
//     (the owner: CoopLocalPad MenuOwner, 0 player 1, k an extra player). A press that names another sword or shield
//     is the game's own shared equip, and the owner then wears that kind again.
//   - What it does. On every body the seat is seen as (its Player; its Saria puppet when it plays her; the pause
//     close-up's figure while its own menu is open) the piece in the EquipmentUser's sword slot (0) or shield slot
//     (4) is hidden with the game's per-model hide mask (the byte at model + 0xe4, drawn while 0), with a reason bit
//     of our own (0x20: not local split's Saria bit 0x80, and not one of the bits the game's own setter is known to
//     write, 0x01 0x02 0x04 0x40: coop_local_saria.h hide), only while that piece is the one the save's flag names.
//     Put back: the bit is cleared. A piece the game deleted is never written. A piece that is out of sight for a
//     while (its body not listed for a frame, a close-up figure asleep between menus) stays in the books, so the
//     bit is taken off or kept when it is seen again.
//   - A PROBE, NOT the take-off ChaoticSPARTAN1 asked for: the piece is only not drawn. See the next point.
//   - NOT done here (BUILD-READY.md, open items): the buttons. A player with the sword off can still swing it (it
//     is not drawn). Blocking that needs the game's own button bits for sword and shield, which no run has read yet.
//
// Nothing here runs in single player or in normal co-op: the state only changes while local co-op has an extra
// player in play AND a pause menu has an owner; with no extra player the frame returns before any game read.
// Switches (read once):
//   LICHII_COOP_UNEQUIP        1 / on: the feature. Unset, 0, off: OFF (the default until its round has passed):
//                              no press is taken, nothing is read or written, the wrap returns at once.
//   LICHII_COOP_UNEQUIP_HIDE   0 / off: the state is kept and logged but no piece is hidden (a test of the press).
//   LICHII_COOP_UNEQUIP_BIT    the reason bit, hex: 8, 10 or 20 (default 20). The game's own bits (1, 2, 4, 40) and
//                              local split's (80) are refused. A bit seen set on a piece before we set it is
//                              someone else's: that piece is then left alone and one line says so.
//   LICHII_COOP_DEBUG_UNEQUIP=1  a line per press seen at the pause site, and one a second with the bodies.
//
// The pure parts (switches, the state, the press, the slots, the hide) are here and tested
// (coop_unequip.cpp, tests/lichii/unequip_test.cpp); the glue is in coop_unequip_game.cpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace CoopPuppet {
class Guest;
}
namespace CoopLocalSaria {
struct Driven;
}

namespace CoopUnequip {

// The wrap (hookshot/src/hos_coop_unequip.h has the same number; nx2/coop_unequip_wraps.py the row).
inline constexpr std::uint32_t kWrapEquipByName = 67;

namespace addr {
// main+0xa7acd0, the pouch's equip by name (x0 the pouch manager, x1 a cell with the name's char*, w2 3, w3 0 from
// the pause menu). main+0x33ba7b8 is the Equipment page's call of it (bl, word 0x975b0146); it returns to +0x33ba7bc.
inline constexpr std::uint64_t kEquipByName = 0xa7acd0;
inline constexpr std::uint64_t kPauseCall = 0x33ba7b8;
inline constexpr std::uint64_t kPauseReturn = kPauseCall + 4;
// An actor's EquipmentUser and its hand slots (coop/host addresses.hpp; coop_puppet.h addr has the same numbers).
inline constexpr std::uint64_t kActorParts = 0x270;
inline constexpr std::uint64_t kPartsEquipmentUser = 0x200;
inline constexpr std::uint64_t kEquipSlots = 0x20;
inline constexpr std::uint64_t kEquipSlotStride = 0x18;
inline constexpr std::uint64_t kEquipSlotHolder = 0x08;
inline constexpr std::uint64_t kEquipSlotId = 0x10;
inline constexpr std::uint32_t kEmptyId = 0xFFFFFFFFu;
inline constexpr std::uint64_t kHolderActor = 0x40;
inline constexpr std::uint64_t kActorState = 0x2c;
inline constexpr std::uint32_t kStatePresent = 4;
inline constexpr std::uint32_t kStateAsleep = 6;        // a pause close-up figure between menus, woken at the same
                                                        // address (coop_local_pause_saria.h); 7 to 11 are deleted
inline constexpr std::uint64_t kActorName = 0x260;      // char*
inline constexpr std::uint32_t kSlotSword = 0;
inline constexpr std::uint32_t kSlotShield = 4;
// A model's hide mask and its dirty word (coop_local_saria.h hide).
inline constexpr std::uint64_t kHideMask = 0xe4;        // u8, drawn while 0
inline constexpr std::uint64_t kHideDirty = 0x120;      // u32
inline constexpr std::uint32_t kHideDirtyDrawn = 0x1;
}  // namespace addr

// PlayerStatus.EquipWeapon / EquipShield (String64 flags, the worn piece's actor name; coop/host addresses.hpp).
inline constexpr std::uint32_t kEquipWeaponFlag = 0xa95a3521;
inline constexpr std::uint32_t kEquipShieldFlag = 0xee463235;

inline constexpr int kSeats = 4;                        // player 1 and local co-op's three extra players
inline constexpr std::uint8_t kDefaultBit = 0x20;
inline constexpr std::uint8_t kSariaBit = 0x80;         // (coop_local_saria.h hide::kOurs: never ours)
// The bits the game's own setter writes (coop_local_saria.h hide: "bits 0, 1, 2 and 6 have game writers"): never ours,
// or our clear would show a piece the game is hiding and the game's clear would show one of ours.
inline constexpr std::uint8_t kGameBits = 0x01 | 0x02 | 0x04 | 0x40;
// A piece of ours that is alive but in no body's slot for this many frames in a row is shown again and let go
// (about ten seconds): nothing stays hidden for good behind a body the module stopped listing.
inline constexpr int kLostFrames = 300;
inline constexpr std::int64_t kRepeatMs = 120;          // the same press again within this: one press

enum class Kind : std::uint8_t { sword = 0, shield = 1 };
constexpr std::string_view Name(Kind k) { return k == Kind::sword ? "sword" : "shield"; }

// --- Switches ---------------------------------------------------------------------------------------------------------

struct Switches {
    bool on = false;                  // LICHII_COOP_UNEQUIP
    bool hide = true;                 // LICHII_COOP_UNEQUIP_HIDE
    std::uint8_t bit = kDefaultBit;   // LICHII_COOP_UNEQUIP_BIT
    bool debug = false;               // LICHII_COOP_DEBUG_UNEQUIP
    static Switches From(const char* on, const char* hide, const char* bit, const char* debug);
    static Switches FromEnv();
};
// One bit, not the game's (kGameBits) and not local split's Saria bit: the value for LICHII_COOP_UNEQUIP_BIT's text;
// kDefaultBit for anything else.
std::uint8_t BitFrom(const char* text);

// --- The state and the press ----------------------------------------------------------------------------------------

// What the save wears now (the two flags), read on the calc thread each frame.
struct Worn {
    std::string weapon, shield;
    bool operator==(const Worn&) const = default;
};
struct SeatState {
    bool sword_off = false, shield_off = false;
    bool Off(Kind k) const { return k == Kind::sword ? sword_off : shield_off; }
    bool Any() const { return sword_off || shield_off; }
    bool operator==(const SeatState&) const = default;
};
using Seats = std::array<SeatState, kSeats>;

enum class Act : std::uint8_t {
    pass,      // not ours: the game's call as it is, nothing changed
    take_off,  // the owner's worn piece of `kind` is off now
    put_on,    // and on again
    equip,     // another piece of `kind` was equipped by the game (shared): the owner wears that kind again
};
struct Verdict {
    Act act = Act::pass;
    Kind kind = Kind::sword;
    int seat = -1;
    bool operator==(const Verdict&) const = default;
};
// The kind a piece's actor name is: Weapon_Sword_* a sword, Weapon_Shield_* a shield, anything else none.
std::optional<Kind> KindOf(std::string_view piece);
// One line for the log ("player 2 took off the sword (Weapon_Sword_Kokiri)"); "" for pass.
std::string Text(const Verdict& v, std::string_view piece);

// The seats' state and the press. Thread-safe: the press comes on a game thread (the wrap), the rest on the calc
// thread.
class Book {
public:
    // Calc thread, each frame: whether the feature may take a press now (the switch, and an extra player in play),
    // and what the save wears. Not active: every seat wears everything again.
    void Set(bool active, const Worn& worn);
    bool Active() const;
    // The wrap, phase 0: equip-by-name was called, returning to main + `return_offset`, naming `piece`, while the
    // menus' owner is `owner` (-1: none). Never changes anything unless active, the call is the pause page's, the
    // owner is a seat, and the piece is a sword or a shield.
    Verdict Press(int owner, std::uint64_t return_offset, std::string_view piece, std::int64_t now_ms);
    // A seat that is no longer in play (seat 1 to 3) wears everything again.
    void Leave(int seat);
    Seats Now() const;
    Worn WornNow() const;
    std::uint64_t Presses() const;   // presses seen at the pause site while active (taken or not)

private:
    mutable std::mutex mutex_;
    bool active_ = false;
    Worn worn_;
    Seats seats_{};
    std::uint64_t presses_ = 0;
    std::string last_piece_;
    int last_owner_ = -1;
    std::int64_t last_ms_ = 0;
    bool have_last_ = false;
};

// --- The bodies and the hide -----------------------------------------------------------------------------------------

using Read = std::function<bool(std::uint64_t, void*, std::size_t)>;
using Write = std::function<bool(std::uint64_t, const void*, std::size_t)>;
using ModelOf = std::function<std::uint64_t(std::uint64_t actor)>;

// An actor a seat is seen as this frame. seat -1: nobody's now (the close-up while no seat owns the menu): its
// pieces are known, none is hidden. asleep_ok: a pause close-up figure, whose pieces count while asleep too.
struct Body {
    int seat = -1;
    std::uint64_t actor = 0;
    bool asleep_ok = false;
    bool operator==(const Body&) const = default;
};
// A C string in guest memory, at most 63 characters; "" when it cannot be read or does not end.
std::string TextAt(const Read& read, std::uint64_t text);
// The piece actor in hand slot `slot` of `actor`'s EquipmentUser while it is present (state 4; with `asleep_ok`,
// asleep in state 6 too); 0 for none.
std::uint64_t PieceIn(const Read& read, std::uint64_t actor, std::uint32_t slot, bool asleep_ok = false);
// A piece actor's name ("" when unreadable).
std::string PieceName(const Read& read, std::uint64_t piece);

struct Pieces {
    std::set<std::uint64_t> live;     // every sword-slot and shield-slot piece of the bodies (present actors)
    std::set<std::uint64_t> hidden;   // the ones to hide now
};
// The plan for a frame: each body's sword-slot piece when its seat has the sword off AND the piece is the one the
// flag names (a Deku stick in that slot is not the sword), the same for the shield slot.
Pieces Plan(const Read& read, const std::vector<Body>& bodies, const Seats& seats, const Worn& worn);

// The hide itself (calc thread only): sets our bit on the models of `hidden` and clears it on the ones it set that
// are live and no longer wanted. A piece it set that is in no body's slot this frame is LOST, not forgotten: it stays
// in the books with its bit, so that when it is seen again the bit is cleared (not wanted) or simply kept (wanted),
// and it is never taken for someone else's. A lost piece leaves the books only
//   - when its actor is gone (unreadable, state 7 or more, or another name there now): forgotten, never written;
//   - or after `patience` frames lost in a row while still the same present or asleep actor with the same model:
//     shown again (our bit cleared) and let go.
class Hider {
public:
    struct Result {
        int set = 0, cleared = 0, forgotten = 0;
        int lost = 0;                         // pieces that went out of sight this frame (kept, not written)
        std::vector<std::uint64_t> foreign;   // pieces left alone: the bit was set there before we set it (new ones)
        bool Changed() const { return set != 0 || cleared != 0 || forgotten != 0 || lost != 0 || !foreign.empty(); }
    };
    Result Apply(const Read& read, const Write& write, const ModelOf& model_of, const Pieces& pieces, std::uint8_t bit,
                 int patience = kLostFrames);
    std::size_t Size() const { return mine_.size(); }
    bool Holds(std::uint64_t piece) const { return mine_.count(piece) != 0; }
    bool Lost(std::uint64_t piece) const {
        const auto it = mine_.find(piece);
        return it != mine_.end() && it->second.lost != 0;
    }

private:
    struct Mine {
        std::uint64_t model = 0;   // where our bit was set
        std::string name;          // the piece's actor name then
        int lost = 0;              // frames in a row in no body's slot
    };
    std::map<std::uint64_t, Mine> mine_;   // piece -> bit set by us
    std::set<std::uint64_t> foreign_;      // pieces whose bit was someone else's
};

// The pause close-up's figures (Link's PouchPlayer_<Age>, her CoopPouchSaria_<Age>[_Goron|_Zora]): the pouch manager
// shows one at a time and keeps the others ASLEEP (state 6) between menus, waking them at the same address. Two
// players who both play Link share one PouchPlayer_<Age> figure. So a figure stays a body (nobody's) while it is
// present or asleep under a close-up name, its piece is shown again as soon as its owner's menu closes, and the next
// player to open the pause finds it as their own state says. One that is gone (state 7 or more, unreadable, another
// name) is dropped, never written.
bool IsCloseUpName(std::string_view actor_name);
class CloseUps {
public:
    // `shown`: the figure the manager's close-up link holds now (0: none), `owner` the menu's owner (-1: none).
    // Returns the bodies (asleep_ok set): `shown` for the owner, every other one still known for nobody.
    std::vector<Body> Step(const Read& read, std::uint64_t shown, int owner);
    std::size_t Size() const { return known_.size(); }

private:
    std::set<std::uint64_t> known_;
};

// --- The glue (coop_unequip_game.cpp) ---------------------------------------------------------------------------------

const Switches& TheSwitches();
Book& TheBook();
// The module's hos_coop_wrap for kWrapEquipByName, phase 0 (any game thread; reads only, never skips the game's
// call): x1 the name cell, x30 the return address.
void OnEquipByName(std::uint64_t name_cell, std::uint64_t return_address, std::uint64_t main_base, const Read& read);
// After the puppet Director's frame and local split's Saria steps (calc thread, once a frame): reads the two flags,
// lists the bodies (player 1's Player, each extra player's Player, each Saria seat's puppet from `driven`, the pause
// close-up's figure) and hides or shows their pieces. `log` gets one line per change. With the switch off, or with
// no extra player in play and nothing hidden, it returns before any game read.
void CaveFrame(CoopPuppet::Guest& guest, const std::vector<CoopLocalSaria::Driven>& driven, std::uint64_t main_base,
               std::uint64_t now_ms, const std::function<void(const std::string&)>& log);
void ResetCave();   // (tests)

}  // namespace CoopUnequip
