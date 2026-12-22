// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen with an upscaler per view: the module's stamping half (Coop/plans/fsr4-split/03-plan-final.md
// sections 2, 3.2, 4.2, 5, 6; Coop/plans/SPLIT-CONTRACT.md version 4.1, section 1 and the rows "Identity of a frame",
// "Who a build belongs to", "Handshake"). Credit: ChaoticSPARTAN1.
//
// The contract gives this file to the FSR 4 plan. It arrives as a patch ON TOP of the view manager's series
// (coop_local_view_core.h has the seam, CoopLocalViewCore::Stamp); hookshot/src/coop_local_game_views.cpp fills that
// seam from the object below. Plain logic in here: no game memory, no hooks, no logging, no renderer call.
// tests/lichii/local_viewtag_test.cpp checks it.
//
// The module's part:
//   - the player's choice (FSR 4 / Smooth) and, per view build, whether it is squeezed (today) or stamped;
//   - the handshake: a build is only stamped while the renderer's last report says ready for this output and layout,
//     and stamping stops at once when the renderer stops acknowledging builds or stops reporting;
//   - each player's own jitter sequence, advanced once per VIEW BUILD (not per uniform fill);
//   - the view code of each build (player, cut, serial mod 8) inside the projection's element [1][2].
//
// Threads: NoteBuild on the view-build thread (the camera answer); Stamp / Again on the thread that fills the
// uniform buffers (the row hook); Report on the renderer's presentation thread; SetChoice, Cut, Tick and Reset on the
// module's calc thread. BuildLatch has its own mutex (held for a few loads and stores); the rest is atomics.
//
// Limits, said here so nobody reads more into it:
//   - only builds of the ALTERNATE route are stamped. What the native route needs (contract section 6 item 4: the
//     calc frame as jitter index, the fill view's address as the latch's first key, both builds of a frame stamped)
//     is not written;
//   - Phase 2: a renderer that draws views with FSR 4 reports each view's phase count and scene size, and the jitter
//     below then runs (each player's own Halton sequence, one step per stamped view build). With a renderer that
//     reports phases 0 (batch 1's, or RX_VK_SPLIT_ENGINE=off) the element [0][2] is 0 and [1][2] the code alone.
//     The jitter path is unit tested; before Phase 2's round it has never run in the game.
//   - Phase 2 also adds the default's switch (DefaultFrom) and the row's words (RowValue, RowWhy, RowHelp); the row
//     is drawn by the Local co-op page (hookshot/src/coop_pause_menu.cpp) only while this code is in.
//
// fsr4-drop (batch 4's defect "after a scene change the renderer stopped acknowledging, Smooth for 5-15 s or for good";
// Coop/work-split/fsr4-drop/BUILD-READY.md). Three rules, each with its own off-switch:
//   - a fill no build was noted for is not a fault of the renderer while no stamped build is owed its fills (the
//     squeezed route's own build on the frame the plan lags behind, at the end of a load): today's lines, not counted
//     (Config::idle_guard, LICHII_COOP_LOCAL_IDLE_GUARD=0);
//   - a loss never ends FSR 4 for the session: the wait is 45 calc frames, doubled for each loss in a row up to 600,
//     cut to 10 when the split comes back from a whole-picture moment, and a watchdog clears a loss nothing ended
//     (Config::rearm, LICHII_COOP_LOCAL_FSR4_REARM=0: 600 frames and three losses, as before);
//   - an acknowledgement that ran ahead of the serials can no longer hide a renderer that stopped routing
//     (Config::ack_still, LICHII_COOP_LOCAL_ACK_STILL=0).
//
// rc2r1-fsr-qs (B103, round rc2.1r1: every quick-swap opening of more than a moment lost FSR 4, 33 losses in rc2.1r1b
// + rc2.1r1c, every one inside a carousel window; Coop/work-split/rc2r1-fsr-qs/BUILD-READY.md). While a carousel is up
// the game draws no world at all (the host's own guess "state play -> menu", about 140 draws a frame against 1800 in
// play; the half that is not picking shows one frozen picture while its player walks on), yet the view manager stays
// split, so a view build is still noted and stamped every calc frame. None of those builds is ever FILLED (the counters
// fills, no build and nobody's fills all stand still while builds stamped climbs), so the renderer cannot acknowledge
// them, and the watch called that a loss within three reports. Rule (Config::drawn_only, LICHII_COOP_LOCAL_FSR4_DRAWN=0
// turns it off): the watch waits only for builds the game DREW (a stamped fill), never for builds it only built a
// camera for; and when a player's stamped fills come back after more than kMomentTicks calc frames with none, nothing
// stamped before the first drawn build is waited for (its floor, as when stamping starts again). A renderer that stops
// routing while the game draws is still lost exactly as before: the game's fills go on and its builds are owed.
#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "hos_coop_local_views2.h"

namespace CoopLocalViewTag {

// ---- the player's choice ---------------------------------------------------------------------------------------------

/// The row "Upscaler in split" (the shared header's numbers).
enum class Upscaler : int { kFsr4 = HOS_COOP_VIEW_UPSCALER_FSR4, kSmooth = HOS_COOP_VIEW_UPSCALER_SMOOTH };

/// The value while nothing else says one. kSmooth in the internal builds of Phases 1 and 2 (contract row "Default
/// of the row"). ChaoticSPARTAN1's decision "FSR 4 is the default in split as soon as it works, Smooth stays selectable" is
/// THIS constant set to kFsr4, together with the renderer's view_slots::kViewEngineBuilt; nothing else changes.
inline constexpr Upscaler kDefault = Upscaler::kSmooth;

inline const char* Word(Upscaler u) { return u == Upscaler::kFsr4 ? "fsr4" : "smooth"; }

/// "fsr4" and "game" (an earlier draft's word): kFsr4. "smooth": kSmooth. Blanks and line ends around the word are
/// ignored (the test file), letters in any case. Anything else: none.
inline std::optional<Upscaler> ParseWord(std::string_view w) {
    const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!w.empty() && blank(w.front())) w.remove_prefix(1);
    while (!w.empty() && blank(w.back())) w.remove_suffix(1);
    const auto is = [&](std::string_view word) {
        if (w.size() != word.size()) return false;
        for (std::size_t i = 0; i < w.size(); i++) {
            const char c = w[i] >= 'A' && w[i] <= 'Z' ? static_cast<char>(w[i] - 'A' + 'a') : w[i];
            if (c != word[i]) return false;
        }
        return true;
    };
    if (is("fsr4") || is("game")) return Upscaler::kFsr4;
    if (is("smooth")) return Upscaler::kSmooth;
    return std::nullopt;
}
inline Upscaler FromWord(const char* word) {
    return word != nullptr ? ParseWord(word).value_or(kDefault) : kDefault;
}

/// THE SWITCH for "FSR 4 is the default in split" (ChaoticSPARTAN1, 2026-11-19: as soon as it really works, Smooth stays
/// selectable). LICHII_COOP_LOCAL_UPSCALER_DEFAULT=fsr4 makes FSR 4 the value while nothing else says one; unset, or
/// any other word, leaves kDefault (Smooth). It is a DEFAULT, not a choice: the row is not fixed by it, and a saved
/// `split_upscaler = smooth` (the row, picked by the player) counts over it. The engine agent sets it in the split
/// launcher's environment only after the round that proves the engine draw (Coop/work-split/fsr4p2/BUILD-READY.md,
/// tools/fsr4-default.sh); kDefault itself is not edited.
inline Upscaler DefaultFrom(const char* default_word) {
    if (default_word == nullptr) return kDefault;
    const auto u = ParseWord(default_word);
    return u && *u == Upscaler::kFsr4 ? Upscaler::kFsr4 : kDefault;
}

/// What counts: the test file's word (LICHII_COOP_LOCAL_UPSCALER_FILE, read while the game runs), else the
/// environment's (LICHII_COOP_LOCAL_UPSCALER), else the saved key's (`split_upscaler`), else kDefault. A word that
/// is not one of the three known ones is skipped. `fixed`: the environment or the file decided, so the row is shown
/// fixed (contract row "Environment").
struct Choice {
    Upscaler value = kDefault;
    bool fixed = false;
    bool operator==(const Choice&) const = default;
};
/// `fallback`: the default of this start (DefaultFrom; kDefault when the switch is not set).
inline Choice Resolve(const char* env_word, const char* file_word, const char* saved_word, Upscaler fallback = kDefault) {
    if (file_word != nullptr)
        if (const auto u = ParseWord(file_word)) return {*u, true};
    if (env_word != nullptr)
        if (const auto u = ParseWord(env_word)) return {*u, true};
    if (saved_word != nullptr)
        if (const auto u = ParseWord(saved_word)) return {*u, false};
    return {fallback, false};
}
/// Whether this start can ever stamp a build: a test file is named, or the choice at the start is FSR 4. When it
/// cannot, the seam is not filled at all and the module is byte for byte the view manager's own (its null seam).
/// With the default's switch on FSR 4 (`fallback`) it always can: the saved word is read after the module's load and
/// the row can pick FSR 4 at any time, so the code is in from the start (and squeezes while Smooth is chosen).
inline bool CouldStamp(const char* env_word, bool has_file, const char* saved_word, Upscaler fallback = kDefault) {
    return has_file || fallback == Upscaler::kFsr4 ||
           Resolve(env_word, nullptr, saved_word, fallback).value == Upscaler::kFsr4;
}

// ---- the view code (the same arithmetic as the renderer's view_slots.h; a test keeps them equal) ----------------------

inline constexpr float kCodeQ = 1.0f / 524288.0f;   // 2^-19 clip (== view_slots::kCodeQ)
inline constexpr int kCodeSpan = 64;                // (== view_slots::kCodeSpan)

/// code = 1 + player + 2 * cut + 4 * (serial mod 8): 1..32. Pre: player 0 or 1.
inline int Code(int player, bool cut, std::uint32_t serial) {
    return 1 + (player & 1) + (cut ? 2 : 0) + 4 * static_cast<int>(serial & 7u);
}

/// Element [1][2] for a build: the jitter rounded to a multiple of 64 q, plus code * q. The result is what goes into
/// the row AND what the renderer reads back as the jitter, so the two cannot disagree.
/// Post: the renderer's decode of the result gives the same player, cut and serial mod 8;
///       |result - jitter| <= 64 q (0.05 px at 864 lines).
inline float EncodeP12(float jitter_y_clip, int code, float q = kCodeQ) {
    const double step = static_cast<double>(kCodeSpan) * static_cast<double>(q);
    return static_cast<float>(std::nearbyint(static_cast<double>(jitter_y_clip) / step) * step +
                              static_cast<double>(code) * static_cast<double>(q));
}

// ---- jitter ----------------------------------------------------------------------------------------------------------

/// Halton(base) at index i, as the host's dlss_halton (gpu/vk/dlss_math.h): the sequence single player uses.
inline float Halton(int i, int base) {
    float f = 1.0f, r = 0.0f;
    for (; i > 0; i /= base) {
        f /= static_cast<float>(base);
        r += f * static_cast<float>(i % base);
    }
    return r;
}
/// A build's jitter in pixels, each in [-0.5, 0.5): index (index % phases) + 1. phases < 1 reads as 1.
inline void JitterPixels(std::uint32_t index, int phases, float out[2]) {
    const int i = static_cast<int>(index % static_cast<std::uint32_t>(phases > 0 ? phases : 1)) + 1;
    out[0] = Halton(i, 2) - 0.5f;
    out[1] = Halton(i, 3) - 0.5f;
}
/// The clip offsets for the projection's third column: 2 * px / render size. 0 0 when the renderer wants none
/// (phases 0), reported no size yet, or jitter is off (LICHII_COOP_LOCAL_JITTER=0): the code alone goes into [1][2].
inline void JitterClip(std::uint32_t index, int phases, std::uint32_t render_w, std::uint32_t render_h, bool on, float out[2]) {
    out[0] = out[1] = 0.0f;
    if (!on || phases <= 0 || render_w == 0 || render_h == 0) return;
    float px[2];
    JitterPixels(index, phases, px);
    out[0] = 2.0f * px[0] / static_cast<float>(render_w);
    out[1] = 2.0f * px[1] / static_cast<float>(render_h);
}

// ---- one view build --------------------------------------------------------------------------------------------------

/// What the module decided for one view build, at the build (not at the uniform fill).
struct Build {
    bool valid = false;
    int player = 0;                  // from where the camera was answered, never from an eye distance
    std::uint32_t serial = 0;        // this player's stamped builds so far, rising by one (0: not stamped)
    bool stamped = false;            // unsqueezed and coded (false: squeezed, the rows get today's lines)
    bool cut = false;
    bool has_eye = false;            // the build's camera eye is known (for the match at the uniform fill)
    double eye[3]{};
    float ratio = 0.0f;              // the ratio the CPU projection was given for it (0: not known, not checked)
    float p02 = 0.0f, p12 = 0.0f;    // the two elements this build's rows get (fixed at the build)
    std::uint64_t order = 0;         // builds pushed before it, plus one
    std::uint32_t tick = 0;          // the calc frame count (ViewStamp::Tick) when it was noted: how old it is at a fill
};

/// The last builds, from the build thread to the uniform-fill thread.
///
/// Why: the player of a build is decided where the camera is answered. The row hook used to re-derive it from the
/// view's eye with a distance threshold, which takes one player's builds for the other's whenever the cameras come
/// close. Here the decision travels; the eye only finds the entry.
class BuildLatch {
public:
    static constexpr std::size_t kKeep = 64;   // (the ring cross-check looks at all of them)
    static constexpr std::size_t kLook = 8;    // (a fill looks at the newest 8)
    static constexpr double kNear = 0.01;      // 1 cm: the same camera, not a similar one

    void Push(Build b) {
        std::lock_guard lk(mu_);
        b.valid = true, b.order = ++order_;
        ring_[next_] = b;
        next_ = (next_ + 1) % kKeep;
        last_stamped_ = b.stamped, last_tick_ = b.tick;
    }
    /// The build a fill belongs to. `eye`: the view's eye at the fill (null: not known); `rows_ratio`: the rows'
    /// P[1][1] / P[0][0] (0: not checked).
    /// Rule: the NEWEST of the last 8 builds whose eye is within 1 cm of the fill's and whose ratio is the rows'
    /// (0.1 %). A build pushed without an eye is found only while it is the newest build (build order).
    /// Why the newest and not the oldest unfilled one: measured (Phase 0, probe 5, 3600 fills) a build has exactly
    /// two fills that pass the checks, both with its eye, and fills always come before the next build. So the newest
    /// match is the build being filled also when both cameras stand on one spot or the camera has not moved for
    /// seconds, and a build whose fill never came cannot shift every later fill by one. `*late` (optional) says the
    /// match was not the newest build of all: a count for the log, expected 0.
    /// False: no build fits (a reflection, a portrait, an empty latch, an eye that moved more than 1 cm between the
    /// build and the fill). What false means is ViewStamp::Stamp's to say.
    bool Match(const double* eye, float rows_ratio, Build* out, bool* late = nullptr) const {
        std::lock_guard lk(mu_);
        for (std::size_t i = 1; i <= kLook; i++) {
            const Build& e = ring_[(next_ + kKeep - i) % kKeep];
            if (!e.valid) break;
            if (e.ratio > 0.0f && rows_ratio > 0.0f && !(std::fabs(rows_ratio - e.ratio) <= 1e-3f * e.ratio)) continue;
            if (e.has_eye) {
                if (eye == nullptr || !Near(eye, e.eye)) continue;
            } else if (i != 1) {
                continue;
            }
            if (out != nullptr) *out = e;
            if (late != nullptr) *late = i != 1;
            return true;
        }
        return false;
    }
    /// Whether the build pushed last was stamped (false with an empty latch).
    bool LastStamped() const {
        std::lock_guard lk(mu_);
        return last_stamped_;
    }
    /// Whether the build pushed last is a stamped one that may still be owed a fill: it is at most `most` calc frames
    /// old at calc frame `now` (a build's own fills come before the next build: Phase 0, probe 5). False with an empty
    /// latch, after a squeezed build, and once the stamped builds have stopped coming (a load, a whole-picture
    /// moment): a part-shaped fill that finds no build then is nobody's that was stamped.
    bool Owed(std::uint32_t now, std::uint32_t most) const {
        std::lock_guard lk(mu_);
        return last_stamped_ && now - last_tick_ <= most;
    }
    /// Whether a fill of this shape could be a stamped build's: one of the last 8 builds is stamped and was given
    /// this ratio (0.1 %). A ratio that is not known (0, the fill's or a stamped build's) cannot say no: true.
    /// False for the whole picture's rows (a talk, a chest, a cutscene, a door: no view build is made for them, and
    /// the stamped builds have the part's ratio) and with no stamped build among the 8.
    bool StampedShape(float rows_ratio) const {
        std::lock_guard lk(mu_);
        for (std::size_t i = 1; i <= kLook; i++) {
            const Build& e = ring_[(next_ + kKeep - i) % kKeep];
            if (!e.valid) break;
            if (!e.stamped) continue;
            if (e.ratio <= 0.0f || !(rows_ratio > 0.0f) || std::fabs(rows_ratio - e.ratio) <= 1e-3f * e.ratio) return true;
        }
        return false;
    }
    /// The ring cross-check (hos_coop_local_view_ring): the player of the newest stamped build among the last 64
    /// that was given exactly these two floats, or -1. It decides nothing.
    int Ring(float p02, float p12) const {
        std::lock_guard lk(mu_);
        for (std::size_t i = 1; i <= kKeep; i++) {
            const Build& e = ring_[(next_ + kKeep - i) % kKeep];
            if (!e.valid) break;
            if (e.stamped && e.p02 == p02 && e.p12 == p12) return e.player;
        }
        return -1;
    }
    void Clear() {
        std::lock_guard lk(mu_);
        ring_ = {};
        next_ = 0, last_stamped_ = false, last_tick_ = 0;   // (order_ goes on: it is a count, nothing is keyed on it)
    }

private:
    static bool Near(const double a[3], const double b[3]) {
        const double dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return std::isfinite(dx + dy + dz) && dx * dx + dy * dy + dz * dz < kNear * kNear;
    }
    mutable std::mutex mu_;
    std::array<Build, kKeep> ring_{};
    std::size_t next_ = 0;
    std::uint64_t order_ = 0;
    bool last_stamped_ = false;
    std::uint32_t last_tick_ = 0;   // (the calc frame of the build pushed last)
};

// ---- the handshake ---------------------------------------------------------------------------------------------------

/// Whether a serial is later than another (they wrap after 2^32 builds; the difference is what counts).
inline bool Later(std::uint32_t a, std::uint32_t b) { return static_cast<std::int32_t>(a - b) > 0; }

/// Whether the renderer still routes the builds the module stamps. One writer: the presentation thread (Report).
struct AckWatch {
    /// Builds a player may be ahead of the renderer's acknowledgement (LICHII_COOP_LOCAL_ACK, default 4; Phase 0
    /// probe 5: the game is 0 builds ahead in 94 % of frames, 1 in 6 %, never more).
    int limit = 4;
    int over = 0;   // reports in a row with a player over the limit
    /// One report while the module stamps. `floor[p]`: the serial player p had when stamping last (re)started;
    /// builds up to it are never waited for (they were stamped before a stop and may never have been drawn).
    /// True after three reports over the limit without progress from a current view.
    bool Over(const std::uint32_t stamped[2], const std::uint32_t acked[2], const std::uint32_t floor[2],
              const std::array<bool, 2>& advanced = {}) {
        bool any = false, current = false;
        for (int p = 0; p < 2; p++) {
            const std::uint32_t base = Later(floor[p], acked[p]) ? floor[p] : acked[p];
            if (static_cast<std::int32_t>(stamped[p] - base) > limit) any = true;
            else if (advanced[p] && Later(acked[p], floor[p])) current = true;
        }
        // During Gohma one camera fell six builds behind while the other kept
        // presenting every other frame. Switching both to the squeezed route
        // interrupts the working view. NoteBuild still enforces each hard limit.
        over = any && !current ? over + 1 : 0;
        return over >= 3;
    }
};

inline constexpr std::uint32_t kRetryAfter = 600;   // calc frames after a loss before stamping is tried again (the longest wait)
inline constexpr int kMaxLosses = 3;                // (Config::rearm off only) losses after which a session stays squeezed
// ---- fsr4-drop: a loss is a wait, never the end (Config::rearm) ----
// Measured on batch 4's logs (rounds am1r2, am2, am0r4, f3r3): every loss was followed by a retry that held, and the
// only thing between the loss and FSR 4 was the 600 frames (11-16 s) or, after the third loss, nothing at all.
inline constexpr std::uint32_t kRetryFirst = 45;    // calc frames before the first retry (about 1 s)
inline constexpr std::uint32_t kRetryMost = kRetryAfter;   // the wait never grows past this
inline constexpr std::uint32_t kSteadyTicks = 300;  // a loss this long after stamping (re)started begins a new row
inline constexpr std::uint32_t kMomentTicks = 8;    // calc frames with no part-shaped fill: a whole-picture moment was
inline constexpr std::uint32_t kRearmSettle = 10;   // calc frames a split is given after such a moment before the retry
inline constexpr int kRearmRow = 3;                 // losses in a row from which a moment no longer shortens the wait
inline constexpr std::uint32_t kWatchdogTicks = kRetryMost + 120;   // a loss older than this is cleared whatever happened
// ---- fsr4-drop, review round: the guard's bound, the grace after a return to the split ----
/// Nobody's fills the guard may leave alone IN A ROW (no stamped fill and no whole-picture moment between them): two
/// builds, twice what the logs show per change of the picture (2 fills when the split is left, 2 when it is entered).
/// From the next one on they count against the renderer as before the guard, so a split that goes on with no build
/// noted is a loss after kIdleMost + kUnmatchedMost + 1 fills (four calc frames) and the row says what runs.
inline constexpr int kIdleMost = 4;
/// Calc frames after the split came back from a whole-picture moment in which the acknowledgement is not judged
/// (Config::ack_grace, LICHII_COOP_LOCAL_ACK_GRACE=<frames>, 0: off). Measured on batch 3's and 4's logs: every loss by
/// the acknowledgement (11 of 19 losses) came 0.2 - 2.1 s after such a return, each with the old watch's line "the
/// renderer did not take the split back (no depth probe for 1.5 s)" beside it, and in the two returns where the watch
/// could not see (the acknowledgement was ahead of the serials: am1 08:39:44, am1r3 10:55:13) the old watch's kick at
/// 1.5 s healed the split with no loss. The acknowledgement watch (5 builds, 3 reports: about 0.2 s) was less patient
/// than the renderer's own take-back. 120 calc frames are about 2.4 s at the 50 a second of these rounds: the 1.5 s,
/// the kick's 15 frames whole and 0.6 s after it. The second kick (3.85 s, 4 of the 11) is NOT inside it.
inline constexpr std::uint32_t kAckGrace = 120;
inline constexpr std::uint32_t kAckGraceMost = 600;   // (the switch's largest value)
/// Graces in a row with no acknowledgement of a build stamped since the first of them: the return itself and the old
/// watch's two kicks, which is the most any return of the logs needed. A further return is judged at once, so a
/// renderer that routes nothing cannot stay unjudged because the picture keeps going whole and coming back.
inline constexpr int kGraceRow = 3;
/// The wait after the `row`-th loss in a row: 45, 90, 180, 360, 600, 600, ... Pure.
inline constexpr std::uint32_t RetryWait(int row) {
    std::uint32_t w = kRetryFirst;
    for (int i = 1; i < row && w < kRetryMost; i++) w *= 2;
    return w < kRetryMost ? w : kRetryMost;
}
/// Why a loss was declared (ViewStamp::LossWhy; the log says it).
enum : int {
    kLossNone = 0,
    kLossAck = 1,       // a player's builds were more than the limit ahead of the acknowledgement on 3 reports in a row
    kLossFar = 2,       // a player was limit * kHardAhead builds ahead at a build (the renderer went silent)
    kLossNoBuild = 3,   // part-shaped fills found no build more than kUnmatchedMost times in a row
    kLossStill = 4      // the acknowledgement ran ahead of the serials and then stood still (Config::ack_still, default off)
};
inline const char* LossText(int why) {
    switch (why) {
    case kLossAck: return "its acknowledgement fell behind the stamped builds";
    case kLossFar: return "it acknowledged nothing while builds were stamped";
    case kLossNoBuild: return "fills came that no stamped build was noted for";
    case kLossStill: return "its acknowledgement stood still";
    default: return "none";
    }
}
/// Why a wait was cut short or a loss cleared (ViewStamp::RearmWhy).
enum : int { kRearmNone = 0, kRearmMoment = 1, kRearmWatchdog = 2 };
inline const char* RearmText(int why) {
    switch (why) {
    case kRearmMoment: return "the split came back from a whole-picture moment";
    case kRearmWatchdog: return "watchdog: the loss was older than its longest wait";
    default: return "none";
    }
}
inline constexpr std::uint32_t kReportStale = 120;  // calc frames without a report: the renderer counts as silent
inline constexpr int kHardAhead = 4;                // a player `limit * kHardAhead` builds ahead: lost at the build
inline constexpr int kUnmatchedMost = 2;            // part-shaped fills in a row that found no build while stamping
/// (fsr4-drop) Calc frames a stamped build may be owed its fills (BuildLatch::Owed): the same measure as kStaleTicks.
inline constexpr std::uint32_t kOwedTicks = 4;
/// Calc frames after which a stamped build in the latch no longer decides a fill once nothing is stamped any more.
/// A build's own fills come before the next build (Phase 0, probe 5), so a stamped build that is still owed a fill
/// when the calc tick ends the stamping is at most a frame or two old; 4 leaves room for a hitch. Older than that
/// it is a build of the stamped stretch BEFORE (see ViewStamp::Stamp, "an old build").
inline constexpr std::uint32_t kStaleTicks = 4;

/// Counts for the log (one line a second from the glue). Any thread reads.
struct Stats {
    std::uint64_t builds_stamped = 0, builds_squeezed = 0, fills = 0, late = 0, unmatched = 0, reports = 0;
    std::uint64_t stale = 0;   // fills that matched an OLD stamped build while nothing is stamped: left to today's lines
    std::uint64_t idle = 0;    // (fsr4-drop) part-shaped fills no build was noted for while none was owed: today's lines
    std::uint64_t rearms = 0;  // (fsr4-drop) waits cut short by a whole-picture moment, losses cleared by the watchdog
    std::uint64_t idle_over = 0;   // (fsr4-drop) nobody's fills past kIdleMost in a row: counted against the renderer (in `unmatched` too)
    std::uint64_t still = 0;   // (fsr4-drop) times the acknowledgement stood still ahead of the serials while that is not a loss
    std::uint64_t returns = 0; // (fsr4-drop) returns of the split from a whole-picture moment that began a grace
    std::uint64_t returns_judged = 0;   // (fsr4-drop) returns that began none: kGraceRow graces before them saw no acknowledgement
    // (rc2r1-fsr-qs, Config::drawn_only) stretches in which builds were stamped and the game drew none of them (a
    // quick-swap carousel over a held picture): begun, ended (the game drew a stamped build again), and the floors set
    // when a player's drawn builds came back
    std::uint64_t undrawn_begun = 0, undrawn_ended = 0, undrawn_floors = 0;
    int losses = 0;
};

// ---- the whole of it -------------------------------------------------------------------------------------------------

class ViewStamp {
public:
    struct Config {
        bool jitter = true;   // LICHII_COOP_LOCAL_JITTER=0: false
        int ack_limit = 4;    // LICHII_COOP_LOCAL_ACK
        bool stale_guard = true;   // LICHII_COOP_LOCAL_STALE_GUARD=0: false (an old stamped build decides a fill, as before)
        bool idle_guard = true;    // LICHII_COOP_LOCAL_IDLE_GUARD=0: false (every part-shaped fill without a build counts)
        bool rearm = true;         // LICHII_COOP_LOCAL_FSR4_REARM=0: false (600 frames after a loss, three losses end it)
        // LICHII_COOP_LOCAL_ACK_STILL=1: true (an acknowledgement that stands still ahead of the serials is a loss).
        // Default false: counted for the log only (Stats::still). The review found that the rule as a loss turns two
        // returns of the logs that healed with no drop (am1 08:39:44, am1r3 10:55:13) into drops.
        bool ack_still = false;
        // LICHII_COOP_LOCAL_ACK_GRACE=<frames>: calc frames after the split came back from a whole-picture moment in
        // which the acknowledgement is not judged (0: off, judged at once as before; at most kAckGraceMost).
        int ack_grace = static_cast<int>(kAckGrace);
        // (smooth-flicker) Smooth too is stamped when the renderer says ready AND says it takes Smooth stamped (the
        // report's smooth_views byte): the stamped route, each view stretched by the renderer, no jitter. Set from
        // LICHII_COOP_LOCAL_SMOOTH_ROUTE (coop_local_smooth_route.h; on unless "poc"). Default false here: without the
        // module's start line, Smooth is squeezed as before.
        bool smooth_alt = false;
        // (rc2r1-fsr-qs) The watch waits only for builds the game drew (see the file's head). Set from
        // LICHII_COOP_LOCAL_FSR4_DRAWN (on unless "0") by the module's start line. Default false here: without it the
        // watch waits for every stamped build, as before.
        bool drawn_only = false;
    };
    /// Before the first build (the start of the module): never while threads run.
    void Configure(const Config& c) {
        jitter_ = c.jitter;
        smooth_alt_ = c.smooth_alt;
        drawn_only_ = c.drawn_only;
        stale_guard_ = c.stale_guard;
        idle_guard_ = c.idle_guard, rearm_ = c.rearm, ack_still_ = c.ack_still;
        grace_ticks_ = c.ack_grace <= 0 ? 0u
                       : c.ack_grace > static_cast<int>(kAckGraceMost) ? kAckGraceMost : static_cast<std::uint32_t>(c.ack_grace);
        watch_.limit = c.ack_limit >= 1 ? c.ack_limit : 1;
        limit_.store(watch_.limit, std::memory_order_relaxed);
    }

    /// The row's value. Picking FSR 4 (again) clears the session's losses: it is tried again at once.
    Upscaler ChoiceNow() const { return choice_.load(std::memory_order_relaxed); }
    // The boss room can drop one entire view while the other continues.
    // Hold the native split path for that room without changing the saved choice.
    void SetNativeSplit(bool on) { native_split_.store(on, std::memory_order_relaxed); }
    bool NativeSplit() const { return native_split_.load(std::memory_order_relaxed); }
    Upscaler EffectiveChoice() const { return NativeSplit() ? Upscaler::kSmooth : ChoiceNow(); }
    void SetChoice(Upscaler u) {
        const Upscaler before = choice_.exchange(u, std::memory_order_relaxed);
        // (smooth-flicker: with Config::smooth_alt picking Smooth starts a fresh try too: it is stamped as well)
        if ((u == Upscaler::kFsr4 || smooth_alt_) && before != u) {
            losses_.store(0, std::memory_order_relaxed);
            lost_.store(false, std::memory_order_relaxed);
            row_.store(0, std::memory_order_relaxed);
            grace_row_.store(0, std::memory_order_relaxed);
        }
    }

    /// CALC thread, once per calc frame: the clocks of the handshake (frames since a report, frames since a loss).
    /// It also ends "stamping" when a build made now would be squeezed: on the squeezed route no build is noted
    /// here any more, so without this the state would go on saying "unsqueezed" for as long as the split lasts.
    void Tick() {
        tick_.fetch_add(1, std::memory_order_relaxed);
        Bump(since_report_);
        Bump(since_loss_);
        Bump(since_start_);
        Bump(row_since_);
        if (stamping_.load(std::memory_order_relaxed) && !WouldStamp(false)) {
            stamping_.store(false, std::memory_order_relaxed);
            was_stamped_[0].store(false, std::memory_order_relaxed), was_stamped_[1].store(false, std::memory_order_relaxed);
        }
        // (rc2r1-fsr-qs, for the log only: builds are still stamped, yet the game has drawn none of them for more than
        //  kMomentTicks calc frames: an undrawn stretch begins. It decides nothing; Stamp ends it at the next drawn build)
        if (drawn_only_ && stamping_.load(std::memory_order_relaxed) && drawn_seen_.load(std::memory_order_relaxed) &&
            !undrawn_now_.load(std::memory_order_relaxed)) {
            const std::uint32_t now = tick_.load(std::memory_order_relaxed), last = drawn_tick_.load(std::memory_order_relaxed);
            if (now - last > kMomentTicks && latch_.Owed(now, kOwedTicks)) {
                undrawn_from_.store(last, std::memory_order_relaxed);
                undrawn_now_.store(true, std::memory_order_relaxed);
                undrawn_begun_.fetch_add(1, std::memory_order_relaxed);
            }
        }
        // (fsr4-drop, the watchdog: a loss ends when a build is stamped again. If none came for longer than the longest
        //  wait (a long menu, a route that did not return), the loss is cleared here: no state of this object can hold
        //  FSR 4 back for good, and the next split starts from the renderer's report alone)
        //  Only while FSR 4 is the choice: with Smooth picked nothing is re-armed, and picking FSR 4 clears the loss)
        if (rearm_ && lost_.load(std::memory_order_relaxed) && since_loss_.load(std::memory_order_relaxed) >= kWatchdogTicks &&
            (choice_.load(std::memory_order_relaxed) == Upscaler::kFsr4 || smooth_alt_)) {   // (smooth-flicker: Smooth too)
            lost_.store(false, std::memory_order_relaxed);
            row_.store(0, std::memory_order_relaxed);
            rearm_why_.store(kRearmWatchdog, std::memory_order_relaxed);
            rearms_.fetch_add(1, std::memory_order_relaxed);
        }
    }

    /// Whether a view build made NOW would be stamped: the choice is FSR 4, side by side, the renderer's last
    /// report is fresh and says ready for this output and this layout, and no loss holds it back. The module starts
    /// every session squeezed: with no report there is no "ready".
    /// `out_w / out_h`: the picture the plan was made for (0: not known, not compared).
    bool WouldStamp(bool stacked, int out_w = 0, int out_h = 0) const {
        if (NativeSplit()) return false;
        // (smooth-flicker, review B1: Smooth only with Config::smooth_alt AND a renderer that says it takes Smooth
        //  stamped (the report's smooth_views byte): an older renderer, or RX_VK_SPLIT_SMOOTH_ALT=0, keeps it squeezed)
        const bool fsr4 = choice_.load(std::memory_order_relaxed) == Upscaler::kFsr4;
        if ((!fsr4 && !(smooth_alt_ && rep_.smooth_views.load(std::memory_order_relaxed))) || stacked) return false;
        if (!rep_.ever.load(std::memory_order_acquire) || !rep_.ready.load(std::memory_order_relaxed)) return false;
        if (rep_.stacked.load(std::memory_order_relaxed)) return false;
        if (since_report_.load(std::memory_order_relaxed) > kReportStale) return false;
        const int rw = rep_.out_w.load(std::memory_order_relaxed), rh = rep_.out_h.load(std::memory_order_relaxed);
        if (out_w > 0 && out_h > 0 && rw > 0 && rh > 0 && (out_w != rw || out_h != rh)) return false;
        if (lost_.load(std::memory_order_relaxed) && !MayRetry()) return false;
        return true;
    }
    /// The seam's "may stamp" (the view manager picks the stamped alternate route from it).
    bool MayStamp() const { return WouldStamp(false); }
    /// After a loss: not before the loss's wait (RetryWait of the losses in a row, cut short when the split comes back
    /// from a whole-picture moment). Never "never": every loss is tried again.
    /// With Config::rearm off: not before kRetryAfter calc frames, never after kMaxLosses losses (until FSR 4 is picked
    /// again), as before fsr4-drop.
    bool MayRetry() const {
        if (!rearm_)
            return losses_.load(std::memory_order_relaxed) < kMaxLosses && since_loss_.load(std::memory_order_relaxed) >= kRetryAfter;
        return since_loss_.load(std::memory_order_relaxed) >= wait_.load(std::memory_order_relaxed);
    }

    /// One view build, as the camera feed answered it. VIEW thread, once per build.
    struct BuildIn {
        int player = 0;         // 0, 1
        bool wish = false;      // the latched plan asks for a stamped build AND the route is the alternate one
        bool cut = false;       // the plan's cut, or the pose's
        bool has_eye = false;
        double eye[3]{};
        float ratio = 0.0f;     // the part's ratio the CPU projection gets (0: not known)
        bool stacked = false;
        int out_w = 0, out_h = 0;
    };
    /// Decides stamped or squeezed for this build and pushes it for the fill. A stamped build takes the player's
    /// next serial and jitter index and the player's pending cut; its two row elements are fixed here. The first
    /// stamped build of a player after a squeezed one, or after Reset, carries the cut bit (its slot has no picture
    /// that continues). Returns whether the build is stamped.
    bool NoteBuild(const BuildIn& in) {
        if (in.player != 0 && in.player != 1) return false;
        const std::size_t p = static_cast<std::size_t>(in.player);
        // (the renderer went silent while builds were stamped: nobody runs the watch, so the build does. Not inside
        //  the grace after a return to the split, nor in the kMomentTicks calc frames after it: when the grace ends
        //  the watch of the reports has the first word (three reports), and a renderer with no report for
        //  kReportStale frames ends the stamping by itself, WouldStamp)
        const std::uint32_t now = tick_.load(std::memory_order_relaxed);
        //  Nor at the first build after a whole-picture moment: that build is the return, its grace starts below)
        if (stamping_.load(std::memory_order_relaxed) && !InGrace(now, kMomentTicks) && !InMoment(now)) {
            const int hard = limit_.load(std::memory_order_relaxed) * kHardAhead;
            for (std::size_t q = 0; q < 2; q++)
                if (static_cast<std::int32_t>(OwedSerial(q) - Base(q)) > hard) Lose(kLossFar);   // (rc2r1-fsr-qs: drawn builds only)
        }
        Build b;
        b.player = in.player, b.has_eye = in.has_eye, b.ratio = in.ratio;
        for (int i = 0; i < 3; i++) b.eye[i] = in.eye[i];
        b.tick = now;
        b.stamped = in.wish && WouldStamp(in.stacked, in.out_w, in.out_h);
        if (b.stamped) {
            if (grace_ticks_ != 0) NoteSplit(now);   // (the first stamped build after a whole-picture moment: a return)
            if (!stamping_.exchange(true, std::memory_order_relaxed)) {
                // (stamping starts or starts again: nothing stamped before now is waited for)
                for (std::size_t q = 0; q < 2; q++)
                    floor_[q].store(stamped_[q].load(std::memory_order_relaxed), std::memory_order_relaxed);
                lost_.store(false, std::memory_order_relaxed);
                since_start_.store(0, std::memory_order_relaxed);
            }
            const bool resumed = !was_stamped_[p].exchange(true, std::memory_order_relaxed);
            const bool pending = cut_[p].exchange(false, std::memory_order_relaxed);
            b.cut = in.cut || pending || resumed;
            b.serial = serial_[p].fetch_add(1, std::memory_order_relaxed) + 1;
            const std::uint32_t index = index_[p].fetch_add(1, std::memory_order_relaxed);
            float j[2];
            JitterClip(index, static_cast<int>(rep_.phases[p].load(std::memory_order_relaxed)),
                       rep_.render_w[p].load(std::memory_order_relaxed), rep_.render_h[p].load(std::memory_order_relaxed),
                       jitter_ && choice_.load(std::memory_order_relaxed) == Upscaler::kFsr4, j);   // (Smooth: no jitter)
            b.p02 = j[0];
            b.p12 = EncodeP12(j[1], Code(in.player, b.cut, b.serial));
            stamped_[p].store(b.serial, std::memory_order_relaxed);
            builds_stamped_.fetch_add(1, std::memory_order_relaxed);
        } else {
            was_stamped_[p].store(false, std::memory_order_relaxed);
            stamping_.store(false, std::memory_order_relaxed);
            builds_squeezed_.fetch_add(1, std::memory_order_relaxed);
        }
        latch_.Push(b);
        return b.stamped;
    }

    enum : int { kUntouched = 0, kToday = 1, kStamped = 2 };
    /// Site 0 of the row hook for a perspective view whose eye is `eye` (null: the view could not be read).
    /// Returns:
    ///   kStamped    the latch found a stamped build. r0[2] = p02 and r1[2] = p12 were OVERWRITTEN (not added to: a
    ///               host jitter already there is replaced), nothing else in the rows changed. `*player` is the
    ///               build's.
    ///   kToday      the caller runs today's lines unchanged and ignores `*player`: the latch found a build that is
    ///               not stamped, OR found nothing while
    ///                 - nothing is stamped NOW (`stamping_` is false: Smooth chosen, not ready, a loss, a silent
    ///                   renderer, the calc tick ended it). The latch's "last build was stamped" is NOT asked for
    ///                   this: on the squeezed route no build is noted, so it would stay true for as long as the
    ///                   split lasts and today's squeeze would never run again; or
    ///                 - the fill has not the shape of a stamped build (BuildLatch::StampedShape): the whole
    ///                   picture of a talk, a chest, a cutscene or a door inside a stamped session. Nothing is
    ///                   counted for it and the count below is left as it is.
    ///               So with Smooth chosen, or while not ready, every view is treated exactly as today whatever the
    ///               latch matches. The latch decides ONLY for stamped builds.
    ///               AN OLD BUILD (batch 2's defect 1, "Smooth after FSR 4 is not Smooth"): on the squeezed route no
    ///               build is noted, so the latch keeps the last stamped builds for as long as the split lasts, and
    ///               a camera that stands still has the very eye of one of them: the latch matches it at every fill.
    ///               Before this rule that match stamped the rows again (the same two floats, frame after frame), the
    ///               view stayed unsqueezed and the renderer went on drawing it with FSR 4 under a row that said
    ///               Smooth. Now a stamped build decides a fill only while builds are stamped (`stamping_`), or while
    ///               it is at most kStaleTicks calc frames old (a build stamped just before the stop is still owed its
    ///               own fills). An older one is left alone: kToday, today's squeeze, counted as `stale`.
    ///               Off-switch: Config::stale_guard (LICHII_COOP_LOCAL_STALE_GUARD=0).
    ///   kUntouched  builds are stamped now and the fill has a stamped build's shape, but the latch found none for
    ///               it: not one of our builds (a reflection, a portrait of the part's ratio), or a stamped build's
    ///               own fill that was missed. Rows as the game made them; counted, and more than kUnmatchedMost in
    ///               a row with no kStamped between them is a loss (the renderer would hold the build).
    ///   NOBODY'S BUILD (fsr4-drop, batch 4's defect): the squeezed route has its own idea of "split" (the old code's
    ///               `view_on`, set on the presentation thread) and the plan follows a calc frame later. On the frame
    ///               between, at the end of a load, the game builds a view with the part's ratio that the feed was
    ///               never asked about: no build is noted, its two fills find nothing. `stamping_` is still true
    ///               from before the load (the handshake never broke), so these fills used to be left kUntouched (the
    ///               renderer holds such a frame: "a half-shaped camera without a view code") and COUNTED, on top of
    ///               the two of the frame that left the split, which nothing had cleared: the third was a loss with
    ///               nothing wrong at the renderer (am1r2 10:02:10, 10:03:53, 10:04:18; f3r3 05:48:32).
    ///               Now such a fill is kToday (the squeezed route's own lines, which is what its build is), nothing
    ///               counted and the run cleared, when no stamped build is owed a fill: the build pushed last is not
    ///               a stamped one of the last kOwedTicks calc frames, or the plan says no stamped split now
    ///               (`plan_stamps`, asked only then; null: not asked). Counted as `idle`.
    ///               BOUNDED (review): at most kIdleMost such fills in a row. A split that goes on with no build
    ///               noted while the plan says a stamped split is not a change of the picture; left alone for good it
    ///               would be today's squeeze (Smooth) under a row that says "FSR 4", with no loss and no line. From
    ///               the next fill on they count as before the guard (kUntouched, `unmatched`, also `idle_over`):
    ///               a loss kUnmatchedMost + 1 fills later, the row says "FSR 4 (now: Smooth)", the notice shows.
    ///               Off-switch: Config::idle_guard (LICHII_COOP_LOCAL_IDLE_GUARD=0).
    /// Idempotent per build: the same build always writes the same two floats. FILL thread.
    int Stamp(const double* eye, float* r0, float* r1, int* player, bool (*plan_stamps)() = nullptr) {
        site_ = Build{}, site_result_ = kToday;
        if (r0 == nullptr || r1 == nullptr) return site_result_;
        const float ratio = r0[0] > 0.0f ? r1[1] / r0[0] : 0.0f;
        const std::uint32_t now = tick_.load(std::memory_order_relaxed);
        const bool lost = lost_.load(std::memory_order_relaxed);
        const bool part = ratio > 0.0f && ((rearm_ && lost) || grace_ticks_ != 0) && latch_.StampedShape(ratio);
        if (part && grace_ticks_ != 0) NoteSplit(now);   // (squeezed or stamped: the split is on screen at this calc frame)
        if (rearm_ && lost && part) NotePart(now);
        else if (!lost) part_seen_.store(false, std::memory_order_relaxed);
        Build b;
        bool late = false;
        if (!latch_.Match(eye, ratio, &b, &late)) {
            if (!stamping_.load(std::memory_order_relaxed) || !latch_.LastStamped()) {
                unmatched_row_ = 0, idle_row_ = 0;   // (nothing is stamped now: a later stamped stretch counts from 0)
                return site_result_;
            }
            if (!latch_.StampedShape(ratio)) return site_result_;   // (a whole picture: today's, nothing counted)
            if (idle_guard_ && (!latch_.Owed(now, kOwedTicks) || (plan_stamps != nullptr && !plan_stamps()))) {
                // (nobody's build: no stamped build is owed a fill. BOUNDED: kIdleMost in a row, a row being fills
                //  with no stamped fill and no more than kMomentTicks calc frames between them. Past that the split
                //  goes on with no build noted, which is not the one frame of a change of the picture: counted as
                //  before the guard, so it ends in a loss, the row says "now: Smooth" and the log says why)
                if (idle_row_ != 0 && now - idle_last_ > kMomentTicks) idle_row_ = 0;
                idle_last_ = now;
                if (idle_row_ < kIdleMost) {
                    idle_row_++, unmatched_row_ = 0;
                    idle_.fetch_add(1, std::memory_order_relaxed);
                    return site_result_;
                }
                idle_over_.fetch_add(1, std::memory_order_relaxed);
            }
            unmatched_.fetch_add(1, std::memory_order_relaxed);
            if (++unmatched_row_ > kUnmatchedMost) unmatched_row_ = 0, Lose(kLossNoBuild);
            return site_result_ = kUntouched;
        }
        if (!b.stamped) return site_result_;
        if (stale_guard_ && !stamping_.load(std::memory_order_relaxed) &&
            tick_.load(std::memory_order_relaxed) - b.tick > kStaleTicks) {
            unmatched_row_ = 0;   // (an old build of the stamped stretch before: nothing is stamped now, today's lines)
            stale_.fetch_add(1, std::memory_order_relaxed);
            return site_result_;
        }
        r0[2] = b.p02, r1[2] = b.p12;
        if (player != nullptr) *player = b.player;
        unmatched_row_ = 0, idle_row_ = 0;
        fills_.fetch_add(1, std::memory_order_relaxed);
        if (drawn_only_) NoteDrawn(b, now);   // (rc2r1-fsr-qs)
        if (late) late_.fetch_add(1, std::memory_order_relaxed);
        site_ = b;
        return site_result_ = kStamped;
    }
    /// Sites 1 and 2 of the view site 0 just handled (the caller checked that it is the same view): the same answer
    /// and the same two values into the row given (r0 or r1; the other may be null). FILL thread.
    int Again(float* r0, float* r1, int* player) const {
        if (site_result_ != kStamped) return site_result_;
        if (r0 != nullptr) r0[2] = site_.p02;
        if (r1 != nullptr) r1[2] = site_.p12;
        if (player != nullptr) *player = site_.player;
        return kStamped;
    }

    /// The next stamped build of `player` (-1: both) does not continue its camera (a door, a warp, a scene load, the
    /// end of a cutscene; NOT a talk, a sign or a chest). CALC thread.
    void Cut(int player) {
        for (int p = 0; p < 2; p++)
            if (player < 0 || player == p) cut_[static_cast<std::size_t>(p)].store(true, std::memory_order_relaxed);
    }

    /// One report of the renderer (the caller checked size and version and copied it to a full struct).
    /// PRESENTATION thread. Stores it and runs the watch. A report that says not ready while builds are stamped
    /// squeezes the next build and costs nothing (the output changed, a context is being remade: stamping comes back
    /// with "ready"); acknowledgements that stop are a LOSS (squeezed now, then a wait: MayRetry), except inside the
    /// grace after a return to the split (Config::ack_grace), where they are not judged.
    void Report(const HosCoopViewReport& r) {
        rep_.frame.store(r.frame, std::memory_order_relaxed);
        rep_.why.store(r.why, std::memory_order_relaxed);
        rep_.stacked.store(r.stacked != 0, std::memory_order_relaxed);
        rep_.out_w.store(r.out_w, std::memory_order_relaxed), rep_.out_h.store(r.out_h, std::memory_order_relaxed);
        std::array<bool, 2> advanced{};
        for (std::size_t p = 0; p < 2; p++) {
            const auto previous = rep_.acked[p].load(std::memory_order_relaxed);
            advanced[p] = drawn_only_ && Later(r.acked[p], previous);
            rep_.acked[p].store(r.acked[p], std::memory_order_relaxed);
            rep_.engine[p].store(r.engine[p], std::memory_order_relaxed);
            rep_.phases[p].store(r.phases[p], std::memory_order_relaxed);
            rep_.render_w[p].store(r.render_w[p], std::memory_order_relaxed);
            rep_.render_h[p].store(r.render_h[p], std::memory_order_relaxed);
        }
        rep_.smooth_views.store(r.smooth_views != 0, std::memory_order_relaxed);   // (smooth-flicker)
        rep_.ready.store(r.ready != 0, std::memory_order_relaxed);
        rep_.ever.store(true, std::memory_order_release);
        since_report_.store(0, std::memory_order_relaxed);
        reports_.fetch_add(1, std::memory_order_relaxed);
        // (rc2r1-fsr-qs: with Config::drawn_only the serials owed are the newest DRAWN ones, not the newest stamped)
        const std::uint32_t stamped[2] = {OwedSerial(0), OwedSerial(1)};
        if (r.ready == 0 || !stamping_.load(std::memory_order_relaxed)) {
            watch_.over = 0;
            still_.Forget(stamped, r.acked);
            return;
        }
        // (fsr4-drop, the grace: for Config::ack_grace calc frames after the split came back from a whole-picture
        //  moment the acknowledgement is not judged. The renderer takes a split back in its own time, up to the old
        //  watch's kick at 1.5 s; judged after 0.2 s it was "lost" about one close in three. When the grace is over
        //  the watch below counts from the acknowledgement it finds: a renderer that still routes nothing is a loss
        //  three reports later. A report that says not ready squeezes at once, as always.
        //  An acknowledgement past the serials of the first return of a row of graces ends that row: kGraceRow)
        if (grace_row_.load(std::memory_order_relaxed) != 0)
            for (std::size_t p = 0; p < 2; p++)
                if (Later(r.acked[p], grace_mark_[p].load(std::memory_order_relaxed))) grace_row_.store(0, std::memory_order_relaxed);
        //  Nor while the picture is whole (no sign of the split for more than kMomentTicks calc frames): nothing is
        //  stamped then, so an acknowledgement that stands still says nothing, and the return starts a grace.
        if (const std::uint32_t now = tick_.load(std::memory_order_relaxed); InGrace(now) || InMoment(now)) {
            watch_.over = 0;
            still_.Forget(stamped, r.acked);
            return;
        }
        const std::uint32_t floor[2] = {floor_[0].load(std::memory_order_relaxed), floor_[1].load(std::memory_order_relaxed)};
        if (watch_.Over(stamped, r.acked, floor, advanced)) {
            watch_.over = 0, Lose(kLossAck);
        } else if (still_.Still(stamped, r.acked, floor, watch_.limit * kHardAhead)) {
            still_.Forget(stamped, r.acked);
            if (ack_still_) Lose(kLossStill);
            else still_count_.fetch_add(1, std::memory_order_relaxed);   // (for the log: the watch could not see this player)
        }
    }

    /// For hos_coop_local_view_state: upscaler, unsqueezed (the last build was stamped), code_q (kCodeQ ALWAYS, also
    /// while squeezed: the renderer decodes whenever it is > 0, so stamped builds still in the pipeline after a
    /// switch to squeezed are routed and not held), stamped[]. The serials never start again in a process, so
    /// stamped[] never returns to 0 and the renderer's acknowledgement never runs ahead of it.
    void FillState(std::uint8_t* upscaler, std::uint8_t* unsqueezed, float* code_q, std::uint32_t stamped[2]) const {
        if (upscaler != nullptr) *upscaler = static_cast<std::uint8_t>(EffectiveChoice());
        if (unsqueezed != nullptr) *unsqueezed = stamping_.load(std::memory_order_relaxed) ? 1 : 0;
        if (code_q != nullptr) *code_q = kCodeQ;
        if (stamped != nullptr)
            for (std::size_t p = 0; p < 2; p++) stamped[p] = stamped_[p].load(std::memory_order_relaxed);
    }

    enum : int { kWhyLost = -1, kWhyNoReport = -2 };
    /// For the row and the log: true while builds are stamped. Else `*why` says why not: HOS_COOP_VIEW_WHY_* from
    /// the renderer (READY with Smooth chosen, or just before the first stamped build), kWhyLost (the renderer
    /// stopped acknowledging), kWhyNoReport (no report ever, or none for kReportStale frames: a renderer without
    /// the slot path).
    bool Running(int* why) const {
        const bool on = stamping_.load(std::memory_order_relaxed);
        if (why != nullptr) {
            if (on) *why = HOS_COOP_VIEW_WHY_READY;
            else if (lost_.load(std::memory_order_relaxed)) *why = kWhyLost;
            else if (!rep_.ever.load(std::memory_order_acquire) || since_report_.load(std::memory_order_relaxed) > kReportStale) *why = kWhyNoReport;
            else *why = rep_.why.load(std::memory_order_relaxed);
        }
        return on;
    }

    /// (fsr4-drop) For the log: why the last loss was declared (kLoss*), the calc frames until it is tried again (0:
    /// not lost, or the retry is due), the losses in a row, and the last reason a wait was cut or a loss cleared.
    int LossWhy() const { return loss_why_.load(std::memory_order_relaxed); }
    std::uint32_t RetryIn() const {
        if (!lost_.load(std::memory_order_relaxed)) return 0;
        const std::uint32_t w = rearm_ ? wait_.load(std::memory_order_relaxed) : kRetryAfter;
        const std::uint32_t s = since_loss_.load(std::memory_order_relaxed);
        return s >= w ? 0 : w - s;
    }
    /// False only with Config::rearm off after kMaxLosses losses: the one state that ended FSR 4 for a session.
    bool WillRetry() const { return rearm_ || losses_.load(std::memory_order_relaxed) < kMaxLosses; }
    int Row() const { return row_.load(std::memory_order_relaxed); }
    int RearmWhy() const { return rearm_why_.load(std::memory_order_relaxed); }
    /// (fsr4-drop) The grace after a return to the split: its length (0: off), and the calc frames left of the one that
    /// runs now (0: none runs).
    std::uint32_t GraceTicks() const { return grace_ticks_; }
    std::uint32_t GraceLeft() const {
        const std::uint32_t now = tick_.load(std::memory_order_relaxed);
        return InGrace(now) ? grace_ticks_ - (now - back_tick_.load(std::memory_order_relaxed)) : 0;
    }

    /// Player 2 left (or local co-op was turned off). CALC thread. The latch is emptied, the next stamped builds
    /// carry the cut bit; serials and the session's losses stay.
    void Reset() {
        latch_.Clear();
        Cut(-1);
        was_stamped_[0].store(false, std::memory_order_relaxed), was_stamped_[1].store(false, std::memory_order_relaxed);
        stamping_.store(false, std::memory_order_relaxed);
        part_seen_.store(false, std::memory_order_relaxed);
        split_seen_.store(false, std::memory_order_relaxed);   // (the next split is a return: player 2 joins again)
        grace_row_.store(0, std::memory_order_relaxed);
        // (rc2r1-fsr-qs: the next drawn builds start a new count; stamping starts again with its own floor)
        drawn_any_[0].store(false, std::memory_order_relaxed), drawn_any_[1].store(false, std::memory_order_relaxed);
        drawn_seen_.store(false, std::memory_order_relaxed);
        undrawn_now_.store(false, std::memory_order_relaxed);
    }

    int Ring(float p02, float p12) const { return latch_.Ring(p02, p12); }
    Stats Counts() const {
        Stats s;
        s.builds_stamped = builds_stamped_.load(std::memory_order_relaxed);
        s.builds_squeezed = builds_squeezed_.load(std::memory_order_relaxed);
        s.fills = fills_.load(std::memory_order_relaxed), s.late = late_.load(std::memory_order_relaxed);
        s.unmatched = unmatched_.load(std::memory_order_relaxed), s.reports = reports_.load(std::memory_order_relaxed);
        s.stale = stale_.load(std::memory_order_relaxed);
        s.idle = idle_.load(std::memory_order_relaxed), s.rearms = rearms_.load(std::memory_order_relaxed);
        s.idle_over = idle_over_.load(std::memory_order_relaxed), s.still = still_count_.load(std::memory_order_relaxed);
        s.returns = returns_.load(std::memory_order_relaxed), s.returns_judged = returns_judged_.load(std::memory_order_relaxed);
        s.undrawn_begun = undrawn_begun_.load(std::memory_order_relaxed);
        s.undrawn_ended = undrawn_ended_.load(std::memory_order_relaxed);
        s.undrawn_floors = undrawn_floors_.load(std::memory_order_relaxed);
        s.losses = losses_.load(std::memory_order_relaxed);
        return s;
    }
    std::uint32_t Stamped(int player) const { return stamped_[player == 1 ? 1 : 0].load(std::memory_order_relaxed); }
    std::uint32_t Acked(int player) const { return rep_.acked[player == 1 ? 1 : 0].load(std::memory_order_relaxed); }
    /// (rc2r1-fsr-qs) The newest serial of `player` the game DREW (a stamped fill; 0: none since the start or Reset).
    std::uint32_t Drawn(int player) const {
        const std::size_t p = player == 1 ? 1 : 0;
        return drawn_any_[p].load(std::memory_order_relaxed) ? drawn_[p].load(std::memory_order_relaxed) : 0;
    }
    /// (rc2r1-fsr-qs, for the log) The calc frames of the undrawn stretch that ended last, and whether one runs now.
    std::uint32_t UndrawnLast() const { return undrawn_last_.load(std::memory_order_relaxed); }
    bool UndrawnNow() const { return undrawn_now_.load(std::memory_order_relaxed); }
    bool DrawnOnly() const { return drawn_only_; }

private:
    struct Reported {
        std::atomic<std::uint32_t> frame{0};
        std::atomic<bool> ever{false}, ready{false}, stacked{false};
        std::atomic<bool> smooth_views{false};   // (smooth-flicker: the renderer takes Smooth stamped; 0: never stamp Smooth)
        std::atomic<int> why{HOS_COOP_VIEW_WHY_OFF};
        std::atomic<std::uint32_t> acked[2]{}, render_w[2]{}, render_h[2]{}, phases[2]{};
        std::atomic<int> engine[2]{};
        std::atomic<int> out_w{0}, out_h{0};
    };
    static void Bump(std::atomic<std::uint32_t>& a) {
        const std::uint32_t v = a.load(std::memory_order_relaxed);
        if (v != UINT32_MAX) a.store(v + 1, std::memory_order_relaxed);   // (a lost race with a reset costs one frame)
    }
    // The serial player p's acknowledgements are counted from.
    // (rc2r1-fsr-qs) The serial of player p the watch waits for: with Config::drawn_only the newest build the game
    // drew (0 before the first: nothing owed, the difference to the floor is negative), else the newest stamped.
    std::uint32_t OwedSerial(std::size_t p) const {
        if (!drawn_only_) return stamped_[p].load(std::memory_order_relaxed);
        return drawn_any_[p].load(std::memory_order_relaxed) ? drawn_[p].load(std::memory_order_relaxed) : 0;
    }
    // (rc2r1-fsr-qs) FILL thread, Config::drawn_only: build `b` (stamped) got its stamped fill at calc frame `now`.
    // The first drawn build of a player after more than kMomentTicks calc frames with none of theirs (the carousel
    // closed: the game draws the world again) sets that player's floor just below it: the builds stamped while nothing
    // was drawn were never on screen and are never waited for. The watch then counts from this build on, as after any
    // restart of the stamping. In play a player's builds are drawn every one or two calc frames, so a renderer that
    // stops routing while the game draws never meets this rule.
    void NoteDrawn(const Build& b, std::uint32_t now) {
        const std::size_t p = b.player == 1 ? 1 : 0;
        const bool had = drawn_any_[p].exchange(true, std::memory_order_relaxed);
        const std::uint32_t last = drawn_at_[p].exchange(now, std::memory_order_relaxed);
        if (had && now - last > kMomentTicks) {
            const std::uint32_t f = b.serial - 1;
            if (Later(f, floor_[p].load(std::memory_order_relaxed))) floor_[p].store(f, std::memory_order_relaxed);
            undrawn_floors_.fetch_add(1, std::memory_order_relaxed);
        }
        if (!had || Later(b.serial, drawn_[p].load(std::memory_order_relaxed))) drawn_[p].store(b.serial, std::memory_order_relaxed);
        drawn_tick_.store(now, std::memory_order_relaxed);
        drawn_seen_.store(true, std::memory_order_relaxed);
        if (undrawn_now_.exchange(false, std::memory_order_relaxed)) {
            undrawn_last_.store(now - undrawn_from_.load(std::memory_order_relaxed), std::memory_order_relaxed);
            undrawn_ended_.fetch_add(1, std::memory_order_relaxed);
        }
    }
    std::uint32_t Base(std::size_t p) const {
        const std::uint32_t f = floor_[p].load(std::memory_order_relaxed), a = rep_.acked[p].load(std::memory_order_relaxed);
        return Later(f, a) ? f : a;
    }
    // The renderer stopped taking stamped builds: squeezed from the next build on. Any thread.
    // (fsr4-drop) The wait grows only with losses IN A ROW: one that comes kSteadyTicks or more after stamping
    // (re)started is the first of a new row (a pause's close minutes into a session costs the short wait again).
    void Lose(int why) {
        if (lost_.exchange(true, std::memory_order_relaxed)) return;
        losses_.fetch_add(1, std::memory_order_relaxed);
        loss_why_.store(why, std::memory_order_relaxed);
        const bool soon = since_start_.load(std::memory_order_relaxed) < kSteadyTicks;
        const int row = soon ? row_.load(std::memory_order_relaxed) + 1 : 1;
        row_.store(row, std::memory_order_relaxed);
        // (review: a row of retries is never slower than the one wait it replaces. The waits of a row add up to at
        //  most kRetryMost from its first loss, so a renderer that takes builds again within 600 calc frames is
        //  stamped by then, as with the old rule; after that every further wait is kRetryMost)
        if (row == 1) row_since_.store(0, std::memory_order_relaxed);
        std::uint32_t wait = RetryWait(row);
        const std::uint32_t so_far = row_since_.load(std::memory_order_relaxed);
        if (row > 1 && so_far < kRetryMost && so_far + wait > kRetryMost)
            wait = kRetryMost - so_far > kRetryFirst ? kRetryMost - so_far : kRetryFirst;
        wait_.store(wait, std::memory_order_relaxed);
        since_loss_.store(0, std::memory_order_relaxed);
        part_seen_.store(false, std::memory_order_relaxed);
    }
    // (fsr4-drop) FILL thread, while lost: a part-shaped fill at calc frame `now`. The first one after kMomentTicks
    // calc frames without any means the split is back from a whole-picture moment (a pause, a menu, a talk, a load,
    // the "whole for 15 frames" kick of the split the renderer did not take back): the renderer starts the split anew
    // there, so what is left of the wait is cut to kRearmSettle. Not from kRearmRow losses in a row on: a renderer
    // that loses every try is then left to the timer.
    void NotePart(std::uint32_t now) {
        const bool seen = part_seen_.exchange(true, std::memory_order_relaxed);
        const std::uint32_t last = last_part_.exchange(now, std::memory_order_relaxed);
        if (!seen || now - last <= kMomentTicks) return;
        if (row_.load(std::memory_order_relaxed) >= kRearmRow) return;
        const std::uint32_t w = wait_.load(std::memory_order_relaxed), s = since_loss_.load(std::memory_order_relaxed);
        if (s >= w || w - s <= kRearmSettle) return;
        wait_.store(s + kRearmSettle, std::memory_order_relaxed);
        rearm_why_.store(kRearmMoment, std::memory_order_relaxed);
        rearms_.fetch_add(1, std::memory_order_relaxed);
    }
    // (fsr4-drop, the grace) VIEW thread (a stamped build) and FILL thread (a part-shaped fill): the split is on screen
    // at calc frame `now`. The first such sign after more than kMomentTicks calc frames without one, the first of a
    // session and the first after Reset is a RETURN to the split (a pause, a menu, a talk or a load ended, player 2
    // joined, or the old watch's kick ended while the squeezed route ran): the grace counts from it.
    void NoteSplit(std::uint32_t now) {
        const bool seen = split_seen_.exchange(true, std::memory_order_relaxed);
        const std::uint32_t last = split_tick_.exchange(now, std::memory_order_relaxed);
        if (seen && now - last <= kMomentTicks) return;
        // (at most kGraceRow graces with nothing acknowledged since the first of them)
        const int row = grace_row_.load(std::memory_order_relaxed);
        if (row >= kGraceRow) {
            returns_judged_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        if (row == 0)
            for (std::size_t p = 0; p < 2; p++)
                grace_mark_[p].store(stamped_[p].load(std::memory_order_relaxed), std::memory_order_relaxed);
        grace_row_.store(row + 1, std::memory_order_relaxed);
        back_tick_.store(now, std::memory_order_relaxed);
        back_seen_.store(true, std::memory_order_relaxed);
        returns_.fetch_add(1, std::memory_order_relaxed);
    }
    bool InGrace(std::uint32_t now, std::uint32_t more = 0) const {
        return grace_ticks_ != 0 && back_seen_.load(std::memory_order_relaxed) &&
               now - back_tick_.load(std::memory_order_relaxed) < grace_ticks_ + more;
    }
    bool InMoment(std::uint32_t now) const {
        return grace_ticks_ != 0 && split_seen_.load(std::memory_order_relaxed) &&
               now - split_tick_.load(std::memory_order_relaxed) > kMomentTicks;
    }
    // (fsr4-drop) The renderer rebuilds a serial from its low 3 bits; a frame that carries the code of the one before
    // reads as 8 builds later, so its acknowledgement can run AHEAD of the serials (am0r4: stamped 9002, acknowledged
    // 9076). AckWatch then never sees that player behind, whatever the renderer does. This watch looks at movement
    // instead: an acknowledgement that is ahead of the player's serial and has not changed while `most` more builds
    // were stamped, on 3 reports in a row. One writer: the presentation thread (Report). It always runs; it is a loss
    // only with Config::ack_still (default off: a count for the log, Stats::still).
    struct StillWatch {
        std::uint32_t seen[2]{}, mark[2]{};
        bool have = false;
        int run = 0;
        void Forget(const std::uint32_t stamped[2], const std::uint32_t acked[2]) {
            for (int p = 0; p < 2; p++) seen[p] = acked[p], mark[p] = stamped[p];
            have = true, run = 0;
        }
        bool Still(const std::uint32_t stamped[2], const std::uint32_t acked[2], const std::uint32_t floor[2], int most) {
            if (!have) Forget(stamped, acked);
            bool any = false;
            for (int p = 0; p < 2; p++) {
                if (acked[p] != seen[p]) {
                    seen[p] = acked[p], mark[p] = stamped[p];
                    continue;
                }
                const std::uint32_t base = Later(floor[p], mark[p]) ? floor[p] : mark[p];
                if (Later(acked[p], stamped[p]) && static_cast<std::int32_t>(stamped[p] - base) > most) any = true;
            }
            run = any ? run + 1 : 0;
            return run >= 3;
        }
    };

    std::atomic<bool> native_split_{false};
    std::atomic<Upscaler> choice_{kDefault};
    std::atomic<std::uint32_t> serial_[2]{}, index_[2]{}, stamped_[2]{}, floor_[2]{};
    std::atomic<bool> cut_[2]{}, was_stamped_[2]{};
    std::atomic<bool> stamping_{false}, lost_{false};
    std::atomic<int> losses_{0}, limit_{4};
    std::atomic<std::uint32_t> since_report_{UINT32_MAX}, since_loss_{UINT32_MAX};
    std::atomic<std::uint64_t> builds_stamped_{0}, builds_squeezed_{0}, fills_{0}, late_{0}, unmatched_{0}, reports_{0};
    std::atomic<std::uint64_t> stale_{0};
    std::atomic<std::uint32_t> tick_{0};   // calc frames so far (Tick): a build's age at its fill
    // (fsr4-drop)
    std::atomic<std::uint32_t> since_start_{UINT32_MAX};   // calc frames since stamping last (re)started
    std::atomic<std::uint32_t> wait_{kRetryFirst};         // the wait of the loss that holds now
    std::atomic<std::uint32_t> last_part_{0};              // the calc frame of the last part-shaped fill while lost
    std::atomic<bool> part_seen_{false};
    std::atomic<int> row_{0}, loss_why_{kLossNone}, rearm_why_{kRearmNone};
    std::atomic<std::uint64_t> idle_{0}, rearms_{0};
    std::atomic<std::uint64_t> idle_over_{0}, still_count_{0}, returns_{0};
    std::atomic<std::uint32_t> row_since_{UINT32_MAX};     // calc frames since the first loss of the row that holds now
    std::atomic<std::uint32_t> split_tick_{0}, back_tick_{0};   // the calc frame of the last sign of the split, of the last return
    std::atomic<bool> split_seen_{false}, back_seen_{false};
    std::atomic<int> grace_row_{0};                        // graces in a row with nothing acknowledged since the first
    std::atomic<std::uint32_t> grace_mark_[2]{};           // the serials at the first return of that row
    std::atomic<std::uint64_t> returns_judged_{0};
    std::uint32_t grace_ticks_ = kAckGrace;                // (Configure: before any thread runs)
    int idle_row_ = 0;                                     // (fill thread: nobody's fills left alone in a row)
    std::uint32_t idle_last_ = 0;                          // (fill thread: the calc frame of the last of them)
    bool idle_guard_ = true, rearm_ = true, ack_still_ = false;
    StillWatch still_;    // (presentation thread)
    bool jitter_ = true, stale_guard_ = true;
    bool smooth_alt_ = false;   // (smooth-flicker: Config::smooth_alt)
    // (rc2r1-fsr-qs, Config::drawn_only) the newest drawn serial of each player, the calc frame of their last drawn
    // build, the last drawn build of either, and the undrawn stretches for the log
    bool drawn_only_ = false;
    std::atomic<std::uint32_t> drawn_[2]{}, drawn_at_[2]{};
    std::atomic<bool> drawn_any_[2]{};
    std::atomic<std::uint32_t> drawn_tick_{0}, undrawn_from_{0}, undrawn_last_{0};
    std::atomic<bool> drawn_seen_{false}, undrawn_now_{false};
    std::atomic<std::uint64_t> undrawn_begun_{0}, undrawn_ended_{0}, undrawn_floors_{0};
    Reported rep_;
    AckWatch watch_;      // (presentation thread)
    BuildLatch latch_;
    Build site_{};        // (fill thread: the build site 0 handled last)
    int site_result_ = kToday;
    int unmatched_row_ = 0;   // (fill thread)
};

/// The renderer's reason as words for the log.
inline const char* WhyText(int why) {
    switch (why) {
    case HOS_COOP_VIEW_WHY_READY: return "ready";
    case HOS_COOP_VIEW_WHY_OFF: return "the slot path is off in the renderer";
    case HOS_COOP_VIEW_WHY_NO_FSR4: return "FSR 4 is not available";
    case HOS_COOP_VIEW_WHY_WARMING: return "the renderer is getting ready";
    case HOS_COOP_VIEW_WHY_STACKED: return "top and bottom runs as Smooth";
    case HOS_COOP_VIEW_WHY_VRAM: return "not enough video memory";
    case HOS_COOP_VIEW_WHY_OUTPUT: return "the picture's size changed";
    case HOS_COOP_VIEW_WHY_FAILED: return "a view failed in this session";
    case HOS_COOP_VIEW_WHY_UNKNOWN_OUTPUT: return "the picture's size is not known yet";
    case ViewStamp::kWhyLost: return "the renderer stopped acknowledging";
    case ViewStamp::kWhyNoReport: return "no report from the renderer";
    default: return "not ready";
    }
}

// ---- the row "Upscaler in split" on the Local co-op page: its words (plain logic, the page draws them) ---------------

/// The row's value. The choice, and when FSR 4 is chosen but the views run squeezed, what runs now:
/// "FSR 4", "Smooth", "FSR 4 (now: Smooth)". `seated`: a second player is seated (with one player nothing is split,
/// so nothing "runs now" and the plain choice is shown).
inline std::string RowValue(Upscaler choice, bool seated, bool stamping) {
    if (choice == Upscaler::kSmooth) return "Smooth";
    return seated && !stamping ? "FSR 4 (now: Smooth)" : "FSR 4";
}
/// Why FSR 4 is chosen and Smooth runs, as a sentence for the row's help line ("" when FSR 4 runs, Smooth is chosen,
/// or nobody is seated). `why`: ViewStamp::Running's.
inline std::string RowWhy(Upscaler choice, bool seated, bool stamping, int why) {
    if (choice != Upscaler::kFsr4 || !seated || stamping) return {};
    switch (why) {
    case HOS_COOP_VIEW_WHY_READY: return "FSR 4 starts with the next frames.";
    case HOS_COOP_VIEW_WHY_OFF: return "Smooth runs now: FSR 4 per player is switched off in this start of the game.";
    case HOS_COOP_VIEW_WHY_NO_FSR4: return "Smooth runs now: FSR 4 is not available on this PC or in this build.";
    case HOS_COOP_VIEW_WHY_WARMING: return "Smooth runs now: FSR 4 is getting ready. It starts after the next pause or menu.";
    case HOS_COOP_VIEW_WHY_STACKED: return "Smooth runs now: FSR 4 needs Side by side.";
    case HOS_COOP_VIEW_WHY_VRAM: return "Smooth runs now: not enough video memory for FSR 4 in this place.";
    case HOS_COOP_VIEW_WHY_OUTPUT:
        return "Smooth runs now: the picture's size changed. FSR 4 comes back after the next pause or menu.";
    case HOS_COOP_VIEW_WHY_FAILED: return "Smooth runs now: FSR 4 failed in this session. Pick FSR 4 again to retry.";
    case HOS_COOP_VIEW_WHY_UNKNOWN_OUTPUT: return "Smooth runs now: FSR 4 starts after the first pause.";
    case ViewStamp::kWhyLost: return "Smooth runs now: FSR 4 fell behind and is tried again shortly.";
    case ViewStamp::kWhyNoReport: return "Smooth runs now: this start of the game has no FSR 4 per player.";
    default: return "Smooth runs now.";
    }
}
/// The row's help line: why Smooth runs (if it does), then what the two values are, or who fixed the row.
inline std::string RowHelp(Upscaler choice, bool fixed, bool seated, bool stamping, int why) {
    std::string h = fixed ? "Set when the game was started (LICHII_COOP_LOCAL_UPSCALER): it counts over this row."
                          : "FSR 4: each player's half is drawn by AMD FSR 4. Smooth: the plain picture, the way to "
                            "turn FSR 4 off. It changes at once. Cutscenes, the pause screen and menus use the game's "
                            "own upscaler with two players.";
    const std::string w = RowWhy(choice, seated, stamping, why);
    if (!w.empty()) h = w + " " + h;
    return h;
}

}  // namespace CoopLocalViewTag
