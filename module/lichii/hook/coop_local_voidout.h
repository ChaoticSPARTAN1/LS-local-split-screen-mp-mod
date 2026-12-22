// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: an extra player's void-out is its own (bug ledger B086, rc2-auto-25). Credit: ChaoticSPARTAN1.
//
// In split screen there is ONE game. When player 2's Player (the game's own second Player, Saria's stand-in) falls
// into a pit, the game asks its event manager for its void-out event, DmF_SY_FallDown (EventPlayerAbyss,
// ReturnFromAbyss, FallDownFade, a fast reload at the return point: romfs Event/EventFlow). That event and its reload
// take the whole game: in round saa7 player 2's tumble reloaded the scene for BOTH players and sent player 1 back to
// the save's start (HyruleField_Adult). Single player returns only the one who fell.
//
// So, while the split is on, a request for the game's void-out (Kind: DmF_SY_FallDown, or DmF_SY_GameOver while
// player 1 is alive) is judged at the event-request wrap (HOS_COOP_WRAP_EVENT_REQUEST of Hookshot, any game thread):
// - Who asked (first, review round 1): the request's two link members (arg + 0x1950 and + 0x1968, the member the
//   game's member request links its asker into with 0x2bc440: docs/dungeon.md) are read as words and matched against
//   the Players' actor addresses, which the calc thread publishes each frame. A word equal to player 1's Player: it is
//   player 1's own, ALWAYS let pass. A word equal to an extra player's Player: hers, refused (the manager's "not
//   taken") whenever a refusal may happen at all (split on, player 1 in play and alive, no event, no load), however
//   the heights look. [GUESS until the probe shows it] that the game links the Player there for its abyss request:
//   the probe logs the six words with every void-out request, so the next round shows it.
// - Asker not named (fallback): refused only on POSITIVE evidence that an extra player fell: she dropped at least
//   kExtraFallingM in 1.5 s and at least kLeadM more than player 1, and player 1 dropped under kP1FallingM. Never on a
//   tie (review round 1, blocker 1): a no-drop void-out with no named asker is the game's own, as in single player, so
//   player 1 is never left in the abyss on a retry nobody proved. Cost: a no-drop fall of hers (saa7's own kind) is
//   then covered only when the link names her Player.
// - Seat (calc thread): the refused player then hides (the Director deletes its Player, so it leaves the abyss) and
//   is recreated at a recent verified foothold on a confirmed P2 fall. P1 joins her there after arrival.
//   Without a verified return point, or on a game over, use the normal respawn beside P1.
//   Back only once its old Player was seen gone or a different Player is there (never the old one still in the pit).
// - Safety valve (fallback only): if the same kind of request keeps coming once that player's Player has been gone
//   kGoneGraceMs, or kRefuseForMs after the first refusal, it was not hers: it is let through, and the fallback stays
//   shut for kCooldownMs.
// - Probe: every event the game asks for while the split is on, and the last one before each scene load, are logged
//   with both players' heights and who asked. Void-out requests, refusals, let-throughs, the other send-back events
//   and the scene-load lines have their own ring and caps (review round 1, blocker 2), so doors and talks never cut
//   them. The rounds judge some cells by what the log does NOT say, so the log is complete or says that it is not
//   (review round 2, ProbeLog below): repeats are counted and said as one "line N repeated K times" line, a cap that
//   is reached says so once, requests the ring had no room for are counted and said, and "void-out probe: on" is said
//   once when the split first comes on. Every numbered line is also closed by exactly one later line (its count, or
//   "line N closed: no repeats"; fix round 3), so the round tool can tell whether a line said before a cell could
//   still fold the cell's requests into itself.
//
// Off-switches (read once; unset or anything but "0": on). Nothing here acts unless local co-op's split is on.
//   LICHII_COOP_LOCAL_P2_VOIDOUT=0          no refusal, no hiding: the game's own void-out for everyone (as RC2.1)
//   LICHII_COOP_LOCAL_P2_VOIDOUT_HEIGHTS=0  no heights fallback: only a request that names an extra player's Player
//                                           is refused; one that names nobody is always the game's own (review round 2)
//   LICHII_COOP_LOCAL_P2_VOIDOUT_PROBE=0    no probe lines
// With both LICHII_COOP_LOCAL_P2_VOIDOUT=0 and _PROBE=0 the event-request wrap reads nothing beyond the event's name,
// as in RC2.1 (fix round 3). The gate also needs LICHII_COOP_LOCAL_MOMENTS on (player 1's life is read by the
// moments): off, nothing is refused.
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
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop/host/bounded_queue.hpp"

namespace CoopLocalVoidOut {

inline constexpr int kMostExtra = 3;

struct Switches {
    bool on = true;
    bool heights = true;   // (the fallback by heights, for a request that names nobody)
    bool probe = true;
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        Switches s;
        s.on = !off("LICHII_COOP_LOCAL_P2_VOIDOUT");
        s.heights = !off("LICHII_COOP_LOCAL_P2_VOIDOUT_HEIGHTS");
        s.probe = !off("LICHII_COOP_LOCAL_P2_VOIDOUT_PROBE");
        return s;
    }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}
// The event-request wrap reads a request's link words only when the gate or the probe can use them (fix round 3:
// both switched off, the wrap reads what RC2.1 read, the event's name and nothing more).
inline bool WantLinks(const Switches& sw) { return sw.on || sw.probe; }

// The game's events that send "the player" back after a fall. Asked for by an extra player's Player, each takes
// player 1 and the whole game with it (romfs Event/EventFlow; names checked in the game's files). Other "send back"
// events (OutOfNoEscapeArea, Enemy_Wallmaster_ReturnToEntrance) are not refused: player 1 can set them off with no
// fall to tell them apart; the probe logs them.
enum class Kind : std::uint8_t { none, fall, game_over };
inline Kind KindOf(std::string_view name) {
    if (name == "DmF_SY_FallDown") return Kind::fall;        // the void-out (abyss)
    if (name == "DmF_SY_GameOver") return Kind::game_over;   // also its "return from abyss" path (player 1 alive)
    return Kind::none;
}
// Installed maps with a lava surface (Banc HardLavaPlane). A high approach
// can briefly pass the floor-loss threshold before the game detects contact.
inline bool NearLava(std::string_view scene, float y, float above) {
    if (!std::isfinite(y)) return false;
    const auto near = [y, above](float plane) { return y >= plane - .8f && y <= plane + above; };
    bool lava = false;
    if (scene == "DeathMountainCrater_Child" || scene == "DeathMountainCrater_Adult") lava = near(106.3f);
    else if (scene == "FireTemple")
        lava = near(97.1f) || near(99.5f) || near(101.5f) || near(136.7f) || near(143.7f) ||
               near(180.1f) || near(180.8f) || near(189.8f);
    else if (scene == "VolvagiaStage") lava = near(97.1f);
    else if (scene == "DodongoCavern" || scene == "DodongoStage") lava = near(72.5f);
    else if (scene == "GerudoTrainingGround") lava = near(90.f);
    else if (scene == "InsideGanonCastle") lava = near(100.2f);
    return lava;
}
// Refusing a P2 lava reset also skips the native one-heart deduction.
// The presentation frame can see the request just before or after contact.
inline int LavaCost(Kind refused, std::string_view scene, float y, bool double_defense) {
    return refused == Kind::fall && NearLava(scene, y, .8f) ? (double_defense ? 2 : 4) : 0;
}
inline const char* Text(Kind k) {
    switch (k) {
    case Kind::none: return "none";
    case Kind::fall: return "void-out";
    case Kind::game_over: return "game over";
    }
    return "?";
}

// The other "send back" events: never refused, but the probe watches them like a void-out (own ring and cap, the link
// words read and shown), because saa7's own event may have been one of them (review round 1: the clip shows her lying
// on the roots, not falling). [GUESS] that the game asks for them by their flow names.
inline bool FireReturn(std::string_view name) {
    return name == "FireReset" || name.ends_with("_FireReset") ||
           name == "ReturnFromFire" || name.ends_with("_ReturnFromFire");
}
inline bool SendBack(std::string_view name) {
    return name == "OutOfNoEscapeArea" || name == "Enemy_Wallmaster_ReturnToEntrance" || FireReturn(name);
}
// The probe reads the request's link words for these.
inline bool Watched(std::string_view name) { return KindOf(name) != Kind::none || SendBack(name); }

inline constexpr std::int64_t kWindowMs = 1500;     // a player's drop: its highest point over this, minus now
inline constexpr float kP1FallingM = 2.0f;          // player 1 dropped this much: maybe its own fall, fallback shut
inline constexpr float kExtraFallingM = 2.0f;       // fallback: an extra player must have dropped this much ...
inline constexpr float kLeadM = 1.0f;               // ... and this much more than player 1
inline constexpr std::int64_t kRefuseForMs = 3000;  // one episode refuses for this long at most
inline constexpr std::int64_t kGoneGraceMs = 500;   // ... and only until that player's Player is gone this long
inline constexpr std::int64_t kCooldownMs = 10000;  // after a let-through: shut this long
inline constexpr std::int64_t kDownMs = 1000;       // hidden at least this long (the Director deletes it)
inline constexpr std::int64_t kGoneWaitMs = 6000;   // ... made again after this even if never seen gone
inline constexpr std::int64_t kBackWaitMs = 10000;  // made again: back within this, else given up (logged)

// The request's link members (docs/dungeon.md: the AI node frees two string members at +0x1968 and +0x1950; the
// member request links its asker actor into +0x1950 with 0x2bc440). Their inner layout is not known, so all six words
// are matched by value against the Players' actor addresses (never dereferenced) and logged by the probe.
inline constexpr std::uint64_t kArgLinks = 0x1950;
inline constexpr int kLinkWords = 6;   // +0x1950 .. +0x1980
using Links = std::array<std::uint64_t, kLinkWords>;

// Who asked: kNobody (no word names a Player), 0 player 1, 1 to 3 that extra seat.
inline constexpr int kNobody = -1;
inline int AskerOf(const Links& words, std::uint64_t p1_actor, const std::array<std::uint64_t, kMostExtra>& seats) {
    int found = kNobody;
    for (const std::uint64_t w : words) {
        if (w == 0) continue;
        if (w == p1_actor) return 0;   // (player 1 named at all: its own, the safe side)
        for (int k = 1; k <= kMostExtra; k++)
            if (w == seats[static_cast<std::size_t>(k - 1)] && found == kNobody) found = k;
    }
    return found;
}

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// One player's height over the last kWindowMs (calc thread).
class Drop {
public:
    // y: its height now (none: not known, the window starts again).
    void Step(std::optional<float> y, std::int64_t now_ms) {
        if (!y) {
            seen_.clear();
            now_.reset();
            return;
        }
        while (!seen_.empty() && now_ms - seen_.front().first > kWindowMs) seen_.pop_front();
        while (!seen_.empty() && seen_.back().second <= *y) seen_.pop_back();   // (a falling max: the front)
        seen_.emplace_back(now_ms, *y);
        now_ = y;
    }
    // How far it is below its highest point of the window (0: not known or rising).
    float Of() const { return now_ && !seen_.empty() ? std::max(0.0f, seen_.front().second - *now_) : 0.0f; }
    std::optional<float> Now() const { return now_; }

private:
    std::deque<std::pair<std::int64_t, float>> seen_;
    std::optional<float> now_;
};

// What the calc thread knows this frame for the gate.
struct ArmIn {
    bool on = false;                  // the switch, and the split on (two views)
    bool heights = true;              // the heights fallback's own switch (off: a named asker only)
    bool game = false;                // player 1 in play, its scene known
    bool event = false;               // an event plays
    bool loading = false;             // a scene load
    std::optional<std::int32_t> p1_life;   // player 1's life (none: not read)
    float p1_drop = 0.0f;             // Drop::Of of player 1
    std::array<bool, kMostExtra> live{};   // seat k (index k-1) has its Player in play, not hidden or respawning
    std::array<float, kMostExtra> drop{};  // its Drop::Of
};
struct Arm {
    bool armed = false;     // fallback: the heights alone blame `seat` (asker not named)
    int seat = 0;           // the extra player the heights blame (1 to 3; 0: none)
    bool p1_alive = false;  // player 1's life read and above 0
    bool may = false;       // a refusal may happen at all: split on, player 1 in play and alive, no event, no load
    std::uint8_t live = 0;  // bit k-1: seat k in play (a named asker must be one of these, or the episode's seat)
    bool fallback = true;   // a request that names nobody may be refused at all (the heights, an open episode)
    bool operator==(const Arm&) const = default;
};
inline Arm Arming(const ArmIn& in) {
    Arm a;
    a.fallback = in.heights;
    a.p1_alive = in.p1_life && *in.p1_life > 0;
    if (!in.on || !in.game || in.event || in.loading || !a.p1_alive) return a;
    a.may = true;
    for (int k = 1; k <= kMostExtra; k++)
        if (in.live[static_cast<std::size_t>(k - 1)]) a.live |= static_cast<std::uint8_t>(1u << (k - 1));
    if (!in.heights) return a;                 // (the fallback switched off: the heights blame nobody)
    if (in.p1_drop >= kP1FallingM) return a;   // (player 1 falls: the heights blame nobody)
    float most = -1.0f;
    int seat = 0;
    for (int k = 1; k <= kMostExtra; k++) {
        const std::size_t i = static_cast<std::size_t>(k - 1);
        if (in.live[i] && in.drop[i] > most) most = in.drop[i], seat = k;
    }
    // (positive evidence only: she fell, and clearly further than player 1; never on a tie, review round 1)
    if (seat != 0 && most >= kExtraFallingM && most >= in.p1_drop + kLeadM) a.armed = true, a.seat = seat;
    return a;
}

// What the gate knows at a request.
struct Ask {
    Kind kind = Kind::none;
    Arm arm;
    int asker = kNobody;             // AskerOf the request's link words
    std::int64_t now_ms = 0;
    int episode_seat = 0;            // a refusal episode runs for this seat (0: none)
    std::int64_t episode_since_ms = 0;
    std::int64_t gone_since_ms = 0;  // that seat's Player gone since (0: not seen gone)
    std::int64_t shut_until_ms = 0;  // the cooldown
};
enum class Verdict : std::uint8_t { pass, refuse, let_through };
struct Decision {
    Verdict verdict = Verdict::pass;
    int seat = 0;
    int asker = kNobody;
};
// Pure: the gate's rule.
inline Decision Decide(const Ask& a) {
    Decision d;
    d.asker = a.asker;
    if (a.kind == Kind::none) return d;
    if (a.asker == 0) return d;   // (player 1's own: never refused)
    if (a.asker >= 1 && a.asker <= kMostExtra) {
        // (hers, named by the request: refused whenever a refusal may happen, whatever the heights say)
        const bool in_play = (a.arm.live & (1u << (a.asker - 1))) != 0 || a.episode_seat == a.asker;
        if (a.arm.may && in_play) d.verdict = Verdict::refuse, d.seat = a.asker;
        return d;
    }
    if (!a.arm.fallback) return d;   // (nobody named and the fallback off: the game's own, also in an open episode)
    if (a.now_ms < a.shut_until_ms) return d;
    if (a.episode_seat != 0) {
        const bool gone_long = a.gone_since_ms != 0 && a.now_ms - a.gone_since_ms >= kGoneGraceMs;
        if (gone_long || a.now_ms - a.episode_since_ms >= kRefuseForMs || (a.kind == Kind::game_over && !a.arm.p1_alive)) {
            d.verdict = Verdict::let_through;
            return d;
        }
        d.verdict = Verdict::refuse, d.seat = a.episode_seat;
        return d;
    }
    if (!a.arm.armed || a.arm.seat == 0) return d;
    if (a.kind == Kind::game_over && !a.arm.p1_alive) return d;
    d.verdict = Verdict::refuse, d.seat = a.arm.seat;
    return d;
}

// A request, as the probe logs it.
struct Seen {
    char name[64] = {};
    bool taken = false;
    std::uint8_t verdict = 0;   // Verdict
    std::uint8_t seat = 0;
    std::int8_t asker = kNobody;
    Links links{};              // (read only for the watched events: void-out kinds and send-back events)
    std::int64_t at_ms = 0;
    std::uint32_t episode = 0;  // the gate's refusal episode open when it was noted (0: none)
};
// The probe's lanes, each with its own cap: a void-out kind, a refusal or a let-through / another send-back event /
// every other event (doors, chests, talks).
enum class Lane : std::uint8_t { key, watch, other };
inline Lane LaneOf(const Seen& s) {
    if (KindOf(s.name) != Kind::none || static_cast<Verdict>(s.verdict) != Verdict::pass) return Lane::key;
    return SendBack(s.name) ? Lane::watch : Lane::other;
}
// The key and watch lanes share their own ring, so doors and talks never crowd them out.
inline bool Key(const Seen& s) { return LaneOf(s) != Lane::other; }

// The gate: armed by the calc thread, asked on the game's threads. No lock, nothing allocated on the game's side.
class Gate {
public:
    // Calc thread, each frame.
    void Publish(const Arm& a) {
        p1_alive_.store(a.p1_alive, std::memory_order_relaxed);
        may_.store(a.may, std::memory_order_relaxed);
        live_.store(a.live, std::memory_order_relaxed);
        fallback_.store(a.fallback, std::memory_order_relaxed);
        seat_.store(a.armed ? a.seat : 0, std::memory_order_release);
    }
    // Calc thread, each frame: the Players' actors (0: none), to name a request's asker.
    void SetActors(std::uint64_t p1, const std::array<std::uint64_t, kMostExtra>& seats) {
        p1_actor_.store(p1, std::memory_order_relaxed);
        for (std::size_t i = 0; i < seats.size(); i++) seat_actor_[i].store(seats[i], std::memory_order_relaxed);
    }
    // Calc thread, each frame: whether the split is on (the probe keeps only the split's requests).
    void SetSplit(bool split) { split_.store(split, std::memory_order_relaxed); }
    // Any thread: the split is on (the wrap reads a request's link words only then: normal co-op reads nothing more).
    bool Split() const { return split_.load(std::memory_order_relaxed); }
    // Calc thread: the moments step did not run this frame (the title, a load with its views off): nothing armed,
    // no open episode (review round 1: no stale arm).
    void Idle() {
        Publish({});
        SetSplit(false);
        if (const int s = EpisodeSeat(); s != 0) EndEpisode(s);
    }
    // Calc thread: seat k's Player is gone since `ms` (0: it is there, or not known).
    void SetGone(int seat, std::int64_t ms) {
        if (seat >= 1 && seat <= kMostExtra) gone_[I(seat)].store(ms, std::memory_order_release);
    }
    // Calc thread: seat k is back (or the episode is over): the next fall is a new one.
    void EndEpisode(int seat) {
        int s = seat;
        if (episode_seat_.compare_exchange_strong(s, 0, std::memory_order_acq_rel)) SetGone(seat, 0);
    }
    // Any game thread, at the request (before the game's function). The seat refused for (0: the game runs it).
    // links: the request's link words (zeros: not read).
    Decision OnRequest(std::string_view name, const Links& links, std::int64_t now_ms) {
        Ask a;
        a.kind = KindOf(name);
        if (a.kind == Kind::none && !SendBack(name)) return {};
        std::array<std::uint64_t, kMostExtra> seats{};
        for (std::size_t i = 0; i < seats.size(); i++) seats[i] = seat_actor_[i].load(std::memory_order_relaxed);
        a.asker = AskerOf(links, p1_actor_.load(std::memory_order_relaxed), seats);
        if (a.kind == Kind::none) {   // (a send-back event: never refused; who asked is named for the probe only)
            Decision d;
            d.asker = a.asker;
            return d;
        }
        a.now_ms = now_ms;
        a.arm.seat = seat_.load(std::memory_order_acquire);
        a.arm.armed = a.arm.seat != 0;
        a.arm.p1_alive = p1_alive_.load(std::memory_order_relaxed);
        a.arm.may = may_.load(std::memory_order_relaxed);
        a.arm.live = live_.load(std::memory_order_relaxed);
        a.arm.fallback = fallback_.load(std::memory_order_relaxed);
        a.episode_seat = episode_seat_.load(std::memory_order_acquire);
        a.episode_since_ms = episode_since_.load(std::memory_order_relaxed);
        if (a.episode_seat != 0) a.gone_since_ms = gone_[I(a.episode_seat)].load(std::memory_order_acquire);
        a.shut_until_ms = shut_until_.load(std::memory_order_relaxed);
        const Decision d = Decide(a);
        if (d.verdict == Verdict::refuse) {
            if (a.episode_seat == 0) {
                episode_since_.store(now_ms, std::memory_order_relaxed);
                int none = 0;
                if (episode_seat_.compare_exchange_strong(none, d.seat, std::memory_order_acq_rel))
                    episode_no_.fetch_add(1, std::memory_order_acq_rel);   // (a new episode: the probe folds by it)
                refused_[I(d.seat)].store(a.kind, std::memory_order_release);
            } else if (d.seat != a.episode_seat) {
                refused_[I(d.seat)].store(a.kind, std::memory_order_release);   // (another seat, named: its own hide)
            }
        } else if (d.verdict == Verdict::let_through) {
            shut_until_.store(now_ms + kCooldownMs, std::memory_order_relaxed);
            let_through_.store(true, std::memory_order_release);
        }
        return d;
    }
    Decision OnRequest(std::string_view name, std::int64_t now_ms) { return OnRequest(name, Links{}, now_ms); }
    // Any game thread, after the game's function (or ours): for the probe.
    void Note(std::string_view name, bool taken, const Decision& d, const Links& links, std::int64_t now_ms) {
        if (!TheSwitches().probe || !split_.load(std::memory_order_relaxed)) return;
        Seen s;
        const std::size_t n = std::min(name.size(), sizeof s.name - 1);
        std::memcpy(s.name, name.data(), n);
        s.taken = taken;
        s.verdict = static_cast<std::uint8_t>(d.verdict);
        s.seat = static_cast<std::uint8_t>(d.seat);
        s.asker = static_cast<std::int8_t>(d.asker);
        s.links = links;
        s.at_ms = now_ms;
        s.episode = EpisodeNo();
        if (Key(s)) {
            // (own ring: never crowded out by doors and talks; full: counted, and said by the calc thread)
            if (!key_.push(s)) key_lost_.fetch_add(1, std::memory_order_relaxed);
        } else {
            seen_.push(s);   // (full: dropped; nobody read for a while. Never judged by its absence)
        }
    }
    void Note(std::string_view name, bool taken, const Decision& d, std::int64_t now_ms) {
        Note(name, taken, d, Links{}, now_ms);
    }
    // Calc thread.
    Kind TakeRefusal(int seat) {
        if (seat < 1 || seat > kMostExtra) return Kind::none;
        return refused_[I(seat)].exchange(Kind::none, std::memory_order_acq_rel);
    }
    bool TakeRefused(int seat) { return TakeRefusal(seat) != Kind::none; }
    bool TakeLetThrough() { return let_through_.exchange(false, std::memory_order_acq_rel); }
    // The key ring first, then the others.
    bool PopSeen(Seen& out) { return key_.pop(out) || seen_.pop(out); }
    int EpisodeSeat() const { return episode_seat_.load(std::memory_order_acquire); }
    // The open episode's number (0: none open). Each new episode has a new number.
    std::uint32_t EpisodeNo() const {
        return EpisodeSeat() != 0 ? episode_no_.load(std::memory_order_acquire) : 0;
    }
    // Calc thread: key or watched requests the ring had no room for since the last call.
    std::uint32_t TakeKeyLost() { return key_lost_.exchange(0, std::memory_order_relaxed); }
    // (the unit tests only: the process has one gate, so each case starts from a fresh one, its cooldown included;
    // the game never calls this)
    void Reset() {
        Idle();
        for (int k = 1; k <= kMostExtra; k++) EndEpisode(k), TakeRefused(k), SetGone(k, 0);
        SetActors(0, {});
        TakeLetThrough();
        TakeKeyLost();
        shut_until_.store(0, std::memory_order_relaxed);
        episode_since_.store(0, std::memory_order_relaxed);
        Seen s;
        while (PopSeen(s)) {
        }
    }

private:
    static std::size_t I(int seat) { return static_cast<std::size_t>(seat - 1); }
    std::atomic<int> seat_{0};
    std::atomic<bool> p1_alive_{false};
    std::atomic<bool> may_{false};
    std::atomic<std::uint8_t> live_{0};
    std::atomic<bool> fallback_{true};
    std::atomic<std::uint64_t> p1_actor_{0};
    std::array<std::atomic<std::uint64_t>, kMostExtra> seat_actor_{};
    std::atomic<int> episode_seat_{0};
    std::atomic<std::uint32_t> episode_no_{0};
    std::atomic<std::uint32_t> key_lost_{0};
    std::atomic<std::int64_t> episode_since_{0};
    std::atomic<std::int64_t> shut_until_{0};
    std::array<std::atomic<std::int64_t>, kMostExtra> gone_{};
    std::array<std::atomic<Kind>, kMostExtra> refused_{};
    std::atomic<bool> let_through_{false};
    std::atomic<bool> split_{false};
    coop::host::BoundedQueue<Seen, 64> key_;
    coop::host::BoundedQueue<Seen, 32> seen_;
};
inline Gate& TheGate() {
    static Gate g;
    return g;
}

// One extra player's void-out (calc thread): refused -> hidden -> made again beside player 1.
class Seat {
public:
    enum class Phase : std::uint8_t { up, out, back };
    struct In {
        bool on = false;              // the switch and the seat in play with the split on
        bool refused = false;         // the gate refused a request for it since the last frame
        std::uint64_t actor = 0;      // its Player (0: none now)
        std::int64_t now_ms = 0;
    };
    struct Out {
        bool hidden = false;          // left out of the Director's targets
        bool began = false;           // this frame: its void-out began
        bool arrive = false;          // this frame: it is back (made again)
        bool gave_up = false;         // this frame: not made again in kBackWaitMs (the Director's own retries go on)
        bool stale = false;           // with gave_up: its old Player was never seen gone (still the one in the pit)
        std::int64_t gone_since_ms = 0;   // its Player gone since (0: not seen gone)
        bool ended = false;           // this frame: the episode is over (back or given up, or switched off)
    };
    Out Step(const In& in) {
        Out o;
        if (!in.on) {
            // (a refusal handed over while off also closes the gate's episode at once, review round 1)
            o.ended = phase_ != Phase::up || in.refused;
            phase_ = Phase::up, gone_ = 0, from_ = 0;
            return o;
        }
        switch (phase_) {
        case Phase::up:
            if (in.refused)
                phase_ = Phase::out, since_ = in.now_ms, gone_ = 0, from_ = in.actor, o.began = true, o.hidden = true;
            break;
        case Phase::out:
            o.hidden = true;
            if (in.actor == 0 && gone_ == 0) gone_ = in.now_ms;
            if (in.now_ms - since_ >= kGoneWaitMs || (gone_ != 0 && in.now_ms - since_ >= kDownMs))
                phase_ = Phase::back, since_ = in.now_ms, o.hidden = false;
            break;
        case Phase::back:
            if (in.actor == 0 && gone_ == 0) gone_ = in.now_ms;
            // (back only as a new Player: the old one gone first, or another actor; review round 1)
            if (in.actor != 0 && (gone_ != 0 || in.actor != from_)) {
                o.arrive = true, o.ended = true, phase_ = Phase::up, gone_ = 0, from_ = 0;
            } else if (in.now_ms - since_ >= kBackWaitMs) {
                o.gave_up = true, o.stale = in.actor != 0 && in.actor == from_ && gone_ == 0;
                o.ended = true, phase_ = Phase::up, gone_ = 0, from_ = 0;
            }
            break;
        }
        o.gone_since_ms = gone_;
        return o;
    }
    Phase Now() const { return phase_; }

private:
    Phase phase_ = Phase::up;
    std::int64_t since_ = 0;
    std::int64_t gone_ = 0;
    std::uint64_t from_ = 0;   // its Player when refused
};

// Who asked, as the probe says it (pure). The watched events also show the six link words.
inline std::string AskerText(const Seen& s) {
    std::string t;
    if (s.asker == 0) t = "asked by player 1 (its Player is in the request's link)";
    else if (s.asker >= 1 && s.asker <= kMostExtra)
        t = "asked by player " + std::to_string(s.asker + 1) + " (its Player is in the request's link)";
    else t = "asker not named by the request's link";
    if (Watched(s.name)) {
        t += " [link";
        for (const std::uint64_t w : s.links) {
            char b[24];
            std::snprintf(b, sizeof b, " %llx", static_cast<unsigned long long>(w));
            t += b;
        }
        t += "]";
    }
    return t;
}

// What the gate and the game did with a request, as the probe says it (pure).
inline std::string VerdictText(const Seen& s) {
    switch (static_cast<Verdict>(s.verdict)) {
    case Verdict::pass: break;
    case Verdict::refuse: return "refused for player " + std::to_string(s.seat + 1) + " (her own void-out)";
    case Verdict::let_through:
        return std::string("let through (the refused player is gone: not hers), ") + (s.taken ? "taken" : "not taken");
    }
    return s.taken ? "taken" : "not taken";
}
// The event's name with what it is, as the probe says it (pure).
inline std::string EventText(const Seen& s) {
    const Kind k = KindOf(s.name);
    return std::string("event '") + s.name + "'" +
           (k != Kind::none ? std::string(" (") + Text(k) + ")"
                            : std::string(SendBack(s.name) ? " (a send-back event, never refused)" : ""));
}

// The probe's text for one request (pure).
inline std::string SeenText(const Seen& s, std::optional<float> p1_y, float p1_drop, std::optional<std::int32_t> p1_life,
                            std::optional<float> p2_y, float p2_drop, const Arm& arm) {
    const auto f = [](float v) {
        char b[32];
        std::snprintf(b, sizeof b, "%.2f", static_cast<double>(v));
        return std::string(b);
    };
    return "void-out probe: the game asked for " + EventText(s) + ": " + VerdictText(s) + "; " + AskerText(s) +
           "; player 1 y " + (p1_y ? f(*p1_y) : std::string("?")) + " fell " + f(p1_drop) + " m in 1.5 s, life " +
           (p1_life ? std::to_string(*p1_life) : std::string("?")) + "; player 2 y " +
           (p2_y ? f(*p2_y) : std::string("?")) + " fell " + f(p2_drop) + " m; gate " +
           (arm.armed ? "armed for player " + std::to_string(arm.seat + 1)
                      : std::string(arm.may ? "open to a named asker only" : "shut"));
}

// The lines the calc thread says about a refused player (pure, fix round 3: one source for the module, its tests and
// the round tool's patterns). Each names this file's own event, so another file's line never matches it: the hearts
// respawn (coop_local_moments.h) says "player 2 is back beside player 1" with nothing after it, the away path
// "comes back beside player 1".
inline std::string Who(int seat) { return "player " + std::to_string(seat + 1); }
inline std::string FellText(int seat) {
    return Who(seat) + " fell out of the world (its own void-out): the game's return for the whole game was refused; " +
           Who(seat) + " hides, then comes back beside player 1";
}
inline std::string BackText(int seat) { return Who(seat) + " is back beside player 1 after its void-out"; }
inline std::string GaveUpText(int seat, bool stale) {
    return Who(seat) + " was not made again within 10 s of its void-out" +
           std::string(stale ? " (its old Player was never deleted: still where it fell)" : "") +
           " (the Director goes on trying)";
}
inline std::string LetThroughText() {
    return "void-out: the game asked again after the refused player was gone: it was player 1's own, let through "
           "(the gate stays shut 10 s)";
}

// ---- The probe's log (calc thread, pure) ---------------------------------------------------------------------------
// The rounds judge some cells by what the log does NOT say ("never refused for player 2"), so the log must be complete
// or say that it is not. Review round 2: the 100-line cap ran out silently; if the game asks again every frame after
// a refusal, three episodes could use it up, and the cells after them passed on no evidence (the same kind of bug as
// B086's black stills). So every way a line can go missing leaves a line of its own:
// - a repeat (the same event, taken or not, verdict, seat and asker as one of the last kRecent lines, in the same
//   refusal episode or within kRepeatMs of it) is counted, not said. "line N repeated K times" is said once it stops
//   (no repeat for kRepeatMs and its episode over), when it must make room, or when the split ends. The link words are
//   NOT part of a repeat's match: the game builds a new request for each ask and its two link members are string
//   objects (docs/dungeon.md), so some words may be new heap addresses every time, and a match on them would fold
//   nothing in a retry storm. The repeats whose words differ from the said line are counted apart, and the last such
//   words are said with the count, so no word is lost (fix round 2);
// - a lane that reaches its cap says so once ("... lines said, later ones are not logged");
// - requests the ring had no room for are counted and said ("... were lost"), at most once in kLostEveryMs;
// - OnText is said once when the split first comes on, so its absence shows the probe was off;
// - every numbered line is closed by exactly one later line, when it can take no more repeats (its place is freed):
//   its count, or CloseText ("line N closed: no repeats") when it had none (fix round 3, re-review round 2 should-fix
//   1). Before, a line with no repeats was dropped from its place without a word, so a round could not tell whether a
//   line said before a cell might still fold the cell's requests into itself (its count then said after the cell).
//   The close line holds no event, verdict or asker text, so no cell's pattern ever matches it.
inline constexpr int kKeyLines = 100;     // void-out kinds, refusals, let-throughs
inline constexpr int kWatchLines = 60;    // the other send-back events
inline constexpr int kOtherLines = 300;   // every other event (not folded, never judged by its absence)
inline constexpr int kLoadLines = 200;    // "a scene load began"
inline constexpr std::int64_t kRepeatMs = 2000;
inline constexpr std::int64_t kLostEveryMs = 2000;
inline constexpr std::size_t kRecent = 4;

// Two requests that make the same line (the heights, the time and the link words are not part of it: the words are
// counted apart, see above).
inline bool SameLine(const Seen& a, const Seen& b) {
    return std::strcmp(a.name, b.name) == 0 && a.taken == b.taken && a.verdict == b.verdict && a.seat == b.seat &&
           a.asker == b.asker;
}
inline std::string CapText(int cap, const char* what) {
    return "void-out probe: " + std::to_string(cap) + " " + what + " lines said, later ones are not logged";
}
// A numbered line that had no repeats, when its place is freed: later requests make a new line (fix round 3).
inline std::string CloseText(int id) {
    return "void-out probe: line " + std::to_string(id) + " closed: no repeats (a later request makes a new line)";
}
// Said once when the split first comes on with the probe on: the caps, and what the gate can do in this launch.
inline std::string OnText(const Switches& sw, bool moments) {
    const char* gate = !sw.on ? "off (LICHII_COOP_LOCAL_P2_VOIDOUT=0): the game's own void-out for everyone"
                       : !moments ? "cannot refuse (LICHII_COOP_LOCAL_MOMENTS=0: player 1's life is not read)"
                       : sw.heights ? "on (a request that names an extra player, or a clear fall of hers by the heights)"
                                    : "on for a request that names an extra player only "
                                      "(LICHII_COOP_LOCAL_P2_VOIDOUT_HEIGHTS=0: no heights fallback)";
    return "void-out probe: on (while split: void-out requests, refusals and let-throughs " + std::to_string(kKeyLines) +
           " lines at most, repeats counted; send-back events " + std::to_string(kWatchLines) + "; scene loads " +
           std::to_string(kLoadLines) + "; other events " + std::to_string(kOtherLines) + "); the gate: " + gate;
}

class ProbeLog {
public:
    struct Out {
        bool say = false;                  // say the request's own line (SeenText + its number), between the two below
        int id = 0;                        // its number, for "line N repeated" (0: a lane that is not folded)
        std::vector<std::string> before;   // the repeat count of a line that made room
        std::vector<std::string> after;    // the lane's cap line (once, with its last line)
    };
    // One request popped from the gate.
    Out Add(const Seen& s) {
        Out o;
        const Lane lane = LaneOf(s);
        if (lane != Lane::other) {
            for (Recent& r : recent_) {
                if (!r.used || !SameLine(r.line, s)) continue;
                const bool same_episode = s.episode != 0 && s.episode == r.line.episode;
                if (!same_episode && s.at_ms - r.last_ms > kRepeatMs) continue;
                r.count++;
                if (s.links != r.line.links) r.other_links++, r.last_links = s.links;
                r.last_ms = std::max(r.last_ms, s.at_ms);
                r.line.episode = s.episode;   // (the episode it repeats in now: alive while that one is open)
                folded_++;
                return o;
            }
        }
        int& said = said_[static_cast<std::size_t>(lane)];
        const int cap = lane == Lane::key ? kKeyLines : lane == Lane::watch ? kWatchLines : kOtherLines;
        if (said >= cap) return o;   // (cut: the lane's cap line was said with its last line)
        said++;
        o.say = true;
        if (said == cap)
            o.after.push_back(CapText(cap, lane == Lane::key ? "void-out" : lane == Lane::watch ? "send-back event"
                                                                                                : "other event"));
        if (lane == Lane::other) return o;
        o.id = ++ids_;
        Recent* slot = nullptr;
        for (Recent& r : recent_)
            if (!r.used) {
                slot = &r;
                break;
            }
        if (slot == nullptr) {   // (no room: the one quiet the longest goes, its count, or its close, said first)
            slot = &recent_[0];
            for (Recent& r : recent_)
                if (r.last_ms < slot->last_ms) slot = &r;
            o.before.push_back(slot->count > 0 ? RepeatText(*slot, s.at_ms) : CloseText(slot->id));
        }
        *slot = Recent{true, s, o.id, 0, s.at_ms, s.at_ms, 0, {}};
        return o;
    }
    // A scene load's first frame: whether its line is said, and the cap line with the last one.
    Out Load() {
        Out o;
        if (loads_ >= kLoadLines) return o;
        loads_++;
        o.say = true;
        if (loads_ == kLoadLines) o.after.push_back(CapText(kLoadLines, "scene-load"));
        return o;
    }
    // Each frame. open_episode: the gate's open episode (0: none). lost: Gate::TakeKeyLost. all: the split is off or
    // the step idles, so every count is said now. The lines to say.
    std::vector<std::string> Step(std::int64_t now_ms, std::uint32_t open_episode, std::uint32_t lost, bool all) {
        std::vector<std::string> lines;
        for (Recent& r : recent_) {
            if (!r.used) continue;
            const bool open = r.line.episode != 0 && r.line.episode == open_episode;
            if (!all && (open || now_ms - r.last_ms <= kRepeatMs)) continue;
            lines.push_back(r.count > 0 ? RepeatText(r, now_ms) : CloseText(r.id));   // (closed by one line either way)
            r = Recent{};
        }
        lost_ += lost;
        if (lost_ > 0 && (all || !lost_said_ || now_ms - lost_said_ms_ >= kLostEveryMs)) {
            lines.push_back("void-out probe: " + std::to_string(lost_) + " void-out or send-back request" +
                            (lost_ == 1 ? " was" : "s were") +
                            " lost (the probe's ring was full): the log is not complete here");
            lost_ = 0, lost_said_ = true, lost_said_ms_ = now_ms;
        }
        return lines;
    }
    // Something waits to be said by Step.
    bool Pending() const {
        if (lost_ > 0) return true;
        for (const Recent& r : recent_)
            if (r.used) return true;
        return false;
    }
    int Said(Lane lane) const { return said_[static_cast<std::size_t>(lane)]; }
    int Loads() const { return loads_; }
    std::uint64_t Folded() const { return folded_; }

private:
    struct Recent {
        bool used = false;
        Seen line;
        int id = 0;
        std::uint64_t count = 0;        // repeats counted since the line was said
        std::int64_t first_ms = 0;
        std::int64_t last_ms = 0;       // the last one, said or counted
        std::uint64_t other_links = 0;  // of the repeats: how many had other link words than the said line
        Links last_links{};             // the last of those
    };
    static std::string RepeatText(const Recent& r, std::int64_t now_ms) {
        std::string t = "void-out probe: line " + std::to_string(r.id) + " repeated " + std::to_string(r.count) +
                        (r.count == 1 ? " time" : " times") + ", the last " +
                        std::to_string(std::max<std::int64_t>(0, now_ms - r.last_ms)) + " ms ago, over " +
                        std::to_string(std::max<std::int64_t>(0, r.last_ms - r.first_ms)) +
                        " ms (counted, not logged one by one): " + EventText(r.line) + ": " + VerdictText(r.line) +
                        "; " + AskerText(r.line);
        if (r.other_links > 0) {
            t += "; " + std::to_string(r.other_links) + " of them with other link words, the last [link";
            for (const std::uint64_t w : r.last_links) {
                char b[24];
                std::snprintf(b, sizeof b, " %llx", static_cast<unsigned long long>(w));
                t += b;
            }
            t += "]";
        }
        return t;
    }
    std::array<Recent, kRecent> recent_{};
    std::array<int, 3> said_{};
    int loads_ = 0;
    int ids_ = 0;
    std::uint64_t folded_ = 0;
    std::uint32_t lost_ = 0;
    bool lost_said_ = false;
    std::int64_t lost_said_ms_ = 0;
};

}  // namespace CoopLocalVoidOut
