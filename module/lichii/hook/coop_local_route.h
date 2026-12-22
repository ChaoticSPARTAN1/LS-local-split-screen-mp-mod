// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the game's prompt and message screens, each in the half of the player it is for. One shared routing
// table, one switch per screen. Credit: ChaoticSPARTAN1. Stream rc2hud-10 (ledger B036, B038, B041, B043, B045, B050,
// B051, B052, B084; HUD-INVENTORY H17, H20, H21, H22, H26, H27, H34, H38).
//
// How the game's UI reaches the picture in split (coop_local_split.h HudCanvases, coop_local_game.cpp's HUD site): the
// game has ONE of each UI screen, each with one canvas. The canvas is noted once when the screen is set up, and from
// then on the calc thread writes its matrix every frame from `fit_of(screen vtable)`. So where a screen is drawn is
// decided per screen, per frame, by its vtable: the quick swap in its opener's half works this way (stills sak12,
// saa9), and so does hudfit's "each screen at its own side of player 1's view" (coop_local_hud_anchor.h).
//
// What was wrong:
//  - A screen that is "not in the table" of coop_local_hud_anchor.h goes into player 1's TOP 16:9 box whoever it is
//    for. "You don't have any arrows." after player 2's empty bow was drawn at the top of player 1's half (still saa6
//    adult-na-2-message; steps.txt "NOARROWS: no screen moved"). The rule that should have moved it (F6b / F6c,
//    coop_local_quickswap.h) only fires for a screen that "came up" at the HUD site, and a screen's canvas reaches the
//    HUD site when it is set up, not when it is shown (saa6 log: "HUD rows 0" in all 11 moments checks logged while
//    split, also right after her item press), so it never fired.
//  - A screen whose pieces sit in the middle or at the bottom of the game's picture landed in the wrong place of the
//    half: the top box is the top half of a side-by-side view (in-play lines at y -780 of +-1080 came out mid-view).
//
// What this file does, only while the views are split (the caller asks it only then): every screen in kElements gets
//  - its own side of a view (the game's own place for it, read from its layout, romfs UI/Layout2Archive/Common...),
//  - in the view of the player it is for: the player who used an item last (the quick swap's prompt owner, F6), the
//    player who started the last event (a talk, a chest, a sign: the pad's talker when the event began, kept after
//    it), or player 1 (a screen the game places over the world through player 1's camera, or one nobody triggers).
//  A screen with two writers (both Players set it each frame) cannot be routed: it is hidden and each player's own is
//  drawn by the module (the action prompt, coop_local_docommand.h; the control guide, rc2ui-hud's coop_local_guides.h).
//
// Switches (each read once). The names are this file's own: LICHII_COOP_LOCAL_ROUTE (no "UI") is the split view
// manager's route word (auto|native|alt|poc, coop_local_view_exports.cpp, coop_local_screen_options.h; the launchers
// export it as "alt") and is never read here, so turning this file off leaves the split renderer as it is.
//   LICHII_COOP_LOCAL_UIROUTE=0           all of it off: every screen as before (RC2), the action prompt too.
//   LICHII_COOP_LOCAL_UIROUTE_<KEY>=<where>[,<shape>]   one screen (KEY in kElements):
//       0       as before (this file has no say)
//       owner   the view of the player it is for (the screen's own rule; player 1 when nobody is)
//       p1, p2  always that player's view (p2 is also the round's proof that a screen can be moved at all)
//       whole   the game's own place in the whole picture, across both halves
//       shape:  box      (default) the game's 16:9 layout as large as fits, at the screen's side of the view
//               stretch  the layout stretched over the whole view: a screen the game places over the world is then
//                        exact everywhere, but its art is squeezed (side by side: half as wide)
//   The action prompt's own switches are in coop_local_docommand.h (LICHII_COOP_LOCAL_DOCMD...).
// Nothing here acts unless the views are split, so the normal co-op launch and single player are unchanged.
// (rc2hud-10-d) A screen routed to its owner keeps the owner it came up with while the game's screen is up, instead of
// following each frame's owner (a notice no longer jumps halves when the other player presses an item button):
// coop_local_route_latch.h, switch LICHII_COOP_LOCAL_UIROUTE_LATCH=0|on|probe (default on).
//
// [inference] marks in kElements: which layout a screen class shows is taken from its name (UISimpleInfoScreen =
// SimpleInfo_00...; UITimerScreen = MiniGameTimer_00 and UIFinishScreen = MiniGameFinish_00 are the only timer and
// finish layouts). The vtables are the classes' own (static scan of the game's class names, rc2hud-12
// scratch/screen-vtables.txt and rc2hud-10 scratch/vt-extra.txt). The log's "route:" lines say what really happened.
//
// Threads: Step, FitFor and Lines run on the calc thread; NoteCanvas on the canvas thread (one atomic).
// Standard C++ only, so the tests build it (tests/lichii/local_route_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_guides.h"
#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_layout.h"
#include "coop_local_route_latch.h"   // (rc2hud-10-d: a screen stays with its owner while it is up)
#include "coop_local_split.h"

namespace CoopLocalRoute {

using CoopLocalHudAnchor::Anchor;
using CoopLocalHudAnchor::H;
using CoopLocalHudAnchor::V;
using CoopLocalSplit::Fit;

inline constexpr int kSeats = 4;

// The switches' names (kMaster + "_" + an element's key is that screen's own switch).
inline constexpr const char* kMaster = "LICHII_COOP_LOCAL_UIROUTE";
inline std::string SwitchOf(const char* key) { return std::string(kMaster) + "_" + key; }

inline bool On(const char* value = std::getenv(kMaster)) { return !CoopLocalHud::Off(value); }

// ---- The table ------------------------------------------------------------------------------------------------------
// Whose screen it is.
enum class Rule : std::uint8_t {
    p1,             // player 1's (placed through his camera, or nobody triggers it)
    item_user,      // the player who used an item last
    event_starter,  // the player who started the last event
    drawn,          // two writers: hidden while the module draws each player's own (its own header decides when)
};
enum class Where : std::uint8_t { off, p1, p2, owner, whole };
enum class Shape : std::uint8_t { box, stretch };

struct Element {
    const char* key;       // LICHII_COOP_LOCAL_UIROUTE_<key>
    std::uint64_t vtable;  // the screen class's vtable (what the HUD site notes)
    const char* layout;    // the game's layout
    const char* what;      // in plain words, for the log
    Anchor at;             // the side of a view its pieces keep to (the game's own place in its 16:9 layout)
    Rule rule;
    Where def;             // what an unset switch means
};
// Places (pane positions from the layout's centre, y up, of +-1920 x +-1080; rc2hud-10 tools/dump_layouts.py):
//  SimpleInfo_00 N_Pos_00 (0, +570): top. ActionGuideTutorial_00 N_All_00 (0, +740): top. ChallengeAttention_00
//  N_Challenge_00 (660, +306): the middle box (36 % down on the hardware; the top box would put it at 18 %).
//  MessageInGame_00 text (0, -780): bottom. MiniGameTimer_00 and NumDisplayMiniGame_00 (0, +904 / +754): top.
//  MiniGameFinish_00 (0, +144) and ReadyGo_00 (0, 0): middle. SaveLoadIcon_00 (-1720, -938): bottom left (as
//  coop_local_hud_anchor.h has it). BalloonMessage_00 and PlayerStatus3D_00 (the dive gauge) are placed by code over
//  the world: the middle box is exact at the view's centre across and down, and exact across everywhere [inference:
//  the game projects through player 1's camera, whose picture is his view]; `stretch` is exact everywhere.
inline constexpr std::array<Element, 12> kElements{{
    {"DOCMD", 0x84c05a50, "DoCommand_00", "action button prompt", {V::Bottom, H::Middle}, Rule::drawn, Where::owner},
    {"NOTICE", 0x84c0d7c8, "SimpleInfo_00", "short notice", {V::Top, H::Middle}, Rule::item_user, Where::owner},
    {"TUTORIAL", 0x84c03478, "ActionGuideTutorial_00", "tutorial prompt", {V::Top, H::Middle}, Rule::event_starter, Where::owner},
    {"CHALLENGE", 0x84bba110, "ChallengeAttention_00", "challenge banner", {V::Middle, H::Middle}, Rule::event_starter, Where::owner},
    {"LINES", 0x84c09678, "MessageInGame_00", "in-play lines", {V::Bottom, H::Middle}, Rule::event_starter, Where::owner},
    {"BALLOON", 0x84c042e8, "BalloonMessage_00", "speech balloons", {V::Middle, H::Middle}, Rule::p1, Where::p1},
    {"DIVE", 0x84c0afe0, "PlayerStatus3D_00", "dive gauge", {V::Middle, H::Middle}, Rule::p1, Where::p1},
    {"TIMER", 0x84c10348, "MiniGameTimer_00", "minigame timer", {V::Top, H::Middle}, Rule::event_starter, Where::owner},
    {"MGCOUNT", 0x84c09da8, "NumDisplayMiniGame_00", "minigame count", {V::Top, H::Middle}, Rule::event_starter, Where::owner},
    {"READYGO", 0x84c0c238, "ReadyGo_00", "ready / go", {V::Middle, H::Middle}, Rule::event_starter, Where::owner},
    {"FINISH", 0x84c06c90, "MiniGameFinish_00", "minigame finish", {V::Middle, H::Middle}, Rule::event_starter, Where::owner},
    {"AUTOSAVE", 0x84c0c5d0, "SaveLoadIcon_00", "autosave icon", {V::Bottom, H::Left}, Rule::p1, Where::p1},
}};
inline constexpr int kCount = static_cast<int>(kElements.size());

inline int IndexOf(std::uint64_t vtable) {
    for (int i = 0; i < kCount; i++)
        if (kElements[static_cast<std::size_t>(i)].vtable == vtable) return i;
    return -1;
}
inline const Element* ElementOf(std::uint64_t vtable) {
    const int i = IndexOf(vtable);
    return i < 0 ? nullptr : &kElements[static_cast<std::size_t>(i)];
}
inline const char* NameOf(Rule r) {
    switch (r) {
    case Rule::item_user: return "the player who used an item last";
    case Rule::event_starter: return "the player who started the last event";
    case Rule::drawn: return "each player's own, drawn by the module";
    default: return "player 1";
    }
}
inline const char* NameOf(Anchor a) {
    static constexpr const char* kNames[3][3] = {{"top left", "top middle", "top right"},
                                                 {"middle left", "middle", "middle right"},
                                                 {"bottom left", "bottom middle", "bottom right"}};
    return kNames[a.v == V::Top ? 0 : a.v == V::Middle ? 1 : 2][a.h == H::Left ? 0 : a.h == H::Middle ? 1 : 2];
}

// ---- The switches ---------------------------------------------------------------------------------------------------
struct Setting {
    Where where = Where::off;
    Shape shape = Shape::box;
    bool operator==(const Setting&) const = default;
};
// One screen's switch value: "<where>[,<shape>]". Unset, empty or a word that is not known: the default.
inline Setting Parse(const char* value, Where def) {
    Setting s{def, Shape::box};
    if (value == nullptr || *value == '\0') return s;
    std::string w(value), shape;
    if (const std::size_t comma = w.find(','); comma != std::string::npos) shape = w.substr(comma + 1), w.resize(comma);
    if (w == "0" || w == "off") s.where = Where::off;
    else if (w == "p1") s.where = Where::p1;
    else if (w == "p2") s.where = Where::p2;
    else if (w == "owner") s.where = Where::owner;
    else if (w == "whole") s.where = Where::whole;
    if (shape == "stretch") s.shape = Shape::stretch;
    return s;
}
using GetEnv = std::function<const char*(const char*)>;
struct Config {
    bool on = true;
    std::array<Setting, kElements.size()> of{};
    CoopLocalRouteLatch::Global latch{};                                    // (rc2hud-10-d)
    std::array<CoopLocalRouteLatch::Setting, kElements.size()> latch_of{};   // (rc2hud-10-d)
    static Config From(const GetEnv& get = [](const char* n) -> const char* { return std::getenv(n); }) {
        Config c;
        c.on = On(get(kMaster));
        c.latch = CoopLocalRouteLatch::GlobalFrom(get);
        if (!c.on) c.latch.mode = CoopLocalRouteLatch::Mode::off;
        for (std::size_t i = 0; i < kElements.size(); i++) {
            c.of[i] = Parse(get(SwitchOf(kElements[i].key).c_str()), kElements[i].def);
            c.latch_of[i] = CoopLocalRouteLatch::SettingFrom(get, kElements[i].key);
            if (!c.on) c.of[i].where = Where::off;
        }
        return c;
    }
};

// ---- Whose screen it is now -----------------------------------------------------------------------------------------
// The calc thread, each frame. Seats: 0 player 1, k an extra player.
struct In {
    int item_user = 0;               // the quick swap's prompt owner (sticky: who touched an item button last)
    bool event = false;              // an event (talk, chest, sign, cutscene) is running
    int talker = 0;                  // who pressed a button last, just now (asked on the frame an event begins)
    std::array<bool, kSeats> in_play{true, false, false, false};
};
class Owners {
public:
    void Step(const In& in) {
        const auto seat = [&in](int s) { return s >= 1 && s < kSeats && in.in_play[static_cast<std::size_t>(s)] ? s : 0; };
        if (in.event && !event_was_) starter_ = in.talker;
        event_was_ = in.event;
        item_user_ = seat(in.item_user);
        starter_ = seat(starter_);   // (a player who left: player 1's again)
        in_play_ = in.in_play;
    }
    int Of(Rule r) const { return r == Rule::item_user ? item_user_ : r == Rule::event_starter ? starter_ : 0; }
    // (rc2hud-10-d) Screen `i`'s owner: the seat held while it is up (coop_local_route_latch.h), else Of(r).
    int OfScreen(int i, Rule r) const {
        if (i >= 0 && i < kCount) {
            const int h = held_[static_cast<std::size_t>(i)];
            if (h >= 0 && InPlay(h)) return h;
        }
        return Of(r);
    }
    void Hold(int i, int seat) {
        if (i >= 0 && i < kCount) held_[static_cast<std::size_t>(i)] = seat;
    }
    bool InPlay(int s) const { return s == 0 || (s >= 1 && s < kSeats && in_play_[static_cast<std::size_t>(s)]); }
    std::uint32_t InPlayMask() const {
        std::uint32_t m = 1;
        for (int s = 1; s < kSeats; s++)
            if (InPlay(s)) m |= 1u << s;
        return m;
    }
    void Reset() { item_user_ = starter_ = 0, event_was_ = false, held_.fill(-1); }

private:
    int item_user_ = 0, starter_ = 0;
    bool event_was_ = false;
    std::array<bool, kSeats> in_play_{true, false, false, false};
    std::array<int, kElements.size()> held_ = [] {
        std::array<int, kElements.size()> a{};
        a.fill(-1);
        return a;
    }();
};

// ---- Where a screen goes --------------------------------------------------------------------------------------------
// What the route makes of one screen this frame.
struct Decision {
    enum class Kind : std::uint8_t { none, hidden, whole, seat };
    Kind kind = Kind::none;   // none: this file has no say (the caller's own rule)
    int seat = 0;
    Shape shape = Shape::box;
    bool operator==(const Decision&) const = default;
};
// `hidden`: (a `drawn` screen only) its own header says the module draws each player's now.
inline Decision Decide(const Config& c, const Owners& owners, std::uint64_t vtable, bool hidden = false) {
    Decision d;
    const int i = IndexOf(vtable);
    if (i < 0 || !c.on) return d;
    const Element& e = kElements[static_cast<std::size_t>(i)];
    const Setting& s = c.of[static_cast<std::size_t>(i)];
    if (e.rule == Rule::drawn) {   // (switch 0: its own header draws nothing either, coop_local_docommand.h On)
        if (hidden && s.where != Where::off) d.kind = Decision::Kind::hidden;
        return d;
    }
    d.shape = s.shape;
    switch (s.where) {
    case Where::off: break;
    case Where::whole: d.kind = Decision::Kind::whole; break;
    case Where::p1: d.kind = Decision::Kind::seat, d.seat = 0; break;
    case Where::p2: d.kind = Decision::Kind::seat, d.seat = 1; break;
    case Where::owner: d.kind = Decision::Kind::seat, d.seat = owners.OfScreen(i, e.rule); break;   // (rc2hud-10-d: held while up)
    }
    return d;
}

// A screen's fit in `view`: its 16:9 layout as large as fits at the screen's side of the view (hudfit's box), or
// stretched over the view (the shape asked for, or the old LICHII_COOP_LOCAL_HUD_FIT=stretch).
inline Fit FitIn(const CoopLocalLayout::Rect& view, int whole_w, int whole_h, Anchor at, Shape shape,
                 CoopLocalHud::FitMode mode = CoopLocalHud::FitMode::Keep) {
    using namespace CoopLocalHudAnchor;
    if (shape == Shape::stretch || mode == CoopLocalHud::FitMode::Stretch) return CoopLocalSplit::HudFit(view, whole_w, whole_h);
    return FitOf(AnchoredBox(BoxOf(view), static_cast<float>(whole_w), static_cast<float>(whole_h), at), whole_w, whole_h);
}

// The fit for the HUD site (none: the caller's own rule). `views`: each seat's view in the whole picture (`count` of
// them); a seat without a view falls back to player 1's. `anchors`: hudfit's own switch
// (LICHII_COOP_LOCAL_HUD_ANCHOR=0: every screen in the top box of its view, as before hudfit).
inline std::optional<Fit> FitFor(const Decision& d, std::uint64_t vtable, const CoopLocalLayout::Rect* views, int count,
                                 int whole_w, int whole_h, CoopLocalHud::FitMode mode = CoopLocalHud::FitMode::Keep,
                                 bool anchors = true) {
    const Element* e = ElementOf(vtable);
    if (e == nullptr) return std::nullopt;
    switch (d.kind) {
    case Decision::Kind::none: return std::nullopt;
    case Decision::Kind::hidden: return CoopLocalGuides::kHidden;
    case Decision::Kind::whole: return Fit{};
    case Decision::Kind::seat: break;
    }
    if (views == nullptr || count < 1 || whole_w <= 0 || whole_h <= 0) return std::nullopt;
    const CoopLocalLayout::Rect& view = views[d.seat >= 0 && d.seat < count ? d.seat : 0];
    if (view.w <= 0 || view.h <= 0) return std::nullopt;
    return FitIn(view, whole_w, whole_h, anchors ? e->at : CoopLocalHudAnchor::kTop, d.shape, mode);
}

// ---- The whole of it, as the game side holds it -----------------------------------------------------------------------
class Live {
public:
    explicit Live(const Config& c = Config::From()) : config_(c) {}

    // The calc thread, each frame, before the HUD site's step. (`in.item_user` may be left out: the last ItemUser.)
    void ItemUser(int seat) { item_user_ = seat; }
    void Step(In in) {
        if (in.item_user == 0) in.item_user = item_user_;
        owners_.Step(in);
    }

    // The calc thread (the HUD site's fit_of, only while split): this canvas's fit, when this file has a say.
    std::optional<Fit> FitFor(std::uint64_t vtable, const CoopLocalLayout::Rect* views, int count, int whole_w, int whole_h,
                              CoopLocalHud::FitMode mode, bool hidden = false, bool anchors = true) {
        const int i = IndexOf(vtable);
        if (i < 0) return std::nullopt;
        const Decision d = Decide(config_, owners_, vtable, hidden);
        const auto fit = CoopLocalRoute::FitFor(d, vtable, views, count, whole_w, whole_h, mode, anchors);
        Decision told = d;
        if (!fit) told = {};
        else if (d.kind == Decision::Kind::seat && (d.seat < 0 || d.seat >= count)) told.seat = 0;
        Tell(i, told);
        return fit;
    }

    // (rc2hud-10-d, coop_local_route_latch.h) The calc thread, from the HUD site's fit_of just before FitFor: screen
    // `vtable`'s base fields now (none: not read). A screen routed to its owner keeps the owner it came up with while it
    // is up. True when this screen is latched at all (so the caller knows the read is wanted).
    static bool Latches(const Config& c, int i) {
        if (i < 0 || i >= kCount || !c.on) return false;
        const Element& e = kElements[static_cast<std::size_t>(i)];
        return c.of[static_cast<std::size_t>(i)].where == Where::owner &&
               (e.rule == Rule::item_user || e.rule == Rule::event_starter) &&
               CoopLocalRouteLatch::Effective(c.latch, c.latch_of[static_cast<std::size_t>(i)]) != CoopLocalRouteLatch::Mode::off;
    }
    bool Latches(std::uint64_t vtable) const { return Latches(config_, IndexOf(vtable)); }
    void Latch(std::uint64_t vtable, const std::optional<CoopLocalRouteLatch::Base>& base, std::int64_t now_ms) {
        namespace L = CoopLocalRouteLatch;
        const int i = IndexOf(vtable);
        if (i < 0) return;
        const std::size_t k = static_cast<std::size_t>(i);
        if (!Latches(config_, i)) {
            owners_.Hold(i, -1);
            return;
        }
        const Element& e = kElements[k];
        std::optional<bool> up;
        if (base) up = L::UpOf(*base, config_.latch.up);
        const L::Result r = latch_[k].Ask(up, owners_.Of(e.rule), owners_.InPlayMask(), now_ms, config_.latch, config_.latch_of[k]);
        owners_.Hold(i, r.hold ? r.seat : -1);
        if (r.ev != L::kNone) TellLatch(i, r, base);
    }
    // The calc thread, each frame: a screen the route was not asked for in the gap lets go.
    void Expire(std::int64_t now_ms) {
        for (int i = 0; i < kCount; i++)
            if (latch_[static_cast<std::size_t>(i)].Expire(now_ms, config_.latch)) {
                owners_.Hold(i, -1);
                SayLatch(i, "not placed for a while (a whole picture or a carousel): let go, taken again from the owner of then");
            }
    }
    const CoopLocalRouteLatch::Latch& LatchOf(int i) const { return latch_[static_cast<std::size_t>(i)]; }
    static constexpr int kLatchLinesPerScreen = 24;

    // The canvas thread (the HUD site): a canvas of screen `vtable` was set up.
    void NoteCanvas(std::uint64_t vtable) {
        const int i = IndexOf(vtable);
        if (i >= 0) seen_.fetch_or(1u << i, std::memory_order_relaxed);
    }

    // The calc thread: the log lines since the last call (each screen's canvas seen for the first time; each change of
    // where a screen goes, kLinesPerScreen at most per screen).
    std::vector<std::string> Lines() {
        const std::uint32_t seen = seen_.load(std::memory_order_relaxed);
        for (int i = 0; i < kCount; i++) {
            if ((seen & (1u << i)) == 0 || (seen_said_ & (1u << i)) != 0) continue;
            seen_said_ |= 1u << i;
            const Element& e = kElements[static_cast<std::size_t>(i)];
            char line[240];
            std::snprintf(line, sizeof line, "route: the game's %s (%s, screen vtable %#llx) has a HUD canvas: it can be placed (%s)",
                          e.layout, e.what, static_cast<unsigned long long>(e.vtable),
                          SettingName(config_.of[static_cast<std::size_t>(i)], e).c_str());
            lines_.push_back(line);
        }
        std::vector<std::string> out;
        out.swap(lines_);
        return out;
    }

    const Config& TheConfig() const { return config_; }
    const Owners& TheOwners() const { return owners_; }
    static constexpr int kLinesPerScreen = 12;

    static std::string SettingName(const Setting& s, const Element& e) {
        if (e.rule == Rule::drawn)
            return s.where == Where::off ? "switch 0: as before" : "hidden while the module draws each player's own";
        std::string n;
        switch (s.where) {
        case Where::off: return "switch 0: as before";
        case Where::p1: n = "player 1's view"; break;
        case Where::p2: n = "player 2's view"; break;
        case Where::whole: return "the whole picture";
        case Where::owner: n = std::string("the view of ") + NameOf(e.rule); break;
        }
        return n + ", " + (s.shape == Shape::stretch ? "stretched over it" : NameOf(e.at));
    }

private:
    // (rc2hud-10-d) the latch's log lines, kLatchLinesPerScreen at most per screen
    void SayLatch(int i, const std::string& what) {
        const std::size_t k = static_cast<std::size_t>(i);
        if (latch_said_[k] >= kLatchLinesPerScreen) return;
        latch_said_[k]++;
        const Element& e = kElements[k];
        lines_.push_back(std::string("route latch: the game's ") + e.layout + " (" + e.what + ") " + what + "; switch " +
                         CoopLocalRouteLatch::SwitchOf(e.key));
    }
    void TellLatch(int i, const CoopLocalRouteLatch::Result& r, const std::optional<CoopLocalRouteLatch::Base>& base) {
        namespace L = CoopLocalRouteLatch;
        const std::size_t k = static_cast<std::size_t>(i);
        const bool probe = L::Effective(config_.latch, config_.latch_of[k]) == L::Mode::probe;
        const std::string tail = probe ? " (probe: worked out, NOT used: the owner of each frame decides)" : "";
        const auto who = [](int s) { return "player " + std::to_string(s + 1); };
        char b[120] = "";
        if (base)
            std::snprintf(b, sizeof b, "state %u, state b %u, enabled %u, hold %u, flags %#x, drawn %s", base->state,
                          base->state_b, base->enabled, base->hold, base->flags, L::GameDraws(*base) ? "yes" : "no");
        const double s = static_cast<double>(r.up_ms) / 1000.0;
        char t[48];
        std::snprintf(t, sizeof t, "%.2f s", s);
        if (r.ev & L::kGap) SayLatch(i, "was not placed for longer than the gap while up: taken again from the owner of now" + tail);
        if (r.ev & L::kUnread) SayLatch(i, "cannot be read (its screen is gone or another object): the owner of each frame, as before" + tail);
        if (r.ev & L::kOpened) SayLatch(i, std::string("is up (") + b + "): its owner now is " + who(r.seat) + ", held after the settle" + tail);
        if (r.ev & L::kHeld) SayLatch(i, "held in " + who(r.held_seat) + "'s half while it is up (" + NameOf(kElements[k].rule) + ")" + tail);
        if (r.ev & L::kKept)
            SayLatch(i, "stays in " + who(r.held_seat) + "'s half while it is up; the owner is now " +
                     who(owners_.Of(kElements[k].rule)) +
                     " (without the latch it would jump), " + std::to_string(r.kept) + " so far this time" + tail);
        if (r.ev & L::kLeft) SayLatch(i, "its held player left: follows the owner again until it is down" + tail);
        if (r.ev & L::kTooLong)
            SayLatch(i, std::string("up for longer than its cap (") + t + "; LICHII_COOP_LOCAL_UIROUTE_LATCH_MOST_" + kElements[k].key +
                     "): follows the owner again until it is down" + tail);
        if (r.ev & L::kClosed)
            SayLatch(i, std::string("is down (") + b + ") after " + t + (r.held_seat >= 0 ? ", held in " + who(r.held_seat) + "'s half" : ", never held (shorter than the settle)") +
                     ", " + std::to_string(r.kept) + " owner change(s) kept out" + tail);
    }
    void Tell(int i, const Decision& d) {
        const std::size_t k = static_cast<std::size_t>(i);
        if (have_[k] && told_[k] == d) return;
        have_[k] = true, told_[k] = d;
        if (count_[k] >= kLinesPerScreen) return;
        count_[k]++;
        const Element& e = kElements[k];
        std::string where;
        switch (d.kind) {
        case Decision::Kind::none: where = "left to the older rules (player 1's half)"; break;
        case Decision::Kind::hidden: where = "HIDDEN: each player's own is drawn by the module in their half"; break;
        case Decision::Kind::whole: where = "at the game's own place in the whole picture"; break;
        case Decision::Kind::seat:
            where = "in player " + std::to_string(d.seat + 1) + "'s half, " +
                    (d.shape == Shape::stretch ? "stretched over it" : NameOf(e.at));
            if (config_.of[k].where == Where::owner) where += std::string(" (") + NameOf(e.rule) + ")";
            break;
        }
        lines_.push_back(std::string("route: the game's ") + e.layout + " (" + e.what + ") " + where + "; switch " + SwitchOf(e.key));
    }

    Config config_;
    Owners owners_;
    std::array<CoopLocalRouteLatch::Latch, kElements.size()> latch_{};   // (rc2hud-10-d)
    std::array<int, kElements.size()> latch_said_{};
    int item_user_ = 0;
    std::atomic<std::uint32_t> seen_{0};
    std::uint32_t seen_said_ = 0;
    std::array<Decision, kElements.size()> told_{};
    std::array<bool, kElements.size()> have_{};
    std::array<int, kElements.size()> count_{};
    std::vector<std::string> lines_;
};
inline Live& The() {
    static Live live;
    return live;
}

}  // namespace CoopLocalRoute
