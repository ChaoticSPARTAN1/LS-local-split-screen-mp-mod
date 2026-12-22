// SPDX-License-Identifier: GPL-3.0-or-later
// Local split's own sword and shield take-off (coop_unequip.h), part two: a player whose sword is off cannot swing it,
// a player whose shield is off cannot raise it. Credit: ChaoticSPARTAN1.
//
// Batch 5 only hid the piece; the hidden sword still swung and hit (review B3). The game keeps ONE worn sword for the
// save, so the module cannot take it out of one Player's hands. What it can do is keep that player's sword and shield
// buttons from reaching their Link. The buttons are named in the emulator's own bits (Switch nn::hid::NpadButton, a
// known layout: A 0, B 1, X 2, Y 3, L-stick 4, R-stick 5, L 6, R 7, ZL 8, ZR 9, Plus 10, Minus 11, Left 12, Up 13,
// Right 14, Down 15); the Gate below holds one such mask per seat. Where it acts (rc2-masks-unequip: module only, no
// game build):
//   - player 1: hos_coop_pad (the emulator's npad_states, Npad No.1, before the game gets it);
//   - players 2 to 4: at their own Link's pad read (patch 0024's hos_coop_local_ctl, LinkButtons site), which reads a
//     copy of that player's controller with the game's bits for those buttons cleared (coop_unequip_pad.h; the game's
//     bits are read from the game itself, from each player's own presses). Kit patch 0118 is NOT needed any more.
//
// Which buttons:
//   sword   B. The game's own HUD shows the sword on B (Coop-v3/rounds/b5/kid-mask-NOT-SHOWN-play.png, player 2's
//           half: the sword icon on B) [seen].
//   shield  R by default [guess: Ocarina of Time's shield button; never read from this game]. The Learner below reads
//           it from the game itself: while any player's Link plays a guard animation (its AS command has "Guard" in
//           its name, e.g. Empty_ShieldGuard, CrouchGuard: Player_Child.root.asb [read]), the Npad buttons that player
//           holds are ANDed; once at least 3 separate guards over 20 frames leave exactly one button, that button is the
//           shield's from then on (one log line), whatever the default said. A learned button that is not the default
//           is said loudly: the round's check. A, Plus, Minus and the sword's buttons are never learned.
// Only while it matters: the switch on (LICHII_COOP_UNEQUIP, the master, and LICHII_COOP_UNEQUIP_BLOCK), an extra
// local player in play (coop_unequip.h Book active), the picture split (no pause, menu, talk or cutscene: Game::SplitNow,
// so B still closes a menu and answers a talk), and that seat's piece off. Single player and normal co-op: never (no
// extra player, the gate stays closed; the filter returns the buttons as they came after one load).
// Switches (read once):
//   LICHII_COOP_UNEQUIP_BLOCK=0          the buttons are not blocked (batch 5's probe: hidden only)
//   LICHII_COOP_UNEQUIP_SWORD_BUTTONS    Npad buttons of the sword, names or hex (default B)
//   LICHII_COOP_UNEQUIP_SHIELD_BUTTONS   Npad buttons of the shield (default R)
//   LICHII_COOP_UNEQUIP_LEARN=0          the shield's button is never learned (the default or the variable only)
//
// Header only, no game: the module and the tests use it.
#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace CoopUnequipBlock {

inline constexpr int kSeats = 4;   // player 1 and three extra players (coop_unequip.h kSeats)

namespace npad {
inline constexpr std::uint64_t A = 1ull << 0, B = 1ull << 1, X = 1ull << 2, Y = 1ull << 3, LS = 1ull << 4,
                               RS = 1ull << 5, L = 1ull << 6, R = 1ull << 7, ZL = 1ull << 8, ZR = 1ull << 9,
                               Plus = 1ull << 10, Minus = 1ull << 11, Left = 1ull << 12, Up = 1ull << 13,
                               Right = 1ull << 14, Down = 1ull << 15;
inline constexpr std::uint64_t kButtons = 0xffffull;   // the 16 buttons above (the stick directions above them: never)
// Never blocked whatever a variable says: the pause and the map (a player must always reach their own pause menu,
// where the piece is put back on).
inline constexpr std::uint64_t kNever = Plus | Minus;
}  // namespace npad

// "B", "R,ZL", "B|Y", "0x80", "none": the Npad bits named; nullopt for a word that is not a button (the default stays).
inline std::optional<std::uint64_t> ButtonsFrom(std::string_view text) {
    static constexpr std::array<std::pair<std::string_view, std::uint64_t>, 16> kNames{{
        {"A", npad::A},   {"B", npad::B},       {"X", npad::X},         {"Y", npad::Y},     {"LS", npad::LS},
        {"RS", npad::RS}, {"L", npad::L},       {"R", npad::R},         {"ZL", npad::ZL},   {"ZR", npad::ZR},
        {"PLUS", npad::Plus}, {"MINUS", npad::Minus}, {"LEFT", npad::Left}, {"UP", npad::Up}, {"RIGHT", npad::Right},
        {"DOWN", npad::Down},
    }};
    if (text == "none" || text == "0") return std::uint64_t{0};
    if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        std::uint64_t v = 0;
        for (const char c : text.substr(2)) {
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0 || v > 0xfffull) return std::nullopt;
            v = v * 16 + static_cast<std::uint64_t>(d);
        }
        return v & npad::kButtons & ~npad::kNever;
    }
    std::uint64_t out = 0;
    std::size_t at = 0;
    while (at <= text.size()) {
        std::size_t end = text.find_first_of(",|+ ", at);
        if (end == std::string_view::npos) end = text.size();
        const std::string_view word = text.substr(at, end - at);
        if (!word.empty()) {
            std::string up(word);
            for (char& c : up) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
            bool found = false;
            for (const auto& [name, bit] : kNames)
                if (up == name) out |= bit, found = true;
            if (!found) return std::nullopt;
        }
        at = end + 1;
    }
    return out & ~npad::kNever;
}
inline std::string NamesOf(std::uint64_t bits) {
    static constexpr std::array<std::string_view, 16> kNames{"A",  "B",  "X",    "Y",     "LS",   "RS", "L",     "R",
                                                             "ZL", "ZR", "Plus", "Minus", "Left", "Up", "Right", "Down"};
    std::string out;
    for (int i = 0; i < 16; ++i)
        if ((bits >> i) & 1u) out += (out.empty() ? "" : "+") + std::string(kNames[static_cast<std::size_t>(i)]);
    return out.empty() ? "none" : out;
}

struct Switches {
    bool on = true;                     // LICHII_COOP_UNEQUIP_BLOCK (the master is LICHII_COOP_UNEQUIP)
    std::uint64_t sword = npad::B;      // LICHII_COOP_UNEQUIP_SWORD_BUTTONS
    std::uint64_t shield = npad::ZL;    // LICHII_COOP_UNEQUIP_SHIELD_BUTTONS (ZL = Guard in OoT Switch; R = QuickSelect)
    bool shield_set = false;            // (the variable named it: the learner only reports, never overrides)
    bool learn = true;                  // LICHII_COOP_UNEQUIP_LEARN
    static Switches From(const char* on, const char* sword, const char* shield, const char* learn) {
        Switches s;
        if (on != nullptr) s.on = !(std::string_view(on) == "0" || std::string_view(on) == "off");
        if (sword != nullptr)
            if (const auto b = ButtonsFrom(sword)) s.sword = *b;
        if (shield != nullptr)
            if (const auto b = ButtonsFrom(shield)) s.shield = *b, s.shield_set = true;
        if (learn != nullptr) s.learn = !(std::string_view(learn) == "0" || std::string_view(learn) == "off");
        return s;
    }
    static Switches FromEnv() {
        return From(std::getenv("LICHII_COOP_UNEQUIP_BLOCK"), std::getenv("LICHII_COOP_UNEQUIP_SWORD_BUTTONS"),
                    std::getenv("LICHII_COOP_UNEQUIP_SHIELD_BUTTONS"), std::getenv("LICHII_COOP_UNEQUIP_LEARN"));
    }
    bool operator==(const Switches&) const = default;
};

// Whether an AS command name is a guard (the shield raised): "Guard" in it, any case.
constexpr bool IsGuard(std::string_view anim) {
    for (std::size_t i = 0; i + 5 <= anim.size(); ++i) {
        const auto lower = [](char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); };
        if (lower(anim[i]) == 'g' && lower(anim[i + 1]) == 'u' && lower(anim[i + 2]) == 'a' && lower(anim[i + 3]) == 'r' &&
            lower(anim[i + 4]) == 'd')
            return true;
    }
    return false;
}

// The shield's button, read from the game (calc thread only).
class Learner {
public:
    static constexpr int kGuards = 3;     // separate guards needed
    static constexpr int kFrames = 20;    // guard frames needed
    // Never the shield's, whatever is held through the guards (review should-fix 1): A (talk, doors, climbing: a
    // wrong learn would take it from a player whose shield is off) and the sword's buttons (the caller adds them).
    static constexpr std::uint64_t kNeverLearned = npad::A | npad::kNever;
    // One frame of one player: whether their Link guards now and the Npad buttons they hold (as the pad gives them,
    // before any block); `sword`: the sword's buttons, never learned as the shield's either. Returns the button when
    // it was learned THIS frame.
    std::optional<std::uint64_t> See(int seat, bool guarding, std::uint64_t held, std::uint64_t sword = npad::B) {
        if (seat < 0 || seat >= kSeats) return std::nullopt;
        bool& was = guarding_[static_cast<std::size_t>(seat)];
        if (!guarding) {
            was = false;
            return std::nullopt;
        }
        if (!was) ++guards_;
        was = true;
        ++frames_;
        and_ &= held & npad::kButtons & ~kNeverLearned & ~sword;
        if (and_ == 0) {   // (no one button held through every guard: start again; a guard without a button, a
            ++resets_;     // jump-guard, a pad read a frame off)
            and_ = ~0ull, guards_ = 0, frames_ = 0;
            return std::nullopt;
        }
        if (!learned_ && guards_ >= kGuards && frames_ >= kFrames && std::popcount(and_) == 1) {
            learned_ = and_;
            return learned_;
        }
        return std::nullopt;
    }
    std::optional<std::uint64_t> Learned() const { return learned_; }
    int Resets() const { return resets_; }

private:
    std::array<bool, kSeats> guarding_{};
    std::uint64_t and_ = ~0ull;
    int guards_ = 0, frames_ = 0, resets_ = 0;
    std::optional<std::uint64_t> learned_;
};

// The buttons the shield is blocked with: the variable's if it named some, else the learned one, else the default.
inline std::uint64_t ShieldButtons(const Switches& sw, const std::optional<std::uint64_t>& learned) {
    if (sw.shield_set || !sw.learn || !learned) return sw.shield;
    return *learned;
}

// The filter itself (the emulator's input thread, several times a frame): the seat's buttons with the bits of the
// pieces it has off cleared, while the gate is open. Lock-free: the calc thread publishes one word per seat.
class Gate {
public:
    // Calc thread, each frame. `open`: the switch on, the book active (an extra local player in play) and the picture
    // split now. `sword_off` / `shield_off` per seat; `sword` / `shield` the buttons.
    void Set(bool open, const std::array<bool, kSeats>& sword_off, const std::array<bool, kSeats>& shield_off,
             std::uint64_t sword, std::uint64_t shield) {
        for (int k = 0; k < kSeats; ++k) {
            std::uint64_t mask = 0;
            if (open) {
                if (sword_off[static_cast<std::size_t>(k)]) mask |= sword;
                if (shield_off[static_cast<std::size_t>(k)]) mask |= shield;
            }
            mask &= npad::kButtons & ~npad::kNever;
            masks_[static_cast<std::size_t>(k)].store(mask, std::memory_order_relaxed);
        }
    }
    // Any thread. `seat` 0 player 1, 1 to 3 the extra players (Npad No.2 to No.4).
    std::uint64_t Filter(int seat, std::uint64_t buttons) {
        if (seat < 0 || seat >= kSeats) return buttons;
        const std::uint64_t mask = masks_[static_cast<std::size_t>(seat)].load(std::memory_order_relaxed);
        raw_[static_cast<std::size_t>(seat)].store(buttons, std::memory_order_relaxed);
        if (mask == 0) return buttons;
        if ((buttons & mask) != 0) blocked_[static_cast<std::size_t>(seat)].fetch_add(1, std::memory_order_relaxed);
        return buttons & ~mask;
    }
    std::uint64_t Mask(int seat) const {
        return seat >= 0 && seat < kSeats ? masks_[static_cast<std::size_t>(seat)].load(std::memory_order_relaxed) : 0;
    }
    // The buttons the seat's pad last brought (before the block): the learner's, player 1's (the others read their
    // own pad, Game::ReadPad).
    std::uint64_t Raw(int seat) const {
        return seat >= 0 && seat < kSeats ? raw_[static_cast<std::size_t>(seat)].load(std::memory_order_relaxed) : 0;
    }
    // Reads that had a blocked button held (debug: proof that the block acted).
    std::uint64_t Blocked(int seat) const {
        return seat >= 0 && seat < kSeats ? blocked_[static_cast<std::size_t>(seat)].load(std::memory_order_relaxed) : 0;
    }

private:
    std::array<std::atomic<std::uint64_t>, kSeats> masks_{};
    std::array<std::atomic<std::uint64_t>, kSeats> raw_{};
    std::array<std::atomic<std::uint64_t>, kSeats> blocked_{};
};

inline Gate& TheGate() {
    static Gate g;
    return g;
}
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

}  // namespace CoopUnequipBlock
