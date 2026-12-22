// SPDX-License-Identifier: GPL-3.0-or-later
// Local split (ledger B091 + live Tunic/Boots/Mask/Link-P2 sync): syncs gameplay-bearing EquipmentUser armor links
// onto every local Player actor on sead::MainThread via CoopCallers (kEquip / kUnequipArmor).
//
// Binary facts verified in Game-Longshot-v31/image.bin:
//  - Goron Tunic (heat/fire immunity) & Zora Tunic (underwater breathing) read each Player's own EquipmentUser+0xf8
//    (armor link 1, kind 8).
//  - Iron Boots (weight/sinking/wind) & Hover Boots (hovering/traction) read each Player's own EquipmentUser+0x110
//    (armor link 2, kind 9), updated every frame by f_804d6eb0 into PlayerComponent+0x7e8.
//  - Masks (e.g. Bunny Hood run speed) read each Player's own EquipmentUser+0xe0 (armor link 0, kind 7).
//  - A shared equip can update just one EquipmentUser. Check P1 too when a purchase goes to P2.
//    The save still owns one item. Each player gets a separate worn instance.
// Off-switch: LICHII_COOP_LOCAL_GEAR_ARMOR=0. Credit: ChaoticSPARTAN1.
#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "coop_puppet.h"

namespace CoopLocalArmorSync {

namespace addr {
inline constexpr std::uint64_t kActorState = CoopPuppet::addr::kActorState;          // 0x2c, u32 == 4 present
inline constexpr std::uint64_t kActorName = 0x260;                                   // char* actor name (coop_local_gear_game.cpp)
inline constexpr std::uint64_t kActorParts = CoopPuppet::addr::kActorParts;          // 0x270
inline constexpr std::uint64_t kPartsEquipmentUser = CoopPuppet::addr::kPartsEquipmentUser;  // 0x200
inline constexpr std::uint64_t kEquipSlots = CoopPuppet::addr::kEquipSlots;          // 0x20 (hand links)
inline constexpr std::uint64_t kArmorLinks = CoopPuppet::addr::kArmorLinks;          // 0xe0 (armor links 0..12)
inline constexpr std::uint64_t kEquipSlotStride = CoopPuppet::addr::kEquipSlotStride;  // 0x18
inline constexpr std::uint64_t kEquipSlotHolder = CoopPuppet::addr::kEquipSlotHolder;  // 0x08
inline constexpr std::uint64_t kEquipSlotId = CoopPuppet::addr::kEquipSlotId;        // 0x10
inline constexpr std::uint64_t kHolderActor = CoopPuppet::addr::kHolderActor;        // 0x40
inline constexpr std::uint32_t kStatePresent = CoopPuppet::addr::kStatePresent;      // 4
inline constexpr std::uint64_t kEquip = CoopPuppet::addr::kEquip;                    // main+0x2df7b20
inline constexpr std::uint64_t kUnequipArmor = CoopPuppet::addr::kUnequipArmor;      // main+0x10aceb0
inline constexpr std::uint64_t kMalloc = CoopPuppet::addr::kMalloc;                  // main+0x14c6c90
}  // namespace addr

using ReadFn = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;
using WriteFn = std::function<bool(std::uint64_t address, const void* in, std::size_t size)>;

inline bool AllowedFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_GEAR_ARMOR")) {
    return !(value != nullptr && (std::strcmp(value, "0") == 0 || std::strcmp(value, "off") == 0));
}

// Validation helpers matching romfs actor names (Kokiri Tunic is Armor_Adult_Normal in game data).
inline bool ValidTunic(std::string_view n) {
    return n == "Armor_Adult_Normal" || n == "Armor_Adult_Goron" || n == "Armor_Adult_Zora";
}
inline bool ValidBoots(std::string_view n) {
    return n == "Armor_Adult_HeavyBoot" || n == "Armor_Adult_HoverBoot";
}
inline bool ValidMask(std::string_view n) {
    return n.starts_with("Armor_Child_Mask_") && n.size() > 17 && n.size() < 60;
}
inline bool IsGlassTruth(std::string_view n) {
    return n.find("GlassTruth") != std::string_view::npos;
}
inline bool ValidGauntlet(std::string_view n) {
    return n == "Armor_Adult_Gauntlet_Silver" || n == "Armor_Adult_Gauntlet_Gold";
}
inline bool ValidSword(std::string_view n) {
    return n.starts_with("Weapon_Sword_") && n.size() > 13 && n.size() < 60 &&
           n.find("DekuStick") == std::string_view::npos;
}
inline bool ValidShield(std::string_view n) {
    return n.starts_with("Weapon_Shield_") && n.size() > 14 && n.size() < 60;
}

// Per-seat desired equipment published from Game::See / calc thread and read on sead::MainThread.
struct Want {
    std::uint64_t actor = 0;
    bool adult = false;
    bool is_saria = false;     // Saria seats already have sword/shield synced by CoopLocalGear
    std::string tunic;         // shared PlayerStatus.EquipArmor (adult)
    std::string boots;         // Per-player boots ("" or HeavyBoot / HoverBoot)
    std::string mask;          // Per-player mask ("" or Armor_Child_Mask_*)
    std::string hand;          // shared PlayerStatus.EquipHandArmor (adult Silver/Golden Gauntlets)
    bool has_bracelet = false; // shared PouchData.Armor_Child_Gauntlet_Goron.StockNum > 0 (child Goron's Bracelet)
    std::string sword;         // shared EquipWeapon (for Link)
    std::string shield;        // shared EquipShield (for Link)
};

class Board {
public:
    void Set(int player, const Want& w) {
        if (player < 0 || player > 3) return;
        std::lock_guard<std::mutex> lk(mu_);
        seats_[static_cast<std::size_t>(player)] = w;
    }
    void Clear(int player) {
        if (player < 0 || player > 3) return;
        std::lock_guard<std::mutex> lk(mu_);
        seats_[static_cast<std::size_t>(player)] = {};
    }
    std::array<Want, 4> Snapshot() const {
        std::lock_guard<std::mutex> lk(mu_);
        return seats_;
    }

private:
    mutable std::mutex mu_;
    std::array<Want, 4> seats_{};
};

inline Board& TheBoard() {
    static Board b;
    return b;
}

struct SlotState {
    bool readable = false;
    bool empty = true;
    std::string name;
};

// Reads an EquipmentUser hand slot (`armor == false`, index 0..7) or armor link (`armor == true`, index 0..12).
inline SlotState ReadSlot(const ReadFn& read, std::uint64_t eu, std::uint32_t index, bool armor) {
    SlotState s;
    if (!read || eu == 0) return s;
    const std::uint64_t link = eu + (armor ? addr::kArmorLinks : addr::kEquipSlots) + addr::kEquipSlotStride * index;
    std::uint32_t id = 0;
    if (!read(link + addr::kEquipSlotId, &id, 4)) return s;
    s.readable = true;
    if (id == 0xFFFFFFFFu) {
        s.empty = true;
        return s;
    }
    s.empty = false;
    std::uint64_t holder = 0, piece = 0, name_ptr = 0;
    if (!read(link + addr::kEquipSlotHolder, &holder, 8) || holder == 0) return s;
    if (!read(holder + addr::kHolderActor, &piece, 8) || piece == 0) return s;
    std::uint32_t st = 0;
    if (!read(piece + addr::kActorState, &st, 4) || st != addr::kStatePresent) return s;
    if (!read(piece + addr::kActorName, &name_ptr, 8) || name_ptr == 0) return s;
    std::array<char, 64> buf{};
    if (!read(name_ptr, buf.data(), buf.size() - 1)) return s;
    s.name.assign(buf.data(), strnlen(buf.data(), buf.size()));
    return s;
}

enum class Action : std::uint8_t { none, equip, unequip_armor };

struct Plan {
    Action action = Action::none;
    std::uint32_t equip_kind = 0;   // 0 sword, 6 shield, 7 mask, 8 tunic, 9 boots
    std::uint32_t armor_index = 0;  // 0 mask, 1 tunic, 2 boots (for kUnequipArmor)
    std::string name;               // actor name for kEquip
};

// Pure decision helper: given current EquipmentUser slot state and desired name, decides whether to equip/unequip.
// `can_unequip` (when non-null) ensures we never unequip unrelated pieces sharing the same armor link (e.g. Lens of
// Truth `Armor_*_GlassTruth` on head link 0) or still-spawning pieces with an unreadable name.
inline Plan DecideArmor(const SlotState& cur, std::uint32_t equip_kind, std::uint32_t armor_index,
                        const std::string& want, bool allow_unequip,
                        bool (*can_unequip)(std::string_view) = nullptr) {
    Plan p;
    if (!cur.readable) return p;
    if (want.empty()) {
        if (allow_unequip && !cur.empty && (can_unequip == nullptr || (!cur.name.empty() && can_unequip(cur.name)))) {
            p.action = Action::unequip_armor;
            p.equip_kind = equip_kind;
            p.armor_index = armor_index;
        }
        return p;
    }
    if (!cur.empty && cur.name == want) return p;
    // If a piece is present but its name isn't readable yet (still spawning), wait before re-asking.
    if (!cur.empty && cur.name.empty()) return p;
    // Never overwrite an active Lens of Truth on head link 0 with a mask.
    if (armor_index == 0 && !cur.empty && IsGlassTruth(cur.name)) return p;
    p.action = Action::equip;
    p.equip_kind = equip_kind;
    p.armor_index = armor_index;
    p.name = want;
    return p;
}

// CoopCallers runner (sead::MainThread, order 56): executes at most one equip/unequip per cooldown interval.
class Runner {
public:
    static constexpr std::uint64_t kCooldownMs = 150;
    static constexpr std::uint64_t kQuietMs = 400;
    static constexpr std::size_t kScratchSize = 128;   // [0..7]=char* ptr (SafeString cell), [8..127]=NUL-terminated name

    explicit Runner(bool on = AllowedFrom()) : on_(on) {}

    std::optional<CoopPuppet::Call> Step(std::uint64_t main_base, std::uint64_t now_ms,
                                         const std::array<Want, 4>& seats, const ReadFn& read, const WriteFn& write,
                                         bool after_call, std::uint64_t call_result, std::string* log_out = nullptr) {
        if (!on_ || main_base == 0 || !read || !write) return std::nullopt;
        if (after_call) {
            if (allocating_) {
                allocating_ = false;
                if (call_result != 0) scratch_ = call_result;
                else alloc_failed_ = true;
            } else {
                next_check_ms_ = now_ms + kCooldownMs;
            }
            return std::nullopt;
        }
        if (alloc_failed_ || now_ms < next_check_ms_) return std::nullopt;

        bool any_seat = false;
        // Rotate after a call so a busy or unavailable slot cannot starve the other player.
        for (std::size_t n = 0; n < seats.size(); n++) {
            const std::size_t i = (start_ + n) % seats.size();
            const Want& w = seats[i];
            if (w.actor == 0) continue;
            std::uint32_t ast = 0;
            if (!read(w.actor + addr::kActorState, &ast, 4) || ast != addr::kStatePresent) continue;
            std::uint64_t parts = 0, eu = 0;
            if (!read(w.actor + addr::kActorParts, &parts, 8) || parts == 0) continue;
            if (!read(parts + addr::kPartsEquipmentUser, &eu, 8) || eu == 0) continue;
            any_seat = true;

            Plan plan;
            // P1 retains the native mask and boot removal path, even during a missing flag read.
            // 1. Boots (B091: Iron Boots / Hover Boots — adult own boots; kid strips any inherited boots).
            {
                const std::string want_boots = (w.adult && ValidBoots(w.boots)) ? w.boots : std::string{};
                const SlotState cur = ReadSlot(read, eu, 2, true);
                plan = DecideArmor(cur, 9, 2, want_boots, i != 0, &ValidBoots);
            }
            // 2. Tunic (Goron Tunic fire immunity / Zora Tunic water breathing / Kokiri Normal — adult shared EquipArmor).
            if (plan.action == Action::none && w.adult && ValidTunic(w.tunic)) {
                const SlotState cur = ReadSlot(read, eu, 1, true);
                plan = DecideArmor(cur, 8, 1, w.tunic, false);
            }
            // 3. Masks (Bunny Hood speed, etc. — kid own mask; adult strips masks ONLY, never Lens of Truth!).
            if (plan.action == Action::none) {
                const std::string want_mask = (!w.adult && ValidMask(w.mask)) ? w.mask : std::string{};
                const SlotState cur = ReadSlot(read, eu, 0, true);
                plan = DecideArmor(cur, 7, 0, want_mask, i != 0, &ValidMask);
            }
            // 3b. Gauntlets (Silver / Golden Gauntlets — adult armor link 3, kind 10) & Goron's Bracelet (child
            //     accessory link 9, kind 14, so both Saria's wrist and Link P2 show it live without scene reload).
            if (plan.action == Action::none && w.adult && ValidGauntlet(w.hand)) {
                const SlotState cur = ReadSlot(read, eu, 3, true);
                plan = DecideArmor(cur, 10, 3, w.hand, false);
            }
            if (plan.action == Action::none && !w.adult && w.has_bracelet) {
                const SlotState cur = ReadSlot(read, eu, 9, true);
                plan = DecideArmor(cur, 14, 9, "Armor_Child_Gauntlet_Goron", false);
            }
            // 4. Link, including player 1: Sword (hand slot 0, kind 0) and Shield (hand slot 4, kind 6).
            if (plan.action == Action::none && !w.is_saria) {
                if (ValidSword(w.sword)) {
                    const SlotState cur = ReadSlot(read, eu, 0, false);
                    if (cur.readable && (cur.empty || (ValidSword(cur.name) && cur.name != w.sword)))
                        plan = {Action::equip, 0, 0, w.sword};
                }
                if (plan.action == Action::none && ValidShield(w.shield)) {
                    const SlotState cur = ReadSlot(read, eu, 4, false);
                    if (cur.readable && (cur.empty || (ValidShield(cur.name) && cur.name != w.shield)))
                        plan = {Action::equip, 6, 0, w.shield};
                }
            }

            if (plan.action == Action::none) continue;
            start_ = (i + 1) % seats.size();

            if (plan.action == Action::unequip_armor) {
                if (log_out)
                    *log_out = "armor sync: player " + std::to_string(i + 1) + " unequip armor link " +
                               std::to_string(plan.armor_index);
                CoopPuppet::Call c;
                c.function = main_base + addr::kUnequipArmor;
                c.x[0] = eu;
                c.x[1] = plan.armor_index;
                c.x[2] = 0;
                return c;
            }
            // Action::equip — ensure guest scratch buffer exists.
            if (scratch_ == 0) {
                allocating_ = true;
                CoopPuppet::Call c;
                c.function = main_base + addr::kMalloc;
                c.x[0] = kScratchSize;
                return c;
            }
            const std::uint64_t cell = scratch_;
            const std::uint64_t text = scratch_ + 8;
            std::array<char, kScratchSize - 8> buf{};
            if (plan.name.size() >= buf.size()) continue;
            std::memcpy(buf.data(), plan.name.data(), plan.name.size());
            if (!write(text, buf.data(), buf.size()) || !write(cell, &text, sizeof text)) continue;
            if (log_out)
                *log_out = "armor sync: player " + std::to_string(i + 1) + " equip '" + plan.name + "' (kind " +
                           std::to_string(plan.equip_kind) + ")";
            CoopPuppet::Call c;
            c.function = main_base + addr::kEquip;
            c.x[0] = eu;
            c.x[1] = plan.equip_kind;
            c.x[2] = cell;
            c.x[3] = 2;   // worn put away (same as GameData equip sync)
            c.x[4] = 0xFFFFFFFFu;
            c.x[5] = 1;
            c.x[6] = 0;
            return c;
        }

        next_check_ms_ = now_ms + (any_seat ? kQuietMs : kCooldownMs);
        return std::nullopt;
    }

private:
    std::size_t start_ = 0;
    bool on_ = true;
    bool allocating_ = false;
    bool alloc_failed_ = false;
    std::uint64_t scratch_ = 0;
    std::uint64_t next_check_ms_ = 0;
};

inline Runner& TheRunner() {
    static Runner r;
    return r;
}

}  // namespace CoopLocalArmorSync
