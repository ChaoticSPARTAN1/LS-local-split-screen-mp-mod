// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include "coop/protocol/codec.hpp"

namespace CoopLocalHud {
// Only resolve a real assigned bottle. A stale contents flag can survive
// invalidation, so a missing validity bit must leave the generic icon.
template <class FlagReader>
std::string BottleIcon(std::uint32_t slot, FlagReader& flags) {
    using coop::protocol::flag_hash;
    for (const char* name : {"BottleA", "BottleB", "BottleC", "BottleD", "BottleE"}) {
        if (slot != flag_hash(name)) continue;
        const auto path = std::string("PlayerStatus.AssignableItem.BottleInfo.") + name;
        if (!flags.get_bool(flag_hash(path + ".IsValid")).value_or(false)) break;
        const auto value = flags.get_enum(flag_hash(path + ".BottleItem"));
        if (!value) break;
        if (*value == flag_hash("MaxMilk")) return "Item_Bottle_Milk";
        for (const char* item : {"RedPotion", "GreenPotion", "BluePotion", "BlueFire", "Fish", "Letter",
                                 "BigPoe", "Poe", "Bug", "Fairy", "HalfMilk"})
            if (*value == flag_hash(item)) return std::string("Item_Bottle_") + item;
        break;
    }
    return "Item_Bottle";
}
}  // namespace CoopLocalHud
