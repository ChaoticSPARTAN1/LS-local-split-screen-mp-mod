// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: the gear of a local extra player who plays Saria (Coop/plans/saria-anim/FIXES.md F1, F5, F7, F8, F9).
// Credit: ChaoticSPARTAN1.
//
// Player k stays the game's own second Player (coop_local_saria.h); her puppet is posed from it and wears copies of
// its pieces. Four things were wrong or unmeasured (rounds sak0 to saa1r2):
//
//   F1 gear sync. The game equips the sword and the shield only on its first player (at the pause Equipment page, at
//      a pickup): player k's Player has neither, so Attack only plays the "no sword" voice and the shield never comes
//      up. Here: when her Player's own sword slot (0) or shield slot (4) is empty, or holds another sword / shield
//      than the save's flag names, the game's own equip call (CoopPuppet::addr::kEquip, the one its GameData path
//      makes for player 1 and the Director makes for puppets) is made on THAT Player's EquipmentUser. Only once the
//      same reading has held for kSettleMs without a break (never in the middle of the game's own change of that
//      slot). One call a frame, asked again after kRetryMs, given up after kMaxTries asks in a row with no piece
//      (a piece that came sets the count back). A Deku stick in the sword hand is left alone.
//      LICHII_COOP_LOCAL_GEAR_SYNC=0: off.
//   F5 the bow that never goes away. Director::Equip keeps a left-off piece's name (the hookshot, issue 232) as
//      "worn" without touching the slot, and Director::Hold then skips the slot: the bow that was in her hand stays
//      there. LeftOffAway / LeftOffNext say when Hold asks the game to put that slot's piece away: once, and only
//      the very piece the Director took into the hand.
//      LICHII_COOP_PUPPET_LEFTOFF_AWAY=0: off, =all: for every puppet (default: only a local Saria's).
//   F7 the hookshot / longshot. Never worn on a puppet (issue 232: the game's update of a copy with no Player
//      faulted). Her Player's own, working piece is kept and carried to her hand instead: after the pose write, the
//      piece's place (and its skeleton's world matrices) are moved by (her hand bone - her Player's hand bone). No
//      piece is made, deleted or re-bound; no EquipmentUser, link or pointer is written; the piece keeps its Player.
//      LICHII_COOP_LOCAL_HOOK_CARRY=0: off, =actor: only the actor's place, =full: with the hand's turn (default:
//      move, the place alone).
//   F8 / F9 the hand-attach metric. LICHII_COOP_ATTACH_PROBE=1: four times a second per Saria seat, a line per piece
//      (her copy against her bone, her Player's own against its bone) and her hands against her Player's hands (what a
//      shot or a throw starts off by). Read by Coop/plans/saria-anim/rounds/attach-report.py.
//
// Nothing here acts without a local extra player in play who plays Saria and whose puppet is live.
// The pure parts are tested (tests/lichii/local_gear_test.cpp); the game side is coop_local_gear_game.cpp.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_input.h"
#include "coop_puppet.h"

namespace CoopLocalSaria {
struct Driven;
}

namespace CoopLocalGear {

using Vec3 = CoopPuppet::Vec3;
using M3 = std::array<float, 9>;    // rows of 3
using M4 = std::array<float, 16>;   // a skeleton world array entry: rows, p' = p * M, the place in [12..14]

// --- Switches -----------------------------------------------------------------------------------------------------

struct Switches {
    enum class Away : std::uint8_t { off, local, all };
    enum class Carry : std::uint8_t { off, move, full, actor };
    bool gear_sync = true;              // LICHII_COOP_LOCAL_GEAR_SYNC=0: false
    Away leftoff_away = Away::local;    // LICHII_COOP_PUPPET_LEFTOFF_AWAY=0 / all
    Carry hook_carry = Carry::move;     // LICHII_COOP_LOCAL_HOOK_CARRY=0 / actor / full
    bool probe = false;                 // LICHII_COOP_ATTACH_PROBE=1
    bool source_slots = true;           // LICHII_COOP_DEBUG_SLOTS_SOURCE=0: the debug `slots` line reads player 1 again
    bool debug = false;                 // LICHII_COOP_DEBUG_LOCAL_GEAR=1
    // From the variables' values (null: unset).
    static Switches From(const char* gear_sync, const char* leftoff_away, const char* hook_carry, const char* probe,
                         const char* source_slots, const char* debug);
    static Switches FromEnv();
    // Whether anything but the debug `slots` line can act (off: the game side returns before any read).
    constexpr bool Acts() const { return gear_sync || hook_carry != Carry::off || probe; }
};
const Switches& TheSwitches();   // the process's (read once)

// --- F5 -----------------------------------------------------------------------------------------------------------

// Director::Hold, a slot whose `worn` name is a piece left off the puppet: whether the piece still in that slot is
// asked away. `local`: the puppet is a local Saria (Target::source). `in_hand`: the Director's own in-hand bit of
// the slot is still set (it took the piece that is there into the hand itself).
constexpr bool LeftOffAway(Switches::Away sw, bool local, bool in_hand) {
    return in_hand && (sw == Switches::Away::all || (sw == Switches::Away::local && local));
}
// What Hold then does with that slot, from the slot link's id now (~0: empty) and the id the in-hand change was made
// for (Slot::hold_id). Only the very piece taken into the hand is asked away. A piece made again since (another id)
// is put away by the game already: asking would change nothing, and the answer could never show it was taken.
enum class LeftOffStep : std::uint8_t {
    forget,   // nothing there, or another piece: the in-hand bit is cleared (the id taken), no call
    ask,      // the one call
};
constexpr LeftOffStep LeftOffNext(std::uint32_t id, std::uint32_t hold_id) {
    return id == 0xFFFFFFFFu || id != hold_id ? LeftOffStep::forget : LeftOffStep::ask;
}
// The answer to that one call (Director::Finish): the in-hand bit is cleared whether the game took it or not. One
// try, never a retry: a retry would keep Hold at this slot and the slots after it would never get their change.

// --- F1: the gear sync ----------------------------------------------------------------------------------------------

enum class Kind : std::uint8_t { sword = 0, shield = 1 };
inline constexpr std::array<std::uint32_t, 2> kHandSlot{0, 4};    // the EquipmentUser's hand slot
inline constexpr std::array<std::uint32_t, 2> kEquipKind{0, 6};   // the equip call's slot kind (Weapon, Shield)
inline constexpr std::array<std::size_t, 2> kGearIndex{0, 1};     // CoopPuppet::kGearKinds' index (the block's cell)
inline constexpr std::array<const char*, 2> kKindName{"weapon", "shield"};
static_assert(CoopPuppet::kGearKinds[kGearIndex[0]] == kEquipKind[0] && CoopPuppet::kGearKinds[kGearIndex[1]] == kEquipKind[1]);
static_assert(CoopPuppet::kGearSlots[kGearIndex[0]] == static_cast<int>(kHandSlot[0]) &&
              CoopPuppet::kGearSlots[kGearIndex[1]] == static_cast<int>(kHandSlot[1]));

// A sword the save can wear (Weapon_Sword_*, never the Deku stick, which the game also puts in the sword hand), a
// shield (Weapon_Shield_*).
constexpr bool IsKind(Kind kind, std::string_view name) {
    if (kind == Kind::shield) return name.starts_with("Weapon_Shield_") && name.size() > 14;
    return name.starts_with("Weapon_Sword_") && name.size() > 13 && name.find("DekuStick") == std::string_view::npos;
}

// One of her Player's two slots, as read this frame.
struct SlotSeen {
    bool readable = false;   // the EquipmentUser and the slot's link were read
    bool empty = true;       // the link's id is ~0
    std::string name;        // the piece's actor name ("" while it cannot be read)
    bool operator==(const SlotSeen&) const = default;
};
enum class Verdict : std::uint8_t {
    none,      // the flag names no sword / shield (or a name too long for the cell): nothing to wear
    off,       // that player took it off (coop_unequip.h): not put on
    wait,      // not readable now
    equip,     // empty, or another sword / shield than the flag's: the call
    done,      // her Player has it
    foreign,   // something else is in that hand (a Deku stick): left alone
};
Verdict Judge(const SlotSeen& slot, std::string_view flag, Kind kind, bool off);

struct SeatSeen {
    int player = 0;            // 1 to 3
    std::uint64_t actor = 0;   // her Player (live, present, not hidden by the game)
    bool flags = true;         // the two flags were read this frame (false: nothing judged, nothing forgotten)
    std::array<SlotSeen, 2> slot{};
    std::array<std::string, 2> flag{};   // PlayerStatus.EquipWeapon / EquipShield
    std::array<bool, 2> off{};           // coop_unequip.h: that seat took it off
};
struct Ask {
    int player = 0;
    Kind kind = Kind::sword;
    std::string name;
    bool operator==(const Ask&) const = default;
};

class Sync {
public:
    // How long the same "to equip" reading (seat, kind, wanted name, what is in the slot) must have held, without
    // any other reading between, before the call: a Player just made is still dressed by the game, and the game's
    // own change of a slot (a Deku stick, a new sword, a re-dress) may leave it empty for some frames.
    static constexpr std::uint64_t kSettleMs = 1000;
    static constexpr std::uint64_t kRetryMs = 1000;    // between two asks for the same slot (the game makes the piece a moment after)
    static constexpr int kMaxTries = 5;                // asks in a row with no piece; a piece that came: counted anew
    // At most one ask a call. `lines` (may be null) gets what changed, for the log. A seat that is not in `seats`
    // (or has no Player) is forgotten: a Player made again, also at the same address, starts anew.
    std::optional<Ask> Next(const std::vector<SeatSeen>& seats, std::uint64_t now_ms, std::vector<std::string>* lines);
    // That seat is not in play this frame (the game side, every frame; Next is called less often).
    void Forget(int player);
    // The call of the last Next returned `result` / was not made by the cave (asked again at once).
    void Asked(std::uint64_t result, std::vector<std::string>* lines);
    void NotAsked();
    bool Pending() const { return pending_.has_value(); }
    bool GivenUp(int player, Kind kind) const;
    int Tries(int player, Kind kind) const;
    // Every slot of every seat in `seats` is settled (done, none, off, foreign or given up): the game side reads
    // less often.
    bool Quiet() const { return quiet_; }
    // Some slot's "to equip" reading is being timed or waits for its piece: the game side reads every frame, so no
    // break in it is missed.
    bool Watching() const { return watching_; }

private:
    struct Memo {
        std::uint64_t actor = 0;
        std::string name;
        int tries = 0;
        std::uint64_t next_ms = 0;
        bool given_up = false;
        Verdict said = Verdict::wait;   // the last verdict a line was written for
        bool holding = false;           // the last reading was "to equip"
        std::uint64_t held_ms = 0;      // since when, unbroken
        SlotSeen held;                  // and what was in the slot
    };
    struct Had {   // (kept when a seat is forgotten: only for the wording of the `has the ...` line)
        std::uint64_t actor = 0;
        std::string name;
    };
    std::array<std::array<Memo, 2>, CoopLocalInput::kMostExtra> memo_{};
    std::array<std::array<Had, 2>, CoopLocalInput::kMostExtra> had_{};
    std::optional<Ask> pending_;
    bool quiet_ = false;
    bool watching_ = false;
};

// --- F7 / F8: places ----------------------------------------------------------------------------------------------

float Dist(const Vec3& a, const Vec3& b);
bool Finite(const Vec3& v);
bool Finite(const M4& m);
// A bone's true place: skeleton world arrays are kept against a moved origin, the owner's actor place minus its
// Root's world place (CoopPose::HeldItemPose).
Vec3 TruePlace(const M4& bone_world, const Vec3& owner_at, const M4& owner_root_world);
// The 3x3 of a world entry with each row at length 1 (the puppet's draw scale taken off); nothing for a flat one.
std::optional<M3> Turn(const M4& world);
// An actor's rotation rows as that 3x3 (the actor's rows are the world matrix's columns).
M3 TurnOfActorRows(const CoopPuppet::Mat3& rows);
// The angle between two turns, in degrees (0 to 180).
float AngleDeg(const M3& a, const M3& b);

// The hand bones of one body, true places; `have`: the bone was found and read.
struct Hands {
    std::array<Vec3, 2> at{};        // 0: Weapon_L, 1: Weapon_R
    std::array<bool, 2> have{};
};
// Her Player's held piece within this of one of its hand bones is in that hand (its actor sits on the bone: 0.00
// for the Ocarina, round 2); further: not held, never moved.
inline constexpr float kHandReach = 0.60f;
// Her hand further from her Player's than this is no size difference (the adult's is about 0.08 m): a parked
// puppet, a bad read. Nothing is moved then.
inline constexpr float kMaxCarry = 0.75f;
enum class CarryNo : std::uint8_t { ok, not_finite, no_hand, not_in_hand, too_far };
struct CarryPlan {
    int hand = 0;            // 0: Weapon_L, 1: Weapon_R (the Player's hand the piece is in)
    Vec3 move{};             // her hand bone minus her Player's
    float from_hand = 0;     // the piece's actor from the Player's hand bone, before
    float length = 0;        // |move|
};
std::optional<CarryPlan> PlanCarry(const Vec3& piece_at, const Hands& link, const Hands& her, CarryNo* why = nullptr);
Vec3 Moved(const Vec3& p, const Vec3& move);
M4 Moved(const M4& m, const Vec3& move);
// Carry `full`: the piece turned with her hand as well. The rigid step from her Player's hand (turn a, place at_a)
// to hers: p' = (p - at_a) * (a^T * b) + at_b. A point, a world entry (rows), an actor's rotation rows.
struct Rigid {
    M3 turn{1, 0, 0, 0, 1, 0, 0, 0, 1};
    Vec3 from{}, to{};
};
Rigid RigidBetween(const M3& a, const Vec3& at_a, const M3& b, const Vec3& at_b);
Vec3 Moved(const Vec3& p, const Rigid& r);
M4 Moved(const M4& m, const Rigid& r);
CoopPuppet::Mat3 MovedActorRows(const CoopPuppet::Mat3& rows, const Rigid& r);

// The game refreshes a held piece's place each frame; if it did not (a pause, a frozen frame), the piece is still
// where the last carry left it and must not be moved a second time.
class CarryMemo {
public:
    // Whether `piece` at `at` is the game's fresh place (not the one written last).
    bool Fresh(std::uint64_t piece, const Vec3& at) const;
    void Wrote(std::uint64_t piece, const Vec3& at);
    void Forget() { piece_ = 0; }
    std::uint64_t Piece() const { return piece_; }

private:
    std::uint64_t piece_ = 0;
    Vec3 at_{};
};

// The probe's lines (attach-report.py's two forms).
struct ProbeSlot {
    int player = 0;          // 1 to 3 (printed as P<player + 1>)
    bool adult = false;
    std::uint32_t slot = 0;
    std::string piece, bone, anim;
    float d = 0, ang = 0;            // her copy against her bone
    float src_d = 0, src_ang = 0;    // her Player's own piece against its bone
    float hand_l = 0, hand_r = 0;    // her hand bones against her Player's
};
std::string ProbeLine(const ProbeSlot& p);
// "hand" for a hand bone, "away" for a mount (Pod_A, Ph_ArmStrap).
constexpr std::string_view HandOrAway(std::string_view bone) { return bone.starts_with("Weapon_") ? "hand" : "away"; }
// The nearest of `places` (those with `have`) to `at`: its index, -1 none.
int Nearest(const Vec3& at, const std::vector<Vec3>& places, const std::vector<char>& have);

// --- The game side (coop_local_gear_game.cpp) ------------------------------------------------------------------------

using Log = std::function<void(const std::string&)>;   // whole lines ("coop: ..." included)

// Present thread (CoopLocalSaria::AddTargets): what the save wears (the two flags, as PlayerReader read them for
// player k's Player) and that Player's AS command. Unset flag: not known this frame.
void SetWanted(int player, const std::optional<std::string>& weapon, const std::optional<std::string>& shield,
               const std::optional<std::string>& anim);
// Calc thread, the Director's frame after local split's Saria steps: the Saria seats of this frame.
void CaveFrame(const std::vector<CoopLocalSaria::Driven>& driven, const std::vector<std::uint64_t>& players);
// Calc thread, Director::Step: the gear sync's call, when one is due (F1). CallDone: it returned (or, nullopt, the
// cave did not make it).
std::optional<CoopPuppet::Call> NextCall(CoopPuppet::Guest& guest, std::uint64_t main_base, std::uint64_t now_ms,
                                         const Log& log);
void CallDone(std::optional<std::uint64_t> result, const Log& log);
// Calc thread, after the pose copy wrote the puppets (Director::PoseFrame): the hookshot carry (F7) and the probe
// (F8, F9).
void AfterPose(CoopPuppet::Guest& guest, std::uint64_t main_base, std::uint64_t now_ms, const Log& log);
// The Player whose slots the Director's debug `slots` line prints beside a puppet's: the puppet's own source when it
// has one (a local Saria), else `first` (the game's first player, as before).
constexpr std::uint64_t SlotsActor(const Switches& sw, std::uint64_t source, std::uint64_t first) {
    return sw.source_slots && source != 0 ? source : first;
}
void Reset();   // (tests)

}  // namespace CoopLocalGear
