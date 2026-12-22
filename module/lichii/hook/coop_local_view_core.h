// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the calc-frame order of the view manager, the module's side of the shared header, and the seam to
// the FSR 4 stream's stamp code (Coop/plans/split-architecture/03-plan-final.md sections 3, 5, 9.3, 9.5;
// Coop/plans/SPLIT-CONTRACT.md version 4.1, section 3). Credit: ChaoticSPARTAN1.
//
// No game code in here: the exports file (hookshot/src/coop_local_view_exports.cpp) gathers the inputs and calls
// Core::Frame; tests/lichii/local_view_core_test.cpp runs the same frames on fakes.
//
// The shared header hos_coop_local_views2.h is the FSR 4 stream's file. This file fills only the fields the
// contract gives to the split-architecture plan (screen, route, stacked, views, rect[], seated, split_view,
// may_split, twin) and leaves the FSR 4 fields (upscaler, unsqueezed, code_q, stamped[]) to the seam below.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "coop_local_camfeed.h"
#include "coop_local_native.h"
#include "coop_local_screen_options.h"
#include "coop_local_signals.h"
#include "coop_local_smooth_route.h"   // (smooth-flicker: Smooth by the stamped route)
#include "coop_local_viewmgr.h"
#include "hos_coop_local_views2.h"

namespace CoopLocalViewCore {

// The layout the contract's section 3 fixes. A header that drifts from it must not build.
static_assert(offsetof(HosCoopViewState, size) == 0 && offsetof(HosCoopViewState, version) == 4, "size first, then version");
static_assert(offsetof(HosCoopViewState, screen) == 12 && offsetof(HosCoopViewState, split_view) == 20 &&
              offsetof(HosCoopViewState, twin) == 21 && offsetof(HosCoopViewState, rect) == 24, "contract section 3: state");
static_assert(offsetof(HosCoopViewReport, size) == 0 && offsetof(HosCoopViewReport, views_seen) == 15 &&
              offsetof(HosCoopViewReport, vram_used_mb) == 52 && offsetof(HosCoopViewReport, whole_game) == 56 &&
              offsetof(HosCoopViewReport, rss_mb) == 58 && sizeof(HosCoopViewReport) == 60, "contract section 3: report");
static_assert(HOS_COOP_VIEW_STATE_VERSION == 2, "contract section 3: version 2");
static_assert(static_cast<int>(CoopLocalViewMgr::Route::Native) == HOS_COOP_ROUTE_NATIVE &&
              static_cast<int>(CoopLocalViewMgr::Route::Alt) == HOS_COOP_ROUTE_ALT &&
              static_cast<int>(CoopLocalViewMgr::Route::Poc) == HOS_COOP_ROUTE_POC &&
              static_cast<int>(CoopLocalViewMgr::Screen::Split) == HOS_COOP_SCREEN_SPLIT &&
              static_cast<int>(CoopLocalViewMgr::Upscaler::Smooth) == HOS_COOP_VIEW_UPSCALER_SMOOTH, "the header's numbers");

// ---- the seam to the FSR 4 stream's stamp code --------------------------------------------------------------------
// That code (ViewStamp, BuildLatch, AckWatch in coop_local_viewtag.h) is the FSR 4 stream's and is not part of
// this patch. Each pointer is null until its patch sets it; null means "this module never stamps", which is today's
// squeezed picture on the alternate route.
struct Stamp {
    bool (*may_stamp)() = nullptr;                                   // its handshake: builds may be stamped now
    void (*note_build)(const CoopLocalCamFeed::BuildNote&) = nullptr;   // one view build, as decided (VIEW thread)
    void (*cut)(int player) = nullptr;                               // -1: both players' next builds carry the cut bit
    void (*fill_state)(HosCoopViewState*) = nullptr;                 // upscaler, unsqueezed, code_q, stamped[]
    void (*report)(const HosCoopViewReport*) = nullptr;              // every report, as it arrives
    int (*upscaler)() = nullptr;                                     // the row's value (HOS_COOP_VIEW_UPSCALER_*)
    bool (*rows)(std::uint64_t view, float* r0, float* r1, const float* r3, int site) = nullptr;   // the uniform fill
    void (*reset)() = nullptr;                                       // player 2 left
};
inline Stamp& TheStamp() {
    static Stamp s;
    return s;
}

// ---- STATE: module -> renderer --------------------------------------------------------------------------------------
// Fills *out from a plan. `out->size` is the CALLER's struct size: only that many bytes are written (a smaller
// caller is an older renderer), and a larger caller gets what this module knows with the rest untouched.
// Returns 0 (nothing written) when out is null, smaller than the two leading words, or no local co-op state exists.
inline int FillState(const CoopLocalViewMgr::Plan& plan, const Stamp& stamp, HosCoopViewState* out) {
    if (out == nullptr || out->size < 2 * sizeof(std::uint32_t)) return 0;
    if (!plan.seated && !plan.may_split) return 0;
    HosCoopViewState s{};
    s.size = out->size;
    s.version = HOS_COOP_VIEW_STATE_VERSION;
    s.generation = plan.generation;
    s.screen = static_cast<std::uint8_t>(plan.screen);
    s.route = static_cast<std::uint8_t>(plan.route);
    s.stacked = plan.stacked ? 1 : 0;
    s.views = static_cast<std::uint8_t>(plan.views);
    s.upscaler = HOS_COOP_VIEW_UPSCALER_SMOOTH;
    s.may_split = plan.may_split ? 1 : 0;
    s.seated = plan.seated ? 1 : 0;
    s.unsqueezed = 0;
    s.split_view = plan.split_view ? 1 : 0;   // (One screen is deferred: 1 unless the test switch says otherwise)
    s.twin = plan.twin ? 1 : 0;
    for (int i = 0; i < HOS_COOP_VIEWS_MOST && i < CoopLocalViewMgr::kViews; i++) {
        const CoopLocalLayout::Fraction f = CoopLocalLayout::Of(plan.rect[static_cast<std::size_t>(i)], plan.out_w, plan.out_h);
        s.rect[i] = {f.x, f.y, f.w, f.h};
    }
    if (stamp.fill_state != nullptr) stamp.fill_state(&s);   // (the FSR 4 fields; it must leave the others)
    s.size = out->size;
    std::memcpy(static_cast<void*>(out), static_cast<const void*>(&s), std::min<std::size_t>(out->size, sizeof s));
    return 1;
}

// ---- REPORT: renderer -> module -------------------------------------------------------------------------------------
// The renderer's last report. One writer (its presentation thread), any reader; nothing blocks.
class ReportStore {
public:
    static constexpr std::uint64_t kStaleFrames = 120;   // older than this many calc frames: counts as none

    // The presentation thread. Another version, or too small for the two leading words: dropped (as no export).
    void Put(const HosCoopViewReport* r) {
        if (r == nullptr || r->size < 2 * sizeof(std::uint32_t) || r->version != HOS_COOP_VIEW_STATE_VERSION) return;
        HosCoopViewReport copy{};
        std::memcpy(static_cast<void*>(&copy), static_cast<const void*>(r), std::min<std::size_t>(r->size, sizeof copy));
        seq_.fetch_add(1, std::memory_order_acq_rel);
        std::memcpy(static_cast<void*>(&last_), static_cast<const void*>(&copy), sizeof last_);
        at_.store(calc_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        seq_.fetch_add(1, std::memory_order_release);
        ever_.store(true, std::memory_order_release);
    }
    // The calc thread, once per frame.
    void Tick(std::uint64_t calc_frame) { calc_.store(calc_frame, std::memory_order_relaxed); }
    // The last report, if one arrived within kStaleFrames calc frames.
    std::optional<HosCoopViewReport> Last() const {
        HosCoopViewReport out{};
        std::uint64_t at = 0;
        for (;;) {
            const std::uint32_t a = seq_.load(std::memory_order_acquire);
            if (a & 1u) continue;
            std::memcpy(static_cast<void*>(&out), static_cast<const void*>(&last_), sizeof out);
            at = at_.load(std::memory_order_relaxed);
            if (seq_.load(std::memory_order_acquire) == a) break;
        }
        if (at == 0) return std::nullopt;
        const std::uint64_t now = calc_.load(std::memory_order_relaxed) + 1;
        if (now > at && now - at > kStaleFrames) return std::nullopt;
        return out;
    }
    bool Ever() const { return ever_.load(std::memory_order_acquire); }   // a report was seen in this start

private:
    std::atomic<std::uint32_t> seq_{0};
    HosCoopViewReport last_{};
    std::atomic<std::uint64_t> at_{0}, calc_{0};
    std::atomic<bool> ever_{false};
};

inline const char* WhyText(int why) {
    switch (why) {
    case HOS_COOP_VIEW_WHY_OFF: return "switched off";
    case HOS_COOP_VIEW_WHY_NO_FSR4: return "FSR 4 is not available";
    case HOS_COOP_VIEW_WHY_WARMING: return "getting ready";
    case HOS_COOP_VIEW_WHY_STACKED: return "not with Top and bottom yet";
    case HOS_COOP_VIEW_WHY_VRAM: return "not enough video memory";
    case HOS_COOP_VIEW_WHY_OUTPUT: return "the picture's size changed";
    case HOS_COOP_VIEW_WHY_FAILED: return "it failed in this session";
    case HOS_COOP_VIEW_WHY_UNKNOWN_OUTPUT: return "getting ready";
    default: return "getting ready";
    }
}

// ---- the calc frame --------------------------------------------------------------------------------------------------
struct Switches {
    bool auto_on = true;            // LICHII_COOP_LOCAL_AUTO=0: Automatic then means Compatibility
    float auto_test_s = 0.0f;       // LICHII_COOP_LOCAL_AUTO_TEST=low,<seconds>
    bool poc = false;               // RX_VK_SPLIT_POC=1: the renderer keeps squeezed halves
    bool auto_note = true;          // LICHII_COOP_LOCAL_AUTO_NOTE=0: no "Automatic chose Compatibility mode" line
    bool smooth_alt = true;         // LICHII_COOP_LOCAL_SMOOTH_ROUTE=poc: Smooth squeezed, as before (smooth-flicker)
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return static_cast<const char*>(std::getenv(n));
    }) {
        Switches s;
        if (const char* v = get("LICHII_COOP_LOCAL_AUTO")) s.auto_on = std::string_view(v) != "0";
        s.auto_test_s = CoopLocalViewMgr::AutoTestSeconds(get("LICHII_COOP_LOCAL_AUTO_TEST"));
        if (const char* v = get("RX_VK_SPLIT_POC")) s.poc = std::string_view(v) == "1";
        if (const char* v = get("LICHII_COOP_LOCAL_AUTO_NOTE")) s.auto_note = std::string_view(v) != "0";
        s.smooth_alt = CoopLocalSmoothRoute::From(get("LICHII_COOP_LOCAL_SMOOTH_ROUTE"));
        return s;
    }
};

// What the exports file hands in each calc frame.
struct In {
    CoopLocalSignals::Frame frame;                  // who is here, the output size, dt, the frame number
    CoopLocalMoments::Out moment;                   // the game side's answer of this frame (Game::MomentsNow)
    CoopLocalJoin::Settings join;                   // the existing rows (layout)
    CoopLocalScreenOptions::Saved saved;
    CoopLocalScreenOptions::Env env;
    CoopLocalScreenOptions::LiveValues live;
    CoopLocalNative::Layers layers;
    std::optional<CoopLocalCamFeed::Pose> p2;       // player 2's camera of this frame (none: no camera)
    bool poc_ready = true;                          // the squeezed alternate route can run now (CoopLocalGame::Alt)
    double now_s = 0.0;                             // a steady clock, seconds
};

struct Out {
    CoopLocalViewMgr::Plan plan;
    CoopLocalViewMgr::Wants wants;
    CoopLocalViewMgr::Health health;
    bool auto_changed = false;                      // Automatic changed its answer in this frame
    std::string notice;                             // a line raised in this frame ("": none)
};

// The one place the calc-frame order is written down. CALC thread only.
class Core {
public:
    Core(CoopLocalViewMgr::ViewManager& manager, CoopLocalCamFeed::Feed& feed, CoopLocalNative::Driver& driver,
         ReportStore& reports, Switches sw = Switches::FromEnv(), Stamp* stamp = &TheStamp())
        : manager_(manager), feed_(feed), driver_(driver), reports_(reports), sw_(sw), stamp_(stamp) {}

    // Order (plan section 3 and the stub of the exports file):
    //  1. the pads were read by the caller; signals = the frame's facts; moment = Gatherer::JudgeFrom.
    //  2. wants = Resolve (saved, env, live; the upscaler row from the FSR 4 stream's choice).
    //  3. Driver::Prepare (the renderer address re-read, a probe; never shows).
    //  4. Automatic's step, then health = {Capable, Demoted, auto, "may stamp", poc}.
    //  5. the feed: player 2's pose (cut = the last plan's cut; twin = wants.twin), the native camera, the frame.
    //  6. plan = ViewManager::Step. plan.cut -> the stamp code's Cut(-1).
    //  7. Driver::Apply(plan) (takes its own probe before any show).
    //  8. Driver::Check(plan, report.views_seen, Feed::OtherCalls).
    //  9. the notices: Automatic's change, then a drop below what the rows ask.
    // Whether the frame site runs before the frame's view builds is NOT assumed: each build latches the plan it
    // sees, and the renderer checks each frame's own shape.
    Out Frame(const In& in) {
        Out out;
        const std::uint64_t frame = in.frame.frame;
        reports_.Tick(frame);
        const std::optional<HosCoopViewReport> report = reports_.Last();
        const CoopLocalSignals::Moment moment = gather_.JudgeFrom(in.frame, in.moment);

        CoopLocalViewMgr::Upscaler upscaler = CoopLocalViewMgr::Upscaler::Smooth;
        if (stamp_ != nullptr && stamp_->upscaler != nullptr && stamp_->upscaler() == HOS_COOP_VIEW_UPSCALER_FSR4)
            upscaler = CoopLocalViewMgr::Upscaler::Fsr4;
        out.wants = CoopLocalScreenOptions::Resolve(in.join, in.saved, in.env, in.live, upscaler);

        if (in.frame.game && !world_said_) world_said_ = true, driver_.World();
        driver_.Prepare(frame, in.layers);

        using CoopLocalViewMgr::Route;
        using CoopLocalViewMgr::Screen;
        using CoopLocalViewMgr::Wants;
        const CoopLocalViewMgr::Plan before = manager_.Last();
        const bool gameplay = before.screen == Screen::Split;
        bool auto_full = false;
        if (out.wants.mode == Wants::Mode::Auto && sw_.auto_on && in.frame.local_on) {
            if (gameplay) {   // (whole moments are not measured)
                CoopLocalViewMgr::AutoRoute::Sample s;
                s.dt = static_cast<float>(in.frame.dt);
                s.native_running = before.route == Route::Native;
                if (report && (report->vram_used_mb != 0 || report->vram_budget_mb != 0))
                    s.vram_used_mb = report->vram_used_mb, s.vram_budget_mb = report->vram_budget_mb;
                auto_full = auto_.Step(s, in.saved.auto_full, sw_.auto_test_s, &out.auto_changed);
            } else {
                auto_full = auto_started_ ? auto_.Full() : in.saved.auto_full;
            }
            auto_started_ = auto_started_ || gameplay;
        }
        const bool have_stamp = stamp_ != nullptr && stamp_->note_build != nullptr;
        out.health.native_capable = driver_.Capable();
        out.health.native_demoted = driver_.Demoted();
        out.health.auto_full = auto_full;
        out.health.stamping = stamp_ != nullptr && stamp_->may_stamp != nullptr && stamp_->may_stamp();
        out.health.poc = sw_.poc && in.poc_ready;
        out.health.smooth_alt = sw_.smooth_alt;   // (smooth-flicker: stamping already says whether the renderer takes it)
        out.health.research_native = !have_stamp && out.wants.mode == Wants::Mode::Full &&
                                     CoopLocalScreenOptions::ModeFixed(in.env, in.live);

        feed_.SetCalcFrame(frame);
        if (in.p2) {
            CoopLocalCamFeed::Pose pose = *in.p2;
            pose.frame = frame;
            pose.cut = pose.cut || before.cut;
            feed_.Publish(1, pose, out.wants.twin);
        } else {
            feed_.Clear(1);
        }
        feed_.SetNativeCamera(driver_.Layer1Camera());

        out.plan = manager_.Step(in.frame, moment, out.wants, out.health);
        if (out.plan.cut && stamp_ != nullptr && stamp_->cut != nullptr) stamp_->cut(-1);

        CoopLocalNative::Driver::ApplyIn apply;
        apply.ordinary = !moment.whole;
        apply.p2_fov = in.p2 ? in.p2->fov_y : 0.0f;
        driver_.Apply(out.plan, frame, apply);
        driver_.Check(out.plan, report ? static_cast<int>(report->views_seen) : -1, feed_.OtherCalls(), frame);
        driver_.LogDiag(frame);

        // Nothing drops silently (plan 9.3): one line per change, in player 2's overlay.
        if (out.auto_changed) out.notice = CoopLocalScreenOptions::AutoNotice(auto_.Full());
        if (in.frame.local_on && in.frame.p2_in_play && out.wants.split && !moment.whole) {
            CoopLocalScreenOptions::Now now;
            now.route = out.plan.route;
            now.native_why = driver_.Reason();
            // (the choice as it is NOW: `wants` was resolved before this frame's "may stamp", which is where the test
            //  file's word is read. A change to Smooth in this very frame ended the stamping, and with the frame's
            //  older `wants` that read as "FSR 4 dropped": the line "FSR 4 is off for now" under a choice of Smooth)
            const bool fsr4_now = stamp_ == nullptr || stamp_->upscaler == nullptr || stamp_->upscaler() == HOS_COOP_VIEW_UPSCALER_FSR4;
            now.upscaler_dropped = out.wants.upscaler == CoopLocalViewMgr::Upscaler::Fsr4 && fsr4_now && !out.health.stamping;
            if (now.upscaler_dropped && report) now.upscaler_why = WhyText(report->why);
            now.whole_by_game = report && report->whole_game != 0;
            // (the first look of a session has nothing before it: a state that is already below what was asked is said)
            const std::string drop = CoopLocalScreenOptions::DropNotice(out.wants, now, have_last_now_ ? &last_now_ : nullptr);
            last_now_ = now, have_last_now_ = true;
            if (out.notice.empty()) out.notice = drop;
            // Automatic chose Compatibility without a change of route (DESIGN-DECISIONS: never silent): said once.
            if (sw_.auto_note) {
                const std::string choice = auto_choice_.Look(out.wants, now, in.saved.auto_full, sw_.auto_on,
                                                             static_cast<float>(in.frame.dt));
                if (!choice.empty() && out.notice.empty()) out.notice = choice, auto_choice_.Said();
            }
            now_ = now;
        }
        if (!out.notice.empty()) notice_.Raise(out.notice, in.now_s);
        return out;
    }

    // Player 2 left / local co-op turned off.
    void Stop() {
        manager_.Reset();
        driver_.Stop();
        feed_.Clear(1);
        auto_.Reset();
        auto_started_ = false;
        auto_choice_.Reset();
        last_now_ = {}, now_ = {}, have_last_now_ = false;
        if (stamp_ != nullptr && stamp_->reset != nullptr) stamp_->reset();
    }
    // The page's "try Full rate again".
    void Forgive() {
        driver_.Forgive();
        auto_.Forgive();
    }

    const CoopLocalScreenOptions::Notice& NoticeBoard() const { return notice_; }
    const CoopLocalScreenOptions::Now& RunningNow() const { return now_; }
    const CoopLocalViewMgr::AutoRoute& Auto() const { return auto_; }

private:
    CoopLocalViewMgr::ViewManager& manager_;
    CoopLocalCamFeed::Feed& feed_;
    CoopLocalNative::Driver& driver_;
    ReportStore& reports_;
    Switches sw_;
    Stamp* stamp_;
    CoopLocalSignals::Gatherer gather_;
    CoopLocalViewMgr::AutoRoute auto_;
    bool auto_started_ = false, world_said_ = false, have_last_now_ = false;
    CoopLocalScreenOptions::Now last_now_{}, now_{};
    CoopLocalScreenOptions::Notice notice_;
    CoopLocalScreenOptions::AutoChoice auto_choice_;
};

// hos_coop_local_view_layout (patch 0036's export, kept only for a renderer WITHOUT view slots). Answered by the
// view manager ONLY while the screen is split by the native route and the native driver is armed: then two views
// until a report was ever seen in this start (the old two-view path never runs beside the slots), one after.
// Everything else (whole, poc, alt, LICHII_COOP_LOCAL_NATIVE_ARM=0) returns false = not mine: the caller asks the
// layer research's own board exactly as before this file.
inline bool LayoutAnswer(const CoopLocalViewMgr::Plan& plan, bool native_armed, bool report_ever, int out[2]) {
    if (out == nullptr || !native_armed) return false;
    if (plan.screen != CoopLocalViewMgr::Screen::Split || plan.route != CoopLocalViewMgr::Route::Native) return false;
    out[0] = report_ever ? 1 : 2;
    out[1] = !report_ever && plan.stacked ? 1 : 0;
    return true;
}

}  // namespace CoopLocalViewCore
