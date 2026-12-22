// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's hearts as the game draws its own (HUD-INVENTORY H01, ledger B048). Credit: ChaoticSPARTAN1.
//
// Player 1's half shows the game's own PlayerStatus_00 > Pa_HeartGauge_00 (fitted whole by the HUD site), so his rim,
// low-life pulse, new-heart animation and second row are the game's. Player 2's hearts are the module's
// (coop_local_hud.h Place). Until now they were plain: no double-defence rim, no low-life pulse, no new-heart animation,
// and the second row one heart-step down. This file holds what the game's layouts say about each (romfs
// UI/Layout2Archive/Common: PaHeartGauge_00, PaHeartGaugeChildGauge_00 / ChildNoGauge_00 / ChildBorn_00,
// PlayerStatus_00; read 2026-11-21 with the stream's tools/anims.py, panes.py, panefloats.py).
//
// The heart picture itself (how an empty heart looks at rest, ledger B072) is NOT this file's: stream rc2-auto-11
// owns it (heart-game-<q>.png: grey inside, thin dark-brown rim, no outline at rest, as the hardware shows). This file
// only draws over and under whatever heart picture the HUD draws, and moves or hides that picture during "Born"
// (hookshot/src/coop_local_hearts_fx_draw.h: Under before the HUD's pieces, Over after them).
//
// - Double defence: P_DoubleDefense_00 (HeartFrame_00, a gold frame) over every heart. Its "DefenceBorn" animation
//   ends with it at full alpha; it is shown while PlayerStatus.IsDefenseUP (0x56bbe07c, docs/items.md; shared by the one
//   save, so player 2 has it whenever player 1 has).
// - Low life: animation "Pinch" on P_Pinch_00 (HeartFrame_01, a thick frame): alpha 0 at frame 0, 0.85 at 10, 0 at 30,
//   looped every 60 frames. It is in EVERY heart's layout, and the game's stills show it round every heart, the empty
//   ones too (Coop-v3/rounds/saa6/p1one-2.png, P1 at 1 of 3: orange-brown ring at its bright moment; zd-both-1.png, the
//   same life: the ring at its dark moment). Its colour: the material colour could not be read from the layout here, so
//   the measured one is used, kPinchRgb = 154, 73, 48 (the ring's brightest pixels in p1one-2 / p1-2, also used by
//   rc2-auto-11).
// - A new heart container: PaHeartGaugeChildBorn_00 "Born", 140 frames: the heart's soft glow grows in (N_Born_00
//   alpha 0..36, scale 0 -> 0.8 at 36 -> 2.0 at 44 -> 1.0 at 54), the orange glow (HeartGlowW_00) rises 14..40 and fades
//   50..75, the red heart appears at 43..45, the sparkle (HeartKiraKira_00) shows 46..82.
// - The second row [inference, no still shows the game's own second row yet]: PlayerStatus_00's "HeartPos" moves
//   N_HeartPos_00 (the magic bar, d-pad row and the Stone of Agony under the hearts) from -30 to -90, 60 units of the
//   layout's 3840 x 2160 grid, and Pa_Born_00 sits 61 under the first row: so one row is taken as 60 units = 20 of the
//   module's 1280 x 720 grid. The module used 26 (the step across). The round's still h01-rows decides.
//
// [guess] The layout's animation frames are 1/60 s.
// [from the original game, not read in the remake] "Low life" is the original's rule (Health_IsCritical): at most 1
// heart with up to 5 containers, 1.5 with up to 10, 2 with up to 15, 2.75 above, and more than 0.
//
// One ring only: rc2-auto-11 also draws the low-life ring (its heart-ring.png). When its header
// (coop_local_heart_look.h) is in the tree, this file's pulse is OFF by default, so the two are never drawn together;
// LICHII_COOP_LOCAL_P2HEARTS_PINCH=all turns it on anyway (then turn auto-11's off: LICHII_COOP_LOCAL_P2_HEART_RING=0).
//
// Switches (all on by default; all of it acts only on player 2's HUD, which is drawn only while split with player 2 in
// play, so single player and the normal co-op launch are as before):
//   LICHII_COOP_LOCAL_P2HEARTS_FX=0       none of this file (player 2's hearts exactly as without it)
//   LICHII_COOP_LOCAL_P2HEARTS_ROW=0      the second row one heart-step (26) down, as before
//   LICHII_COOP_LOCAL_P2HEARTS_RIM=0      no double-defence rim
//   LICHII_COOP_LOCAL_P2HEARTS_PINCH=0    no low-life pulse; =all (or 1, on): on every heart (the default when
//                                         rc2-auto-11 is not in the tree); =filled: only on hearts holding life
//   LICHII_COOP_LOCAL_P2HEARTS_BORN=0     no new-heart animation
//
// Standard C++ only, so the tests build it.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <span>

namespace CoopLocalHeartsFx {

// ---- Switches ----------------------------------------------------------------------------------------------------

// rc2-auto-11's low-life ring is in this tree (its pure header): this file then leaves the ring to it by default.
#if defined(__has_include)
#if __has_include("coop_local_heart_look.h")
inline constexpr bool kRingElsewhere = true;
#else
inline constexpr bool kRingElsewhere = false;
#endif
#else
inline constexpr bool kRingElsewhere = false;
#endif

inline bool Is(const char* v, const char* w) { return v != nullptr && std::strcmp(v, w) == 0; }
inline bool Off(const char* v) { return Is(v, "0") || Is(v, "off"); }
inline bool AllOn(const char* v = std::getenv("LICHII_COOP_LOCAL_P2HEARTS_FX")) { return !Off(v); }
inline bool PartOn(const char* part, const char* all = std::getenv("LICHII_COOP_LOCAL_P2HEARTS_FX")) {
    return AllOn(all) && !Off(part);
}
enum class Pinch : std::uint8_t { off, filled, all };
// `ring_elsewhere`: another stream draws the ring (kRingElsewhere); then only an explicit all / 1 / on / filled draws it.
inline Pinch PinchFrom(const char* v = std::getenv("LICHII_COOP_LOCAL_P2HEARTS_PINCH"),
                       const char* all = std::getenv("LICHII_COOP_LOCAL_P2HEARTS_FX"),
                       bool ring_elsewhere = kRingElsewhere) {
    if (!AllOn(all) || Off(v)) return Pinch::off;
    if (Is(v, "filled")) return Pinch::filled;
    if (Is(v, "all") || Is(v, "1") || Is(v, "on")) return Pinch::all;
    return ring_elsewhere ? Pinch::off : Pinch::all;   // (unset or unknown: the game's look, every heart)
}

// What is on, read once (the draw thread lays out every frame).
struct Parts {
    bool row = true, rim = true, born = true;
    Pinch pinch = Pinch::all;
    bool Any() const { return row || rim || born || pinch != Pinch::off; }
    bool Drawn() const { return rim || born || pinch != Pinch::off; }   // (anything for the draw thread)
};
inline Parts PartsFromEnv() {
    Parts p;
    p.row = PartOn(std::getenv("LICHII_COOP_LOCAL_P2HEARTS_ROW"));
    p.rim = PartOn(std::getenv("LICHII_COOP_LOCAL_P2HEARTS_RIM"));
    p.born = PartOn(std::getenv("LICHII_COOP_LOCAL_P2HEARTS_BORN"));
    p.pinch = PinchFrom();
    return p;
}
inline const Parts& Now() {
    static const Parts parts = PartsFromEnv();
    return parts;
}

// ---- The second row ------------------------------------------------------------------------------------------------

inline constexpr float kRowStepGame = 20.0f;   // (60 of the layout's 3840 grid; the module's grid is 1280 x 720)
inline constexpr float kRowStepOld = 26.0f;    // (coop_local_hud.h kHeartStep: what RC2 used)
inline float RowStep(bool row_on) { return row_on ? kRowStepGame : kRowStepOld; }
inline float RowStep() { return RowStep(Now().row); }

// ---- The game's animation curves -----------------------------------------------------------------------------------

inline constexpr float kFps = 60.0f;   // [guess] the layout's frames per second

// One key: frame, value, slope (per frame). Two keys at one frame are a step. Before the first key: its value; after
// the last: its value. Between two keys: the cubic Hermite of their values and slopes (the Layout2 curve, kind 0).
struct Key {
    float frame, value, slope;
};
inline float Eval(std::span<const Key> keys, float f) {
    if (keys.empty()) return 0.0f;
    if (f <= keys.front().frame) return keys.front().value;
    for (std::size_t i = 0; i + 1 < keys.size(); i++) {
        const Key& a = keys[i];
        const Key& b = keys[i + 1];
        if (f >= b.frame) continue;
        const float h = b.frame - a.frame;
        if (!(h > 0)) continue;
        const float t = (f - a.frame) / h, t2 = t * t, t3 = t2 * t;
        return (2 * t3 - 3 * t2 + 1) * a.value + (t3 - 2 * t2 + t) * h * a.slope + (-2 * t3 + 3 * t2) * b.value +
               (t3 - t2) * h * b.slope;
    }
    return keys.back().value;
}

// PaHeartGaugeChildGauge_00 / ChildNoGauge_00 "Pinch": P_Pinch_00's alpha, looped every kPinchFrames.
inline constexpr float kPinchFrames = 60.0f;
inline constexpr std::array<Key, 3> kPinch{{{0, 0, 0}, {10, 0.85f, 0}, {30, 0, 0}}};

// PaHeartGaugeChildBorn_00 "Born" (140 frames): the curves as read (the targets' curve numbers in brackets).
inline constexpr float kBornFrames = 140.0f;
inline constexpr std::array<Key, 4> kBornAlpha{{{0, 0, 0}, {0, 0, 0.028f}, {36, 1, 0.028f}, {36, 1, 0}}};   // N_Born_00 [2]
inline constexpr std::array<Key, 6> kBornScale{{{0, 0, 0}, {0, 0, 0.022f}, {36, 0.8f, 0.041f}, {44, 2.0f, 0},
                                                {54, 1.0f, 0}, {140, 1.0f, 0}}};                          // N_Born_00 [3]
inline constexpr std::array<Key, 5> kBornGlowBase{{{0, 1, 0}, {40, 1, 0}, {50, 1, 0}, {75, 0, 0}, {120, 0, 0}}};   // [9]
inline constexpr std::array<Key, 7> kBornGlow{{{0, 0, 0}, {14, 0, 0.038f}, {40, 1, 0.038f}, {40, 1, 0}, {50, 1, 0},
                                               {75, 0, 0}, {120, 0, 0}}};                                 // P_Glow_00 [10]
inline constexpr std::array<Key, 2> kBornHeart{{{43, 0, 0}, {45, 1, 0}}};                                 // P_Heart_00 [14]
inline constexpr std::array<Key, 9> kBornKira{{{0, 0, 0}, {46, 0, 0}, {48, 0, 0.5f}, {48, 1, 0.5f}, {70, 1, -0.001f},
                                               {70, 0.99f, -0.001f}, {82, 0.99f, -0.083f}, {82, 0, -0.083f},
                                               {140, 0, 0}}};                                             // KiraKira_00 [0]

// ---- Low life ----------------------------------------------------------------------------------------------------

// Quarter hearts. True while life is low enough for the pulse (the original game's rule, see the top).
inline bool Critical(int life, int max_life) {
    if (life <= 0 || max_life <= 0) return false;
    const int limit = max_life <= 20 ? 4 : max_life <= 40 ? 6 : max_life <= 60 ? 8 : 11;
    return life <= limit;
}
// P_Pinch_00's alpha `ms` into the loop (any start: the loop runs while the life stays low).
inline float PinchAlpha(std::int64_t ms) {
    if (ms < 0) ms = 0;
    const float f = std::fmod(static_cast<float>(ms) * kFps / 1000.0f, kPinchFrames);
    return std::clamp(Eval(kPinch, f), 0.0f, 1.0f);
}
// The ring's strength to draw it with: the curve scaled to 1 at its peak, because kPinchRgb is the colour SEEN at the
// ring's brightest moment (a composite over the dark heart), not the picture's own colour at alpha 0.85.
inline constexpr float kPinchPeak = 0.85f;
inline float PinchStrength(std::int64_t ms) { return std::clamp(PinchAlpha(ms) / kPinchPeak, 0.0f, 1.0f); }

// ---- A new heart container -----------------------------------------------------------------------------------------

// The born heart `frame` frames into "Born" (frame >= kBornFrames: done, all 1 or 0).
struct BornLook {
    float scale = 1, alpha = 1;            // the whole group (N_Born_00)
    float heart = 1;                       // the red heart (P_Heart_00), under the group's alpha
    float glow_base = 0, glow = 0, kira = 0;
};
inline BornLook BornAt(float frame) {
    BornLook b;
    if (!(frame >= 0) || frame >= kBornFrames) return b;
    b.scale = std::max(0.0f, Eval(kBornScale, frame));
    b.alpha = std::clamp(Eval(kBornAlpha, frame), 0.0f, 1.0f);
    b.heart = std::clamp(Eval(kBornHeart, frame), 0.0f, 1.0f);
    b.glow_base = std::clamp(Eval(kBornGlowBase, frame), 0.0f, 1.0f);
    b.glow = std::clamp(Eval(kBornGlow, frame), 0.0f, 1.0f);
    b.kira = std::clamp(Eval(kBornKira, frame), 0.0f, 1.0f);
    return b;
}

// The calc thread's watch on player 2's Link's most hearts: a rise of exactly one container (4 quarters) on the same
// Link starts "Born" for the new last heart. The first read of a Link (a join, a new Link after a scene change or a
// respawn) and any other change start nothing.
class BornWatch {
public:
    // Returns the new heart's index (0-based) when one was just born.
    std::optional<int> Step(std::uint64_t actor, int max_life) {
        if (actor != actor_) actor_ = actor, last_ = -1;
        if (max_life <= 0) return std::nullopt;   // (not read: keep the last)
        std::optional<int> born;
        if (last_ > 0 && max_life == last_ + 4) born = (max_life + 3) / 4 - 1;
        last_ = max_life;
        return born;
    }

private:
    std::uint64_t actor_ = 0;
    int last_ = -1;
};

// ---- What the calc thread hands the draw thread ----------------------------------------------------------------------

struct Shared {
    bool defense_up = false;
    std::uint32_t born_seq = 0;   // one more for each new heart
    int born_index = -1;
    bool operator==(const Shared&) const = default;
};
class Board {
public:
    void SetDefense(bool on) {
        std::lock_guard lock(m_);
        s_.defense_up = on;
    }
    void Born(int index) {
        std::lock_guard lock(m_);
        s_.born_seq++, s_.born_index = index;
    }
    Shared Get() const {
        std::lock_guard lock(m_);
        return s_;
    }

private:
    mutable std::mutex m_;
    Shared s_;
};
inline Board& TheBoard() {
    static Board b;
    return b;
}

// The draw thread's clock for "Born": started on the first frame the HUD is drawn after the calc thread saw the new
// heart (the get-item event shows the whole picture, so the animation plays when player 2's half is back).
class BornClock {
public:
    // The frame of "Born" for heart `index` now, or nothing.
    std::optional<std::pair<int, float>> Step(const Shared& s, std::int64_t now_ms) {
        const bool first = !started_;
        started_ = true;
        if (s.born_seq != seen_) {
            seen_ = s.born_seq;
            if (!first && s.born_index >= 0) index_ = s.born_index, start_ = now_ms;   // (the first look: nothing old plays)
        }
        if (index_ < 0) return std::nullopt;
        const float f = static_cast<float>(now_ms - start_) * kFps / 1000.0f;
        if (f >= kBornFrames || f < 0) {
            index_ = -1;
            return std::nullopt;
        }
        return std::pair<int, float>{index_, f};
    }

private:
    std::uint32_t seen_ = 0;
    bool started_ = false;
    int index_ = -1;
    std::int64_t start_ = 0;
};

// ---- One heart this frame ------------------------------------------------------------------------------------------

struct Frame {
    bool rim = false;                 // double defence
    float pinch = 0;                  // the ring's strength now, 0..1 (0: not low or off)
    Pinch pinch_mode = Pinch::off;
    int born_index = -1;              // the heart being born, if any
    BornLook born;
};
inline Frame FrameFor(const Parts& parts, const Shared& s, int life, int max_life, std::int64_t now_ms,
                      std::optional<std::pair<int, float>> born) {
    Frame f;
    f.rim = parts.rim && s.defense_up;
    f.pinch_mode = parts.pinch;
    if (parts.pinch != Pinch::off && Critical(life, max_life)) f.pinch = PinchStrength(now_ms);
    if (parts.born && born) f.born_index = born->first, f.born = BornAt(born->second);
    return f;
}

// What to draw for heart `i` (0-based) holding `quarters` (0..4) of life.
struct HeartLook {
    float scale = 1;          // about the heart's centre
    float heart_alpha = 1;    // the heart picture itself
    float rim = 0, pinch = 0;
    float glow_base = 0, glow = 0, kira = 0;   // under (glows) and over (sparkle) the heart, "Born" only
};
inline HeartLook LookOf(const Frame& f, int i, int quarters) {
    HeartLook h;
    if (f.rim) h.rim = 1;
    if (f.pinch > 0 && (f.pinch_mode == Pinch::all || quarters > 0)) h.pinch = f.pinch;
    if (i == f.born_index) {
        h.scale = f.born.scale;
        h.heart_alpha = f.born.alpha * f.born.heart;
        h.rim *= f.born.alpha * f.born.heart;   // (P_DoubleDefense_00 appears with the heart, 43..45)
        h.pinch *= f.born.alpha * f.born.heart;
        h.glow_base = f.born.alpha * f.born.glow_base;
        h.glow = f.born.alpha * f.born.glow;
        h.kira = f.born.alpha * f.born.kira;
    }
    return h;
}

// A heart's box scaled about its centre.
struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};
inline Rect Scaled(const Rect& r, float s) {
    const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    return {cx - r.w * s * 0.5f, cy - r.h * s * 0.5f, r.w * s, r.h * s};
}
// The sparkle's box: KiraKira_00 is 160 units where the heart is 144, at (+12, +4) units (y up).
inline Rect KiraBox(const Rect& heart) {
    const float u = heart.w / 144.0f;
    Rect k = Scaled(heart, 160.0f / 144.0f);
    k.x += 12.0f * u, k.y -= 4.0f * u;
    return k;
}
// A tint with its alpha multiplied (alpha in the top byte, IM_COL32, as the overlay's draw_image takes it).
inline std::uint32_t WithAlpha(std::uint32_t tint, float a) {
    const float aa = std::clamp(a, 0.0f, 1.0f) * static_cast<float>((tint >> 24) & 0xFFu);
    return (tint & 0x00FFFFFFu) | (static_cast<std::uint32_t>(std::lround(aa)) << 24);
}
// The low-life ring's colour (measured, see the top), as a draw tint (IM_COL32: r | g << 8 | b << 16 | a << 24). The
// ring picture (heart-pinch.png) is a white mask, so this tint gives it the game's orange-brown.
inline constexpr std::uint32_t kPinchRgb = 154u | (73u << 8) | (48u << 16) | (0xFFu << 24);
// An overlay's tint: `tint` at strength `a`, faded with the heart piece's own alpha too (a dimmed HUD dims it as well).
inline std::uint32_t OverTint(std::uint32_t tint, float a, std::uint32_t piece_tint) {
    return WithAlpha(tint, a * static_cast<float>((piece_tint >> 24) & 0xFFu) / 255.0f);
}

// ---- Player 1's half: whose hearts the game's HUD can be showing (B021) ---------------------------------------------
// The game's own hearts in player 1's half are the game's HUD; which life it reads is not known [the HUD code was not
// read]. Its PlayerStatus.Life flag is a copy of a Link's life (docs/protocol.md). The log says which Link the copy
// follows whenever the two Links differ, so a round's still of player 1's half can be checked against his own life.
inline const char* Follows(std::optional<int> flag, std::optional<int> p1, std::optional<int> p2) {
    if (!flag || !p1 || !p2) return "not read";
    if (*p1 == *p2) return *flag == *p1 ? "both (the two Links are equal)" : "neither";
    if (*flag == *p1) return "player 1";
    if (*flag == *p2) return "PLAYER 2 (player 1's half may show her hearts)";
    return "neither";
}

}  // namespace CoopLocalHeartsFx
