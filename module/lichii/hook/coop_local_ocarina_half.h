// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: an Ocarina that player 2's d-pad opened stays in HER half (ledger bug #9). Credit: ChaoticSPARTAN1.
//
// What went wrong (round saa6, Coop-v3/rounds/saa6/adult-oc-*.png, steps.txt: only pad 2 pressed): for about 12 s the
// whole screen was ONE picture, player 1's camera, Link holding the Ocarina, and the Ocarina's prompt bar ("Check
// songbook / Play a note / Cancel") across the full width. The log, in this order:
//   views: whole: a cutscene or a talk
//   ocarina: player 2's d-pad opened Link's Ocarina: her pad plays it and her B puts it away (player 1's pad waits)
// Two causes, both shown by that log:
//  1. The game starts its free Ocarina play on its FIRST Player (coop_local_ocarina_p2.h) and raises its event flag
//     for it ([[main+0x4e94840]+104], coop_local_game.cpp StepAway). CoopLocalMoments makes EVERY event a
//     whole-picture moment (Why::event), so the split went whole for as long as her Ocarina was up, and the picture
//     left was player 1's camera.
//  2. With the picture whole, the HUD site gives every canvas the game's own full-screen matrix, so the Ocarina's
//     screens were drawn across the whole width.
// The kid case (ChaoticSPARTAN1's "kid P2 ocarina") is another cause: there her d-pad opens nothing at all (coop_local_ocarina_p2.h
// RC2 note); once it opens, this file treats it the same way.
//
// What this file does, only while local co-op is split with an extra player in play, and only for an Ocarina that the
// Ocarina owner rule (coop_local_ocarina_p2.h, mode "own") gives to an extra player:
//   LICHII_COOP_LOCAL_OCARINA_P2_HALF=0   off: every event is whole as in RC2.
//   (default on) K1 the event of HER Ocarina is not a whole-picture moment: the views stay split. Player 1's half
//                keeps player 1's camera, her half her own camera. A song being taught (DemoOcarinaMelodyGet...), a
//                menu (the songbook), a load, anything else stays whole as before.
//                K2 the Ocarina's screens are drawn in HER half: every canvas that is not one of the HUD table's
//                screens (coop_local_hud_anchor.h; those stay player 1's) is fitted to her view, at its bottom (the
//                prompt bar is at the bottom of the game's layout), and the dimming overlay covers her half only.
//                Screens the table names can be added with LICHII_COOP_LOCAL_OCARINA_P2_SCREENS=0x..,0x.. Each screen
//                moved is said once in the log with its vtable ("ocarina half: screen ... drawn in player 2's half"),
//                each one that came on screen with her Ocarina once more ("... came on screen with ..."), and each
//                HUD-table screen that is set up or drawn while her Ocarina keeps the split once too ("ocarina half:
//                HUD screen ... left in player 1's half"), so a round's log names the Ocarina's own screens.
//
// Which command is free play (the names are the game's, from this project's own runs):
//   free play     starts with "Ocarina" (OcarinaReadyStart, Ocarina_Adult_B_lp: names in the game's files), or starts
//                 with "DemoOcarina" and has no "MelodyGet": "DemoOcarina" is what Link plays while the notes are
//                 played freely (seen: the probe of ocarina-b 2026-11-12, run 20261111-204153 "P1 ocarina to the hand
//                 ('DemoOcarina')"; the same rule as coop/host/scene.hpp activity_of and CoopOcarinaSound::Playing).
//   a song taught "DemoOcarinaMelodyGet...": a cutscene, whole as before.
// Link's command is in every note of the Keeper, so a round's log shows which names the game really used.
// [guess] What Link's command is after a song played to its end is not known: while it is still a free-play name the
// views stay split; any other command with the event still up goes whole after the AFTER frames.
// [inference, from the game's layout files] The prompt bar ("Check songbook / Play a note / Cancel") is the Ocarina
// screen's own: layout Ocarina_00 has its own W_Bg_00 (the control guide's backdrop pictures) and Pa_Guide_00..05 with
// the parts PaGuideKeyOcarinaInput_00/01, which no other layout uses. Ocarina_00 is not a HUD-table screen, so K2 moves
// it. Which screen draws the bar has not been seen in a run; if it is the control guide strip after all (CtrlGuide_00,
// 0x84c05318, a HUD-table screen), LICHII_COOP_LOCAL_OCARINA_P2_SCREENS=0x84c05318 moves it with no new build.
//   LICHII_COOP_LOCAL_OCARINA_P2_WAIT=<0..60>  calc frames (8) the split is held at an event's first frame while her
//                d-pad press waits for the Ocarina command (the event flag comes a frame or two before it). No Ocarina
//                in that time: whole, as before (a Navi talk her d-pad opened is whole 8 frames late).
//   LICHII_COOP_LOCAL_OCARINA_P2_AFTER=<0..60> calc frames (15) the split is kept after her Ocarina is put away while
//                the game's event flag is still up (it falls a little after the command). Still up then: whole.
//
// Saria playing it in her half (her Ocarina at her mouth, posed from Link's) is stream rc2-auto-3's patch
// (coop_local_ocarina_p2_show.h, LICHII_COOP_LOCAL_OCARINA_P2_SHOW); this file only keeps her half and puts her prompts
// in it. The two are separate patches and work alone or together.
// Not done here (needs the game's own Ocarina code): her OWN Player playing it. The game still plays it on player 1's
// Link, so player 1's half shows Link with the Ocarina and player 1's pad waits until she puts it away
// (coop_local_ocarina_p2.h). What changes is that neither half is lost and her prompts are in her half.
//
// Where the fit is asked: CoopLocalQuickSwap::Live::FitFor asks FitFirst() before its own rule (the HUD site's fit_of
// calls it for every canvas), so this file adds no line to the HUD site itself. StepGame sets FitFirst() once.
//
// Threads: the calc thread only (coop_local_game.cpp See and the HUD canvases' step). Standard C++ only, so the tests
// build it (tests/lichii/local_ocarina_half_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_hud_anchor.h"
#include "coop_local_input.h"
#include "coop_local_ocarina_p2.h"
#include "coop_local_quickswap.h"
#include "coop_local_split.h"

namespace CoopLocalOcarinaHalf {

inline constexpr int kSeats = CoopLocalInput::kMostExtra + 1;
inline constexpr std::size_t kMostMovedNotes = 32;   // screens said in the log at most (each kind of line)
inline constexpr std::size_t kMostCommandNotes = 8;  // changes of Link's command said per Ocarina
inline constexpr std::size_t kMostCommandText = 64;  // of Link's command in a note
inline constexpr std::uint64_t kWithFrames = 3;      // a screen that came on screen this many frames before the keep began came with it

struct Switches {
    bool on = true;      // K1, K2
    int wait = 8;
    int after = 15;
    std::vector<std::uint64_t> screens;   // HUD-table screens moved too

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
        s.on = !off("LICHII_COOP_LOCAL_OCARINA_P2_HALF");
        s.wait = num("LICHII_COOP_LOCAL_OCARINA_P2_WAIT", 8, 0, 60);
        s.after = num("LICHII_COOP_LOCAL_OCARINA_P2_AFTER", 15, 0, 60);
        if (const char* v = get("LICHII_COOP_LOCAL_OCARINA_P2_SCREENS"); v != nullptr) {
            const char* p = v;
            while (*p != '\0') {
                char* end = nullptr;
                const unsigned long long x = std::strtoull(p, &end, 0);
                if (end == p) break;
                if (x != 0) s.screens.push_back(static_cast<std::uint64_t>(x));
                p = end;
                while (*p == ',' || *p == ' ') p++;
            }
        }
        return s;
    }
};

// A song being taught ("DemoOcarinaMelodyGet..."): a cutscene.
inline bool SongScene(std::string_view anim) { return anim.find("MelodyGet") != std::string_view::npos; }
// The game's free Ocarina play: "DemoOcarina" (what Link plays while the notes are played freely; seen in this
// project's runs), or a command that starts with "Ocarina" (names in the game's files). The same rule as
// coop::host::activity_of (coop/host/scene.hpp) and CoopOcarinaSound::Playing (coop_ocarina_sound.cpp).
inline bool FreePlay(std::string_view anim) {
    if (SongScene(anim)) return false;
    return anim.rfind("Ocarina", 0) == 0 || anim.rfind("DemoOcarina", 0) == 0;
}
// Link's command as a note says it (bounded, printable; "?": not read).
inline std::string CommandText(std::string_view anim) {
    if (anim.empty()) return "?";
    std::string o;
    for (const char c : anim.substr(0, kMostCommandText)) o.push_back(c >= 0x20 && c < 0x7f && c != '\'' ? c : '.');
    if (anim.size() > kMostCommandText) o += "...";
    return o;
}

// What the calc thread knows this frame (before the moments).
struct In {
    bool split = false;                // local co-op wants the views split (two players or more, in a game)
    bool event = false;                // the game's event flag
    bool own_mode = true;              // coop_local_ocarina_p2.h's mode is "own" (close or off: nothing here)
    int owner = -1;                    // coop_local_ocarina_p2.h: the seat whose Ocarina is up (-1: none, or player 1's)
    int pending = -1;                  // its seat whose d-pad press waits for an Ocarina command (-1: none)
    std::string_view p1_anim;          // player 1's Link's command as last read ("": not read)
    std::uint64_t frame = 0;           // the calc frame (the one coop_local_prompts.h counts a screen's run in)
    std::array<bool, CoopLocalInput::kMostExtra> in_play{};   // each extra player's Player is there
    std::array<bool, CoopLocalInput::kMostExtra> dpad{};      // each extra player's d-pad is held now
};

enum class Phase : std::uint8_t { idle, wait, own, after, refused };
inline const char* Text(Phase p) {
    switch (p) {
    case Phase::idle: return "idle";
    case Phase::wait: return "waiting for her Ocarina";
    case Phase::own: return "her Ocarina";
    case Phase::after: return "put away, the event still up";
    case Phase::refused: return "the game's event (whole)";
    }
    return "?";
}

struct Out {
    bool keep = false;                 // the event is not a whole-picture moment this frame
    int seat = -1;                     // whose half the Ocarina's screens go to (keep only)
    std::vector<std::string> notes;
};

class Keeper {
public:
    explicit Keeper(Switches sw = {}) : sw_(std::move(sw)) {}
    const Switches& Switch() const { return sw_; }

    Out Step(const In& in) {
        Out o;
        frame_++;
        game_frame_ = in.frame;
        // (her own fresh d-pad presses: the Ocarina owner rule sees a press only after this step, in the same frame)
        for (int k = 1; k < kSeats; k++) {
            const std::size_t i = static_cast<std::size_t>(k - 1);
            const bool now = in.in_play[i] && in.dpad[i];
            if (now && !dpad_was_[i]) rise_[i] = frame_;
            if (!in.in_play[i]) rise_[i] = 0;
            dpad_was_[i] = now;
        }
        for (const std::string& n : moved_notes_) o.notes.push_back(n);
        moved_notes_.clear();
        const std::string cmd = CommandText(in.p1_anim);
        if (!sw_.on || !in.split || !in.own_mode) {
            if (Keeps()) o.notes.push_back(std::string("ocarina half: ended (") + (!sw_.on ? "off" : !in.split ? "not split" : "the Ocarina rule is not 'own'") + ")");
            phase_ = Phase::idle, seat_ = -1, event_frames_ = 0, free_now_ = false;
            return Publish(o);
        }
        if (!in.event) {
            if (phase_ == Phase::own || phase_ == Phase::after)
                o.notes.push_back("ocarina half: player " + std::to_string(seat_ + 1) + "'s Ocarina is over (Link plays '" + cmd +
                                  "'): the views stay split");
            else if (phase_ == Phase::wait)
                o.notes.push_back("ocarina half: the event ended before any Ocarina of player " + std::to_string(seat_ + 1) +
                                  "'s (Link plays '" + cmd + "'): the views stay split");
            phase_ = Phase::idle, seat_ = -1, event_frames_ = 0, free_now_ = false;
            return Publish(o);
        }
        event_frames_++;
        const bool free = FreePlay(in.p1_anim);
        const bool song = SongScene(in.p1_anim);
        const bool hers = in.owner >= 1 && in.owner < kSeats && free;
        free_now_ = free;
        switch (phase_) {
        case Phase::idle: {
            if (hers) {
                Enter(o, Phase::own, in.owner, cmd);
            } else if (event_frames_ == 1 && sw_.wait > 0 && !song) {
                const int claim = Claim(in);
                if (claim >= 1) {
                    Enter(o, Phase::wait, claim, cmd);
                    left_ = sw_.wait;
                } else {
                    phase_ = Phase::refused;
                }
            } else {
                phase_ = Phase::refused;
            }
            break;
        }
        case Phase::wait:
            if (hers) Enter(o, Phase::own, in.owner, cmd);
            else if (song) Refuse(o, "a song being taught", cmd);
            else if (--left_ <= 0) Refuse(o, "no Ocarina of hers followed her press", cmd);
            break;
        case Phase::own:
            if (song) Refuse(o, "a song being taught", cmd);
            else if (hers && in.owner != seat_) Enter(o, Phase::own, in.owner, cmd);
            else if (!hers) {
                if (sw_.after > 0) {
                    phase_ = Phase::after, left_ = sw_.after;
                    o.notes.push_back("ocarina half: Link plays '" + cmd + "' now: player " + std::to_string(seat_ + 1) +
                                      "'s Ocarina is put away, kept split up to " + std::to_string(sw_.after) +
                                      " frames while the event ends");
                } else {
                    Refuse(o, "put away, the event goes on", cmd);
                }
            } else if (cmd != said_cmd_) {   // (her Ocarina goes on with another free-play command: said, a few times)
                said_cmd_ = cmd;
                if (cmd_notes_ < kMostCommandNotes) {
                    cmd_notes_++;
                    o.notes.push_back("ocarina half: Link plays '" + cmd + "' now (player " + std::to_string(seat_ + 1) +
                                      "'s Ocarina, the views stay split)");
                }
            }
            break;
        case Phase::after:
            if (hers) Enter(o, Phase::own, in.owner, cmd);
            else if (song) Refuse(o, "a song being taught", cmd);
            else if (--left_ <= 0) Refuse(o, "the event goes on after her Ocarina", cmd);
            break;
        case Phase::refused: break;
        }
        return Publish(o);
    }

    bool Keeps() const { return phase_ == Phase::wait || phase_ == Phase::own || phase_ == Phase::after; }
    int Seat() const { return Keeps() ? seat_ : -1; }
    Phase Now() const { return phase_; }
    // The Ocarina's screens go to her half: while it is hers, and in the waiting frames once Link's command is a
    // free-play one (the owner rule says "hers" a frame later). A wait with another command (a talk player 1 began
    // right after her press) moves nothing.
    bool Fits() const { return phase_ == Phase::own || phase_ == Phase::after || (phase_ == Phase::wait && free_now_); }

    // The HUD canvases' step (calc thread): this canvas's fit while her Ocarina keeps the split (none: the caller's own
    // rule). `split_now`: the views are split this frame. `appeared`: the calc frame since which the screen is set up
    // or drawn without a break (coop_local_prompts.h; none: not now, or not known).
    std::optional<CoopLocalSplit::Fit> FitFor(std::uint64_t vtable, const CoopLocalQuickSwap::Views& views, bool split_now,
                                              std::optional<std::uint64_t> appeared = std::nullopt) {
        if (!Fits() || !split_now || seat_ < 1) return std::nullopt;
        const CoopLocalLayout::Rect* view = views.Of(seat_);
        if (view == nullptr || vtable == 0 || CoopLocalSplit::KeepsWhole(vtable)) return std::nullopt;
        const bool with = appeared && *appeared + kWithFrames >= began_;
        const bool listed = std::find(sw_.screens.begin(), sw_.screens.end(), vtable) != sw_.screens.end();
        if (!listed) {
            if (const CoopLocalHudAnchor::Screen* sc = CoopLocalHudAnchor::ScreenOf(vtable)) {   // (player 1's HUD)
                if (appeared) NotedTable(vtable, sc->layout, with, *appeared);
                return std::nullopt;
            }
        }
        Noted(vtable);
        if (with) NotedWith(vtable, *appeared);
        if (vtable == CoopLocalQuickSwap::kOverlayScreen) return CoopLocalSplit::HudFit(*view, views.whole_w, views.whole_h);
        return BottomFit(*view, views.whole_w, views.whole_h);
    }

    // The game's whole 16:9 layout as large as fits in `view`, at the view's bottom (its pieces at the layout's
    // bottom, the Ocarina's prompt bar, land at the bottom of her half, as player 1's own guides do in his).
    static CoopLocalSplit::Fit BottomFit(const CoopLocalLayout::Rect& view, int whole_w, int whole_h) {
        using namespace CoopLocalHudAnchor;
        return FitOf(AnchoredBox(BoxOf(view), static_cast<float>(whole_w), static_cast<float>(whole_h), Anchor{V::Bottom, H::Middle}),
                     whole_w, whole_h);
    }

private:
    int Claim(const In& in) const {
        if (in.pending >= 1 && in.pending < kSeats && in.in_play[static_cast<std::size_t>(in.pending - 1)]) return in.pending;
        int who = -1;
        std::uint64_t best = 0;
        for (int k = 1; k < kSeats; k++) {
            const std::uint64_t at = rise_[static_cast<std::size_t>(k - 1)];
            if (at != 0 && at + static_cast<std::uint64_t>(sw_.wait) >= frame_ && at > best) who = k, best = at;
        }
        return who;
    }
    void Enter(Out& o, Phase p, int seat, const std::string& cmd) {
        const bool said = phase_ == Phase::own && seat == seat_;
        if (!Keeps()) began_ = game_frame_, cmd_notes_ = 0;   // (the keep begins: screens that come up from here are its own)
        if (p == Phase::own && !said) {
            o.notes.push_back("ocarina half: player " + std::to_string(seat + 1) + "'s Ocarina keeps the views split (Link plays '" +
                              cmd + "'); its screens are drawn in her half");
            said_cmd_ = cmd;
        } else if (p == Phase::wait) {
            o.notes.push_back("ocarina half: an event began right after player " + std::to_string(seat + 1) +
                              "'s d-pad press (Link plays '" + cmd + "'): kept split up to " + std::to_string(sw_.wait) +
                              " frames for her Ocarina");
        }
        phase_ = p, seat_ = seat;
    }
    void Refuse(Out& o, const char* why, const std::string& cmd) {
        o.notes.push_back(std::string("ocarina half: whole as before (") + why + ", Link plays '" + cmd + "')");
        phase_ = Phase::refused, seat_ = -1;
    }
    Out& Publish(Out& o) {
        o.keep = Keeps();
        o.seat = Seat();
        return o;
    }
    static bool Add(std::vector<std::uint64_t>& list, std::uint64_t key) {
        if (std::find(list.begin(), list.end(), key) != list.end() || list.size() >= kMostMovedNotes) return false;
        list.push_back(key);
        return true;
    }
    void Noted(std::uint64_t vtable) {
        if (!Add(moved_, vtable)) return;
        char line[160];
        std::snprintf(line, sizeof line, "ocarina half: screen vtable %#llx drawn in player %d's half",
                      static_cast<unsigned long long>(vtable), seat_ + 1);
        moved_notes_.push_back(line);
    }
    // (which of the moved screens are the Ocarina's own: the ones that came on screen with it)
    void NotedWith(std::uint64_t vtable, std::uint64_t appeared) {
        if (!Add(with_, vtable)) return;
        char line[200];
        std::snprintf(line, sizeof line,
                      "ocarina half: screen vtable %#llx came on screen with player %d's Ocarina (frame %llu, hers from %llu)",
                      static_cast<unsigned long long>(vtable), seat_ + 1, static_cast<unsigned long long>(appeared),
                      static_cast<unsigned long long>(began_));
        moved_notes_.push_back(line);
    }
    // (a HUD-table screen set up or drawn while her Ocarina keeps the split: left where it is, and said, once as
    // "came on screen with" and once as "on screen before", so the log shows whether the prompt bar is one of these)
    void NotedTable(std::uint64_t vtable, const char* layout, bool with, std::uint64_t appeared) {
        if (!Add(table_, (vtable << 1) | (with ? 1u : 0u))) return;
        char line[320];
        std::snprintf(line, sizeof line,
                      "ocarina half: HUD screen vtable %#llx (%s) %s player %d's Ocarina (frame %llu, hers from %llu): left in "
                      "player 1's half (LICHII_COOP_LOCAL_OCARINA_P2_SCREENS=%#llx draws it in hers)",
                      static_cast<unsigned long long>(vtable), layout != nullptr ? layout : "?",
                      with ? "came on screen with" : "was on screen before", seat_ + 1,
                      static_cast<unsigned long long>(appeared), static_cast<unsigned long long>(began_),
                      static_cast<unsigned long long>(vtable));
        moved_notes_.push_back(line);
    }

    Switches sw_;
    Phase phase_ = Phase::idle;
    int seat_ = -1;
    int left_ = 0;
    bool free_now_ = false;            // Link's command as last stepped is a free-play one
    std::uint64_t frame_ = 0;          // this Keeper's own steps
    std::uint64_t game_frame_ = 0;     // In::frame as last stepped
    std::uint64_t began_ = 0;          // In::frame when the keep began (wait or own, from idle)
    std::uint32_t event_frames_ = 0;
    std::size_t cmd_notes_ = 0;
    std::string said_cmd_;
    std::array<bool, CoopLocalInput::kMostExtra> dpad_was_{};
    std::array<std::uint64_t, CoopLocalInput::kMostExtra> rise_{};
    std::vector<std::uint64_t> moved_, with_, table_;
    std::vector<std::string> moved_notes_;
};

// ---- The process's (coop_local_game.cpp) ----------------------------------------------------
inline Keeper& The() {
    static Keeper keeper(Switches::FromEnv());
    return keeper;
}

// The calc thread, each frame before the moments: the Ocarina owner rule's facts are filled in from its live state (the
// frame before: it steps after the local game's frame). The first call also sets the HUD canvases' first question
// (CoopLocalQuickSwap::Live::FitFirst), so the HUD site asks this file before its own rules.
inline Out StepGame(In in) {
    if (!CoopLocalQuickSwap::Live::FitFirst())
        CoopLocalQuickSwap::Live::FitFirst() = [](std::uint64_t vtable, const CoopLocalQuickSwap::Views& views, bool split_now,
                                                  std::optional<std::uint64_t> appeared) {
            return The().FitFor(vtable, views, split_now, appeared);
        };
    const CoopLocalOcarinaP2::Live& live = CoopLocalOcarinaP2::The();
    in.own_mode = live.Switch().mode == CoopLocalOcarinaP2::Mode::own;
    in.owner = live.Owner();
    in.pending = live.Pending();
    in.p1_anim = live.P1Anim();
    return The().Step(in);
}

}  // namespace CoopLocalOcarinaHalf
