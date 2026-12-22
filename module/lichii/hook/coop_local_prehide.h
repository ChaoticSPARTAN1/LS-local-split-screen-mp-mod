// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: an extra player's own Link is kept out of sight until that player can be seen as who they play
// (rc2-auto-14, ledger B075). Credit: ChaoticSPARTAN1.
//
// What was seen (Coop-v3/rounds/sak13 warp-kid-join.mp4, saa6 warp-adult-join-b1/b2.png, sak14 warp-market-join.mp4):
// a second Link stands beside player 1 in BOTH halves for 1 to 4 s after player 2 joins, then vanishes, the arrival
// effect plays and Saria appears. Why: the split is entered as soon as player 2's own Player is made, but
//   - player 2 is still choosing their character then (the selector's card is up for 3 to 4 s, their Link reads the
//     idle controller and stands still), and
//   - once they chose Saria her puppet is still being made (0.1 to 0.7 s, more in a heavy place),
// while coop_local_saria.cpp hides that Player only once her puppet is live. The same gap opens, for a few frames each
// time, when her Player is made again while her puppet lives on: after every cutscene (coop_local_away.h deletes the
// Player and makes it again) and in a new scene. The new Player is present before her target names it (the target
// comes from the present thread), and coop_local_saria.cpp hides only a Player its target names. Log proof (saa6
// last-run-log.txt): "P17 Player_Adult spawned", then, lines later, "local Saria: player 2's Link ... hidden (...,
// mask 0x0)": mask 0 says the Link was drawable until then. And when her puppet is made again (another outfit).
//
// The fix: while an extra player's Player is present and
//   - picking: that seat has the selector open and has not chosen in this run, or
//   - making:  that seat plays Saria and coop_local_saria.cpp does not hide this very Player this frame (her puppet
//              is not live, or her target does not name this Player yet),
// the Player's model and its worn pieces carry co-op's own hide reason (coop_local_saria.h hide::kOurs, the bit the
// Saria seats use: never one of the game's). When her puppet is live the hide is coop_local_saria.cpp's, as before
// (handed over: nothing is written). When the player chose Link, the Link is drawn. When her puppet is not made
// within max_ms of stepped frames, the Link is drawn as before this file (no pack, a failed create) and stays drawn
// until she was live once.
//
// Off unless local split has an extra player. Switches (all read once):
//   LICHII_COOP_LOCAL_P2_PREHIDE=0         off: as before this file (no read, no write, no line).
//   LICHII_COOP_LOCAL_P2_PREHIDE_PICK=0    not while they choose (their Link stands there, as before).
//   LICHII_COOP_LOCAL_P2_PREHIDE_MAKE=0    not while her puppet is made.
//   LICHII_COOP_LOCAL_P2_PREHIDE_MAX_MS=n  the longest wait for her puppet (default 8000; 250 to 60000).
//   LICHII_COOP_LOCAL_P2_PREHIDE_LOG=0     no "prehide:" lines.
//   LICHII_COOP_LOCAL_P2_SARIA_SHOW_LINK=1 (coop_local_saria.h) also keeps this off: the Link is wanted on screen.
//
// The pure part is here (tests/lichii/local_prehide_test.cpp); the game side is coop_local_prehide_game.h.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string_view>

namespace CoopLocalPrehide {

// --- Switches -----------------------------------------------------------------------------------------------------

struct Switches {
    static constexpr std::uint64_t kMaxMsDefault = 8000, kMaxMsLow = 250, kMaxMsHigh = 60000;
    bool on = true;                          // LICHII_COOP_LOCAL_P2_PREHIDE
    bool pick = true;                        // LICHII_COOP_LOCAL_P2_PREHIDE_PICK
    bool make = true;                        // LICHII_COOP_LOCAL_P2_PREHIDE_MAKE
    std::uint64_t max_ms = kMaxMsDefault;    // LICHII_COOP_LOCAL_P2_PREHIDE_MAX_MS
    bool log = true;                         // LICHII_COOP_LOCAL_P2_PREHIDE_LOG

    // From the variables' values (null: unset).
    static Switches From(const char* on, const char* pick, const char* make, const char* max_ms, const char* log) {
        const auto off = [](const char* v) {
            const std::string_view s = v ? std::string_view(v) : std::string_view();
            return s == "0" || s == "off";
        };
        Switches s;
        s.on = !off(on);
        s.pick = !off(pick);
        s.make = !off(make);
        s.log = !off(log);
        if (max_ms != nullptr && *max_ms != 0) {
            char* end = nullptr;
            const unsigned long long n = std::strtoull(max_ms, &end, 10);
            if (end != nullptr && *end == 0 && *max_ms >= '0' && *max_ms <= '9')
                s.max_ms = std::clamp<std::uint64_t>(n, kMaxMsLow, kMaxMsHigh);
        }
        return s;
    }
    static Switches FromEnv() {
        return From(std::getenv("LICHII_COOP_LOCAL_P2_PREHIDE"), std::getenv("LICHII_COOP_LOCAL_P2_PREHIDE_PICK"),
                    std::getenv("LICHII_COOP_LOCAL_P2_PREHIDE_MAKE"), std::getenv("LICHII_COOP_LOCAL_P2_PREHIDE_MAX_MS"),
                    std::getenv("LICHII_COOP_LOCAL_P2_PREHIDE_LOG"));
    }
};
// The process's switches (read once).
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// --- One seat -----------------------------------------------------------------------------------------------------

// Why a seat's Link is kept out of sight this frame.
enum class Why : std::uint8_t { none, picking, making };
// What the game side writes this frame.
enum class Act : std::uint8_t {
    none,
    hide,        // our reason on its model and its worn pieces (each frame while it lasts: pieces come and go)
    show,        // our reason off: the Link is drawn (they play Link, or her puppet was given up on)
    hand_over,   // her puppet is live for this Player: the hide is coop_local_saria.cpp's from now on, nothing written
};

// One extra player's seat this calc frame.
struct Facts {
    std::uint64_t actor = 0;   // its Player while present (0: none, being made, deleted)
    bool picking = false;      // the selector is open for this seat (CoopCharacter::Picking)
    bool chosen = false;       // it has chosen in this run (CoopCharacter::Of has a value)
    bool saria = false;        // it plays Saria (CoopLocalSaria::PlaysSaria)
    bool covered = false;      // her puppet is live for this very Player: coop_local_saria.cpp hides it this frame
    bool show_link = false;    // LICHII_COOP_LOCAL_P2_SARIA_SHOW_LINK=1
};

struct Step {
    Why why = Why::none;
    Act act = Act::none;
    bool began = false;          // the first frame this Player is hidden by us (a line)
    bool changed = false;        // still hidden, for another reason now (picking, then making)
    bool gave_up = false;        // her puppet was not made in time: this frame's act is show
    std::uint64_t held_ms = 0;   // on show and hand_over: how long it was out of sight
};

class Seat {
public:
    // A frame that comes later than this after the one before (a load, a pause, a hitch) counts as this much of the
    // wait for her puppet: only frames the game stepped use it up.
    static constexpr std::uint64_t kFrameMostMs = 100;

    Step Frame(const Switches& sw, const Facts& f, std::uint64_t now_ms) {
        Step out;
        const bool covered = f.saria && f.covered;
        if (covered || !f.saria) gave_up_ = false;   // (she was live, or the seat is Link's: the next wait is a whole one)
        Why want = Why::none;
        if (sw.on && f.actor != 0 && !f.show_link && !covered) {
            if (sw.pick && f.picking && !f.chosen) want = Why::picking;
            else if (sw.make && f.saria && !gave_up_) want = Why::making;
        }
        if (want == Why::making) {
            if (!waiting_ || wait_actor_ != f.actor) {
                waiting_ = true;
                wait_actor_ = f.actor;
                waited_ms_ = 0;
            } else {
                waited_ms_ += std::min<std::uint64_t>(now_ms >= last_ms_ ? now_ms - last_ms_ : 0, kFrameMostMs);
            }
            if (waited_ms_ > sw.max_ms) {
                gave_up_ = true;
                out.gave_up = true;
                want = Why::none;
                waiting_ = false;
            }
        } else {
            waiting_ = false;
        }
        last_ms_ = now_ms;
        if (want != Why::none) {
            out.act = Act::hide;
            out.began = hidden_ != f.actor;   // (another Player than before: the one before went with its model)
            out.changed = !out.began && why_ != want;
            if (out.began) since_ms_ = now_ms;
            hidden_ = f.actor;
            why_ = want;
        } else if (hidden_ != 0) {
            // Only a Player still present is written; one the game deleted went with its model.
            if (hidden_ == f.actor) {
                out.act = covered ? Act::hand_over : Act::show;
                out.held_ms = now_ms >= since_ms_ ? now_ms - since_ms_ : 0;
            }
            hidden_ = 0;
            why_ = Why::none;
        }
        out.why = want;
        return out;
    }
    // The Player hidden by us now (0: none), and why.
    std::uint64_t Hidden() const { return hidden_; }
    Why Reason() const { return why_; }

private:
    std::uint64_t hidden_ = 0;
    Why why_ = Why::none;
    std::uint64_t since_ms_ = 0;
    bool waiting_ = false;          // the wait for her puppet runs
    std::uint64_t wait_actor_ = 0;
    std::uint64_t waited_ms_ = 0;
    std::uint64_t last_ms_ = 0;
    bool gave_up_ = false;
};

constexpr std::string_view Text(Why why) {
    return why == Why::picking ? "their character is still being chosen"
           : why == Why::making ? "her Saria is being made"
                                : "nothing";
}

}  // namespace CoopLocalPrehide
