// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op (split screen): what a local Saria's own fairy knows of her owner and of the world besides her owner's
// place (coop_local_fairy_flight.h flies her with it). Credit: ChaoticSPARTAN1.
//
// 1. What her owner is doing, from her owner's OWN Player's animation command (the game's AS command in its main
//    slot, read as player 2's HUD reads it for the B button, coop_local_hud_game.h). Seen in a game for player 2
//    (rounds ff1, fc1, 2026-11-20): Wait, Move, Brake, Slide, SwimMove, SwimWait, SwimRiseEnd, SwimLockOnWait,
//    SwimLockOnMove, CliffHoldJump, CliffHoldFall, CliffHoldBackFall, Grab, LockOnWait, LockOnMove.
//      swim: she swims (her Player's place is then under the water: 108.8 where the shallow bed she wades on is
//            108.95). Her fairy keeps a small circle higher over her, and does not lead.
//      hold: she hangs from, climbs or drops off an edge, a ladder or a wall, jumps, falls or slides. Her fairy waits
//            over her head, and does not lead.
//      ground / unknown: as before.
// 2. A floor memory. The module cannot cast the game's rays (coop_local_split.h; the game's own ray down, at
//    main+0x2933a90 to 0x2933bd8, is a query object with virtual calls and is not called from here), so her fairy
//    cannot ask what is under a point. She remembers instead where a local player's feet have stood, and leads only
//    over ground that is known and level with her owner's feet: over ground nobody has walked, or over a drop that is
//    known, she stays by her owner. So she never hangs out past an edge her owner walks up to for the first time.
// 3. Her owner's picture: where a point of the world lands in her owner's own camera, so that her fairy rests where
//    her owner can see her (not between her camera and her face, not outside her picture when her camera is pulled
//    in), and so that her owner's Z-target is taken from what is in her picture.
// 4. The Navi watch (the probe, reads only): where the game's own Navi is each frame against both players, the
//    game's lock-on cursor and player 2's own target, said to the log when it changes, with a line in capitals when
//    Navi is at player 2's target or by player 2, and a count of every hold of player 2's own target
//    (tools/flight-check.sh navi-owner asks for frames counted "away", not only for no capitals).
// 5. Her colour: the game's own per-model colour (coop_colors.h, the hit flash's four floats on HER actor's own model
//    object) in the Kokiri fairies' colour. An allow-list (MayColour): only an actor of the pack's own fairy kind,
//    present, named as its slot, in the scene it was made in, whose model object no other actor of the scene has
//    (so not Navi's, wherever Navi is and whether or not she is known). Nothing else is ever written.
//
// Plain logic only (no game, no emulator): tests/lichii/local_fairy_fix2_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace CoopLocalFairySense {

using Vec3 = std::array<float, 3>;
using Vec3d = std::array<double, 3>;

// --- 1. What her owner is doing ---------------------------------------------------------------------------------------

enum class OwnerState : std::uint8_t { unknown, ground, swim, hold };
constexpr const char* StateText(OwnerState s) {
    return s == OwnerState::ground ? "ground" : s == OwnerState::swim ? "swim" : s == OwnerState::hold ? "hold" : "unknown";
}
constexpr bool Starts(std::string_view s, std::string_view head) {
    return s.size() >= head.size() && s.substr(0, head.size()) == head;
}
// By the command's name (AS/Player_Child and Player_Adult; the heads are coop_local_hud.h BOf's, proven for Swim* and
// CliffHold* in a game). "" (not read): unknown.
constexpr OwnerState StateOf(std::string_view command) {
    if (command.empty()) return OwnerState::unknown;
    for (const std::string_view head : {"Swim", "EvtSwim", "Float", "Dive"}) {
        if (Starts(command, head)) return OwnerState::swim;
    }
    for (const std::string_view head : {"Climb", "Ladder", "CliffHold", "Jump", "Fall", "Slide", "Hang", "Land"}) {
        if (Starts(command, head)) return OwnerState::hold;
    }
    return OwnerState::ground;
}

// From the calc thread (coop_local_fairy_game.h) to the present thread (the pilot). Any thread.
class StateShelf {
public:
    static constexpr std::uint64_t kFreshMs = 500;
    void Offer(int player, std::string_view command, std::uint64_t now_ms) {
        std::lock_guard lock(mutex_);
        One& one = ones_[player];
        one.command.assign(command);
        one.ms = now_ms == 0 ? 1 : now_ms;
    }
    // Her state now; unknown when nothing fresh was read.
    OwnerState Of(int player, std::uint64_t now_ms, std::string* command = nullptr) const {
        std::lock_guard lock(mutex_);
        const auto it = ones_.find(player);
        if (it == ones_.end() || it->second.ms == 0 || now_ms - std::min(now_ms, it->second.ms) > kFreshMs) {
            return OwnerState::unknown;
        }
        if (command != nullptr) *command = it->second.command;
        return StateOf(it->second.command);
    }
    void Clear() {
        std::lock_guard lock(mutex_);
        ones_.clear();
    }

private:
    struct One {
        std::string command;
        std::uint64_t ms = 0;
    };
    mutable std::mutex mutex_;
    std::map<int, One> ones_;
};
inline StateShelf& TheStates() {
    static StateShelf shelf;
    return shelf;
}

// --- 2. The floor memory ------------------------------------------------------------------------------------------------

struct FloorSettings {
    float cell = 0.5f;        // units: the grid
    float level = 0.6f;       // a known floor within this of her owner's feet is level with her
    float probe = 0.25f;      // the step along her lead
    std::size_t most = 8192;  // cells kept (then all are forgotten: a new start)
};

class FloorMemory {
public:
    explicit FloorMemory(FloorSettings s = {}) : s_(s) {}

    // A local player's feet stand here.
    void Note(const Vec3& feet) {
        if (!std::isfinite(feet[0] + feet[1] + feet[2])) return;
        if (cells_.size() >= s_.most) cells_.clear();
        cells_[Key(feet[0], feet[2])] = feet[1];
    }
    // The floor's height here, when a player has stood in this cell.
    std::optional<float> At(float x, float z) const {
        const auto it = cells_.find(Key(x, z));
        return it != cells_.end() ? std::optional<float>(it->second) : std::nullopt;
    }
    // How far from `feet` along the unit way (dx, dz) the floor is known and level, up to `want`: her lead's most.
    float Clear(const Vec3& feet, float dx, float dz, float want) const {
        if (!(want > 0.0f)) return 0.0f;
        float ok = 0.0f;
        for (float d = s_.probe; d <= want + 1.0e-4f; d += s_.probe) {
            const std::optional<float> y = At(feet[0] + dx * d, feet[2] + dz * d);
            if (!y || std::fabs(*y - feet[1]) > s_.level) break;
            ok = d;
        }
        return std::min(ok, want);
    }
    void Forget() { cells_.clear(); }
    std::size_t size() const { return cells_.size(); }
    const FloorSettings& settings() const { return s_; }

private:
    std::int64_t Key(float x, float z) const {
        const auto c = [this](float v) { return static_cast<std::int64_t>(std::floor(v / s_.cell)); };
        return (c(x) << 32) ^ (c(z) & 0xffffffffLL);
    }
    FloorSettings s_;
    std::unordered_map<std::int64_t, float> cells_;
};

// Whether a walker's feet are on a floor now, from its place alone (player 1, whose command is not read here): its
// height has been steady for a moment.
class Walker {
public:
    // True when `feet` may be noted as floor.
    bool Step(const Vec3& feet, std::uint64_t now_ms) {
        if (!std::isfinite(feet[0] + feet[1] + feet[2])) {
            started_ = false;
            return false;
        }
        bool calm = false;
        if (started_ && now_ms > ms_) {
            const float dt = static_cast<float>(now_ms - ms_) / 1000.0f;
            const float vy = std::fabs(feet[1] - y_) / dt;
            calm_s_ = (dt <= 0.25f && vy < 1.0f) ? calm_s_ + dt : 0.0f;
            calm = calm_s_ >= 0.3f;
        }
        started_ = true;
        y_ = feet[1];
        ms_ = now_ms;
        return calm;
    }

private:
    bool started_ = false;
    float y_ = 0.0f, calm_s_ = 0.0f;
    std::uint64_t ms_ = 0;
};

// --- 3. Her owner's picture -----------------------------------------------------------------------------------------------

// Where a point of the world lands in a view (fractions of the view, y down; nullopt behind the eye), for a camera
// at `eye` looking at `target` with the vertical angle `fov_y` (radians) and the view's own shape. The axes are
// coop_look_view.cpp's (the game's views: yaw as atan2(x, z) of the way from the target to the eye).
inline std::optional<std::array<double, 2>> ProjectTo(const Vec3d& eye, const Vec3d& target, const Vec3d& point,
                                                      double aspect, double fov_y, double* depth_out = nullptr) {
    const double bx = eye[0] - target[0], by = eye[1] - target[1], bz = eye[2] - target[2];
    const double flat = std::hypot(bx, bz);
    if (!(flat + std::fabs(by) > 1e-6) || !(aspect > 0.0) || !(fov_y > 0.0)) return std::nullopt;
    const double yaw = std::atan2(bx, bz), pitch = std::atan2(by, flat);
    const double sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
    const Vec3d right{cy, 0, -sy}, up{-sp * sy, cp, -sp * cy}, back{cp * sy, sp, cp * cy};
    const Vec3d p{point[0] - eye[0], point[1] - eye[1], point[2] - eye[2]};
    const auto dot = [](const Vec3d& a, const Vec3d& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const double depth = -dot(back, p), t = std::tan(fov_y * 0.5);
    if (!(depth > 0.3)) return std::nullopt;
    const double nx = dot(right, p) / (depth * t * aspect), ny = dot(up, p) / (depth * t);
    if (!std::isfinite(nx + ny)) return std::nullopt;
    if (depth_out != nullptr) *depth_out = depth;
    return std::array<double, 2>{(nx + 1.0) * 0.5, (1.0 - ny) * 0.5};
}

// Her owner's camera this frame, as far as it is known.
struct View {
    Vec3d eye{}, target{};
    double aspect = 960.0 / 1080.0;   // her part's shape (side by side at 16:9 until the draw thread says)
    double fov_deg = 45.0;

    std::optional<std::array<double, 2>> At(const Vec3& p, double* depth = nullptr) const {
        return ProjectTo(eye, target, Vec3d{p[0], p[1], p[2]}, aspect, fov_deg * 3.14159265358979323846 / 180.0, depth);
    }
    // Inside her picture, `margin` (a fraction of the picture) from its edges, and not nearer than `near` to her eye.
    bool Sees(const Vec3& p, double margin = 0.0, double near = 0.3) const {
        double depth = 0.0;
        const auto at = At(p, &depth);
        return at && depth >= near && (*at)[0] >= margin && (*at)[0] <= 1.0 - margin && (*at)[1] >= margin &&
               (*at)[1] <= 1.0 - margin;
    }
};

// Where her fairy should be so that her owner sees her: `goal` if her owner's picture holds it, else the nearest
// point to it on the way back to `anchor` (her owner's head) that it holds; `goal` when not even the anchor is seen.
inline Vec3 KeepInView(const View& view, const Vec3& anchor, const Vec3& goal, double margin = 0.06, double near = 0.9) {
    if (view.Sees(goal, margin, near)) return goal;
    if (!view.Sees(anchor, 0.0, 0.3)) return goal;
    Vec3 best = anchor;
    for (int i = 7; i >= 1; --i) {
        const float s = static_cast<float>(i) / 8.0f;
        const Vec3 p{anchor[0] + (goal[0] - anchor[0]) * s, anchor[1] + (goal[1] - anchor[1]) * s,
                     anchor[2] + (goal[2] - anchor[2]) * s};
        if (view.Sees(p, margin, near)) {
            best = p;
            break;
        }
    }
    return best;
}

// A circle's angle kept out of the part of the circle that lies between her owner's head and her owner's own camera
// (`half` radians each side of the way to the eye): there her fairy would cover her owner's face in her owner's own
// picture (2026-11-16: "Saria's fairy covered her face in every shot"). `angle`: where on the circle she would be
// (x = cos, z = sin), growing with time. The rest of the circle is flown to and fro instead, with no jump: the same
// angle goes on to the part's far edge and comes back.
inline float ClearOfFace(float angle, const Vec3& head, const Vec3& eye, float half) {
    constexpr float kPi = 3.14159265358979f;
    const float ex = eye[0] - head[0], ez = eye[2] - head[2];
    if (!(half > 0.0f) || !(half < kPi - 0.05f) || !(std::hypot(ex, ez) > 0.2f) || !std::isfinite(angle)) {
        return angle;   // (her camera right over her: no such part)
    }
    const float to_eye = std::atan2(ez, ex);
    const float open = 2.0f * kPi - 2.0f * half;   // the part she may be in, from to_eye + half on
    float a = std::fmod(angle, 2.0f * open);
    if (a < 0.0f) a += 2.0f * open;
    if (a > open) a = 2.0f * open - a;
    return to_eye + half + a;
}

// --- 4. The Navi watch (the probe) ------------------------------------------------------------------------------------

inline float Far(const Vec3& a, const Vec3& b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
// Over the ground only (a fairy flies over a thing's head, however tall the thing is).
inline float Flat(const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[2] - b[2]); }

// (review 2, B1) "At a thing" is measured over the ground with a band of height, the SAME for both players' targets:
// a fairy over a tall thing's head (an adult, a ReDead) is at it, as one at a child's head is.
struct NaviSettings {
    float at_flat = 2.5f;      // Navi within this of a target over the ground (either player's target): at it,
    float below = 1.5f;        //   when she is not more than this under its feet
    float above = 6.0f;        //   nor more than this over its feet
    float cursor_band = 6.0f;  // the game's cursor (its height over its thing is not known): this far over or under it
    float nearer = 0.3f;       // "at player 1's own target rather than player 2's": not farther from it than this
    float by_flat = 1.6f;      // Navi within this of a player over the ground: by that player,
    float by_below = 0.5f;     //   when she is not more than this under that player's feet
    float by_above = 3.5f;     //   nor more than this over them (an adult's head and a little)
    float apart = 3.0f;        // the two players this far apart: "by player 2" can be told
    float hold_s = 0.5f;       // for this long before a capital line is said
    float every_s = 1.0f;      // a place line this often at most while a Z is held (0: every frame, always)
};
// LICHII_COOP_LOCAL_FAIRY_PROBE: "2": Navi's place every frame; any other value: once a second while a Z is held.
inline NaviSettings NaviSettingsFor(std::string_view probe) {
    NaviSettings s;
    if (probe == "2") s.every_s = 0.0f;
    return s;
}

// What is known in one frame (the calc thread). None: not read.
struct NaviFrame {
    std::optional<Vec3> navi;        // the game's own Npc_Navi
    std::optional<Vec3> p1, p2;      // the two players' feet
    std::optional<Vec3> cursor;      // the game's lock-on cursor (player 1's with the Z guard)
    std::optional<Vec3> p2_target;   // player 2's own target (her fairy's): its feet
    // (fix round 3, LICHII_COOP_LOCAL_FAIRY_PROBE_P1) While player 1 holds Z: the thing in front of HIM by the same
    // rules her pick uses (the module's own pick from his place and facing, not the game's): its feet. Rounds fx1 and
    // fx2r never saw the game's cursor, so this is the second, independent proof that Navi goes to player 1's target.
    std::optional<Vec3> p1_thing;
    bool z1 = false, z2 = false;
    std::uint64_t now_ms = 0;
};

// Navi's place against everything, each frame; lines when something changes. Every frame in which player 2 holds a
// target of her own (her Z down and her fairy has a target) and Navi is seen is ONE of three:
//   away         Navi is not at player 2's target.
//   AT IT        Navi is at player 2's target, and neither excuse below holds. After hold_s in a row, in capitals:
//                  NAVI IS AT PLAYER 2'S TARGET
//   cannot tell  Navi is at player 2's target, but she is also by player 1 himself (he stands there), or player 1
//                holds his own Z and his cursor is as near to her over the ground as player 2's target is (the two
//                targets are one thing, or side by side). Counted and said; never counted as "away".
// Nothing else excuses her: not that player 1 stands near player 2's target while Navi is not by him, not a cursor
// near it that she is farther from, not a cursor read while player 1's Z is up.
//   NAVI IS BY PLAYER 2            she is by player 2 and not by player 1 (the players apart), nobody's Z held, for
//                                  2 s: the game's Navi follows the wrong Player.
// The good lines are in small letters: "Navi is at player 1's target", "Navi stays away from player 2's target".
// When player 2 lets her target go, one line counts that hold (tools/flight-check.sh navi-owner and the round's
// zdiff step ask for frames counted "away": a round in which her Z took nothing proves nothing and does not pass):
//   Navi watch: player 2's own target was held N frames with Navi seen: away A, at it B, cannot tell U, nearest D
class NaviWatch {
public:
    explicit NaviWatch(NaviSettings s = {}) : s_(s) {}

    // Navi at a thing whose feet are at `feet`.
    bool AtThing(const Vec3& navi, const Vec3& feet) const {
        const float dy = navi[1] - feet[1];
        return Flat(navi, feet) <= s_.at_flat && dy >= -s_.below && dy <= s_.above;
    }
    // Navi at the game's lock-on cursor (the same reach over the ground as AtThing).
    bool AtCursor(const Vec3& navi, const Vec3& cursor) const {
        return Flat(navi, cursor) <= s_.at_flat && std::fabs(navi[1] - cursor[1]) <= s_.cursor_band;
    }
    // Navi by a player whose feet are at `feet`.
    bool By(const Vec3& navi, const Vec3& feet) const {
        const float dy = navi[1] - feet[1];
        return Flat(navi, feet) <= s_.by_flat && dy >= -s_.by_below && dy <= s_.by_above;
    }

    std::vector<std::string> Step(const NaviFrame& f) {
        std::vector<std::string> lines;
        float dt = 0.0f;
        if (started_ && f.now_ms > ms_) dt = std::min(static_cast<float>(f.now_ms - ms_) / 1000.0f, 0.25f);
        started_ = true;
        ms_ = f.now_ms;
        ++frames_;
        if (!f.navi) {
            if (had_navi_) lines.push_back("local co-op: fairy probe: Navi: not found (no Npc_Navi in the scene now)");
            had_navi_ = false;
            at_p2_s_ = by_p2_s_ = at_p1_s_ = away_s_ = unclear_s_ = 0.0f;
            EndHold(lines);
            EndHold1(lines);
            return lines;
        }
        if (!had_navi_) lines.push_back("local co-op: fairy probe: Navi: found, watched each frame" + Places(f));
        had_navi_ = true;
        ++with_navi_;
        const Vec3& navi = *f.navi;
        const bool own2 = f.z2 && f.p2_target.has_value();
        const bool near2 = own2 && AtThing(navi, *f.p2_target);
        // The only two excuses for Navi at player 2's target (see above).
        const bool by1 = f.p1 && By(navi, *f.p1);
        // (fix round 3, review B1) Navi at the game's lock-on cursor: by the same rules as the thing he faces (below):
        // at it, not by him, and nearer to it than to him. The cursor is read from either of its node's two places,
        // and Navi at rest by a player 1 who stands 2 to 3.5 m from it is within reach of it over the ground.
        const bool at1c = f.z1 && f.cursor && AtCursor(navi, *f.cursor) && !by1 &&
                          (!f.p1 || Flat(navi, *f.cursor) + s_.nearer < Flat(navi, *f.p1));
        // (fix round 3) Navi at the thing player 1 faces: at it, not by him, and nearer to it than to him (so Navi at
        // rest by a player 1 who stands close to his thing is never counted as at it).
        const bool at1t = f.z1 && f.p1_thing && AtThing(navi, *f.p1_thing) && !by1 &&
                          (!f.p1 || Flat(navi, *f.p1_thing) + s_.nearer < Flat(navi, *f.p1));
        const bool at1 = at1c || at1t;
        const auto nearer1 = [&](const std::optional<Vec3>& thing, bool at) {
            return near2 && at && thing && Flat(navi, *thing) <= Flat(navi, *f.p2_target) + s_.nearer;
        };
        const bool own1_nearer = nearer1(f.cursor, at1c) || nearer1(f.p1_thing, at1t);
        const bool unclear = near2 && (by1 || own1_nearer);
        const bool bad = near2 && !unclear;
        const bool away = own2 && !near2;
        if (own2) {
            ++p2_frames_;
            ++hold_.frames;
            hold_.nearest = std::min(hold_.nearest, Flat(navi, *f.p2_target));
            bad_frames_ += bad ? 1 : 0;
            hold_.bad += bad ? 1 : 0;
            away_frames_ += away ? 1 : 0;
            hold_.away += away ? 1 : 0;
            unclear_frames_ += unclear ? 1 : 0;
            hold_.unclear += unclear ? 1 : 0;
        } else {
            EndHold(lines);
        }
        if (f.z1 && (f.cursor || f.p1_thing)) ++p1_frames_;
        if (at1) ++p1_at_frames_;
        // (fix round 3) Player 1's own hold, counted as player 2's is, one line when it ends.
        if (f.z1 && (f.cursor || f.p1_thing)) {
            ++hold1_.frames;
            hold1_.cursor += f.cursor ? 1 : 0;
            hold1_.at += at1 ? 1 : 0;
            hold1_.at_cursor += at1c ? 1 : 0;
            hold1_.by += by1 ? 1 : 0;
            if (f.p1_thing) hold1_.nearest = std::min(hold1_.nearest, Flat(navi, *f.p1_thing));
        } else {
            EndHold1(lines);
        }
        at_p2_s_ = bad ? at_p2_s_ + dt : unclear ? at_p2_s_ : 0.0f;
        away_s_ = away ? away_s_ + dt : 0.0f;
        unclear_s_ = unclear ? unclear_s_ + dt : 0.0f;
        at_p1_s_ = at1 ? at_p1_s_ + dt : 0.0f;
        const bool apart = f.p1 && f.p2 && Far(*f.p1, *f.p2) > s_.apart;
        const bool by2 = apart && !f.z1 && !f.z2 && By(navi, *f.p2) && !By(navi, *f.p1) && Far(navi, *f.p1) > s_.apart;
        by_p2_s_ = by2 ? by_p2_s_ + dt : 0.0f;
        Edge(lines, said_at2_, at_p2_s_ >= s_.hold_s,
             "local co-op: fairy probe: NAVI IS AT PLAYER 2'S TARGET (Navi is not player 1's alone)" + Places(f));
        Edge(lines, said_away_, away_s_ >= 1.0f,
             "local co-op: fairy probe: Navi stays away from player 2's target (player 2's Z held)" + Places(f));
        Edge(lines, said_unclear_, unclear_s_ >= 1.0f,
             std::string("local co-op: fairy probe: Navi: cannot tell whose target she is at (") +
                 (by1 ? "player 1 himself is at player 2's target" : "player 1's own target is at player 2's") +
                 "): place them apart" + Places(f));
        Edge(lines, said_at1_, at_p1_s_ >= s_.hold_s,
             std::string("local co-op: fairy probe: Navi is at player 1's target (") +
                 (at1c ? "the game's lock-on cursor" : "the thing he faces, the module's own pick") + ")" + Places(f));
        Edge(lines, said_by2_, by_p2_s_ >= 2.0f,
             "local co-op: fairy probe: NAVI IS BY PLAYER 2 (not by player 1, no Z held)" + Places(f));
        // While a Z is held: her place once a second, so the log has her whole way. (`every_s` 0, the probe's "2":
        // every frame, Z or not, for the round's clip step.)
        if ((f.z1 || f.z2 || !(s_.every_s > 0.0f)) &&
            f.now_ms - std::min(f.now_ms, said_ms_) >= static_cast<std::uint64_t>(s_.every_s * 1000.0f)) {
            said_ms_ = f.now_ms;
            lines.push_back("local co-op: fairy probe: Navi:" + Places(f));
        }
        return lines;
    }

    // The count so far, for the round's end and every so often.
    std::string Summary() const {
        char buf[320];
        const auto n = [](std::uint64_t v) { return static_cast<unsigned long long>(v); };
        std::snprintf(buf, sizeof(buf),
                      "local co-op: fairy probe: Navi watch: %llu frames, %llu with Navi, %llu with player 2's own target "
                      "held: away %llu, at it %llu, cannot tell %llu, player 1's own target held %llu, Navi at it %llu",
                      n(frames_), n(with_navi_), n(p2_frames_), n(away_frames_), n(bad_frames_), n(unclear_frames_),
                      n(p1_frames_), n(p1_at_frames_));
        return buf;
    }
    std::uint64_t frames() const { return frames_; }
    std::uint64_t bad_frames() const { return bad_frames_; }
    std::uint64_t p2_frames() const { return p2_frames_; }
    std::uint64_t away_frames() const { return away_frames_; }
    std::uint64_t unclear_frames() const { return unclear_frames_; }
    std::uint64_t p1_at_frames() const { return p1_at_frames_; }

private:
    struct Hold {
        std::uint64_t frames = 0, away = 0, bad = 0, unclear = 0;
        float nearest = 1.0e9f;
    };
    struct Hold1 {
        std::uint64_t frames = 0, cursor = 0, at = 0, at_cursor = 0, by = 0;
        float nearest = 1.0e9f;
    };
    // (fix round 3) Player 1's hold of his own target is over: its count, once (fx-steps.sh zp1 and zdiff read it).
    void EndHold1(std::vector<std::string>& lines) {
        if (hold1_.frames == 0) return;
        char buf[288];
        const auto n = [](std::uint64_t v) { return static_cast<unsigned long long>(v); };
        std::snprintf(buf, sizeof(buf),
                      "local co-op: fairy probe: Navi watch: player 1's own target was held %llu frames with Navi seen: "
                      "at it %llu (at the game's cursor %llu), by him %llu, the game's cursor read in %llu, nearest %.1f "
                      "over the ground to the thing he faces",
                      n(hold1_.frames), n(hold1_.at), n(hold1_.at_cursor), n(hold1_.by), n(hold1_.cursor),
                      static_cast<double>(hold1_.nearest < 1.0e8f ? hold1_.nearest : -1.0f));
        lines.emplace_back(buf);
        hold1_ = Hold1{};
    }
    // Player 2's hold of her own target is over (her Z up, her target gone, or Navi gone): its count, once.
    void EndHold(std::vector<std::string>& lines) {
        if (hold_.frames == 0) return;
        char buf[256];
        const auto n = [](std::uint64_t v) { return static_cast<unsigned long long>(v); };
        std::snprintf(buf, sizeof(buf),
                      "local co-op: fairy probe: Navi watch: player 2's own target was held %llu frames with Navi seen: "
                      "away %llu, at it %llu, cannot tell %llu, nearest %.1f over the ground",
                      n(hold_.frames), n(hold_.away), n(hold_.bad), n(hold_.unclear), static_cast<double>(hold_.nearest));
        lines.emplace_back(buf);
        hold_ = Hold{};
    }
    static void Edge(std::vector<std::string>& lines, bool& said, bool now, std::string line) {
        if (now && !said) lines.push_back(std::move(line));
        said = now;
    }
    static std::string P(const char* what, const std::optional<Vec3>& v) {
        if (!v) return std::string(", ") + what + " -";
        char buf[96];
        std::snprintf(buf, sizeof(buf), ", %s (%.1f, %.1f, %.1f)", what, static_cast<double>((*v)[0]),
                      static_cast<double>((*v)[1]), static_cast<double>((*v)[2]));
        return buf;
    }
    // "3.2 from player 1 (2.9 over the ground)": both, since "at" is judged over the ground.
    static std::string D(const char* what, const std::optional<Vec3>& a, const std::optional<Vec3>& b) {
        if (!a || !b) return {};
        char buf[96];
        std::snprintf(buf, sizeof(buf), ", %.1f from %s (%.1f over the ground)", static_cast<double>(Far(*a, *b)), what,
                      static_cast<double>(Flat(*a, *b)));
        return buf;
    }
    static std::string Places(const NaviFrame& f) {
        std::string s = " " + P("Navi at", f.navi).substr(2);
        s += D("player 1", f.navi, f.p1) + D("player 2", f.navi, f.p2) + D("the game's cursor", f.navi, f.cursor) +
             D("player 2's target", f.navi, f.p2_target) + D("the thing player 1 faces", f.navi, f.p1_thing);
        s += std::string(", player 1's Z ") + (f.z1 ? "held" : "up") + ", player 2's Z " + (f.z2 ? "held" : "up");
        return s;
    }

    NaviSettings s_;
    bool started_ = false, had_navi_ = false;
    bool said_at2_ = false, said_away_ = false, said_at1_ = false, said_by2_ = false, said_unclear_ = false;
    float at_p2_s_ = 0.0f, by_p2_s_ = 0.0f, at_p1_s_ = 0.0f, away_s_ = 0.0f, unclear_s_ = 0.0f;
    std::uint64_t ms_ = 0, said_ms_ = 0;
    std::uint64_t frames_ = 0, with_navi_ = 0, p2_frames_ = 0, bad_frames_ = 0, away_frames_ = 0, unclear_frames_ = 0;
    std::uint64_t p1_frames_ = 0, p1_at_frames_ = 0;
    Hold hold_;
    Hold1 hold1_;
};

// --- 5. Her colour ----------------------------------------------------------------------------------------------------

// The Kokiri fairies' body colour, from the game's own texture for the colour animation's frame 1
// (Tex/Npc_Navi_Body_Alb.01: mean 164, 30, 29; Navi's own, .00, is 183, 174, 161; tools/tex_mean.py, 2026-11-20).
inline constexpr std::uint32_t kKokiriRgb = 0xA41E1Du;
inline constexpr float kColourStrength = 0.6f;

struct Colour {
    bool on = false;
    std::uint32_t rgb = kKokiriRgb;
    float strength = kColourStrength;

    // `master`: LICHII_COOP_LOCAL_FAIRY is on. `text` (LICHII_COOP_LOCAL_FAIRY_COLOUR): unset or "kokiri" the Kokiri
    // colour, "0" or "off" none (as Navi), "#RRGGBB" / "RRGGBB" another. `strength_text`
    // (LICHII_COOP_LOCAL_FAIRY_COLOUR_STRENGTH): 0.05 to 1.
    static Colour Parse(bool master, std::string_view text, std::string_view strength_text) {
        Colour c;
        c.on = master && text != "0" && text != "off";
        if (!text.empty() && text != "kokiri" && c.on) {
            std::string_view hex = text;
            if (!hex.empty() && hex[0] == '#') hex.remove_prefix(1);
            bool ok = hex.size() == 6;
            std::uint32_t v = 0;
            for (const char ch : hex) {
                const int d = ch >= '0' && ch <= '9'   ? ch - '0'
                              : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10
                              : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10
                                                       : -1;
                if (d < 0) ok = false;
                v = (v << 4) | static_cast<std::uint32_t>(d < 0 ? 0 : d);
            }
            if (ok) c.rgb = v;   // (anything else: the Kokiri colour)
        }
        if (!strength_text.empty()) {
            const double d = std::atof(std::string(strength_text).c_str());
            if (d >= 0.05 && d <= 1.0) c.strength = static_cast<float>(d);
        }
        return c;
    }
    // The four floats written into her model (r, g, b, strength), as CoopColors::TintOf.
    std::array<float, 4> Rgba() const {
        return {static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                static_cast<float>(rgb & 0xFF) / 255.0f, strength};
    }
};

// (review 2, B2) Which model object may take her colour: an ALLOW-list. Every fact must be shown this very frame, or
// nothing is written. It no longer rests on knowing where Navi is: her model object must be no other actor's at all.
//
// An actor of ours only: the puppet pack's fairy actors (CoopFairy_Saria). The fairies' default actor, Dm_Npc_Navi,
// is a kind the game makes itself (its own cutscene Navi), so an address read as "Dm_Npc_Navi" does not prove the
// actor is ours: with it the colour is refused and said (LICHII_COOP_LOCAL_FAIRY_ACTOR=CoopFairy_Saria gives it).
constexpr bool OurFairyActor(std::string_view name) { return Starts(name, "CoopFairy_") && name.size() > 10; }

// A scene's name as a number that is never 0; 0 for no scene (a load).
constexpr std::uint64_t SceneMark(std::string_view scene) {
    if (scene.empty()) return 0;
    std::uint64_t h = 1469598103934665603ull;
    for (const char c : scene) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return h | 1u;
}

enum class ColourNo : std::uint8_t {
    ok,            // write
    // not now (asked again next frame, nothing said unless it lasts):
    no_model,      // her actor has no model object (yet)
    not_present,   // her actor's state is not "present"
    no_scene,      // no scene now (a load)
    walk,          // the walk of the game's actors did not come round, or did not meet her own actor
    // refused (said in capitals):
    not_ours,      // the slot's actor is not one of the pack's fairy actors
    name,          // the name read from the actor is not the slot's actor name (the address is another actor's now)
    scene,         // the scene is not the one she was first seen live in
    shared,        // another actor of the scene has the same model object (it is not hers alone: Navi's, maybe)
};
constexpr bool Refused(ColourNo no) { return no >= ColourNo::not_ours; }
constexpr const char* ColourNoText(ColourNo no) {
    return no == ColourNo::ok            ? "ok"
           : no == ColourNo::no_model    ? "her actor has no model object yet"
           : no == ColourNo::not_present ? "her actor is not present"
           : no == ColourNo::no_scene    ? "no scene now"
           : no == ColourNo::walk        ? "the game's actors could not all be looked at, or her own actor is not among them"
           : no == ColourNo::not_ours    ? "her actor is not one of the pack's own fairy actors (CoopFairy_...)"
           : no == ColourNo::name        ? "the name read from her actor is not her slot's actor name"
           : no == ColourNo::scene       ? "the scene is not the one she was made in"
                                         : "another actor has the same model object (it is not hers alone)";
}

// What was read this frame about one live local fairy slot (the calc thread).
struct ColourFacts {
    std::uint64_t actor = 0;        // the slot's actor
    std::uint64_t model = 0;        // its model object ([[actor + 0x270] + 0x260])
    bool present = false;           // its state is "present"
    std::string_view slot_name;     // the actor name the fairies' Director made it with
    std::string_view read_name;     // the name read from the actor now
    std::uint64_t scene = 0;        // SceneMark of the scene now
    std::uint64_t scene_first = 0;  // SceneMark of the scene she was first seen live in (ColourGate)
    bool walk_whole = false;        // one walk of the game's actor list came round to its head this frame
    bool walk_met_her = false;      // and met her own actor in it
    int others_with_model = 0;      // actors met in that walk, other than her, with the same model object
};
constexpr ColourNo MayColour(const ColourFacts& f) {
    if (f.actor == 0 || f.model == 0) return ColourNo::no_model;
    if (!OurFairyActor(f.slot_name)) return ColourNo::not_ours;
    if (!f.present) return ColourNo::not_present;
    if (f.read_name != f.slot_name) return ColourNo::name;
    if (f.scene == 0 || f.scene_first == 0) return ColourNo::no_scene;
    if (f.scene != f.scene_first) return ColourNo::scene;
    if (!f.walk_whole || !f.walk_met_her) return ColourNo::walk;
    if (f.others_with_model != 0) return ColourNo::shared;
    return ColourNo::ok;
}

// The scene each live local fairy slot was first seen live in, and what was last said of it (the calc thread only).
class ColourGate {
public:
    // Slot `number` is live with `actor`, the scene now is `scene` (0: none): the scene she was first seen live in
    // (0 until a frame with a scene). Another actor in the slot starts anew.
    std::uint64_t First(std::uint8_t number, std::uint64_t actor, std::uint64_t scene) {
        One& one = ones_[number];
        if (one.actor != actor) one = One{actor, 0, ColourNo::no_model, false, 0};
        if (one.scene == 0) one.scene = scene;
        return one.scene;
    }
    // The slot is not live (parked for good, deleted, being made): forgotten.
    void Gone(std::uint8_t number) { ones_.erase(number); }
    // Whether this verdict is to be said now: "ok" and each refusal once per actor; a "not now" once when it has
    // lasted `patience` frames in a row.
    bool Say(std::uint8_t number, ColourNo no, int patience = 300) {
        const auto it = ones_.find(number);
        if (it == ones_.end()) return false;
        One& one = it->second;
        if (no == ColourNo::ok || Refused(no)) {
            one.waits = 0;
            if (one.has_said && one.said == no) return false;
            one.has_said = true;
            one.said = no;
            return true;
        }
        if (++one.waits != patience) return false;
        return true;
    }
    std::size_t size() const { return ones_.size(); }

private:
    struct One {
        std::uint64_t actor = 0;
        std::uint64_t scene = 0;
        ColourNo said = ColourNo::no_model;
        bool has_said = false;
        int waits = 0;
    };
    std::map<std::uint8_t, One> ones_;
};

}  // namespace CoopLocalFairySense
