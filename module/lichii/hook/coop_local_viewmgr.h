// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the view manager (Coop/plans/split-architecture/03-plan-final.md sections 3, 5.4, 8, 9, 13;
// Coop/plans/SPLIT-CONTRACT.md version 4.1, sections 2 and 5). Credit: ChaoticSPARTAN1.
//
// The ONE writer of "what is on the screen". Each calc frame it turns the player's options, the game's signals and
// the routes' health into a Plan. Everything else (the native driver, the camera feed, the renderer through
// hos_coop_local_view_state) only reads the Plan.
//
// Two rules the reviews asked for:
// 1. A view build LATCHES the plan once (CoopLocalCamFeed::AnswerGameplay / AnswerOther -> BuildNote). The ratio
//    hook and the uniform fill of that build use the note. Nothing after the build reads Latest() for that build.
// 2. After an EVENT (cutscene, talk, door, load) a change into Split passes through one ENTERING frame on the
//    stamped alternate-frame route: the build is player 2's, with the cut bit, while the HUD and divider are still
//    whole. After a paused moment (pause, item wheel) nothing was cut and there is no Entering frame.
//
// "Automatic" (ChaoticSPARTAN1, 2026-11-17: the default split mode is whatever this machine can actually run; it falls back
// at run time, with hysteresis, and says so on screen) is AutoRoute below.
//
// Plain logic, no game or emulator code: tests/lichii/local_viewmgr_test.cpp, local_automatic_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <vector>

#include "coop_local_layout.h"
#include "coop_local_signals.h"

namespace CoopLocalViewMgr {

inline constexpr int kViews = 2;

enum class Screen : std::uint8_t { Whole = 0, Split = 1 };                    // (values = HOS_COOP_SCREEN_*)
enum class Route : std::uint8_t { None = 0, Native = 1, Alt = 2, Poc = 3 };   // (values = HOS_COOP_ROUTE_*)
enum class Upscaler : std::uint8_t { Fsr4 = 0, Smooth = 1 };                  // (values = HOS_COOP_VIEW_UPSCALER_*)
// Where a change into Split is.
enum class Phase : std::uint8_t {
    Steady,       // whole or split, nothing in flight
    Entering      // stamped alternate frames only: this frame's build is player 2's, with the cut bit; HUD still whole
};

inline const char* Text(Route r) {
    switch (r) {
    case Route::Native: return "native";
    case Route::Alt: return "alt";
    case Route::Poc: return "poc";
    default: return "none";
    }
}

// What the player asked for (the Local co-op page / saved settings / env / live file: coop_local_screen_options.h).
struct Wants {
    bool split = true;              // "View": Split screen (true) or One screen. One screen is DEFERRED by ChaoticSPARTAN1: no
                                    // row is shown and the value is always true for the player. The field and the
                                    // live-file key `view=` stay for test rounds (whole / split at one pose).
    CoopLocalLayout::Split layout = CoopLocalLayout::Split::Side;   // row "Screen" (existing)
    enum class Mode : std::uint8_t { Auto, Full, Compat, Poc } mode = Mode::Auto;   // row "Split mode"
    Upscaler upscaler = Upscaler::Smooth;   // row "Upscaler in split" (the FSR 4 stream's row and key)
    bool twin = false;              // test: view 1 answers player 1's pose (gate G-TWIN)
    bool operator==(const Wants&) const = default;
};

// What each route can do right now.
struct Health {
    bool native_capable = false;    // CoopLocalNative::Driver::Capable(): probe ok for the CURRENT renderer, armed
    bool native_demoted = false;    // watchdog, or the launcher's strike file: not this start
    bool auto_full = false;         // AutoRoute::Step's answer this frame (only read when wants.mode == Auto)
    bool stamping = false;          // the FSR 4 stream's stamp code says builds may be stamped now (its handshake)
    bool poc = false;               // the renderer keeps squeezed halves (RX_VK_SPLIT_POC=1)
    bool smooth_alt = false;        // (smooth-flicker) Smooth too is drawn by the stamped alternate route when it can
                                    // be: LICHII_COOP_LOCAL_SMOOTH_ROUTE (coop_local_smooth_route.h); "poc": as before
    bool research_native = false;   // phase 1 only: a module build with no stamp code shows layer 1 without view
                                    // codes (round N1c: "no view codes yet"). Set only when no stamp seam exists
                                    // and the mode was forced to Full by the environment or the live file
};

// Why the plan is what it is (for the log and the Local co-op page).
enum class Reason : std::uint8_t {
    split,              // split as asked
    one_screen,         // the test switch view=one (One screen is deferred)
    moment,             // a whole-picture moment (Plan::moment says which)
    no_route,           // nothing can split here
    debounce,           // too many flips, or too soon after the last one: held whole
    not_ready,          // output size unknown, or player 2 not in play
    changing            // one whole frame between native and the alternate routes, or before a new layout
};
inline const char* Text(Reason r) {
    switch (r) {
    case Reason::split: return "split";
    case Reason::one_screen: return "one screen (test switch)";
    case Reason::moment: return "a whole-picture moment";
    case Reason::no_route: return "no route can split";
    case Reason::debounce: return "held whole (debounce)";
    case Reason::not_ready: return "not ready";
    case Reason::changing: return "changing route or layout";
    }
    return "?";
}

// The plan of one calc frame. Trivially copyable: published through a seqlock.
struct Plan {
    std::uint32_t generation = 0;   // +1 whenever any other field but `cut` changes
    Screen screen = Screen::Whole;
    Phase phase = Phase::Steady;
    Route route = Route::None;      // the route a split uses now (kept while Whole, so a return does not re-decide)
    bool stamped = false;           // builds of this plan are unsqueezed and coded (false: squeezed, today's path).
                                    // The plan's wish: the BuildNote carries what the build really got
    bool stacked = false;
    int views = 1;                  // 1 (Whole) or 2
    std::array<CoopLocalLayout::Rect, kViews> rect{};   // pixels in the picture; rect[0] = whole when views == 1
    int out_w = 0, out_h = 0;
    Reason reason = Reason::not_ready;
    CoopLocalMoments::Why moment = CoopLocalMoments::Why::no_link;
    bool seated = false;            // a second local player is seated (HosCoopViewState::seated)
    bool split_view = true;         // the row "View" is Split screen (HosCoopViewState::split_view; always true
                                    // for the player while One screen is deferred)
    bool may_split = false;         // a split could start in this session (HosCoopViewState::may_split)
    bool hud_split = false;         // what HUD fit and the divider follow: Split && phase == Steady
    bool cut = false;               // set on the first Split frames after an EVENT or LOAD moment: both players' next
                                    // builds carry the cut bit and player 2's camera resets behind player 2. Never
                                    // set after a paused moment: the renderer may then keep each view's history
    bool twin = false;
};

// Whether two plans differ in anything but `generation` and `cut`.
inline bool SameButCut(Plan a, Plan b) {
    a.generation = b.generation = 0;
    a.cut = b.cut = false;
    return a.screen == b.screen && a.phase == b.phase && a.route == b.route && a.stamped == b.stamped &&
           a.stacked == b.stacked && a.views == b.views && a.rect == b.rect && a.out_w == b.out_w && a.out_h == b.out_h &&
           a.reason == b.reason && a.moment == b.moment && a.seated == b.seated && a.split_view == b.split_view &&
           a.may_split == b.may_split && a.hud_split == b.hud_split && a.twin == b.twin;
}

// ---- "Automatic" -------------------------------------------------------------------------------------------------
// Mode::Auto resolves to Full rate (Native) only while AutoRoute says so; otherwise to Compatibility (Alt / Poc).
// All numbers are constants here so they are easy to change (plan 9.5 point 7; tuned with the phase 1 and 3 rounds).
class AutoRoute {
public:
    // The pass line (per player, measured on the route that is running; plan 9.5 point 2, 11.1 and gate G1):
    static constexpr float kMinFps = 30.0f;          // median pictures per second over the window
    static constexpr float kMinFpsLow = 25.0f;       // 5th percentile over the window
    static constexpr float kMaxFrameMsSpread = 12.0f;   // frame-time stability: 95th minus 50th percentile, ms
    // Video memory (plan 9.5 as amended on 2026-11-19; the earlier "300 MB under the ceiling" is gone, because
    // today's split already fills the driver's allowance): Full rate is under the line while the renderer's usage is
    // over the allowance by more than Compatibility was seen to be in this session, plus this margin.
    static constexpr int kVramOverMb = 0;
    // Input lag has no run-time meter: it is part of the STORED pass, measured in the phase 1 / 3 rounds.
    // Hysteresis:
    static constexpr float kWindowSeconds = 5.0f;    // the sliding window the numbers are taken over
    static constexpr float kDropSeconds = 10.0f;     // below the line this long (gameplay frames only) -> fall
    static constexpr float kHoldSeconds = 120.0f;    // after a fall: Compatibility at least this long
    static constexpr float kRiseMargin = 1.15f;      // a return needs the estimate at kMinFps * margin ...
    static constexpr float kRiseSeconds = 30.0f;     // ... for this long
    static constexpr int kMaxSwitches = 3;           // falls per session; after the last one it stays on
                                                     // Compatibility until the session ends or the player picks
                                                     // Full rate by hand

    struct Sample {                 // one calc frame's facts (gameplay frames only; whole moments are skipped)
        float dt = 0;               // seconds since the last picture
        int vram_used_mb = -1, vram_budget_mb = -1;   // from the renderer's report; -1: unknown (not counted)
        bool native_running = false;
    };
    // The window's numbers (for the log and the tests).
    struct Numbers {
        bool full = false;          // the window covers kWindowSeconds
        float fps = 0, fps_low = 0, spread_ms = 0;
    };

    // `stored_pass`: this machine passed the phase 1 / 3 line on native, written by the test rounds into the saved
    // settings as `local_split_auto = full | compat` (absent = compat: Automatic never picks Full rate on a machine
    // nobody measured).
    // `test_low_seconds` > 0: the forced drop of scenario T8 (LICHII_COOP_LOCAL_AUTO_TEST=low,<seconds>): the first
    // that many seconds of native play in the session count as under the line, whatever was measured.
    // Returns true while Automatic wants Full rate. `changed` is set on the one frame the answer changes; the
    // caller raises the on-screen note then and the manager makes the change through one Whole frame.
    bool Step(const Sample& s, bool stored_pass, float test_low_seconds, bool* changed) {
        if (changed != nullptr) *changed = false;
        const auto change = [&](bool to) {
            if (full_ == to) return;
            full_ = to;
            if (changed != nullptr && started_) *changed = true;
        };
        if (!started_) full_ = stored_pass, started_ = true;
        if (!stored_pass) {   // (nobody measured this machine, or it failed: Compatibility, nothing to watch)
            change(false);
            return full_;
        }
        const float dt = std::clamp(s.dt == s.dt ? s.dt : 0.0f, 0.0f, 1.0f);
        if (dt <= 0.0f) return full_;
        if (s.native_running != window_native_) window_.clear(), window_sum_ = 0, window_native_ = s.native_running;
        window_.push_back(dt), window_sum_ += dt;
        while (window_.size() > 1 && window_sum_ - window_.front() >= kWindowSeconds)
            window_sum_ -= window_.front(), window_.pop_front();
        const Numbers n = Now();
        const int over = s.vram_used_mb >= 0 && s.vram_budget_mb > 0 ? s.vram_used_mb - s.vram_budget_mb : 0;
        if (full_) {
            if (!s.native_running) return full_;   // (native is not what runs: nothing to judge it by)
            bool below = false;
            if (test_low_seconds > 0.0f && test_s_ < test_low_seconds) below = true, test_s_ += dt;
            if (n.full) {
                if (n.fps < kMinFps || n.fps_low < kMinFpsLow || n.spread_ms > kMaxFrameMsSpread) below = true;
                else if (!below) native_fps_ = n.fps;   // (the last number native reached while it held the line)
                last_native_fps_ = n.fps;
            }
            if (over > compat_over_mb_ + kVramOverMb) below = true;
            below_s_ = below ? below_s_ + dt : 0.0f;
            if (below_s_ >= kDropSeconds) {
                // (the ratio's native side: what native did in the scene it fell in. A forced drop has no bad
                // number, so the last measured one stands.)
                fall_fps_ = last_native_fps_ > 0.0f ? last_native_fps_ : native_fps_;
                falls_++, below_s_ = 0, hold_s_ = 0, rise_s_ = 0, ratio_ = 0;
                change(false);
            }
            return full_;
        }
        // On Compatibility after a fall (never fallen and not full: the pass was just stored; pick it up at once).
        if (falls_ == 0) {
            change(true);
            return full_;
        }
        hold_s_ += dt;
        compat_over_mb_ = std::max(compat_over_mb_, over);
        if (falls_ >= kMaxSwitches || s.native_running || !n.full) return full_;
        if (ratio_ <= 0.0f) {   // (the first full window after the fall: the same scene, so the two rates compare)
            if (fall_fps_ > 0.0f && n.fps > 0.0f) ratio_ = fall_fps_ / n.fps;
            return full_;
        }
        const float estimate = n.fps * ratio_;
        rise_s_ = hold_s_ >= kHoldSeconds && estimate >= kMinFps * kRiseMargin ? rise_s_ + dt : 0.0f;
        if (rise_s_ >= kRiseSeconds) {
            below_s_ = 0, rise_s_ = 0, window_.clear(), window_sum_ = 0;
            change(true);
        }
        return full_;
    }

    // The player picked Full rate by hand, or "try again": the fall count starts again.
    void Forgive() { falls_ = 0; }
    // The session ended.
    void Reset() { *this = AutoRoute{}; }

    Numbers Now() const {
        Numbers n;
        if (window_.empty() || window_sum_ < kWindowSeconds * 0.9f) return n;
        std::vector<float> v(window_.begin(), window_.end());
        std::sort(v.begin(), v.end());
        const auto at = [&v](double p) { return v[std::min(v.size() - 1, static_cast<std::size_t>(p * static_cast<double>(v.size())))]; };
        const float mid = at(0.5), slow = at(0.95);
        n.full = true;
        n.fps = mid > 0.0f ? 1.0f / mid : 0.0f;
        n.fps_low = slow > 0.0f ? 1.0f / slow : 0.0f;
        n.spread_ms = (slow - mid) * 1000.0f;
        return n;
    }
    int Falls() const { return falls_; }
    bool Full() const { return full_; }
    float Estimate() const { const Numbers n = Now(); return n.full ? n.fps * ratio_ : 0.0f; }

private:
    bool started_ = false, full_ = false, window_native_ = false;
    std::deque<float> window_;
    float window_sum_ = 0;
    float below_s_ = 0, hold_s_ = 0, rise_s_ = 0, test_s_ = 0;
    float native_fps_ = 0, last_native_fps_ = 0, fall_fps_ = 0, ratio_ = 0;
    int falls_ = 0, compat_over_mb_ = 0;
};

// The value of LICHII_COOP_LOCAL_AUTO_TEST ("low,<seconds>"): the seconds, 0 for anything else.
inline float AutoTestSeconds(const char* value) {
    if (value == nullptr || std::strncmp(value, "low,", 4) != 0) return 0.0f;
    char* end = nullptr;
    const float s = std::strtof(value + 4, &end);
    return end != value + 4 && *end == '\0' && s > 0.0f && s <= 3600.0f ? s : 0.0f;
}

// Pure decision: the route for a split from wants and health. Order: Native, Alt, Poc, None.
// Mode::Full / Compat / Poc ask for that route and fall DOWN the ladder (never up) when it is not available.
// Alt = the stamped slot path: only when health.stamping, and wants.upscaler == Fsr4 or health.smooth_alt (Smooth by
// the stamped route, each view stretched by the renderer: smooth-flicker). Otherwise the alternate route is Poc (the
// squeezed picture: "Smooth" with LICHII_COOP_LOCAL_SMOOTH_ROUTE=poc, and every "not ready" case). Native needs
// health.stamping too (its views are always unsqueezed), except in a phase 1 research build (Health::research_native).
// (smooth-flicker, review B2) Smooth never takes Native: with health.smooth_alt, Native's stamping test needs FSR 4
// chosen, so Full and Automatic's "full" give Smooth the stamped alternate route (Alt) as on a build without Native.
// With smooth_alt off the test is exactly as before.
// Post: Route::None only when nothing can split.
inline Route PickRoute(const Wants& wants, const Health& health) {
    Route first = Route::Alt;
    switch (wants.mode) {
    case Wants::Mode::Auto: first = health.auto_full ? Route::Native : Route::Alt; break;
    case Wants::Mode::Full: first = Route::Native; break;
    case Wants::Mode::Compat: first = Route::Alt; break;
    case Wants::Mode::Poc: first = Route::Poc; break;
    }
    const bool native_stamping = health.stamping && (wants.upscaler == Upscaler::Fsr4 || !health.smooth_alt);
    if (first == Route::Native && health.native_capable && !health.native_demoted &&
        (native_stamping || health.research_native))
        return Route::Native;
    if (first != Route::Poc && (wants.upscaler == Upscaler::Fsr4 || health.smooth_alt) && health.stamping) return Route::Alt;
    return health.poc ? Route::Poc : Route::None;
}

class ViewManager {
public:
    // Frames a flip into Split must wait after the last flip (a flip into Whole is never delayed).
    static constexpr int kDebounceFrames = 6;
    // Storm rule: kStormFlips flips caused by EVENT or LOAD moments inside kStormWindow frames hold Whole for
    // kStormHold frames. Menu moments (item wheel, pause, system menu) are NOT counted: three quick item wheels
    // must never take player 2's view away.
    static constexpr int kStormFlips = 6, kStormWindow = 120, kStormHold = 30;

    // CALC thread only, once per frame, after Gatherer::Gather / Judge and before any driver's Apply.
    // Post:
    // - returns the frame's Plan and publishes it (Latest() sees it at once);
    // - screen == Split only if player 2 is seated and in play, wants.split, !moment.whole, route != None, the
    //   output size is known, and neither the debounce nor the storm rule holds it;
    // - a change Whole -> Split on Route::Alt after a moment of kind event or load: ONE frame with phase ==
    //   Entering, hud_split == false; the next frame is Steady. After a menu moment, and always on Native and Poc:
    //   no Entering frame;
    // - a change between Native and the alternate routes happens only while the screen is Whole: it first makes one
    //   Whole frame (Reason::changing). Between Alt and Poc the choice may change inside a split;
    // - a layout change is applied only while Whole (one Whole frame when it arrives inside a split);
    // - rect[] from CoopLocalLayout::Place: the views cover the picture with no gap or overlap.
    // Never throws, never blocks, never touches game memory.
    const Plan& Step(const CoopLocalSignals::Frame& frame, const CoopLocalSignals::Moment& moment, const Wants& wants,
                     const Health& health) {
        using Kind = CoopLocalSignals::Moment::Kind;
        const bool was_split = plan_.screen == Screen::Split;
        if (since_flip_ < (1 << 20)) since_flip_++;
        if (window_left_ > 0 && --window_left_ == 0) flips_in_window_ = 0;
        if (storm_left_ > 0) storm_left_--;

        Plan p = plan_;
        p.seated = frame.local_on;
        p.split_view = wants.split;
        p.may_split = frame.may_split || frame.local_on;
        p.twin = wants.twin;
        p.out_w = frame.out_w, p.out_h = frame.out_h;
        p.moment = moment.why;

        // The route and the layout only change while the screen is whole.
        const Route want_route = PickRoute(wants, health);
        const bool native_swap = (plan_.route == Route::Native) != (want_route == Route::Native);
        const bool stacked_want = wants.layout == CoopLocalLayout::Split::Stacked;
        bool changing = false;
        if (was_split && (native_swap || want_route == Route::None || stacked_want != plan_.stacked)) changing = true;
        p.route = want_route;
        p.stacked = stacked_want;

        Reason reason = Reason::split;
        if (!frame.local_on || !frame.p2_in_play || frame.out_w < 4 || frame.out_h < 4) reason = Reason::not_ready;
        else if (!wants.split) reason = Reason::one_screen;
        else if (moment.whole) reason = Reason::moment;
        else if (p.route == Route::None) reason = Reason::no_route;
        else if (changing) reason = Reason::changing;
        else if (storm_left_ > 0) reason = Reason::debounce;
        else if (!was_split && since_flip_ < kDebounceFrames) reason = Reason::debounce;

        // What kind of whole this is, for the return: a paused moment keeps everything; anything else cuts.
        if (reason == Reason::moment) whole_kind_ = moment.kind == Kind::none ? Kind::load : moment.kind;
        else if (reason != Reason::split && reason != Reason::debounce) whole_kind_ = Kind::load;

        const bool split = reason == Reason::split;
        const bool cutting = whole_kind_ == Kind::event || whole_kind_ == Kind::load;
        if (split != was_split) {
            since_flip_ = 0;
            if (cutting) {   // (the storm rule counts event flips only, in both directions)
                if (window_left_ == 0) window_left_ = kStormWindow, flips_in_window_ = 0;
                if (++flips_in_window_ >= kStormFlips) storm_left_ = kStormHold, flips_in_window_ = 0, window_left_ = 0;
            }
        }
        p.reason = reason;
        p.screen = split ? Screen::Split : Screen::Whole;
        p.views = split ? 2 : 1;
        p.phase = Phase::Steady;
        if (split && !was_split) {
            if (cutting && p.route == Route::Alt) p.phase = Phase::Entering;
            cut_left_ = cutting ? (p.route == Route::Native ? 1 : 2) : 0;
        }
        p.cut = split && cut_left_ > 0;
        if (split && cut_left_ > 0) cut_left_--;
        if (!split) cut_left_ = 0;
        p.stamped = split && (p.route == Route::Native || p.route == Route::Alt);
        p.hud_split = split && p.phase == Phase::Steady;
        p.rect = {};
        if (frame.out_w >= 4 && frame.out_h >= 4) {
            const CoopLocalLayout::Views v = CoopLocalLayout::Place(
                p.views, p.stacked ? CoopLocalLayout::Split::Stacked : CoopLocalLayout::Split::Side, frame.out_w, frame.out_h);
            for (int i = 0; i < v.count && i < kViews; i++) p.rect[static_cast<std::size_t>(i)] = v.rect[static_cast<std::size_t>(i)];
        }
        if (!SameButCut(p, plan_)) p.generation = plan_.generation + 1;
        plan_ = p;
        Publish();
        return plan_;
    }

    // Any thread. Lock-free seqlock read of the last published plan. View builds call it ONCE per build
    // (the BuildNote carries what the build needs); the ratio hook and the fill never call it.
    Plan Latest() const {
        Plan out;
        for (;;) {
            const std::uint32_t a = seq_.load(std::memory_order_acquire);
            if (a & 1u) continue;
            std::memcpy(static_cast<void*>(&out), static_cast<const void*>(&shared_), sizeof out);
            if (seq_.load(std::memory_order_acquire) == a) return out;
        }
    }

    // CALC thread. Local co-op ended (player 2 left): Whole, route None, seated false, generation bumped.
    void Reset() {
        const std::uint32_t generation = plan_.generation + 1;
        plan_ = Plan{};
        plan_.generation = generation;
        since_flip_ = 1 << 20, flips_in_window_ = 0, window_left_ = 0, storm_left_ = 0, cut_left_ = 0;
        whole_kind_ = CoopLocalSignals::Moment::Kind::load;
        Publish();
    }

    const Plan& Last() const { return plan_; }   // (CALC thread: the plan of the last Step)

private:
    void Publish() {
        seq_.fetch_add(1, std::memory_order_acq_rel);
        std::memcpy(static_cast<void*>(&shared_), static_cast<const void*>(&plan_), sizeof shared_);
        seq_.fetch_add(1, std::memory_order_release);
    }

    Plan plan_{};
    int since_flip_ = 1 << 20;
    int flips_in_window_ = 0, window_left_ = 0, storm_left_ = 0, cut_left_ = 0;
    CoopLocalSignals::Moment::Kind whole_kind_ = CoopLocalSignals::Moment::Kind::load;
    std::atomic<std::uint32_t> seq_{0};
    Plan shared_{};
};

inline ViewManager& Manager() {
    static ViewManager m;
    return m;
}

}  // namespace CoopLocalViewMgr
