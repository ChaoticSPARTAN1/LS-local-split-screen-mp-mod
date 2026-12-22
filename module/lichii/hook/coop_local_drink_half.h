// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: a player's bottle drink is played in THEIR half, and the views stay split (ledger bug B098).
// Credit: ChaoticSPARTAN1.
//
// What went wrong (round rc2.1r1b step 24 "item BottleB P2 (kid)", stills kid-it-BottleB-1-out-b.png / .p2.png; the
// same in rc2.1r1c for adult): player 2's ZR (a red potion in her item slot) made HER own Player drink, but for the
// whole drink (~3 s) the picture was ONE view, player 1's camera, and her drink was never seen. The log, in order:
//   prompt: player 2's item press: ...                      (her ZR)
//   views: whole: a cutscene or a talk                      (CoopLocalMoments Why::event)
//   views: plan 6: whole by alt (a whole-picture moment: a cutscene or a talk)
//   attach: ... anim 'Wait' / hand trace ... anim 'WeaponEquipOn'   (her bottle comes out, the event already up)
//   pickups: player 2's Link plays DemoDrinkBottle (a bottle) (then DemoDrinkBottle-Ed)
//   views: split                                            (the event flag fell with the drink's end)
// Cause (code + that log): the game raises its ONE event flag ([[main+0x4e94840]+104], read in coop_local_game.cpp
// StepAway into cutscene_) for a bottle drink, whichever Player drinks. CoopLocalMoments makes every event a
// whole-picture moment (Why::event), and the whole picture is player 1's camera. Nothing looked at WHO drinks.
// The event rises before her command is the drink: in both rounds her Player was still in 'Wait', then
// 'WeaponEquipOn' (the bottle out, ~10 frames), then 'DemoDrinkBottle'. So the first frames need a short wait.
//
// What this file does, only while local co-op is split with an extra player in play:
//   LICHII_COOP_LOCAL_DRINK_HALF=0       off: every event whole, as in RC2.1.
//   (default on) The event of a drink is not a whole-picture moment: the views stay split, each half keeps its own
//                camera, and the drinker's half shows the drink. A drink is a Player playing a command that starts with
//                one of the drink commands (default "DemoDrinkBottle", which also covers "DemoDrinkBottle-Ed"; both seen
//                in rc2.1r1b/c), or "DemoOutBottle" (a fairy let out, a bug or fish poured out, blue fire:
//                DemoOutBottle, DemoOutBottleFairy, DemoOutBottleBlueFire, DemoOutBottleBigPoe are names in this
//                project's dumps of the game's Player AS file [inference: not seen in a run yet]). Kept split:
//                - at once, when a seat's Player already plays a drink command as the event begins or later;
//                - for up to WAIT frames from the event's first frame, when a seat's item button (ZR) rose within
//                  PRESS frames before it (the seat that pressed last). A drink follows: kept on. Its Link plays
//                  another event's command first (a "Demo..." or "Ocarina..." command that is not a drink, e.g. a
//                  spell or the Ocarina): whole at once. Nothing in WAIT frames: whole, as before, WAIT frames late.
//                - for up to AFTER frames after the drink command ended while the event flag is still up.
//                Anything else (a talk, a chest, a song, a cutscene) stays whole as before. A menu still wins (moments).
//                While a drink keeps the split, the event does not hide an extra player (CoopLocalAway's "cutscene"),
//                so player 1's drink does not take her out of her half.
//   LICHII_COOP_LOCAL_DRINK_HALF_P1=0    player 1's own drink stays whole as before (only extra players' drinks split).
//   LICHII_COOP_LOCAL_DRINK_HALF_WAIT=<0..120>  frames (30) held split at the event's start for a pressed drink.
//   LICHII_COOP_LOCAL_DRINK_HALF_PRESS=<0..60>  frames (12) before the event a ZR press still claims it.
//   LICHII_COOP_LOCAL_DRINK_HALF_AFTER=<0..60>  frames (15) kept after the drink while the event ends.
//   LICHII_COOP_LOCAL_DRINK_HALF_CMDS=a,b       the drink command prefixes (default DemoDrinkBottle,DemoOutBottle,EvtBeansPlant;
//                =DemoDrinkBottle keeps only the drink seen in a run). A catch (DemoGetBottleContent, its "You got"
//                box) and DemoInsertBottle are NOT in it: their events stay whole. The probe below names every other
//                bottle command seen during an event, and this switch adds one with no new build. (DemoOutBottleBigPoe
//                is given in a talk: that event began with A, no ZR, so it stays whole anyway.)
//   LICHII_COOP_LOCAL_DRINK_HALF_PROBE=0  no probe lines (on by default: read-only, a few lines a drink).
//
// [guess] The game keeps player 1's Link and the world running during another Player's drink (the event flag alone
// does not stop them). The probe decides it: each kept drink ends with "drink half: ... player 1 moved X m ..." and
// the drinker's own distance, from the positions the calc thread passes in.
// [guess] The game's own camera stays player 1's follow camera during her drink (the rc2.1r1b whole still shows the
// normal camera behind Link, no close-up). Her half has her own camera (coop_local_cam2), not the game's.
//
// Where it acts: coop_local_game.cpp StepAway steps the Keeper right after it reads the game's event flag; while it
// keeps, cutscene_ is false for the rest of the frame (so the moments, rc2-auto-9's Ocarina keeper, rc2r1-textbox's
// text-box keeper and its pad, the routes and the quick swap all see no event), and no extra player is hidden for it.
// The moments' Starter still gets the game's own flag, so an event that turns out not to be a drink keeps its starter.
// Threads: the calc thread only (StepAway, with the commands the hook frame read the frame before,
// coop_local_drink_half_game.h). Standard C++ only, so the tests build it (tests/lichii/local_drink_half_test.cpp).
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace CoopLocalDrinkHalf {

inline constexpr int kSeats = 4;                          // player 1 and up to three extra players
inline constexpr std::uint64_t kZR = 1ull << 9;           // the game's item button (coop_local_quickswap.h kItemButton)
inline constexpr std::size_t kMostCommandText = 48;
inline constexpr std::size_t kMostProbeNames = 16;

struct Switches {
    bool on = true;
    bool p1 = true;
    bool probe = true;
    int wait = 30;
    int press = 12;
    int after = 15;
    // Magic Bean planting is another local RT action. The full-screen camera
    // stays with Link even when Saria is planting somewhere else.
    std::vector<std::string> commands{"DemoDrinkBottle", "DemoOutBottle", "EvtBeansPlant"};

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        Switches s;
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        const auto num = [&](const char* n, int def, int lo, int hi) {
            const char* v = get(n);
            if (v == nullptr || *v == '\0') return def;
            char* end = nullptr;
            const long x = std::strtol(v, &end, 10);
            return end != v && *end == '\0' && x >= lo && x <= hi ? static_cast<int>(x) : def;
        };
        s.on = !off("LICHII_COOP_LOCAL_DRINK_HALF");
        s.p1 = !off("LICHII_COOP_LOCAL_DRINK_HALF_P1");
        s.probe = !off("LICHII_COOP_LOCAL_DRINK_HALF_PROBE");
        s.wait = num("LICHII_COOP_LOCAL_DRINK_HALF_WAIT", 30, 0, 120);
        s.press = num("LICHII_COOP_LOCAL_DRINK_HALF_PRESS", 12, 0, 60);
        s.after = num("LICHII_COOP_LOCAL_DRINK_HALF_AFTER", 15, 0, 60);
        if (const char* v = get("LICHII_COOP_LOCAL_DRINK_HALF_CMDS"); v != nullptr && *v != '\0') {
            std::vector<std::string> list;
            std::string cur;
            for (const char* p = v;; p++) {
                if (*p == ',' || *p == '\0') {
                    while (!cur.empty() && cur.back() == ' ') cur.pop_back();
                    if (!cur.empty() && cur.size() <= 64) list.push_back(cur);
                    cur.clear();
                    if (*p == '\0') break;
                } else if (!(*p == ' ' && cur.empty())) {
                    cur.push_back(*p);
                }
            }
            if (!list.empty()) s.commands = list;
        }
        return s;
    }
};

// A drink command (a prefix of the switch's list).
inline bool Drink(const Switches& sw, std::string_view anim) {
    if (anim.empty()) return false;
    for (const std::string& c : sw.commands)
        if (!c.empty() && anim.rfind(c, 0) == 0) return true;
    return false;
}
// Another event's own command on that Link (not a drink, not the bottle coming out): the event is not a drink.
inline bool OtherEvent(const Switches& sw, std::string_view anim) {
    if (anim.empty() || Drink(sw, anim)) return false;
    return anim.rfind("Demo", 0) == 0 || anim.rfind("Ocarina", 0) == 0 || anim.rfind("Evt", 0) == 0;
}
// A bottle command that is not on the drink list (the probe names it).
inline bool OtherBottle(const Switches& sw, std::string_view anim) {
    return !anim.empty() && !Drink(sw, anim) && anim.find("Bottle") != std::string_view::npos &&
           anim.rfind("Demo", 0) == 0;
}
// A command as a note says it (bounded, printable; "?": not read).
inline std::string CommandText(std::string_view anim) {
    if (anim.empty()) return "?";
    std::string o;
    for (const char c : anim.substr(0, kMostCommandText)) o.push_back(c >= 0x20 && c < 0x7f && c != '\'' ? c : '.');
    if (anim.size() > kMostCommandText) o += "...";
    return o;
}

using Place = std::array<float, 3>;

// What the calc thread knows this frame (seat 0 is player 1, seat k extra player k).
struct In {
    bool split = false;                                  // local co-op with an extra player in play, in a game
    bool event = false;                                  // the game's event flag
    std::array<bool, kSeats> in_play{};                  // the seat's Player is there (seat 0: player 1, in a game)
    std::array<std::uint64_t, kSeats> buttons{};         // the seat's pad word now (seat 0: player 1's)
    std::array<std::string_view, kSeats> anim{};         // the seat's Link's command, the frame before ("": not read)
    std::array<std::optional<Place>, kSeats> place{};    // the seat's Link's place (the probe only)
};

enum class Phase : std::uint8_t { idle, wait, own, after, refused };
inline const char* Text(Phase p) {
    switch (p) {
    case Phase::idle: return "idle";
    case Phase::wait: return "waiting for a drink";
    case Phase::own: return "a drink";
    case Phase::after: return "the drink ended, the event still up";
    case Phase::refused: return "the game's event (whole)";
    }
    return "?";
}

struct Out {
    bool keep = false;   // the event is not a whole-picture moment this frame
    int seat = -1;       // whose drink (keep only; during the wait: the seat that pressed)
    std::vector<std::string> notes;
};

class Keeper {
public:
    explicit Keeper(Switches sw = {}) : sw_(std::move(sw)) {}
    const Switches& Switch() const { return sw_; }

    Out Step(const In& in) {
        Out o;
        frame_++;
        for (int s = 0; s < kSeats; s++) {   // (each allowed seat's item press: the frame it rose)
            const std::size_t i = static_cast<std::size_t>(s);
            const bool now = Allowed(s) && in.in_play[i] && (in.buttons[i] & kZR) != 0;
            if (now && !was_[i]) rise_[i] = frame_;
            if (!in.in_play[i]) rise_[i] = 0;
            was_[i] = now;
        }
        if (!sw_.on || !in.split) {
            if (Keeps()) o.notes.push_back(std::string("drink half: ended (") + (!sw_.on ? "off" : "not split") + ")");
            Reset();
            return Publish(o);
        }
        if (!in.event) {
            if (Keeps()) o.notes.push_back(Over(in, phase_ == Phase::wait ? "the event ended before any drink" : "the event is over"));
            Reset();
            return Publish(o);
        }
        event_frames_++;
        if (sw_.probe) Probe(o, in);
        const int drinker = Drinker(in);
        switch (phase_) {
        case Phase::idle:
            if (drinker >= 0) {
                Enter(o, in, drinker, "seen as the event began");
            } else if (event_frames_ == 1 && sw_.wait > 0) {
                const int claim = Claim();
                if (claim >= 0) {
                    phase_ = Phase::wait, seat_ = claim, left_ = sw_.wait;
                    Begin(in);
                    o.notes.push_back("drink half: an event began " + std::to_string(frame_ - rise_[static_cast<std::size_t>(claim)]) +
                                      " frames after player " + std::to_string(claim + 1) + "'s ZR (" + Commands(in) +
                                      "): kept split up to " + std::to_string(sw_.wait) + " frames for a drink");
                } else {
                    phase_ = Phase::refused;
                }
            } else {
                phase_ = Phase::refused;
            }
            break;
        case Phase::wait:
            if (drinker >= 0) Enter(o, in, drinker, "after its ZR");
            else if (OtherEvent(sw_, in.anim[static_cast<std::size_t>(seat_)])) Refuse(o, in, "another event of that player's");
            else if (--left_ <= 0) Refuse(o, in, "no drink followed the ZR");
            break;
        case Phase::own:
            if (drinker >= 0 && drinker != seat_) Enter(o, in, drinker, "another player's drink");
            else if (drinker < 0) {
                if (sw_.after > 0) {
                    phase_ = Phase::after, left_ = sw_.after;
                    o.notes.push_back("drink half: player " + std::to_string(seat_ + 1) + "'s Link plays '" +
                                      CommandText(in.anim[static_cast<std::size_t>(seat_)]) + "' now: the drink is over, kept split up to " +
                                      std::to_string(sw_.after) + " frames while the event ends");
                } else {
                    Refuse(o, in, "the drink is over, the event goes on");
                }
            }
            break;
        case Phase::after:
            if (drinker >= 0) Enter(o, in, drinker, "a drink again");
            else if (--left_ <= 0) Refuse(o, in, "the event goes on after the drink");
            break;
        case Phase::refused: break;
        }
        return Publish(o);
    }

    bool Keeps() const { return phase_ == Phase::wait || phase_ == Phase::own || phase_ == Phase::after; }
    int Seat() const { return Keeps() ? seat_ : -1; }
    Phase Now() const { return phase_; }

private:
    bool Allowed(int s) const { return s >= 1 || (s == 0 && sw_.p1); }
    int Drinker(const In& in) const {
        // (the seat already kept first, so two drinks at once do not flip between them)
        if (seat_ >= 0 && Allowed(seat_) && in.in_play[static_cast<std::size_t>(seat_)] && Drink(sw_, in.anim[static_cast<std::size_t>(seat_)]))
            return seat_;
        for (int s = 0; s < kSeats; s++)
            if (Allowed(s) && in.in_play[static_cast<std::size_t>(s)] && Drink(sw_, in.anim[static_cast<std::size_t>(s)])) return s;
        return -1;
    }
    // The seat whose ZR rose last within PRESS frames before the event's first frame (-1: none).
    int Claim() const {
        int who = -1;
        std::uint64_t best = 0;
        for (int s = 0; s < kSeats; s++) {
            const std::uint64_t at = rise_[static_cast<std::size_t>(s)];
            if (at != 0 && at + static_cast<std::uint64_t>(sw_.press) >= frame_ && at > best) who = s, best = at;
        }
        return who;
    }
    static std::string Commands(const In& in) {
        std::string o;
        for (int s = 0; s < kSeats; s++) {
            if (!in.in_play[static_cast<std::size_t>(s)]) continue;
            if (!o.empty()) o += ", ";
            o += "P" + std::to_string(s + 1) + " '" + CommandText(in.anim[static_cast<std::size_t>(s)]) + "'";
        }
        return o;
    }
    void Begin(const In& in) {
        began_ = frame_;
        for (int s = 0; s < kSeats; s++) start_[static_cast<std::size_t>(s)] = in.place[static_cast<std::size_t>(s)];
    }
    void Enter(Out& o, const In& in, int seat, const char* how) {
        if (!Keeps()) Begin(in);
        if (!(phase_ == Phase::own && seat == seat_))
            o.notes.push_back("drink half: player " + std::to_string(seat + 1) + "'s drink keeps the views split (" + how +
                              ", their Link plays '" + CommandText(in.anim[static_cast<std::size_t>(seat)]) + "', event frame " +
                              std::to_string(event_frames_) + "): each half keeps its own camera");
        phase_ = Phase::own, seat_ = seat;
    }
    void Refuse(Out& o, const In& in, const char* why) {
        o.notes.push_back(std::string("drink half: whole as before (") + why + "; " + Commands(in) + ", kept " +
                          std::to_string(frame_ - began_) + " frames)");
        phase_ = Phase::refused, seat_ = -1;
    }
    // (the probe: how far each Link went while the drink kept the split; decides the "player 1 keeps playing" guess)
    std::string Over(const In& in, const char* why) const {
        std::string o = "drink half: player " + std::to_string(seat_ + 1) + "'s drink: " + why + ", the views stay split; kept " +
                        std::to_string(frame_ - began_) + " frames";
        for (int s = 0; s < kSeats; s++) {
            const std::size_t i = static_cast<std::size_t>(s);
            if (!in.in_play[i]) continue;
            char b[96];
            if (start_[i] && in.place[i]) {
                const float dx = (*in.place[i])[0] - (*start_[i])[0], dy = (*in.place[i])[1] - (*start_[i])[1],
                            dz = (*in.place[i])[2] - (*start_[i])[2];
                std::snprintf(b, sizeof b, "; player %d moved %.2f m", s + 1, static_cast<double>(std::sqrt(dx * dx + dy * dy + dz * dz)));
            } else {
                std::snprintf(b, sizeof b, "; player %d moved ? m", s + 1);
            }
            o += b;
        }
        return o + " (" + Commands(in) + ")";
    }
    void Probe(Out& o, const In& in) {
        for (int s = 0; s < kSeats; s++) {
            const std::string_view a = in.anim[static_cast<std::size_t>(s)];
            if (!in.in_play[static_cast<std::size_t>(s)] || !OtherBottle(sw_, a)) continue;
            const std::string name = CommandText(a);
            bool said = false;
            for (const std::string& n : probed_) said = said || n == name;
            if (said || probed_.size() >= kMostProbeNames) continue;
            probed_.push_back(name);
            o.notes.push_back("drink half: probe: player " + std::to_string(s + 1) + "'s Link plays '" + name +
                              "' in an event (a bottle command not on the drink list: LICHII_COOP_LOCAL_DRINK_HALF_CMDS adds it)");
        }
    }
    void Reset() { phase_ = Phase::idle, seat_ = -1, left_ = 0, event_frames_ = 0; }
    Out& Publish(Out& o) {
        o.keep = Keeps();
        o.seat = Seat();
        return o;
    }

    Switches sw_;
    Phase phase_ = Phase::idle;
    int seat_ = -1;
    int left_ = 0;
    std::uint64_t frame_ = 0;
    std::uint64_t began_ = 0;
    std::uint32_t event_frames_ = 0;
    std::array<bool, kSeats> was_{};
    std::array<std::uint64_t, kSeats> rise_{};
    std::array<std::optional<Place>, kSeats> start_{};
    std::vector<std::string> probed_;
};

// ---- The process's ---------------------------------------------------------------------------------------------
// The commands each seat's Link plays, as the hook frame read them (coop_local_drink_half_game.h, after the local
// game's frame: the Keeper uses the frame before's). Calc thread only.
struct Commands {
    std::array<std::string, kSeats> anim;
};
inline Commands& TheCommands() {
    static Commands c;
    return c;
}
inline Keeper& The() {
    static Keeper keeper(Switches::FromEnv());
    return keeper;
}

}  // namespace CoopLocalDrinkHalf
