// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the Lens of Truth per player (ledger B049). Plain logic: no game memory, hooks or logging in here; the
// game's side is coop_local_lens_game.h, tests/lichii/local_lens_test.cpp checks this file. Credit: ChaoticSPARTAN1
// (stream rc2hud-24).
//
// What the game does (read from its code and files, build e0f3ccfa; Coop/handoffs/rc2hud-24):
//  - ONE lens state for the whole game: the GameData Bool `PlayerStatus.IsActiveGlassTruth` (0x0187aaa2, not saved).
//    The AI query QueryGetPlayerStatusIsActiveGlassTruth (its calc main+0x2a1b850) is a GameDataMgr read of it.
//  - The lens is worn: Item_GlassTruth's PlayerEquipmentActor is Armor_Child_GlassTruth / Armor_Adult_GlassTruth (an
//    Armor_Mask_Base piece), whose AI plays the AS commands On / Partial / Off by PlayerStatus.MP.
//  - The lens VIEW is the graphics module's GlassTruth controller, one per game, at [[[main+0x4e3e258]+488]+2960].
//    Once per calc frame main+0x47b390 (from the graphics extension's calc main+0x47a790) copies its rate +20 to +24 and
//    its factor +36 to +40, then steps the rate from that one Bool (and the MP) along GlassTruthControllerParam's
//    CurveEnable (Hermit2D over 0..10) or CurveDisable (linear 1 to 0). The extension's per-view fill main+0x474700 puts
//    [+24] * [+40] into that view's scene constants.
//  - ONE magic: `PlayerStatus.MP` (0x76b18200); the Player's PlayerGameParam has MPUsePerSecGlassTruth 2.
// So in split either player's lens turns the one Bool on, the one rate rises and BOTH halves show the lens view; the
// magic drains once [guess: once per game or once per wearing Player, the probe decides]; and the game's own lens glow
// on the magic meter (PaMpGauge_00: W_GlassTruthGlow_00, IsGlassTruth, GlassTruthLoop) is in player 1's half for either.
//
// The fix. Nothing runs without a second player seated in split (coop_local_lens_game.h); each part has its own switch:
//  - Who (always, with LICHII_COOP_LOCAL_LENS on): each player's own lens is a lens piece on their own Player (FindLens).
//  - View (LICHII_COOP_LOCAL_LENS_VIEW=0: the game's one view in both halves, as in RC2): each player's own rate, eased
//    by the game's curves (Ramp); on every gameplay view build of the alternate route, the controller's shown rate (+24)
//    is set to min(that build's player's own rate, the game's) before the view's fill reads it (ShownFor).
//  - Drain (LICHII_COOP_LOCAL_LENS_DRAIN=0: as the game drains): with both lenses on, when the game drains only once,
//    the second lens's share is taken from the magic too (DrainKeeper), so each lens costs its own 2 MP a second.
//  - Glow (LICHII_COOP_LOCAL_LENS_GLOW=0: none): player 2's magic bar (the module's) glows while her own lens is on: her
//    bar's own fill pictures drawn again over it, pulsing (GlowPieces).
//  - Probe (LICHII_COOP_LOCAL_LENS_PROBE=0: quiet): one line whenever who wears a lens, the Bool, the MP or the drain
//    mode changes, plus the timing of the view writes (the round's evidence).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_hud.h"

namespace CoopLocalLens {

// ---- The game's names and places -----------------------------------------------------------------------------------
namespace hash {
inline constexpr std::uint32_t kActive = 0x0187aaa2u;   // Bool PlayerStatus.IsActiveGlassTruth (GameDataList, not saved)
inline constexpr std::uint32_t kMP = 0x76b18200u;       // Int PlayerStatus.MP (as CoopLocalHud::hash::kMP)
inline constexpr std::uint32_t kMPMax = 0x12d63a97u;    // Int PlayerStatus.MPMax
inline constexpr std::uint32_t kOwned = 0x7fe2a5b2u;    // Bool IsGet.Armor_GlassTruth
}  // namespace hash

namespace addr {
inline constexpr std::uint64_t kGfxModule = 0x4e3e258;   // main+: the graphics module (its maker main+0xf93b00)
inline constexpr std::uint64_t kModuleExt = 488;         // module -> the graphics extension (main+0x31be660)
inline constexpr std::uint64_t kExtLens = 2960;          // extension -> the GlassTruth controller (main+0x47a808)
inline constexpr std::uint64_t kRate = 20;               // controller: the rate stepped this calc frame
inline constexpr std::uint64_t kShown = 24;              // controller: the rate the views' fill reads (main+0x474c78)
inline constexpr std::uint64_t kFactor = 36;             // controller: its factor (1 with magic, 0 without)
inline constexpr std::uint64_t kShownFactor = 40;        // controller: the factor the fill reads
inline constexpr std::uint64_t kParam = 64;              // controller: its parameter holder (main+0x47b9f0)
}  // namespace addr

// The game's CurveEnable (Hermit2D: x, y, slope per key) and CurveDisable (linear 1 to 0), both over 0..10
// (System/GameGraphics/GlassTruthControllerParam/Default).
inline constexpr std::array<std::array<float, 3>, 5> kEnableKeys{{
    {0.0f, 0.0f, 0.0f}, {2.5f, 0.4f, 0.5150558352f}, {5.5124998093f, 0.75f, 0.1857652366f}, {7.5f, 0.9f, 0.0856132433f},
    {10.0f, 1.0f, 0.0f}}};
inline constexpr float kCurveMaxX = 10.0f;
inline constexpr int kMpPerSecond = 2;   // MPUsePerSecGlassTruth (PlayerGameParam)

inline float Enable(float x) {
    if (!(x > kEnableKeys.front()[0])) return kEnableKeys.front()[1];
    if (!(x < kEnableKeys.back()[0])) return kEnableKeys.back()[1];
    for (std::size_t i = 0; i + 1 < kEnableKeys.size(); i++) {
        const auto& a = kEnableKeys[i];
        const auto& b = kEnableKeys[i + 1];
        if (x > b[0]) continue;
        const float t = (x - a[0]) / (b[0] - a[0]), t2 = t * t, t3 = t2 * t;
        // ([guess] the keys' slopes are per segment, not per x unit: per x unit, 0.515 over the 3-unit second segment
        // would overshoot 0.75 and fall back; per segment the curve rises all the way, as a fade-in must)
        const float y = (2 * t3 - 3 * t2 + 1) * a[1] + (t3 - 2 * t2 + t) * a[2] + (-2 * t3 + 3 * t2) * b[1] + (t3 - t2) * b[2];
        return std::clamp(y, 0.0f, 1.0f);
    }
    return 1.0f;
}
inline float Disable(float x) { return std::clamp(1.0f - x / kCurveMaxX, 0.0f, 1.0f); }

// ---- Switches ------------------------------------------------------------------------------------------------------
struct Switches {
    bool on = true;      // LICHII_COOP_LOCAL_LENS=0: none of this (no reads, no writes, no lines)
    bool view = true;    // LICHII_COOP_LOCAL_LENS_VIEW=0: the game's one lens view in both halves
    bool drain = true;   // LICHII_COOP_LOCAL_LENS_DRAIN=0: the magic drains as the game drains it
    bool glow = true;    // LICHII_COOP_LOCAL_LENS_GLOW=0: no glow on player 2's magic bar
    bool probe = true;   // LICHII_COOP_LOCAL_LENS_PROBE=0: no probe lines
    // [guess] what the curves' 10 units take in play (the game steps them by its frame time * 0.5): 400 ms.
    int ramp_ms = 400;                 // LICHII_COOP_LOCAL_LENS_RAMP_MS=50..3000
    int mp_per_s = kMpPerSecond;       // LICHII_COOP_LOCAL_LENS_MP_PER_S=1..20 (the share a second lens costs)
    std::uint32_t glow_rgb = 0xFFFFFFu;   // LICHII_COOP_LOCAL_LENS_GLOW_RGB=RRGGBB ([guess] white: a brighter bar)
};

using GetEnv = std::function<const char*(const char*)>;

inline std::optional<long> NumberIn(const char* v, long lo, long hi) {
    if (v == nullptr || *v == '\0') return std::nullopt;
    char* end = nullptr;
    const long n = std::strtol(v, &end, 10);
    if (end == v || *end != '\0' || n < lo || n > hi) return std::nullopt;
    return n;
}

inline Switches SwitchesFrom(const GetEnv& get) {
    Switches s;
    if (!get) return s;
    const auto off = [&](const char* name) {
        const char* v = get(name);
        return v != nullptr && (std::string_view(v) == "0" || std::string_view(v) == "off");
    };
    s.on = !off("LICHII_COOP_LOCAL_LENS");
    s.view = s.on && !off("LICHII_COOP_LOCAL_LENS_VIEW");
    s.drain = s.on && !off("LICHII_COOP_LOCAL_LENS_DRAIN");
    s.glow = s.on && !off("LICHII_COOP_LOCAL_LENS_GLOW");
    s.probe = s.on && !off("LICHII_COOP_LOCAL_LENS_PROBE");
    if (const auto n = NumberIn(get("LICHII_COOP_LOCAL_LENS_RAMP_MS"), 50, 3000)) s.ramp_ms = static_cast<int>(*n);
    if (const auto n = NumberIn(get("LICHII_COOP_LOCAL_LENS_MP_PER_S"), 1, 20)) s.mp_per_s = static_cast<int>(*n);
    if (const char* v = get("LICHII_COOP_LOCAL_LENS_GLOW_RGB"); v != nullptr && std::strlen(v) == 6) {
        char* end = nullptr;
        const unsigned long rgb = std::strtoul(v, &end, 16);
        if (end != nullptr && *end == '\0') s.glow_rgb = static_cast<std::uint32_t>(rgb & 0xFFFFFFu);
    }
    return s;
}

inline const Switches& TheSwitches() {
    static const Switches s = SwitchesFrom([](const char* n) { return std::getenv(n); });
    return s;
}

inline std::string SwitchText(const Switches& s) {
    if (!s.on) return "off (LICHII_COOP_LOCAL_LENS=0)";
    return std::string("view ") + (s.view ? "per half" : "the game's (LENS_VIEW=0)") + ", drain " +
           (s.drain ? "per lens" : "the game's (LENS_DRAIN=0)") + ", glow on player 2's bar " + (s.glow ? "on" : "off") +
           ", ramp " + std::to_string(s.ramp_ms) + " ms, " + std::to_string(s.mp_per_s) + " MP/s a lens";
}

// ---- A Player's lens piece -----------------------------------------------------------------------------------------
// The Player's EquipmentUser holds every piece it wears in 8 hand slots and 13 armor links, each {holder, id}; the
// holder's id must match and the piece be present (CoopPuppet::addr, coop/host/src/addresses.hpp: the walk of
// CoopLocalSaria's PiecesOf). Which link the lens takes is not known (a mask's, [guess]): all are looked in.
struct Offsets {
    std::uint64_t parts = 0x270;            // actor -> component table
    std::uint64_t equipment_user = 0x200;   // component table -> EquipmentUser
    std::uint64_t slots = 0x20;             // EquipmentUser: 8 hand slots
    std::uint32_t slot_count = 8;
    std::uint64_t armor = 0xe0;             // EquipmentUser: 13 armor links after them
    std::uint32_t armor_count = 13;
    std::uint64_t stride = 0x18;
    std::uint64_t link_holder = 0x08, link_id = 0x10;
    std::uint64_t holder_actor = 0x40, holder_id = 0x48;
    std::uint64_t actor_state = 0x2c;
    std::uint32_t present = 4;
    std::uint64_t actor_name = 0x260;       // char*
};
inline constexpr std::uint32_t kEmptyId = 0xFFFFFFFFu;
inline constexpr std::size_t kMostNameChars = 47;

using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
using WriteFn = std::function<bool(std::uint64_t, const void*, std::size_t)>;

struct Piece {
    std::uint64_t actor = 0;
    std::string name;
    bool armor = true;   // an armor link (else a hand slot)
    int index = -1;      // its link or slot
    bool operator==(const Piece&) const = default;
};

inline bool IsLens(std::string_view name) { return name == "Armor_Child_GlassTruth" || name == "Armor_Adult_GlassTruth"; }

// An actor name: printable ASCII, 0-ended within kMostNameChars, read in pieces that never cross 16 bytes.
inline std::optional<std::string> NameAt(const ReadFn& read, std::uint64_t at) {
    std::string name;
    while (at != 0 && name.size() <= kMostNameChars) {
        std::array<char, 16> chunk{};
        const std::size_t n = 16 - static_cast<std::size_t>(at & 15u);
        if (!read(at, chunk.data(), n)) return std::nullopt;
        for (std::size_t i = 0; i < n; ++i) {
            if (chunk[i] == 0) return name.empty() ? std::nullopt : std::optional<std::string>(name);
            if (chunk[i] < 0x20 || chunk[i] > 0x7e) return std::nullopt;
            name.push_back(chunk[i]);
        }
        at += n;
    }
    return std::nullopt;
}

template <typename T>
inline bool ReadAt(const ReadFn& read, std::uint64_t at, T& out) {
    return at != 0 && read(at, &out, sizeof out);
}

// The lens piece `player` wears; nothing when it wears none (or its parts cannot be read).
inline std::optional<Piece> FindLens(const ReadFn& read, std::uint64_t player, const Offsets& o = {}) {
    std::uint64_t parts = 0, eu = 0;
    if (!read || player == 0 || !ReadAt(read, player + o.parts, parts) || parts == 0 ||
        !ReadAt(read, parts + o.equipment_user, eu) || eu == 0)
        return std::nullopt;
    const auto one = [&](std::uint64_t link) -> std::optional<Piece> {
        std::uint32_t id = kEmptyId, holder_id = 0, state = 0;
        std::uint64_t holder = 0, piece = 0, name_at = 0;
        if (!ReadAt(read, link + o.link_id, id) || id == kEmptyId || !ReadAt(read, link + o.link_holder, holder) ||
            holder == 0 || !ReadAt(read, holder + o.holder_id, holder_id) || holder_id != id ||
            !ReadAt(read, holder + o.holder_actor, piece) || piece == 0 || piece == player ||
            !ReadAt(read, piece + o.actor_state, state) || state != o.present || !ReadAt(read, piece + o.actor_name, name_at))
            return std::nullopt;
        const auto name = NameAt(read, name_at);
        if (!name || !IsLens(*name)) return std::nullopt;
        return Piece{piece, *name};
    };
    for (std::uint32_t i = 0; i < o.armor_count; ++i)
        if (auto p = one(eu + o.armor + o.stride * i)) {
            p->armor = true, p->index = static_cast<int>(i);
            return p;
        }
    for (std::uint32_t i = 0; i < o.slot_count; ++i)
        if (auto p = one(eu + o.slots + o.stride * i)) {
            p->armor = false, p->index = static_cast<int>(i);
            return p;
        }
    return std::nullopt;
}

// ---- Who has their lens on -----------------------------------------------------------------------------------------
// From each Player's own lens piece (only while PieceSense finds pieces a sign of use). The game's Bool on with no
// piece counted on either Player: the game's first Player's [guess: the lens may not show as a piece while it is used],
// said by the probe as "unseen".
struct Users {
    bool p1 = false, p2 = false;
    bool unseen = false;   // the Bool is on and no Player wears a lens piece: given to player 1
    int Count() const { return (p1 ? 1 : 0) + (p2 ? 1 : 0); }
    bool operator==(const Users&) const = default;
};
inline Users UsersOf(bool p1_piece, bool p2_piece, bool game_on) {
    Users u{p1_piece, p2_piece, false};
    if (game_on && !p1_piece && !p2_piece) u.p1 = true, u.unseen = true;
    return u;
}

// A lens piece is a sign of use only if it comes and goes with the lens ([inference]: the unequip node
// OneShotPlayerUnequipGlassTruth and the string GlassTruthWearing say it is put on to look). A piece worn for kPermanentMs
// while the game's Bool is off may be always worn (as the Stone of Agony's is): from then on no piece counts, and the
// Bool is given to player 1 (UsersOf's "unseen"), so nothing is drained twice and both halves show the game's view as
// in RC2. That state is also what two Players sharing the one Bool can cause in normal play (player 1 turns his lens
// off, the game drops the Bool, her piece stays on, or an unequip or AS lags), so it is NOT kept for the session: once
// no piece is seen on either Player for kClearMs, pieces count again (an always-worn piece never goes away; a used one
// does), and the probe says so.
class PieceSense {
public:
    static constexpr std::int64_t kPermanentMs = 2000;
    static constexpr std::int64_t kClearMs = 1000;
    void Note(bool p1_piece, bool p2_piece, bool game_on, std::int64_t now_ms) {
        if (!p1_piece && !p2_piece) {
            if (none_since_ < 0) none_since_ = now_ms;
            if (latched_ && now_ms - none_since_ >= kClearMs) latched_ = false, cleared_++;
        } else {
            none_since_ = -1;
        }
        const bool worn_off = !game_on && (p1_piece || p2_piece);
        if (!worn_off) {
            since_ = -1;
            return;
        }
        if (since_ < 0) since_ = now_ms;
        if (!latched_ && now_ms - since_ >= kPermanentMs) latched_ = true, latches_++;
    }
    bool Reliable() const { return !latched_; }
    int Latches() const { return latches_; }   // (how often pieces were judged "worn with the lens off")
    int Cleared() const { return cleared_; }   // (how often that was taken back: no piece on either Player for 1 s)

private:
    std::int64_t since_ = -1;
    std::int64_t none_since_ = -1;
    bool latched_ = false;
    int latches_ = 0, cleared_ = 0;
};

// ---- Each player's own eased rate (the game's curves) --------------------------------------------------------------
// Turned on: from where it is up to 1 along CurveEnable; turned off: from where it is down to 0 along CurveDisable,
// each over `ramp_ms` for the curves' 10 units.
class Ramp {
public:
    void Set(bool on, std::int64_t now_ms, int ramp_ms) {
        if (on == on_ && since_ >= 0) return;
        from_ = At(now_ms, ramp_ms);
        on_ = on;
        since_ = now_ms;
    }
    float At(std::int64_t now_ms, int ramp_ms) const {
        if (since_ < 0) return 0.0f;
        const float x = std::clamp(static_cast<float>(now_ms - since_) / static_cast<float>(std::max(ramp_ms, 1)), 0.0f, 1.0f) *
                        kCurveMaxX;
        return on_ ? from_ + (1.0f - from_) * Enable(x) : from_ * Disable(x);
    }
    bool On() const { return on_; }

private:
    bool on_ = false;
    std::int64_t since_ = -1;
    float from_ = 0.0f;
};

// The rate a view build of `player` shows: its own, never above the game's (the game's fade when the magic runs out or
// an event takes the lens off counts for both). Nothing written when it already shows that.
inline float ShownFor(float own, float game) {
    if (!std::isfinite(own)) own = 0.0f;
    if (!std::isfinite(game)) return 0.0f;
    return std::clamp(std::min(own, game), 0.0f, std::max(game, 0.0f));
}

// The controller is believable: its two shown numbers are finite and within 0..1.5, and it has its parameter holder.
inline bool ControllerLooksRight(float shown, float factor, std::uint64_t param) {
    const auto ok = [](float v) { return std::isfinite(v) && v >= -0.001f && v <= 1.5f; };
    return ok(shown) && ok(factor) && param != 0;
}

// The GlassTruth controller as read right now: [[[main+0x4e3e258]+488]+2960] walked from the start, then its rate,
// shown rate, factor and parameter holder, all checked (ControllerLooksRight, and the rate within the same range).
// Nothing when any step cannot be read or does not look right.
struct ControllerNow {
    std::uint64_t at = 0;
    float rate = 0, shown = 0, factor = 0;
    std::uint64_t param = 0;
};
inline std::optional<ControllerNow> ReadController(const ReadFn& read, std::uint64_t main_base) {
    namespace a = addr;
    std::uint64_t module = 0, ext = 0;
    ControllerNow c;
    if (!read || main_base == 0 || !ReadAt(read, main_base + a::kGfxModule, module) || module == 0 ||
        !ReadAt(read, module + a::kModuleExt, ext) || ext == 0 || !ReadAt(read, ext + a::kExtLens, c.at) || c.at == 0 ||
        !ReadAt(read, c.at + a::kRate, c.rate) || !ReadAt(read, c.at + a::kShown, c.shown) ||
        !ReadAt(read, c.at + a::kShownFactor, c.factor) || !ReadAt(read, c.at + a::kParam, c.param))
        return std::nullopt;
    if (!ControllerLooksRight(c.shown, c.factor, c.param) || !ControllerLooksRight(c.rate, c.factor, c.param))
        return std::nullopt;
    return c;
}
// The controller's address when its numbers look right; 0 otherwise.
inline std::uint64_t FindController(const ReadFn& read, std::uint64_t main_base) {
    const auto c = ReadController(read, main_base);
    return c ? c->at : 0;
}

// What one view build does (the view-build thread). The calc thread found `expected` this calc frame, but the
// graphics module may be made again on a scene change ([guess]) or freed at the title or a reset, so the build walks
// the chain again itself and checks the numbers there: nothing is written unless the chain still ends at `expected`
// and the controller looks right now. `write` is the shown rate (+24) to set, when it differs from the game's.
// (Left: the few microseconds between this walk and the write; the calc thread that would remake the module is not the
// build thread [guess], and the game's own fill reads the same place in the same build.)
struct BuildPlan {
    enum class Skip : std::uint8_t { none, no_controller, unreadable, moved };
    Skip skip = Skip::none;
    std::uint64_t at = 0;
    float rate = 0, game = 0;
    std::optional<float> write;
};
inline BuildPlan PlanBuild(const ReadFn& read, std::uint64_t main_base, std::uint64_t expected, float own) {
    BuildPlan p;
    if (expected == 0) {
        p.skip = BuildPlan::Skip::no_controller;
        return p;
    }
    const auto c = ReadController(read, main_base);
    if (!c) {
        p.skip = BuildPlan::Skip::unreadable;
        return p;
    }
    if (c->at != expected) {
        p.skip = BuildPlan::Skip::moved;
        p.at = c->at;
        return p;
    }
    p.at = c->at, p.rate = c->rate, p.game = c->shown;
    // Clamp against c->rate (+0x14, never overwritten by OnBuild) instead of c->shown (+0x18), preventing
    // same-frame self-clobber in Route::Native when P1's build zeroes shown before P2's build reads it.
    const float want = ShownFor(own, c->rate);
    if (std::fabs(want - c->shown) >= 0.0005f) p.write = want;
    return p;
}

// ---- The second lens's magic ---------------------------------------------------------------------------------------
// Samples of the one MP (the calc thread, every calc frame). With one lens on, the game's drain is learnt (MP a second).
// When both are on, the first `kJudgeMs` only measure: a drain under 1.5 times the one-lens drain means the game drains
// once (DrainMode::once), and from then on every 1-MP drop the game makes is taken a second time (with the judging
// time's drops); 1.5 or more means it drains for each wearing Player already (DrainMode::per_player): nothing is taken.
// Bigger drops in one sample are something else (a spell, a magic arrow): never doubled once judged (during the 2 s of
// judging a drop of 2 or 3 MP is still counted: at most that once). A rise (a refill) restarts the count. The module's
// own writes are not counted as the game's drops.
enum class DrainMode : std::uint8_t { idle, judging, once, per_player };
inline const char* DrainText(DrainMode m) {
    switch (m) {
    case DrainMode::judging: return "judging";
    case DrainMode::once: return "the game drains once: the second lens's share is taken too";
    case DrainMode::per_player: return "the game drains for each lens already: nothing taken";
    default: return "one lens or none";
    }
}

class DrainKeeper {
public:
    // (2 s, not 1: at 2 MP a second a 1 s window can hold 3 of the game's whole-MP drops, and 3 >= 1.5 x 2 misjudged a
    // once-draining game about 3 times in 100; over 2 s once gives at most 5 drops (2.5 a second), per lens at least 7.)
    static constexpr std::int64_t kJudgeMs = 2000;
    static constexpr std::int64_t kLearnMs = 2000;
    // Frame samples every calc frame (not paced): a lens takes 0 or 1 MP a sample, both lenses drained per Player can
    // take 2 in one frame. Judging counts drops up to kMostDrop; once judged "once", only drops of kLensDrop are taken
    // a second time, so a spell or a magic arrow (2 MP or more in one frame) is never doubled.
    static constexpr int kMostDrop = 3;
    static constexpr int kLensDrop = 1;
    static constexpr std::int64_t kWriteWaitMs = 500;   // a write the game's queue has not applied yet: wait for it

    struct Out {
        std::optional<int> write;   // the MP to set
        bool mode_changed = false;
    };

    Out Step(int users, std::optional<int> mp, std::int64_t now_ms, int mp_per_s) {
        Out out;
        const DrainMode was = mode_;
        if (!mp || *mp < 0) {
            Reset();
            out.mode_changed = mode_ != was;
            return out;
        }
        if (pending_ >= 0) {   // (our last write: wait until the game shows it, then count from it)
            if (*mp > pending_ && now_ms - pending_ms_ < kWriteWaitMs) return out;
            if (*mp <= pending_) last_ = pending_;
            pending_ = -1;
        }
        if (last_ < 0 || *mp > last_) {   // (first sample, or a refill)
            last_ = *mp;
            last_ms_ = now_ms;
            out.mode_changed = mode_ != was;
            return out;
        }
        const int drop = last_ - *mp;
        const std::int64_t dt = std::max<std::int64_t>(now_ms - last_ms_, 0);
        last_ = *mp;
        last_ms_ = now_ms;
        const bool small = drop <= kMostDrop;
        if (users == 1) {
            if (small) learn_drop_ += drop, learn_ms_ += dt;
            if (learn_ms_ >= kLearnMs) {
                const float r = learn_drop_ * 1000.0f / static_cast<float>(learn_ms_);
                single_ = single_ > 0 ? 0.5f * single_ + 0.5f * r : r;
                learn_drop_ = 0, learn_ms_ = 0;
            }
        } else {
            learn_drop_ = 0, learn_ms_ = 0;
        }
        if (users < 2) {
            mode_ = DrainMode::idle;
            judge_drop_ = 0, judge_ms_ = 0, owed_ = 0;
            out.mode_changed = mode_ != was;
            return out;
        }
        if (mode_ == DrainMode::idle) mode_ = DrainMode::judging, judge_drop_ = 0, judge_ms_ = 0;
        if (mode_ == DrainMode::judging) {
            if (small) judge_drop_ += drop;
            judge_ms_ += dt;
            if (judge_ms_ >= kJudgeMs) {
                const float both = judge_drop_ * 1000.0f / static_cast<float>(judge_ms_);
                const float one = single_ > 0 ? single_ : static_cast<float>(mp_per_s);
                mode_ = both >= 1.5f * one ? DrainMode::per_player : DrainMode::once;
                if (mode_ == DrainMode::once) owed_ += judge_drop_;
            }
        } else if (mode_ == DrainMode::once && drop >= 1 && drop <= kLensDrop) {
            owed_ += drop;
        }
        if (mode_ == DrainMode::once && owed_ >= 1) {
            const int take = std::min(owed_, *mp);
            owed_ -= take;
            if (take > 0) {
                out.write = *mp - take;
                pending_ = *out.write;
                pending_ms_ = now_ms;
            }
        }
        out.mode_changed = mode_ != was;
        return out;
    }
    DrainMode Mode() const { return mode_; }
    float SingleRate() const { return single_; }

private:
    void Reset() {
        mode_ = DrainMode::idle;
        last_ = -1, last_ms_ = 0, pending_ = -1, owed_ = 0, judge_drop_ = 0, judge_ms_ = 0;
    }
    DrainMode mode_ = DrainMode::idle;
    int last_ = -1;
    std::int64_t last_ms_ = 0;
    int pending_ = -1;
    std::int64_t pending_ms_ = 0;
    int owed_ = 0;
    int judge_drop_ = 0;
    std::int64_t judge_ms_ = 0;
    int learn_drop_ = 0;
    std::int64_t learn_ms_ = 0;
    float single_ = 0.0f;
};

// ---- Player 2's bar glow -------------------------------------------------------------------------------------------
// Her own lens rate `strength` (0..1): each of her bar's fill pictures drawn once more over it, in `rgb` at an alpha
// that pulses ([guess] 1.2 s, the game's GlassTruthLoop timing was not read) up to 200 at full strength.
inline constexpr std::int64_t kGlowPeriodMs = 1200;
inline std::uint32_t GlowTint(float strength, std::int64_t now_ms, std::uint32_t rgb) {
    if (!(strength > 0.01f)) return 0;
    const double phase = static_cast<double>(((now_ms % kGlowPeriodMs) + kGlowPeriodMs) % kGlowPeriodMs) / kGlowPeriodMs;
    const float pulse = 0.55f + 0.45f * static_cast<float>(std::sin(phase * 2.0 * 3.14159265358979323846));
    const auto a = static_cast<std::uint32_t>(std::clamp(std::min(strength, 1.0f) * pulse * 200.0f, 0.0f, 255.0f));
    if (a == 0) return 0;
    const std::uint32_t r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    return (a << 24) | (b << 16) | (g << 8) | r;   // (ImGui's IM_COL32 order, as CoopLocalHud's tints)
}
inline std::vector<CoopLocalHud::Piece> GlowPieces(const CoopLocalHud::Layout& l, float strength, std::int64_t now_ms,
                                                  std::uint32_t rgb = 0xFFFFFFu) {
    std::vector<CoopLocalHud::Piece> out;
    const std::uint32_t tint = GlowTint(strength, now_ms, rgb);
    if (tint == 0) return out;
    for (const CoopLocalHud::Piece& p : l.pieces)
        if (p.art == CoopLocalHud::Art::MpFill) {
            CoopLocalHud::Piece g = p;
            g.tint = tint;
            out.push_back(g);
        }
    return out;
}

// ---- What the threads share -----------------------------------------------------------------------------------------
// The calc thread sets each player's own rate, the controller's address and "anything to do"; the view-build thread
// and player 2's HUD draw read them. Floats as their bits in atomics.
class Board {
public:
    // `controller`: the one the calc thread walked to THIS calc frame (0: none); `main_base`: where a view build walks
    // the chain from again (PlanBuild) before it writes anything.
    void Set(float p1, float p2, std::uint64_t controller, bool busy, std::uint64_t main_base = 0) {
        own_[0].store(Bits(p1), std::memory_order_relaxed);
        own_[1].store(Bits(p2), std::memory_order_relaxed);
        main_.store(main_base, std::memory_order_relaxed);
        controller_.store(controller, std::memory_order_relaxed);
        busy_.store(busy, std::memory_order_relaxed);
    }
    void Clear() { Set(0.0f, 0.0f, 0, false, 0); }
    float Own(int player) const {
        return player == 0 || player == 1 ? Float(own_[player].load(std::memory_order_relaxed)) : 0.0f;
    }
    std::uint64_t Controller() const { return controller_.load(std::memory_order_relaxed); }
    std::uint64_t MainBase() const { return main_.load(std::memory_order_relaxed); }
    bool Busy() const { return busy_.load(std::memory_order_relaxed); }
    // player 2's glow (her own rate while the glow switch is on), for her HUD's draw
    void SetGlow(float g) { glow_.store(Bits(g), std::memory_order_relaxed); }
    float GlowNow() const { return Float(glow_.load(std::memory_order_relaxed)); }

private:
    static std::uint32_t Bits(float f) {
        std::uint32_t u = 0;
        std::memcpy(&u, &f, 4);
        return u;
    }
    static float Float(std::uint32_t u) {
        float f = 0;
        std::memcpy(&f, &u, 4);
        return f;
    }
    std::array<std::atomic<std::uint32_t>, 2> own_{};
    std::atomic<std::uint64_t> controller_{0};
    std::atomic<std::uint64_t> main_{0};
    std::atomic<bool> busy_{false};
    std::atomic<std::uint32_t> glow_{0};
};
inline Board& TheBoard() {
    static Board b;
    return b;
}

// ---- The probe's timing note ---------------------------------------------------------------------------------------
// Which comes first in a frame, the module's calc step or a view build, and whether the game stepped the controller
// between them: each event with the controller's rate (+20) and shown rate (+24) as read there. The first kMost events
// while a lens is turning on or off are kept for one line (the round decides from it whether the view write lands).
class Timing {
public:
    static constexpr int kMost = 24;
    // true once, when the note is full (the time to say it). Any thread.
    bool Note(char where, float rate, float shown) {
        std::lock_guard lk(mu_);
        if (n_ >= kMost) return false;
        char buf[48];
        std::snprintf(buf, sizeof buf, "%s%c %.3f/%.3f", n_ ? ", " : "", where, rate, shown);
        text_ += buf;
        return ++n_ == kMost;
    }
    std::string Text() const {
        std::lock_guard lk(mu_);
        return text_;
    }
    bool Full() const {
        std::lock_guard lk(mu_);
        return n_ >= kMost;
    }

private:
    mutable std::mutex mu_;
    int n_ = 0;
    std::string text_;
};

}  // namespace CoopLocalLens
