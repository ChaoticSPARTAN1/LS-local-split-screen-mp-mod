// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: a game text box that an EXTRA player's own action opened (her Farore's Wind: "To warp with Farore's
// Wind, you must place a warp point.") is shown in HER half, and HER pad works it. Credit: ChaoticSPARTAN1.
// Stream rc2r1-textbox (ledger B100; ChaoticSPARTAN1's decision 3: "P2's pad: full control, pause and talk"; decision 1: split for
// all gameplay, full screen only for cutscenes).
//
// What was wrong (RC2.1, rounds rc2.1r1b + rc2.1r1c, kid and adult):
//  1. The game's event flag ([[main+0x4e94840]+104], coop_local_game.cpp StepAway) is on while ANY text box of an event
//     is up. StepMoments hands it to CoopLocalMoments::Watch as `in.event`, and Watch makes the views whole for it
//     (Why::event) on view 0, player 1's camera. Log: "prompt: player 2's item press ..." and at once "views: whole: a
//     cutscene or a talk", "plan 9: whole by alt". The event was hers: CoopLocalMoments::Starter named her (no "player
//     2 hides beside player 1 (a cutscene)" line), so only the picture was wrong.
//  2. The text box reads controller 0, i.e. player 1's Npad word (hos_coop_pad -> Game::MenuMerge). Her pad is merged
//     into it only while a menu canvas is up or the world is frozen with NO event (coop_local_menu_merge.h: "a talk
//     belongs to its talker"), and nothing ever gives a talk to its talker: the pad Router's talk lock
//     (coop_local_pad.h See / TalkOwner) is fed by Deps::moments, which is never assigned, so Moments::talk is always
//     false. Log: no "menus: either player's pad works the menu now" in the whole event; steps.txt: her a/y/x/b presses
//     changed nothing for 26 s, then player 1's B closed it.
//  3. Even kept split, the game's talk screen (UITalkScreen, vtable 0x84c0ffb0) is "not in the table" of hudfit: its
//     canvas is fitted into player 1's top box (log "HUD: screen vtable 0x84c0ffb0 (not in the table) at the top middle
//     of player 1's view").
//
// What this file does, ONLY while a local split is wanted and only for an event an extra player started (the moments'
// Starter: who pressed a button last just before the event began). Player 1's events, single player and the normal
// co-op launch are unchanged.
//  - Keeper (calc thread): the views stay split while her text box is up. "Up" is the screen's own state byte
//    [+0x1a6] != 0 (2 open, 3 closing, 0 closed; the UIScreen base's slots 72 / 73 / 75, static read, the same base
//    the 12 screens of rc2hud-10 use), or with _UP=draws the base's draw test (slot 41). For `wait` frames after her
//    event began the split is kept while the box has not come up yet (no whole flash before a box), and for `gap`
//    frames after the box went down (between two pages). Once the box is down for good, or never came up, the event is
//    whole as before (a cutscene she started stays the game's whole picture).
//  - Fit (calc thread, the HUD site's fit_of): her text box in HER half, at the bottom middle (MessageDialog_00's
//    place), the game's 16:9 layout as large as fits (CoopLocalRoute::FitIn, rc2hud-10's box).
//  - Pad (input thread, Game::MenuMerge): during her event her pad works controller 0: `own` (default) her buttons and
//    sticks instead of his (ChaoticSPARTAN1 2026-11-16: the other player cannot skip lines; his + and - still reach the game),
//    `either` both. A fresh-press guard: buttons held when the owner changes are passed only after they are let go
//    (her item button still held from the cast never skips the first line; his A held at the event's end does not act).
//
// [guess] which screen holds her Farore box: UITalkScreen (MessageDialog_00: talk, sign and system boxes). The probe
// lines "talk half: ..." say, for every event she starts, each watched screen's state as it changes (talk, message
// demo, system window), so the next round decides it; _SCREENS widens the watch without a code change.
//
// Switches (read once; unset = the default):
//   LICHII_COOP_LOCAL_TALK_HALF=0               all of it off (RC2.1: whole on his camera, only his pad)
//   LICHII_COOP_LOCAL_TALK_HALF_VIEW=0          the views go whole as before (her pad still works it)
//   LICHII_COOP_LOCAL_TALK_HALF_PAD=own|either|0  default own
//   LICHII_COOP_LOCAL_TALK_HALF_SCREENS=talk[,demo][,system]   default talk
//   LICHII_COOP_LOCAL_TALK_HALF_UP=state|draws  default state
//   LICHII_COOP_LOCAL_TALK_HALF_WAIT=<0..120>   frames the split waits for her box at her event's start (default 15)
//   LICHII_COOP_LOCAL_TALK_HALF_GAP=<0..120>    frames the box may be down between pages (default 10)
//   LICHII_COOP_LOCAL_TALK_HALF_FIT=box|stretch default box
//   LICHII_COOP_LOCAL_TALK_HALF_PROBE=0         no "talk half:" probe lines (the change lines stay)
//
// Threads: Keeper and Live::Step / FitFor on the calc thread; Live::NoteScreen on the canvas thread; Live::OnPad on the
// input thread. They share atomics only. Standard C++ only, so the tests build it (tests/lichii/local_talk_half_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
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

#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_item_event.h"
#include "coop_local_layout.h"
#include "coop_local_menu_merge.h"
#include "coop_local_route.h"
#include "coop_local_split.h"

namespace CoopLocalTalkHalf {

inline constexpr int kSeats = 4;   // seat 0 player 1, 1..3 the extra players

// ---- The game's screens ---------------------------------------------------------------------------------------------
// The class vtables (static scan of the game's class names, rc2hud-12 scratch/screen-vtables.txt).
enum class Kind : std::uint8_t { talk, demo, system };
inline constexpr int kKinds = 3;
struct ScreenInfo {
    Kind kind;
    const char* key;      // the word in LICHII_COOP_LOCAL_TALK_HALF_SCREENS
    std::uint64_t vtable;
    const char* name;
};
inline constexpr std::array<ScreenInfo, kKinds> kScreens{{
    {Kind::talk, "talk", 0x84c091f8, "MessageDialogScreen"},
    {Kind::demo, "demo", 0x84c08e60, "UIMessageDemoScreen"},
    {Kind::system, "system", 0x84c0fbf8, "UISystemWindowScreen"},
}};
// Companion talk screens fitted alongside MessageDialogScreen but never polled for IsUp (UITalkScreen stays state 2).
inline constexpr std::array<std::uint64_t, 2> kCompanionVtables{{0x84c0ffb0, 0x84c09a10}};
inline bool IsCompanion(std::uint64_t vtable) {
    return vtable == 0x84c0ffb0 || vtable == 0x84c09a10;
}
inline int KindOf(std::uint64_t vtable) {
    for (int i = 0; i < kKinds; i++)
        if (kScreens[static_cast<std::size_t>(i)].vtable == vtable) return i;
    return -1;
}
inline const char* ScreenName(std::uint64_t vtable) {
    const int k = KindOf(vtable);
    if (k >= 0) return kScreens[static_cast<std::size_t>(k)].name;
    if (vtable == 0x84c0ffb0) return "UITalkScreen";
    if (vtable == 0x84c09a10) return "UIMessageLogScreen01";
    return "unknown";
}
inline bool StartsWith(std::string_view s, std::string_view p) {
    return s.size() >= p.size() && s.substr(0, p.size()) == p;
}
inline bool Contains(std::string_view s, std::string_view sub) {
    return s.find(sub) != std::string_view::npos;
}
// These conversations alternate between a shared camera and interactive
// text under one accepted request. Let the same player advance the dialogue.
inline bool IsSharedDialogue(std::string_view name) {
    return name == "KokiriForest_Meet_DekuTree_MeetDekuTree_01" || name == "Talk_Deku_01_Attacked";
}
inline bool IsCutsceneEvent(std::string_view name) {
    if (name.empty()) return false;
    // The forest and dungeon scenes open dialogue over the scripted camera.
    // Both players need to see that camera and its text together.
    return name == "KokiriForest_StopInFrontOfLinkHouse" || IsSharedDialogue(name) || name == "InsideTheDekuTree_Arrive" ||
           name == "InsideTheDekuTree_BossAppear" || name == "InsideTheDekuTree_BossDie" ||
           StartsWith(name, "Dm_") || StartsWith(name, "Demo_") || StartsWith(name, "FlowchartEvent") ||
           StartsWith(name, "SubEvent_") || StartsWith(name, "Goto") || StartsWith(name, "SceneChange") ||
           StartsWith(name, "Warp") || StartsWith(name, "Opening") || StartsWith(name, "Ending") ||
           StartsWith(name, "Boss_") || CoopLocalItemEvent::StoryTrigger(name) ||
           CoopLocalItemEvent::Cinematic(name) || CoopLocalItemEvent::DungeonPassage(name) ||
           Contains(name, "OpenDoor") || Contains(name, "OpenShutter") || Contains(name, "DoorOpen") ||
           Contains(name, "BancChange") || StartsWith(name, "Enter");
}
inline bool IsSplitSafeTalkEvent(std::string_view name) {
    if (name.empty() || IsCutsceneEvent(name)) return false;
    return Contains(name, "Signboard") || Contains(name, "Sign_") || Contains(name, "Kanban") ||
           StartsWith(name, "Npc_") || StartsWith(name, "Talk_") || StartsWith(name, "Check_") ||
           StartsWith(name, "Guide_") || StartsWith(name, "Shop_") || StartsWith(name, "Message");
}

// The UIScreen base's bytes (static read: slot 41 0x8379bc90 draw test, 72 0x802eda10 open, 73 0x802f8af0 close,
// 75 0x80c80a10 closed; the same for all three classes above).
namespace addr {
inline constexpr std::uint64_t kState = 0x1a6;     // u8: 0 closed, 2 open, 3 closing
inline constexpr std::uint64_t kClosing = 0x1a7;   // u8: the draw test skips 2
inline constexpr std::uint64_t kEnabled = 0x1a8;   // u8: the draw test needs 1
inline constexpr std::uint64_t kHide = 0x1a9;      // u8: bit 0 set = not drawn
inline constexpr std::uint64_t kFlags = 0x1ae;     // u16: bit 4 needed, bit 13 (0x2000) = not drawn
}  // namespace addr

struct ScreenState {
    std::uint8_t state = 0, closing = 0, enabled = 0, hide = 0;
    std::uint16_t flags = 0;
    bool operator==(const ScreenState&) const = default;
};
enum class Up : std::uint8_t { state, draws };
// The game's own draw test (slot 41), as read.
inline bool Draws(const ScreenState& s) {
    return s.enabled == 1 && (s.hide & 1) == 0 && (s.flags & 0x10) != 0 && (s.flags & 0x2000) == 0 && s.state != 0 &&
           s.closing != 2;
}
inline bool IsUp(const ScreenState& s, Up mode) { return mode == Up::draws ? Draws(s) : s.state != 0; }

using Read = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;
// One screen's bytes, when `screen` still is a screen of `vtable` (an object freed and made again is not read).
inline std::optional<ScreenState> ReadScreen(const Read& read, std::uint64_t screen, std::uint64_t vtable) {
    if (!read || screen == 0) return std::nullopt;
    std::uint64_t vt = 0;
    if (!read(screen, &vt, 8) || vt != vtable) return std::nullopt;
    ScreenState s;
    if (!read(screen + addr::kState, &s.state, 1) || !read(screen + addr::kClosing, &s.closing, 1) ||
        !read(screen + addr::kEnabled, &s.enabled, 1) || !read(screen + addr::kHide, &s.hide, 1) ||
        !read(screen + addr::kFlags, &s.flags, 2))
        return std::nullopt;
    return s;
}

// ---- Switches -------------------------------------------------------------------------------------------------------
enum class PadMode : std::uint8_t { off, own, either };
using GetEnv = std::function<const char*(const char*)>;

struct Switches {
    bool on = true;
    bool view = true;
    PadMode pad = PadMode::own;
    std::uint8_t screens = 1u << static_cast<int>(Kind::talk);
    Up up = Up::state;
    int wait = 40;
    int gap = 10;
    CoopLocalRoute::Shape shape = CoopLocalRoute::Shape::box;
    bool probe = true;

    static Switches FromEnv(const GetEnv& get = [](const char* n) -> const char* { return std::getenv(n); }) {
        const auto is = [&](const char* n, const char* v) {
            const char* x = get(n);
            return x != nullptr && std::strcmp(x, v) == 0;
        };
        const auto frames = [&](const char* n, int def) {
            const char* v = get(n);
            if (v == nullptr || *v == '\0') return def;
            char* end = nullptr;
            const long x = std::strtol(v, &end, 10);
            return end != v && *end == '\0' && x >= 0 && x <= 120 ? static_cast<int>(x) : def;
        };
        Switches s;
        s.on = !is("LICHII_COOP_LOCAL_TALK_HALF", "0");
        s.view = !is("LICHII_COOP_LOCAL_TALK_HALF_VIEW", "0");
        if (is("LICHII_COOP_LOCAL_TALK_HALF_PAD", "0") || is("LICHII_COOP_LOCAL_TALK_HALF_PAD", "off")) s.pad = PadMode::off;
        else if (is("LICHII_COOP_LOCAL_TALK_HALF_PAD", "either")) s.pad = PadMode::either;
        if (const char* v = get("LICHII_COOP_LOCAL_TALK_HALF_SCREENS"); v != nullptr && *v != '\0') {
            std::uint8_t mask = 0;
            const std::string list(v);
            std::size_t at = 0;
            while (at <= list.size()) {
                const std::size_t comma = std::min(list.find(',', at), list.size());
                const std::string word = list.substr(at, comma - at);
                for (const ScreenInfo& i : kScreens)
                    if (word == i.key) mask = static_cast<std::uint8_t>(mask | (1u << static_cast<int>(i.kind)));
                at = comma + 1;
            }
            if (mask != 0) s.screens = mask;   // (no known word: the default)
        }
        if (is("LICHII_COOP_LOCAL_TALK_HALF_UP", "draws")) s.up = Up::draws;
        s.wait = frames("LICHII_COOP_LOCAL_TALK_HALF_WAIT", s.wait);
        s.gap = frames("LICHII_COOP_LOCAL_TALK_HALF_GAP", s.gap);
        if (is("LICHII_COOP_LOCAL_TALK_HALF_FIT", "stretch")) s.shape = CoopLocalRoute::Shape::stretch;
        s.probe = !is("LICHII_COOP_LOCAL_TALK_HALF_PROBE", "0");
        if (!s.on) s.view = false, s.pad = PadMode::off;
        return s;
    }
    bool Watches(int kind) const { return kind >= 0 && kind < kKinds && (screens & (1u << kind)) != 0; }
};

// ---- Keeper (calc thread) -------------------------------------------------------------------------------------------
struct In {
    bool split = false;                                  // a local split is wanted, a Link in play
    bool event = false;                                  // the game's event flag
    int starter = 0;                                     // CoopLocalMoments::Starter::Who (0 player 1 or nobody)
    std::array<bool, kSeats> in_play{true, false, false, false};   // seat k: wanted, its pad live, its Link made
    std::uint64_t frame = 0;
    std::array<std::optional<ScreenState>, kKinds> screens{};      // nullopt: no such screen known (or not readable)
    std::string event_name;                              // latest accepted EventRequest name (empty if unknown)
};
struct Out {
    bool keep = false;   // the views stay split this frame although an event plays
    int seat = -1;       // whose half the text box goes to (0..3, -1: none)
    int pad = 0;         // whose pad works controller 0 (0: player 1's own, as before)
    int hold_seat = -1;  // extra player whose Link is held idle while her pad drives the box (-1: none)
    bool operator==(const Out&) const = default;
};

class Keeper {
public:
    explicit Keeper(Switches s = {}) : s_(s) {}
    const Switches& Switch() const { return s_; }

    Out Step(const In& in, std::vector<std::string>* lines = nullptr) {
        Out o;
        const auto say = [&](const std::string& l) {
            if (lines != nullptr) lines->push_back("talk half: " + l);
        };
        if (!s_.on || !in.split) {
            if (keeping_) say("released: the split is no longer wanted");
            Reset();
            return o;
        }
        if (!in.event) {
            if (keeping_) say("released: player " + std::to_string(who_ + 1) + "'s event is over");
            if (pad_ != 0) say("each player's pad is their own again (player " + std::to_string(pad_ + 1) + "'s event is over)");
            Reset();
            return o;
        }
        if (!was_event_) {   // (an event begins: the Starter named its starter this same frame)
            was_event_ = true;
            const bool bad_starter = in.starter != 0 &&
                                     !(in.starter >= 1 && in.starter < kSeats && in.in_play[static_cast<std::size_t>(in.starter)]);
            who_ = bad_starter ? 0 : in.starter;
            start_ = in.frame, seen_up_ = false, down_ = 0, last_ = {}, probe_lines_ = 0, wait_said_ = false,
            cutscene_rejected_ = false, released_ = bad_starter;
            event_name_ = in.event_name;
            if (who_ != 0 && s_.probe) say("player " + std::to_string(who_ + 1) + " started an event (frame " +
                                           std::to_string(in.frame) + (event_name_.empty() ? "" : ", " + event_name_) + "): " + States(in.screens) + "; " +
                                           (s_.view ? "the split waits " + std::to_string(s_.wait) + " frames for her text box"
                                                    : "views as before (_VIEW=0)"));
            else if (who_ == 0 && !released_ && s_.probe && p1_events_said_ < 10)
                p1_events_said_++, say("player 1's event (frame " + std::to_string(in.frame) +
                                       (event_name_.empty() ? "" : ", " + event_name_) + "): " + States(in.screens));
        } else if (!in.event_name.empty() && (event_name_.empty() || IsCutsceneEvent(in.event_name))) {
            event_name_ = in.event_name;
        }
        if (released_) {
            last_ = in.screens;
            return o;
        }
        // Cutscene events (story demos, warps, boss intros, chests) always take the whole picture.
        if (IsCutsceneEvent(event_name_)) {
            if (keeping_ || !cutscene_rejected_) {
                say("cutscene event (" + event_name_ + "): whole picture as before");
                cutscene_rejected_ = true;
            }
            // A whole-screen award, transaction or conversation still needs its starter's
            // buttons and stick. Keep these inputs out of the live extra actor.
            if ((CoopLocalItemEvent::Cinematic(event_name_) || IsSharedDialogue(event_name_)) && who_ > 0 && s_.pad != PadMode::off) {
                if (in.in_play[static_cast<std::size_t>(who_)]) {
                    if (pad_ != who_) say("player " + std::to_string(who_ + 1) + "'s pad works the shared event");
                    keeping_ = false;
                    pad_ = who_;
                    last_ = in.screens;
                    return Out{false, -1, who_, who_};
                }
                released_ = true;
            }
            if (pad_ != 0) say("each player's pad is their own again (cutscene event)");
            keeping_ = false, pad_ = 0;
            last_ = in.screens;
            return o;
        }
        // (the probe: every watched or not watched screen that comes up or goes down during an event,
        // also one already up when it began; 12 an event)
        if (s_.probe)
            for (int i = 0; i < kKinds; i++) {
                const auto& now = in.screens[static_cast<std::size_t>(i)];
                const auto& was = last_[static_cast<std::size_t>(i)];
                const bool changed = now && (was ? IsUp(*now, s_.up) != IsUp(*was, s_.up) : IsUp(*now, s_.up));
                if (changed && probe_lines_ < 12) {
                    probe_lines_++;
                    say(std::string(kScreens[static_cast<std::size_t>(i)].name) + (IsUp(*now, s_.up) ? " up" : " down") +
                        " in player " + std::to_string(who_ + 1) + "'s event, " + std::to_string(in.frame - start_) +
                        " frames after it began (" + State(*now) + (s_.Watches(i) ? ", watched)" : ", not watched)"));
                }
            }
        last_ = in.screens;
        if (who_ != 0 && !in.in_play[static_cast<std::size_t>(who_)]) {   // (her seat left, or her pad is gone)
            if (keeping_) say("released: player " + std::to_string(who_ + 1) + " is not in play");
            if (pad_ != 0) say("each player's pad is their own again (player " + std::to_string(pad_ + 1) + " is not in play)");
            keeping_ = false, pad_ = 0, who_ = 0, released_ = true;
            return o;
        }
        // Is a watched dialog screen up?
        bool up = false;
        for (int i = 0; i < kKinds; i++)
            if (s_.Watches(i) && in.screens[static_cast<std::size_t>(i)] && IsUp(*in.screens[static_cast<std::size_t>(i)], s_.up)) up = true;
        if (up) seen_up_ = true, down_ = 0;
        else if (seen_up_) down_++;
        if (who_ == 0) {
            // Player 1's own sign/NPC dialog: keep split in P1's half so P2 runs freely; unknown P1 events stay whole
            // unless a watched dialog screen is up (or event_name is a known split-safe sign/NPC talk).
            bool keep = false;
            if (s_.view) {
                if (up) keep = true;
                else if (seen_up_) keep = down_ <= s_.gap;
                else if (IsSplitSafeTalkEvent(event_name_)) keep = in.frame - start_ < static_cast<std::uint64_t>(s_.wait);
            }
            if (keep != keeping_)
                say(keep ? "the views stay split: player 1's " +
                               std::string(up ? "text box is up: in his half, bottom middle" : "talk event began: waiting for text box")
                         : "released: player 1's text box is down: the game's event takes the whole picture as before");
            keeping_ = keep;
            o.keep = keep;
            o.seat = keep ? 0 : -1;
            o.pad = 0;
            o.hold_seat = -1;
            return o;
        }
        // Extra player's event: her pad works the game's text for the whole of her event
        const int pad = s_.pad != PadMode::off ? who_ : 0;
        if (pad != pad_ && pad != 0)
            say("player " + std::to_string(pad + 1) + "'s pad works the game's text now (" +
                (s_.pad == PadMode::own ? "own: player 1's buttons wait until her event is over, his + and - still work"
                                        : "either: both pads") +
                "; LICHII_COOP_LOCAL_TALK_HALF_PAD)");
        pad_ = pad;
        o.pad = pad;
        bool keep = false;
        if (s_.view) {
            if (up) keep = true;
            else if (seen_up_) keep = down_ <= s_.gap;
            else keep = in.frame - start_ < static_cast<std::uint64_t>(s_.wait);
        }
        if (!up && !seen_up_ && !wait_said_ && in.frame - start_ >= static_cast<std::uint64_t>(s_.wait)) {
            wait_said_ = true;
            if (s_.probe)
                say("no watched screen came up in player " + std::to_string(who_ + 1) + "'s event within " +
                    std::to_string(s_.wait) + " frames (" + States(in.screens) + "): whole as before; if her text box "
                    "is up now, it is not a watched screen (LICHII_COOP_LOCAL_TALK_HALF_SCREENS)");
        }
        if (keep != keeping_)
            say(keep ? "the views stay split: player " + std::to_string(who_ + 1) + "'s " +
                           (up ? "text box is up: in her half, bottom middle" : "event began: waiting for her text box")
                     : "released: " + std::string(seen_up_ ? "her text box is down" : "no text box came up") +
                           ": the game's event takes the whole picture as before");
        keeping_ = keep;
        o.keep = keep;
        o.seat = keep ? who_ : -1;
        o.hold_seat = (keep && pad >= 1) ? who_ : -1;
        return o;
    }
    void Reset() {
        was_event_ = keeping_ = seen_up_ = wait_said_ = cutscene_rejected_ = released_ = false;
        who_ = pad_ = 0, down_ = 0, last_ = {};
        event_name_.clear();
    }

    static std::string State(const ScreenState& s) {
        char b[96];
        std::snprintf(b, sizeof b, "state %u closing %u draws %d", static_cast<unsigned>(s.state),
                      static_cast<unsigned>(s.closing), Draws(s) ? 1 : 0);
        return b;
    }
    static std::string States(const std::array<std::optional<ScreenState>, kKinds>& s) {
        std::string out;
        for (int i = 0; i < kKinds; i++) {
            if (i) out += ", ";
            out += kScreens[static_cast<std::size_t>(i)].name;
            out += s[static_cast<std::size_t>(i)] ? " " + State(*s[static_cast<std::size_t>(i)]) : std::string(" not known");
        }
        return out;
    }

private:
    Switches s_;
    bool was_event_ = false, keeping_ = false, seen_up_ = false, wait_said_ = false, cutscene_rejected_ = false, released_ = false;
    int who_ = 0, pad_ = 0, down_ = 0, probe_lines_ = 0, p1_events_said_ = 0;
    std::uint64_t start_ = 0;
    std::string event_name_;
    std::array<std::optional<ScreenState>, kKinds> last_{};
};

// ---- Text box's place (calc thread) ---------------------------------------------------------------------------------
// MessageDialog_00's box sits at the bottom middle of the reader's half (the band from 72 % to 93 % down, centred).
inline constexpr CoopLocalHudAnchor::Anchor kAt{CoopLocalHudAnchor::V::Bottom, CoopLocalHudAnchor::H::Middle};
inline bool FitsScreen(const Switches& s, std::uint64_t vtable) {
    return s.Watches(KindOf(vtable)) || (s.Watches(static_cast<int>(Kind::talk)) && IsCompanion(vtable));
}
inline std::optional<CoopLocalSplit::Fit> FitFor(const Switches& s, int seat, std::uint64_t vtable,
                                                 const CoopLocalLayout::Rect* views, int count, int whole_w, int whole_h,
                                                 CoopLocalHud::FitMode mode = CoopLocalHud::FitMode::Keep) {
    if (!s.on || seat < 0 || !FitsScreen(s, vtable) || views == nullptr || seat >= count || whole_w <= 0 || whole_h <= 0)
        return std::nullopt;
    const CoopLocalLayout::Rect& v = views[seat];
    if (v.w <= 0 || v.h <= 0) return std::nullopt;
    return CoopLocalRoute::FitIn(v, whole_w, whole_h, kAt, s.shape, mode);
}

// ---- Her pad (input thread) -----------------------------------------------------------------------------------------
// Switch NpadButton bits: + and - (10, 11) stay player 1's in `own`; A B X Y (0..3) are the ones held back at the end.
inline constexpr std::uint64_t kP1Keeps = (1ull << 10) | (1ull << 11);
inline constexpr std::uint64_t kFace = 0xfull;
struct Other {
    std::uint64_t buttons = 0;
    std::array<std::int32_t, 4> stick{};
};
class PadGuard {
public:
    // Player 1's word and sticks as the game gets them now; `owner` (0: none) and her pad's (nullopt: not read).
    std::uint64_t Step(int owner, PadMode mode, std::uint64_t p1, std::int32_t* stick, const std::optional<Other>& other) {
        const int src = owner >= 1 && other && mode != PadMode::off ? owner : 0;
        std::array<std::int32_t, 4> st{};
        if (stick != nullptr) std::memcpy(st.data(), stick, sizeof st);
        std::uint64_t out = p1;
        if (src != 0) {
            if (mode == PadMode::own) {
                out = (other->buttons & ~kP1Keeps) | (p1 & kP1Keeps);
                st = other->stick;
            } else {
                out = CoopLocalMenuMerge::Merge(p1, st.data(), other->buttons, other->stick.data());
            }
        }
        if (src != src_) {   // (the owner changed: what is held now waits until it is let go)
            mask_ = src != 0 ? out : (out & kFace);
            for (int p = 0; p < 2; p++) hold_[static_cast<std::size_t>(p)] = src != 0 && !CoopLocalMenuMerge::Rests(st[2 * p], st[2 * p + 1]);
            src_ = src;
            changes_++;
        }
        mask_ &= out;
        out &= ~mask_;
        for (int p = 0; p < 2; p++) {
            std::size_t i = static_cast<std::size_t>(p);
            if (!hold_[i]) continue;
            if (CoopLocalMenuMerge::Rests(st[2 * p], st[2 * p + 1])) hold_[i] = false;
            else st[2 * p] = st[2 * p + 1] = 0;
        }
        if (stick != nullptr) std::memcpy(stick, st.data(), sizeof st);
        if (src != 0) {   // (her presses only: his + and - are not counted)
            const std::uint64_t rose = out & ~last_out_ & ~(mode == PadMode::own ? kP1Keeps : 0ull);
            if (rose & 1ull) a_presses_++;
            if (rose) presses_++;
        }
        last_out_ = out;
        return out;
    }
    int Source() const { return src_; }
    bool Idle() const { return src_ == 0 && mask_ == 0; }   // (player 1's own word, nothing held back)
    std::uint64_t Presses() const { return presses_; }
    std::uint64_t APresses() const { return a_presses_; }

private:
    int src_ = 0;
    std::uint64_t mask_ = 0, last_out_ = 0, presses_ = 0, a_presses_ = 0, changes_ = 0;
    std::array<bool, 2> hold_{};
};

// ---- The game side --------------------------------------------------------------------------------------------------
class Live {
public:
    explicit Live(Switches s = Switches::FromEnv()) : keeper_(s) {}
    const Switches& Switch() const { return keeper_.Switch(); }

    // Both Poes start with the same prompt, then change to the normal
    // drink animation while the second line is still visible. Keep the
    // drinker's text and pad together through that change. Called every
    // calc frame with no seat during idle, an unconfirmed press or a load.
    void BottleQuestion(In& in, int seat, std::string_view command) {
        if (!in.split || in.event || seat <= 0 || seat >= kSeats || !in.in_play[static_cast<std::size_t>(seat)]) {
            bottle_owner_ = -1;
            return;
        }
        if (command == "DemoOutBottleBigPoe") bottle_owner_ = seat;
        else if (bottle_owner_ != seat) {
            bottle_owner_ = -1;
            return;
        }
        in.event = true;
        in.starter = seat;
        // The animation can be blank or transitioning between the two lines.
        // The drink keeper owns the lifetime, including its brief trailing phase.
        in.event_name = "DemoOutBottleBigPoe";
    }

    // Any game thread (HOS_COOP_WRAP_EVENT_REQUEST): an event request was accepted by the game.
    void NoteEvent(const char* name) {
        if (!name || !*name || !keeper_.Switch().on) return;
        std::lock_guard<std::mutex> lk(event_mu_);
        last_event_ = name;
        last_event_frame_ = last_step_frame_.load(std::memory_order_relaxed);
    }
    // The canvas thread (the HUD site): a canvas of `vtable` was set up; its screen is `screen` (canvas - 0x1b8).
    void NoteScreen(std::uint64_t vtable, std::uint64_t screen) {
        const int k = KindOf(vtable);
        if (k >= 0 && keeper_.Switch().on) screen_[static_cast<std::size_t>(k)].store(screen, std::memory_order_relaxed);
    }
    // The calc thread, each frame (StepAway): returns whether the views stay split although an event plays.
    bool Step(In in, const Read& read, const std::function<void(const std::string&)>& say) {
        if (!keeper_.Switch().on) return false;
        last_step_frame_.store(in.frame, std::memory_order_relaxed);
        if (in.event) {
            if (in.event_name.empty()) {
                std::lock_guard<std::mutex> lk(event_mu_);
                if (!last_event_.empty() && (in.frame < last_event_frame_ || in.frame - last_event_frame_ <= 60))
                    in.event_name = last_event_;
            }
        } else if (was_event_live_) {
            // Clear only on the falling edge of an event, NOT during the 1-2 frame gap after NoteEvent() before in.event rises.
            std::lock_guard<std::mutex> lk(event_mu_);
            last_event_.clear();
        }
        was_event_live_ = in.event;
        for (int i = 0; i < kKinds; i++) {
            const std::uint64_t s = screen_[static_cast<std::size_t>(i)].load(std::memory_order_relaxed);
            in.screens[static_cast<std::size_t>(i)] = ReadScreen(read, s, kScreens[static_cast<std::size_t>(i)].vtable);
        }
        std::vector<std::string> lines;
        const Out o = keeper_.Step(in, &lines);
        const int pad_was = pad_.load(std::memory_order_relaxed);
        if (pad_was != 0 && o.pad == 0)
            lines.push_back("talk half: player " + std::to_string(pad_was + 1) + "'s presses passed to the game's text so far: " +
                            std::to_string(presses_.load()) + " (A " + std::to_string(a_presses_.load()) + ")");
        pad_.store(o.pad, std::memory_order_relaxed);
        hold_seat_.store(o.hold_seat, std::memory_order_relaxed);
        seat_atomic_.store(o.seat, std::memory_order_relaxed);
        seat_ = o.seat;
        if (o.seat < 0) fit_said_ = false;
        if (say)
            for (const std::string& l : lines)
                if (said_ < 200) said_++, say(l);
        return o.keep;
    }
    // The calc thread (the HUD site's fit_of, only while split): the reader's text box fit.
    std::optional<CoopLocalSplit::Fit> FitFor(std::uint64_t vtable, const CoopLocalLayout::Rect* views, int count,
                                              int whole_w, int whole_h, CoopLocalHud::FitMode mode,
                                              const std::function<void(const std::string&)>& say = {}) {
        const auto f = CoopLocalTalkHalf::FitFor(keeper_.Switch(), seat_, vtable, views, count, whole_w, whole_h, mode);
        if (f && !fit_said_ && say && said_ < 200) {
            fit_said_ = true, said_++;
            char line[220];
            std::snprintf(line, sizeof line, "talk half: the game's %s in player %d's half, bottom middle (fit %.3f,%.3f at %.3f,%.3f)",
                          ScreenName(vtable), seat_ + 1, f->sx, f->sy, f->tx, f->ty);
            say(line);
        }
        return f;
    }
    // The input thread (Game::MenuMerge): player 1's word, with her pad's in her event.
    std::uint64_t OnPad(std::uint64_t buttons, std::int32_t* stick,
                        const std::function<bool(int, std::uint64_t*, std::int32_t*)>& read_pad) {
        const int k = pad_.load(std::memory_order_relaxed);
        if (k == 0 && guard_.Idle()) return buttons;   // (nothing to do: the word as it is)
        std::optional<Other> other;
        if (k >= 1 && read_pad) {
            Other o;
            if (read_pad(k, &o.buttons, o.stick.data())) other = o;
        }
        const std::uint64_t out = guard_.Step(k, keeper_.Switch().pad, buttons, stick, other);
        presses_.store(guard_.Presses(), std::memory_order_relaxed);
        a_presses_.store(guard_.APresses(), std::memory_order_relaxed);
        return out;
    }
    int PadOwner() const { return pad_.load(std::memory_order_relaxed); }
    int HoldSeat() const { return hold_seat_.load(std::memory_order_relaxed); }
    int Seat() const { return seat_atomic_.load(std::memory_order_relaxed); }

private:
    int bottle_owner_ = -1;  // calc thread only
    Keeper keeper_;
    std::array<std::atomic<std::uint64_t>, kKinds> screen_{};
    std::atomic<int> pad_{0};
    std::atomic<int> hold_seat_{-1};
    std::atomic<int> seat_atomic_{-1};
    std::atomic<std::uint64_t> presses_{0}, a_presses_{0};
    mutable std::mutex event_mu_;
    std::string last_event_;
    std::uint64_t last_event_frame_ = 0;
    std::atomic<std::uint64_t> last_step_frame_{0};
    bool was_event_live_ = false;
    int seat_ = -1, said_ = 0;
    bool fit_said_ = false;
    PadGuard guard_;   // (the input thread's own)
};
inline Live& The() {
    static Live live;
    return live;
}

}  // namespace CoopLocalTalkHalf
