// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op from the menu (Multiplayer -> Local co-op), no environment variables: the saved settings and the
// "press A to join" rule. Plain logic, no game and no threads: coop_local_menu.h runs it live, the tests run it here.
//
// Settings (coop-options.ini, written by the Multiplayer tab, read again at the next start):
//   local_coop   = on | off       (off, the default: the game as today)
//   local_split  = side | stacked (side, the default: ChaoticSPARTAN1 2026-11-15)
//   local_hearts = own | shared   (own, the default: player 2 has their own hearts)
//
// Joining. While the watch is armed, the first A press on a controller that is not player 1's and that no seat holds
// makes that controller player 2's. Player 1's controllers are found when the watch is armed:
//   - Menu: every controller used in the last kRecentMs (player 1 just moved through the menu with it and pressed A on
//     the row). With the keyboard and mouse, none: then any controller's A joins.
//   - Boot (local_coop = on): the controller used last before play began (the one that chose the file).
// An A that is already held when a controller is first seen, or when the watch is armed, does not count: it must be
// let go and pressed again (so the press that armed the watch never joins).
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_layout.h"

namespace CoopLocalJoin {

inline constexpr std::uint64_t kButtonA = 1ull << 0;   // Switch NpadButton A (hos_coop_pad_read's bits)
inline constexpr std::int64_t kRecentMs = 1500;
inline constexpr std::int32_t kStickUsed = 12000;       // about a third of the way (as CoopLocalGame::BindFirstPad)

using Split = CoopLocalLayout::Split;
enum class Hearts : std::uint8_t { Own = 0, Shared = 1 };

struct Settings {
    bool on = false;
    Split split = Split::Side;
    Hearts hearts = Hearts::Own;
    bool operator==(const Settings&) const = default;
};

namespace detail {
inline std::string Low(std::string_view s) {
    std::string out;
    for (const char c : s) {
        if (c == ' ' || c == '\t' || c == '-' || c == '_') continue;
        out += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    }
    return out;
}
}  // namespace detail

// The words of the settings (also as environment values). Case, spaces, '-' and '_' do not count; anything else: none.
inline std::optional<bool> OnWord(std::string_view s) {
    const std::string w = detail::Low(s);
    if (w == "on" || w == "1" || w == "yes" || w == "true") return true;
    if (w == "off" || w == "0" || w == "no" || w == "false") return false;
    return std::nullopt;
}
inline std::optional<Split> SplitWord(std::string_view s) {
    const std::string w = detail::Low(s);
    if (w == "side" || w == "sidebyside") return Split::Side;
    if (w == "stacked" || w == "topandbottom" || w == "top") return Split::Stacked;
    return std::nullopt;
}
inline std::optional<Hearts> HeartsWord(std::string_view s) {
    const std::string w = detail::Low(s);
    if (w == "own" || w == "ownhearts") return Hearts::Own;
    if (w == "shared" || w == "sharedhearts") return Hearts::Shared;
    return std::nullopt;
}
inline const char* Word(Split split) { return split == Split::Stacked ? "stacked" : "side"; }
inline const char* Word(Hearts hearts) { return hearts == Hearts::Shared ? "shared" : "own"; }

// What the environment says over the saved settings (launch scripts and tests keep working).
struct Env {
    std::optional<int> auto_slot;   // LICHII_COOP_LOCAL=<controller>: today's start without the menu
    bool forced_off = false;        // LICHII_COOP_LOCAL=0 / off: no join at the start, whatever is saved
    std::optional<Split> split;     // LICHII_COOP_LOCAL_SPLIT
    std::optional<Hearts> hearts;   // LICHII_COOP_LOCAL_HEARTS
};
// From the variables' values (null: not set).
inline Env ReadEnv(const char* local, const char* split, const char* hearts) {
    Env e;
    if (local && *local) {
        const std::string v = detail::Low(local);
        const bool digits = !v.empty() && std::all_of(v.begin(), v.end(), [](char c) { return c >= '0' && c <= '9'; });
        if (digits && v.size() <= 3 && std::stoi(v) >= 1) e.auto_slot = std::stoi(v);
        else if (OnWord(v) == false) e.forced_off = true;
    }
    if (split) e.split = SplitWord(split);
    if (hearts) e.hearts = HeartsWord(hearts);
    return e;
}
// The settings that count: the saved ones, with the environment over them.
inline Settings Effective(const Settings& saved, const Env& env) {
    Settings s = saved;
    if (env.split) s.split = *env.split;
    if (env.hearts) s.hearts = *env.hearts;
    return s;
}
// Whether the start of play arms the watch by itself (local_coop = on, and no variable said otherwise).
inline bool ArmAtBoot(const Settings& saved, const Env& env) { return saved.on && !env.forced_off && !env.auto_slot; }

// One controller as sampled now.
struct Pad {
    int slot = 0;                // place in SDL's list, from 1
    std::uint32_t serial = 0;    // its opening (0: none)
    std::string name;
    int npad = 0;                // 0: player 1's merged pad, 1 to 3: a seat holds it, 4: parked (coop_local_bind.h)
    std::uint64_t buttons = 0;   // NpadButton bits
    std::int32_t stick[4] = {};
    bool Used() const {
        if (buttons != 0) return true;
        for (const std::int32_t v : stick)
            if (v > kStickUsed || v < -kStickUsed) return true;
        return false;
    }
    bool A() const { return (buttons & kButtonA) != 0; }
};

enum class Rule : std::uint8_t { Recent, Last };

class Watch {
public:
    bool Armed() const { return armed_; }
    const std::vector<std::uint32_t>& Owners() const { return owners_; }
    std::optional<std::uint32_t> PrimaryOwner() const {
        if (!owners_.empty()) return owners_.front();
        return std::nullopt;
    }
    void SetKbmActive(bool active) { kbm_active_ = active; }
    bool KbmActive() const { return kbm_active_; }

    // Armed from the menu (Recent) or at the start of play (Last). Player 1's controllers are taken from what was
    // sampled before now.
    void Arm(std::int64_t now_ms, Rule rule) {
        armed_ = true;
        armed_rule_ = rule;
        owners_.clear();
        owner_names_.clear();
        owner_slots_.clear();
        const auto add_owner = [&](const Seen& s) {
            if (std::find(owners_.begin(), owners_.end(), s.serial) == owners_.end()) owners_.push_back(s.serial);
            if (!s.name.empty() && std::find(owner_names_.begin(), owner_names_.end(), s.name) == owner_names_.end())
                owner_names_.push_back(s.name);
            if (s.slot > 0 && std::find(owner_slots_.begin(), owner_slots_.end(), s.slot) == owner_slots_.end())
                owner_slots_.push_back(s.slot);
        };
        if (rule == Rule::Recent) {
            for (const Seen& s : seen_)
                if (s.used_ms && now_ms - *s.used_ms <= kRecentMs) add_owner(s);
        } else {
            const Seen* last = nullptr;
            for (const Seen& s : seen_)
                if (s.used_ms && (!last || *s.used_ms > *last->used_ms)) last = &s;
            if (last) add_owner(*last);
            // At boot with a sole connected controller and no KBM activity, never let that sole pad be stolen for P2.
            if (owners_.empty() && protect_reconnect_ && !kbm_active_ && seen_.size() == 1) add_owner(seen_.front());
        }
        for (Seen& s : seen_) s.need_release = s.a;   // (the A that armed it never joins)
    }
    // Re-arm after a transient Start() refusal (e.g. scene loading) without losing Player 1's owner protection.
    void ReArmKeepOwners() {
        armed_ = true;
        for (Seen& s : seen_) s.need_release = s.a;
    }
    void Disarm() {
        armed_ = false;
        owners_.clear();
        owner_names_.clear();
        owner_slots_.clear();
    }
    void SetProtectReconnect(bool on) { protect_reconnect_ = on; }

    // One sample of every controller (any rate; from more than one place is fine). While armed: the controller
    // to join, at most once (the watch is then disarmed); `allowed` false: watch only (not in play), nothing joins.
    std::optional<Pad> Step(std::int64_t now_ms, const std::vector<Pad>& pads, bool allowed = true) {
        std::optional<Pad> join;
        // (a controller that went away is forgotten; one that comes back is a new opening)
        seen_.erase(std::remove_if(seen_.begin(), seen_.end(),
                                   [&](const Seen& s) {
                                       return std::none_of(pads.begin(), pads.end(),
                                                           [&](const Pad& p) { return p.serial == s.serial; });
                                   }),
                    seen_.end());
        // If player 1's own pad disconnected and reconnected with a new serial while armed (works in 1-pad and 2-pad
        // setups), re-seed owners_ when a freshly arrived pad matches a disconnected owner's name or slot (off: _JOIN_PROTECT=0).
        if (armed_ && protect_reconnect_ && !owners_.empty()) {
            const bool any_owner_present = std::any_of(owners_.begin(), owners_.end(), [&](std::uint32_t ser) {
                return std::any_of(pads.begin(), pads.end(), [&](const Pad& p) { return p.serial == ser; });
            });
            if (!any_owner_present) {
                for (const Pad& p : pads) {
                    if (p.serial == 0 || p.npad != 0) continue;
                    const bool is_new = std::none_of(seen_.begin(), seen_.end(),
                                                     [&](const Seen& s) { return s.serial == p.serial; });
                    const bool name_match = !p.name.empty() &&
                                            std::find(owner_names_.begin(), owner_names_.end(), p.name) != owner_names_.end();
                    const bool slot_match = p.slot > 0 &&
                                            std::find(owner_slots_.begin(), owner_slots_.end(), p.slot) != owner_slots_.end();
                    if (is_new && (name_match || slot_match || (pads.size() == 1 && !kbm_active_))) {
                        owners_ = {p.serial};
                        if (!p.name.empty() &&
                            std::find(owner_names_.begin(), owner_names_.end(), p.name) == owner_names_.end())
                            owner_names_.push_back(p.name);
                        if (p.slot > 0 &&
                            std::find(owner_slots_.begin(), owner_slots_.end(), p.slot) == owner_slots_.end())
                            owner_slots_.push_back(p.slot);
                        break;
                    }
                }
            }
        }
        for (const Pad& p : pads) {
            if (p.serial == 0) continue;
            auto it = std::find_if(seen_.begin(), seen_.end(), [&](const Seen& s) { return s.serial == p.serial; });
            const bool first = it == seen_.end();
            if (first) it = seen_.insert(seen_.end(), Seen{p.slot, p.serial, p.name, p.A(), std::nullopt, p.A()});
            // Keep slot & name fresh (fixes Steam Input live controller renames such as #SettingsController_*).
            it->slot = p.slot;
            if (!p.name.empty() && p.name != it->name) {
                it->name = p.name;
                if (std::find(owners_.begin(), owners_.end(), p.serial) != owners_.end() &&
                    std::find(owner_names_.begin(), owner_names_.end(), p.name) == owner_names_.end())
                    owner_names_.push_back(p.name);
            }
            const bool edge = !first && p.A() && !it->a && !it->need_release;
            if (!p.A()) it->need_release = false;
            it->a = p.A();
            if (p.Used()) it->used_ms = now_ms;
            if (!armed_ || !allowed || join || !edge) continue;
            if (p.npad >= 1 && p.npad <= 3) continue;   // a seat's
            if (std::find(owners_.begin(), owners_.end(), p.serial) != owners_.end()) continue;   // player 1's
            // Under boot auto-watch (Rule::Last) with no KBM activity, never assign the sole connected pad to P2;
            // latch it as P1's pad instead and wait for a second controller.
            if (protect_reconnect_ && armed_rule_ == Rule::Last && !kbm_active_ && owners_.empty() && pads.size() == 1) {
                owners_.push_back(p.serial);
                if (!p.name.empty()) owner_names_.push_back(p.name);
                if (p.slot > 0) owner_slots_.push_back(p.slot);
                continue;
            }
            join = p;
        }
        if (join) Disarm();
        return join;
    }

private:
    static bool ProtectFromEnv() {
        const char* v = std::getenv("LICHII_COOP_LOCAL_JOIN_PROTECT");
        return !(v != nullptr && std::strcmp(v, "0") == 0);
    }
    struct Seen {
        int slot = 0;
        std::uint32_t serial = 0;
        std::string name;
        bool a = false;
        std::optional<std::int64_t> used_ms;
        bool need_release = false;
    };
    std::vector<Seen> seen_;
    std::vector<std::uint32_t> owners_;
    std::vector<std::string> owner_names_;
    std::vector<int> owner_slots_;
    bool armed_ = false;
    Rule armed_rule_ = Rule::Recent;
    bool kbm_active_ = false;
    bool protect_reconnect_ = ProtectFromEnv();
};

}  // namespace CoopLocalJoin
