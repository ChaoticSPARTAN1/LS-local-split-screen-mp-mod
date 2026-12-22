// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the split-architecture rows of the Local co-op page, their saved settings, the environment over
// them and a live file over both (Coop/plans/split-architecture/03-plan-final.md section 9;
// Coop/plans/SPLIT-CONTRACT.md sections 2, 5 and 8). Credit: ChaoticSPARTAN1.
//
// ChaoticSPARTAN1's decisions of 2026-11-17, each one switch to change back:
//   - One screen is DEFERRED: the row "View" is NOT shown and `local_view` is not written (kShowViewRow = false).
//     The environment and live-file values stay for test rounds.
//   - No quick button pair for the view: changes are made in the menu only (nothing is built for it).
//   - "Split mode" defaults to Automatic, which picks Full rate only where this machine measurably runs it and
//     falls back at run time (CoopLocalViewMgr::AutoRoute), with a note on screen at every change.
// The row "Upscaler in split" (FSR 4 / Smooth), its saved key `split_upscaler` and its environment name are the
// FSR 4 stream's. This file only takes that row's value into Wants::upscaler and adds the route's part to the
// drop notice.
// Saved in the same file as local_coop / local_split / local_hearts (coop-options.ini). Plain logic.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "coop_local_join.h"
#include "coop_local_native.h"
#include "coop_local_viewmgr.h"

namespace CoopLocalScreenOptions {

using CoopLocalViewMgr::Route;
using CoopLocalViewMgr::Upscaler;
using CoopLocalViewMgr::Wants;

// Saved keys (word rules as the existing keys: case, spaces, '-' and '_' do not count):
//   local_split_mode = auto | full | compat   default auto     row "Split mode": Automatic / Full rate /
//                                                               Compatibility (shown from phase 3 on)
//   local_split_auto = full | compat          absent = compat  what the measuring rounds found this machine can run
//                                                               (Automatic's stored pass; never a row)
//   local_view = split | one                  default split    row "View" (reserved; not written while deferred)
//   (existing, unchanged: local_split = side | stacked         row "Screen": Side by side / Top and bottom)
//   (the FSR 4 stream's:  split_upscaler = fsr4 | smooth       row "Upscaler in split")
inline constexpr bool kShowViewRow = false;   // One screen deferred: flip to true to show the row (design kept)
inline constexpr bool kShowModeRow = false;   // "Split mode" is shown from phase 3 on (plan 9.1)

struct Saved {
    bool split = true;
    Wants::Mode mode = Wants::Mode::Auto;
    bool auto_full = false;         // local_split_auto = full: this machine has a stored pass for Full rate
    bool operator==(const Saved&) const = default;
};

inline std::optional<bool> ViewWord(std::string_view s) {
    const std::string w = CoopLocalJoin::detail::Low(s);
    if (w == "split" || w == "splitscreen") return true;
    if (w == "one" || w == "onescreen") return false;
    return std::nullopt;
}
// The saved words and the environment's (LICHII_COOP_LOCAL_ROUTE=auto|native|alt|poc). "poc" is for tests only and
// never shown in the menu.
inline std::optional<Wants::Mode> ModeWord(std::string_view s) {
    const std::string w = CoopLocalJoin::detail::Low(s);
    if (w == "auto" || w == "automatic") return Wants::Mode::Auto;
    if (w == "full" || w == "fullrate" || w == "native") return Wants::Mode::Full;
    if (w == "compat" || w == "compatibility" || w == "alt") return Wants::Mode::Compat;
    if (w == "poc") return Wants::Mode::Poc;
    return std::nullopt;
}
inline const char* Word(Wants::Mode m) {
    switch (m) {
    case Wants::Mode::Full: return "full";
    case Wants::Mode::Compat: return "compat";
    case Wants::Mode::Poc: return "poc";
    default: return "auto";
    }
}
inline std::optional<bool> OnWord(std::string_view s) { return CoopLocalJoin::OnWord(s); }

// The saved values from the settings file's text (`key = value` lines; unknown words leave the default).
inline Saved ParseSaved(std::string_view text) {
    Saved s;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        const std::string_view line = text.substr(at, end - at);
        at = end + 1;
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string key = CoopLocalJoin::detail::Low(line.substr(0, eq));
        std::string_view val = line.substr(eq + 1);
        while (!val.empty() && (val.back() == '\r' || val.back() == ' ')) val.remove_suffix(1);
        if (key == "localsplitmode") {
            if (const auto m = ModeWord(val); m && *m != Wants::Mode::Poc) s.mode = *m;
        } else if (key == "localsplitauto") {
            s.auto_full = CoopLocalJoin::detail::Low(val) == "full";
        } else if (key == "localview") {
            if (const auto v = ViewWord(val)) s.split = *v;
        }
    }
    return s;
}
// The lines the writer adds (the default mode writes no line; local_view is not written while the row is deferred).
inline std::string Text(const Saved& s) {
    std::string out;
    if (s.mode != Wants::Mode::Auto && s.mode != Wants::Mode::Poc) out += std::string("local_split_mode = ") + Word(s.mode) + "\n";
    if (s.auto_full) out += "local_split_auto = full\n";
    if (kShowViewRow && !s.split) out += "local_view = one\n";
    return out;
}

// The environment over the saved values (read once at start). As the page's existing rule: a value set here counts
// over the row and the row is shown fixed with a note.
//   LICHII_COOP_LOCAL_VIEW, LICHII_COOP_LOCAL_ROUTE (auto|native|alt|poc), LICHII_COOP_LOCAL_SPLIT (existing),
//   LICHII_COOP_LOCAL_TWIN=1 (test).
struct Env {
    std::optional<bool> split;
    std::optional<Wants::Mode> mode;
    std::optional<CoopLocalLayout::Split> layout;
    bool twin = false;
    static Env FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return static_cast<const char*>(std::getenv(n));
    }) {
        Env e;
        if (const char* v = get("LICHII_COOP_LOCAL_VIEW")) e.split = ViewWord(v);
        if (const char* v = get("LICHII_COOP_LOCAL_ROUTE")) e.mode = ModeWord(v);
        if (const char* v = get("LICHII_COOP_LOCAL_SPLIT")) e.layout = CoopLocalJoin::SplitWord(v);
        if (const char* v = get("LICHII_COOP_LOCAL_TWIN")) e.twin = std::string_view(v) == "1";
        return e;
    }
};

// The live file over both (LICHII_COOP_LOCAL_LIVE_FILE; keys view=, route=, layout=, twin=), read at most once a
// second on the calc thread. For one-launch A/B in test rounds.
struct LiveValues {
    std::optional<bool> split;
    std::optional<Wants::Mode> mode;
    std::optional<CoopLocalLayout::Split> layout;
    std::optional<bool> twin;
    bool operator==(const LiveValues&) const = default;
};
// Unknown keys and bad values are skipped.
inline LiveValues ParseLive(const std::string& text) {
    LiveValues v;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), val = line.substr(eq + 1);
        if (key == "view") {
            if (const auto w = ViewWord(val)) v.split = w;
        } else if (key == "route") {
            if (const auto w = ModeWord(val)) v.mode = w;
        } else if (key == "layout") {
            if (const auto w = CoopLocalJoin::SplitWord(val)) v.layout = w;
        } else if (key == "twin") {
            if (const auto w = OnWord(val)) v.twin = w;
        }
    }
    return v;
}

// What the manager gets: live over env over saved; `upscaler` is the FSR 4 stream's row value as it resolved it.
inline Wants Resolve(const CoopLocalJoin::Settings& join, const Saved& saved, const Env& env, const LiveValues& live,
                     Upscaler upscaler) {
    Wants w;
    w.split = live.split ? *live.split : env.split ? *env.split : (kShowViewRow ? saved.split : true);
    w.mode = live.mode ? *live.mode : env.mode ? *env.mode : saved.mode;
    w.layout = live.layout ? *live.layout : env.layout ? *env.layout : join.split;
    w.twin = live.twin ? *live.twin : env.twin;
    w.upscaler = upscaler;
    return w;
}
// Whether the mode was forced from outside the page (the row is then shown fixed).
inline bool ModeFixed(const Env& env, const LiveValues& live) { return env.mode.has_value() || live.mode.has_value(); }

// ---- the Local co-op page's rows ----------------------------------------------------------------------------------
// Order on the page: Local co-op (existing), Screen (existing), View, Upscaler in split (FSR 4 stream), Split mode,
// Frame generation (a note line), Hearts (existing), Player 2 (existing).
enum class RowId : std::uint8_t { View, Mode, FrameGeneration };
struct Row {
    RowId id{};
    std::string label;
    std::vector<std::string> values;
    int chosen = 0;
    std::string shown;                 // what the row shows now ("Automatic (now: Full rate)")
    bool fixed = false;                // set by the environment or the live file: shown, not changeable
    bool enabled = true;
    bool full_possible = true;         // Mode row: "Full rate" can be chosen
    bool try_again = false;            // Mode row: a press clears the strike / demotion ("try Full rate again")
    std::string note;                  // the help line under the row
};

// What runs now, for the Split mode row's note and the drop notice.
struct Now {
    Route route = Route::None;
    CoopLocalNative::Why native_why = CoopLocalNative::Why::no_boot_flag;
    bool upscaler_dropped = false;     // FSR 4 is asked but not running (the FSR 4 stream's answer)
    std::string upscaler_why;          // its reason text ("getting ready", "video memory", ...)
    bool whole_by_game = false;        // report.whole_game: cutscenes use the game's own upscaling
};

inline const char* ModeLabel(Wants::Mode m) {
    switch (m) {
    case Wants::Mode::Full: return "Full rate";
    case Wants::Mode::Compat: return "Compatibility";
    case Wants::Mode::Poc: return "Compatibility (test)";
    default: return "Automatic";
    }
}
inline int ModeIndex(Wants::Mode m) { return m == Wants::Mode::Full ? 1 : m == Wants::Mode::Compat || m == Wants::Mode::Poc ? 2 : 0; }

// The rows this stream adds. The View row only with kShowViewRow; the Mode row only with kShowModeRow or `all`
// (tests); the Frame generation note always.
inline std::vector<Row> Rows(const CoopLocalJoin::Settings& join, const Saved& saved, const Env& env, const Now& now,
                             bool all = false) {
    (void)join;
    std::vector<Row> rows;
    if (kShowViewRow || all) {
        Row r;
        r.id = RowId::View;
        r.label = "View";
        r.values = {"Split screen", "One screen"};
        const bool split = env.split ? *env.split : saved.split;
        r.chosen = split ? 0 : 1;
        r.shown = r.values[static_cast<std::size_t>(r.chosen)];
        r.fixed = env.split.has_value();
        r.note = r.fixed ? "Set when the game was started (LICHII_COOP_LOCAL_VIEW): it counts over this row."
                         : "Split screen: each player has their own view. One screen: both players share player 1's view.";
        rows.push_back(r);
    }
    if (kShowModeRow || all) {
        Row r;
        r.id = RowId::Mode;
        r.label = "Split mode";
        r.values = {"Automatic", "Full rate", "Compatibility"};
        const Wants::Mode mode = env.mode ? *env.mode : saved.mode;
        r.chosen = ModeIndex(mode);
        r.fixed = env.mode.has_value();
        r.full_possible = now.native_why == CoopLocalNative::Why::ok;
        r.try_again = now.native_why == CoopLocalNative::Why::strike || now.native_why == CoopLocalNative::Why::demoted;
        const bool full_now = now.route == Route::Native;
        r.shown = r.values[static_cast<std::size_t>(r.chosen)];
        if (mode == Wants::Mode::Auto) r.shown += full_now ? " (now: Full rate)" : " (now: Compatibility)";
        else if (mode == Wants::Mode::Full && !full_now && now.route != Route::None) r.shown += " (now: Compatibility)";
        if (r.fixed) {
            r.note = "Set when the game was started (LICHII_COOP_LOCAL_ROUTE): it counts over this row.";
        } else {
            r.note = "Automatic: the mode this machine can run; it changes by itself when the frame rate drops and "
                     "says so on screen. Full rate: both views are drawn every frame. Compatibility: the views are "
                     "drawn in turn.";
            if (!r.full_possible) {
                r.note += std::string(" Full rate is not possible now: ") + CoopLocalNative::Text(now.native_why) + ".";
                if (r.try_again) r.note += " Choose Full rate to try it again.";
            }
        }
        rows.push_back(r);
    }
    Row fg;
    fg.id = RowId::FrameGeneration;
    fg.label = "Frame generation";
    fg.enabled = false;
    fg.shown = "Off in split screen";
    fg.note = "Off in split screen. Your setting comes back when player 2 leaves.";
    if (kShowViewRow) fg.note = "Off in split screen. Your setting comes back with One screen or when player 2 leaves.";
    if (now.whole_by_game) fg.note += " With two players, cutscenes, pause and menus use the game's own upscaling.";
    rows.push_back(fg);
    return rows;
}

// A press on a row (delta -1 / +1): the new saved values. Applied by the page; the manager sees them on the next
// calc frame. View, Screen and Split mode take effect when the menu closes (the plan is Whole while it is open).
// On Mode, a press that lands on Full rate while `native_why` is strike or demoted sets *forgive ("try Full rate
// again": the caller then calls CoopLocalNative::Driver::Forgive and AutoRoute::Forgive).
inline Saved Change(const Saved& saved, RowId row, int delta, CoopLocalNative::Why native_why = CoopLocalNative::Why::ok,
                    bool* forgive = nullptr) {
    Saved s = saved;
    if (forgive != nullptr) *forgive = false;
    if (delta == 0) return s;
    switch (row) {
    case RowId::View:
        if (kShowViewRow) s.split = !s.split;
        break;
    case RowId::Mode: {
        static constexpr Wants::Mode order[3] = {Wants::Mode::Auto, Wants::Mode::Full, Wants::Mode::Compat};
        const int at = ModeIndex(s.mode);
        s.mode = order[((at + (delta > 0 ? 1 : -1)) % 3 + 3) % 3];
        if (s.mode == Wants::Mode::Full && forgive != nullptr)
            *forgive = native_why == CoopLocalNative::Why::strike || native_why == CoopLocalNative::Why::demoted;
        break;
    }
    case RowId::FrameGeneration:
        break;
    }
    return s;
}

// ---- notices on screen ---------------------------------------------------------------------------------------------
// Automatic's own two lines, raised each time it changes the route at run time.
inline const char* AutoNotice(bool to_full) {
    return to_full ? "Split screen: Full rate again" : "Split screen: Compatibility mode (keeping the frame rate up)";
}

// Automatic's choice of Compatibility with no change of route to say it by (the machine has no stored pass, or
// Full rate is not possible on this build of the game): said once, so the choice is never silent.
// "Split screen: Automatic chose Compatibility mode (<reason>)".
inline std::string AutoChoiceNotice(CoopLocalNative::Why native_why, bool stored_pass, bool auto_on) {
    const char* why = native_why != CoopLocalNative::Why::ok ? CoopLocalNative::Text(native_why)
                      : !auto_on ? "Full rate is switched off for this start"
                      : !stored_pass ? "Full rate is not measured on this machine yet"
                      : "Full rate is not running yet";
    return std::string("Split screen: Automatic chose Compatibility mode (") + why + ")";
}

// When that line is due. One "Automatic period" runs from the first split look with Automatic chosen (the session's
// first, or the first after the mode was changed to Automatic) until the mode is something else. In a period the
// line is due once, after Compatibility ran for kSettleSeconds of split play (Full rate may take its first frames
// to come up); a period that saw Full rate never gets it (AutoNotice says every change from there).
// Look() only reads the clock it is given; the caller calls Said() when it really raised the line (another
// notice in the same frame goes first, and the line then comes with the next look).
class AutoChoice {
public:
    static constexpr float kSettleSeconds = 2.0f;
    std::string Look(const Wants& wants, const Now& now, bool stored_pass, bool auto_on, float dt) {
        if (wants.mode != Wants::Mode::Auto) {
            Reset();
            return {};
        }
        if (done_) return {};
        if (now.route == Route::Native) {
            done_ = true;
            return {};
        }
        if (now.route == Route::None) {   // (no split at all: DropNotice's line, not this one)
            compat_s_ = 0.0f;
            return {};
        }
        compat_s_ += dt == dt && dt > 0.0f ? (dt < 1.0f ? dt : 1.0f) : 0.0f;
        if (compat_s_ < kSettleSeconds) return {};
        return AutoChoiceNotice(now.native_why, stored_pass, auto_on);
    }
    void Said() { done_ = true; }
    bool Done() const { return done_; }
    void Reset() { *this = AutoChoice{}; }

private:
    float compat_s_ = 0.0f;
    bool done_ = false;
};

// The one-line notice raised when a session drops below what the rows ask:
// "Split screen is not possible right now (<reason>)" / "Split screen: Compatibility mode (<reason>)" /
// "Split screen: FSR 4 is off for now (<reason>)".
// Post: returns the text once per drop (not once per frame) and "" otherwise; a drop counts again only after the
// state recovered. Pure apart from `last`. Automatic's performance fallback is NOT a drop here (AutoNotice says it).
inline std::string DropNotice(const Wants& wants, const Now& now, Now* last) {
    const auto no_split = [](const Now& n) { return n.route == Route::None; };
    const auto compat = [&wants](const Now& n) {
        return wants.mode == Wants::Mode::Full && (n.route == Route::Alt || n.route == Route::Poc);
    };
    const auto no_fsr4 = [&wants](const Now& n) { return wants.upscaler == Upscaler::Fsr4 && n.upscaler_dropped; };
    std::string text;
    const Now before = last != nullptr ? *last : Now{};
    const bool first = last == nullptr;
    if (no_split(now) && (first || !no_split(before)))
        text = std::string("Split screen is not possible right now (") + CoopLocalNative::Text(now.native_why) + ")";
    else if (!no_split(now) && compat(now) && (first || !compat(before) || no_split(before)))
        text = std::string("Split screen: Compatibility mode (") + CoopLocalNative::Text(now.native_why) + ")";
    else if (!no_split(now) && no_fsr4(now) && (first || !no_fsr4(before)))
        text = "Split screen: FSR 4 is off for now (" + (now.upscaler_why.empty() ? std::string("getting ready") : now.upscaler_why) + ")";
    if (last != nullptr) *last = now;
    return text;
}

// A line shown for a while (player 2's HUD overlay; 5 s). Calc thread writes, the draw reads through Text().
class Notice {
public:
    static constexpr double kSeconds = 5.0;
    void Raise(std::string text, double now_s) {
        if (text.empty()) return;
        text_ = std::move(text), until_s_ = now_s + kSeconds, raised_++;
    }
    // The line to show at `now_s` ("" when none).
    const std::string& Text(double now_s) const {
        static const std::string none;
        return now_s < until_s_ ? text_ : none;
    }
    std::uint64_t Raised() const { return raised_; }

private:
    std::string text_;
    double until_s_ = -1.0;
    std::uint64_t raised_ = 0;
};

}  // namespace CoopLocalScreenOptions
