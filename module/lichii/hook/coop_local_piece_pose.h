// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: a piece in Saria's hand takes her Player's piece's pose inside the game's skeleton update.
// Credit: ChaoticSPARTAN1.
//
// The bug (rc2 bulk cycle, round saa6, adult): her Fairy Bow hung loose while she was not aiming and its string ran
// from the bow's tips up past her shoulder (adult-sw-5-side, sw-8-combo-2, sw-9-jump-attack-a, it-Bow-4/6/7, na-3).
// Aiming looked right.
//
// What the RC2.1 round showed (rc2.1r1c, without this file; stills read, copies in Coop/work-split/rc2-auto-0/evidence):
// after a REAL shot her string is at rest (adult-it-Bow-7-walk-held.p2); after an aim with an EMPTY quiver it hangs
// and runs to her shoulder (adult-it-IceArrow-7-walk-held.p2, "You don't have any arrows"), while Link's own bow is at
// rest after his empty-quiver aim in the same launch (adult-it-FireArrow-p1-7-walk-held.p1). So the bug is real, only
// hers, and the empty quiver is its trigger. Through her walk both bows were present in slot 3 (the attach lines), RC2's
// piece copy writes her Player's bow's locals on her copy every calc frame then, and her puppet plays no bow command
// (local split forwards only Ocarina commands): so most likely her hidden Player's OWN bow stays in its aim pose after
// an empty-quiver aim (a guess: P3 below measures it; P2 cannot fix that case, P6 is for it).
//
// Why (the first story, before RC2.1): NOT PROVEN. The bow (romfs Model/Weapon_Range_Bow) has ten bones: Root, Skl_Root, the limbs Bow_1/2_L/R,
// String_1_L/R at the tips and String_2_L/R, the string's middle, which the bind puts at the tips' midpoint (a
// straight string). The bow's own AS (AS/Weapon_Range_Bow.root.asb: Equiped, Draw, Shoot; Weapon_Pose_Bow,
// Weapon_Bow_Charge(_St), Weapon_Bow_Shoot by BowChargeRate) pulls the string and lets it go. The game plays it from
// the wearer's AS command (docs/puppet.md, ExecuteEquipmentSyncASCommandWithEquipmentUser). What RC2 does for her
// copy is CoopPose's piece copy (issue 158: every bone of her Player's bow written on the copy's locals on the calc
// thread), which was never proven in a game. Two stories fit the stills:
//   - The one this file was written for: something puts the copy's own (drawn) values back on its bones before the
//     game builds its world matrices (round AP1 measured that on the pause close-up's Saria: "mapped 241 times, 240
//     of them in the game's skeleton update"; only wrap 22 sees the frame's real values), so the calc-thread write
//     is lost and the drawn string stays: from the tips to a point half a metre behind the grip, which on a lowered
//     bow is her shoulder. Against it: docs/puppet.md says nothing animates the puppet's copy of a piece.
//   - At least as likely: in saa6 she only ever aimed with ZERO arrows (ledger B085; her first bow use was the
//     round's no-arrows cell), so her Player's own bow got its Draw and never its Shoot and stayed drawn itself.
//     RC2's copy then showed exactly that, the picture was a test state, and this file changes nothing.
// P3 below measures which it is (her Player's bow's own pull, and whether the write changed anything). In the second
// case the copy shows what RC2 shows: this file cannot make that picture worse.
//
// Fix (LICHII_COOP_LOCAL_PIECE_POSE, default `bow`; `0` off: RC2 as it is):
//   P1 Each frame (calc thread) every piece out in the same hand slot (1, 2, 3, 5, 6) of a Saria seat's Player and of
//      her puppet, with the same model and bone count, is paired: her copy's skeleton with her Player's own piece's.
//   P2 In the game's skeleton update of her copy (wrap 22, its call before the world matrices are built, after the
//      animation wrote its values), her Player's piece's locals are written on the copy's bones 1 to n-1: rotation,
//      translation, scale and the pose flag bits, as CoopPose::WritePose writes them. Never bone 0 (Root). So the
//      copy is drawn in the very pose the game gave her Player's bow this frame: the string straight at rest, pulled
//      while aiming, let go at the shot. Nothing is invented: it is the game's own animation of the piece.
//   P3 Measured, not assumed: in the update's after call the copy's world matrices as the GAME built them are read
//      back and the string's pull (String_2 from the tips' midpoint) kept; with LICHII_COOP_ATTACH_PROBE=1 a line
//      `coop: piece pose: P2 'Weapon_Range_Bow' slot 3 pull her <m> src <m> ...` four times a second compares it
//      with her Player's own bow (read from its world array, the game's build too). The line ends with String_2_L's
//      local translation as the copy's own animation left it (before our write) and as her Player's bow has it: the
//      cause itself, measured (own away from src at rest: the copy's own animation kept the drawn string). And
//      `update writes N (changed M)`: M counts the writes before which the copy's bones were NOT already at her
//      Player's pose. M standing still while she does not aim: the copy already had that pose, the write changed
//      nothing (RC2's own piece copy was enough there).
//   P4 Fallback (LICHII_COOP_LOCAL_PIECE_POSE_WORLD=1; default off): when no skeleton update of the copy is seen for
//      1 s, the shape of her Player's piece (each world entry against its root) is put on the copy's world matrices
//      on the calc thread, its root kept. Its effect depends on when the game draws; the probe says `world` for it
//      (our own write: never proof), and the stills decide. Off by default, as P5: it trusts her Player's hidden
//      piece's world matrices, which no round has measured yet.
//   P5 A second candidate in the same build (LICHII_COOP_LOCAL_PIECE_POSE_AFTER=1; default off): in the update's
//      after call, right after the game built the copy's world matrices, her Player's piece's shape (as P4's) is put
//      on them, bones 1 on. For the case P3 shows: her Player's bow straight (src about 0) while the copy the game
//      built from the same locals is not (her well above src). Off by default: it trusts her Player's hidden piece's
//      world matrices, which no round has measured yet.
//   P6 The rest pose (LICHII_COOP_LOCAL_PIECE_POSE_REST=1, or the test file's `rest=1`; default off, as P4 / P5,
//      until a round shows it): while she does NOT aim (CoopLocalAim's board, rc2ui-aim: her aim item in hand and an
//      aiming command or her ZR held; unknown, as with LICHII_COOP_LOCAL_AIM=0 or outside split: P6 does nothing), the
//      update writes on her copy, bones 1 on, the bow's OWN rest pose instead of her Player's: the locals her Player's
//      bow had in the last moment she was not aiming and it was straight by its own build (pull under kRestPull),
//      kept for the session by model. Nothing is invented and nothing is taken while she aims (the string still pulls
//      and lets go as her Player's). No rest pose seen yet: P6 does nothing. Its writes are counted apart
//      (`rest writes N`), never as P2's. The learning reads only, and only with P6 or the probe on.
//   Scope: `bow` the Fairy Bow only (the confirmed bug); `range` every Weapon_Range_* piece (the kid's slingshot
//   band too: issue 158's first report was its band left pulled); `all` every paired piece. Never the hookshot or
//   longshot (never worn on her puppet, issue 232).
//   TEST ROUNDS ONLY: LICHII_COOP_LOCAL_PIECE_POSE_FILE names a file whose words (`0` / `bow` / `range` / `all`,
//   `write=0|1`, `world=0|1`, `after=0|1`, `rest=0|1`) replace the start's scope, P2's write, P4, P5 and P6 while the
//   game runs (read twice a second on the calc thread, as the upscaler's test file): the control, P4, P5, P6 and
//   `range` in ONE launch. `write=0` is the measured control: the pair is kept and the probe goes on (her copy's pull
//   as RC2 alone leaves it), but the update writes nothing (neither P2 nor P6). Unset (the default, and every
//   launcher): nothing is read and the start's switches hold for the whole session.
//
// Standard C++ only (and coop_local_held.h's affine maths), tested in tests/lichii/local_piece_pose_test.cpp. The
// game side (the pairing) is coop_local_piece_pose_game.h.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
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

#include "coop_local_held.h"

namespace CoopLocalPiecePose {

using M4 = std::array<float, 16>;   // a skeleton world entry: rows, p' = p * M, the place in [12..14]
using V3 = std::array<float, 3>;

// --- Switches -------------------------------------------------------------------------------------------------------

enum class Scope : std::uint8_t { off, bow, range, all };
inline const char* Name(Scope s) {
    switch (s) {
    case Scope::off: return "off";
    case Scope::bow: return "bow";
    case Scope::range: return "range";
    case Scope::all: return "all";
    }
    return "?";
}

struct Switches {
    Scope scope = Scope::range; // LICHII_COOP_LOCAL_PIECE_POSE=0 / bow / range / all (range = Bow + Slingshot band)
    bool world = false;         // LICHII_COOP_LOCAL_PIECE_POSE_WORLD=1: the world fallback (P4)
    bool probe = false;         // LICHII_COOP_ATTACH_PROBE=1: the pull line (P3)
    bool after = false;         // LICHII_COOP_LOCAL_PIECE_POSE_AFTER=1: the shape in the update's after call (P5)
    bool write = true;          // P2's write. Only a test round's file turns it off (`write=0`: watch only)
    bool rest = false;          // LICHII_COOP_LOCAL_PIECE_POSE_REST=1: the bow's own rest pose while she does not aim (P6)
    static Switches From(const char* scope, const char* world, const char* probe, const char* after = nullptr,
                         const char* rest = nullptr) {
        Switches s;
        if (scope != nullptr) {
            const std::string_view v(scope);
            if (v == "0" || v == "off") s.scope = Scope::off;
            else if (v == "bow") s.scope = Scope::bow;
            else if (v == "range") s.scope = Scope::range;
            else if (v == "all") s.scope = Scope::all;
        }
        s.world = world != nullptr && std::strcmp(world, "1") == 0;
        s.probe = probe != nullptr && std::strcmp(probe, "1") == 0;
        s.after = after != nullptr && std::strcmp(after, "1") == 0;
        s.rest = rest != nullptr && std::strcmp(rest, "1") == 0;
        return s;
    }
    static Switches FromEnv() {
        return From(std::getenv("LICHII_COOP_LOCAL_PIECE_POSE"), std::getenv("LICHII_COOP_LOCAL_PIECE_POSE_WORLD"),
                    std::getenv("LICHII_COOP_ATTACH_PROBE"), std::getenv("LICHII_COOP_LOCAL_PIECE_POSE_AFTER"),
                    std::getenv("LICHII_COOP_LOCAL_PIECE_POSE_REST"));
    }
    bool On() const { return scope != Scope::off; }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}
inline bool Same(const Switches& a, const Switches& b) {
    return a.scope == b.scope && a.world == b.world && a.after == b.after && a.probe == b.probe && a.write == b.write &&
           a.rest == b.rest;
}

// --- A test round's switch file (LICHII_COOP_LOCAL_PIECE_POSE_FILE) ---------------------------------------------------

// The start's switches with each known word of `text` taken: `0` / `off` / `bow` / `range` / `all` (the scope),
// `write=0` / `write=1` (P2's write; 0: watch only), `world=0` / `world=1` (P4), `after=0` / `after=1` (P5),
// `rest=0` / `rest=1` (P6). Words are parted by blanks or line ends; any other word is skipped. No known word (an
// empty file): the start's switches as they are. The probe is always the start's.
inline Switches WithWords(Switches start, std::string_view text) {
    std::size_t at = 0;
    const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\0'; };
    while (at < text.size()) {
        while (at < text.size() && blank(text[at])) ++at;
        std::size_t end = at;
        while (end < text.size() && !blank(text[end])) ++end;
        const std::string_view w = text.substr(at, end - at);
        at = end;
        if (w == "0" || w == "off") start.scope = Scope::off;
        else if (w == "bow") start.scope = Scope::bow;
        else if (w == "range") start.scope = Scope::range;
        else if (w == "all") start.scope = Scope::all;
        else if (w == "write=0") start.write = false;
        else if (w == "write=1") start.write = true;
        else if (w == "world=0") start.world = false;
        else if (w == "world=1") start.world = true;
        else if (w == "after=0") start.after = false;
        else if (w == "after=1") start.after = true;
        else if (w == "rest=0") start.rest = false;
        else if (w == "rest=1") start.rest = true;
    }
    return start;
}
inline std::string Text(const Switches& s) {
    return std::string("scope ") + Name(s.scope) + ", write " + (s.write ? "1" : "0") + ", world " + (s.world ? "1" : "0") +
           ", after " + (s.after ? "1" : "0") + ", rest " + (s.rest ? "1" : "0");
}

// The file's name ("" none: the default) and its first bytes (nullopt: not there).
inline const std::string& TheFile() {
    static const std::string file = [] {
        const char* v = std::getenv("LICHII_COOP_LOCAL_PIECE_POSE_FILE");
        return std::string(v != nullptr ? v : "");
    }();
    return file;
}
inline std::optional<std::string> ReadWordsFile(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return std::nullopt;
    char text[96];
    const std::size_t n = std::fread(text, 1, sizeof text, f);
    std::fclose(f);
    return std::string(text, n);
}

// The switches in force while a test file is named. Calc thread only.
inline constexpr std::uint64_t kFileMs = 500;      // the file is read this often
inline constexpr unsigned kMostSwitchLines = 100;   // lines about a change, a launch
struct Live {
    bool started = false;
    Switches now;
    std::uint64_t read_ms = 0;
    unsigned said = 0;
};
// One calc frame: every kFileMs the file is read (`read_file`: its text, nullopt when it is not there) and its
// words taken on the START's switches; a file that is gone or holds no known word gives the start's back. Returns
// the switches in force; `line` gets a text when they changed (the first kMostSwitchLines times).
inline Switches LiveFrame(Live& live, const Switches& start, std::uint64_t now_ms,
                          const std::function<std::optional<std::string>()>& read_file, std::string* line = nullptr) {
    const bool first = !live.started;
    if (first) {
        live.started = true;
        live.now = start;
    }
    if (!first && now_ms - live.read_ms < kFileMs) return live.now;   // (a clock that went back wraps: read at once)
    live.read_ms = now_ms;
    const std::optional<std::string> text = read_file ? read_file() : std::nullopt;
    const Switches next = text ? WithWords(start, *text) : start;
    if (Same(next, live.now)) return live.now;
    live.now = next;
    if (line != nullptr && live.said < kMostSwitchLines) {
        ++live.said;
        *line = "switches now " + Text(next) + " (the test round's file LICHII_COOP_LOCAL_PIECE_POSE_FILE; the start's: " +
                Text(start) + ")";
    }
    return live.now;
}

// Whether a piece (its actor's name) is paired at this scope.
inline bool InScope(Scope s, std::string_view name) {
    if (s == Scope::off || name.empty() || CoopLocalHeld::IsHook(name)) return false;
    switch (s) {
    case Scope::bow: return name.starts_with("Weapon_Range_Bow");
    case Scope::range: return name.starts_with("Weapon_Range_");
    case Scope::all: return true;
    case Scope::off: return false;
    }
    return false;
}

// --- The skeleton's memory (as CoopPose::addr; coop_local_piece_pose_game.h checks they agree) -----------------------

inline constexpr std::uint64_t kObjectLocal = 0x18;   // skeleton object: its local array
inline constexpr std::uint64_t kObjectWorld = 0x20;   // its world array (16 floats a bone)
inline constexpr std::uint64_t kObjectCount = 0x48;   // u16 bone count
inline constexpr std::uint64_t kLocalStride = 0x60;
inline constexpr std::uint32_t kFlagMask = 0xffu << 23;   // the pose's flag bits (CoopPose::addr::kFlagMask)
inline constexpr std::uint32_t kMaxPieceBones = 64;       // (CoopPose::kMaxPieceBones)

// One local entry: u32 flags, scale at +0x10, three rows of 4 at +0x20, translation at +0x50.
struct Local {
    std::uint32_t flags = 0;
    std::uint32_t unused[3]{};
    float scale[4]{};
    float rows[12]{};
    float t[4]{};
};
static_assert(sizeof(Local) == kLocalStride);

inline bool Finite(const Local& l) {
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(l.scale[i]) || !std::isfinite(l.t[i])) return false;
    for (float v : l.rows)
        if (!std::isfinite(v)) return false;
    return true;
}
// The source's pose on the copy's entry: rows, translation, scale and the pose's flag bits (CoopPose::WritePose's
// own parts). The copy's other flag bits and padding stay.
inline void Take(Local& dst, const Local& src) {
    dst.flags = (dst.flags & ~kFlagMask) | (src.flags & kFlagMask);
    std::copy_n(src.scale, 3, dst.scale);
    std::copy_n(src.rows, 12, dst.rows);
    std::copy_n(src.t, 3, dst.t);
}
// Whether taking the source's pose changes the copy's entry: a pose flag bit, or a number further off than a
// rounding step (kSameEps). An entry that is not a number counts as changed.
inline constexpr float kSameEps = 1e-4f;
inline bool Differs(const Local& dst, const Local& src) {
    if ((dst.flags & kFlagMask) != (src.flags & kFlagMask)) return true;
    const auto off = [](float a, float b) { return !(std::fabs(a - b) <= kSameEps); };
    for (int i = 0; i < 3; ++i)
        if (off(dst.scale[i], src.scale[i]) || off(dst.t[i], src.t[i])) return true;
    for (int i = 0; i < 12; ++i)
        if (off(dst.rows[i], src.rows[i])) return true;
    return false;
}
// The bones an update's range [first, end) lets us write on a skeleton of `count` bones: never bone 0 (the Root).
struct Span {
    int from = 0, to = 0;
    bool Empty() const { return to <= from; }
};
inline Span SpanOf(int first, int end, std::uint32_t count) {
    Span s;
    s.from = std::max(first, 1);
    s.to = std::min(end, static_cast<int>(std::min<std::uint32_t>(count, kMaxPieceBones)));
    return s;
}

// --- The string's pull (P3) --------------------------------------------------------------------------------------------

// The four string bones of the bow, by name (romfs Weapon_Range_Bow's FSKL).
inline constexpr std::array<const char*, 4> kStringBones{"String_1_L", "String_1_R", "String_2_L", "String_2_R"};
using Strings = std::array<int, 4>;   // their bone numbers, -1 none
inline bool HasStrings(const Strings& s) {
    return std::all_of(s.begin(), s.end(), [](int i) { return i >= 0 && i < static_cast<int>(kMaxPieceBones); });
}
inline V3 PlaceOf(const M4& m) { return {m[12], m[13], m[14]}; }
inline float Dist(const V3& a, const V3& b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
// How far the string's middle (both String_2) is from the tips' midpoint (String_1_L / _R), in world units: 0 for a
// straight string (the bind), about the draw length while pulled. -1 when a place is not a number.
inline float Pull(const M4& tip_l, const M4& tip_r, const M4& mid_l, const M4& mid_r) {
    const V3 a = PlaceOf(tip_l), b = PlaceOf(tip_r);
    const V3 mid{(a[0] + b[0]) * 0.5f, (a[1] + b[1]) * 0.5f, (a[2] + b[2]) * 0.5f};
    const float l = Dist(PlaceOf(mid_l), mid), r = Dist(PlaceOf(mid_r), mid);
    return std::isfinite(l) && std::isfinite(r) ? std::max(l, r) : -1.0f;
}
// The pull of a world array (a skeleton's, bone by bone), -1 without the four bones.
inline float PullOf(const std::vector<M4>& world, const Strings& s) {
    if (!HasStrings(s)) return -1.0f;
    for (int i : s)
        if (static_cast<std::size_t>(i) >= world.size()) return -1.0f;
    const auto at = [&](std::size_t k) -> const M4& { return world[static_cast<std::size_t>(s[k])]; };
    return Pull(at(0), at(1), at(2), at(3));
}

// --- P4: the shape on the world matrices ---------------------------------------------------------------------------------

// Every entry of `source` taken against its root and put on `copy_root`: out[i] = source[i] * inverse(source[0]) *
// copy_root, out[0] = copy_root. The copy keeps its place, turn and size; its bones take the source's shape.
inline std::optional<std::vector<M4>> ShapeLike(const std::vector<M4>& source, const M4& copy_root) {
    if (source.empty() || !CoopLocalHeld::Finite(copy_root)) return std::nullopt;
    const auto inv = CoopLocalHeld::Inverse(source[0]);
    if (!inv) return std::nullopt;
    std::vector<M4> out(source.size());
    out[0] = copy_root;
    for (std::size_t i = 1; i < source.size(); ++i) {
        if (!CoopLocalHeld::Finite(source[i])) return std::nullopt;
        M4 m = CoopLocalHeld::Mul(CoopLocalHeld::Mul(source[i], *inv), copy_root);
        m[3] = copy_root[3], m[7] = copy_root[7], m[11] = copy_root[11], m[15] = copy_root[15];
        if (!CoopLocalHeld::Finite(m)) return std::nullopt;
        out[i] = m;
    }
    return out;
}

// When the calc thread puts the shape on (P4): with the switch, once no update of the copy has been seen for
// kUpdateWaitMs (since it was paired, or since the last update that reached it).
inline constexpr std::uint64_t kUpdateWaitMs = 1000;
inline bool UseWorld(bool world_on, std::uint64_t now_ms, std::uint64_t paired_ms, std::uint64_t last_write_ms) {
    const std::uint64_t from = last_write_ms != 0 ? last_write_ms : paired_ms;
    return world_on && now_ms >= from && now_ms - from >= kUpdateWaitMs;
}

// --- P6: the bow's own rest pose while she does not aim ---------------------------------------------------------------

// Her Player's bow is learned as at rest when its own build's pull is at most this (tools/b061-verdict.py's REST).
inline constexpr float kRestPull = 0.02f;
inline constexpr std::uint64_t kLearnMs = 250;   // the learning reads at most four times a second
// Whether the learning looks this frame: P6 or the probe on, she is known NOT to aim, and its last look kLearnMs ago
// (never looked, or a clock that went back: at once).
inline bool LearnDue(bool rest_on, bool probe_on, std::optional<bool> aiming, std::optional<std::uint64_t> last_try_ms,
                     std::uint64_t now_ms) {
    if (!(rest_on || probe_on) || !aiming.has_value() || *aiming) return false;
    return !last_try_ms || now_ms < *last_try_ms || now_ms - *last_try_ms >= kLearnMs;
}
// Whether her Player's bow, read in such a frame, is at rest by its own build: pull in [0, kRestPull] (-1, not
// measured, or a number that is not one: never).
inline bool Straight(float src_pull) { return src_pull >= 0.0f && src_pull <= kRestPull; }
// Whether P6 writes this frame: P6 on, the write on (watch only writes nothing), she is known NOT to aim, and a rest
// pose of this model with every bone is known.
inline bool RestNow(bool rest_on, bool write_on, std::optional<bool> aiming, std::size_t rest_bones, std::uint32_t count) {
    return rest_on && write_on && aiming.has_value() && !*aiming && count >= 2 && rest_bones == count;
}
// A rest pose is kept only when every entry is a number (a half-read pose is never taken).
inline bool AllFinite(const std::vector<Local>& locals) {
    return !locals.empty() && std::all_of(locals.begin(), locals.end(), [](const Local& l) { return Finite(l); });
}

// --- The book: pairs from the calc thread, used in the game's skeleton update (any game thread) ---------------------------

struct Pair {
    std::uint64_t copy_local = 0;     // her copy's local array (the key: the update's skeleton object +0x18)
    std::uint64_t source_local = 0;   // her Player's piece's local array
    std::uint32_t count = 0;          // bones of both (the same model)
    Strings strings{-1, -1, -1, -1};  // the copy's string bones (the bow), for the pull
    std::uint64_t source_world = 0;   // her Player's piece's world array (P5; 0: none)
    bool after_shape = false;         // P5 on for this pair
    bool write = true;                // P2 writes the copy (false: a test round's watch-only control, measured only)
    bool rest_now = false;            // P6 this frame: she does not aim, `rest` is the bow's own rest pose (RestNow)
    std::vector<Local> rest{};        // that rest pose, every bone (bone 0 never written); empty: none
};
struct Seen {                         // what the update did with a pair, for the calc thread's lines
    std::uint64_t writes = 0;         // update before-calls that wrote the copy
    std::uint64_t changed = 0;        // of those, the ones before which the copy was NOT already at her Player's pose
    std::uint64_t readbacks = 0;      // update after-calls that read its pull
    std::uint64_t refused = 0;        // the update's skeleton was another (count) or the source unreadable
    float pull = -1.0f;               // the copy's pull as the game built it, last read (-1 none)
    // (the cause, measured) String_2_L's local translation at the last update write: the copy's OWN, as its animation
    // left it before our write, and her Player's. Own away from the source's while she is not aiming: the copy's own
    // animation kept the drawn string. Both the same drawn value at rest: her Player's bow itself is not at rest.
    bool mids = false;
    V3 own_mid{}, src_mid{};
    std::uint32_t own_flags = 0, src_flags = 0;   // (and its flag word: the pose bits tell a "zero" shortcut)
    std::uint64_t shaped = 0;         // P5: after calls that put her Player's shape on the copy's world matrices
    std::uint64_t watched = 0;        // watch only: update before-calls that reached the copy and wrote nothing
    std::uint64_t would = 0;          // of those, the ones in which the copy was NOT at her Player's pose
    std::uint64_t rested = 0;         // P6: update before-calls that wrote the bow's rest pose (never counted in `writes`)
    std::uint64_t rest_changed = 0;   // of those, the ones before which the copy was NOT already at that rest pose
    std::uint64_t Reached() const { return writes + watched + rested; }   // update before-calls that reached the copy
};

using Read = std::function<bool(std::uint64_t, void*, std::size_t)>;
using Write = std::function<bool(std::uint64_t, const void*, std::size_t)>;

inline constexpr std::uint64_t kFreshMs = 250;   // a pair not put again for this long is not used (a stopped split)

class Book {
public:
    using Clock = std::function<std::uint64_t()>;
    explicit Book(Clock clock = {}) : clock_(std::move(clock)) {}

    // Calc thread, every frame: the pairs of this frame (none: forget all). What the update saw of a pair that
    // stays (the same copy and source) is kept.
    void Frame(const std::vector<Pair>& pairs) {
        std::lock_guard lock(mutex_);
        const std::uint64_t now = Now();
        std::vector<Entry> next;
        for (const Pair& p : pairs) {
            if (p.copy_local == 0 || p.source_local == 0 || p.copy_local == p.source_local || p.count < 2 ||
                p.count > kMaxPieceBones)
                continue;
            Entry e;
            e.pair = p;
            e.put_ms = now;
            for (const Entry& old : entries_)
                if (old.pair.copy_local == p.copy_local && old.pair.source_local == p.source_local) e.seen = old.seen;
            next.push_back(e);
            if (next.size() >= kMaxPairs) break;
        }
        entries_ = std::move(next);
        for (std::size_t i = 0; i < keys_.size(); ++i)
            keys_[i].store(i < entries_.size() ? entries_[i].pair.copy_local : 0, std::memory_order_release);
        size_.store(entries_.size(), std::memory_order_release);
    }
    std::optional<Seen> SeenOf(std::uint64_t copy_local) const {
        std::lock_guard lock(mutex_);
        for (const Entry& e : entries_)
            if (e.pair.copy_local == copy_local) return e.seen;
        return std::nullopt;
    }
    std::size_t Size() const { return size_.load(std::memory_order_acquire); }

    // The game's skeleton update of `object` (wrap 22; `local` its +0x18, `world` its +0x20), any game thread.
    // `after` false: before the world matrices are built (P2: the source's pose written on bones [first, end) but
    // never the Root); true: after them (P3: the pull read back). Returns whether this skeleton is a paired copy.
    bool InUpdate(std::uint64_t object, std::uint64_t local, std::uint64_t world, int first, int end, bool after,
                  const Read& read, const Write& write) {
        if (Size() == 0 || local == 0) return false;   // (no pair: one atomic load)
        bool listed = false;   // (every other skeleton of the frame: a few atomic loads, no lock)
        for (const auto& k : keys_)
            if (k.load(std::memory_order_acquire) == local) listed = true;
        if (!listed) return false;
        std::lock_guard lock(mutex_);
        Entry* e = nullptr;
        for (Entry& x : entries_)
            if (x.pair.copy_local == local) e = &x;
        if (e == nullptr) return false;
        if (Now() - e->put_ms > kFreshMs) return false;   // (not paired again lately: left alone)
        const Pair& p = e->pair;
        std::uint16_t count = 0;
        if (!read(object + kObjectCount, &count, sizeof count) || count != p.count) {   // (not the skeleton paired)
            ++e->seen.refused;
            return false;
        }
        if (!after) {
            const Span span = SpanOf(first, end, p.count);
            if (span.Empty()) return true;
            const auto n = static_cast<std::size_t>(span.to - span.from);
            std::vector<Local> src(n), dst(n);
            const std::uint64_t off = static_cast<std::uint64_t>(span.from) * kLocalStride;
            if (!read(p.source_local + off, src.data(), n * sizeof(Local)) ||
                !read(p.copy_local + off, dst.data(), n * sizeof(Local))) {
                ++e->seen.refused;
                return true;
            }
            bool any = false, moved = false;
            // (P6: she does not aim and the bow's own rest pose is known: that pose, not her Player's. Never with watch
            // only, never a rest pose of another bone count: RestNow on the calc thread, checked again here)
            const bool rest = p.write && p.rest_now && p.rest.size() == p.count;
            // (String_2_L when this range holds it: the measured cause. No string bone: -1, below every range)
            const int mid = p.strings[2] - span.from;
            for (std::size_t i = 0; i < n; ++i) {
                if (Finite(src[i]) && static_cast<int>(i) == mid) {   // (measured from her Player's bow, P6 or not)
                    e->seen.mids = true;
                    e->seen.own_mid = {dst[i].t[0], dst[i].t[1], dst[i].t[2]};
                    e->seen.src_mid = {src[i].t[0], src[i].t[1], src[i].t[2]};
                    e->seen.own_flags = dst[i].flags;
                    e->seen.src_flags = src[i].flags;
                }
                const Local& from = rest ? p.rest[static_cast<std::size_t>(span.from) + i] : src[i];
                if (!Finite(from)) continue;   // (a bone not readable as a pose: the copy's own)
                if (!moved && Differs(dst[i], from)) moved = true;
                Take(dst[i], from);
                any = true;
            }
            if (!p.write) {   // (watch only: the copy stays as RC2 and the game left it)
                if (any) {
                    ++e->seen.watched;
                    if (moved) ++e->seen.would;
                }
                return true;
            }
            if (any && write(p.copy_local + off, dst.data(), n * sizeof(Local))) {
                if (rest) {   // (P6's writes: counted apart, so `update writes` stays P2's own)
                    ++e->seen.rested;
                    if (moved) ++e->seen.rest_changed;
                } else {
                    ++e->seen.writes;
                    if (moved) ++e->seen.changed;
                }
            }
            return true;
        }
        const bool shape = p.after_shape && p.source_world != 0;
        if (world != 0 && (shape || HasStrings(p.strings))) {
            std::vector<M4> w(p.count);
            if (read(world, w.data(), w.size() * sizeof(M4))) {
                if (HasStrings(p.strings)) {   // (measured first: the game's own build, before any shape of ours)
                    e->seen.pull = PullOf(w, p.strings);
                    ++e->seen.readbacks;
                }
                const Span span = SpanOf(first, end, p.count);
                std::vector<M4> source(p.count);
                if (shape && !span.Empty() && read(p.source_world, source.data(), source.size() * sizeof(M4))) {
                    // (P5: her Player's piece's shape on the copy's root, the bones of this update's range)
                    if (const auto shaped = ShapeLike(source, w[0])) {
                        const auto from = static_cast<std::size_t>(span.from);
                        const auto n = static_cast<std::size_t>(span.to - span.from);
                        if (write(world + from * sizeof(M4), shaped->data() + from, n * sizeof(M4))) ++e->seen.shaped;
                    }
                }
            }
        }
        return true;
    }

    static constexpr std::size_t kMaxPairs = 8;

private:
    struct Entry {
        Pair pair;
        std::uint64_t put_ms = 0;
        Seen seen;
    };
    std::uint64_t Now() const {
        if (clock_) return clock_();
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                              std::chrono::steady_clock::now().time_since_epoch())
                                              .count());
    }
    Clock clock_;
    mutable std::mutex mutex_;
    std::vector<Entry> entries_;
    std::array<std::atomic<std::uint64_t>, kMaxPairs> keys_{};   // the copies' local arrays, for the lock-free test
    std::atomic<std::size_t> size_{0};
};
inline Book& TheBook() {
    static Book book;
    return book;
}

// Whether wrap 22 asks the book at all: off at the start and no test file named, never (RC2 as it is). With a file
// the book decides: it is empty while the file's word is off.
inline bool UpdateAsks(const Switches& start, bool file_named) { return start.On() || file_named; }

// Wrap 22's call (CoopPose::AfterSkeletonCopy): the book, when the switch is on.
inline void InUpdate(std::uint64_t object, std::uint64_t local, std::uint64_t world, int first, int end, bool after,
                     const Read& read, const Write& write) {
    if (!UpdateAsks(TheSwitches(), !TheFile().empty())) return;
    TheBook().InUpdate(object, local, world, first, end, after, read, write);
}

// --- The probe line (P3) ------------------------------------------------------------------------------------------------

struct ProbeIn {
    int player = 0;            // 2.. (player 1 is Link)
    std::string piece;
    std::uint32_t slot = 0;
    float her = -1.0f;         // the copy's pull: the game's build (update) or our own world write (world)
    float src = -1.0f;         // her Player's piece's pull (its world array, the game's build)
    Seen seen;
    bool world = false;        // P4 wrote the copy's world matrices this frame
    bool rest_on = false;      // P6's switch this frame
    bool learned = false;      // a rest pose of this bow is known (P6 can act)
    int aiming = -1;           // she aims: 1, does not: 0, not known: -1 (P6 then does nothing)
};
inline std::string ProbeLine(const ProbeIn& in) {
    char text[360];
    std::snprintf(text, sizeof text,
                  "coop: piece pose: P%d '%s' slot %u pull her %.3f src %.3f from %s; update writes %llu (changed %llu) "
                  "readbacks %llu refused %llu",
                  in.player, in.piece.c_str(), in.slot, static_cast<double>(in.her), static_cast<double>(in.src),
                  in.world ? "world (our write, not proof)" : "update (the game's build)",
                  static_cast<unsigned long long>(in.seen.writes), static_cast<unsigned long long>(in.seen.changed),
                  static_cast<unsigned long long>(in.seen.readbacks), static_cast<unsigned long long>(in.seen.refused));
    std::string line = text;
    if (in.seen.mids) {   // (the cause: the copy's own string middle before our write, against her Player's)
        std::snprintf(text, sizeof text, "; String_2_L local own (%.3f %.3f %.3f) src (%.3f %.3f %.3f) flags own 0x%x src 0x%x",
                      static_cast<double>(in.seen.own_mid[0]), static_cast<double>(in.seen.own_mid[1]),
                      static_cast<double>(in.seen.own_mid[2]), static_cast<double>(in.seen.src_mid[0]),
                      static_cast<double>(in.seen.src_mid[1]), static_cast<double>(in.seen.src_mid[2]),
                      static_cast<unsigned>(in.seen.own_flags), static_cast<unsigned>(in.seen.src_flags));
        line += text;
    }
    if (in.seen.shaped != 0) {   // (P5: after the pull was read, her Player's shape went on: our write, never proof)
        std::snprintf(text, sizeof text, "; after-call shape writes %llu (our write, not proof)",
                      static_cast<unsigned long long>(in.seen.shaped));
        line += text;
    }
    if (in.seen.watched != 0) {   // (a test round's control: what the update would have done, nothing written)
        std::snprintf(text, sizeof text, "; watch only: %llu updates seen, %llu would have changed it",
                      static_cast<unsigned long long>(in.seen.watched), static_cast<unsigned long long>(in.seen.would));
        line += text;
    }
    if (in.rest_on || in.seen.rested != 0) {   // (P6: its own writes, whether it can act, and why not)
        std::snprintf(text, sizeof text, "; rest %s writes %llu (changed %llu) learned %d aiming %s (our write, not proof)",
                      in.rest_on ? "on" : "off", static_cast<unsigned long long>(in.seen.rested),
                      static_cast<unsigned long long>(in.seen.rest_changed), in.learned ? 1 : 0,
                      in.aiming < 0 ? "-" : in.aiming > 0 ? "1" : "0");
        line += text;
    }
    return line;
}

}  // namespace CoopLocalPiecePose
