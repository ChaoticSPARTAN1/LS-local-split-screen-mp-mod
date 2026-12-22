// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op (B109): player 2 out of hearts never brings up the game's own Game Over. She gets her own respawn (made
// again beside player 1 with her hearts, as a fairy would give them back) and player 1 plays on.
//
// The bug (RC2.1, round rc2.1r1c 23:46, log line 60686): her own-hearts respawn (coop_local_moments.h Respawn) went
// down on the guard's held hit (her life 1 quarter), and in that same step dropped the Life step's guard (Out::guard 0)
// while her Player was still in the world: the Director deletes it only a second or more later. A second hit in that
// window was the game's own: her life went to 0 (log "player 2's Link 0/12"), her Player played 'Dead' and the game's
// death asked for its Game Over event, which takes the whole game (one game, both halves). Her other run-out of hearts
// in that round (line 76051) took no second hit before the delete and came back as it should.
//
// The fix: the Keeper (calc thread, after each extra player's Respawn step) keeps the guard on her Player for as long
// as the respawn waits (down, then back until she is live again), so no hit can take her last quarter heart while she
// waits to hide. A life read of 0 while she waits (a hit that never went through the guarded Life step) is lifted back
// to 1 quarter at once ([guess] whether the game's death has already latched by then is not known; the probe decides).
// Probe lines say how she went down, every hit held while she waits, any life change or lift, an event that begins
// while she waits (a Game Over then would not be from her life: the next lead is the event gate, rc2-auto-25), and a
// summary when the wait is over.
//
// Off-switches (read once; unset or anything but "0": on). Only acts where the respawn does: own hearts, the split on
// (two or more views) and an extra player asked for. Single player and the normal co-op launch never reach it.
//   LICHII_COOP_LOCAL_P2_DOWN_GUARD=0   the guard is dropped the frame she goes down (RC2.1)
//   LICHII_COOP_LOCAL_P2_DOWN_LIFT=0    a life read of 0 while she waits is left as it is (RC2.1)
//   LICHII_COOP_LOCAL_P2_DOWN_PROBE=0   no B109 probe lines
//   LICHII_COOP_LOCAL_P2_RESPAWN=0      (coop_local_moments.h) no respawn at all: everything here is off too
// Credit: ChaoticSPARTAN1. Standard C++ only, so the tests build it.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_moments.h"

namespace CoopLocalDownGuard {

struct Switches {
    bool keep = true;    // LICHII_COOP_LOCAL_P2_DOWN_GUARD=0: dropped at down, as RC2.1
    bool lift = true;    // LICHII_COOP_LOCAL_P2_DOWN_LIFT=0: a 0 read while she waits is left
    bool probe = true;   // LICHII_COOP_LOCAL_P2_DOWN_PROBE=0: no probe lines

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        Switches s;
        s.keep = !off("LICHII_COOP_LOCAL_P2_DOWN_GUARD");
        s.lift = !off("LICHII_COOP_LOCAL_P2_DOWN_LIFT");
        s.probe = !off("LICHII_COOP_LOCAL_P2_DOWN_PROBE");
        return s;
    }
};

// One extra player's frame, after its Respawn step.
struct In {
    bool on = false;                                 // the respawn's own In::on (switch, seat wanted, split, own hearts)
    std::uint64_t actor = 0;                         // its Player now (0: none)
    std::optional<CoopLocalMoments::Life> life;      // its life (read this frame)
    bool shared = false;                             // Respawn::Out::shared (player 1's life entry: nothing is ours)
    std::uint64_t guard = 0;                         // Respawn::Out::guard (what the respawn itself guards)
    bool went_down = false;                          // Respawn::Out::down
    bool lethal = false;                             // the guard held a lethal hit since the last frame
    bool waiting = false;                            // the respawn's phase after its step is down or back
    bool event = false;                              // an event plays (the game's event flag)
    bool p1_alive = false;                           // player 1's life read and above 0
    double now_s = 0.0;
};
struct Out {
    std::uint64_t guard = 0;                 // the component for the Life step to guard (0: none)
    std::optional<std::int32_t> lift;        // write this life now (its life read 0 while it waits)
    std::vector<std::string> notes;          // probe lines (said only with the probe on)
};

inline constexpr int kEpisodeLines = 12;   // repeating lines (hits, life changes, lifts) said per wait at most
inline constexpr int kAllLines = 300;      // every line, over the whole run

class Keeper {
public:
    Out Step(const Switches& sw, const In& in, const std::string& who) {
        Out o;
        o.guard = in.guard;
        if (!in.on) {
            if (waiting_) End(o, in, who, "the respawn is off now (the split ended or the seat left)");
            waiting_ = false, event_ = in.event;
            return o;
        }
        const bool mine = in.actor != 0 && in.life.has_value() && !in.shared;
        const bool wait_now = in.went_down || in.waiting;
        const std::int32_t life = mine ? in.life->life : -1;
        if (in.went_down) {
            if (waiting_) End(o, in, who, "down again");
            waiting_ = true, since_ = in.now_s, held_ = 0, lifted_ = 0, episode_lines_ = 0;
            actor_ = in.actor, lowest_ = last_life_ = life;
            std::string l = who + " went down (B109 probe): ";
            if (in.lethal)
                l += "the guard held a lethal hit, life " + Num(life) + " of " + (mine ? Num(in.life->most) : "?") + " quarters";
            else
                l += "life read " + Num(life) + " (no held hit: not through the guarded Life step)";
            l += std::string(", player 1 ") + (in.p1_alive ? "alive" : "down or not read") + "; her guard is " +
                 (sw.keep ? "kept while she waits to hide (LICHII_COOP_LOCAL_P2_DOWN_GUARD=0: dropped as RC2.1)"
                          : "dropped (LICHII_COOP_LOCAL_P2_DOWN_GUARD=0, as RC2.1)");
            Note(o, l);
        } else if (waiting_ && wait_now && in.lethal) {
            held_++;
            Repeat(o, who + " was hit again while she waits to hide: " +
                          (sw.keep ? "held, her last quarter heart kept (B109)" : "NOT held, the guard is off"));
        }
        if ((wait_now || waiting_) && mine && sw.keep) o.guard = in.life->component;   // (also her arrive frame)
        if (wait_now && mine) {
            if (in.actor != actor_) {   // (made again: a new Player, its own life)
                actor_ = in.actor, last_life_ = life;
            } else if (life != last_life_ && waiting_ && !in.went_down) {
                Repeat(o, who + "'s life " + Num(last_life_) + " -> " + Num(life) + " quarters while she waits to hide");
                last_life_ = life;
            }
            if (lowest_ < 0 || (life >= 0 && life < lowest_)) lowest_ = life;
            if (life <= 0) {
                if (sw.lift) o.lift = std::min<std::int32_t>(1, in.life->most), lifted_++, last_life_ = *o.lift;
                Repeat(o, who + "'s life read 0 while she waits to hide (not through the guard): " +
                              (sw.lift ? "lifted to 1 quarter (LICHII_COOP_LOCAL_P2_DOWN_LIFT=0: left at 0)"
                                       : "left at 0 (the lift is off): the game's own death may follow"));
            }
        }
        if (waiting_ && wait_now && in.event && !event_)
            Note(o, "an event began while " + who + " waits to hide (B109 probe): her life " + Num(life) + ", player 1 " +
                        (in.p1_alive ? "alive" : "down or not read") +
                        ": if the game's Game Over follows now, it is not from her life (next lead: the event gate)");
        event_ = in.event;
        if (waiting_ && !wait_now) End(o, in, who, "she is back");
        return o;
    }
    bool Waiting() const { return waiting_; }
    int Held() const { return held_; }
    int Lifted() const { return lifted_; }

private:
    static std::string Num(std::int32_t v) { return v < 0 ? std::string("?") : std::to_string(v); }
    void Note(Out& o, const std::string& l) {
        if (all_lines_ < kAllLines) all_lines_++, o.notes.push_back(l);
    }
    void Repeat(Out& o, const std::string& l) {
        if (episode_lines_ < kEpisodeLines) episode_lines_++, Note(o, l);
    }
    void End(Out& o, const In& in, const std::string& who, const char* why) {
        char t[32];
        std::snprintf(t, sizeof t, "%.1f", std::max(0.0, in.now_s - since_));
        Note(o, who + "'s wait to hide is over (" + why + ", B109 probe): " + t + " s, " + std::to_string(held_) +
                    " hits held, lowest life " + Num(lowest_) + " quarters, " + std::to_string(lifted_) + " lifts");
        waiting_ = false;
    }

    bool waiting_ = false;
    bool event_ = false;
    double since_ = 0.0;
    int held_ = 0, lifted_ = 0, episode_lines_ = 0, all_lines_ = 0;
    std::uint64_t actor_ = 0;
    std::int32_t lowest_ = -1, last_life_ = -1;
};

}  // namespace CoopLocalDownGuard
