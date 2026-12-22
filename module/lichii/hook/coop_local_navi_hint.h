// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the Navi icon of the d-pad row and its hint glow, and the Navi call (d-pad right), in BOTH halves, each
// for its own player (stream rc2hud-3, HUD-INVENTORY H06, ledger B046). Credit: ChaoticSPARTAN1.
//
// What the game does (read from the game's layout PaGuideCross_00 and its animations, 2026-11-21, read-only):
//  - N_Navi_00 (shown by IsNaviIconVisible) holds two looks at one place:
//      N_NaviInvalidIcon_00  P_NaviSh_01 (HUDNaviIconSh_00, 180 units) + P_Navi_01 (HUDNaviIcon_Body_00, 140): the
//                            icon at rest. ChaoticSPARTAN1's hardware photos (REFERENCE-HARDWARE-HUD.png, -2.jpg) show it as a FLAT
//                            pale lavender fairy shape, no core, no glow, partly see-through (measured on the photos).
//      N_NaviHint_00         P_NaviSh_00 (HUDNaviIcon_BodySh_00, 140), P_NaviEffect_01 (HUDNaviIcon_Flare_00, the soft
//                            disc, 180), P_NaviEffect_00 (HUDNaviIcon_Flare_01, the ring of rays, 180 at scale 0.9),
//                            P_NaviWingGlow_00 (HUDNaviIcon_Flare_03, 180), P_NaviWing_00 (HUDNaviIcon_Body_00, the
//                            full-colour fairy, 140), P_NaviCoreGlow_00 (HUDNaviIcon_Flare_02, 180): Navi has advice.
//    (material -> texture order read from the layout's texture references; the pane sizes from its pane records.)
//  - NaviHintIn (10 frames): N_NaviHint_00 fades in (alpha 0 -> 1).
//  - NaviLoopHint (60 frames, looped): the rays turn a quarter turn (0 -> -pi/2) and breathe (scale 0.9 -> 1.0 -> 0.9);
//    the disc pulses (alpha 0 -> 0.7 -> 0), the wing glow (0 -> 0.4 -> 0), the rays (0 -> 0.2 -> 0), the body's
//    shadow (0.3 -> 0 -> 0.3). [inference: which curve drives which pane is read from the target order; the turn and
//    the breathing of P_NaviEffect_00 are certain, the alphas' panes are not.]
//
// Whose is it in split screen:
//  - The game has ONE Navi (Npc_Navi), player 1's: she follows his Link (coop_local_fairy_flight.h). ChaoticSPARTAN1
//    (2026-11-20): "both fairies ... ONLY for their owners (Navi = P1/Link, Saria's fairy = P2/Saria ... hints only for
//    its owner)". So the game's hint IS player 1's hint.
//  - Player 1's half [inference, until a round's still shows it]: his HUD is the game's PlayerStatus_00 fitted whole
//    into his half (coop_local_split.h HudFit), but no split still so far shows the game's d-pad row there, even on
//    saves with the Ocarina (ledger B030; rc2hud-1: PlayerStatus_00 hides its whole Pa_GuideCross_00 in split, its
//    state IsOpenShortCut [inference]). So in split player 1 sees NO game Navi icon and no game hint glow. Stream
//    rc2hud-1 draws his row with the module (coop_local_p1_dpad_draw.h). With the joint patch (rc2hud-1 + rc2hud-3)
//    his row's Navi is THIS file's icon: the game's rest look, untinted (kP1Tint: the measured lavender is Navi's
//    own), and the game's hint look while the game's hint is seen (DecideFor(0, ...) = Decide(mirror, the watch)).
//    If the game's hidden panes are not recalculated, the watch never sees the hint and his icon stays at rest (the
//    hardware's look without advice): the probe below decides it in the next round.
//  - Player 2's half: her row is the module's (coop_local_dpad_row.h, stream rc2ui-hud2). Its fairy was drawn as the
//    full-colour body over the glow disc ALWAYS, which is the game's "Navi has advice" look, never its rest look.
//    Here: her fairy icon in the game's two looks, from the game's own pictures:
//      rest  the flat silhouette (Body_00's shape, lavender as measured, times half her fairy's tint) over its rim;
//      hint  the game's hint group with the loop above, tinted with her fairy's colour.
//    Her fairy (coop_fairy.h) is a stand-in with no talk and no advice of its own, so with the default rule ("own")
//    her icon stays at rest: Navi's advice is player 1's. "mirror" (opt-in, ChaoticSPARTAN1 to decide, ledger B046) shows the
//    hint on her icon while the game's Navi has advice (the quest is shared), in step with the game's own loop.
//  - The Navi call (d-pad right): the game's menus' read (patch 0024 site 2) takes an extra player's controller when
//    player 1 is idle and she presses something (coop_local_pad.h). Her d-pad left opens Link's Ocarina that way
//    (round saa2, coop_local_ocarina_p2.h), so her d-pad right would call player 1's Navi [inference, same read].
//    Default ("keep"): while her pad holds d-pad right alone, that read keeps player 1's controller: her press never
//    calls his Navi. "game": as before.
//
// How the game's hint is seen (for player 1's module icon, for "mirror" and for the log):
//  P_NaviEffect_00's global matrix (pane +0x28, as coop_map_page.h reads the map's) turns and breathes only while
//  NaviLoopHint plays; it is read against its parent N_NaviHint_00's. Moving within kMovingMs: the hint is up, and the
//  turn gives the loop's phase. Still: down (no hint, a hidden pane is not recalculated [inference], or the game is
//  paused). The panes are found by name in PlayerStatus_00's layout (the game's own lookup, coop_map_page.h's
//  kFindPane) once per screen and layout, on the game's thread (coop_local_navi_hint_game.h).
//
// The probe (does the watch see the hint while the game's row is hidden?): Pa_GuideCross_00 and N_Navi_00 are found
// the same way; a window of each pane's bytes (kProbeFrom .. +kProbeBytes, the matrix left out of the compare) and the
// screen's IsOpenShortCut word (+0x2c8, rc2hud-1's find) are logged when they change, and every kProbeEveryMs a line
// with the watch's rays turn and size (capped). Deciding read of the next round (BUILD-READY "P1"): a still burst at a
// place where Navi calls (G05) with no game row in his half: the watch lines say UP and their turn / size differ from
// line to line = the watch sees the hint while the row is hidden (his module icon glows rightly); the same turn and
// size in every line, "down" = it does not (his icon stays at rest; the hint needs another source).
//
// Switches (read once; every piece only while local co-op has a second player in play):
//   LICHII_COOP_LOCAL_P2_NAVI_ICON   unset/"1": her icon in the game's two looks; "0": rc2ui-hud2's body + disc as before
//   LICHII_COOP_LOCAL_P2_NAVI_HINT   unset/"own": her icon glows only for her own fairy's advice (none yet);
//                                    "mirror": while the game's Navi has advice; "0": never
//   LICHII_COOP_LOCAL_NAVI_CALL_P2   unset: "keep" with own / 0, "game" with mirror; "keep": her d-pad right alone never
//                                    reaches the menus' read; "game": it does (as before)
//   LICHII_COOP_LOCAL_NAVI_WATCH     unset/"1": the game's hint watched (log lines, his icon, mirror); "0": no pane search
//   LICHII_COOP_LOCAL_P1_NAVI_ICON   (only with rc2hud-1's module row for player 1, joint patch) unset/"1": his Navi in
//                                    the game's looks, the hint while the watch sees it; "rest": the rest look only;
//                                    "0": rc2hud-1's own drawing of it
//   LICHII_COOP_LOCAL_NAVI_PROBE     unset/"1": the probe's log lines (with the watch); "0": none
//
// Standard C++ only, so the tests build it (tests/lichii/local_navi_hint_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_dpad_row.h"
#include "coop_local_hud.h"

namespace CoopLocalNaviHint {

using CoopLocalHud::Box;

// ---- Switches ------------------------------------------------------------------------------------------------------
enum class Hint : std::uint8_t { off, own, mirror };
enum class Call : std::uint8_t { keep, game };
enum class P1Look : std::uint8_t { off, rest, game };
struct Switches {
    bool icon = true;
    Hint hint = Hint::own;
    Call call = Call::keep;
    bool watch = true;
    P1Look p1 = P1Look::game;
    bool probe = true;
};
inline Switches SwitchesFrom(const char* icon = std::getenv("LICHII_COOP_LOCAL_P2_NAVI_ICON"),
                             const char* hint = std::getenv("LICHII_COOP_LOCAL_P2_NAVI_HINT"),
                             const char* call = std::getenv("LICHII_COOP_LOCAL_NAVI_CALL_P2"),
                             const char* watch = std::getenv("LICHII_COOP_LOCAL_NAVI_WATCH"),
                             const char* p1 = std::getenv("LICHII_COOP_LOCAL_P1_NAVI_ICON"),
                             const char* probe = std::getenv("LICHII_COOP_LOCAL_NAVI_PROBE")) {
    Switches s;
    const auto is = [](const char* v, const char* want) { return v != nullptr && std::strcmp(v, want) == 0; };
    s.icon = !is(icon, "0");
    s.hint = is(hint, "0") ? Hint::off : is(hint, "mirror") ? Hint::mirror : Hint::own;
    s.call = is(call, "keep") ? Call::keep : is(call, "game") ? Call::game : s.hint == Hint::mirror ? Call::game : Call::keep;
    s.watch = !is(watch, "0");
    s.p1 = is(p1, "0") ? P1Look::off : is(p1, "rest") ? P1Look::rest : P1Look::game;
    s.probe = s.watch && !is(probe, "0");
    return s;
}
inline const Switches& TheSwitches() {
    static const Switches s = SwitchesFrom();
    return s;
}
inline const char* Name(Hint h) { return h == Hint::off ? "0" : h == Hint::mirror ? "mirror" : "own"; }
inline const char* Name(Call c) { return c == Call::game ? "game" : "keep"; }
inline const char* Name(P1Look l) { return l == P1Look::off ? "0" : l == P1Look::rest ? "rest" : "1"; }

// ---- The Navi call (d-pad right) -----------------------------------------------------------------------------------
// Switch NpadButton bits (hos_coop_pad / hos_coop_pad_read words): the d-pad 12 to 15 (left, up, right, down); 16 to 23
// are the sticks as buttons (not presses for the menus' read).
inline constexpr std::uint64_t kDpadRight = 1ull << 14;
inline constexpr std::uint64_t kSticksAsButtons = 0xffull << 16;
// Her pad holds d-pad right and no other button (the sticks may be moved): what her press at the menus' read is.
inline constexpr bool NaviCallOnly(std::uint64_t npad) { return (npad & ~kSticksAsButtons) == kDpadRight; }
// Patch 0024's menus' read (site 2): whether to give player 1's controller back instead of extra player `by`'s.
// `chosen`: what the router chose; `controller`: what the game loaded (player 1's). Only when no menu or talk has an
// owner (an owned menu or talk takes all of its owner's buttons, d-pad included), only for a controller of an extra
// player (`by` >= 1), only while that player's pad holds d-pad right alone.
inline bool KeepFromMenu(Call call, int site, std::uint64_t chosen, std::uint64_t controller, int menu_owner,
                         int talk_owner, int by, std::optional<std::uint64_t> npad_of_by) {
    return call == Call::keep && site == 2 && chosen != 0 && chosen != controller && menu_owner < 0 && talk_owner < 0 &&
           by >= 1 && npad_of_by && NaviCallOnly(*npad_of_by);
}

// ---- The game's hint, from two pane matrices -----------------------------------------------------------------------
// A pane's global matrix: 3 x 4 by column (coop_map_page.h): [0], [1] its x axis on the layout, [9], [10] its place.
using Matrix = std::array<float, 12>;
inline constexpr float kPi = 3.14159265358979f;
inline constexpr float kQuarter = kPi * 0.5f;
inline bool Usable(const Matrix& m) {
    for (const float v : m)
        if (!std::isfinite(v)) return false;
    return std::hypot(m[0], m[1]) > 1e-4f;
}
inline float Turn(const Matrix& m) { return std::atan2(m[1], m[0]); }
inline float Size(const Matrix& m) { return std::hypot(m[0], m[1]); }
// The effect's turn against its parent's, in (-pi, pi].
inline float RelTurn(const Matrix& effect, const Matrix& parent) {
    float t = Turn(effect) - Turn(parent);
    while (t > kPi) t -= 2.0f * kPi;
    while (t <= -kPi) t += 2.0f * kPi;
    return t;
}
// The loop's phase in [0, 1) from the rays' turn: a quarter turn a loop (either way round).
inline float PhaseOf(float rel_turn) {
    const float a = std::fmod(std::fabs(rel_turn), kQuarter);
    return std::clamp(a / kQuarter, 0.0f, 0.9999f);
}

struct Seen {
    bool up = false;
    float phase = 0.0f;   // the loop's phase (up only)
    float turn = 0.0f;    // the rays' turn against N_NaviHint_00 (radians), for the log
    float scale = 0.0f;   // the rays' size against N_NaviHint_00 (0.9 at rest in the layout)
};

// Fed every game frame with the two panes' matrices (none: not found or not readable). The calc / game thread.
class Watch {
public:
    static constexpr std::int64_t kMovingMs = 250;    // moved within this: up
    static constexpr float kTurnEps = 0.002f;          // radians (the loop turns ~0.026 a frame at 60 fps)
    static constexpr float kScaleEps = 0.0005f;        // the breathing: 0.1 over 30 frames

    Seen Step(const std::optional<Matrix>& effect, const std::optional<Matrix>& parent, std::int64_t now_ms) {
        Seen s;
        if (!effect || !parent || !Usable(*effect) || !Usable(*parent)) {
            had_ = false;
            last_ = s;
            return s;
        }
        s.turn = RelTurn(*effect, *parent);
        s.scale = Size(*effect) / Size(*parent);
        if (had_ && (std::fabs(s.turn - turn_) > kTurnEps || std::fabs(s.scale - scale_) > kScaleEps)) moved_ms_ = now_ms;
        had_ = true, turn_ = s.turn, scale_ = s.scale;
        s.up = moved_ms_ >= 0 && now_ms - moved_ms_ <= kMovingMs;
        s.phase = s.up ? PhaseOf(s.turn) : 0.0f;
        last_ = s;
        return s;
    }
    const Seen& Last() const { return last_; }

private:
    bool had_ = false;
    float turn_ = 0.0f, scale_ = 0.0f;
    std::int64_t moved_ms_ = -1;
    Seen last_;
};

// ---- From the game's thread to the draw thread ---------------------------------------------------------------------
class Board {
public:
    static constexpr std::int64_t kStaleMs = 500;   // no news for this long (the watch stopped): not known
    using Clock = std::chrono::steady_clock;
    void Set(const Seen& s, Clock::time_point now = Clock::now()) {
        std::lock_guard lock(m_);
        seen_ = s, at_ = now, has_ = true;
    }
    std::optional<Seen> Get(Clock::time_point now = Clock::now()) const {
        std::lock_guard lock(m_);
        if (!has_ || now - at_ > std::chrono::milliseconds(kStaleMs)) return std::nullopt;
        return seen_;
    }

private:
    mutable std::mutex m_;
    Seen seen_;
    Clock::time_point at_{};
    bool has_ = false;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

// PlayerStatus_00's screen (its vtable, coop_local_hud_anchor.h kScreens), noted at patch 0024's HUD site each time
// its canvas is set up: the screen is the canvas minus kCanvasScreen (coop_local_split.h). Any thread.
inline constexpr std::uint64_t kPlayerStatusScreen = 0x84c0b710;
class ScreenNote {
public:
    void Note(std::uint64_t screen) { screen_.store(screen, std::memory_order_relaxed); }
    std::uint64_t Screen() const { return screen_.load(std::memory_order_relaxed); }

private:
    std::atomic<std::uint64_t> screen_{0};
};
inline ScreenNote& TheScreen() {
    static ScreenNote note;
    return note;
}

// ---- Her icon's look -----------------------------------------------------------------------------------------------
// Her own fairy's advice: none yet (coop_fairy.h: a stand-in with no talk). The one place a future source plugs in.
inline bool HerFairyHasAdvice() { return false; }

struct Glow {
    bool up = false;
    float phase = 0.0f;
};
// What her icon shows now, by the rule, from the game's hint as seen (none: not known).
inline Glow Decide(Hint rule, const std::optional<Seen>& game, bool her_advice = HerFairyHasAdvice()) {
    Glow g;
    if (rule == Hint::off) return g;
    if (rule == Hint::own) {
        g.up = her_advice;
        return g;
    }
    if (game && game->up) g.up = true, g.phase = game->phase;
    else if (her_advice) g.up = true;
    return g;
}
// Per player (0: Link, 1: Saria). Player 1's Navi IS the game's: the game's hint as seen, in step with its loop
// (Decide(mirror, ...) with no advice of his own beyond it); "rest" or "0": never. Player 2: her rule (sw.hint).
inline Glow DecideFor(int player, const Switches& sw, const std::optional<Seen>& game,
                      bool her_advice = HerFairyHasAdvice()) {
    if (player == 0) return sw.p1 == P1Look::game ? Decide(Hint::mirror, game, false) : Glow{};
    return Decide(sw.hint, game, her_advice);
}
// Whether this file draws that player's icon (else the row's own drawing stays).
inline bool IconOn(int player, const Switches& sw) { return player == 0 ? sw.p1 != P1Look::off : sw.icon; }
// The phase the hint look draws at: the game's loop when it follows the game's hint, else its own clock.
inline bool FollowsGame(int player, const Switches& sw) {
    return player == 0 ? sw.p1 == P1Look::game : sw.hint == Hint::mirror;
}
inline const char* Whose(int player) { return player == 0 ? "player 1's Navi icon" : "player 2's fairy icon"; }

// Where a row's fairy goes, in the window: the centre of the row's own fairy-body square (coop_local_dpad_row.h
// Place) and the body's size, on the box the row is placed on. The same for both halves (each on its own box).
struct Spot {
    float cx = 0, cy = 0, px = 0;
};
inline std::optional<Spot> SpotOf(const Box& hud, const CoopLocalDpadRow::State& s) {
    if (!(hud.w > 0) || !(hud.h > 0)) return std::nullopt;
    const float u = hud.h / CoopLocalHud::kGridH;
    return Spot{hud.x + CoopLocalDpadRow::kFairyX * u, hud.y + CoopLocalDpadRow::RowY(s) * u, CoopLocalDpadRow::kFairyPx * u};
}
// The same, taken from a row already placed: the centre and width of its picture `file` (the first one), so the hint
// look goes exactly where that row drew its fairy this frame, whatever box the row chose (rc2hud-1's row picks its
// box from a board the game thread sets; a second read of it could differ). None if the row has no such picture.
inline std::optional<Spot> SpotIn(const CoopLocalDpadRow::Row& row, const char* file) {
    for (const CoopLocalDpadRow::Pic& p : row.pics)
        if (p.file == file && p.at.w > 0 && p.at.h > 0) return Spot{p.at.x + p.at.w * 0.5f, p.at.y + p.at.h * 0.5f, p.at.w};
    return std::nullopt;
}
// Player 1's tint: none. The rest colour (kRestRgb) is the one measured on the photos, which show HIS Navi.
inline constexpr std::uint32_t kP1Tint = 0xFFFFFFFFu;

// ---- The probe (does the watch see the hint while the game's row is hidden?) ---------------------------------------
inline constexpr const char* kCrossPane = "Pa_GuideCross_00";   // PlayerStatus_00's d-pad row part (HUD-INVENTORY H03)
inline constexpr const char* kNaviPane = "N_Navi_00";           // its Navi (IsNaviIconVisible)
inline constexpr std::uint64_t kShortCutWord = 0x2c8;           // the screen's IsOpenShortCut handle (rc2hud-1)
inline constexpr std::uint64_t kProbeFrom = 0x0;                // the window of a pane's bytes read
inline constexpr std::size_t kProbeBytes = 0x100;
inline constexpr std::size_t kMatrixFrom = 0x28, kMatrixTo = 0x58;   // its global matrix: left out of the compare
using Window = std::array<std::uint8_t, kProbeBytes>;
struct ProbeIn {
    std::optional<Window> cross, navi;
    std::optional<std::uint64_t> shortcut;
    Seen seen;
};
// Two windows the same, the matrix left out (it moves with the HUD; the probe looks for flags and alphas).
inline bool SameWindow(const std::optional<Window>& a, const std::optional<Window>& b) {
    if (a.has_value() != b.has_value()) return false;
    if (!a) return true;
    for (std::size_t i = 0; i < kProbeBytes; i++)
        if ((i < kMatrixFrom || i >= kMatrixTo) && (*a)[i] != (*b)[i]) return false;
    return true;
}
// Where a pane's name sits in its window (the window is the pane: a check), or -1.
inline int NameAt(const Window& w, const char* name) {
    const std::size_t n = std::strlen(name);
    for (std::size_t i = 0; i + n <= kProbeBytes; i++)
        if (std::memcmp(w.data() + i, name, n) == 0) return static_cast<int>(i);
    return -1;
}
inline std::string Hex(const std::optional<Window>& w) {
    if (!w) return "none";
    std::string out;
    char b[4];
    for (std::size_t i = 0; i < kProbeBytes; i++) {
        if (i == kMatrixFrom) out += '[';   // (the matrix, in brackets)
        std::snprintf(b, sizeof b, "%02x", (*w)[i]);
        out += b;
        if (i + 1 == kMatrixTo) out += ']';
    }
    return out;
}
// When to write a probe line: a change of either window or the word ("change"), else every kProbeEveryMs while the
// panes are there ("tick"); kChangeLines and kTickLines at most. The game's thread.
class Probe {
public:
    static constexpr std::int64_t kProbeEveryMs = 2000;
    static constexpr int kChangeLines = 24, kTickLines = 30;
    enum class Say : std::uint8_t { none, change, tick };
    Say Step(const ProbeIn& in, std::int64_t now_ms) {
        const bool changed = !had_ || !SameWindow(in.cross, cross_) || !SameWindow(in.navi, navi_) || in.shortcut != shortcut_;
        had_ = true, cross_ = in.cross, navi_ = in.navi, shortcut_ = in.shortcut;
        if (changed && changes_ < kChangeLines) {
            changes_++, tick_ms_ = now_ms;
            return Say::change;
        }
        if ((in.cross || in.navi) && ticks_ < kTickLines && (tick_ms_ < 0 || now_ms - tick_ms_ >= kProbeEveryMs)) {
            ticks_++, tick_ms_ = now_ms;
            return Say::tick;
        }
        return Say::none;
    }

private:
    bool had_ = false;
    std::optional<Window> cross_, navi_;
    std::optional<std::uint64_t> shortcut_;
    int changes_ = 0, ticks_ = 0;
    std::int64_t tick_ms_ = -1;
};

// The fade-in (NaviHintIn: 10 frames) and fade-out of the hint look over the rest look. The draw thread.
class Fade {
public:
    static constexpr std::int64_t kInMs = 167;    // 10 frames at 60 fps [guess: the layout's frame rate]
    static constexpr std::int64_t kOutMs = 167;
    float Step(bool up, std::int64_t now_ms) {
        if (last_ms_ < 0) last_ms_ = now_ms;
        const float dt = static_cast<float>(std::clamp<std::int64_t>(now_ms - last_ms_, 0, 1000));
        last_ms_ = now_ms;
        a_ = up ? std::min(1.0f, a_ + dt / static_cast<float>(kInMs)) : std::max(0.0f, a_ - dt / static_cast<float>(kOutMs));
        return a_;
    }
    float Alpha() const { return a_; }

private:
    float a_ = 0.0f;
    std::int64_t last_ms_ = -1;
};
// Her own loop's clock (for her own advice, which has no game loop to follow): 60 frames [guess: 1 s].
inline constexpr std::int64_t kLoopMs = 1000;
inline float OwnPhase(std::int64_t now_ms) {
    const std::int64_t m = ((now_ms % kLoopMs) + kLoopMs) % kLoopMs;
    return static_cast<float>(m) / static_cast<float>(kLoopMs);
}

// The rest look's colour (IM_COL32: 0xAABBGGRR): pale lavender, measured on ChaoticSPARTAN1's photos (photo 1 ~ 177,187,217 on
// a 77,76,81 floor; photo 2 the same shape about half see-through over brown). [measured, approximate]
inline constexpr std::uint32_t kRestRgb = 0xBEC8EEu;   // 190, 200, 238
inline constexpr float kRestAlpha = 0.7f;
inline constexpr float kRestShadowAlpha = 0.5f;
// The pane sizes in layout units (the body is the row's kFairyPx).
inline constexpr float kBodyUnits = 140.0f, kGlowUnits = 180.0f, kRaysAtRest = 0.9f;
inline constexpr int kRayFrames = 6;   // the HUD pack's turned pictures of the rays over a quarter turn (review S1:
                                        // 6, not 12: the rays are faint, 15 degree steps, 6 pictures fewer)

// IM_COL32 helpers.
inline std::uint32_t Rgba(std::uint32_t rgb, float alpha) {
    const std::uint32_t r = (rgb >> 16) & 0xFFu, g = (rgb >> 8) & 0xFFu, b = rgb & 0xFFu;
    const std::uint32_t a = static_cast<std::uint32_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
    return (a << 24) | (b << 16) | (g << 8) | r;
}
// A tint's colour channels times another's (IM_COL32 in, rgb 0xRRGGBB out).
inline std::uint32_t Times(std::uint32_t rgb, std::uint32_t tint) {
    const auto ch = [](std::uint32_t a, std::uint32_t b) { return (a * b + 127u) / 255u; };
    const std::uint32_t r = ch((rgb >> 16) & 0xFFu, tint & 0xFFu), g = ch((rgb >> 8) & 0xFFu, (tint >> 8) & 0xFFu),
                        b = ch(rgb & 0xFFu, (tint >> 16) & 0xFFu);
    return (r << 16) | (g << 8) | b;
}
// Half of a tint's strength (white stays white): the rest look keeps the hardware's lightness under her colour.
inline std::uint32_t HalfTint(std::uint32_t tint) {
    const auto h = [](std::uint32_t c) { return (255u + c + 1u) / 2u; };
    return (tint & 0xFF000000u) | (h((tint >> 16) & 0xFFu) << 16) | (h((tint >> 8) & 0xFFu) << 8) | h(tint & 0xFFu);
}
inline std::uint32_t RgbOf(std::uint32_t tint) {
    return ((tint & 0xFFu) << 16) | (tint & 0xFF00u) | ((tint >> 16) & 0xFFu);
}
// The loop's pulse: 0 at the ends, 1 in the middle, flat at the keys (the curves' keys at 0, 30, 60 with flat slopes).
inline float Pulse(float phase) { return 0.5f - 0.5f * std::cos(2.0f * kPi * phase); }

struct Layer {
    std::string file;   // the HUD pack's file
    Box at;
    std::uint32_t tint = 0xFFFFFFFFu;
};
inline std::string RaysFile(float phase) {
    const int n = std::clamp(static_cast<int>(phase * kRayFrames), 0, kRayFrames - 1);
    char name[32];
    std::snprintf(name, sizeof name, "fairy-rays-%02d.png", n);
    return name;
}
// Her fairy icon's layers, back to front, centred at (cx, cy) with the body `body_px` across. `hint`: the hint look's
// alpha (Fade); `phase`: its loop's; `tint`: her fairy's colour (coop_local_dpad_row.h FairyTint, IM_COL32).
inline std::vector<Layer> Layers(float cx, float cy, float body_px, float hint, float phase, std::uint32_t tint) {
    std::vector<Layer> out;
    if (!(body_px > 0)) return out;
    const float u = body_px / kBodyUnits;
    const auto box = [&](float units) {
        const float s = units * u;
        return Box{cx - s * 0.5f, cy - s * 0.5f, s, s};
    };
    const float rest = 1.0f - std::clamp(hint, 0.0f, 1.0f);
    if (rest > 0.0f) {
        out.push_back({"fairy-shadow.png", box(kGlowUnits), Rgba(0x000000u, kRestShadowAlpha * rest)});
        out.push_back({"fairy-rest.png", box(kBodyUnits), Rgba(Times(kRestRgb, HalfTint(tint)), kRestAlpha * rest)});
    }
    if (hint > 0.0f) {
        const float a = std::clamp(hint, 0.0f, 1.0f), p = Pulse(phase);
        const std::uint32_t rgb = RgbOf(tint);
        out.push_back({"fairy-bodysh.png", box(kBodyUnits), Rgba(0x000000u, a * 0.3f * (1.0f - p))});
        out.push_back({"fairy-flare.png", box(kGlowUnits), Rgba(rgb, a * 0.7f * p)});
        out.push_back({RaysFile(phase), box(kGlowUnits * (kRaysAtRest + 0.1f * p)), Rgba(rgb, a * 0.2f * p)});
        out.push_back({"fairy-wingglow.png", box(kGlowUnits), Rgba(rgb, a * 0.4f * p)});
        out.push_back({"fairy-body.png", box(kBodyUnits), Rgba(rgb, a)});
        out.push_back({"fairy-core.png", box(kGlowUnits), Rgba(rgb, a)});
    }
    // (a layer with no alpha is left out)
    out.erase(std::remove_if(out.begin(), out.end(), [](const Layer& l) { return (l.tint >> 24) == 0u; }), out.end());
    return out;
}
// The hint look's layers alone, for a row that draws the rest look itself (rc2hud-1's player 1 row: its rest look is
// drawn by its own row, CoopLocalP1Dpad::RestLayers; this goes over it while the hint is up, fading in and out).
inline bool IsRestLayer(const Layer& l) { return l.file == "fairy-rest.png" || l.file == "fairy-shadow.png"; }
inline std::vector<Layer> HintLayers(float cx, float cy, float body_px, float hint, float phase, std::uint32_t tint) {
    std::vector<Layer> out = Layers(cx, cy, body_px, hint, phase, tint);
    out.erase(std::remove_if(out.begin(), out.end(), IsRestLayer), out.end());
    return out;
}

}  // namespace CoopLocalNaviHint
