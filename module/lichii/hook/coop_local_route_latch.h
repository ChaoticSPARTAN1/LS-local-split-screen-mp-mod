// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: a routed notice or prompt stays in the half of the player it came up for, for as long as the game's
// screen is up (no "last writer wins" while it is on screen). Credit: ChaoticSPARTAN1. Stream rc2hud-10-d (follow-up of
// rc2hud-10, review S4 "owners never expire"; ledger B038, B084, B041, B043, B051, B052).
//
// The bug (RC2.1, coop_local_route.h): a routed screen goes to the half of "the player who used an item last" (the
// quick swap's sticky prompt owner) or "the player who started the last event", asked again for every canvas on every
// calc frame. Nothing asks whether the screen is up, so "You don't have any arrows." that came up for player 2 moves to
// player 1's half the frame he touches an item button while it is still on screen; a minigame timer moves at the next
// talk the other player starts. The RC2.1 round logs show the notice's half following every item press
// (rounds/rc2.1r1b and rc2.1r1c last-run-log.txt: "route: the game's SimpleInfo_00 (short notice) in player N's half"
// 1, 2, 1, 2... until the 12-line budget), whether it was up or not.
//
// Whether a screen is up (static read of the game image, tools/re.sh; scratch/vt-slots.txt, scratch/dis-base.txt):
// all twelve routed screens (and Location_00) share one base class, the same vtable slots 41 and 72-75:
//   slot 72 0x802eda10 (open)    [screen+0x1a6] = 2
//   slot 73 0x802f8af0 (close)   [screen+0x1a7] = 0, plays its "close" animation, [screen+0x1a6] = 3
//   slot 75 0x80c80a10 (closed)  [screen+0x1a6] = 0, [screen+0x1a5] = 0
//   slot 41 0x8379bc90 (draw)    draws only when [+0x1a8] == 1, !([+0x1a9] & 1), [+0x1ae] & 0x10, !([+0x1ae] & 0x2000),
//                                [+0x1a6] != 0 and [+0x1a7] != 2  (the same read as rc2hud-10-b's coop_local_mirror.h)
// [guess] [+0x1a6] = 1 is "opening" (no writer of 1 was looked for). "Up" is [+0x1a6] != 0 (open, opening or closing:
// the screen's own life, from its open to its closed), or with LICHII_COOP_LOCAL_UIROUTE_LATCH_UP=draws the game's draw
// test (that can blink with a hold flag; then the latch lets go and takes again).
//
// The latch, per screen: while the screen is down the route follows its owner as in RC2.1. When it comes up, the owner
// is still followed for a short settle (LATCH_SETTLE_MS, 200 ms: [guess] the quick swap's owner may change a frame after
// the game opens the notice, since both come from one press), then the owner of that moment is HELD until the screen is
// down again. It lets go early (and follows the owner again, as RC2.1, until the screen is down) when:
//   - the held player left (no Link any more): player 1's, as the route's own rule says;
//   - the screen stayed up longer than its cap (LATCH_MOST_<KEY>, seconds; [guess] a screen whose state stays "open"
//     for good would otherwise be held by the first owner for ever);
//   - the route was not asked for the screen for LATCH_GAP_MS (500 ms: a whole picture, a carousel fitted in a half):
//     then it takes again from the owner of that moment.
//
// Switches (read once, with the route's config):
//   LICHII_COOP_LOCAL_UIROUTE_LATCH=0          no latch (RC2.1: the owner of each frame); not a guest read is made.
//   LICHII_COOP_LOCAL_UIROUTE_LATCH=probe      the latch is worked out and logged, but the owner of each frame is used.
//   LICHII_COOP_LOCAL_UIROUTE_LATCH_<KEY>=0|on|probe   one screen (KEY as coop_local_route.h kElements).
//   LICHII_COOP_LOCAL_UIROUTE_LATCH_UP=state|draws    what "up" means (default state).
//   LICHII_COOP_LOCAL_UIROUTE_LATCH_MOST_<KEY>=<seconds>  that screen's cap (0: none).
//   LICHII_COOP_LOCAL_UIROUTE_LATCH_SETTLE_MS=<ms>, LICHII_COOP_LOCAL_UIROUTE_LATCH_GAP_MS=<ms>.
// The master LICHII_COOP_LOCAL_UIROUTE=0 turns the route off and this with it. Only screens whose switch is `owner`
// (their default) are latched: p1, p2, whole and the drawn action prompt have nothing to latch. Nothing here acts unless
// the views are split (the route is asked only then), so single player and the normal co-op launch are unchanged.
//
// Standard C++ only (tests/lichii/local_route_latch_test.cpp).
#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>

namespace CoopLocalRouteLatch {

inline constexpr const char* kSwitch = "LICHII_COOP_LOCAL_UIROUTE_LATCH";
inline std::string SwitchOf(const char* key) { return std::string(kSwitch) + "_" + key; }
inline std::string MostSwitchOf(const char* key) { return std::string(kSwitch) + "_MOST_" + key; }

enum class Mode : std::uint8_t { off, on, probe };
enum class UpBy : std::uint8_t { state, draws };

inline Mode ParseMode(const char* v, Mode def = Mode::on) {
    if (v == nullptr || *v == '\0') return def;
    if (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0) return Mode::off;
    if (std::strcmp(v, "probe") == 0) return Mode::probe;
    if (std::strcmp(v, "1") == 0 || std::strcmp(v, "on") == 0) return Mode::on;
    return def;
}
inline UpBy ParseUp(const char* v) { return v != nullptr && std::strcmp(v, "draws") == 0 ? UpBy::draws : UpBy::state; }
// A whole number of `unit`s (ms, or s * 1000); unset or not a number: `def`. Never below 0.
inline std::int64_t ParseNumber(const char* v, std::int64_t def, std::int64_t unit = 1) {
    if (v == nullptr || *v == '\0') return def;
    char* end = nullptr;
    const double d = std::strtod(v, &end);
    if (end == v || *end != '\0' || !(d >= 0.0) || d > 1.0e7) return def;
    return static_cast<std::int64_t>(d * static_cast<double>(unit));
}

// [guess] each screen's cap: longer than the game ever keeps it up in play. The round's "was up for" lines tune them.
inline std::int64_t DefaultMostMs(const char* key) {
    struct K {
        const char* key;
        std::int64_t s;
    };
    static constexpr K kMost[] = {{"NOTICE", 20},  {"TUTORIAL", 120}, {"CHALLENGE", 20}, {"LINES", 60},
                                  {"TIMER", 900},  {"MGCOUNT", 900},  {"READYGO", 20},   {"FINISH", 30}};
    for (const K& k : kMost)
        if (key != nullptr && std::strcmp(k.key, key) == 0) return k.s * 1000;
    return 60 * 1000;
}

struct Global {
    Mode mode = Mode::on;
    UpBy up = UpBy::state;
    std::int64_t settle_ms = 200;
    std::int64_t gap_ms = 500;
};
struct Setting {
    Mode mode = Mode::on;
    std::int64_t most_ms = 0;   // 0: no cap
};
using GetEnv = std::function<const char*(const char*)>;
inline Global GlobalFrom(const GetEnv& get) {
    Global g;
    g.mode = ParseMode(get(kSwitch));
    g.up = ParseUp(get((std::string(kSwitch) + "_UP").c_str()));
    g.settle_ms = ParseNumber(get((std::string(kSwitch) + "_SETTLE_MS").c_str()), g.settle_ms);
    g.gap_ms = ParseNumber(get((std::string(kSwitch) + "_GAP_MS").c_str()), g.gap_ms);
    return g;
}
inline Setting SettingFrom(const GetEnv& get, const char* key) {
    Setting s;
    s.mode = ParseMode(get(SwitchOf(key).c_str()));
    s.most_ms = ParseNumber(get(MostSwitchOf(key).c_str()), DefaultMostMs(key), 1000);
    return s;
}
inline Mode Effective(const Global& g, const Setting& s) {
    if (g.mode == Mode::off || s.mode == Mode::off) return Mode::off;
    if (g.mode == Mode::probe || s.mode == Mode::probe) return Mode::probe;
    return Mode::on;
}

// ---- The game's screen: its base fields (static read, see the top) ---------------------------------------------------
namespace addr {
inline constexpr std::uint64_t kClose = 0x1a5;   // 5 bytes from here: close, state, state b, enabled, hold
inline constexpr std::uint64_t kFlags = 0x1ae;
inline constexpr std::uint16_t kFlagShown = 0x10, kFlagOff = 0x2000;
}  // namespace addr
struct Base {
    std::uint8_t close = 0, state = 0, state_b = 0, enabled = 0, hold = 0;
    std::uint16_t flags = 0;
};
using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
// The base fields of the screen at `screen`; none when it is not a `vtable` screen (freed, or another object now).
inline std::optional<Base> ReadBase(const ReadFn& read, std::uint64_t screen, std::uint64_t vtable) {
    std::uint64_t vt = 0;
    std::uint8_t b[5]{};
    Base o;
    if (!read || screen == 0 || !read(screen, &vt, 8) || vt != vtable || !read(screen + addr::kClose, b, sizeof b) ||
        !read(screen + addr::kFlags, &o.flags, 2))
        return std::nullopt;
    o.close = b[0], o.state = b[1], o.state_b = b[2], o.enabled = b[3], o.hold = b[4];
    return o;
}
// The game's own draw test (slot 41).
inline bool GameDraws(const Base& b) {
    return b.enabled == 1 && (b.hold & 1) == 0 && (b.flags & addr::kFlagShown) != 0 && (b.flags & addr::kFlagOff) == 0 &&
           b.state != 0 && b.state_b != 2;
}
inline bool UpOf(const Base& b, UpBy by) { return by == UpBy::draws ? GameDraws(b) : b.state != 0; }

// ---- One screen's latch ----------------------------------------------------------------------------------------------
// What happened on this ask (several can happen at once).
enum Event : std::uint16_t {
    kNone = 0,
    kOpened = 1 << 0,    // the screen came up
    kHeld = 1 << 1,      // the settle is over: the owner of now is held
    kKept = 1 << 2,      // the owner changed while held: the screen stays (the jump the latch prevents)
    kClosed = 1 << 3,    // the screen went down (up_ms, seat, kept tell its run)
    kTooLong = 1 << 4,   // up longer than its cap: follows the owner again until it is down
    kLeft = 1 << 5,      // the held player left: follows the owner again until it is down
    kGap = 1 << 6,       // not asked for longer than the gap: taken again from now
    kUnread = 1 << 7,    // the screen could not be read: the owner of each frame (RC2.1)
};
struct Result {
    int seat = 0;             // the seat the route should use now
    bool hold = false;        // `seat` is a held one (not the owner of now)
    std::uint16_t ev = kNone;
    int held_seat = -1;       // the seat held in this run (-1: none yet)
    std::int64_t up_ms = 0;   // how long the screen has been up (on kClosed: the whole run)
    int kept = 0;             // owner changes kept out in this run
};

class Latch {
public:
    // `up`: the screen is up now (none: it could not be read). `live`: the route's owner now. `in_play`: bit k = seat
    // k has a Link (seat 0 always counts). `now`: ms.
    Result Ask(std::optional<bool> up, int live, std::uint32_t in_play, std::int64_t now, const Global& g, const Setting& s) {
        Result r;
        r.seat = live;
        const Mode m = Effective(g, s);
        if (m == Mode::off) {
            Reset();
            return r;
        }
        if (asked_ && up_ && now - last_ms_ > g.gap_ms) r.ev |= kGap, Reset();
        asked_ = true, last_ms_ = now;
        if (!up) {
            if (!unread_) r.ev |= kUnread;
            Reset();
            unread_ = true;
            return r;
        }
        unread_ = false;
        if (!*up) {
            if (up_) {
                r.ev |= kClosed, r.up_ms = now - since_, r.held_seat = held_ ? seat_ : -1, r.kept = kept_;
                Reset();
            }
            return r;
        }
        if (!up_) up_ = true, since_ = now, held_ = false, free_ = false, kept_ = 0, seat_ = live, r.ev |= kOpened;
        r.up_ms = now - since_;
        if (!held_ && !free_) {
            seat_ = live;
            if (now - since_ < g.settle_ms) return r;
            held_ = true, last_live_ = live, r.ev |= kHeld;
        }
        r.held_seat = held_ ? seat_ : -1, r.kept = kept_;
        if (free_) return r;
        if (seat_ != 0 && ((in_play >> seat_) & 1u) == 0) {
            free_ = true, r.ev |= kLeft;
            return r;
        }
        if (s.most_ms > 0 && now - since_ > s.most_ms) {
            free_ = true, r.ev |= kTooLong;
            return r;
        }
        if (live != last_live_) {
            last_live_ = live;
            if (live != seat_) kept_++, r.kept = kept_, r.ev |= kKept;
        }
        if (m == Mode::probe) return r;   // (worked out and said, not used)
        r.seat = seat_, r.hold = true;
        return r;
    }
    // Not asked for longer than the gap (the calc thread's frame step): let go. True when it was up.
    bool Expire(std::int64_t now, const Global& g) {
        if (!asked_ || !up_ || now - last_ms_ <= g.gap_ms) return false;
        Reset();
        return true;
    }
    void Reset() { up_ = held_ = free_ = false, kept_ = 0, since_ = 0, seat_ = 0, last_live_ = 0; }
    bool Up() const { return up_; }
    bool Holding() const { return up_ && held_ && !free_; }
    int Seat() const { return seat_; }

private:
    bool asked_ = false, up_ = false, held_ = false, free_ = false, unread_ = false;
    std::int64_t last_ms_ = 0, since_ = 0;
    int seat_ = 0, last_live_ = 0, kept_ = 0;
};

}  // namespace CoopLocalRouteLatch
