// SPDX-License-Identifier: GPL-3.0-or-later
// Local split, ledger bug #2: adult Saria's Megaton Hammer in its held pose. Credit: ChaoticSPARTAN1.
//
// What was seen (rounds saa6 / saa7, adult-it-Hammer-*.p2): after the first swing she holds the hammer flat at her hip,
// her hand near its pommel and its head about 0.7 m out at thigh height, in or behind her left leg; the look never
// changes while she stands, walks or turns.
//
// Why (game data, romfs Model/Item_Hammer*.bfres, read 2026-11-21):
//   - The hammer's model has two bones: Root (the grip, what a hand holds) and Skl_Root, which carries the whole mesh
//     (its only rigid bone). At the model's bind Skl_Root sits 0.555 m out along Root's z, unturned, full size: the
//     grip is then near the pommel and the head 0.7 to 1.0 m out.
//   - Held in play, the hammer plays Item_Hammer_Animation `Pose_Common`, one frame: Skl_Root 0.064 m below the grip,
//     turned (euler -1.933, 0.561, -1.506) and drawn at 0.8. The grip is then just under the head.
//   - Saria's piece is her puppet's own copy (worn as a sub weapon, bound by the game to her Weapon_L); the regrip
//     (coop_local_held.h H1) puts its ROOT on her Weapon_R with her Player's grip and moves every entry rigidly ("the
//     copy keeps its own shape"). Her copy never got Pose_Common, so its Skl_Root stays at the bind: the stills show
//     her hand near the pommel, which only the bind gives (with Pose_Common the hand is under the head).
//   - Checked against her pose: the angle between her Weapon_L and Weapon_R turns that the attach probe printed
//     (34.1 deg in Wait, 33.5 to 34.2 in Move) is adult Link's Pose_Hammer / Pose_Hammer_Run (34.1 / 34.2 deg, romfs
//     Player_Adult_03_Animation), so her arms already hold the hammer as Link's do. Only the piece's shape is wrong.
//   - With adult Link's Pose_Hammer hand: Pose_Common puts the head at chest height by the left shoulder and the
//     pommel near the ground (upright at the side); the bind puts the head 0.6 m up and 0.73 m out (flat, at the
//     legs). The tests below check both against these numbers.
//
// Fix (LICHII_COOP_LOCAL_HAMMER_SHAPE): before the regrip, every entry of her copy past its root is given the shape
// the held hammer has, in its root's frame, and written; the regrip then moves it as it is.
//   auto   (default) her Player's own piece's shape when it is read and is not the bind itself, else the game's
//          Pose_Common values above (her Player is hidden, so its piece may never get its pose).
//   player her Player's piece's shape only (nothing when it is not read).
//   game   the romfs Pose_Common values only.
//   0      off: RC2 exactly (not even a read).
// LICHII_COOP_LOCAL_HAMMER_SHAPE_LOG=0: no `hammer shape` lines. Only pieces named *Hammer*; only her copy's
// own matrices (never her Player's piece, never Link's); nothing when her copy already has the shape.
//
// Standard C++ only, tested in tests/lichii/local_piece_shape_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_held.h"

namespace CoopLocalPieceShape {

using M4 = CoopLocalHeld::M4;   // a skeleton world entry: rows, p' = p * M, the place in [12..14]
using V3 = CoopLocalHeld::V3;
using Quat = std::array<float, 4>;   // x, y, z, w

enum class Mode : std::uint8_t { off, automatic, player, game };

struct Switches {
    Mode mode = Mode::automatic;   // LICHII_COOP_LOCAL_HAMMER_SHAPE = auto | player | game | 0
    bool log = true;               // LICHII_COOP_LOCAL_HAMMER_SHAPE_LOG=0
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        Switches s;
        if (const char* v = get("LICHII_COOP_LOCAL_HAMMER_SHAPE"); v != nullptr && *v != 0) {
            const std::string_view m(v);
            if (m == "0" || m == "off") s.mode = Mode::off;
            else if (m == "player") s.mode = Mode::player;
            else if (m == "game") s.mode = Mode::game;
            // (anything else, "auto" or "1" too: the default)
        }
        if (const char* v = get("LICHII_COOP_LOCAL_HAMMER_SHAPE_LOG"); v != nullptr && std::strcmp(v, "0") == 0) s.log = false;
        return s;
    }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}
inline const char* Text(Mode m) {
    switch (m) {
    case Mode::off: return "off";
    case Mode::automatic: return "auto";
    case Mode::player: return "player";
    case Mode::game: return "game";
    }
    return "";
}

// The pieces this is for: the Megaton Hammer (Weapon_Hammer; Item_Hammer is its model).
inline bool Applies(std::string_view name) { return name.find("Hammer") != std::string_view::npos; }

// --- the game's values (romfs, 2026-11-21) ----------------------------------------------------------------------------
// Item_Hammer_Animation.anim.bfres, `Pose_Common`, bone Skl_Root (Root: identity).
inline constexpr std::array<float, 3> kHeldEuler{-1.93255615234375f, 0.5605812668800354f, -1.5060639381408691f};
inline constexpr V3 kHeldPlace{0.0f, -0.064f, 0.0f};
inline constexpr float kHeldScale = 0.8f;
// Item_Hammer.Item_Hammer.bfres: Skl_Root's bind (identity turn, full size).
inline constexpr V3 kBindPlace{0.0f, 0.0f, 0.555f};

// The game's euler bones: R = Rz * Ry * Rx (column vectors), as CoopPose's EulerXYZ.
inline Quat EulerXyz(float x, float y, float z) {
    const float cx = std::cos(x * 0.5f), sx = std::sin(x * 0.5f), cy = std::cos(y * 0.5f), sy = std::sin(y * 0.5f),
                cz = std::cos(z * 0.5f), sz = std::sin(z * 0.5f);
    // qz * qy * qx
    return {sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz, cx * cy * cz + sx * sy * sz};
}
// A local entry in the world arrays' form (rows: p' = p * M): scale, then the turn, then the place.
inline M4 FromTrs(const Quat& q_in, const V3& t, float s) {
    const float n = std::sqrt(q_in[0] * q_in[0] + q_in[1] * q_in[1] + q_in[2] * q_in[2] + q_in[3] * q_in[3]);
    const Quat q = n > 0 ? Quat{q_in[0] / n, q_in[1] / n, q_in[2] / n, q_in[3] / n} : Quat{0, 0, 0, 1};
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    // the column-vector rotation R; the rows form takes its transpose
    const float r[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
                           {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
                           {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
    M4 m{};
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++) m[static_cast<std::size_t>(row * 4 + col)] = s * r[col][row];
    m[12] = t[0], m[13] = t[1], m[14] = t[2], m[15] = 1.0f;
    return m;
}
inline M4 HammerHeld() { return FromTrs(EulerXyz(kHeldEuler[0], kHeldEuler[1], kHeldEuler[2]), kHeldPlace, kHeldScale); }
inline M4 HammerBind() { return FromTrs(Quat{0, 0, 0, 1}, kBindPlace, 1.0f); }

// --- shapes ----------------------------------------------------------------------------------------------------------
// Each entry past the root in the root's frame (entry i = shape[i] * root; shape[0] is the identity). None: a flat
// root or a number that is not one.
inline std::optional<std::vector<M4>> ShapeOf(const std::vector<M4>& world) {
    if (world.empty()) return std::nullopt;
    for (const M4& m : world)
        if (!CoopLocalHeld::Finite(m)) return std::nullopt;
    const auto inv = CoopLocalHeld::Inverse(world[0]);
    if (!inv) return std::nullopt;
    std::vector<M4> out(world.size());
    out[0] = FromTrs(Quat{0, 0, 0, 1}, V3{0, 0, 0}, 1.0f);
    for (std::size_t i = 1; i < world.size(); i++) {
        out[i] = CoopLocalHeld::Mul(world[i], *inv);
        if (!CoopLocalHeld::Finite(out[i])) return std::nullopt;
    }
    return out;
}
// A shape entry, said: its place's length, its turn (degrees, from the identity) and its scale (mean row length).
struct Look {
    float place = 0, turn = 0, scale = 1;
};
inline Look LookOf(const M4& m) {
    Look k;
    k.place = std::sqrt(m[12] * m[12] + m[13] * m[13] + m[14] * m[14]);
    float row[3];
    for (int r = 0; r < 3; r++)
        row[r] = std::sqrt(m[static_cast<std::size_t>(r * 4)] * m[static_cast<std::size_t>(r * 4)] +
                           m[static_cast<std::size_t>(r * 4 + 1)] * m[static_cast<std::size_t>(r * 4 + 1)] +
                           m[static_cast<std::size_t>(r * 4 + 2)] * m[static_cast<std::size_t>(r * 4 + 2)]);
    k.scale = (row[0] + row[1] + row[2]) / 3.0f;
    if (row[0] > 0 && row[1] > 0 && row[2] > 0) {
        const float tr = m[0] / row[0] + m[5] / row[1] + m[10] / row[2];
        k.turn = std::acos(std::clamp((tr - 1.0f) * 0.5f, -1.0f, 1.0f)) * 57.2957795f;
    }
    return k;
}
// Two shape entries alike: places within `place` m, the turn between them within `turn` degrees, scales within `scale`.
inline bool Alike(const M4& a, const M4& b, float place = 0.01f, float turn = 2.0f, float scale = 0.02f) {
    if (std::fabs(a[12] - b[12]) > place || std::fabs(a[13] - b[13]) > place || std::fabs(a[14] - b[14]) > place) return false;
    const Look la = LookOf(a), lb = LookOf(b);
    if (std::fabs(la.scale - lb.scale) > scale || la.scale <= 0 || lb.scale <= 0) return false;
    // the turn between them: a's normalised rows against b's
    float tr = 0;
    for (int r = 0; r < 3; r++) {
        float na = 0, nb = 0, dot = 0;
        for (int c = 0; c < 3; c++) {
            const float x = a[static_cast<std::size_t>(r * 4 + c)], y = b[static_cast<std::size_t>(r * 4 + c)];
            na += x * x, nb += y * y, dot += x * y;
        }
        tr += dot / std::sqrt(na * nb);
    }
    return std::acos(std::clamp((tr - 1.0f) * 0.5f, -1.0f, 1.0f)) * 57.2957795f <= turn;
}

enum class From : std::uint8_t { none, player, game };
inline const char* Text(From f) {
    switch (f) {
    case From::none: return "none";
    case From::player: return "her Player's piece";
    case From::game: return "the game's Pose_Common";
    }
    return "";
}
// What her Player's piece showed: not read (no array, another bone count, a bad number), at its bind, or posed.
enum class Source : std::uint8_t { unread, bind, posed };
inline const char* Text(Source s) {
    switch (s) {
    case Source::unread: return "not read";
    case Source::bind: return "at its bind";
    case Source::posed: return "posed";
    }
    return "";
}

struct Result {
    From from = From::none;
    bool changed = false;          // entries differ from her copy's: write them
    std::vector<M4> entries;       // her copy's world array to write (entry 0, the root, as it was)
    Source player = Source::unread;
    std::optional<M4> before, after;   // her copy's Skl_Root (entry 1) in its root's frame, and what it is given
};

// Her copy's world array `copy` (as the game drew it this frame) and her Player's piece's `player` (empty: not read).
inline Result Shape(const Switches& sw, std::string_view name, const std::vector<M4>& copy, const std::vector<M4>& player) {
    Result r;
    r.entries = copy;
    if (sw.mode == Mode::off || !Applies(name) || copy.size() < 2) return r;
    const auto mine = ShapeOf(copy);
    if (!mine) return r;
    r.before = (*mine)[1];
    std::optional<std::vector<M4>> theirs;
    if (player.size() == copy.size()) theirs = ShapeOf(player);
    if (theirs) r.player = Alike((*theirs)[1], HammerBind()) ? Source::bind : Source::posed;
    std::vector<M4> target;
    if ((sw.mode == Mode::player && theirs) || (sw.mode == Mode::automatic && theirs && r.player == Source::posed)) {
        target = *theirs, r.from = From::player;
    } else if ((sw.mode == Mode::game || sw.mode == Mode::automatic) && copy.size() == 2) {
        target = {(*mine)[0], HammerHeld()}, r.from = From::game;
    } else {
        return r;
    }
    r.after = target[1];
    bool same = true;
    for (std::size_t i = 1; i < copy.size(); i++)
        if (!Alike((*mine)[i], target[i], 0.002f, 0.5f, 0.005f)) same = false;
    if (same) return r;   // (already in that shape: nothing written)
    for (std::size_t i = 1; i < copy.size(); i++) {
        const M4 e = CoopLocalHeld::Mul(target[i], copy[0]);
        if (!CoopLocalHeld::Finite(e)) {
            r.entries = copy;
            r.from = From::none;
            return r;
        }
        r.entries[i] = e;
        r.entries[i][3] = copy[i][3], r.entries[i][7] = copy[i][7], r.entries[i][11] = copy[i][11], r.entries[i][15] = copy[i][15];
    }
    r.changed = true;
    return r;
}

}  // namespace CoopLocalPieceShape
