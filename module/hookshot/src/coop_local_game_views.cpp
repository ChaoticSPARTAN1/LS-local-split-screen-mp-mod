// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen with an upscaler per view: the module's stamping half, fitted into the view manager's seam
// (Coop/plans/fsr4-split/03-plan-final.md sections 3.2, 5; Coop/plans/SPLIT-CONTRACT.md version 4.1, section 1 and
// the row "File names": this file and lichii/hook/coop_local_viewtag.h are the FSR 4 plan's). Credit: ChaoticSPARTAN1.
//
// A patch on top of the view manager's series. It edits none of that series' sources: at the module's load it fills
// CoopLocalViewCore::TheStamp() (coop_local_view_core.h), and the view manager's own calls do the rest:
//   may_stamp   CALC thread, once per calc frame   the handshake's answer; also this file's clock and its test file
//   note_build  VIEW thread, once per view build    stamped or squeezed, the serial, the cut, the two row elements
//   rows        FILL thread, the row hook           the latch finds the build; elements [0][2] and [1][2] are written
//   fill_state  any thread (the renderer's poll)    upscaler, unsqueezed, code_q, stamped[]
//   report      the renderer's presentation thread  stored; the acknowledgement watch
//   cut, reset, upscaler   CALC thread
// and one export of its own: hos_coop_local_view_ring (bring-up cross-check, it decides nothing).
//
// OFF unless the start can ever stamp: LICHII_COOP_LOCAL_UPSCALER=fsr4 (or `game`), a test file named by
// LICHII_COOP_LOCAL_UPSCALER_FILE, or the default's switch LICHII_COOP_LOCAL_UPSCALER_DEFAULT=fsr4 (Phase 2: "FSR 4 is
// the default in split", set by the engine agent in the split launcher's environment after the round that proves the
// engine draw). Without one of them the seam stays null and the module is the view manager's own, byte for byte in
// behaviour (its Smooth, its native research rounds). The view manager itself is off unless its own switches ask
// (coop_local_view_exports.h), so a launch with no switch at all never reaches any of this.
// While the code is in, the Local co-op page shows the row "Upscaler in split" (coop_local_view_row.h): FSR 4 or
// Smooth, what runs now and why, saved as coop-options.ini `split_upscaler`. The environment and the test file count
// over the row and show it fixed.
// Other switches: LICHII_COOP_LOCAL_UPSCALER=smooth (never stamps), LICHII_COOP_LOCAL_JITTER=0 (the code alone),
// LICHII_COOP_LOCAL_ACK=<n> (builds a player may be ahead of the renderer's acknowledgement, default 4),
// LICHII_COOP_LOCAL_STALE_GUARD=0 (an old stamped build may decide a fill again after the stamping ended: the fault
// "Smooth after FSR 4 is still FSR 4" of batch 2, kept only to show it; default: guarded).
// fsr4-drop (batch 4's "the renderer stopped acknowledging" after a scene change):
// LICHII_COOP_LOCAL_IDLE_GUARD=0 (default on; off: a part-shaped fill no build was noted for counts against the
// renderer again, also when no stamped build is owed one), LICHII_COOP_LOCAL_FSR4_REARM=0 (default on; off: a loss
// waits 600 calc frames again and the third ends FSR 4 for the session), LICHII_COOP_LOCAL_ACK_GRACE=<frames> (default
// 120; 0: the acknowledgement is judged at once after a return to the split, as before; at most 600),
// LICHII_COOP_LOCAL_ACK_STILL=1 (default OFF, counted for the log only; on: an acknowledgement that stands still ahead
// of the serials is a loss).
// rc2r1-fsr-qs (B103, FSR 4 lost at every quick-swap opening): LICHII_COOP_LOCAL_FSR4_DRAWN=0 (default on; off: the
// acknowledgement watch waits for every stamped build again, also for the builds of a carousel that the game never draws,
// and each carousel of more than a moment is a loss, as in RC2.1). Lines: "views: undrawn: ..." when the game stops and
// starts drawing the stamped builds (the round counts them against the carousel openings).
//
// Only builds of the alternate route are stamped.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <fmt/format.h>

#include "common/logging.h"
#include "coop_local_camfeed.h"
#include "coop_local_smooth_route.h"   // (smooth-flicker)
#include "coop_local_split.h"
#include "coop_local_view_core.h"
#include "coop_local_view_exports.h"
#include "coop_local_view_row.h"
#include "coop_local_viewmgr.h"
#include "coop_local_viewtag.h"
#include "coop_local_boss_camera.h"
#include "coop_local_viewtag_feed.h"
#include "coop_runtime.h"
#include "hos_coop_local_views2.h"

#define COOP_HOOKSHOT_EXPORT extern "C" __attribute__((visibility("default")))

namespace {

using CoopLocalViewTag::ViewStamp;

ViewStamp& S() {
    static ViewStamp s;
    return s;
}

// What the start said, read once.
struct Start {
    std::string env_word, file;
    bool has_env = false, has_file = false, could = false;
    bool env_decides = false;   // the environment's word is a known one: the row is fixed by it
    CoopLocalViewTag::Upscaler fallback = CoopLocalViewTag::kDefault;   // LICHII_COOP_LOCAL_UPSCALER_DEFAULT
    ViewStamp::Config config;
};
const Start& TheStart() {
    static const Start st = [] {
        Start s;
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_UPSCALER")) s.env_word = v, s.has_env = true;
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_UPSCALER_FILE")) s.file = v, s.has_file = *v != '\0';
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_JITTER")) s.config.jitter = std::strcmp(v, "0") != 0;
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_ACK")) {
            const int n = std::atoi(v);
            if (n >= 1 && n <= 64) s.config.ack_limit = n;
        }
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_STALE_GUARD")) s.config.stale_guard = std::strcmp(v, "0") != 0;
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_IDLE_GUARD")) s.config.idle_guard = std::strcmp(v, "0") != 0;
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_FSR4_REARM")) s.config.rearm = std::strcmp(v, "0") != 0;
        // (default off: only a word that says "on" turns the loss on; anything else leaves the count for the log)
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_ACK_STILL")) s.config.ack_still = std::strcmp(v, "1") == 0;
        // (rc2r1-fsr-qs: on unless "0"; the stamp code itself runs only in a local split with player 2 seated)
        {
            const char* v = std::getenv("LICHII_COOP_LOCAL_FSR4_DRAWN");
            s.config.drawn_only = v == nullptr || std::strcmp(v, "0") != 0;
        }
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_ACK_GRACE")) {
            char* end = nullptr;
            const long n = std::strtol(v, &end, 10);
            if (end != v && n >= 0 && n <= static_cast<long>(CoopLocalViewTag::kAckGraceMost)) s.config.ack_grace = static_cast<int>(n);
        }
        s.fallback = CoopLocalViewTag::DefaultFrom(std::getenv("LICHII_COOP_LOCAL_UPSCALER_DEFAULT"));
        s.env_decides = s.has_env && CoopLocalViewTag::ParseWord(s.env_word).has_value();
        s.could = CoopLocalViewTag::CouldStamp(s.has_env ? s.env_word.c_str() : nullptr, s.has_file, nullptr, s.fallback);
        // (smooth-flicker: Smooth by the stamped route; LICHII_COOP_LOCAL_SMOOTH_ROUTE=poc: Smooth squeezed, as before.
        //  The code is then in whatever the choice: Smooth is stamped too)
        s.config.smooth_alt = CoopLocalSmoothRoute::FromEnv();
        s.could = s.could || s.config.smooth_alt;
        return s;
    }();
    return st;
}

// The saved word of the row (coop-options.ini `split_upscaler`): -1 none, else the Upscaler's number. And whether the
// test file's word decides now (the row is then fixed, as by the environment).
std::atomic<int> g_saved{-1};
std::atomic<bool> g_file_decides{false};

const char* SavedWord() {
    const int v = g_saved.load(std::memory_order_relaxed);
    return v < 0 ? nullptr : CoopLocalViewTag::Word(static_cast<CoopLocalViewTag::Upscaler>(v));
}

// CALC thread. The test file's word, every 10 calc frames (A/B in one launch; the plan says every 30 steps and also
// "squeezed within 0.3 s" of a mid-run switch: 10 frames keeps the second promise; "switched off mid-run by the test
// file"). A file that is missing, empty or holds no known word leaves the environment's word in charge.
void PollChoice(std::uint64_t calc) {
    const Start& st = TheStart();
    if (!st.has_file || calc % 10 != 0) return;
    char word[64] = {};
    bool have = false;
    if (std::FILE* f = std::fopen(st.file.c_str(), "rb")) {
        have = std::fread(word, 1, sizeof word - 1, f) > 0;
        std::fclose(f);
    }
    const CoopLocalViewTag::Choice c = CoopLocalViewTag::Resolve(st.has_env ? st.env_word.c_str() : nullptr,
                                                                 have ? word : nullptr, SavedWord(), st.fallback);
    g_file_decides.store(have && CoopLocalViewTag::ParseWord(word).has_value(), std::memory_order_relaxed);
    if (c.value == S().ChoiceNow()) return;
    S().SetChoice(c.value);
    LOG_INFO(Core, "coop: local co-op: views: upscaler in split: {} (the test file)", CoopLocalViewTag::Word(c.value));
}

// CALC thread. One line when the views change between stamped and squeezed, with the reason; the counts beside it.
void Say(std::uint64_t calc) {
    static int said_running = -1, said_why = 0, lines = 0;
    static std::uint64_t said_stamped = 0;
    int why = 0;
    const bool running = S().Running(&why);
    const bool fsr4 = S().EffectiveChoice() == CoopLocalViewTag::Upscaler::kFsr4;
    const CoopLocalViewTag::Stats n = S().Counts();
    const bool change = said_running != (running ? 1 : 0) || (!running && fsr4 && why != said_why);
    static std::uint64_t said_fills = 0;
    // (also while squeezed: fills still counted as stamped there are the fault the stale guard is for)
    // (fsr4-drop, review: and when a fill was left alone, counted as nobody's, or the acknowledgement stood still: a
    //  split that stamps nothing moves none of the first two, and it must not be silent)
    static std::uint64_t said_idle = 0, said_unmatched = 0, said_still = 0;
    const bool count = calc % 600 == 0 && (n.builds_stamped != said_stamped || n.fills != said_fills || n.idle != said_idle ||
                                           n.unmatched != said_unmatched || n.still != said_still);
    // (fsr4-drop) Nothing about a loss is silent: when a wait is cut short or a loss is cleared, one line with the
    // reason; and how long FSR 4 was away, once it stamps again (the round counts these: BUILD-READY.md).
    static std::uint64_t said_rearms = 0, lost_at = 0;
    static int said_losses = 0;
    if (n.losses != said_losses) {   // (down to 0: FSR 4 was picked again on the row)
        if (n.losses > said_losses && lost_at == 0) lost_at = calc;
        said_losses = n.losses;
    }
    if (n.rearms != said_rearms && lines < 2000) {
        said_rearms = n.rearms, lines++;
        LOG_INFO(Core, "coop: local co-op: views: FSR 4 re-armed ({}): tried again in {} calc frames (loss {} in a row)",
                 CoopLocalViewTag::RearmText(S().RearmWhy()), S().RetryIn(), S().Row());
    }
    // (review) The guard's bound was passed: the split goes on with no build noted. Said at once, at most once a second.
    static std::uint64_t said_over = 0, over_at = 0;
    if (n.idle_over != said_over && (over_at == 0 || calc - over_at >= 60) && lines < 2000) {
        said_over = n.idle_over, over_at = calc, lines++;
        LOG_INFO(Core, "coop: local co-op: views: fills came with no build noted for more than {} in a row while the plan says a "
                       "stamped split: they count against the renderer from here ({} so far, no build {})",
                 CoopLocalViewTag::kIdleMost, n.idle_over, n.unmatched);
    }
    // (review) One line per return to the split, when its grace is over: what the renderer had acknowledged by then.
    static std::uint64_t said_returns = 0, back_at = 0;
    if (n.returns != said_returns) said_returns = n.returns, back_at = calc;
    if (back_at != 0 && S().GraceLeft() == 0) {
        if (fsr4 && lines < 2000) {
            lines++;
            LOG_INFO(Core, "coop: local co-op: views: the split came back {} calc frames ago, the acknowledgement was not judged "
                           "until now: stamped {} {} acknowledged {} {}, {}",
                     calc - back_at, S().Stamped(0), S().Stamped(1), S().Acked(0), S().Acked(1),
                     running ? "FSR 4 runs" : "squeezed");
        }
        back_at = 0;
    }
    // (rc2r1-fsr-qs) The game stopped drawing the stamped builds (a quick-swap carousel over a held picture) and drew
    // them again. One line each, so the round can match them to the carousel's "open" and "gone" lines and see that no
    // loss came between them.
    static std::uint64_t said_ubegun = 0, said_uended = 0;
    if (n.undrawn_begun != said_ubegun && lines < 2000) {
        said_ubegun = n.undrawn_begun, lines++;
        LOG_INFO(Core, "coop: local co-op: views: undrawn: builds are stamped but the game draws none of them (a menu over a "
                       "held picture, the quick swap's carousel): the acknowledgement waits for drawn builds only, {} "
                       "(stamped {} {}, drawn {} {}, acknowledged {} {}; stretch {})",
                 running ? "FSR 4 runs" : "squeezed", S().Stamped(0), S().Stamped(1), S().Drawn(0), S().Drawn(1), S().Acked(0),
                 S().Acked(1), n.undrawn_begun);
    }
    if (n.undrawn_ended != said_uended && lines < 2000) {
        said_uended = n.undrawn_ended, lines++;
        LOG_INFO(Core, "coop: local co-op: views: undrawn: the game draws the views again after {} calc frames with none, {}; "
                       "nothing stamped before the first drawn build is waited for (stamped {} {}, drawn {} {}, acknowledged "
                       "{} {}; floors set {}, losses {})",
                 S().UndrawnLast(), running ? "FSR 4 kept" : "squeezed", S().Stamped(0), S().Stamped(1), S().Drawn(0),
                 S().Drawn(1), S().Acked(0), S().Acked(1), n.undrawn_floors, n.losses);
    }
    if (running && lost_at != 0 && lines < 2000) {
        lines++;
        LOG_INFO(Core, "coop: local co-op: views: FSR 4 is back {} calc frames after the loss ({} losses so far)", calc - lost_at,
                 n.losses);
        lost_at = 0;
    }
    if ((!change && !count) || lines >= 2000) return;
    lines++, said_running = running ? 1 : 0, said_why = why, said_stamped = n.builds_stamped, said_fills = n.fills;
    said_idle = n.idle, said_unmatched = n.unmatched, said_still = n.still;
    // (the new counts are at the END of the line: the round tools read the line's first part by its words)
    std::string loss;
    if (!running && fsr4 && why == ViewStamp::kWhyLost)
        loss = S().WillRetry() ? fmt::format("; cause: {}; tried again in {} calc frames (loss {} in a row)",
                                             CoopLocalViewTag::LossText(S().LossWhy()), S().RetryIn(), S().Row())
                               : fmt::format("; cause: {}; NOT tried again in this session (LICHII_COOP_LOCAL_FSR4_REARM=0)",
                                             CoopLocalViewTag::LossText(S().LossWhy()));
    LOG_INFO(Core, "coop: local co-op: views: {}; builds stamped {} squeezed {}, fills {} (late {}, no build {}), stamped "
                   "{} {} acknowledged {} {}, reports {}, losses {}, old builds left alone {}, nobody's fills left alone {}, "
                   "re-arms {}, nobody's fills counted {}, acknowledgement stood still {}, returns {} (judged at once {}), "
                   "undrawn stretches {} (ended {}){}",
             running ? (fsr4 ? "the module stamps (FSR 4 per view)" : "the module stamps (Smooth: each view stretched, the stamped route)")
                     : !fsr4 ? "squeezed: Smooth is chosen"
                             : std::string("squeezed: ") + CoopLocalViewTag::WhyText(why),
             n.builds_stamped, n.builds_squeezed, n.fills, n.late, n.unmatched, S().Stamped(0), S().Stamped(1), S().Acked(0),
             S().Acked(1), n.reports, n.losses, n.stale, n.idle, n.rearms, n.idle_over, n.still, n.returns,
             n.returns_judged, n.undrawn_begun, n.undrawn_ended, loss);
}

// ---- the seam's functions ------------------------------------------------------------------------------------------

bool MayStamp() {   // CALC thread, once per calc frame
    static std::uint64_t calc = 0;
    if (calc++ == 0) {
        const Start& st = TheStart();
        LOG_INFO(Core, "coop: local co-op: views: the stamp code is in (upscaler in split {}{}; the default is {}{}; jitter "
                       "{}; acknowledgement limit {}; test file {}; alternate route only)",
                 CoopLocalViewTag::Word(S().ChoiceNow()), st.has_env ? ", by LICHII_COOP_LOCAL_UPSCALER" : "",
                 CoopLocalViewTag::Word(st.fallback),
                 st.fallback == CoopLocalViewTag::Upscaler::kFsr4 ? " (LICHII_COOP_LOCAL_UPSCALER_DEFAULT)" : "",
                 st.config.jitter ? "on" : "off (LICHII_COOP_LOCAL_JITTER=0)", st.config.ack_limit, st.has_file ? "set" : "none");
        LOG_INFO(Core, "coop: local co-op: views: Smooth in split: {}",
                 st.config.smooth_alt ? "the stamped route when the renderer takes it (each view stretched, no jitter; "
                                        "LICHII_COOP_LOCAL_SMOOTH_ROUTE=poc: squeezed)"
                                      : "squeezed, as before (LICHII_COOP_LOCAL_SMOOTH_ROUTE=poc)");
        if (!st.config.stale_guard)
            LOG_INFO(Core, "coop: local co-op: views: LICHII_COOP_LOCAL_STALE_GUARD=0: an old stamped build may decide a fill "
                           "after the stamping ended (Smooth can stay unsqueezed)");
        LOG_INFO(Core, "coop: local co-op: views: after a loss FSR 4 is {}; nobody's fills {}; an acknowledgement ahead of "
                       "the serials is {}; after a return to the split the acknowledgement is {}",
                 st.config.rearm ? "tried again after 45 calc frames, doubled for each loss in a row up to 600, never given up"
                                 : "tried again after 600 calc frames and given up at the third (LICHII_COOP_LOCAL_FSR4_REARM=0)",
                 st.config.idle_guard ? "are today's while no stamped build is owed one, 4 in a row at most"
                                      : "count against the renderer (LICHII_COOP_LOCAL_IDLE_GUARD=0)",
                 st.config.ack_still ? "a loss when it stands still (LICHII_COOP_LOCAL_ACK_STILL=1)"
                                     : "trusted, standing still is counted only",
                 S().GraceTicks() != 0 ? fmt::format("not judged for {} calc frames", S().GraceTicks())
                                       : std::string("judged at once (LICHII_COOP_LOCAL_ACK_GRACE=0)"));
        LOG_INFO(Core, "coop: local co-op: views: the acknowledgement waits for {}",
                 st.config.drawn_only ? "the builds the game drew only (a quick-swap carousel that draws no world costs no "
                                        "FSR 4; LICHII_COOP_LOCAL_FSR4_DRAWN=0: every stamped build)"
                                      : "every stamped build, drawn or not (LICHII_COOP_LOCAL_FSR4_DRAWN=0)");
    }
    PollChoice(calc);
    const bool arena = CoopLocalBossCamera::arena.load(std::memory_order_relaxed);
    if (arena != S().NativeSplit()) {
        S().SetNativeSplit(arena);
        LOG_INFO(Core, "coop: local co-op: Gohma arena: {}", arena ? "holding Smooth split" : "restoring saved upscaler");
    }
    S().Tick();
    Say(calc);
    return S().MayStamp();
}

void NoteBuild(const CoopLocalCamFeed::BuildNote& note) {   // VIEW thread
    if (note.player != 0 && note.player != 1) return;
    using CoopLocalViewMgr::Route;
    if (note.stamp && note.route == Route::Native) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true))
            LOG_INFO(Core, "coop: local co-op: views: builds of the native route are not stamped in this build (the "
                           "alternate route only)");
    }
    S().NoteBuild(CoopLocalViewTag::FromNote(note));
}

void Cut(int player) { S().Cut(player); }
void Reset() { S().Reset(); }
int UpscalerNow() { return static_cast<int>(S().ChoiceNow()); }

void FillState(HosCoopViewState* s) {   // any thread; only the FSR 4 plan's four fields
    if (s == nullptr) return;
    S().FillState(&s->upscaler, &s->unsqueezed, &s->code_q, s->stamped);
}

void Report(const HosCoopViewReport* r) {   // the renderer's presentation thread
    if (r == nullptr || r->size < 2 * sizeof(std::uint32_t) || r->version != HOS_COOP_VIEW_STATE_VERSION) return;
    HosCoopViewReport copy{};   // (an older renderer's shorter report: what it does not carry reads as 0, "not ready")
    std::memcpy(static_cast<void*>(&copy), static_cast<const void*>(r), r->size < sizeof copy ? r->size : sizeof copy);
    S().Report(copy);
}

// FILL thread, asked only for a part-shaped fill that found no build while builds are stamped (ViewStamp::Stamp,
// "nobody's build"): whether the plan of now is a stamped split at all.
// coop_local_viewmgr.h says of Latest() "the ratio hook and the fill never call it": that rule is about a BUILD's
// plan, which is latched once in the build's note so a plan stepped between a build and its fill changes nothing for
// it. This fill has no build and so no note: there is nothing latched to read, and the question is about now. Latest()
// is the seqlock read any thread may make (the renderer's poll makes it every present); it decides only between
// "today's lines" and "counted", never a build's player, cut or rows.
bool PlanStamps() {
    const CoopLocalViewMgr::Plan plan = CoopLocalViewMgr::Manager().Latest();
    return plan.screen == CoopLocalViewMgr::Screen::Split && plan.stamped && plan.route == CoopLocalViewMgr::Route::Alt;
}

// FILL thread: the row hook. True: the build is not squeezed here (its rows were stamped, or left as the game made
// them), so today's squeeze must not run. False: today's lines run unchanged.
bool Rows(std::uint64_t view, float* r0, float* r1, const float* r3, int site) {
    static std::atomic<std::uint64_t> site_view{0};   // (the view site 0 answered for; sites 1 and 2 follow it)
    if (site == 0) {
        site_view.store(0, std::memory_order_relaxed);
        if (r0 == nullptr || r1 == nullptr || r3 == nullptr || !CoopLocalSplit::PerspectiveW(r3)) return false;
        float m[12];
        CoopLocalSplit::Vec3 eye{};
        const bool read = view != 0 && CoopRuntime::Read(view, m, sizeof m);
        if (read) eye = CoopLocalSplit::ViewEye(m);
        int player = -1;
        if (S().Stamp(read ? eye.data() : nullptr, r0, r1, &player, PlanStamps) == ViewStamp::kToday) return false;
        site_view.store(view, std::memory_order_relaxed);
        return true;
    }
    if (view == 0 || view != site_view.load(std::memory_order_relaxed)) return false;
    return S().Again(r0, r1, nullptr) != ViewStamp::kToday;
}

// The seam is filled while the module loads, before any of its threads runs.
struct Install {
    Install() {
        const Start& st = TheStart();
        if (!st.could) return;
        S().Configure(st.config);
        S().SetChoice(
            CoopLocalViewTag::Resolve(st.has_env ? st.env_word.c_str() : nullptr, nullptr, SavedWord(), st.fallback).value);
        CoopLocalViewCore::Stamp& seam = CoopLocalViewCore::TheStamp();
        seam.may_stamp = MayStamp;
        seam.note_build = NoteBuild;
        seam.cut = Cut;
        seam.fill_state = FillState;
        seam.report = Report;
        seam.upscaler = UpscalerNow;
        seam.rows = Rows;
        seam.reset = Reset;
    }
};
const Install g_install;

}  // namespace

// ---- the row "Upscaler in split" (coop_local_view_row.h) -----------------------------------------------------------

namespace CoopLocalViewRow {

State Get(bool seated) {
    State r;
    const Start& st = TheStart();
    if (!st.could) return r;   // (the code is not in: no row)
    int why = 0;
    const bool stamping = S().Running(&why);
    const CoopLocalViewTag::Upscaler choice = S().ChoiceNow();
    if (S().NativeSplit() && seated) {
        r.shown = true;
        r.fixed = true;
        r.value = "Smooth";
        r.help = "Smooth is active in the Gohma arena. Your selection returns outside the room.";
        return r;
    }
    r.shown = true;
    r.fixed = st.env_decides || g_file_decides.load(std::memory_order_relaxed);
    r.fsr4 = choice == CoopLocalViewTag::Upscaler::kFsr4;
    r.value = CoopLocalViewTag::RowValue(choice, seated, stamping);
    r.help = CoopLocalViewTag::RowHelp(choice, r.fixed, seated, stamping, why);
    return r;
}

void SetSaved(const std::string& word, bool at_boot) {
    const Start& st = TheStart();
    const auto u = CoopLocalViewTag::ParseWord(word);
    g_saved.store(u ? static_cast<int>(*u) : -1, std::memory_order_relaxed);
    if (!st.could) return;   // (kept for nothing: without the code the saved word decides nothing)
    if (g_file_decides.load(std::memory_order_relaxed)) return;   // (the test file's word counts until it goes)
    const CoopLocalViewTag::Choice c =
        CoopLocalViewTag::Resolve(st.has_env ? st.env_word.c_str() : nullptr, nullptr, SavedWord(), st.fallback);
    if (c.value == S().ChoiceNow()) return;
    S().SetChoice(c.value);   // (FSR 4 picked again: what gave up before is tried again, ViewStamp::SetChoice)
    LOG_INFO(Core, "coop: local co-op: views: upscaler in split: {} ({})", CoopLocalViewTag::Word(c.value),
             at_boot ? "saved, coop-options.ini split_upscaler" : "the Local co-op page's row");
}

}  // namespace CoopLocalViewRow

// RING (bring-up cross-check only, the renderer's RX_VK_SPLIT_RING_CHECK=1): the player the module last wrote these
// exact projection elements for, or -1 when not among its last 64 builds. Any thread. It decides nothing.
COOP_HOOKSHOT_EXPORT int hos_coop_local_view_ring(float p02, float p12) {
    if (!TheStart().could || !CoopLocalViews::Enabled() || CoopLocalViews::Stopped()) return -1;
    return S().Ring(p02, p12);
}
