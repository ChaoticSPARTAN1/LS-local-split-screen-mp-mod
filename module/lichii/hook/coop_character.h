// SPDX-License-Identifier: GPL-3.0-or-later
// Who each local player plays as: the character selector's choice (Coop/PLAN-local-splitscreen.md, "Character
// selector"; hookshot/src/coop_charselect.h). Link in a tunic colour, or Saria. The shared API: the selector writes
// it, anything that dresses or draws a player reads it (player 2 as Saria in split screen, the puppets, a HUD).
//
// Seats: 0 is player 1 (the game's own Link); 1 to 3 are the local extra players (CoopLocalGame's player k, the same
// number). Header only, no game and no files, so any part of the module and the tests can use it.
//
// What a reader can count on:
//   - Of(seat) is nothing until that seat has chosen in this run (the selector is off, co-op is off, or the player has
//     not been asked yet): keep your own default then (player 2 as today, the puppets as today).
//   - Once set it stays until the next choice (a later start, or Character in the co-op menu); Version() goes up with
//     every change, so a reader on another thread may compare it instead of comparing picks.
//   - Picking(seat) is true while that seat's player has the selector open: its Link should not read its pad (the
//     split-screen pad router gives it the idle controller then).
//   - Every function is thread-safe (one mutex; nothing in here calls out).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace CoopCharacter {

enum class Character : std::uint8_t { link = 0, saria = 1 };

inline constexpr int kMostSeats = 4;   // player 1 and up to three local extra players

// The Link tunic colours offered, in the selector's order: the game's own green first, then the puppet pack's
// presets (tools/puppet_pack/tunic.py; coop-options.ini `color` takes the same names, CoopColors::Parse).
inline constexpr std::array<std::string_view, 10> kTunics{"green", "red",    "orange", "yellow", "cyan",
                                                          "blue",  "purple", "pink",   "white",  "black"};

// The index of a tunic name in kTunics (case does not matter); nothing for any other text.
inline std::optional<std::size_t> TunicIndex(std::string_view name) {
    for (std::size_t i = 0; i < kTunics.size(); ++i) {
        const std::string_view t = kTunics[i];
        if (t.size() != name.size()) continue;
        bool same = true;
        for (std::size_t c = 0; c < t.size() && same; ++c) {
            char n = name[c];
            if (n >= 'A' && n <= 'Z') n = static_cast<char>(n - 'A' + 'a');
            same = n == t[c];
        }
        if (same) return i;
    }
    return std::nullopt;
}

// Saria's outfit (the Local co-op page's row "Saria outfit", coop_saria_outfit.h): her own clothes in the colour of
// the tunic her player wears (match, the default: as before the row), or always one of her three. Ours only: her own
// outfit in green, Goron red and Zora blue (tools/puppet_pack/saria.py OUTFITS). Credit: ChaoticSPARTAN1.
enum class Outfit : std::uint8_t { match = 0, green = 1, goron = 2, zora = 3 };
inline constexpr std::array<Outfit, 4> kOutfits{Outfit::match, Outfit::green, Outfit::goron, Outfit::zora};
// The settings word: "auto", "green", "goron", "zora".
constexpr std::string_view OutfitWord(Outfit o) {
    switch (o) {
    case Outfit::green: return "green";
    case Outfit::goron: return "goron";
    case Outfit::zora: return "zora";
    case Outfit::match: break;
    }
    return "auto";
}
// An outfit from its word (case does not matter; also "match", "kokiri", "red", "blue"); nothing for any other text.
inline std::optional<Outfit> OutfitFrom(std::string_view word) {
    std::string w(word);
    for (char& ch : w) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    if (w == "auto" || w == "match") return Outfit::match;
    if (w == "green" || w == "kokiri") return Outfit::green;
    if (w == "goron" || w == "red") return Outfit::goron;
    if (w == "zora" || w == "blue") return Outfit::zora;
    return std::nullopt;
}

struct Pick {
    Character character = Character::link;
    // A kTunics name. Kept for Saria too, so switching back to Link keeps the colour.
    std::string tunic = "green";
    // Saria's outfit; nothing for Link. A seat's stored pick has the seat's row outfit (Set, SetOutfit).
    Outfit outfit = Outfit::match;
    bool operator==(const Pick&) const = default;
};

inline const char* Name(Character c) { return c == Character::saria ? "Saria" : "Link"; }

// The settings text of a pick: "link green", "saria" (Saria's tunic is left out; her outfit follows only when it is
// not match: "saria goron". The plain word stays "saria", so older saves and the round guard read it as before).
inline std::string Text(const Pick& p) {
    if (p.character != Character::saria) return "link " + p.tunic;
    return p.outfit == Outfit::match ? std::string("saria") : "saria " + std::string(OutfitWord(p.outfit));
}

// A pick from its text ("link blue", "Link", "saria", "saria goron"; spaces, tabs and ':' between the words). Link
// without a known colour is Link in green; Saria without a known outfit word matches the tunic. Nothing for any other
// text.
inline std::optional<Pick> Parse(std::string_view text) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == ':' || c == '\r' || c == '\n'; };
    std::size_t a = 0;
    while (a < text.size() && space(text[a])) ++a;
    std::size_t b = a;
    while (b < text.size() && !space(text[b])) ++b;
    std::size_t c = b;
    while (c < text.size() && space(text[c])) ++c;
    std::size_t d = c;
    while (d < text.size() && !space(text[d])) ++d;
    std::string word(text.substr(a, b - a));
    for (char& ch : word) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    Pick p;
    if (word == "saria") {
        p.character = Character::saria;
        p.outfit = OutfitFrom(text.substr(c, d - c)).value_or(Outfit::match);
        return p;
    }
    if (word != "link") return std::nullopt;
    if (const auto i = TunicIndex(text.substr(c, d - c))) p.tunic = std::string(kTunics[*i]);
    return p;
}

// For a later network use (not sent yet): the pick as one PLAYER_LOOK part (docs/protocol.md "Looks"), a part number
// no look part uses (CoopLook's are 0 to 16, and an older game passes unknown numbers over), the value
// character << 8 | tunic index. Saria's outfit has bits of its own, 16 and up (the low byte is the tunic's, bits 8 to
// 15 the character's): outfit << 16, nothing for match or for Link, so every value made before the outfits reads as
// it did.
inline constexpr std::uint8_t kWirePart = 200;
inline constexpr std::uint32_t kWireOutfitShift = 16;
inline std::uint32_t ToWire(const Pick& p) {
    const std::uint32_t outfit = p.character == Character::saria ? static_cast<std::uint32_t>(p.outfit) : 0;
    return outfit << kWireOutfitShift | static_cast<std::uint32_t>(p.character) << 8 |
           static_cast<std::uint32_t>(TunicIndex(p.tunic).value_or(0));
}
inline std::optional<Pick> FromWire(std::uint32_t v) {
    const std::uint32_t o = v >> kWireOutfitShift, c = v >> 8 & 0xFF, t = v & 0xFF;
    if (c > 1 || t >= kTunics.size() || o >= kOutfits.size()) return std::nullopt;
    if (o != 0 && c != static_cast<std::uint32_t>(Character::saria)) return std::nullopt;   // (Link has no outfit)
    Pick p;
    p.character = static_cast<Character>(c);
    p.tunic = std::string(kTunics[t]);
    p.outfit = static_cast<Outfit>(o);
    return p;
}

// LICHII_COOP_CHARSELECT: "0" or "off" turns the selector (and with it every Set) off; "split" shows it only with
// local co-op on; anything else, or unset: on whenever co-op is on (a session, or local co-op).
enum class Mode : std::uint8_t { off, split, on };
inline Mode ModeFrom(const char* v) {
    if (v == nullptr) return Mode::on;
    const std::string s(v);
    if (s == "0" || s == "off" || s == "OFF" || s == "Off") return Mode::off;
    if (s == "split" || s == "local") return Mode::split;
    return Mode::on;
}
inline Mode EnvMode() { return ModeFrom(std::getenv("LICHII_COOP_CHARSELECT")); }

namespace detail {
struct State {
    std::mutex mutex;
    std::array<std::optional<Pick>, kMostSeats> picks{};
    std::array<bool, kMostSeats> picking{};
    std::array<Outfit, kMostSeats> outfits{};   // the row's outfit of each seat (SetOutfit); kept when the seat leaves
    std::uint32_t version = 0;
};
inline State& The() {
    static State s;
    return s;
}
inline bool SeatOk(int seat) { return seat >= 0 && seat < kMostSeats; }
}  // namespace detail

// The selector: `seat` chose `pick`. A Saria pick always gets the seat's row outfit (SetOutfit): the row is the one
// place her outfit is chosen, so choosing Saria again keeps what the row says, and the selector, which has no outfit
// of its own, never changes it. Link's pick has none.
inline void Set(int seat, const Pick& pick) {
    if (!detail::SeatOk(seat)) return;
    auto& s = detail::The();
    std::lock_guard lock(s.mutex);
    Pick kept = pick;
    kept.outfit = kept.character == Character::saria ? s.outfits[static_cast<std::size_t>(seat)] : Outfit::match;
    if (s.picks[static_cast<std::size_t>(seat)] != kept) {
        s.picks[static_cast<std::size_t>(seat)] = kept;
        ++s.version;
    }
}
// The row "Saria outfit": the seat's outfit from now on, also for a Saria chosen later. A seat that plays Saria now
// changes at once (Version() goes up, as with any other choice); Link is not touched.
inline void SetOutfit(int seat, Outfit outfit) {
    if (!detail::SeatOk(seat)) return;
    auto& s = detail::The();
    std::lock_guard lock(s.mutex);
    s.outfits[static_cast<std::size_t>(seat)] = outfit;
    auto& pick = s.picks[static_cast<std::size_t>(seat)];
    if (pick && pick->character == Character::saria && pick->outfit != outfit) {
        pick->outfit = outfit;
        ++s.version;
    }
}
// The seat's choice is forgotten (its player left local co-op): Of is nothing again.
inline void Clear(int seat) {
    if (!detail::SeatOk(seat)) return;
    auto& s = detail::The();
    std::lock_guard lock(s.mutex);
    if (s.picks[static_cast<std::size_t>(seat)]) {
        s.picks[static_cast<std::size_t>(seat)].reset();
        ++s.version;
    }
}
inline std::optional<Pick> Of(int seat) {
    if (!detail::SeatOk(seat)) return std::nullopt;
    auto& s = detail::The();
    std::lock_guard lock(s.mutex);
    return s.picks[static_cast<std::size_t>(seat)];
}
// Of(seat) is Saria.
inline bool IsSaria(int seat) {
    const auto p = Of(seat);
    return p && p->character == Character::saria;
}
// The seat's row outfit as SetOutfit left it (match at the start), whoever the seat plays now: a Saria made by the
// start's switch has no pick, and wears it too.
inline Outfit RowOutfit(int seat) {
    if (!detail::SeatOk(seat)) return Outfit::match;
    auto& s = detail::The();
    std::lock_guard lock(s.mutex);
    return s.outfits[static_cast<std::size_t>(seat)];
}
// The outfit of the seat's Saria; match for Link, for a seat that has not chosen, and for a seat out of range.
inline Outfit OutfitOf(int seat) {
    const auto p = Of(seat);
    return p && p->character == Character::saria ? p->outfit : Outfit::match;
}
inline std::uint32_t Version() {
    auto& s = detail::The();
    std::lock_guard lock(s.mutex);
    return s.version;
}
inline void SetPicking(int seat, bool on) {
    if (!detail::SeatOk(seat)) return;
    auto& s = detail::The();
    std::lock_guard lock(s.mutex);
    s.picking[static_cast<std::size_t>(seat)] = on;
}
inline bool Picking(int seat) {
    if (!detail::SeatOk(seat)) return false;
    auto& s = detail::The();
    std::lock_guard lock(s.mutex);
    return s.picking[static_cast<std::size_t>(seat)];
}
// (tests) Everything back to the start of a run.
inline void ResetForTests() {
    auto& s = detail::The();
    std::lock_guard lock(s.mutex);
    s.picks = {};
    s.picking = {};
    s.outfits = {};
    ++s.version;
}

}  // namespace CoopCharacter
