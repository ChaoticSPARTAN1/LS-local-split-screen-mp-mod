// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op (split screen): where the marker over player 2's own Z-target goes, from the GAME'S OWN lock-on point of
// that target (ledger B101). Credit: ChaoticSPARTAN1.
//
// Round rc2.1r1b (still kid-zlock-p2-kokiri-2, log lines "the marker over player 2's Z-target"): her yellow arrow was
// in her half only, but near the top edge of it, far over the sitting Kokiri Npc_Kokiri_Saria_Child_OcarinaHolder.
// The cause (coop_local_fairy_aim.h, before this): the arrow's tip went at a height over the target's FEET by its kind
// alone (MarkHeight: a person 1.6 + 0.3 = 1.9 m, a sign 1.6, an enemy 1.4), the same for every person. A sitting kid
// Kokiri's head is about 1.1 m over its feet (the still: its feet on the ground by the rock, its fairy at 1.6 m, the
// arrow at about 1.9 m), so the arrow floated some 0.8 m over its head; the fix-round-3 anchor (the highest height that
// fits) then left it just under the top edge of her part (log: "now at 2838,87", 120 px, her part 1920,0 1920x2160).
//
// The game's own lock-on point, read from the game's code (static; scratch/d_8022b370.txt and rc2hud-16's
// scratch/re/a_833f45c0.txt): the lock-on screen (UIAttentionLockOnScreen, f_833f45c0) places its cursor pane at
//   parts = [actor + 0x270] (the actor's component table); none: the actor's place (+0x31c, its feet)
//   att   = [parts + 0x128];                                 none: the actor's place
//   f_8022b370(att, 2, &out): point 2 of that component = the three floats at att + 0x2c (the first one a NaN,
//   0x7fc00000, while it has none: then f_8022b370 says no)
// and projects that point with player 1's camera. Player 1's own lock-on marker (rc2hud-16) is therefore placed at this
// very point, so with this her arrow and his marker sit at the same place on a target, each in its own half.
// Here that point is read for each thing her Z can take (coop_fairy.cpp Around, the calc thread, reads only) and her
// arrow's tip goes `lift` over it. [guess] Whether the point is the target's head or a place already over it is not
// known (no layout file has the cursor's panes, rc2hud-16 item 6); the lift (0.2 m) is a guess for "just over its
// head". The probe line (`fairy: the marker over player 2's Z-target ... the game's own lock-on point`) prints the
// point's height over the target's feet, and the round's still decides it; LICHII_COOP_LOCAL_FAIRY_MARK_LIFT tunes it
// without a build.
//
// Switches (read once; all only where her marker is drawn at all: local co-op split with player 2's Saria fairy on,
// LICHII_COOP_LOCAL_FAIRY_MARK not 0; single player never has a local fairy, so it never gets here):
//   LICHII_COOP_LOCAL_FAIRY_MARK_POINT  unset or "game": the game's own lock-on point (with the old height when the
//                                       target has none, or a strange one); "0" or "old": the old height by kind (RC2.1).
//   LICHII_COOP_LOCAL_FAIRY_MARK_LIFT   metres from the game's point up to the arrow's tip (0 to 1.5; 0.2).
//   LICHII_COOP_LOCAL_FAIRY_MARK_POINT_LOG  unset: the probe lines; "0": none.
// Plain logic only (no game, no emulator): tests/lichii/local_mark_point_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace CoopLocalMarkPoint {

using Vec3 = std::array<float, 3>;

struct Switches {
    bool on = false;      // the game's own point
    float lift = 0.0f;    // att+0x2c is already the elevated game cursor point (B101)
    bool log = false;

    static Switches Parse(std::string_view point, std::string_view lift, std::string_view log) {
        Switches s;
        s.on = point != "0" && point != "old";
        if (!lift.empty()) {
            const double d = std::atof(std::string(lift).c_str());
            if (d >= 0.0 && d <= 1.5) s.lift = static_cast<float>(d);
        }
        s.log = s.on && log != "0";
        return s;
    }
};

inline const Switches& TheSwitches() {
    static const Switches s = [] {
        const auto env = [](const char* name) {
            const char* v = std::getenv(name);
            return std::string(v != nullptr ? v : "");
        };
        return Switches::Parse(env("LICHII_COOP_LOCAL_FAIRY_MARK_POINT"), env("LICHII_COOP_LOCAL_FAIRY_MARK_LIFT"),
                               env("LICHII_COOP_LOCAL_FAIRY_MARK_POINT_LOG"));
    }();
    return s;
}

// The clock the fairies use (as CoopLocalFairyAim::NowMs).
inline std::uint64_t NowMs() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

namespace addr {
inline constexpr std::uint64_t kActorParts = 0x270;   // actor -> its component table (as coop_colors.h kActorParts)
inline constexpr std::uint64_t kAttention = 0x128;    // the table -> the component f_833f45c0 asks (`ldr x0, [x8, #296]`)
inline constexpr std::uint64_t kLockPoint = 0x2c;     // f_8022b370 with 2: `ldr w8, [x0, #0x2c]!`, 12 bytes
inline constexpr std::uint32_t kNone = 0x7fc00000u;   // its first word while it has no point
}  // namespace addr

// Why a target has no point of the game's (for the probe line).
enum class Why : std::uint8_t { ok, no_parts, no_component, no_point, unreadable, strange };

constexpr const char* WhyText(Why w) {
    switch (w) {
    case Why::ok: return "the game's own lock-on point";
    case Why::no_parts: return "no component table (the game marks its feet)";
    case Why::no_component: return "no lock-on component (the game marks its feet)";
    case Why::no_point: return "its lock-on point is not set (a NaN)";
    case Why::unreadable: return "unreadable";
    case Why::strange: return "a point too far from it";
    }
    return "?";
}

struct Read {
    std::optional<Vec3> point;
    Why why = Why::unreadable;
};

// A sane point: near the thing (a big enemy's may be high and a little off its middle), never under its feet by much.
inline constexpr float kMostSide = 4.0f, kMostUp = 8.0f, kMostDown = 0.3f;
inline bool Sane(const Vec3& point, const Vec3& feet) {
    if (!std::isfinite(point[0] + point[1] + point[2]) || !std::isfinite(feet[0] + feet[1] + feet[2])) return false;
    const float up = point[1] - feet[1];
    return std::hypot(point[0] - feet[0], point[2] - feet[2]) <= kMostSide && up <= kMostUp && up >= -kMostDown;
}

// The game's own lock-on point of `actor` (its feet `feet`), as f_833f45c0 takes it. `read(address, out, size)` -> bool:
// guest memory, reads only. Where the game would mark the actor's feet (no table, no component) the answer is none:
// her marker then keeps the old height, which is over the feet, as the game's own cursor would be there.
template <typename R>
Read ReadPoint(std::uint64_t actor, const Vec3& feet, R&& read) {
    Read r;
    std::uint64_t parts = 0, att = 0;
    if (actor == 0 || !read(actor + addr::kActorParts, &parts, sizeof(parts))) return r;
    if (parts == 0) return Read{std::nullopt, Why::no_parts};
    if (!read(parts + addr::kAttention, &att, sizeof(att))) return r;
    if (att == 0) return Read{std::nullopt, Why::no_component};
    std::array<std::uint32_t, 3> raw{};
    for (std::size_t i = 0; i < raw.size(); ++i)
        if (!read(att + addr::kLockPoint + 4 * i, &raw[i], sizeof(raw[i]))) return r;
    if (raw[0] == addr::kNone) return Read{std::nullopt, Why::no_point};
    Vec3 p{};
    std::memcpy(p.data(), raw.data(), sizeof(p));
    if (!Sane(p, feet)) return Read{std::nullopt, Why::strange};
    return Read{p, Why::ok};
}

// What the calc thread last read for each thing her Z can take; the draw thread asks for her target's.
class Board {
public:
    static constexpr std::uint64_t kFreshMs = 500;   // as CoopLocalFairyAim::Board::kFreshMs
    static constexpr std::size_t kMost = 256;

    struct Entry {
        std::optional<Vec3> point;
        Vec3 feet{};
        Why why = Why::unreadable;
        std::uint64_t ms = 0;
    };

    void Note(std::uint64_t actor, const Vec3& feet, const Read& r, std::uint64_t now_ms) {
        if (actor == 0) return;
        std::lock_guard lock(mutex_);
        if (entries_.size() >= kMost) {
            for (auto it = entries_.begin(); it != entries_.end();)
                it = now_ms - std::min(now_ms, it->second.ms) > kFreshMs ? entries_.erase(it) : std::next(it);
            if (entries_.size() >= kMost) entries_.clear();
        }
        entries_[actor] = Entry{r.point, feet, r.why, now_ms == 0 ? 1 : now_ms};
    }
    std::optional<Entry> Of(std::uint64_t actor, std::uint64_t now_ms) const {
        std::lock_guard lock(mutex_);
        const auto it = entries_.find(actor);
        if (it == entries_.end() || now_ms - std::min(now_ms, it->second.ms) > kFreshMs) return std::nullopt;
        return it->second;
    }
    void Clear() {
        std::lock_guard lock(mutex_);
        entries_.clear();
    }

private:
    mutable std::mutex mutex_;
    std::map<std::uint64_t, Entry> entries_;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

// coop_fairy.cpp Around, the calc thread: a thing her Z can take was found at `feet`.
template <typename R>
void Look(std::uint64_t actor, const Vec3& feet, R&& read) {
    if (!TheSwitches().on) return;
    TheBoard().Note(actor, feet, ReadPoint(actor, feet, read), NowMs());
}

// Where her arrow's tip goes for a target: `base` and `height` over it (the marker's own rule, coop_local_fairy_aim.h
// PlaceMarkOver, tries heights from `height` down to `lowest`).
struct Anchor {
    Vec3 base{};
    float height = 0.0f;
    float lowest = 0.0f;
    bool game = false;       // from the game's own point
    float over_feet = 0.0f;  // the game's point over the target's feet (the probe line)
    Why why = Why::unreadable;
};
// `feet` / `old_height` / `old_lowest`: the old rule (by kind). With the switch on and a fresh, sane point of the game's:
// the tip at that point + lift, never lower than the point itself. Anything else: the old rule, exactly.
inline Anchor AnchorOf(const std::optional<Board::Entry>& e, const Vec3& feet, float old_height, float old_lowest,
                       const Switches& sw = TheSwitches()) {
    Anchor a{feet, old_height, old_lowest, false, 0.0f, e ? e->why : Why::unreadable};
    if (!sw.on || !e || !e->point) return a;
    a.base = *e->point;
    a.height = sw.lift;
    a.lowest = 0.0f;
    a.game = true;
    a.over_feet = (*e->point)[1] - e->feet[1];
    return a;
}

}  // namespace CoopLocalMarkPoint
