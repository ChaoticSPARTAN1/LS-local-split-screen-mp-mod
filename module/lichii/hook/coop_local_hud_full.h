// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 1's hearts, magic bar, d-pad row and item button (the game's PlayerStatus_00) at the whole
// picture's size in player 1's half (stream rc2-auto-7, ledger bug 7, 2026-11-21; credit ChaoticSPARTAN1).
//
// Why: each HUD screen has ONE canvas fit (coop_local_split.h HudCanvases). PlayerStatus_00 keeps its pieces at both
// sides of the picture (PlayerStatus_00.buil, the game's Common layout archive, read 2026-11-21):
//   RootPane > N_All_00 (0, 2)
//     N_ScaleL_00 (-1920, 1078): Pa_HeartGauge_00, N_ScaleL_01 > N_HeartPos_00 > N_MpGauge_00 > the magic bar,
//                                Pa_GuideCross_00 (the d-pad row), Pa_AgonyStone_00. Every left piece is under it.
//     N_ScaleR_00 (1920, 1078):  N_Shortcut_00, Pa_SelectItem_00 (the item button); N_SubItemBaseFishing_00 (1270, 884)
// so one matrix fits both sides into a 960 wide half only at half size (the keep fit): hearts 16 px against 38 px in
// the whole picture (rounds rc2r1 s-02-split / saa9 adult-qs-p2-own-1-open-b), bug 7. A half is the full 1080 lines
// tall, so the canvas can keep the whole picture's scale: 1920 px wide, its right edge on the half's right edge (the
// item button where the whole picture has it, measured from the right). The left group then lands 960 px left of the
// window; N_ScaleL_00 moved right by that overhang (1920 layout units side by side, at any window size) puts the
// hearts where the whole picture has them, measured from the half's left edge. Nothing lands in player 2's half: the
// canvas's overhang is off the window's left edge.
//
// How, with the game's own data (no game function is called):
//  - the screen is the canvas's owner (canvas - 0x1b8, coop_local_split.h kCanvasScreen), its layout holder
//    [screen + 0x28] (coop_map_page.h kScreenLayout; Longshot's oot_menu.c peek64(screen + 40)), and the layout itself
//    [holder + 0x80] (stream rc2r1-uiscale, B113: the game's FindPane 0x8078e2b0, which the map page hands the holder,
//    calls 0x8045c040 on holder + 0x40, which returns [x0 + 0x40], and gives that to 0x8045e300, which reads its
//    [+0xf8]; coop_local_mirror.h kRoot and Longshot's oot_menu.c "obj+128 -> +248 -> +24" agree. RC2.2/2.3 read the
//    holder as the layout: "its layout ... is not named PlayerStatus_00" every time, P1's hearts at the old size);
//  - a layout's panes: [layout + 0x100] an array of 0xb0 byte panes, [layout + 0x13c] & 0xffff their count, the
//    layout file's header [layout + 0xf8], its name [+0x18] and its pane names [+0x20] (one char* per pane, in the
//    array's order); a pane's layout at [pane + 0x18], its dirty bits at [pane + 0], its global 3 x 4 matrix at
//    +0x28 with the x translation at +0x4c (renderer host/hos_wide_ui.c, which walks the HUD's panes the same way);
//  - a pane remakes its global matrix from its own place only while its dirty bit 6 (0x40) is set (nx2/oot_wide.py
//    UI_FORCE: f_8154caa0 tests it; the calculate pass f_8154a730 skips a pane with no dirty bits), and its children
//    follow (their matrices are made from it);
//  - its own place: [guess, checked at run time] the two floats (x, y) the layout file gives it, at +0x6c / +0x70
//    (docs/game-ui.md: the balloons are moved at +0x6c). The place is FOUND, not assumed: the one offset in +0x60 ..
//    +0xa4 that holds exactly (-1920, 1078) while the pane is at home; none or two such offsets: nothing is moved.
// The Mover runs on the game's thread (hos_coop_frame, hookshot/src/coop_local_hud_full_move.h), where the game's own
// frame runs, never on the present thread: it writes the place and sets bit 6, then checks that the global matrix
// followed (within kVerifyFrames). The present thread (coop_local_game.cpp, the canvases' fits) gives PlayerStatus_00
// the full-size fit only once the game's thread says so (Show::full), hides it off the window while the pane is on its
// way (Show::away), else the old fit. Any check failing: the place is put back and PlayerStatus_00 keeps the old
// half-size fit (the matrix did not follow: for the rest of the run). Said in the log.
// Two steps from home (review 1, B4): the game's thread and the present thread run in no promised order, and the game
// lays out its HUD with whatever fit the last present stored. So the Mover never moves the pane while the old fit may
// still be stored: at home it first asks for the hide (State::ready, with a ticket); the present stores kAway and,
// once the canvas holds it (read back), acknowledges that ticket; the Mover moves only when the acknowledgement is
// kAckPresents presents old. No frame of hearts at a wrong place in either order. The other steps were safe already
// and stay so: the present publishes what it wants only after the canvases are written, so it has hidden
// PlayerStatus_00 (or changed the plan) before the game's thread hears of it.
// One turn at a time (review 2, B6): the above holds only while each thread's step is one unit, and nothing made it
// one. A present could run inside the game's thread's step: between two of WantNow's loads (a stale plan or hide read
// with a fresh count), or after them and before the Mover's write; the Mover then moved the pane under a fit the
// present had just changed (the hearts at full size mid-picture for a frame). Three things now, each enough for its
// part:
//  - Turn: the present's step (SeeNow .. Presented) and the game's thread's step (GameStep: WantNow, the Mover,
//    Publish) never run inside each other. Both wait a few ms at most, so neither can hang on the other: the game's
//    thread then does nothing this frame, the present then hides PlayerStatus_00 for that present and says nothing.
//  - WantNow reads the count FIRST (the present writes it last), so its words are the ones that count was published
//    with, or newer ones that only make the Mover wait.
//  - Presented: ANY present that does not hold the hide takes the acknowledgement back, also one that saw no ready
//    Mover (the plan gone, another screen), so a hide is only ever old enough when every present since held it.
//
// Switches: LICHII_COOP_LOCAL_HUD_FULL=0 (all of stream rc2-auto-7 off: exactly RC2, coop_local_hud_anchor.h FullOn);
// LICHII_COOP_LOCAL_HUD_FULL_STATUS=0 (this file off: PlayerStatus_00 at the old size, no pane is ever touched);
// LICHII_COOP_LOCAL_HUD_FULL_TURNS=0 (no turns: the two threads' steps as in fix round 1, the load order alone);
// LICHII_COOP_LOCAL_HUD_FULL_ROOT=0 (rc2r1-uiscale: the layout read straight at [screen + 0x28] only, as RC2.3).
// Nothing acts unless the views are split side by side with player 1 on the left, so the normal co-op launch and
// single player are unchanged.
//
// Standard C++ only, so the tests build it.
#pragma once

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "coop_local_hud_anchor.h"
#include "coop_local_layout.h"
#include "coop_local_split.h"

namespace CoopLocalHudFull {

using CoopLocalHud::Box;

// ---- Switches -------------------------------------------------------------------------------------------------------
inline bool StatusFrom(const char* full, const char* status) {
    return CoopLocalHudAnchor::FullFrom(full) && !CoopLocalHud::Off(status);
}
inline bool StatusOn() {
    static const bool on = StatusFrom(std::getenv("LICHII_COOP_LOCAL_HUD_FULL"), std::getenv("LICHII_COOP_LOCAL_HUD_FULL_STATUS"));
    return on;
}
// (review 2, B6) One thread's step at a time (Turn below): on unless "0".
inline bool TurnsFrom(const char* value) { return !CoopLocalHud::Off(value); }
inline bool TurnsOn() {
    static const bool on = TurnsFrom(std::getenv("LICHII_COOP_LOCAL_HUD_FULL_TURNS"));
    return on;
}
// (rc2r1-uiscale, B113) The layout at [holder + 0x80] first: on unless "0".
inline bool RootFrom(const char* value) { return !CoopLocalHud::Off(value); }
inline bool RootOn() {
    static const bool on = RootFrom(std::getenv("LICHII_COOP_LOCAL_HUD_FULL_ROOT"));
    return on;
}

// ---- The game's data ------------------------------------------------------------------------------------------------
inline constexpr std::uint64_t kPlayerStatus = 0x84c0b710;   // PlayerStatus_00's screen vtable (coop_local_hud_anchor.h)
inline constexpr char kLayoutName[] = "PlayerStatus_00";
inline constexpr char kLeftPane[] = "N_ScaleL_00";
inline constexpr float kHomeX = -1920.0f, kHomeY = 1078.0f;   // its place in PlayerStatus_00.buil
inline constexpr float kLayoutW = 3840.0f;                    // every layout's canvas is 3840 x 2160
inline constexpr std::uint64_t kScreenLayout = 0x28;          // a screen's layout holder
inline constexpr std::uint64_t kHolderLayout = 0x80;          // the holder's layout (FindPane 0x8078e2b0: [[h + 0x40] + 0x40])
inline constexpr std::uint64_t kLayoutRes = 0xf8, kResName = 0x18, kResPaneNames = 0x20;
inline constexpr std::uint64_t kLayoutPanes = 0x100, kLayoutCount = 0x13c, kPaneSize = 0xb0;
inline constexpr std::uint64_t kPaneDirty = 0x0, kPaneLayout = 0x18, kPaneGlobalX = 0x4c;
inline constexpr std::uint32_t kDirtyMatrix = 0x40;           // dirty bit 6: remake the global matrix
inline constexpr std::uint64_t kPlaceFirst = 0x60, kPlaceLast = 0xa4;   // where the place is looked for
inline constexpr std::uint32_t kMostPanes = 1024;
// A screen's canvas moved fully off the window at full scale (hides it; as rc2ui-hud's kHidden).
inline constexpr CoopLocalSplit::Fit kAway{1, 1, 4, 4};
inline bool SameFit(const CoopLocalSplit::Fit& a, const CoopLocalSplit::Fit& b) {
    return a.sx == b.sx && a.sy == b.sy && a.tx == b.tx && a.ty == b.ty;
}

// The screen that owns a noted canvas (0: none).
inline std::uint64_t ScreenOfCanvas(std::uint64_t canvas) {
    return canvas >= CoopLocalSplit::kCanvasScreen ? canvas - CoopLocalSplit::kCanvasScreen : 0;
}

// ---- The plan (the present thread) ----------------------------------------------------------------------------------
// PlayerStatus_00's full-size fit and how far N_ScaleL_00 moves right (layout units), for player 1's view. Only for a
// view at the window's left whose full-size box is wider than it (side by side); none otherwise (the old fit stays:
// stacked, the full-scale box fits already; a view at the right would need the right group moved instead).
struct Plan {
    CoopLocalSplit::Fit fit;
    float shift = 0;
};
inline std::optional<Plan> StatusPlan(const CoopLocalLayout::Rect& view, int whole_w, int whole_h) {
    using namespace CoopLocalHudAnchor;
    if (whole_w <= 0 || whole_h <= 0 || view.w <= 0 || view.h <= 0 || view.x != 0) return std::nullopt;
    const Box v = BoxOf(view);
    const Box b = FullBox(v, static_cast<float>(whole_w), static_cast<float>(whole_h), Anchor{V::Top, H::Right});
    if (!(b.w > v.w + 0.5f)) return std::nullopt;
    Plan p;
    p.fit = FitOf(b, whole_w, whole_h);
    p.shift = (b.w - v.w) / b.w * kLayoutW;
    return p;
}

// ---- Between the threads --------------------------------------------------------------------------------------------
// (ready: found at home, waiting for the present thread to hide PlayerStatus_00 before it is moved; review 1, B4)
enum class State : int { home = 0, moving = 1, full = 2, back = 3, off = 4, ready = 5 };
enum class Show : std::uint8_t { old, full, away };
inline const char* StateText(State s) {
    switch (s) {
    case State::home: return "home";
    case State::moving: return "moving";
    case State::full: return "full";
    case State::back: return "back";
    case State::off: return "off";
    case State::ready: return "ready";
    }
    return "?";
}

// What the present thread wants and what the game's thread has done.
struct Shared {
    std::atomic<std::uint64_t> want_screen{0};   // (present) PlayerStatus_00's screen while a plan is up, else 0
    std::atomic<float> want_shift{0.0f};
    std::atomic<int> state{static_cast<int>(State::home)};   // (game thread) the Mover's state
    std::atomic<std::uint64_t> state_screen{0};             // (game thread) the screen it is about
    std::atomic<float> state_shift{0.0f};
    std::atomic<std::uint32_t> state_ticket{0};   // (game thread) with State::ready: the hide it waits for
    std::atomic<std::uint64_t> presents{0};       // (present) presents that ran the plan, counted
    std::atomic<std::uint32_t> ack_ticket{0};     // (present) the ready ticket PlayerStatus_00 is hidden for (0: none)
    std::atomic<std::uint64_t> ack_at{0};         // (present) the present it was first seen hidden for that ticket
    // (review 2, B6) One thread's step at a time (Turn below). `one_at_a_time` false: no turns (the switch, a test).
    std::timed_mutex turn;
    const bool one_at_a_time;
    explicit Shared(bool turns = true) : one_at_a_time(turns) {}

    // (the present, in this order: what it wants, then Presented's hide and count; WantNow reads them the other way)
    void Want(std::uint64_t screen, float shift) {
        want_shift.store(screen != 0 ? shift : 0.0f, std::memory_order_relaxed);
        want_screen.store(screen, std::memory_order_release);
    }
    void Publish(State s, std::uint64_t screen, float shift, std::uint32_t ticket = 0) {
        state_screen.store(screen, std::memory_order_relaxed);
        state_shift.store(shift, std::memory_order_relaxed);
        state_ticket.store(ticket, std::memory_order_relaxed);
        state.store(static_cast<int>(s), std::memory_order_release);
    }
};
inline Shared& TheShared() {
    // (made once and never destroyed: both threads may still take its turn while the process exits)
    static Shared* const s = new Shared(TurnsOn());
    return *s;
}

// ---- One turn at a time (review 2, B6) ---------------------------------------------------------------------------------
// A thread's step is its turn: the present's from SeeNow to Presented (what it sees, the canvases written and read
// back, what it says), the game's thread's from WantNow to Publish (what it reads, the pane written, what it says:
// GameStep below). A turn is taken before the first of those and ended after the last, and the other thread's turn
// does not begin in between. So the Mover never writes the pane on words a present is changing or has changed since
// it read them, and no present stores a fit while the Mover is between its read and its write.
// Neither thread can hang on the other: each waits a few ms at most (a turn is some guest reads and writes, far
// shorter). Not `Mine()` by then: the game's thread does nothing this frame (the next one tries again); the present
// draws PlayerStatus_00 off the window for that present and says nothing (hidden is right wherever the pane is).
inline constexpr std::chrono::milliseconds kPresentWait{4}, kGameWait{2};
class Turn {
public:
    Turn() = default;
    static Turn Present(Shared& sh, std::chrono::milliseconds wait = kPresentWait) { return Turn(sh, wait); }
    static Turn Game(Shared& sh, std::chrono::milliseconds wait = kGameWait) { return Turn(sh, wait); }
    // This thread's step may run now (always, with the turns switched off).
    bool Mine() const { return mine_; }
    // The step is over (said): the other thread's may begin. Also when the Turn goes out of scope.
    void End() {
        if (lock_.owns_lock()) lock_.unlock();
    }

private:
    Turn(Shared& sh, std::chrono::milliseconds wait) {
        if (!sh.one_at_a_time) {
            mine_ = true;
            return;
        }
        lock_ = std::unique_lock<std::timed_mutex>(sh.turn, wait);   // (try_lock_for: waits `wait` at most)
        mine_ = lock_.owns_lock();
    }
    std::unique_lock<std::timed_mutex> lock_;
    bool mine_ = false;
};

// The present thread: how PlayerStatus_00 is drawn this frame, from what the game's thread said (`s`, its screen and
// shift) and what is wanted now (`screen`, the plan's shift; no plan: not wanted).
//  full: the pane is where the plan wants it and the game's matrix followed: the full-size fit;
//  away: the pane is off its home (on its way there or back, or moved for another screen or size), or about to be
//        moved for this plan (ready): off the window;
//  old:  the pane is at home (or the move is off for good, or ready for a plan that is gone): the fit as before.
inline Show Decide(State s, std::uint64_t s_screen, float s_shift, std::uint64_t screen, const std::optional<Plan>& plan) {
    switch (s) {
    case State::full:
        if (plan && screen != 0 && s_screen == screen && std::fabs(s_shift - plan->shift) < 0.5f) return Show::full;
        return Show::away;
    case State::ready: return plan && screen != 0 && s_screen == screen ? Show::away : Show::old;
    case State::moving:
    case State::back: return Show::away;
    case State::home:
    case State::off: return Show::old;
    }
    return Show::old;
}
inline Show DecideNow(const Shared& sh, std::uint64_t screen, const std::optional<Plan>& plan) {
    const State s = static_cast<State>(sh.state.load(std::memory_order_acquire));
    return Decide(s, sh.state_screen.load(std::memory_order_relaxed), sh.state_shift.load(std::memory_order_relaxed), screen, plan);
}
// What the present saw this frame: how to draw PlayerStatus_00, and (hidden for a ready Mover) the ticket to
// acknowledge once its canvas holds kAway (0: nothing to acknowledge).
struct Seen {
    Show show = Show::old;
    std::uint32_t ready_ticket = 0;
};
inline Seen SeeNow(const Shared& sh, std::uint64_t screen, const std::optional<Plan>& plan) {
    const State s = static_cast<State>(sh.state.load(std::memory_order_acquire));
    Seen o;
    o.show = Decide(s, sh.state_screen.load(std::memory_order_relaxed), sh.state_shift.load(std::memory_order_relaxed), screen, plan);
    if (s == State::ready && o.show == Show::away) o.ready_ticket = sh.state_ticket.load(std::memory_order_relaxed);
    return o;
}
// The present, AFTER the canvases were written this frame: one more present, and the acknowledgement for `ready_ticket`
// when PlayerStatus_00's canvas was given kAway and holds it now (`hidden`, read back). ANY other present takes the
// acknowledgement back (the Mover then waits for kAckPresents hidden presents again): one that did not hide it, and
// (review 2) also one that saw no ready Mover to hide it for (the plan gone, another screen, its plan not passed on
// because the canvas did not hold its fit). So an acknowledgement kAckPresents old means every present since held the
// hide. The count is stored LAST (WantNow reads it first).
inline void Presented(Shared& sh, std::uint32_t ready_ticket, bool hidden) {
    const std::uint64_t n = sh.presents.load(std::memory_order_relaxed) + 1;
    if (!hidden || ready_ticket == 0) {
        if (sh.ack_ticket.load(std::memory_order_relaxed) != 0) sh.ack_ticket.store(0, std::memory_order_release);
    } else if (sh.ack_ticket.load(std::memory_order_relaxed) != ready_ticket) {
        sh.ack_at.store(n, std::memory_order_relaxed);
        sh.ack_ticket.store(ready_ticket, std::memory_order_release);
    }
    sh.presents.store(n, std::memory_order_release);
}

// ---- The pane (the game's thread) -----------------------------------------------------------------------------------
using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
using WriteFn = std::function<bool(std::uint64_t, const void*, std::size_t)>;
// (address, expected, desired, seen): one 32-bit compare-and-swap (CoopRuntime::Cas32); none: read, then write.
using CasFn = std::function<bool(std::uint64_t, std::uint32_t, std::uint32_t, std::uint32_t&)>;

inline bool Read64(const ReadFn& read, std::uint64_t at, std::uint64_t& v) { return read && at != 0 && read(at, &v, 8); }
inline std::optional<float> ReadFloat(const ReadFn& read, std::uint64_t at) {
    float v = 0;
    if (!read || at == 0 || !read(at, &v, 4) || !std::isfinite(v)) return std::nullopt;
    return v;
}
// The guest C string at `at` is `s` exactly.
inline bool StringIs(const ReadFn& read, std::uint64_t at, const char* s) {
    const std::size_t n = std::strlen(s) + 1;
    char buf[64] = {};
    if (!read || at == 0 || n > sizeof buf || !read(at, buf, n)) return false;
    return std::memcmp(buf, s, n) == 0;
}

// N_ScaleL_00 of one PlayerStatus_00 screen, as found.
struct Found {
    std::uint64_t screen = 0, layout = 0, pane = 0, place = 0;   // `place`: the pane's place's offset
    std::uint64_t holder = 0;   // [screen + 0x28] (rc2r1-uiscale; 0: as before, the layout itself)
    bool operator==(const Found&) const = default;
};
// Still the same screen, layout and pane (cheap; a freed screen fails it).
inline bool StillThere(const ReadFn& read, const Found& f) {
    std::uint64_t vt = 0, layout = 0, pane_layout = 0;
    if (f.pane == 0 || !Read64(read, f.screen, vt) || vt != kPlayerStatus || !Read64(read, f.screen + kScreenLayout, layout))
        return false;
    if (f.holder != 0 && f.holder != f.layout) {   // (found through the holder: the holder, then its layout, the same)
        if (layout != f.holder || !Read64(read, f.holder + kHolderLayout, layout)) return false;
    }
    return layout == f.layout && Read64(read, f.pane + kPaneLayout, pane_layout) && pane_layout == f.layout;
}
// (rc2r1-uiscale) The layout `layout`'s name is `name` exactly.
inline bool LayoutNamed(const ReadFn& read, std::uint64_t layout, const char* name) {
    std::uint64_t res = 0, at = 0;
    return layout != 0 && Read64(read, layout + kLayoutRes, res) && Read64(read, res + kResName, at) && StringIs(read, at, name);
}
// (rc2r1-uiscale, the deciding probe) What a layout's name reads as, for the log: up to 23 printable characters, else
// why not.
inline std::string NameSeen(const ReadFn& read, std::uint64_t layout) {
    std::uint64_t res = 0, at = 0;
    if (layout == 0) return "none";
    if (!Read64(read, layout + kLayoutRes, res) || res == 0) return "no header";
    if (!Read64(read, res + kResName, at) || at == 0) return "no name";
    std::string out;
    for (std::uint64_t i = 0; i < 23; i++) {   // (one byte at a time: never read past the string's end)
        char c = 0;
        if (!read || !read(at + i, &c, 1)) return out.empty() ? "name unreadable" : '"' + out + "\"...";
        if (c == 0) break;
        if (c < 0x20 || c > 0x7e) return "not text";
        out += c;
    }
    return '"' + out + '"';
}
// The offset of the pane's place: the one offset in kPlaceFirst .. kPlaceLast holding exactly (x, y). 0: none, or more
// than one.
inline std::uint64_t PlaceAt(const ReadFn& read, std::uint64_t pane, float x, float y) {
    std::uint64_t at = 0;
    int hits = 0;
    for (std::uint64_t o = kPlaceFirst; o <= kPlaceLast; o += 4) {
        const auto a = ReadFloat(read, pane + o), b = ReadFloat(read, pane + o + 4);
        if (a && b && *a == x && *b == y) hits++, at = o;
    }
    return hits == 1 ? at : 0;
}
// Finds N_ScaleL_00 in `screen` (PlayerStatus_00's), at home. Empty and the reason in `why` otherwise.
// `root` (RootOn): the layout at [holder + 0x80] first, then (as RC2.3) the holder itself; off: the holder only.
inline std::optional<Found> Find(const ReadFn& read, std::uint64_t screen, std::string& why, bool root = RootOn()) {
    char b[320];
    const auto hex = [](std::uint64_t v) { return static_cast<unsigned long long>(v); };
    std::uint64_t vt = 0, holder = 0, layout = 0, res = 0, names = 0, base = 0;
    std::uint32_t count = 0;
    if (!Read64(read, screen, vt) || vt != kPlayerStatus) {
        std::snprintf(b, sizeof b, "screen %#llx is not PlayerStatus_00 (vtable %#llx)", hex(screen), hex(vt));
        return why = b, std::nullopt;
    }
    std::uint64_t inner = 0;
    const bool held = Read64(read, screen + kScreenLayout, holder) && holder != 0;
    if (held && root && Read64(read, holder + kHolderLayout, inner) && LayoutNamed(read, inner, kLayoutName)) layout = inner;
    else if (held && LayoutNamed(read, holder, kLayoutName)) layout = holder;
    if (layout == 0) {   // (the deciding probe: what each place holds, so the next round says which chain is right)
        std::snprintf(b, sizeof b, "screen %#llx: its layout %#llx is not named %s (holder's own name %s; [holder + %#llx] %#llx, "
                      "named %s; root %s)", hex(screen), hex(holder), kLayoutName, NameSeen(read, holder).c_str(),
                      hex(kHolderLayout), hex(inner), root ? NameSeen(read, inner).c_str() : "not read", root ? "on" : "off");
        return why = b, std::nullopt;
    }
    Read64(read, layout + kLayoutRes, res);
    if (!Read64(read, res + kResPaneNames, names) || !Read64(read, layout + kLayoutPanes, base) || base == 0 ||
        !read(layout + kLayoutCount, &count, 4) || (count & 0xffff) == 0 || (count & 0xffff) > kMostPanes) {
        std::snprintf(b, sizeof b, "layout %#llx: no pane table (panes %#llx, count %u)", hex(layout), hex(base), count & 0xffff);
        return why = b, std::nullopt;
    }
    count &= 0xffff;
    std::uint64_t pane = 0;
    for (std::uint32_t i = 0; i < count; i++) {
        std::uint64_t n = 0;
        if (Read64(read, names + 8ull * i, n) && StringIs(read, n, kLeftPane)) {
            pane = base + kPaneSize * i;
            break;
        }
    }
    std::uint64_t pane_layout = 0;
    if (pane == 0 || !Read64(read, pane + kPaneLayout, pane_layout) || pane_layout != layout) {
        std::snprintf(b, sizeof b, "layout %#llx: no pane named %s (%u panes)", hex(layout), kLeftPane, count);
        return why = b, std::nullopt;
    }
    const std::uint64_t place = PlaceAt(read, pane, kHomeX, kHomeY);
    if (place == 0) {
        const auto px = ReadFloat(read, pane + 0x6c), py = ReadFloat(read, pane + 0x70);   // (the probe: +0x6c, f_8154cab0's ldur)
        std::snprintf(b, sizeof b, "%s %#llx: its place (-1920, 1078) is not found once in it (moved by the game, or another pane shape; "
                      "+0x6c holds %.1f, %.1f)", kLeftPane, hex(pane), px ? *px : -1.0, py ? *py : -1.0);
        return why = b, std::nullopt;
    }
    std::snprintf(b, sizeof b, "%s %#llx (place at +%#llx) in layout %#llx (%s) of PlayerStatus_00 %#llx", kLeftPane, hex(pane),
                  hex(place), hex(layout), layout == holder ? "the holder itself" : "at the holder's +0x80", hex(screen));
    why = b;
    return Found{screen, layout, pane, place, holder};
}

// ---- Moving it (the game's thread) ----------------------------------------------------------------------------------
struct Want {
    std::uint64_t screen = 0;   // 0: the pane at home
    float shift = 0;
    // (the present's hide, Shared: the ready ticket acknowledged, at which present, and the presents counted now)
    std::uint32_t ack_ticket = 0;
    std::uint64_t ack_at = 0, presents = 0;
};
// What the game's thread reads of the present thread. The present writes its plan (Want), then the hide (ack_at,
// ack_ticket), then the count (presents) LAST. So the count is read FIRST here, then the hide, then the plan (review 2,
// B6: read in the present's own order, a present running between two loads gave a stale plan or hide with a fresh
// count, and the Mover moved the pane under a fit that present had just changed). Read this way the hide and the plan
// are the ones that count was published with, or newer ones, and a newer one with an older count only makes the Mover
// wait: the plan gone, home; the hide taken back, not moved; the hide made again, not yet kAckPresents old.
// `S`: Shared, or the tests' copy of its words that runs a present before any one of these loads.
template <class S>
Want WantNowOf(const S& sh) {
    Want w;
    w.presents = sh.presents.load(std::memory_order_acquire);
    w.ack_ticket = sh.ack_ticket.load(std::memory_order_acquire);
    w.ack_at = sh.ack_at.load(std::memory_order_relaxed);
    w.screen = sh.want_screen.load(std::memory_order_acquire);
    w.shift = sh.want_shift.load(std::memory_order_relaxed);
    return w;
}
inline Want WantNow(const Shared& sh) { return WantNowOf(sh); }
struct Out {
    std::vector<std::string> notes;
};
class Mover {
public:
    static constexpr std::uint32_t kVerifyFrames = 30;   // the global matrix must follow within this many game frames
    static constexpr int kMostLookups = 64;              // pane searches in a run (a found pane is kept while its screen is)
    static constexpr std::uint32_t kRelookFrames = 120;  // a screen where the search failed: looked into again after this
    static constexpr int kMostTakes = 8;                 // times the game may put the place back by itself
    static constexpr std::uint64_t kAckPresents = 2;     // ready: presents with PlayerStatus_00 hidden before the move
    static constexpr std::uint32_t kAckFrames = 90;      // ready this many game frames without it: back home, not moved
    static constexpr int kMostAckMisses = 4;             // times that may happen in a run

    Out Step(const Want& w, const ReadFn& read, const WriteFn& write) {
        Out o;
        frame_++;
        const bool want = w.screen != 0 && std::isfinite(w.shift) && w.shift > 0.5f && w.shift <= kLayoutW;
        switch (state_) {
        case State::off: return o;
        case State::ready: return Ready(o, w, want, read, write);
        case State::home: {
            if (!want || (w.screen == f_.screen && frame_ < retry_at_)) return o;
            if (w.screen != f_.screen || !StillThere(read, f_)) {
                // (a screen not found usable is looked into again after kRelookFrames, kMostLookups times in a run)
                if (w.screen == looked_ && frame_ - looked_at_ < kRelookFrames) return o;
                if (lookups_ >= kMostLookups) return o;
                looked_ = w.screen, looked_at_ = frame_, lookups_++;
                std::string why;
                pending_global_.reset();
                verified_ = false;
                retry_at_ = 0;
                retry_delay_ = kRelookFrames;
                const auto f = Find(read, w.screen, why);
                o.notes.push_back(std::string("HUD full size: ") + (f ? "found " : "player 1's hearts stay at the old size here: ") + why);
                if (!f) {
                    f_ = {};
                    return o;
                }
                f_ = *f;
            }
            const auto x = ReadFloat(read, f_.pane + f_.place), y = ReadFloat(read, f_.pane + f_.place + 4);
            if (!x || !y || *x != kHomeX || *y != kHomeY) {
                if (!not_home_said_) not_home_said_ = true, o.notes.push_back("HUD full size: " + std::string(kLeftPane) +
                                                                              " is not at home (" + Num(x) + ", " + Num(y) + "): waiting");
                return o;
            }
            // (not moved yet: the present thread hides PlayerStatus_00 first, then says so; Ready moves it)
            ticket_ = ticket_ + 1 != 0 ? ticket_ + 1 : 1;
            shift_ = w.shift, at_ = frame_, state_ = State::ready;
            return o;
        }
        case State::moving:
        case State::full:
        case State::back: break;
        }
        // (moving, full, back: the pane was moved by us)
        if (!StillThere(read, f_)) {   // (its screen was freed: nothing to put back, never written to again)
            o.notes.push_back("HUD full size: PlayerStatus_00 " + Hex(f_.screen) + " is gone (" + StateText(state_) + ")");
            f_ = {};
            return Home(o);
        }
        const auto x = ReadFloat(read, f_.pane + f_.place);
        const float ours = state_ == State::back ? kHomeX : kHomeX + shift_;
        if (!x || std::fabs(*x - ours) > 0.5f) {   // (the game placed it by itself: its own from now on)
            takes_++;
            o.notes.push_back("HUD full size: the game put " + std::string(kLeftPane) + " at x " + Num(x) + " by itself (" +
                              StateText(state_) + ", " + std::to_string(takes_) + " of " + std::to_string(kMostTakes) + ")");
            if (takes_ >= kMostTakes) return Off(o, read, write, "the game keeps placing it itself", false);
            return Home(o);
        }
        const auto gx = ReadFloat(read, f_.pane + kPaneGlobalX);
        if (state_ == State::back) {
            if (want && w.screen == f_.screen) {   // (wanted again before it settled)
                if (!Put(read, write, kHomeX + w.shift)) return Off(o, read, write, "its place could not be written", true);
                shift_ = w.shift, at_ = frame_, state_ = State::moving;
                return o;
            }
            if (gx && std::fabs(*gx - global0_) < 1.0f) return Home(o);
            if (frame_ - at_ > kVerifyFrames) {
                // Some cutscenes stop calculating this pane. Its local translation is
                // home, while its global matrix still contains our previous split shift.
                if (gx && std::fabs(*gx - (global0_ + shift_)) < 1.0f) pending_global_ = *gx;
                o.notes.push_back("HUD full size: its global x is " + Num(gx) + " " + std::to_string(kVerifyFrames) +
                                  " frames after it was put back (was " + Num(global0_) + ")");
                return Home(o);
            }
            Dirty(read, write);
            return o;
        }
        if (!want || w.screen != f_.screen) {   // (the whole picture or another screen: back home)
            if (!Put(read, write, kHomeX)) return Off(o, read, write, "its place could not be written back", false);
            at_ = frame_, state_ = State::back;
            return o;
        }
        if (std::fabs(w.shift - shift_) > 0.01f) {   // (another window shape)
            if (!Put(read, write, kHomeX + w.shift)) return Off(o, read, write, "its place could not be written", true);
            shift_ = w.shift, at_ = frame_, state_ = State::moving;
            return o;
        }
        if (state_ == State::moving) {
            if (gx && std::fabs(*gx - (global0_ + shift_)) < 1.0f) {
                state_ = State::full;
                verified_ = true;
                retry_delay_ = kRelookFrames;
                if (!full_said_) full_said_ = true, o.notes.push_back("HUD full size: player 1's hearts and item button at the whole "
                                                                       "picture's size (the game's layout took the place after " +
                                                                       std::to_string(frame_ - at_) + " frames, global x " + Num(gx) + ")");
            } else if (frame_ - at_ > kVerifyFrames) {
                // The same pane worked earlier. Some presentations suspend its layout update
                // even after split rendering resumes. Its global matrix is already at home.
                if (verified_ && gx && std::fabs(*gx - global0_) < 1.0f && Put(read, write, kHomeX)) {
                    retry_at_ = frame_ + retry_delay_;
                    retry_delay_ = std::min(retry_delay_ * 2, 15u * kRelookFrames);
                    o.notes.push_back("HUD full size: the layout is still at home, will retry after play resumes");
                    return Home(o);
                }
                return Off(o, read, write, "the game's layout did not take the new place in " + std::to_string(kVerifyFrames) +
                                               " frames (global x " + Num(gx) + ", wanted " + Num(global0_ + shift_) + ")", true);
            } else {
                Dirty(read, write);
            }
        }
        return o;
    }
    // The dirty bit is set with a compare-and-swap when there is one (the game's other threads may set bits too).
    void SetCas(CasFn cas) { cas_ = std::move(cas); }
    State Now() const { return state_; }
    std::uint64_t Screen() const { return state_ == State::home || state_ == State::off ? 0 : f_.screen; }
    float Shift() const { return shift_; }
    // The hide asked for while ready (0 otherwise): Shared::Publish's ticket.
    std::uint32_t Ticket() const { return state_ == State::ready ? ticket_ : 0; }
    const std::string& Why() const { return why_; }

private:
    // Ready (found at home, the hide asked for): moved once the present thread kept PlayerStatus_00 hidden for this
    // ticket for kAckPresents presents; not wanted any more, gone or not at home: home, nothing was moved.
    Out& Ready(Out& o, const Want& w, bool want, const ReadFn& read, const WriteFn& write) {
        if (!want || w.screen != f_.screen) return Home(o);
        if (!StillThere(read, f_)) {
            f_ = {};
            return Home(o);
        }
        const auto x = ReadFloat(read, f_.pane + f_.place), y = ReadFloat(read, f_.pane + f_.place + 4);
        if (!x || !y || *x != kHomeX || *y != kHomeY) return Home(o);   // (the game moved it: home waits for it)
        shift_ = w.shift;   // (hidden for any size: the size it is moved for is the one wanted now)
        if (w.ack_ticket == ticket_ && w.ack_at != 0 && w.presents >= w.ack_at + kAckPresents) {
            const auto gx = ReadFloat(read, f_.pane + kPaneGlobalX);
            if (!gx) return Off(Home(o), read, write, "its global matrix is not readable", false);
            if (!pending_global_ || std::fabs(*pending_global_ - *gx) >= 1.0f) global0_ = *gx;
            pending_global_.reset();
            if (!Put(read, write, kHomeX + shift_)) return Off(o, read, write, "its place could not be written", true);
            const std::uint64_t waited = frame_ - at_;
            at_ = frame_, state_ = State::moving;
            if (!moved_said_) moved_said_ = true, o.notes.push_back("HUD full size: " + std::string(kLeftPane) + " moved right " +
                                                                     Num(shift_) + " units (global x was " + Num(global0_) +
                                                                     "; PlayerStatus_00 hidden first, " + std::to_string(waited) +
                                                                     " frames)");
            return o;
        }
        if (frame_ - at_ > kAckFrames) {
            ack_misses_++;
            o.notes.push_back("HUD full size: PlayerStatus_00 was not hidden in " + std::to_string(kAckFrames) +
                              " frames: " + kLeftPane + " not moved (" + std::to_string(ack_misses_) + " of " +
                              std::to_string(kMostAckMisses) + ")");
            if (ack_misses_ >= kMostAckMisses) return Off(Home(o), read, write, "the present thread never hid PlayerStatus_00 for the move", false);
            return Home(o);
        }
        return o;
    }
    bool Put(const ReadFn& read, const WriteFn& write, float x) {
        if (!write || !write(f_.pane + f_.place, &x, 4)) return false;
        Dirty(read, write);
        return true;
    }
    // Dirty bit 6 on the pane: its global matrix is made again from its place (and its children's from it).
    void Dirty(const ReadFn& read, const WriteFn& write) {
        std::uint32_t bits = 0;
        if (!read || !read(f_.pane + kPaneDirty, &bits, 4)) return;
        for (int tries = 0; tries < 4 && !(bits & kDirtyMatrix); tries++) {
            if (!cas_) {
                const std::uint32_t want = bits | kDirtyMatrix;
                if (write) write(f_.pane + kPaneDirty, &want, 4);
                return;
            }
            std::uint32_t seen = 0;
            if (cas_(f_.pane + kPaneDirty, bits, bits | kDirtyMatrix, seen)) return;
            bits = seen;
        }
    }
    // At home again (the pane found is kept: checked with StillThere before it is used again).
    Out& Home(Out& o) {
        state_ = State::home, not_home_said_ = false;
        return o;
    }
    // For good: a moved place (`restore`, or any state but home) is put back first.
    Out& Off(Out& o, const ReadFn& read, const WriteFn& write, const std::string& why, bool restore) {
        if ((restore || state_ != State::home) && f_.pane != 0 && StillThere(read, f_)) {
            const float x = kHomeX;
            if (write && write(f_.pane + f_.place, &x, 4)) Dirty(read, write);
        }
        state_ = State::off, why_ = why;
        o.notes.push_back("HUD full size: player 1's hearts and item button stay at the old size for this run: " + why);
        return o;
    }
    static std::string Hex(std::uint64_t v) {
        char b[24];
        std::snprintf(b, sizeof b, "%#llx", static_cast<unsigned long long>(v));
        return b;
    }
    static std::string Num(std::optional<float> v) {
        if (!v) return "unread";
        char b[24];
        std::snprintf(b, sizeof b, "%.1f", static_cast<double>(*v));
        return b;
    }
    static std::string Num(float v) { return Num(std::optional<float>(v)); }

    State state_ = State::home;
    Found f_;
    std::uint64_t frame_ = 0, at_ = 0, looked_ = 0, looked_at_ = 0;
    float shift_ = 0, global0_ = 0;
    std::optional<float> pending_global_;
    std::uint64_t retry_at_ = 0;
    std::uint32_t retry_delay_ = kRelookFrames;
    bool verified_ = false;
    int lookups_ = 0, takes_ = 0, ack_misses_ = 0;
    std::uint32_t ticket_ = 0;
    bool not_home_said_ = false, moved_said_ = false, full_said_ = false;
    std::string why_;
    CasFn cas_;
};

// The game's thread's whole step, in its turn (review 2, B6): what the present wants and has hidden (WantNow), the
// Mover's step, what it did (Publish). None: the present was in its own turn for `wait` (nothing read or written; the
// next frame tries again). Nothing wanted and nothing moved (no split, or never one), or the move off for the run (its
// Step does nothing, and `off` was said in the turn it was decided in): no turn is taken and nothing is read or
// written, so the present never waits for this thread then (a plan published just after is next frame's).
inline std::optional<Out> GameStep(Shared& sh, Mover& mover, const ReadFn& read, const WriteFn& write,
                                   std::chrono::milliseconds wait = kGameWait) {
    if (mover.Now() == State::off) return Out{};
    if (mover.Now() == State::home && sh.want_screen.load(std::memory_order_acquire) == 0) return Out{};
    const Turn turn = Turn::Game(sh, wait);
    if (!turn.Mine()) return std::nullopt;
    const Want w = WantNow(sh);
    if (w.screen == 0 && mover.Now() == State::home) return Out{};
    Out o = mover.Step(w, read, write);
    sh.Publish(mover.Now(), mover.Screen(), mover.Shift(), mover.Ticket());
    return o;
}

}  // namespace CoopLocalHudFull
