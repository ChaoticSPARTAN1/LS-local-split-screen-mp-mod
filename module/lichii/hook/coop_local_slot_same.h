// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's item slot shows what the game's own item slot shows for the same value (stream rc2r1-itemslot,
// ledger B099, HUD-INVENTORY H08, 2026-11-22). Credit: ChaoticSPARTAN1.
//
// B099 (round rc2.1r1b): Saria's slot showed the Lens of Truth while Link's slot (the game's own) showed an EMPTY frame
// with a count '28'. What the round shows (stills Coop-v3/evidence/rc2.1r1/rc2.1r1b, crops in the stream's scratch/):
//  - 22:44:54, after player 1's quick-swap picks and before any test command: BOTH halves show the Fairy Slingshot 28.
//    Items are shared (ChaoticSPARTAN1's decision 8): both slots follow the game's one value, PlayerStatus.AssignableItem.Child /
//    .Adult, and agree for every item the game's carousel offers.
//  - 22:45:24 the round's test command `assign GlassTruth` (steps.txt 1615) writes that value. From the next still on,
//    the game's slot (player 1's half) draws its frame with NO icon (and keeps the last item's count, the slingshot's 28,
//    as the 22:34 cell after a Bottle kept none) while the module's slot (rc2hud-5) draws the lens icon.
//  - The same for every mask the round assigned (Keaton ... Truth: the game's frame empty, hers the mask) and for the
//    Iron / Hover Boots (the game's frame empty; hers NO slot at all, since the icon table has no boots).
// These values are worn pieces in this remake (the lens is an Armor_Mask_Base piece, coop_local_lens.h; masks and boots
// go on the d-pad's up / down slots, coop_local_dpad_ud.h and ChaoticSPARTAN1's photo 2). The game's carousel does not offer them
// (round rc2.1r1b kid-qsscroll-p1: Slingshot ... Empty Bottle, no mask and no lens although both were owned), so only the
// test command `assign` puts them on the item button. The game's slot then has nothing to draw in its frame; hers had.
//
// The fix: her slot looks up the value as the game's slot shows it (Of):
//  - Empty (or not read): no slot, as before (the game shows none: HUD-INVENTORY H08's trigger).
//  - an item of the game's carousel (CoopLocalHud::kItemIcons, not a worn piece): its icon and count, as before.
//  - a worn piece (the 8 masks, the lens, the 2 boots): the frame, its labels and dots, NO icon and NO count: the game's
//    own look for it (seen for all eleven in player 1's half). The game's leftover count is not copied: it is the last
//    item's, not this one's.
//  - any other value (trade items, the fishing lures, Sheikah warp, ...): the frame alone too [guess: the game shows its
//    frame for every value but Empty, as for the worn pieces; whether it puts an icon in it is unseen. The probe line names
//    the value, and the matrix step G-B099-4 asks for player 1's slot next to hers.]
// Off-switches (read once; all of it acts only in split with player 2 in play, as her whole HUD):
//   LICHII_COOP_LOCAL_P2_SLOT_SAME=0        her slot as RC2.1 (the icon table alone: lens/mask icons, no slot for boots)
//   LICHII_COOP_LOCAL_P2_SLOT_SAME_PROBE=0  no probe lines (the value lines and the slot's icon-not-made lines)
//
// Standard C++ and the protocol's flag_hash only, so the tests build it (tests/lichii/local_slot_same_test.cpp).
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "coop/protocol/codec.hpp"
#include "coop_local_hud.h"

namespace CoopLocalSlotSame {

// ---- Switches ------------------------------------------------------------------------------------------------------
inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_SLOT_SAME")) { return !CoopLocalHud::Off(value); }
inline bool ProbeOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_SLOT_SAME_PROBE")) {
    return !CoopLocalHud::Off(value);
}

// ---- The item button's values --------------------------------------------------------------------------------------
// PlayerStatus.AssignableItem.Child / .Adult's value names (GameDataList, build e0f3ccfaf50065ae; the same list as the
// test command `assign`, coop_testinput.cpp AssignableItem), for the log.
inline constexpr std::array<std::string_view, 55> kValues{
    "Empty", "DekuStick", "DekuNut", "Bomb", "Boomerang", "SlingShot", "Hookshot",
    "Longshot", "Hammer", "GlassTruth", "Bombchu", "DinFire", "FaroreWind", "NayruLove",
    "MagicBean", "BottleA", "BottleB", "BottleC", "BottleD", "FishingRod", "Lure",
    "KeatonMask", "SkullMask", "SpookyMask", "BunnyMask", "TruthMask", "GoronMask",
    "ZoraMask", "GerudoMask", "HeavyBoot", "HoverBoot", "Bow", "WeirdEgg", "AlarmCucco",
    "ZeldaLetter", "PocketEgg", "PocketCucco", "CojiroCucco", "OddMushroom", "OddPowder",
    "PoacherSaw", "BrokenSword", "Prescription", "EyeballFrog", "EyeDrop", "ClaimCheck",
    "SheikahWarp", "FireArrow", "IceArrow", "LightArrow", "ScrubBusinessSeed", "BottleE",
    "Amiibo", "SinkLure", "NormalLure"};
// The worn pieces: the game's own slot draws its frame with no icon for each (round rc2.1r1b/c, player 1's half: the lens,
// all eight masks, both boots).
inline constexpr std::array<std::string_view, 11> kWorn{
    "GlassTruth", "KeatonMask", "SkullMask", "SpookyMask", "BunnyMask", "TruthMask",
    "GoronMask", "ZoraMask", "GerudoMask", "HeavyBoot", "HoverBoot"};

// A value's name ("0x" and its hash when it is not one of kValues).
inline std::string NameOf(std::uint32_t value) {
    for (const std::string_view v : kValues)
        if (coop::protocol::flag_hash(v) == value) return std::string(v);
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%08x", static_cast<unsigned>(value));
    return buf;
}
inline bool IsWorn(std::uint32_t value) {
    for (const std::string_view v : kWorn)
        if (coop::protocol::flag_hash(v) == value) return true;
    return false;
}

// What the game's slot shows for a value.
enum class Kind : std::uint8_t {
    none,    // no slot (Empty, or the value could not be read)
    item,    // the frame with the item's icon (and its count)
    frame,   // the frame alone: no icon, no count
};
enum class Why : std::uint8_t { unread, empty, item, worn, unknown };
struct Look {
    Kind kind = Kind::none;
    Why why = Why::unread;
    std::uint32_t value = 0;
    std::string name;   // the value's name (NameOf)
    std::string icon;   // what the icon table (CoopLocalHud::ItemIcon) gives for it: the key her slot's sample is taken by
    bool operator==(const Look&) const = default;
};
inline Look Of(std::optional<std::uint32_t> value) {
    Look l;
    if (!value) return l;
    l.value = *value;
    l.name = NameOf(*value);
    l.icon = CoopLocalHud::ItemIcon(*value);
    if (*value == coop::protocol::flag_hash("Empty")) {
        l.why = Why::empty;
    } else if (IsWorn(*value)) {
        l.kind = Kind::frame, l.why = Why::worn;
    } else if (!l.icon.empty()) {
        l.kind = Kind::item, l.why = Why::item;
    } else {
        l.kind = Kind::frame, l.why = Why::unknown;
    }
    return l;
}
inline const char* WhyText(Why w) {
    switch (w) {
    case Why::unread: return "not read: no slot";
    case Why::empty: return "Empty: no slot, as the game's";
    case Why::item: return "an item: its icon and count";
    case Why::worn: return "a worn piece (mask, lens or boots): the frame alone, as the game's own slot draws it";
    case Why::unknown: return "not in the icon table: the frame alone [guess: the game's look for it is unseen]";
    }
    return "?";
}
// The probe line for a new value. `rc21` says what RC2.1's slot did with it, for the round to compare.
inline std::string Say(const Look& l, bool adult, bool seat) {
    std::string s = "local co-op: player 2's item slot follows the game's look: " + std::string(adult ? "AssignableItem.Adult" : "AssignableItem.Child") +
                    (seat ? " (her own pick, LICHII_COOP_LOCAL_ITEM_PER_SEAT=1)" : "") + " '" +
                    (l.why == Why::unread ? std::string("-") : l.name) + "': " + WhyText(l.why);
    if (l.why == Why::worn || l.why == Why::unknown)
        s += l.icon.empty() ? " (RC2.1: no slot at all)" : " (RC2.1: the icon " + l.icon + ")";
    return s;
}

// ---- From the calc thread to the draw thread -----------------------------------------------------------------------
class Board {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    using Clock = std::chrono::steady_clock;
    void Set(const Look& l, Clock::time_point now = Clock::now()) {
        std::lock_guard lock(m_);
        l_ = l, at_ = now, has_ = true;
    }
    void Clear() {
        std::lock_guard lock(m_);
        has_ = false;
    }
    std::optional<Look> Get(Clock::time_point now = Clock::now()) const {
        std::lock_guard lock(m_);
        if (!has_ || now - at_ > std::chrono::milliseconds(kStaleMs)) return std::nullopt;
        return l_;
    }

private:
    mutable std::mutex m_;
    Look l_;
    Clock::time_point at_{};
    bool has_ = false;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

// The draw's question: her slot is the frame alone. `icon` is her slot's icon as the HUD sample gave it (Stats::item); the
// look counts only when it was taken for that same icon (a value change between the two samples: as before until the
// next one).
inline bool FrameOnly(const std::optional<Look>& l, std::string_view icon) {
    return l && l->kind == Kind::frame && l->icon == icon;
}

// ---- The calc step -------------------------------------------------------------------------------------------------
// Reads the value her slot shows (her own pick with LICHII_COOP_LOCAL_ITEM_PER_SEAT=1, else the game's one value by
// age), puts its look on the board, and says each new value (kMostSaid lines a run).
class Watch {
public:
    static constexpr int kMostSaid = 40;
    using GetEnum = std::function<std::optional<std::uint32_t>(std::uint32_t)>;
    std::optional<std::string> Step(const GetEnum& get_enum, bool adult, std::optional<std::uint32_t> seat_item, Board& board,
                                    bool probe, Board::Clock::time_point now = Board::Clock::now()) {
        std::optional<std::uint32_t> v = seat_item;
        if (!v && get_enum) v = get_enum(adult ? CoopLocalHud::hash::kItemAdult : CoopLocalHud::hash::kItemChild);
        const Look l = Of(v);
        board.Set(l, now);
        if (said_ && l == *said_) return std::nullopt;
        said_ = l;
        if (!probe || times_ >= kMostSaid) return std::nullopt;
        times_++;
        return Say(l, adult, seat_item.has_value());
    }

private:
    std::optional<Look> said_;
    int times_ = 0;
};

// The hook's call (coop_local_hud_game.h, right after her slot's count sample; only with her slot on).
inline void Step(const Watch::GetEnum& get_enum, bool adult, std::optional<std::uint32_t> seat_item,
                 const std::function<void(const std::string&)>& log) {
    static const bool on = On();
    static const bool probe = ProbeOn();
    if (!on) return;
    static Watch watch;
    if (const auto said = watch.Step(get_enum, adult, seat_item, TheBoard(), probe); said && log) log(*said);
}
// The draw's read (coop_local_item_slot_draw.h).
inline bool FrameOnlyNow(std::string_view icon) {
    static const bool on = On();
    return on && FrameOnly(TheBoard().Get(), icon);
}

// ---- The slot's icon that could not be made (probe for B109b and the masks with no icon in her half) ----------------
// One line per icon (kMostIcons a run): `made` 0 = no picture; `px` the picture's width when its file was read (> 0: the
// file is in the HUD pack, so the picture budget refused it; 0: no file).
inline constexpr int kMostIcons = 20;
inline std::string IconNotMade(std::string_view icon, int px, int used, int cap, int refused) {
    if (px > 0)
        return "local co-op: player 2's item slot: no picture made for " + std::string(icon) + " (" + std::to_string(px) +
               " px in the HUD pack; no room left for pictures: " + std::to_string(used) + " of " + std::to_string(cap) +
               ", " + std::to_string(refused) + " refused so far): the frame without its icon";
    return "local co-op: player 2's item slot: no picture icons/" + std::string(icon) +
           ".png in the HUD pack (make the HUD pack again): the frame without its icon";
}

}  // namespace CoopLocalSlotSame
