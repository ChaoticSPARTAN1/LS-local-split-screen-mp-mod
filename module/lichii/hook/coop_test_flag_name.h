// SPDX-License-Identifier: GPL-3.0-or-later
// Test commands (rc2-auto-24, ledger B085, credit ChaoticSPARTAN1): the flag a `setflag NAME VALUE` line names.
//
// The ammo capacities (Int struct 0xf80f8077: Rupee, DekuSeed, Bomb, Arrow, DekuStick, DekuNut; docs/items.md "Ammo
// capacity") have no name the game hashes: the struct's own name is not known. So `setflag` (which hashes NAME with
// flag_hash) could never write one, and the round kits gave stock with no room for it: in saa6 the 30 arrows were gone
// again, and no bow or slingshot shot was ever fired (B085). Now NAME may also be:
//   0x418db791            a flag's hash itself (as `setenum` already takes)
//   Capacity.Arrow        a capacity by its member's name (also 0xf80f8077.Arrow, the name game_items.cpp uses)
// Any other NAME is hashed as before. LICHII_COOP_TEST_FLAG_HASH=0: every NAME is hashed as it is (RC2 exactly).
// Test commands only run with LICHII_COOP_TEST_COMMANDS, so a normal launch never gets here.
#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>

namespace CoopTestFlagName {

struct Alias {
    std::string_view member;
    std::uint32_t hash;
};
// (the hashes of coop/host/src/game_items.cpp kCap*)
inline constexpr std::array<Alias, 6> kCapacities{{
    {"Rupee", 0xe0010a50},
    {"DekuSeed", 0xae8cc742},
    {"Bomb", 0xe753508b},
    {"Arrow", 0x418db791},
    {"DekuStick", 0x457616b0},
    {"DekuNut", 0x735b00f7},
}};

inline bool OnFrom(const char* value) {
    if (value == nullptr) return true;
    const std::string_view v(value);
    return !(v == "0" || v == "off" || v == "OFF" || v == "false");
}
inline bool On() {
    static const bool on = OnFrom(std::getenv("LICHII_COOP_TEST_FLAG_HASH"));
    return on;
}

// The hash NAME stands for, or nothing: then the caller hashes NAME as it is (flag_hash).
inline std::optional<std::uint32_t> Resolve(std::string_view name, bool on) {
    if (!on) return std::nullopt;
    if (name.size() > 2 && name.size() <= 10 && name[0] == '0' && (name[1] == 'x' || name[1] == 'X')) {
        std::uint32_t hash = 0;
        const char* end = name.data() + name.size();
        const auto r = std::from_chars(name.data() + 2, end, hash, 16);
        if (r.ec == std::errc() && r.ptr == end && hash != 0) return hash;
        return std::nullopt;
    }
    for (const std::string_view prefix : {std::string_view("Capacity."), std::string_view("0xf80f8077.")}) {
        if (name.substr(0, prefix.size()) != prefix) continue;
        const std::string_view member = name.substr(prefix.size());
        for (const Alias& a : kCapacities)
            if (a.member == member) return a.hash;
    }
    return std::nullopt;
}

}  // namespace CoopTestFlagName
