// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the Stone of Agony indicator in each half, for that half's own player (stream rc2hud-4,
// Coop/HUD-INVENTORY.md H07, ledger B032, 2026-11-21). Credit: ChaoticSPARTAN1.
//
// What the game does (read from its own files, 2026-11-21; the scripts are in Coop/work-split/rc2hud-4/scratch/agony):
//  - The indicator is the PaAgonyStone_00 part of PlayerStatus_00 (Pa_AgonyStone_00, a child of N_MpGauge_00 like the
//    d-pad row): a dark hexagon (AgonyStoneBase_00) with the stone's icon (UI/Tex/Icon/Item_AgonyStone), an outline
//    (AgonyStoneBase_01), a halo (AgonyStoneRing_00) and the stone's glow (AgonyStoneGlow_00); animations EffectIn,
//    WeakLoop and StrongLoop. ChaoticSPARTAN1's photo 2 (Coop/work-split/rc2ui-hud2/REFERENCE-HARDWARE-HUD-2.jpg) shows it under the
//    d-pad row; his photo 1 (no stone yet) shows none: it is not on screen at rest.
//  - The stone is a piece every Player wears once the stone is had: Pack/Actor/Armor_Child_AgonyStone and
//    Armor_Adult_AgonyStone (Item_AgonyStone's PlayerEquipmentActor). Its AI (SelectorAgonyStone, with the
//    AgonyStoneParam distances NearDistance / FarDistance / HeightLimit per target type) plays the AS commands OnNear,
//    OnFar, Off or OffFade on the piece and sets the game's ONE GameData enum AgonyStoneResponse (None / Weak / Strong),
//    which the HUD shows [inference: the enum's values are the layout's loops; the HUD's code was not read].
//  - Player 2's Player gets her own pieces from the shared GameData (rounds saa5/saa6/saa9: "player 2's Player holds
//    'Item_Ocarina_Time' (armor 8"), so with the stone she wears her own stone too [inference]. Then two stones write
//    one enum: the game's indicator (player 1's half) shows whichever player's stone changed last, and player 2's half
//    has none at all (her HUD is the module's, coop_local_hud.h).
//
// What this does (LICHII_COOP_LOCAL_AGONY; only with player 2 in the game, so solo play and the normal co-op launch
// are as before):
//  - each player's own state from the AS command of the stone piece their own Player wears (FindStone, ResponseOf);
//  - player 2's half: her indicator drawn by the module from the game's own pictures (coop_local_agony_draw.h), where
//    ChaoticSPARTAN1's photo 2 has it, with an appear, a weak or strong pulse and a fade (Anim: the timings are [guess] until a
//    still beside the game's own in player 1's half);
//  - player 1's half: the game's own indicator, kept on HIS state: when her stone has set the game's value and his
//    differs (for kSettleMs, so his own change is never undone), the value is set back to his through the game's own
//    queue (P1Keeper; coop_local_agony_game.h). "p2": only her indicator, the game's value left alone.
//  - nothing while the stone is not had (IsGet.Item_AgonyStone), in her event (her B button hidden: the game hides its
//    HUD) or while her quick swap carousel is up (coop_local_hud2_gate.h, rc2ui-hud's gate, shared with rc2ui-hud2).
//
// Standard C++ only, so the tests build it (tests/lichii/local_agony_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_dpad_row.h"
#include "coop_local_hud.h"

namespace CoopLocalAgony {

using CoopLocalHud::Box;

// ---- Switches ------------------------------------------------------------------------------------------------------
// LICHII_COOP_LOCAL_AGONY: unset (or anything else): both halves; "0": none of this (as RC2); "p2": her indicator only,
// the game's value (player 1's half) left as the game sets it.
enum class Mode : std::uint8_t { off, both, p2 };
inline Mode ModeFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_AGONY")) {
    if (value != nullptr && std::strcmp(value, "0") == 0) return Mode::off;
    if (value != nullptr && std::strcmp(value, "p2") == 0) return Mode::p2;
    return Mode::both;
}
// LICHII_COOP_LOCAL_AGONY_AT: unset: where ChaoticSPARTAN1's photo 2 has it (under the hearts and magic, kX / kY); "row": under
// her d-pad row's mark as rc2ui-hud2 places the row (CoopLocalDpadRow::kCrossX / RowY), should the two disagree.
enum class At : std::uint8_t { photo, row };
inline At AtFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_AGONY_AT")) {
    return value != nullptr && std::strcmp(value, "row") == 0 ? At::row : At::photo;
}

// ---- The game's values (GameDataList, flag_hash = Murmur3 x86 32 of the name; checked in the tests) -------------
namespace hash {
inline constexpr std::uint32_t kIsGet = 0xdd587ed8;       // IsGet.Item_AgonyStone (Bool)
inline constexpr std::uint32_t kResponse = 0xc1d95fe7;    // AgonyStoneResponse (Enum, default None, not saved)
inline constexpr std::uint32_t kNone = 0xb6eede09;        // its values: "None", "Weak", "Strong"
inline constexpr std::uint32_t kWeak = 0x6bca39bd;
inline constexpr std::uint32_t kStrong = 0xd2683395;
inline constexpr std::uint32_t kForceReact = 0x0887dc3c;  // AgonyStone_ForceReact (Bool; AgonyStoneReactArea sets it)
}  // namespace hash

enum class Response : std::uint8_t { none, weak, strong };
inline std::uint32_t HashOf(Response r) {
    return r == Response::strong ? hash::kStrong : r == Response::weak ? hash::kWeak : hash::kNone;
}
inline std::optional<Response> FromHash(std::uint32_t h) {
    if (h == hash::kNone) return Response::none;
    if (h == hash::kWeak) return Response::weak;
    if (h == hash::kStrong) return Response::strong;
    return std::nullopt;
}
inline const char* NameOf(Response r) { return r == Response::strong ? "strong" : r == Response::weak ? "weak" : "none"; }
inline const char* NameOf(const std::optional<Response>& r) { return r ? NameOf(*r) : "unknown"; }
// The stone piece's AS command (Armor_Child_AgonyStone.root.asb: Off, OffFade, OnFar, OnNear; its AI's states None,
// NoneFade, Far, Near) as the game's response: near Strong, far Weak. Nothing for a name it does not have.
inline std::optional<Response> FromCommand(std::string_view as) {
    if (as == "OnNear") return Response::strong;
    if (as == "OnFar") return Response::weak;
    if (as.empty() || as == "Off" || as == "OffFade") return Response::none;
    return std::nullopt;
}
// A piece's state from what was read of its AS command: nothing read (no command playing, or ANY part of the read
// failed: PlayerReader::read_animation cannot tell the two apart) is unknown, never none, so that player 1's keeper
// leaves the game's value alone (RC2's behaviour) instead of wiping his own Weak or Strong (review B1).
inline std::optional<Response> ResponseOf(const std::optional<std::string>& as) {
    return as ? FromCommand(*as) : std::nullopt;
}
// The stone piece's actor names (PlayerEquipmentActor of Item_AgonyStone: Child and Adult).
inline bool IsStone(std::string_view name) { return name == "Armor_Child_AgonyStone" || name == "Armor_Adult_AgonyStone"; }

// ---- A Player's stone piece ---------------------------------------------------------------------------------------
// The Player's EquipmentUser holds every piece it wears in 8 hand slots and 13 armor links, each {holder, id}; the
// holder's id must match and the piece be present (CoopPuppet::addr, coop/host/src/addresses.hpp: the same walk as
// CoopLocalSaria's PiecesOf and PlayerReader's read_link_name). Which link the stone takes is not known: all are looked in.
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

struct Piece {
    std::uint64_t actor = 0;
    std::string name;
    bool armor = true;   // an armor link (else a hand slot)
    int index = -1;      // its link or slot
    bool operator==(const Piece&) const = default;
};

// An actor name: printable ASCII, 0-ended within kMostNameChars, read in pieces that never cross 16 bytes.
inline std::optional<std::string> NameAt(const ReadFn& read, std::uint64_t at) {
    std::string name;
    while (name.size() <= kMostNameChars) {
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

// The stone piece `player` wears; nothing when it wears none (or its parts cannot be read).
inline std::optional<Piece> FindStone(const ReadFn& read, std::uint64_t player, const Offsets& o = {}) {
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
        if (!name || !IsStone(*name)) return std::nullopt;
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

// ---- Player 1's half: the game's value kept on his own state ------------------------------------------------------
// The stones set the value when their state changes (OneShotSetNonStructGameDataEnum). A difference between the game's
// value and his own state that lasts kSettleMs is her stone's doing (his own change shows in his piece's AS command a
// frame or two after his write): then his state is written. Not again within kRetryMs (the game's queue applies it on
// its next GameData update).
class P1Keeper {
public:
    static constexpr std::int64_t kSettleMs = 150;
    static constexpr std::int64_t kRetryMs = 400;
    // `owned`: the stone is had; `his`: his piece's state (nothing: unknown); `game`: the game's value (its hash).
    std::optional<std::uint32_t> Step(Mode mode, bool owned, std::optional<Response> his, std::optional<std::uint32_t> game,
                                      std::int64_t now_ms) {
        const std::optional<Response> shown = game ? FromHash(*game) : std::nullopt;
        if (mode != Mode::both || !owned || !his || !shown || *shown == *his) {
            since_ = -1;
            return std::nullopt;
        }
        if (since_ < 0 || *his != his_ || *shown != shown_) {   // (a new difference: wait for it to settle)
            since_ = now_ms, his_ = *his, shown_ = *shown;
            return std::nullopt;
        }
        if (now_ms - since_ < kSettleMs) return std::nullopt;
        if (wrote_ >= 0 && now_ms - wrote_ < kRetryMs) return std::nullopt;
        wrote_ = now_ms;
        writes_++;
        return HashOf(*his);
    }
    int Writes() const { return writes_; }

private:
    std::int64_t since_ = -1, wrote_ = -1;
    Response his_ = Response::none, shown_ = Response::none;
    int writes_ = 0;
};

// ---- Player 2's indicator over time (the game's EffectIn, WeakLoop, StrongLoop and a fade out) -------------------
// The game's own animation curves were not read from the layout: these timings are [guess], to be set beside the
// game's own in player 1's half (BUILD-READY.md still S3).
inline constexpr std::int64_t kInMs = 250, kOutMs = 300;
inline constexpr std::int64_t kWeakMs = 1200, kStrongMs = 500;   // one pulse
inline constexpr float kInScale = 1.25f;                         // the appear starts this big
inline constexpr float kWeakGlow[2] = {0.10f, 0.55f}, kStrongGlow[2] = {0.35f, 1.0f};
inline constexpr float kWeakRing = 0.5f, kStrongRing = 0.85f;    // the outline pulse's alpha at its start
inline constexpr float kRingGrow = 0.6f;                         // ... and how much bigger it ends

struct Look {
    float alpha = 0;        // the whole indicator
    float scale = 1;        // the whole indicator
    float glow = 0;         // the stone's glow and halo
    float ring_scale = 1;   // the outline pulse
    float ring_alpha = 0;
    Response loop = Response::none;   // the pulse it shows (weak or strong; none while fading out)
    bool Visible() const { return alpha > 0.0f; }
};

class Anim {
public:
    Look Step(Response target, std::int64_t now_ms) {
        if (target != Response::none) {
            if (!on_) {   // (appear: from what is left of a fade out)
                in_from_ = Alpha(now_ms);
                on_ = true;
                in_at_ = now_ms;
            }
            if (target != loop_ || loop_at_ < 0) loop_ = target, loop_at_ = now_ms;
        } else if (on_) {
            out_from_ = Alpha(now_ms);
            on_ = false;
            out_at_ = now_ms;
        }
        Look l;
        l.alpha = Alpha(now_ms);
        if (!on_ && !(l.alpha > 0.0f)) {   // (faded out)
            loop_at_ = -1;
            return Look{};
        }
        if (on_ && now_ms - in_at_ < kInMs) {
            const float t = std::clamp(static_cast<float>(now_ms - in_at_) / static_cast<float>(kInMs), 0.0f, 1.0f);
            const float e = 1.0f - (1.0f - t) * (1.0f - t);   // (ease out)
            l.scale = kInScale + (1.0f - kInScale) * e;
        }
        if (on_) {
            const bool strong = loop_ == Response::strong;
            const std::int64_t period = strong ? kStrongMs : kWeakMs;
            const std::int64_t t = std::max<std::int64_t>(0, now_ms - loop_at_) % period;
            const float p = static_cast<float>(t) / static_cast<float>(period);
            const float* g = strong ? kStrongGlow : kWeakGlow;
            l.glow = g[0] + (g[1] - g[0]) * (0.5f - 0.5f * std::cos(p * 6.2831853f));
            l.ring_scale = 1.0f + kRingGrow * p;
            l.ring_alpha = (strong ? kStrongRing : kWeakRing) * (1.0f - p);
            l.loop = loop_;
        }
        return l;
    }

private:
    float Alpha(std::int64_t now_ms) const {
        if (on_) {
            if (in_at_ < 0) return 1.0f;
            const float t = std::clamp(static_cast<float>(now_ms - in_at_) / static_cast<float>(kInMs), 0.0f, 1.0f);
            return in_from_ + (1.0f - in_from_) * t;
        }
        if (out_at_ < 0) return 0.0f;
        const float t = std::clamp(static_cast<float>(now_ms - out_at_) / static_cast<float>(kOutMs), 0.0f, 1.0f);
        return out_from_ * (1.0f - t);
    }
    bool on_ = false;
    std::int64_t in_at_ = -1, out_at_ = -1, loop_at_ = -1;
    float in_from_ = 0, out_from_ = 0;
    Response loop_ = Response::none;
};

// ---- Where it goes (the HUD grid, 1280 x 720, coop_local_hud.h) ---------------------------------------------------
// Measured on ChaoticSPARTAN1's photo 2 (a full 16:9 frame 1170 px across: 1.0947 grid units a pixel; its hearts 23.75 px apart =
// coop_local_hud.h's 26, the first one's middle at x 62 = kHeartX 68): the hexagon's middle at 87.5, 229 (199 px under
// the hearts' middle, with the magic bar shown and one row of hearts), 35 px across (38 here); the stone's icon about 24
// px. The hexagon fills 84 of AgonyStoneBase_00's 133 pixels across, so its picture is drawn kBasePx (38 / 0.63) square;
// the outline the same, the halo (the layout's P_BaseGlow_02: 0.85 x 260 of the base's 200) kHaloScale of it.
// Without the magic bar it is moved up by the bar's room (kMpGap + kMpH, as rc2ui-hud2's row) [guess: not in a photo];
// a second row of hearts moves it down a row.
inline constexpr float kX = 96.0f;
inline constexpr float kY = 254.0f;          // one row of hearts, no magic bar (268.8 with it, as in the photo)
inline constexpr float kBasePx = 60.0f;      // AgonyStoneBase_00's square (its hexagon 38 across)
inline constexpr float kIconPx = 27.0f;
inline constexpr float kHaloScale = 1.1f;    // the halo (AgonyStoneRing_00) around the hexagon
inline constexpr float kBelowRow = 96.0f;    // At::row: under the row's middle (photo 2: 88 px)
inline constexpr std::uint32_t kBaseAlpha = 0xE0u;   // the hexagon drawn dark (photo 2: almost black)

inline float CentreY(int max_life, int mp_max) {
    using namespace CoopLocalHud;
    float y = kY;
    if (max_life > 0) {
        const int hearts = std::clamp((max_life + 3) / 4, 0, kMostHearts);
        y += static_cast<float>(std::max(0, (hearts + kHeartsPerRow - 1) / kHeartsPerRow - 1)) * kHeartStep;
    }
    if (mp_max > 0) y += kMpGap + kMpH;
    return y;
}

struct State {
    bool owned = false;                               // IsGet.Item_AgonyStone
    std::optional<Response> p2;                       // her stone's state (nothing: no piece found or not read)
    CoopLocalHud::BLook b = CoopLocalHud::BLook::shown;   // her B button (hidden: the game's whole HUD is away)
    int max_life = -1, mp_max = -1;                   // her hearts and magic bar
};
// What her indicator should show now.
inline Response Target(const State& s) {
    if (!s.owned || s.b == CoopLocalHud::BLook::hidden || !s.p2) return Response::none;
    return *s.p2;
}

struct Pic {
    std::string file;   // the HUD pack's file
    Box at;
    std::uint32_t tint = 0xFFFFFFFFu;   // IM_COL32 order (0xAABBGGRR)
};

inline std::uint32_t White(float a) {
    const auto v = static_cast<std::uint32_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
    return (v << 24) | 0x00FFFFFFu;
}
inline std::uint32_t Black(float a) {
    return static_cast<std::uint32_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f) << 24;
}

// The pictures, back to front, in `hud` (player 2's HUD box); none when not visible or the box is empty.
inline std::vector<Pic> Place(const Box& hud, const State& s, const Look& look, At at = At::photo) {
    std::vector<Pic> out;
    if (!look.Visible() || !(hud.w > 0) || !(hud.h > 0)) return out;
    const float u = hud.h / CoopLocalHud::kGridH;
    float gx = kX, gy = CentreY(s.max_life, s.mp_max);
    if (at == At::row) {
        CoopLocalDpadRow::State r;
        r.max_life = s.max_life, r.mp_max = s.mp_max;
        gx = CoopLocalDpadRow::kCrossX, gy = CoopLocalDpadRow::RowY(r) + kBelowRow;
    }
    const float cx = hud.x + gx * u, cy = hud.y + gy * u;
    const auto square = [&](float size) { return Box{cx - size * u * 0.5f, cy - size * u * 0.5f, size * u, size * u}; };
    const float a = look.alpha, hex = kBasePx * look.scale;
    if (look.glow > 0.0f) out.push_back({"agony-halo.png", square(hex * kHaloScale), White(a * look.glow * 0.6f)});
    out.push_back({"agony-base.png", square(hex), Black(a * static_cast<float>(kBaseAlpha) / 255.0f)});
    if (look.ring_alpha > 0.0f) out.push_back({"agony-outline.png", square(hex * look.ring_scale), White(a * look.ring_alpha)});
    out.push_back({"icons/Item_AgonyStone.png", square(kIconPx * look.scale), White(a)});
    if (look.glow > 0.0f) out.push_back({"agony-glow.png", square(kIconPx * look.scale), White(a * look.glow)});
    return out;
}

// ---- From the calc thread to the draw thread ----------------------------------------------------------------------
struct Shared {
    bool owned = false;
    std::optional<Response> p2;
    bool operator==(const Shared&) const = default;
};
class Board {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    using Clock = std::chrono::steady_clock;
    void Set(const Shared& s, Clock::time_point now = Clock::now()) {
        std::lock_guard lock(m_);
        s_ = s, at_ = now, has_ = true;
    }
    void Clear() {
        std::lock_guard lock(m_);
        has_ = false;
    }
    std::optional<Shared> Get(Clock::time_point now = Clock::now()) const {
        std::lock_guard lock(m_);
        if (!has_ || now - at_ > std::chrono::milliseconds(kStaleMs)) return std::nullopt;
        return s_;
    }

private:
    mutable std::mutex m_;
    Shared s_;
    Clock::time_point at_{};
    bool has_ = false;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

}  // namespace CoopLocalAgony
