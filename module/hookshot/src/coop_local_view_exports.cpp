// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the view manager in the module, and the module's exports for the shared header
// (Coop/plans/split-architecture/03-plan-final.md sections 3, 5, 12.2, 15 phase 1; Coop/plans/SPLIT-CONTRACT.md
// version 4.1). Credit: ChaoticSPARTAN1.
//
// Phase 1 form (a research build): the game side (CoopLocalGame) still owns "whole now", layer 0's rect, the
// alternate frames and their squeeze. This file follows its answer, adds the native route on top (probe, layer 1's
// shown bytes, rect and projection, the watchdog, the stage file), runs Automatic, and publishes the plan to the
// renderer. The squeezed alternate route is NOT answered here: every call for it returns "not mine" and today's
// code runs unchanged.
#include "coop_local_view_exports.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include <fmt/format.h>

#include "common/logging.h"
#include "coop_local_camfeed.h"
#include "coop_local_aim.h"
#include "coop_local_boss_camera.h"
#include "coop_local_game.h"
#include "coop_local_native.h"
#include "coop_local_screen_options.h"
#include "coop_local_view.h"
#include "coop_local_view_core.h"
#include "coop_local_viewmgr.h"
#include "coop_pause_files.h"
#include "coop_runtime.h"
#include "hos_coop_local_views2.h"
#include "coop_host_sym.h"
#include "hos_coop_split_facts.h"

#ifndef _WIN32
#include <dlfcn.h>
#endif

#define COOP_HOOKSHOT_EXPORT extern "C" __attribute__((visibility("default")))

namespace CoopLocalViews {
namespace {

const char* Get(const char* name) { return std::getenv(name); }
bool Is(const char* name, const char* word) {
    const char* v = Get(name);
    return v != nullptr && std::string_view(v) == word;
}
const char* LivePath() {
    static const std::string path = [] {
        const char* v = Get("LICHII_COOP_LOCAL_LIVE_FILE");
        return std::string(v != nullptr ? v : "");
    }();
    return path.c_str();
}

template <class T> std::optional<T> ReadAs(std::uint64_t a) {
    T v{};
    if (a == 0 || !CoopRuntime::Read(a, &v, sizeof v)) return std::nullopt;
    return v;
}
CoopLocalNative::Mem GuestMemory() {
    CoopLocalNative::Mem m;
    m.r8 = [](std::uint64_t a) { return ReadAs<std::uint8_t>(a); };
    m.r16 = [](std::uint64_t a) { return ReadAs<std::uint16_t>(a); };
    m.r32 = [](std::uint64_t a) { return ReadAs<std::uint32_t>(a); };
    m.r64 = [](std::uint64_t a) { return ReadAs<std::uint64_t>(a); };
    m.rf32 = [](std::uint64_t a) { return ReadAs<float>(a); };
    m.w8 = [](std::uint64_t a, std::uint8_t v) { return a != 0 && CoopRuntime::Write(a, &v, 1); };
    m.wf32 = [](std::uint64_t a, float v) { return a != 0 && CoopRuntime::Write(a, &v, 4); };
    return m;
}
// The host's site counters (only the private game program of the native research has the export).
bool HostFacts(HosCoopSplitFacts* out) {
    using Fn = int (*)(HosCoopSplitFacts*);
    static const Fn fn = reinterpret_cast<Fn>(CoopHostSym::Find("hos_coop_split_facts"));
    return fn != nullptr && out != nullptr && fn(out) == 1;
}

std::string StatePath() {
    const char* v = Get("LICHII_COOP_LOCAL_STATE_FILE");
    return std::string(v != nullptr ? v : "");
}

struct Parts {
    CoopLocalViewCore::ReportStore reports;
    CoopLocalNative::Driver driver{GuestMemory(), CoopLocalNative::StageFile(StatePath()),
                                   [] {
                                       CoopLocalNative::Switches s = CoopLocalNative::Switches::FromEnv();
                                       s.write_layer0 = false;   // (phase 1: layer 0's rect is CoopLocalView::Views')
                                       return s;
                                   }(),
                                   HostFacts, [](const std::string& line) { LOG_INFO(Core, "coop: local co-op: {}", line); }};
    CoopLocalViewCore::Core core{CoopLocalViewMgr::Manager(), CoopLocalCamFeed::TheFeed(), driver, reports};
    CoopLocalScreenOptions::Env env = CoopLocalScreenOptions::Env::FromEnv();
    CoopLocalScreenOptions::Saved saved;
    CoopLocalScreenOptions::LiveValues live;
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now(), last = started, live_next = started;
    std::uint64_t frame = 0;
    bool had_seats = false, saved_read = false;
    // (set by other threads or earlier in the frame)
    std::mutex mu;
    std::optional<CoopLocalCamFeed::Pose> p2;
    std::uint64_t layer1 = 0, camera1 = 0;
    std::string notice;
    double notice_until = -1.0;   // (seconds since `started`)
    CoopLocalViewMgr::Plan said{};
    bool said_once = false;
};
Parts& P() {
    static Parts p;
    return p;
}
std::atomic<int> g_out_w{0}, g_out_h{0};
// Set by Shutdown (the host's exit thread) and never cleared: from then on Frame and every hook return first thing.
std::atomic<bool> g_stopped{false};

// The game's world layer (Main_3D_0), as CoopLocalView::Views finds it.
std::uint64_t WorldLayer() {
    const std::uint64_t base = CoopRuntime::MainBase();
    const auto renderer = base != 0 ? ReadAs<std::uint64_t>(base + CoopLocalView::kRenderer) : std::nullopt;
    if (!renderer || *renderer == 0) return 0;
    const auto count = ReadAs<std::uint32_t>(*renderer + CoopLocalView::kLayerCount);
    const auto array = ReadAs<std::uint64_t>(*renderer + CoopLocalView::kLayerArray);
    if (!count || *count == 0 || !array || *array == 0) return 0;
    return ReadAs<std::uint64_t>(*array).value_or(0);
}

double Seconds(std::chrono::steady_clock::time_point from, std::chrono::steady_clock::time_point to) {
    return std::chrono::duration<double>(to - from).count();
}

void PollLive(Parts& p, std::chrono::steady_clock::time_point now) {
    const char* path = LivePath();
    if (*path == '\0' || now < p.live_next) return;
    p.live_next = now + std::chrono::seconds(1);
    std::string text;
    if (std::FILE* f = std::fopen(path, "rb")) {
        char b[512];
        const std::size_t n = std::fread(b, 1, sizeof b, f);
        std::fclose(f);
        text.assign(b, n);
    }
    const CoopLocalScreenOptions::LiveValues v = CoopLocalScreenOptions::ParseLive(text);
    if (v == p.live) return;
    p.live = v;
    LOG_INFO(Core, "coop: local co-op: views: live file: view {}, route {}, layout {}, twin {}",
             v.split ? (*v.split ? "split" : "one") : "-", v.mode ? CoopLocalScreenOptions::Word(*v.mode) : "-",
             v.layout ? CoopLocalJoin::Word(*v.layout) : "-", v.twin ? (*v.twin ? "1" : "0") : "-");
}

}  // namespace

bool Enabled() {
    static const bool on = [] {
        const char* route = Get("LICHII_COOP_LOCAL_ROUTE");
        const char* flag = Get("HOS_COOP_SPLIT_VIEWS");
        return (route != nullptr && CoopLocalScreenOptions::ModeWord(route).has_value()) ||
               (flag != nullptr && *flag != '\0' && std::string_view(flag) != "0") || Is("LICHII_COOP_LOCAL_NATIVE_DIAG", "1") ||
               *LivePath() != '\0';
    }();
    return on;
}

namespace {
// Enabled, and the module's shutdown has not begun.
bool Live() { return Enabled() && !g_stopped.load(std::memory_order_acquire); }
}  // namespace

bool Stopped() { return g_stopped.load(std::memory_order_acquire); }

void NoteOutput(int w, int h) {
    g_out_w.store(w, std::memory_order_relaxed);
    g_out_h.store(h, std::memory_order_relaxed);
}

void PublishP2(const double eye[3], const double target[3], bool restarted) {
    if (!Live()) return;
    Parts& p = P();
    std::lock_guard lk(p.mu);
    if (eye == nullptr || target == nullptr) {
        p.p2.reset();
        return;
    }
    CoopLocalCamFeed::Pose pose;
    for (std::size_t i = 0; i < 3; i++) pose.eye[i] = eye[i], pose.target[i] = target[i];
    pose.yaw = CoopLocalSplit::YawOf(pose.eye, pose.target);
    pose.cut = restarted;
    pose.valid = true;
    p.p2 = pose;
}

void NoteLayers(std::uint64_t layer1, std::uint64_t camera1) {
    if (!Live()) return;
    Parts& p = P();
    std::lock_guard lk(p.mu);
    p.layer1 = layer1, p.camera1 = camera1;
}

// (with the native route switched off, LICHII_COOP_LOCAL_NATIVE_ARM=0, the driver never writes layer 1: the layer code
// keeps its own shown bytes, rect and ratio, exactly as without this file)
bool OwnsLayer1() { return Enabled() && P().driver.Sw().armed; }

void Frame() {
    if (!Live()) return;
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (game == nullptr) return;
    Parts& p = P();
    const auto now = std::chrono::steady_clock::now();
    static bool said = false;
    if (!said) {
        said = true;
        const auto& sw = p.driver.Sw();
        LOG_INFO(Core, "coop: local co-op: views: the view manager is on (route {}, view {}, twin {}; native {}, projection "
                       "copy {}, angle {}; stage file {}; live file {})",
                 p.env.mode ? CoopLocalScreenOptions::Word(*p.env.mode) : "as saved", p.env.split ? (*p.env.split ? "split" : "one") : "as saved",
                 p.env.twin ? 1 : 0, sw.armed ? "armed" : "OFF (LICHII_COOP_LOCAL_NATIVE_ARM=0)", sw.proj ? "on" : "off",
                 sw.fov_live ? "live" : "latched", Get("LICHII_COOP_LOCAL_STATE_FILE") != nullptr ? "set" : "none",
                 *LivePath() != '\0' ? "set" : "none");
    }
    if (!p.saved_read) {   // (the saved keys, once: local_split_mode, local_split_auto)
        p.saved_read = true;
        if (const auto kit = CoopFiles::FindKit())
            p.saved = CoopLocalScreenOptions::ParseSaved(CoopFiles::ReadText(*kit / "coop-options.ini"));
    }
    PollLive(p, now);

    const bool seats = game->HasSeats();
    if (!seats) {
        if (p.had_seats) {
            p.core.Stop(), p.had_seats = false;
            std::lock_guard lk(p.mu);   // (no line stays on screen once player 2 left)
            p.notice.clear(), p.notice_until = -1.0;
        }
        return;
    }
    p.had_seats = true;

    CoopLocalViewCore::In in;
    in.frame.frame = ++p.frame;
    in.frame.dt = std::clamp(Seconds(p.last, now), 0.0, 0.1);
    p.last = now;
    in.now_s = Seconds(p.started, now);
    in.moment = game->MomentsNow();
    in.frame.local_on = true;
    in.frame.may_split = true;
    for (const CoopLocalGame::SeatNow& seat : game->Seats())
        if (seat.player == 1) in.frame.p2_in_play = seat.actor != 0;
    in.frame.game = game->FirstLink().has_value();
    using CoopLocalMoments::Why;
    in.frame.menu = in.moment.why == Why::menu;
    in.frame.event = in.moment.why == Why::event;
    in.frame.loading = in.moment.why == Why::load;
    in.frame.p1_down = in.moment.why == Why::p1_down;
    const std::optional<HosCoopViewReport> report = p.reports.Last();
    in.frame.out_w = report && report->out_w > 0 ? report->out_w : g_out_w.load(std::memory_order_relaxed);
    in.frame.out_h = report && report->out_h > 0 ? report->out_h : g_out_h.load(std::memory_order_relaxed);
    in.poc_ready = game->Alt();   // (the squeezed alternate route is CoopLocalGame's)
    in.join.on = true;
    in.join.split = game->Layout();
    in.saved = p.saved;
    in.env = p.env;
    in.live = p.live;
    in.layers.layer0 = WorldLayer();
    {
        std::lock_guard lk(p.mu);
        in.layers.layer1 = p.layer1, in.layers.camera1 = p.camera1;
        in.p2 = p.p2;
    }
    const CoopLocalViewCore::Out out = p.core.Frame(in);

    if (!out.notice.empty()) {
        LOG_INFO(Core, "coop: local co-op: views: on screen: {}", out.notice);
        std::lock_guard lk(p.mu);
        p.notice = out.notice, p.notice_until = in.now_s + CoopLocalScreenOptions::Notice::kSeconds;
    } else if (in.now_s >= p.notice_until) {
        std::lock_guard lk(p.mu);
        p.notice.clear();
    }
    if (!p.said_once || !CoopLocalViewMgr::SameButCut(out.plan, p.said)) {   // (one line per change of the plan)
        static int lines = 0;
        if (lines < 4000) {
            lines++;
            LOG_INFO(Core, "coop: local co-op: views: plan {}: {} by {} ({}{}), {}x{}, {}{}; native {} ({}); automatic {}",
                     out.plan.generation, out.plan.screen == CoopLocalViewMgr::Screen::Split ? "split" : "whole",
                     CoopLocalViewMgr::Text(out.plan.route), CoopLocalViewMgr::Text(out.plan.reason),
                     out.plan.reason == CoopLocalViewMgr::Reason::moment ? fmt::format(": {}", CoopLocalMoments::Text(out.plan.moment)) : std::string(),
                     out.plan.out_w, out.plan.out_h, out.plan.stacked ? "top and bottom" : "side by side",
                     out.plan.phase == CoopLocalViewMgr::Phase::Entering ? ", entering" : "",
                     p.driver.Capable() ? "capable" : "not capable", CoopLocalNative::Text(p.driver.Reason()),
                     out.wants.mode == CoopLocalViewMgr::Wants::Mode::Auto ? (out.health.auto_full ? "full rate" : "compatibility") : "not asked");
        }
        p.said = out.plan, p.said_once = true;
    }
    if (p.driver.Sw().diag && in.frame.frame % 60 == 0) {   // (the frame rate beside the projections' numbers)
        const auto n = p.core.Auto().Now();
        LOG_INFO(Core, "coop: local co-op: views: rate: {:.1f} per second (5th percentile {:.1f}, spread {:.1f} ms){}; view2 "
                       "calls {}, other views left to the game {}; report {}",
                 n.fps, n.fps_low, n.spread_ms, n.full ? "" : " (window not full)", CoopLocalCamFeed::TheFeed().OtherCalls(),
                 CoopLocalCamFeed::TheFeed().ReflectionBuilds(),
                 report ? fmt::format("views seen {} vram {} of {} MB rss {} MB", report->views_seen, report->vram_used_mb,
                                      report->vram_budget_mb, report->rss_mb)
                        : std::string("none"));
    }
}

int AnswerGameplay(double eye[3], double target[3]) {
    if (!Live()) return -1;
    using CoopLocalViewMgr::Route;
    CoopLocalCamFeed::Feed& feed = CoopLocalCamFeed::TheFeed();
    if (eye == nullptr || target == nullptr) {   // (a build without a pose: not mine, and no earlier note stays)
        feed.NotMine();
        return -1;
    }
    // The squeezed route and whole frames are today's code's (its AltView must see the game's own values and keep its
    // own turn), so only a split by an unsqueezed route goes to the feed. This look is a guard, not the build's
    // latch: the feed reads the plan once more, and that read is the one the build's note carries.
    const CoopLocalViewMgr::Plan plan = CoopLocalViewMgr::Manager().Latest();
    if (plan.screen != CoopLocalViewMgr::Screen::Split || (plan.route != Route::Native && plan.route != Route::Alt)) {
        feed.NotMine();
        return -1;
    }
    CoopLocalCamFeed::BuildNote note = feed.AnswerGameplay(0, eye, target);
    if (note.player < 0 || (note.route != Route::Native && note.route != Route::Alt)) {
        feed.NotMine();
        return -1;
    }
    // The stamp must match the eye actually used for the view matrix.
    const bool corrected = note.player == 0 && note.route == Route::Alt &&
        CoopLocalBossCamera::TheBoard().Apply(0, eye, target, CoopLocalAim::TheBoard().Get(0).mix > 0,
                                               CoopLocalBossCamera::Clock::now());
    if (corrected) std::copy_n(eye, 3, note.eye.begin());
    const CoopLocalViewCore::Stamp& stamp = CoopLocalViewCore::TheStamp();
    if (stamp.note_build != nullptr) stamp.note_build(note);
    return corrected ? 2 : note.replaced ? 1 : 0;
}

int AnswerOther(std::uint64_t view, double eye[3], double target[3]) {
    if (!Live()) return -1;
    const CoopLocalViewMgr::Plan plan = CoopLocalViewMgr::Manager().Latest();
    if (plan.screen != CoopLocalViewMgr::Screen::Split || plan.route != CoopLocalViewMgr::Route::Native) return -1;
    const CoopLocalCamFeed::BuildNote note = CoopLocalCamFeed::TheFeed().AnswerOther(view, eye, target);
    const CoopLocalViewCore::Stamp& stamp = CoopLocalViewCore::TheStamp();
    if (note.player >= 0 && stamp.note_build != nullptr) stamp.note_build(note);
    return note.replaced ? 1 : 0;
}

bool Ratio(std::uint64_t projection, float* ratio) {
    if (!Live()) return false;
    using CoopLocalViewMgr::Route;
    const CoopLocalCamFeed::BuildNote* note = CoopLocalCamFeed::TheFeed().Current();
    if (note == nullptr || note->player < 0 || (note->route != Route::Native && note->route != Route::Alt)) return false;
    return CoopLocalCamFeed::Ratio(note, projection, ratio);
}

bool Rows(std::uint64_t view, float* r0, float* r1, const float* r3, int site) {
    if (!Live()) return false;
    const CoopLocalViewCore::Stamp& stamp = CoopLocalViewCore::TheStamp();
    if (stamp.rows != nullptr && stamp.rows(view, r0, r1, r3, site)) return true;   // (a stamped build: its rows)
    const CoopLocalViewMgr::Plan plan = CoopLocalViewMgr::Manager().Latest();
    // Native: each view is drawn into its own part by the engine; nothing is squeezed.
    return plan.screen == CoopLocalViewMgr::Screen::Split && plan.route == CoopLocalViewMgr::Route::Native;
}

bool Shift(float out[2]) {
    if (!Live() || out == nullptr) return false;
    const CoopLocalViewMgr::Plan plan = CoopLocalViewMgr::Manager().Latest();
    if (plan.screen != CoopLocalViewMgr::Screen::Split || plan.route != CoopLocalViewMgr::Route::Native) return false;
    out[0] = out[1] = 0.0f;
    return true;
}

bool Layout(int out[2]) {
    if (!Live() || out == nullptr) return false;
    // Mine ONLY while the screen is split by the native route and the native driver is armed (LayoutAnswer in
    // coop_local_view_core.h). Whole, poc, alt and LICHII_COOP_LOCAL_NATIVE_ARM=0: not mine, so the layer research's
    // own board (Cam2Board().Layout) answers exactly as before this file.
    Parts& p = P();
    return CoopLocalViewCore::LayoutAnswer(CoopLocalViewMgr::Manager().Latest(), p.driver.Sw().armed, p.reports.Ever(), out);
}

std::string NoticeText() {
    if (!Live()) return {};
    Parts& p = P();
    const double now_s = Seconds(p.started, std::chrono::steady_clock::now());
    std::lock_guard lk(p.mu);
    return now_s < p.notice_until ? p.notice : std::string();   // (its own clock: no line outlives its 5 s)
}

// The host calls hos_coop_stop from its exit handler, on a thread that is neither the calc nor a view thread, while
// those may still be inside Frame or a hook. So nothing of the manager, the feed, the driver or the guest is touched
// here: a flag that makes every entry return, and the stage file's clean=1 (a file of its own, under g_stage_mu;
// written through a StageFile of this call, so no Parts is made or read on this thread). Layer 1 is left as it is:
// the process is ending. A frame already past its first line may finish; it only ever raises the stage, never
// clears clean.
void Shutdown() {
    if (!Enabled()) return;
    g_stopped.store(true, std::memory_order_release);
    CoopLocalNative::StageFile(StatePath()).Clean();
}

}  // namespace CoopLocalViews

// ---- exports asked by the renderer (found with dlsym) ----------------------------------------------------------------

// STATE. Any thread; lock-free (polled once per present in every game mode). 0: no local co-op state (treat as WHOLE).
COOP_HOOKSHOT_EXPORT int hos_coop_local_view_state(HosCoopViewState* out) {
    if (!CoopLocalViews::Enabled() || CoopLocalViews::Stopped()) return 0;
    return CoopLocalViewCore::FillState(CoopLocalViewMgr::Manager().Latest(), CoopLocalViewCore::TheStamp(), out);
}

// REPORT. The renderer's presentation thread. Stored; returns at once.
COOP_HOOKSHOT_EXPORT void hos_coop_local_view_report(const HosCoopViewReport* report) {
    if (!CoopLocalViews::Enabled() || CoopLocalViews::Stopped() || report == nullptr) return;
    CoopLocalViews::P().reports.Put(report);
    const CoopLocalViewCore::Stamp& stamp = CoopLocalViewCore::TheStamp();
    if (stamp.report != nullptr) stamp.report(report);
}
