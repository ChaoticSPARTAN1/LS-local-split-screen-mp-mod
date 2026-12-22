// SPDX-License-Identifier: GPL-3.0-or-later
// The pause close-up's Saria (coop_local_pause_saria.h, the pouch manager's own CoopPouchSaria_<Age>): she wears the
// EQUIPPED tunic's outfit, as in play. Credit: ChaoticSPARTAN1.
//
// Round TS1: with the Goron or Zora tunic equipped, adult Saria in play wears her own red or blue outfit (the pack's
// CoopSaria_Adult_Goron / _Zora: her model in the projects CoopSariaGo / CoopSariaZo), but player 2's close-up kept
// the green one, also after closing and opening the pause again: the manager made one actor, CoopPouchSaria_Adult.
//
// How the game's own figure changes tunic does not carry over: Link's close-up (PouchPlayer_Adult) has an
// EquipmentUser and WEARS the tunic, an armor actor of its own (Armor_Adult_Goron: another model bound to his bones,
// his body's materials hidden by its HiddenMaterialGroupList). Saria wears none of Link's tunics (they are cut for
// him and bound to about 100 bones she lacks); her outfits are whole models of hers. So each outfit is one more
// pouch actor, the same definition with the outfit's model project:
//   CoopPouchSaria_Adult_Goron   Model/CoopSariaGo.Npc_Kokiri_WC_Saria.bfres (as CoopSaria_Adult_Goron)
//   CoopPouchSaria_Adult_Zora    Model/CoopSariaZo.Npc_Kokiri_WC_Saria.bfres (as CoopSaria_Adult_Zora)
// The pouch manager makes them as it makes her green one (one after the other, in play), and its close-up link is
// pointed at the one for the tunic equipped now (PlayerStatus.EquipArmor, the flag her in-play outfit follows).
//
// Live, while her menu is open (Equip with A): the close-up is awake then, so the link alone is not enough. The
// game's own two calls are made, the ones its pouch manager shows and hides a menu actor with (main+0xd0a3c0, read
// from the code):
//   show   main+0xd0afa0(manager, 0): wakes entry 0's actor (whatever its link holds now) on the close-up's place,
//          with the camera of its MenuActorParam; before it the game sets bit 0x10000 of the actor's word +0x4ac;
//   hide   main+0x99230(actor, 0): the engine's sleep request, reason 0 (what main+0xd0ac80 calls for the entry's
//          actor); before it the game clears that bit.
// So: the link to the new outfit's actor, its bit set, show; then the old one's bit cleared, sleep. The background
// actor is not touched (it stays awake). Her hair, face and body (coop_pause_face.h, coop_pause_body.h) move to the
// actor that shows.
//
// A kid wears no adult tunic, so by the tunic alone a kid has one outfit. With the row "Saria outfit"
// (coop_saria_outfit.h) set to Goron red or Zora blue a kid's close-up wears it too, from the pack's
// CoopPouchSaria_Child_Goron / _Zora (tools: pouch_saria_kid.py); only the chosen one is made. An older pack without
// an outfit's actor keeps the green one.
// Switches (read once):
//   LICHII_COOP_LOCAL_P2_PAUSE_SARIA_TUNIC       unset, 1, on: the close-up follows the equipped tunic; 0, off, green:
//                                                 always her green outfit, nothing more made (as round TS1).
//   LICHII_COOP_LOCAL_P2_PAUSE_SARIA_TUNIC_LIVE  unset, 1, on: also while her menu is open; 0, off: only from the
//                                                 next time the pause opens (no show / sleep call is ever made).
// Here: the parts with no emulator code, tested in tests/lichii/pause_tunic_test.cpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "coop_saria_outfit.h"

namespace CoopPauseTunic {

enum class Tunic : std::uint8_t { kokiri = 0, goron = 1, zora = 2 };
inline constexpr std::size_t kTunics = 3;
inline constexpr std::array<Tunic, kTunics> kAll{Tunic::kokiri, Tunic::goron, Tunic::zora};
constexpr std::size_t Index(Tunic t) { return static_cast<std::size_t>(t); }

// PlayerStatus.EquipArmor (a String64 flag, the armor actor's name; coop/host addresses.hpp kEquipArmor).
inline constexpr std::uint32_t kEquipArmorFlag = 0x008d7f0c;
// The tunic for the flag's text: Armor_Adult_Goron, Armor_Adult_Zora; anything else (the Kokiri tunic, nothing, not
// read) is her green outfit. A kid has only the green one, whatever the flag still holds from the future.
Tunic TunicOf(std::string_view armor, bool adult);
std::string_view Name(Tunic t);   // "Kokiri", "Goron", "Zora"

// Her pouch actor: CoopPouchSaria_Child, CoopPouchSaria_Adult, CoopPouchSaria_Adult_Goron / _Zora.
std::string ActorFor(bool adult, Tunic t);
// The same with a kid's outfits (the row "Saria outfit"): CoopPouchSaria_Child_Goron / _Zora too.
std::string OutfitActor(bool adult, Tunic t);
// The outfit her close-up wears: the row's (coop_saria_outfit.h) over the equipped tunic's. `equipped`:
// PlayerStatus.EquipArmor's text. The same helper as the figure in play (CoopSariaOutfit::Suffix).
Tunic Wanted(CoopSariaOutfit::Outfit outfit, std::string_view equipped, bool adult);

struct Switches {
    bool on = true;     // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_TUNIC
    bool live = true;   // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_TUNIC_LIVE
    static Switches From(const char* tunic, const char* live);
    static Switches FromEnv();
    bool operator==(const Switches&) const = default;
};

// What is known of the outfits' actors: `pack` the pack has the actor, `made` the manager has made it and it is
// alive, `given_up` its create failed too often.
struct Set {
    std::array<bool, kTunics> pack{}, made{}, given_up{};
};
// The outfit to make next, none when there is nothing (more) to make: the green one first (always), then, for an
// adult with the switch on, the Goron and the Zora one where the pack has them. `kid_outfits` (the row "Saria
// outfit" chose one for a kid): a kid's too; `pack` then has only the chosen outfit, so only that one is made.
std::optional<Tunic> NextToMake(const Set& set, bool adult, const Switches& sw, bool kid_outfits = false);
// The outfit that shows for the equipped `want`: itself when it is made, else the green one.
Tunic Pick(Tunic want, const Set& set, const Switches& sw);

// The game's calls and the menu actor's bit (see above).
namespace addr {
inline constexpr std::uint64_t kShow = 0xd0afa0;        // (manager, entry index)
inline constexpr std::uint64_t kSleep = 0x99230;        // (actor, reason)
inline constexpr std::uint64_t kMenuFlags = 0x4ac;      // the actor's word
inline constexpr std::uint32_t kMenuShown = 0x10000;    // its bit while the menu shows the actor
inline constexpr std::uint32_t kStatePresent = 4, kStateAsleep = 6;
}  // namespace addr

// How the close-up link may go from the actor it holds (state `from`) to another (state `to`) while a menu is open:
//   link   the link alone: the one it holds is not awake (the manager wakes whatever the link holds when it shows
//          the close-up: rounds PD5 on); between two of hers only while it is fully asleep;
//   live   the one it holds is awake, the other asleep, and both are hers (an outfit change): link, show the new
//          one, sleep the old one;
//   wait   between two of hers, one of them on its way to sleep or awake (states other than 4 and 6): asked again
//          the next frame;
//   none   left alone (Link's against hers while awake: too late for this menu, as before; live off).
enum class Swap : std::uint8_t { none, link, live, wait };
Swap SwapInMenu(std::uint32_t from, std::uint32_t to, bool both_hers, const Switches& sw);

// The live swap's steps, one call a frame at most: show the new one, then put the old one to sleep.
class Live {
public:
    enum class Step : std::uint8_t { idle, show, sleep };
    // Start: `to` shows, `from` goes to sleep.
    void Start(std::uint64_t from, std::uint64_t to) {
        from_ = from;
        to_ = to;
        step_ = Step::show;
    }
    Step Now() const { return step_; }
    bool Busy() const { return step_ != Step::idle; }
    std::uint64_t From() const { return from_; }
    std::uint64_t To() const { return to_; }
    // The call of this step was handed over: on to the next.
    void Done() { step_ = step_ == Step::show ? Step::sleep : Step::idle; }
    void Drop() { step_ = Step::idle; }

private:
    Step step_ = Step::idle;
    std::uint64_t from_ = 0, to_ = 0;
};

}  // namespace CoopPauseTunic
