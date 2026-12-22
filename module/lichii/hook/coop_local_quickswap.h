// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the quick item swap (the game's L / R quick-select carousel) for each player, and whose half a
// player's item prompts are drawn in. Credit: ChaoticSPARTAN1.
//
// What the game does (rounds saa0 and saa1r2, Coop-v3/SARIA-ANIM.md): the carousel is open while L or R is HELD on
// controller 0. The world stops under it (no gameplay view is built), its backdrop is a blurred capture of the whole
// window (UIShortCutBGScreen, kept whole), and its row, name and hints are ordinary HUD canvases set up once at the
// scene's load. One value says what is on the item button for everybody: PlayerStatus.AssignableItem.Child / .Adult.
//
// What this file adds, each with its own off-switch, and only while local co-op has a second player in play:
//  F2  LICHII_COOP_LOCAL_QS_P2=0       an extra player's own L / R opens the carousel: while that player holds it, the
//                                      L / R bits (nothing else) are put into controller 0's word (hos_coop_pad), the
//                                      way player 2's minus already opens the map. No pad read site has to be known.
//  F3  LICHII_COOP_LOCAL_QS_HALF=0     the carousel is drawn in its opener's half: every HUD canvas that is not one
//                                      of the HUD's own screens is fitted into the opener's view (the game's 16:9
//                                      layout as large as fits, in the middle of the view), from the frame the button
//                                      goes down. Player 1's own L / R is held back until that frame is done, so no
//                                      frame shows it in the wrong place. The backdrop stays the game's: the whole
//                                      window, each half its own blurred picture. The dimming overlay
//                                      (UISystemOverlayScreen) covers the opener's half only.
//  F4a LICHII_COOP_LOCAL_QS_OWNER=0    while it is open only its opener's pad works it: the other player's stick
//                                      and buttons are not merged in, and a second player's L / R is refused until
//                                      the first carousel is gone. "Open" is the world stopped AND the carousel's own
//                                      backdrop canvas seen (a hitch alone never is). From an extra player's pad
//                                      controller 0 then gets the carousel's buttons only (A, B, X, Y, the d-pad, the
//                                      left stick): never ZL, ZR, the stick clicks or the right stick, and nothing at
//                                      all once that player let go.
//  F4b LICHII_COOP_LOCAL_ITEM_PER_SEAT=1  OFF unless asked (items are shared, ChaoticSPARTAN1's decision 8). On: each player
//                                      keeps their own item pick (SeatItems). The game still has one value, so it
//                                      holds the pick of ONE player at a time (the "live" seat): it is set to a
//                                      player's pick when that player opens the carousel or presses the item button,
//                                      and what the carousel or a pause menu leaves in it becomes that player's pick.
//                                      Player 2's HUD icon shows player 2's pick. Not real separation yet (the other
//                                      Player's in-hand piece follows every hand-over; player 2's first press uses
//                                      what is in the game): a test switch until the round has proven it.
//  F6  LICHII_COOP_LOCAL_PROMPT_OWNER=0   the item prompts (ActionGuide_00, ActionGuideTips_00, and the screens named
//                                      in LICHII_COOP_LOCAL_PROMPT_SCREENS=0x..,0x..) are fitted into the view of the
//                                      player who touched the item button or closed a carousel last.
//  F3b LICHII_COOP_LOCAL_QS_KEEPIN=0  off: the carousel's box may run past the opener's view (the size switch over 100).
//                                      On: never (coop_local_qs_strip.h). F3c LICHII_COOP_LOCAL_QS_MARGIN=<0..20>, off
//                                      unless asked: percent of the view's width kept free at each side.
//  Extra, off unless asked: LICHII_COOP_LOCAL_QS_SPLIT=1 keeps the views split under the carousel (not a whole-picture
//  moment); LICHII_COOP_LOCAL_QS_SCALE=<50..200> percent of the fitted size; LICHII_COOP_LOCAL_QS_OPEN_MS=<ms> how
//  long no gameplay view must be built, with the button held, before the carousel counts as open (60);
//  LICHII_COOP_LOCAL_QS_BACKDROP=1 (round 3: the old rule, the fix's off-switch) "open" also needs the carousel's
//  backdrop canvas (UIShortCutBGScreen) seen at the HUD site. Round saa2 never saw it there (6 x "the backdrop was not
//  seen", 0 x "open for player N"): every carousel ran out armed, the owner lock never came on and the other player's
//  stick moved it. Default since round 3: the world stopped (no gameplay view for open_gap_ms) while the opener holds
//  the L / R that started it is the carousel. Why that is safe: the lock only lasts while no gameplay view is built
//  (the world, and so player 1's Link, reads nothing then), and the opener's L / R is what the game opens the carousel
//  for, so a stopped world with it held is the carousel in all but a hitch at that very moment.
//  F6b LICHII_COOP_LOCAL_PROMPT_FRESH=0  off: an unnamed screen (not one of the HUD's own, not the carousel's while it
//  is up) that comes on screen within LICHII_COOP_LOCAL_PROMPT_FRESH_FRAMES (90) calc frames after the prompt owner's
//  item press is drawn in that player's half ("You don't have any arrows", round saa2; coop_local_prompts.h).
//  F6c (RC2) LICHII_COOP_LOCAL_PROMPT_WINDOW=0  off (back to F6b): round saa5 showed F6b can never fire. The HUD site
//  is called for EVERY canvas EVERY frame, shown or not (all 31 screens were noted at the start), so no screen ever
//  "comes up" after a press. F6c: for LICHII_COOP_LOCAL_PROMPT_WINDOW_FRAMES (120) calc frames after the prompt
//  owner's (an extra player's) item press, newer than player 1's last item or A press, every unnamed screen (not one
//  of the HUD table's, not the carousel's while it is up) is drawn in her half. A screen nobody shows moves unseen.
//  Player 1's A or item press ends the window at once (his talk or chest box stays his).
//
// The other half while a carousel is open: frozen. The stop is the game's own (its selector's quick-select case stops
// the world, as its pause does), ChaoticSPARTAN1's rule 4 is "one player pauses, both pause", and a world that ran on for one
// player only would need the game's pause taken apart. So the other half shows its own last picture, blurred by the
// game's backdrop, for as long as the button is held.
//
// Threads: Step, Items and FitFor run on the calc thread; OnPad on the game's input thread. They share atomics only.
// Standard C++ only, so the tests build it (tests/lichii/local_quickswap_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_input.h"
#include "coop_local_layout.h"
#include "coop_local_qs_strip.h"
#include "coop_local_split.h"

namespace CoopLocalQuickSwap {

// Seats: 0 is player 1, k is extra player k (player k + 1).
inline constexpr int kSeats = CoopLocalInput::kMostExtra + 1;
// Switch NpadButton bits, as hos_coop_pad and hos_coop_pad_read give them (the game's own binds).
inline constexpr std::uint64_t kL = 1ull << 6, kR = 1ull << 7, kZR = 1ull << 9, kPlus = 1ull << 10, kMinus = 1ull << 11;
inline constexpr std::uint64_t kOpenButtons = kL | kR;        // the quick select
inline constexpr std::uint64_t kItemButton = kZR;             // "use item"
inline constexpr std::uint64_t kP1Talk = 1ull << 0;          // A (F6c: player 1 talks, opens a chest)
inline constexpr std::uint64_t kMenuButtons = kPlus | kMinus;
// What a carousel needs of its owner's pad: A, B, X, Y (Select, Back, Sort), the d-pad, the left stick as buttons.
// Not in it, so never passed from an extra player's pad: ZL, ZR, the stick clicks, the right stick, plus, minus.
inline constexpr std::uint64_t kCarouselButtons = 0xfull | (0xfull << 12) | (0xfull << 16);

struct Switches {
    bool p2_open = true;        // F2
    bool half = true;           // F3
    bool owner = true;          // F4a
    bool per_seat = false;      // F4b: off unless LICHII_COOP_LOCAL_ITEM_PER_SEAT=1
    bool prompt_owner = true;   // F6
    bool stay_split = false;    // LICHII_COOP_LOCAL_QS_SPLIT=1
    int scale_pct = 100;
    bool next = true;           // (rc2r1-quickswap, B111) LICHII_COOP_LOCAL_QS_NEXT=0: a waiting player needs a new press
    bool keep_in = true;        // F3b (LICHII_COOP_LOCAL_QS_KEEPIN=0: off)
    int margin_pct = 0;         // F3c (LICHII_COOP_LOCAL_QS_MARGIN=<0..20>; 0: off)
    int open_gap_ms = 60;
    bool backdrop = false;      // "open" also needs the carousel's backdrop canvas seen (LICHII_COOP_LOCAL_QS_BACKDROP=1)
    bool prompt_fresh = true;   // F6b (LICHII_COOP_LOCAL_PROMPT_FRESH=0: off)
    int prompt_fresh_frames = 90;
    bool prompt_window = true;  // F6c (LICHII_COOP_LOCAL_PROMPT_WINDOW=0: off, F6b's rule)
    int prompt_window_frames = 120;
    std::vector<std::uint64_t> prompt_screens;   // more owned screens (vtables)

    // Player 1's own L / R waits for the calc thread (the fit and the item value come first).
    bool Delays() const { return half || per_seat; }
    bool Any() const { return p2_open || half || owner || per_seat || prompt_owner; }

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        const auto num = [&](const char* n, int otherwise, int low, int high) {
            const char* v = get(n);
            if (v == nullptr || *v == '\0') return otherwise;
            char* end = nullptr;
            const long x = std::strtol(v, &end, 10);
            return end == v ? otherwise : static_cast<int>(std::clamp<long>(x, low, high));
        };
        Switches s;
        s.p2_open = !off("LICHII_COOP_LOCAL_QS_P2");
        s.half = !off("LICHII_COOP_LOCAL_QS_HALF");
        s.owner = !off("LICHII_COOP_LOCAL_QS_OWNER");
        const char* per_seat = get("LICHII_COOP_LOCAL_ITEM_PER_SEAT");
        s.per_seat = per_seat != nullptr && std::strcmp(per_seat, "1") == 0;   // (opt-in: items are shared otherwise)
        const char* backdrop = get("LICHII_COOP_LOCAL_QS_BACKDROP");
        s.backdrop = backdrop != nullptr && std::strcmp(backdrop, "1") == 0;   // (round 3: off unless asked)
        s.prompt_fresh = !off("LICHII_COOP_LOCAL_PROMPT_FRESH");
        s.prompt_fresh_frames = num("LICHII_COOP_LOCAL_PROMPT_FRESH_FRAMES", 90, 10, 600);
        s.prompt_window = !off("LICHII_COOP_LOCAL_PROMPT_WINDOW");
        s.prompt_window_frames = num("LICHII_COOP_LOCAL_PROMPT_WINDOW_FRAMES", 120, 10, 600);
        s.prompt_owner = !off("LICHII_COOP_LOCAL_PROMPT_OWNER");
        const char* split = get("LICHII_COOP_LOCAL_QS_SPLIT");
        s.stay_split = split != nullptr && std::strcmp(split, "1") == 0;
        s.scale_pct = num("LICHII_COOP_LOCAL_QS_SCALE", 100, 50, 200);
        s.next = !off("LICHII_COOP_LOCAL_QS_NEXT");
        s.keep_in = !off("LICHII_COOP_LOCAL_QS_KEEPIN");
        s.margin_pct = num("LICHII_COOP_LOCAL_QS_MARGIN", 0, 0, 20);
        s.open_gap_ms = num("LICHII_COOP_LOCAL_QS_OPEN_MS", 60, 20, 250);
        if (const char* list = get("LICHII_COOP_LOCAL_PROMPT_SCREENS")) {
            const char* p = list;
            while (*p != '\0' && s.prompt_screens.size() < 16) {
                char* end = nullptr;
                const unsigned long long v = std::strtoull(p, &end, 16);
                if (end == p) break;
                if (v != 0) s.prompt_screens.push_back(v);
                p = end;
                while (*p == ',' || *p == ' ' || *p == ';') p++;
            }
        }
        return s;
    }
};

// ---- One carousel at a time, and whose it is -----------------------------------------------------------------------
// idle -> armed (a player pressed L / R in play) -> open (the world stopped under it AND its backdrop is drawn) ->
// closing (let go, or the game closed it) -> idle (nothing of it on screen for kTailFrames). An armed one that opens
// nothing ends by itself after kArmedFitFrames; whoever still holds L / R then needs a new press.
enum class Phase : std::uint8_t { idle, armed, open, closing };
inline constexpr std::uint32_t kTailFrames = 20;       // the carousel's own fade out, after the world runs again
inline constexpr std::uint32_t kArmedFitFrames = 30;   // a held button that opens nothing: its session ends then
inline constexpr std::uint32_t kGraceFrames = 6;       // a press this fresh still starts one (the game's own hitch at the press)
inline constexpr std::uint32_t kHandFrames = 180;      // (SessionIn::next) how long a handed-over hold may wait for its start

struct SessionIn {
    bool can_start = false;            // split, both in play, no menu, pause, talk, cutscene or load up
    std::array<bool, kSeats> holds{};  // L or R held, by seat (each player's own pad, before any merge)
    std::array<bool, kSeats> may{};    // this seat may open one (its pad is there; extra seats: the F2 switch)
    bool world_stopped = false;        // no gameplay view built for Switches::open_gap_ms (a hitch of the game's does that too)
    bool backdrop = false;             // the carousel's own backdrop canvas (kBackdropScreen) was drawn in the last 2 frames
    bool stop = false;                 // plus or minus pressed, an event, a load, the seats gone: not ours any more
    bool next = false;                 // (rc2r1-quickswap, B111) a player who still holds L / R from a refused press gets
                                       // the carousel as soon as the one before is gone, without a new press
};
struct SessionOut {
    Phase phase = Phase::idle;
    int owner = -1;
    bool started = false, opened = false, closed = false, ended = false;
    int was_owner = -1;     // (ended) whose it was
    bool was_open = false;  // (ended) a carousel was really up at some time
    bool expired = false;   // (ended) armed for kArmedFitFrames and nothing opened
    bool gap_only = false;  // (expired) the world did stop meanwhile, but no backdrop was seen
    int refused = -1;       // a seat that pressed L / R while another seat's carousel is up
    int handed = -1;        // (SessionIn::next) the carousel that ended goes to this seat next (it still holds L / R)
};

class Session {
public:
    SessionOut Step(const SessionIn& in) {
        SessionOut o;
        std::array<bool, kSeats> rise{};
        for (int s = 0; s < kSeats; s++) {
            rise[I(s)] = in.holds[I(s)] && !was_[I(s)];
            held_[I(s)] = !in.holds[I(s)] ? kNotHeld : rise[I(s)] ? 0 : std::min(held_[I(s)] + 1, kNotHeld);
        }
        was_ = in.holds;
        // A carousel is on screen: the world is stopped and its own backdrop is drawn. The stopped world alone is
        // not enough: the game's hitches stop the views for longer than the gap (the base's frozen rule waits 250 ms
        // and holds for that reason), and the lock below hands controller 0 to the owner.
        const bool up = in.world_stopped && in.backdrop;
        int starter = -1;
        if (phase_ != Phase::idle && (in.stop || !in.may[I(owner_)])) {
            End(o);
        } else {
            switch (phase_) {
            case Phase::idle:
                if (hand_ >= 0 && (!in.next || !in.holds[I(hand_)] || ++hand_age_ > kHandFrames)) hand_ = -1;
                if (!in.can_start) break;
                for (int s = 0; s < kSeats && starter < 0; s++)
                    if ((held_[I(s)] <= kGraceFrames || s == hand_) && in.may[I(s)]) starter = s;
                if (starter >= 0) hand_ = -1;
                if (starter >= 0) Arm(starter), o.started = true;
                break;
            case Phase::armed:
                frames_++;
                if (in.world_stopped && !in.backdrop) gap_only_ = true;
                if (up) phase_ = Phase::open, opened_ = true, o.opened = true;
                else if (!in.holds[I(owner_)]) phase_ = Phase::closing, resumed_ = 0;
                else if (frames_ > kArmedFitFrames) o.expired = true, o.gap_only = gap_only_, End(o);
                break;
            case Phase::open:
                frames_++;
                if (!in.holds[I(owner_)] || !up) phase_ = Phase::closing, resumed_ = 0, o.closed = true;
                break;
            case Phase::closing:
                frames_++;
                if (up) {
                    resumed_ = 0;
                    if (in.holds[I(owner_)]) phase_ = Phase::open, opened_ = true, o.opened = true;
                } else {
                    if (resumed_ < 0xffffff) resumed_++;
                    // (a new press by the same player while the last one fades: theirs again, armed as a first press)
                    if (in.can_start && held_[I(owner_)] <= kGraceFrames) {
                        const bool was_open = opened_;
                        Arm(owner_), opened_ = was_open, o.started = true;
                    } else if (resumed_ >= kTailFrames) {
                        End(o);   // (also with the button still held: nothing is on screen, a new press is needed)
                        // (B111: a player whose press waited for this one and still holds L / R is next)
                        if (in.next && waiting_ >= 0 && in.holds[I(waiting_)] && in.may[I(waiting_)])
                            hand_ = waiting_, hand_age_ = 0, o.handed = waiting_;
                        waiting_ = -1;
                    }
                }
                break;
            }
        }
        if (phase_ != Phase::idle)
            for (int s = 0; s < kSeats && o.refused < 0; s++)
                if (s != owner_ && s != starter && rise[I(s)] && in.may[I(s)]) o.refused = s;
        if (o.refused >= 0 && waiting_ < 0 && in.next) waiting_ = o.refused;
        if (waiting_ >= 0 && (!in.holds[I(waiting_)] || !in.may[I(waiting_)] || phase_ == Phase::idle || waiting_ == owner_))
            waiting_ = -1;
        o.phase = phase_, o.owner = owner_;
        return o;
    }

    Phase Now() const { return phase_; }
    bool Active() const { return phase_ != Phase::idle; }
    int Owner() const { return owner_; }
    std::uint32_t Frames() const { return frames_; }   // since it was armed
    // Only the owner's pad works the carousel: while one is really up with its button held. Never while armed (a
    // hitch is not a carousel) and never while closing (the next thing to read controller 0 is the world).
    bool Lock() const { return phase_ == Phase::open; }
    // The owner let go, or the game closed it: nothing of an extra player's pad goes to controller 0.
    bool Closing() const { return phase_ == Phase::closing; }
    // The carousel's canvases are drawn in the owner's view.
    bool Fits() const {
        switch (phase_) {
        case Phase::armed: return frames_ <= kArmedFitFrames;
        case Phase::open: return true;
        case Phase::closing: return resumed_ <= kTailFrames;
        default: return false;
        }
    }
    void Reset() {
        phase_ = Phase::idle, owner_ = -1, frames_ = 0, resumed_ = 0, opened_ = false, gap_only_ = false, was_ = {};
        held_.fill(kNotHeld);
        waiting_ = -1, hand_ = -1, hand_age_ = 0;
    }
    int Waiting() const { return waiting_; }   // (B111) a refused seat that still holds L / R
    int Handed() const { return hand_; }       // (B111) the seat the next carousel goes to

private:
    static std::size_t I(int seat) { return static_cast<std::size_t>(seat); }
    void Arm(int seat) {
        held_.fill(kNotHeld);
        phase_ = Phase::armed, owner_ = seat, frames_ = 0, resumed_ = 0, opened_ = false, gap_only_ = false;
    }
    void End(SessionOut& o) {
        o.ended = true, o.was_owner = owner_, o.was_open = opened_;
        phase_ = Phase::idle, owner_ = -1, frames_ = 0, resumed_ = 0, opened_ = false, gap_only_ = false;
        held_.fill(kNotHeld);   // (whoever still holds L / R needs a new press)
    }

    Phase phase_ = Phase::idle;
    int owner_ = -1;
    std::uint32_t frames_ = 0, resumed_ = 0;
    bool opened_ = false, gap_only_ = false;
    int waiting_ = -1, hand_ = -1;        // (B111, SessionIn::next)
    std::uint32_t hand_age_ = 0;
    std::array<bool, kSeats> was_{};
    static constexpr std::uint32_t kNotHeld = 0xffffff;
    std::array<std::uint32_t, kSeats> held_{kNotHeld, kNotHeld, kNotHeld, kNotHeld};   // frames since its press (kNotHeld: not a fresh hold)
};

// ---- Controller 0's word (hos_coop_pad, the game's input thread) -----------------------------------------------------
struct Pad {
    bool there = false;
    std::uint64_t buttons = 0;
    std::int32_t stick[4] = {};
};
using ExtraPads = std::array<Pad, CoopLocalInput::kMostExtra>;

// What the calc thread tells the input thread.
struct Snapshot {
    bool on = false;         // local co-op with a second player in play (off: the word is left as it is)
    bool guard = false;      // a carousel could start now: player 1's L / R waits for its session to be ready
    int owner = -1;          // the carousel's (-1: none)
    bool ready = false;      // the fit and the item value are in: the owner's L / R may reach the game
    bool lock = false;       // a carousel is up (stopped world and its backdrop) with its button held: the owner's pad only
    bool closing = false;    // the owner let go or the game closed it: nothing of an extra player's pad is put in
    bool p1_item = true;     // the game's item value is player 1's pick: player 1's item button may reach the game
    bool operator==(const Snapshot&) const = default;

    std::uint32_t Pack() const {
        return (on ? 1u : 0u) | (guard ? 2u : 0u) | (ready ? 4u : 0u) | (lock ? 8u : 0u) | (p1_item ? 16u : 0u) |
               (closing ? 32u : 0u) | (static_cast<std::uint32_t>(owner + 1) << 8);
    }
    static Snapshot Unpack(std::uint32_t v) {
        Snapshot s;
        s.on = v & 1u, s.guard = v & 2u, s.ready = v & 4u, s.lock = v & 8u, s.p1_item = v & 16u, s.closing = v & 32u;
        s.owner = static_cast<int>((v >> 8) & 0xffu) - 1;
        if (s.owner >= kSeats) s.owner = -1;
        return s;
    }
};

// Player 1's word and sticks as the game gets them. `skip_merge`: the general menu merge (coop_local_menu_merge.h)
// must not run on this poll (the carousel has one owner).
inline std::uint64_t Filter(const Switches& sw, const Snapshot& s, std::uint64_t p1, std::int32_t p1_stick[4],
                            const ExtraPads& extra, bool* skip_merge) {
    if (skip_merge) *skip_merge = false;
    if (!s.on) return p1;
    if (sw.per_seat && !s.p1_item) p1 &= ~kItemButton;   // (the item value is on its way to player 1's pick)
    if (s.owner < 0) {
        if (s.guard && sw.Delays()) p1 &= ~kOpenButtons;   // (until player 1's own session is ready)
        return p1;
    }
    if (skip_merge) *skip_merge = sw.owner;
    if (s.owner == 0) {
        if (!s.ready) p1 &= ~kOpenButtons;
        return p1;
    }
    p1 &= ~kOpenButtons;   // (another player's carousel: player 1's own L / R opens nothing)
    // (the owner let go, or the game closed it: the world reads controller 0 next, so it is player 1's pad alone)
    if (s.closing) return p1;
    const Pad& o = extra[static_cast<std::size_t>(s.owner - 1)];
    if (!o.there) return p1;
    const std::uint64_t open = s.ready ? (o.buttons & kOpenButtons) : 0;
    if (s.lock && sw.owner) {
        // (player 1's pad waits, but for plus and minus, which end the carousel. Of the owner's pad only what a
        // carousel needs: its buttons and the left stick. ZL, ZR, the stick clicks and the right stick are never
        // player 1's Link's from another player's pad; the owner's own plus and minus go the ways they always went)
        p1 = (p1 & kMenuButtons) | (o.buttons & kCarouselButtons) | open;
        if (p1_stick != nullptr) {
            p1_stick[0] = o.stick[0], p1_stick[1] = o.stick[1];
            p1_stick[2] = 0, p1_stick[3] = 0;
        }
        return p1;
    }
    return p1 | open;
}

// ---- Each player's own item pick (F4b) -----------------------------------------------------------------------------
// The game's one value holds the pick of the "live" seat. It moves to another seat when that seat opens the carousel
// or holds the item button while the live seat does not (a player who is aiming keeps the item).
inline constexpr std::uint32_t kWriteWaitFrames = 12;   // a write that does not show by then is given up
inline constexpr std::uint32_t kLateFrames = 120;       // a given-up write that lands within this is still known as ours

class SeatItems {
public:
    struct In {
        bool on = false;                     // the switch, and local co-op with a second player in play
        bool adult = false;
        std::optional<std::uint32_t> live;   // the game's value now (none: not read)
        std::array<bool, kSeats> seat{};     // in play (seat 0: always)
        int session_owner = -1;              // a carousel is up for this seat
        int menu_owner = -1;                 // a pause menu is up, opened by this seat (its Items page assigns)
        std::array<bool, kSeats> use{};      // holds the item button
    };
    struct Out {
        std::optional<std::uint32_t> write;  // set the game's value to this now
        bool settled = true;                 // no write of ours is on its way
        bool p1_item = true;                 // the game's value is player 1's pick
        int live_seat = 0;
        std::string note;                    // for the log ("" nothing)
    };

    Out Step(const In& in) {
        Out o;
        std::array<bool, kSeats> seat{};
        seat[0] = true;
        for (int s = 1; s < kSeats; s++) seat[I(s)] = in.on && in.seat[I(s)];
        const int a = in.adult ? 1 : 0;
        if (a != age_) {   // (the other age's flag: everybody starts from what it holds)
            age_ = a, pick_ = {}, live_seat_ = 0, from_ = 0, pending_.reset(), late_.reset(), gave_up_ = {};
        }
        for (int s = 1; s < kSeats; s++) {
            if (seat[I(s)]) continue;
            pick_[I(s)].reset(), gave_up_[I(s)] = false;
            if (late_ && late_seat_ == s) late_.reset();
            if (live_seat_ == s) live_seat_ = 0, back_ = true;   // (its pick is still in the game: player 1's comes back)
        }
        // (a given-up seat tries again at its next press)
        for (int s = 0; s < kSeats; s++)
            if (!in.use[I(s)] && in.session_owner != s) gave_up_[I(s)] = false;
        if (!in.live) return Done(o);
        const std::uint32_t live = *in.live;
        if (pending_) {
            if (live == *pending_) {
                pending_.reset();
            } else if (++waited_ > kWriteWaitFrames) {
                // Given up (a stopped world: pause, load). The seat KEEPS its pick: the game's value is still the
                // seat's it was taken from, so that seat is the live one again, and this one tries at its next press.
                o.note = "the item value did not take player " + std::to_string(live_seat_ + 1) +
                         "'s pick: the pick is kept and tried again at that player's next press";
                late_ = pending_, late_seat_ = live_seat_, late_age_ = 0;
                pending_.reset();
                if (from_ >= 0 && seat[I(from_)]) gave_up_[I(live_seat_)] = true, live_seat_ = from_;
                else live_seat_ = 0, back_ = true;   // (the seat it was taken from has left: player 1's goes in, tried again)
            } else {
                return Done(o);
            }
        }
        for (int s = 0; s < kSeats; s++)
            if (seat[I(s)] && !pick_[I(s)]) pick_[I(s)] = live;   // (a new player starts with what is there)
        if (late_) {   // (the given-up write landed after all: that is its seat's pick in the game, nobody picked anything)
            if (++late_age_ > kLateFrames) {
                late_.reset();
            } else if (live == *late_ && late_seat_ != live_seat_ && seat[I(late_seat_)] && pick_[I(late_seat_)] == live &&
                       *pick_[I(live_seat_)] != live && in.menu_owner < 0 && in.session_owner < 0) {
                live_seat_ = late_seat_, late_.reset();
                o.note = "player " + std::to_string(live_seat_ + 1) + "'s pick is on the item button after all";
            }
        }
        if (back_) {   // (a player left with their pick in the game)
            back_ = false;
            from_ = -1;   // (the value in the game is nobody's now)
            if (*pick_[0] != live) return Write(o, 0, "player 1's item is back on the item button");
        }
        if (*pick_[I(live_seat_)] != live) {   // (the carousel, a pause menu's Items page, the game itself)
            int t = live_seat_;
            if (in.session_owner >= 0 && in.session_owner < kSeats && seat[I(in.session_owner)]) t = in.session_owner;
            else if (in.menu_owner >= 0 && in.menu_owner < kSeats && seat[I(in.menu_owner)]) t = in.menu_owner;
            pick_[I(t)] = live, live_seat_ = t;
            o.note = "player " + std::to_string(t + 1) + " picked a new item";
        }
        int want = -1;
        if (in.session_owner >= 0 && in.session_owner < kSeats && seat[I(in.session_owner)] && !gave_up_[I(in.session_owner)]) {
            want = in.session_owner;
        } else if (!in.use[I(live_seat_)]) {
            for (int s = 0; s < kSeats && want < 0; s++)
                if (seat[I(s)] && in.use[I(s)] && !gave_up_[I(s)]) want = s;
        }
        if (want >= 0 && want != live_seat_) {
            from_ = live_seat_, live_seat_ = want;
            if (*pick_[I(want)] != live) return Write(o, want, "the item button is player " + std::to_string(want + 1) + "'s now");
        }
        return Done(o);
    }

    // What this seat's item button holds (none: not known yet).
    std::optional<std::uint32_t> PickOf(int seat) const {
        return seat >= 0 && seat < kSeats ? pick_[I(seat)] : std::nullopt;
    }
    int LiveSeat() const { return live_seat_; }
    void Reset() {
        pick_ = {}, live_seat_ = 0, from_ = 0, pending_.reset(), late_.reset(), gave_up_ = {}, back_ = false, age_ = -1;
    }

private:
    static std::size_t I(int seat) { return static_cast<std::size_t>(seat); }
    Out& Write(Out& o, int seat, std::string note) {
        pending_ = pick_[I(seat)], waited_ = 0, late_.reset();
        o.write = pending_, o.note = std::move(note);
        return Done(o);
    }
    Out& Done(Out& o) const {
        o.settled = !pending_.has_value();
        o.live_seat = live_seat_;
        // (a given-up player 1 is not held back: the button uses what the game has, as with the switch off)
        o.p1_item = o.settled && (live_seat_ == 0 || gave_up_[0]);
        return o;
    }

    std::array<std::optional<std::uint32_t>, kSeats> pick_{};
    int live_seat_ = 0, age_ = -1;
    int from_ = 0;                           // the seat whose pick was in the game when the last write was asked for (-1: nobody's)
    std::optional<std::uint32_t> pending_;
    std::uint32_t waited_ = 0;
    std::optional<std::uint32_t> late_;      // a given-up write's value (it may still land)
    int late_seat_ = 0;
    std::uint32_t late_age_ = 0;
    std::array<bool, kSeats> gave_up_{};     // no new write for this seat until it lets go of the item button
    bool back_ = false;
};

// ---- Whose half a player's item prompts are drawn in (F6) ---------------------------------------------------------
// The game has one set of prompt screens and raises them for whichever Player uses an item. The player who touched
// the item button, or closed a carousel, last is the one they are for (player 1 first when both do in one frame, and
// again when that player leaves).
class PromptOwner {
public:
    int Step(const std::array<bool, kSeats>& use, const std::array<bool, kSeats>& seat, int carousel_closed_by = -1) {
        int next = -1;
        for (int s = 0; s < kSeats && next < 0; s++) {
            const std::size_t i = static_cast<std::size_t>(s);
            if ((s == 0 || seat[i]) && use[i] && !was_[i]) next = s;
        }
        was_ = use;
        if (next < 0 && carousel_closed_by >= 0 && carousel_closed_by < kSeats) next = carousel_closed_by;
        if (next >= 0) owner_ = next;
        if (owner_ > 0 && !seat[static_cast<std::size_t>(owner_)]) owner_ = 0;
        return owner_;
    }
    int Owner() const { return owner_; }
    void Reset() { owner_ = 0, was_ = {}; }

private:
    int owner_ = 0;
    std::array<bool, kSeats> was_{};
};

inline constexpr std::uint64_t kActionGuide = 0x84c02d48, kActionGuideTips = 0x84c030e0;
inline bool IsPrompt(const Switches& sw, std::uint64_t vtable) {
    return vtable == kActionGuide || vtable == kActionGuideTips ||
           std::find(sw.prompt_screens.begin(), sw.prompt_screens.end(), vtable) != sw.prompt_screens.end();
}

// ---- Where a canvas goes (F3, F6) ----------------------------------------------------------------------------------
// UISystemOverlayScreen (nx2/oot_wide.py KEEP_ALSO): the dimming layer over the picture under the carousel.
inline constexpr std::uint64_t kOverlayScreen = 0x80020000 + 0x4bef4a0;
// UIShortCutBGScreen (KEEP_VTABLES bit 0, CoopLocalSplit::kKeepCanvases[0]): the carousel's backdrop, the blurred
// capture of the whole window. Kept whole: each half shows its own picture in it.
inline constexpr std::uint64_t kBackdropScreen = 0x80020000 + 0x4bed098;
enum class Role : std::uint8_t { hud, overlay, carousel };
// A HUD canvas while a carousel is up: one of the HUD's own screens (left where it is), the dimming overlay, or
// (every other screen) a part of the carousel.
inline Role RoleOf(std::uint64_t vtable) {
    if (vtable == kOverlayScreen) return Role::overlay;
    return CoopLocalHudAnchor::ScreenOf(vtable) != nullptr ? Role::hud : Role::carousel;
}

// Each player's view in the whole picture, as the split places them (also while a whole-picture moment is up).
struct Views {
    int whole_w = 0, whole_h = 0, count = 0;
    std::array<CoopLocalLayout::Rect, 4> rect{};
    const CoopLocalLayout::Rect* Of(int seat) const {
        return seat >= 0 && seat < count && whole_w > 0 && whole_h > 0 ? &rect[static_cast<std::size_t>(seat)] : nullptr;
    }
};
inline Views ViewsFor(int players, CoopLocalLayout::Split split, int whole_w, int whole_h) {
    Views v;
    if (players < 2 || whole_w <= 0 || whole_h <= 0) return v;
    const auto placed = CoopLocalLayout::Place(players, split, whole_w, whole_h);
    v.whole_w = whole_w, v.whole_h = whole_h, v.count = placed.count;
    for (int i = 0; i < placed.count && i < 4; i++) v.rect[static_cast<std::size_t>(i)] = placed.rect[static_cast<std::size_t>(i)];
    return v;
}

// The carousel in a view: the game's whole 16:9 layout as large as fits, in the middle of the view, times
// `scale_pct` about its own centre (over 100 it runs past the view's sides: a test switch, capped by F3b unless
// LICHII_COOP_LOCAL_QS_KEEPIN=0). F3c: `margin_pct` of the view's width kept free at each side.
inline CoopLocalSplit::Fit CarouselFit(const CoopLocalLayout::Rect& view, int whole_w, int whole_h, const CoopLocalQsStrip::Opts& o) {
    const CoopLocalHudAnchor::Box b = CoopLocalQsStrip::CarouselBox(view, whole_w, whole_h, o);
    if (!(b.w > 0) || !(b.h > 0)) return {};
    return CoopLocalHudAnchor::FitOf(b, whole_w, whole_h);
}
inline CoopLocalSplit::Fit CarouselFit(const CoopLocalLayout::Rect& view, int whole_w, int whole_h, int scale_pct = 100,
                                       bool keep_in = false, int margin_pct = 0) {
    return CarouselFit(view, whole_w, whole_h, CoopLocalQsStrip::Opts{scale_pct, keep_in, margin_pct});
}
// The carousel's box options as the switches set them (size, F3b, F3c). The ONE place they are read: FitFor fits the
// carousel with them, and anything drawn to match the carousel's box (rc2ui-dim's backdrop shade) must take its box
// from CarouselBoxOf with the same switches, so the two can never disagree (a margin or a size cap would otherwise
// leave a bright band between the game's gradient and the shade).
inline CoopLocalQsStrip::Opts BoxOpts(const Switches& sw) { return {sw.scale_pct, sw.keep_in, sw.margin_pct}; }
inline CoopLocalHudAnchor::Box CarouselBoxOf(const Switches& sw, const CoopLocalLayout::Rect& view, int whole_w, int whole_h) {
    return CoopLocalQsStrip::CarouselBox(view, whole_w, whole_h, BoxOpts(sw));
}

// A canvas's fit when this file has a say (none: the caller's own rule). `carousel_owner`: a carousel's canvases are
// to be fitted for this seat (-1: none up). `split_now`: the views are split this frame.
// `fresh`: (F6b) the screen came on screen after the prompt owner's item press, within the window (Live::Fresh).
inline std::optional<CoopLocalSplit::Fit> FitFor(const Switches& sw, std::uint64_t vtable, int carousel_owner,
                                                 int prompt_owner, const Views& views, bool split_now,
                                                 CoopLocalHud::FitMode mode, bool anchor_on, bool fresh = false) {
    if (sw.half && carousel_owner >= 0) {
        if (const CoopLocalLayout::Rect* view = views.Of(carousel_owner)) {
            switch (RoleOf(vtable)) {
            case Role::overlay: return CoopLocalSplit::HudFit(*view, views.whole_w, views.whole_h);
            case Role::carousel: return CarouselFit(*view, views.whole_w, views.whole_h, BoxOpts(sw));
            default: break;
            }
        }
    }
    if (sw.prompt_owner && split_now && prompt_owner >= 1 &&
        (IsPrompt(sw, vtable) || (sw.prompt_fresh && fresh && RoleOf(vtable) == Role::carousel)))
        if (const CoopLocalLayout::Rect* view = views.Of(prompt_owner))
            return CoopLocalHudAnchor::P1FitFor(*view, views.whole_w, views.whole_h, mode, vtable, anchor_on);
    return std::nullopt;
}

// ---- The whole of it, as the game side holds it --------------------------------------------------------------------
inline constexpr std::uint32_t kReadyMaxFrames = 4;    // the owner's L / R never waits longer for the item value
inline constexpr std::uint32_t kItemsStaleFrames = 30; // no item step for this long: player 1's item button is let go
inline constexpr std::uint32_t kStalePolls = 240;      // pad polls with no calc frame: the word is left as it is

class Live {
public:
    explicit Live(Switches sw = {}) : sw_(std::move(sw)) {}
    const Switches& Switch() const { return sw_; }

    struct In {
        bool local = false;       // local co-op with an extra player in play, in a game
        bool can_start = false;   // the views are split and nothing else is up
        bool world_stopped = false;
        bool backdrop = false;    // the carousel's backdrop canvas (kBackdropScreen) was drawn in the last 2 frames
        bool stop = false;
        bool menu_up = false;     // a pause or menu of the game's is up (not a carousel)
        int menu_by = 0;          // whose buttons opened the last menu (Router::MenuBy)
        ExtraPads extra{};        // each extra player's own pad now
        std::array<bool, CoopLocalInput::kMostExtra> in_play{};   // its Player is there
        std::uint64_t frame = 0;  // the calc frame (F6b: when each item press came)
    };
    struct Out {
        SessionOut session;
        int prompt_owner = 0;
        bool keeps_split = false;         // the carousel is not a whole-picture moment (the opt-in switch)
        std::vector<std::string> notes;   // for the log
    };

    // The calc thread, each frame, before the moments and the HUD's fit.
    Out Step(const In& in) {
        Out o;
        polls_.store(0, std::memory_order_relaxed);
        const std::uint64_t p1 = p1_raw_.load(std::memory_order_relaxed);
        if (!in.local || !sw_.Any()) {
            if (session_.Active() || snap_.load(std::memory_order_relaxed) != 0) {
                session_.Reset(), prompt_.Reset();
                snap_.store(0, std::memory_order_relaxed);
            }
            seat_ = {}, use_ = {}, menu_owner_ = -1, menu_was_ = false, local_ = false, session_owner_ = -1;
            use_was_ = {}, press_frame_ = {}, p1_a_frame_ = 0, p1_a_was_ = false, window_said_ = 0;
            return o;
        }
        local_ = true;
        SessionIn si;
        si.can_start = in.can_start, si.world_stopped = in.world_stopped, si.stop = in.stop;
        si.backdrop = in.backdrop || !sw_.backdrop;
        si.next = sw_.next;
        si.holds[0] = (p1 & kOpenButtons) != 0, si.may[0] = true;
        seat_ = {}, use_ = {};
        seat_[0] = true, use_[0] = (p1 & kItemButton) != 0;
        for (int k = 1; k < kSeats; k++) {
            const Pad& pad = in.extra[static_cast<std::size_t>(k - 1)];
            const bool there = pad.there && in.in_play[static_cast<std::size_t>(k - 1)];
            seat_[I(k)] = in.in_play[static_cast<std::size_t>(k - 1)];
            si.holds[I(k)] = there && (pad.buttons & kOpenButtons) != 0;
            si.may[I(k)] = there && sw_.p2_open;
            use_[I(k)] = there && (pad.buttons & kItemButton) != 0;
        }
        o.session = session_.Step(si);
        const SessionOut& s = o.session;
        if (s.started) {
            items_ok_ = !sw_.per_seat;
            o.notes.push_back("quick swap: player " + std::to_string(s.owner + 1) + " holds L or R: the carousel is theirs" +
                              (sw_.half ? ", drawn in their half" : ""));
        }
        if (s.opened) o.notes.push_back("quick swap: open for player " + std::to_string(s.owner + 1) +
                                        (sw_.owner ? " (only their pad moves it)" : ""));
        if (s.expired)
            o.notes.push_back("quick swap: nothing opened for player " + std::to_string(s.was_owner + 1) +
                              "'s L or R: it needs a new press" +
                              (s.gap_only ? " (the world stopped, but the carousel's backdrop was not seen)" : ""));
        else if (s.ended)
            o.notes.push_back("quick swap: player " + std::to_string(s.was_owner + 1) + "'s carousel is gone");
        if (s.refused >= 0)
            o.notes.push_back("quick swap: player " + std::to_string(s.refused + 1) + "'s L or R waits: player " +
                              std::to_string(s.owner + 1) + "'s carousel is up" +
                              (sw_.next ? " (theirs comes next while they hold it)" : ""));
        if (s.handed >= 0)
            o.notes.push_back("quick swap: player " + std::to_string(s.handed + 1) + " still holds L or R: their carousel "
                              "comes next (LICHII_COOP_LOCAL_QS_NEXT=0: a new press)");
        session_owner_ = s.owner;
        // (a pause menu's owner, for its Items page: who opened it)
        if (in.menu_up && !menu_was_ && !session_.Active()) menu_owner_ = in.menu_by >= 0 && in.menu_by < kSeats ? in.menu_by : 0;
        if (!in.menu_up) menu_owner_ = -1;
        menu_was_ = in.menu_up;
        prompt_.Step(use_, seat_, s.ended && s.was_open ? s.was_owner : -1);   // (a carousel that was really up)
        for (int k = 0; k < kSeats; k++) {   // (F6b: the frame of each seat's last item press)
            if (use_[I(k)] && !use_was_[I(k)]) press_frame_[I(k)] = in.frame + 1;
            if (!seat_[I(k)]) press_frame_[I(k)] = 0;
        }
        use_was_ = use_;
        // (F6c: player 1's A ends an extra player's prompt window)
        const bool p1_a = (p1 & kP1Talk) != 0;
        if (p1_a && !p1_a_was_) p1_a_frame_ = in.frame + 1;
        p1_a_was_ = p1_a;
        frame_now_ = in.frame;
        o.prompt_owner = prompt_.Owner();
        if (sw_.prompt_window && o.prompt_owner >= 1 && o.prompt_owner < kSeats && use_[I(o.prompt_owner)] &&
            !use_was_prev_[I(o.prompt_owner)] && InWindow() && window_said_ < 40) {
            window_said_++;
            o.notes.push_back("prompt: player " + std::to_string(o.prompt_owner + 1) + "'s item press: unnamed screens go to their half for " +
                              std::to_string(sw_.prompt_window_frames) + " frames (F6c)");
        }
        use_was_prev_ = use_;
        o.keeps_split = sw_.stay_split && session_.Active();
        can_start_ = in.can_start;
        if (items_idle_ < 0xffffff) items_idle_++;
        if (items_idle_ > kItemsStaleFrames) p1_item_ = true, items_ok_ = true;
        return o;
    }

    // The calc thread, after the HUD's fit of this frame is written: what the input thread may do now.
    void Publish() {
        if (!local_) return;
        Snapshot n;
        n.on = true;
        n.guard = can_start_;
        n.owner = session_.Owner();
        n.ready = session_.Active() && (!sw_.Delays() || (session_.Frames() >= 1 && (items_ok_ || session_.Frames() >= kReadyMaxFrames)));
        n.lock = session_.Lock();
        n.closing = session_.Closing();
        n.p1_item = p1_item_;
        snap_.store(n.Pack(), std::memory_order_relaxed);
    }

    // The calc thread, each frame after Step where the game's flags are read (coop_local_quickswap_game.h): the
    // game's item value in, what to write out.
    SeatItems::Out Items(bool adult, std::optional<std::uint32_t> live) {
        SeatItems::In in;
        in.on = sw_.per_seat && local_;
        in.adult = adult, in.live = live;
        in.seat = seat_, in.use = use_;
        in.session_owner = session_owner_, in.menu_owner = menu_owner_;
        items_idle_ = 0;
        if (!in.on) {   // (the last extra player left: player 1's pick goes back, once; nothing in solo play)
            SeatItems::Out out;
            if (items_on_) out = items_.Step(in), items_.Reset();
            items_on_ = false, p1_item_ = true, items_ok_ = true;
            return out;
        }
        items_on_ = true;
        SeatItems::Out out = items_.Step(in);
        p1_item_ = !live || out.p1_item;
        if (session_owner_ >= 0 && (!live || (out.settled && out.live_seat == session_owner_))) items_ok_ = true;
        Publish();
        return out;
    }

    // The game's input thread (hos_coop_pad): player 1's word and sticks as the game gets them.
    std::uint64_t OnPad(std::uint64_t p1, std::int32_t p1_stick[4],
                        const std::function<bool(int, std::uint64_t*, std::int32_t*)>& read_extra, bool* skip_merge) const {
        p1_raw_.store(p1, std::memory_order_relaxed);
        const Snapshot s = Snapshot::Unpack(snap_.load(std::memory_order_relaxed));
        if (skip_merge) *skip_merge = false;
        if (!s.on) return p1;
        // (the calc thread stopped stepping: a load, the title. Nothing of ours is held back or put in then)
        if (polls_.fetch_add(1, std::memory_order_relaxed) >= kStalePolls) return p1;
        ExtraPads extra{};
        if (s.owner >= 1 && read_extra) {
            Pad& pad = extra[static_cast<std::size_t>(s.owner - 1)];
            pad.there = read_extra(s.owner, &pad.buttons, pad.stick);
        }
        return Filter(sw_, s, p1, p1_stick, extra, skip_merge);
    }

    // (rc2-auto-9, coop_local_ocarina_half.h) A fit asked before this file's own rule, with FitFor's vtable, views,
    // split_now and appeared (an Ocarina an extra player opened: its screens in her half). Empty: none is asked. Set
    // and called on the calc thread only.
    using First = std::function<std::optional<CoopLocalSplit::Fit>(std::uint64_t, const Views&, bool, std::optional<std::uint64_t>)>;
    static First& FitFirst() {
        static First first;
        return first;
    }

    // The calc thread (the HUD canvases' step): this canvas's fit, when this file has a say.
    // `appeared`: the calc frame since which the screen is drawn without a break (coop_local_prompts.h; none: not
    // drawn now or not known).
    std::optional<CoopLocalSplit::Fit> FitFor(std::uint64_t vtable, const Views& views, bool split_now,
                                              CoopLocalHud::FitMode mode, bool anchor_on,
                                              std::optional<std::uint64_t> appeared = std::nullopt) const {
        if (const First& first = FitFirst())   // (rc2-auto-9)
            if (const auto f = first(vtable, views, split_now, appeared)) return f;
        if (!local_) return std::nullopt;
        return CoopLocalQuickSwap::FitFor(sw_, vtable, session_.Fits() ? session_.Owner() : -1, prompt_.Owner(), views,
                                          split_now, mode, anchor_on, Fresh(appeared));
    }
    // F6b: a screen that came on screen at `appeared` came after the prompt owner's last item press, within the
    // window, and that press is newer than player 1's (an extra player's prompt owner only).
    bool Fresh(std::optional<std::uint64_t> appeared) const {
        const int o = prompt_.Owner();
        if (sw_.prompt_window) return appeared.has_value() && InWindow();   // (F6c)
        if (!appeared || o < 1 || o >= kSeats || !sw_.prompt_fresh) return false;
        const std::uint64_t at = press_frame_[I(o)];
        if (at == 0 || at <= press_frame_[0]) return false;
        const std::uint64_t press = at - 1;
        return *appeared >= press && *appeared <= press + static_cast<std::uint64_t>(sw_.prompt_fresh_frames);
    }
    // F6c: the calc frame now is within the window of the prompt owner's (an extra player's) last item press, and
    // that press is newer than player 1's last item and A presses.
    bool InWindow() const {
        const int o = prompt_.Owner();
        if (!sw_.prompt_window || o < 1 || o >= kSeats) return false;
        const std::uint64_t at = press_frame_[I(o)];
        if (at == 0 || at <= press_frame_[0] || at <= p1_a_frame_) return false;
        const std::uint64_t press = at - 1;
        return frame_now_ >= press && frame_now_ <= press + static_cast<std::uint64_t>(sw_.prompt_window_frames);
    }
    // The canvases are fitted even while the picture is whole (the carousel's own moment).
    bool FitsNow() const { return local_ && sw_.half && session_.Fits(); }
    // (F3b, the calc thread, with FitsNow) once per carousel: where its box is in the opener's view, for the log.
    std::optional<std::string> BoxNote(const Views& views) {
        if (!FitsNow() || session_.Owner() < 0) {
            box_said_ = false;
            return std::nullopt;
        }
        const CoopLocalLayout::Rect* view = views.Of(session_.Owner());
        if (box_said_ || view == nullptr || box_notes_ >= 60) return std::nullopt;
        box_said_ = true, box_notes_++;
        return CoopLocalQsStrip::Describe(session_.Owner(), *view, views.whole_w, views.whole_h, BoxOpts(sw_));
    }

    // What this seat's item button holds, for its HUD icon (none: the game's value).
    std::optional<std::uint32_t> ItemOf(int seat) const {
        return sw_.per_seat && local_ ? items_.PickOf(seat) : std::nullopt;
    }
    bool Local() const { return local_; }
    const Session& TheSession() const { return session_; }
    Snapshot Now() const { return Snapshot::Unpack(snap_.load(std::memory_order_relaxed)); }

private:
    static std::size_t I(int seat) { return static_cast<std::size_t>(seat); }

    Switches sw_;
    Session session_;
    SeatItems items_;
    PromptOwner prompt_;
    std::array<bool, kSeats> seat_{}, use_{}, use_was_{};
    std::array<std::uint64_t, kSeats> press_frame_{};   // (frame + 1 of each seat's last item press; 0: none)
    std::array<bool, kSeats> use_was_prev_{};           // (F6c: the note's own edge)
    std::uint64_t p1_a_frame_ = 0, frame_now_ = 0;      // (F6c: frame + 1 of player 1's last A; the step's frame)
    bool p1_a_was_ = false;
    int window_said_ = 0;
    bool box_said_ = false;   // (F3b: this carousel's box was put in the log)
    int box_notes_ = 0;
    int session_owner_ = -1, menu_owner_ = -1;
    bool menu_was_ = false, local_ = false, can_start_ = false;
    bool items_ok_ = true, p1_item_ = true, items_on_ = false;
    std::uint32_t items_idle_ = 0;
    mutable std::atomic<std::uint64_t> p1_raw_{0};
    mutable std::atomic<std::uint32_t> polls_{0};
    std::atomic<std::uint32_t> snap_{0};
};

}  // namespace CoopLocalQuickSwap
