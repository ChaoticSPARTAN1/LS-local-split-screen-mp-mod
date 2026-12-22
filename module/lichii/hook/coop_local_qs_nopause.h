// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: one player's quick item swap leaves the world running for the other player (ChaoticSPARTAN1 2026-11-21: "make
// sure swapping on one screen still allows the other player to move freely as the other selects and doesn't go into
// pause or slow mo or anything"). Credit: ChaoticSPARTAN1.
//
// What the game does (read from main, build e0f3ccfa; round sak12 showed the result: while player 2's carousel was up,
// player 1's A / B / d-pad / stick changed 0.0 % of the picture, and the log said "views: whole: a menu or the pause
// screen"):
//  - The carousel is the AssignableItemShortCut case of Main's selector (docs/scenes.md). Its graph ShortCut.module runs
//    ShortCutPauseOn.module: ChangePreGamePause.module and GamePauseOn.module -> ChangeGamePause.module, whose node
//    SeqOneShotRequestPause (its execute main+0xd9aec0) takes the Murmur3 of its PauseType string ("PreGamePause",
//    "GamePause"), finds that entry in the pause manager P = [[main+0x4cba6d8]] (u32 count at +0, 32-byte entries at
//    [P+8]: the type's id at +0x8, its counter at +0x1c), adds 1 to the counter (ldadd) and calls
//    (P+0x48)->vtable[0](P+0x48, id, 1). SeqOneShotReleasePause (main+0xdad2c0) takes 1 off when it is not 0 (the low
//    31 bits, a compare-and-swap) and makes the same call with 0. ShortCutPauseOff.module -> GamePauseOff.module undoes
//    it (also ChangePostGamePause.module, "PostGamePause").
//  - While any pause is on (a bit of P+0x30..+0x3c), the Player's pad read (main+0x574ab0, at +0x574b0c) skips its input
//    and the world is not stepped or drawn (no gameplay view, so the split went whole): both Links stand still.
//  - The carousel's own controller reads do not need the pause: SeqQueryControllerGetMask (vtable main+0x4bc4560)
//    computes through main+0x66ce50, which is wrap 20 (hookshot patch 0100, live), and the UI's other reads go through
//    getController main+0x3b25e00, which is wrap 19 (patch 0017, live; its callers at main+0x28823e4 .. +0x288a334, the
//    UI's input code). The blurred picture under it is UIShortCutBGScreen's own capture of the whole window (the
//    capture nodes main+0x32dada0 / +0x32cf490 only set flags on that screen).
//
// What this file adds (module only: no game build, no renderer build), only while local co-op is split with a second
// player in play and a carousel session (coop_local_quickswap.h Session) is up or just ended:
//  N1 the pause is let go again: at the frame site (a game-call caller) a shortcut pause the game asked for since the
//     press (above the counts it had just before the press) is released exactly as SeqOneShotReleasePause does
//     (counter - 1, then the same call with 0). The game's own release at ShortCutPauseOff later finds 0 and leaves it
//     there (its saturating rule). The gates (review B3), so the full-screen pause and any other system's pause stay
//     the game's:
//       - nothing at all while any seat holds plus or minus, or for kPressBlockMs after a press made since the window
//         opened (the pad thread latches both players' presses, before the game's calc step sees them);
//       - PreGamePause / GamePause: one release per type per carousel opening (the press, or a re-open of the same
//         session), and only within `early` frames of it (the carousel asks at its opening); never in the grace;
//       - PostGamePause (asked at the close): in the session and its grace, at most `releases` a session.
//     "Up" (the carousel is on screen, Session's open) is then the game's own flag Sequence_IsPause /
//     Sequence_IsPreGamePause instead of "no gameplay view for a while".
//  N2 the views stay split under it and the carousel's backdrop is not taken for a menu (the merge and the whole-picture
//     moment stay off); another keep-whole screen (a pause, a fade) still is.
//  N3 the still blurred backdrop (UIShortCutBGScreen) is not drawn: it would lay a frozen picture over the other half.
//     The carousel's own darkening (ShortCut_01 P_Bg_00, rc2ui-dim's shade) and the dimming overlay stay in the
//     opener's half (ship with rc2ui-dim and its join, else P_Bg_00's edge shows over the live world).
//  N4 (a player 2 carousel) the carousel reads player 2's own controller: wrap 20 for the SeqQueryControllerGetMask nodes
//     (their fields get controller k's words after the node ran, as player 2's Link's nodes do), wrap 19 for every other
//     getController(0) that is not a Player's read. Controller 0 is player 1's own pad (player 1's Link moves), with
//     the owner's L / R in it while the press is armed (the game's open trigger reads it there today: `return p1 |
//     open` of the quick swap's Filter, review B1), and without L or R once the carousel is up (wraps 19 / 20 give the
//     carousel her hold then; LICHII_COOP_LOCAL_QS_NOPAUSE_KEEPLR=1 keeps her L / R in controller 0 while it is up too).
//  N5 the opener's own Link stands once the carousel is shown, and for kHoldTailFrames after it (her closing press):
//     its Player's reads (sites 0 and 1, patch 0024) take an idle controller (no pad on it: the game's own check
//     zeroes what is read), and its AI input nodes (wraps 20, 21) get zeros. Player 1's Link is the game's first Player.
//  N6 the drop (review B4): the world runs under a live carousel, so the world can change under it. On a load or no
//     game, a cutscene or another keep-whole screen, the opener's Link gone or new (a scene change), the opener's Link
//     hit, or either Link down, the session is dropped: no more releases (but the PostGamePause of a close while the
//     world runs on), routing ends, the opener's Link stays held, and the opener's L / R is withheld from controller 0
//     (and so from every read of the carousel) until she lets go: the game closes its own carousel, its own way. The drop
//     ends when the game's pause flags are down and the session is over (logged: closed after N frames), or after
//     `drop_frames` (logged loudly: the carousel did NOT close).
//
// Switches (ChaoticSPARTAN1's batch rule: each restores today's behaviour when off):
//  LICHII_COOP_LOCAL_QS_NOPAUSE=0        all of it off: the game's pause, controller 0 for both, the whole picture
//  LICHII_COOP_LOCAL_QS_NOPAUSE_HOLD=0   the opener's Link is not held (it acts on the carousel's buttons)
//  LICHII_COOP_LOCAL_QS_NOPAUSE_ROUTE=0  a player 2 carousel takes controller 0 as before (player 1's pad is replaced
//                                        by hers while it is up: player 1 cannot move then)
//  LICHII_COOP_LOCAL_QS_NOPAUSE_KEEPLR=1 the owner's L / R stay in controller 0 while her carousel is up (not only armed)
//  LICHII_COOP_LOCAL_QS_NOPAUSE_BLUR=1   the game's blurred still backdrop is drawn (over both halves)
//  LICHII_COOP_LOCAL_QS_NOPAUSE_SPLIT=0  the views go whole under the carousel as before
//  LICHII_COOP_LOCAL_QS_NOPAUSE_DROP=0   no drop: a hazard is not watched, a stop just ends the window (round 1)
//  LICHII_COOP_LOCAL_QS_NOPAUSE_GRACE=<0..240>       frames after a session that its PostGamePause is let go (30)
//  LICHII_COOP_LOCAL_QS_NOPAUSE_RELEASES=<1..20>     PostGamePause releases per session at most (3); also the cap of
//                                                    Pre/GamePause releases (one per opening)
//  LICHII_COOP_LOCAL_QS_NOPAUSE_EARLY=<2..120>       frames after an opening its Pre/GamePause is let go (45)
//  LICHII_COOP_LOCAL_QS_NOPAUSE_DROP_FRAMES=<10..600> the longest drop (120)
//  LICHII_COOP_LOCAL_QS_NOPAUSE_TRACE=1  (rounds) both Links' positions every 30 frames in split play, not only under
//                                        a carousel: the round's baseline walk
// The full-screen pause (plus, minus) stays a real pause for both: a press ends the session (Session's stop) and holds
// every release back (the gates above).
//
// Threads: Live::Frame on the calc thread (the split step); Releaser and Live::Gate at the frame site (the game-call
// caller); the For* functions and the atomics on any game thread (wraps, pad sites, the HUD site, the pad thread).
// Standard C++ only, so the tests build it (tests/lichii/local_qs_nopause_test.cpp).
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

#include "coop_local_input.h"

namespace CoopLocalQsNoPause {

// ---- The game's facts (main offsets; build e0f3ccfa) ----------------------------------------------------------------
namespace addr {
inline constexpr std::uint64_t kPauseMgrGot = 0x4cba6d8;     // [main+this] = &G, [G] = the pause manager P
inline constexpr std::uint64_t kCount = 0x0;                 // u32: entries
inline constexpr std::uint64_t kEntries = 0x8;               // u64: the entries, kEntrySize each
inline constexpr std::uint64_t kEntrySize = 0x20;
inline constexpr std::uint64_t kEntryId = 0x8;               // u32: Murmur3 of the pause type's name
inline constexpr std::uint64_t kEntryCounter = 0x1c;         // u32: requests (low 31 bits)
inline constexpr std::uint64_t kNotify = 0x48;               // the object whose vtable[0](obj, id, on) the nodes call
inline constexpr std::uint64_t kSeqGetMaskVtable = 0x4bc4560;  // SeqQueryControllerGetMask (calc main+0x66ce50)
inline constexpr std::uint64_t kRequestPauseExec = 0xd9aec0;   // (for the log and plan B: SeqOneShotRequestPause)
inline constexpr std::uint64_t kReleasePauseExec = 0xdad2c0;   // (SeqOneShotReleasePause)
// (review S5) Where main's code and data lie: the notify function must be inside main's code, its vtable inside main's
// image (the controller manager's pointer at main+0x4e92f10 is in the image, so it reaches past that).
inline constexpr std::uint64_t kCodeEnd = 0x3c461d0;
inline constexpr std::uint64_t kImageEnd = 0x5000000;
// The UI's input code that reads getController (for the log's return addresses: in this range or not).
inline constexpr std::uint64_t kUiReadsFrom = 0x2880000, kUiReadsTo = 0x2890000;
}  // namespace addr
inline constexpr std::uint32_t kMaxEntries = 64;              // more than that: not the pause manager, nothing is done

// Murmur3 (x86 32, seed 0) of the names, as the game hashes them (checked: UI_IsNeedOpenShortCut gives 0xe596d2bb, the
// value Main's selector reads at main+0x33040e4).
inline constexpr std::uint32_t kPreGamePause = 0xb584333e, kGamePause = 0xba597383, kPostGamePause = 0x90ddf88b;
inline constexpr std::array<std::uint32_t, 3> kTypes{kPreGamePause, kGamePause, kPostGamePause};
inline constexpr std::uint32_t kFlagIsPause = 0x604aebe1;      // Sequence_IsPause
inline constexpr std::uint32_t kFlagIsPrePause = 0xbf5bf25f;   // Sequence_IsPreGamePause
inline const char* TypeName(std::uint32_t id) {
    switch (id) {
    case kPreGamePause: return "PreGamePause";
    case kGamePause: return "GamePause";
    case kPostGamePause: return "PostGamePause";
    }
    return "?";
}
inline bool IsPost(std::uint32_t id) { return id == kPostGamePause; }

// Switch NpadButton bits (as hos_coop_pad gives them, coop_local_quickswap.h).
inline constexpr std::uint64_t kL = 1ull << 6, kR = 1ull << 7, kPlus = 1ull << 10, kMinus = 1ull << 11;
inline constexpr std::uint64_t kOpen = kL | kR, kMenu = kPlus | kMinus;
// How long a plus / minus press holds every release back (as long as it keeps the picture whole, coop_local_split.h
// kPressWholeMs; the pause screen it opens is up by then and is the game's own).
inline constexpr std::int64_t kPressBlockMs = 700;
// The opener's Link stays held this many frames after her session (her closing A / B, review S8; the session's own
// closing phase already holds it kTailFrames after the carousel is gone, and the held reads make no press edge).
inline constexpr std::uint32_t kHoldTailFrames = 4;
// After the first opening of a session its Pre/GamePause may still be let go this many frames (the carousel asks just
// before it shows).
inline constexpr std::uint32_t kAfterOpenFrames = 10;

// Murmur3 x86 32 with seed 0 (the tests check the constants above with it).
inline std::uint32_t Murmur3(const char* s) {
    const std::size_t n = std::strlen(s);
    const auto rotl = [](std::uint32_t x, int r) { return (x << r) | (x >> (32 - r)); };
    std::uint32_t h = 0;
    const std::uint32_t c1 = 0xcc9e2d51u, c2 = 0x1b873593u;
    std::size_t i = 0;
    for (; i + 4 <= n; i += 4) {
        std::uint32_t k = static_cast<std::uint32_t>(static_cast<unsigned char>(s[i])) |
                          static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 1])) << 8 |
                          static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 2])) << 16 |
                          static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 3])) << 24;
        k *= c1, k = rotl(k, 15), k *= c2;
        h ^= k, h = rotl(h, 13), h = h * 5 + 0xe6546b64u;
    }
    std::uint32_t k = 0;
    switch (n & 3) {
    case 3: k ^= static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 2])) << 16; [[fallthrough]];
    case 2: k ^= static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 1])) << 8; [[fallthrough]];
    case 1:
        k ^= static_cast<std::uint32_t>(static_cast<unsigned char>(s[i]));
        k *= c1, k = rotl(k, 15), k *= c2, h ^= k;
    }
    h ^= static_cast<std::uint32_t>(n);
    h ^= h >> 16, h *= 0x85ebca6bu, h ^= h >> 13, h *= 0xc2b2ae35u, h ^= h >> 16;
    return h;
}

struct Switches {
    bool on = true;        // LICHII_COOP_LOCAL_QS_NOPAUSE=0: off
    bool hold = true;      // LICHII_COOP_LOCAL_QS_NOPAUSE_HOLD=0
    bool route = true;     // LICHII_COOP_LOCAL_QS_NOPAUSE_ROUTE=0
    bool keep_lr = false;  // LICHII_COOP_LOCAL_QS_NOPAUSE_KEEPLR=1
    bool blur = false;     // LICHII_COOP_LOCAL_QS_NOPAUSE_BLUR=1: the still backdrop is drawn
    bool split = true;     // LICHII_COOP_LOCAL_QS_NOPAUSE_SPLIT=0
    bool drop = true;      // LICHII_COOP_LOCAL_QS_NOPAUSE_DROP=0
    bool trace = false;    // LICHII_COOP_LOCAL_QS_NOPAUSE_TRACE=1
    int grace = 30;        // frames
    int releases = 3;      // per session
    int early = 45;        // frames
    int drop_frames = 120; // frames

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto is = [&](const char* n, const char* v) {
            const char* e = get(n);
            return e != nullptr && std::strcmp(e, v) == 0;
        };
        const auto num = [&](const char* n, int otherwise, int low, int high) {
            const char* v = get(n);
            if (v == nullptr || *v == '\0') return otherwise;
            char* end = nullptr;
            const long x = std::strtol(v, &end, 10);
            return end == v ? otherwise : static_cast<int>(std::clamp<long>(x, low, high));
        };
        Switches s;
        s.on = !is("LICHII_COOP_LOCAL_QS_NOPAUSE", "0");
        s.hold = !is("LICHII_COOP_LOCAL_QS_NOPAUSE_HOLD", "0");
        s.route = !is("LICHII_COOP_LOCAL_QS_NOPAUSE_ROUTE", "0");
        s.keep_lr = is("LICHII_COOP_LOCAL_QS_NOPAUSE_KEEPLR", "1");
        s.blur = is("LICHII_COOP_LOCAL_QS_NOPAUSE_BLUR", "1");
        s.split = !is("LICHII_COOP_LOCAL_QS_NOPAUSE_SPLIT", "0");
        s.drop = !is("LICHII_COOP_LOCAL_QS_NOPAUSE_DROP", "0");
        s.trace = is("LICHII_COOP_LOCAL_QS_NOPAUSE_TRACE", "1");
        s.grace = num("LICHII_COOP_LOCAL_QS_NOPAUSE_GRACE", 30, 0, 240);
        s.releases = num("LICHII_COOP_LOCAL_QS_NOPAUSE_RELEASES", 3, 1, 20);
        s.early = num("LICHII_COOP_LOCAL_QS_NOPAUSE_EARLY", 45, 2, 120);
        s.drop_frames = num("LICHII_COOP_LOCAL_QS_NOPAUSE_DROP_FRAMES", 120, 10, 600);
        if (!s.on) s.hold = s.route = s.split = s.drop = s.keep_lr = s.trace = false, s.blur = true;
        return s;
    }
};

// ---- What can end a carousel while the world runs (calc thread; review B4) -----------------------------------------
// Watches the opener's Link and both Links' hearts while a session of ours is live. Returns the reason to drop it, or
// nullptr. A hit on the other player (the walker) is play, not a reason (but a Link down is: the game's game over, a
// respawn). With shared hearts both read one life, so any hit is the opener's too.
class Hazards {
public:
    // `watch`: a session of ours is live; `fresh`: it started this frame (the opener's Link and hearts as they are now).
    const char* Step(bool watch, bool fresh, std::uint64_t opener, std::optional<std::int32_t> opener_life,
                     std::optional<std::int32_t> other_life) {
        if (!watch) {
            armed_ = false;
            return nullptr;
        }
        if (fresh || !armed_ || actor_ == 0) {
            armed_ = true, actor_ = opener, Keep(opener_life);
            return nullptr;
        }
        if (opener != actor_) return "the opener's Link is gone or new (a scene change)";
        if ((opener_life && *opener_life <= 0) || (other_life && *other_life <= 0)) return "a Link is down";
        if (opener_life && have_ && *opener_life < life_) return "the opener's Link was hit";
        Keep(opener_life);   // (a heart picked up: from there)
        return nullptr;
    }

private:
    void Keep(std::optional<std::int32_t> life) {
        have_ = life.has_value();
        life_ = life.value_or(0);
    }
    bool armed_ = false, have_ = false;
    std::uint64_t actor_ = 0;
    std::int32_t life_ = 0;
};

// ---- The session's window (calc thread) ----------------------------------------------------------------------------
struct In {
    bool local = false;    // local co-op split, a second player in play, in a game
    bool active = false;   // a quick swap session is up (armed, open or closing: Session::Active)
    int owner = -1;        // its opener's seat (0 player 1)
    bool shown = true;     // it is on screen (Session open or closing; armed is a press that may open nothing yet)
    bool started = false;  // a session started this frame (a new press: the budgets start again)
    bool opened = false;   // the carousel showed this frame (Session's opened: from armed, or again from closing)
    bool stop = false;     // plus or minus pressed, a cutscene, another keep-whole screen: not ours any more
    bool pause_press = false;   // (with stop) it was plus or minus: the game's full-screen pause, no drop
    const char* hazard = nullptr;   // Hazards::Step's reason
    bool flag = false;     // the game's pause flags (Sequence_IsPause, Sequence_IsPreGamePause): its carousel is up
};
struct Out {
    bool window = false;    // the shortcut's pauses may be let go now (with may_main / may_post)
    bool live = false;      // the session itself is on (not its grace, not a drop): its hazards are watched
    bool may_main = false;  // PreGamePause / GamePause: in an opening's first frames
    bool may_post = false;  // PostGamePause
    std::uint32_t epoch = 0;   // one Pre/GamePause release per type per epoch (one per opening)
    int route_seat = -1;    // N4: the carousel reads this extra player's controller (-1: controller 0, the game's)
    bool keep_open = false; // B1: controller 0 keeps the owner's L / R (armed: the game's open trigger)
    int hold_seat = -1;     // N5: this seat's Link stands (-1: nobody's)
    int drop_seat = -1;     // N6: dropping this seat's carousel (its L / R withheld from controller 0)
    bool keep_split = false;    // N2
    bool carousel_time = false; // N2: the carousel's backdrop is not a menu now
    bool hide_blur = false;     // N3
    bool ended = false;     // the window closed this frame (for the log)
    const char* dropped = nullptr;   // a drop began this frame: why
    bool drop_ended = false;    // the drop ended this frame
    bool drop_closed = false;   // (drop_ended) the game's carousel closed (else: the longest drop ran out)
    bool drop_new = false;      // (drop_ended) a new session of the same seat began meanwhile
    std::uint32_t drop_frames = 0;   // (drop_ended) how long it took
    bool operator==(const Out&) const = default;
};

class Window {
public:
    explicit Window(Switches sw = {}) : sw_(sw) {}
    const Switches& Switch() const { return sw_; }

    Out Step(const In& in) {
        Out o;
        if (!sw_.on) {
            Reset();
            return o;
        }
        frame_++;
        if (dropping_) {
            if (!StepDrop(in, o)) return o;
            // (the drop gave way to a new press of the same seat: that session, below)
        }
        const bool live = in.local && in.active && in.owner >= 0 && !in.stop && in.hazard == nullptr;
        if (open_ && live_ && sw_.drop && !in.pause_press && (!in.local || in.stop || in.hazard != nullptr)) {
            // (N6: the world changed under a live carousel; plus / minus is the game's own pause, the window just ends)
            BeginDrop(!in.local ? "a load, or no game in play" : in.stop ? "a cutscene or another screen" : in.hazard, o);
            FillDrop(in, o);
            return o;
        }
        if (!in.local) {
            const bool was = open_;
            Reset();
            o.ended = was;
            return o;
        }
        if (in.started) serial_.fetch_add(1, std::memory_order_relaxed);
        if (live) {
            if (in.started || !open_ || owner_ != in.owner) {
                // (a new session: its first token)
                owner_ = in.owner, opened_once_ = false, shown_ever_ = false;
                epoch_++, token_until_ = frame_ + static_cast<std::uint32_t>(sw_.early);
            }
            if (in.opened) {
                if (opened_once_) epoch_++, token_until_ = frame_ + static_cast<std::uint32_t>(sw_.early);   // (a re-open)
                else token_until_ = std::max(token_until_, frame_ + kAfterOpenFrames);
                opened_once_ = true;
            }
            since_end_ = 0, open_ = true, live_ = true;
        } else if (open_) {
            // (a stop ends it at once; else the grace after the session, for the game's PostGamePause and the fade)
            live_ = false;
            if (in.stop || ++since_end_ > static_cast<std::uint32_t>(sw_.grace)) {
                Reset();
                o.ended = true;
                return o;
            }
        }
        if (!open_) return o;
        o.window = true;
        o.live = live;
        o.epoch = epoch_;
        o.may_main = live && frame_ <= token_until_;
        o.may_post = true;
        o.route_seat = sw_.route && live && owner_ >= 1 ? owner_ : -1;
        o.keep_open = o.route_seat >= 1 && (!in.shown || sw_.keep_lr);
        if (sw_.hold && (live ? in.shown : (shown_ever_ && since_end_ <= kHoldTailFrames))) o.hold_seat = owner_;
        if (live && in.shown) shown_ever_ = true;
        o.keep_split = sw_.split;
        o.carousel_time = true;
        o.hide_blur = !sw_.blur;
        return o;
    }
    bool Open() const { return open_; }
    bool Dropping() const { return dropping_; }
    int Owner() const { return open_ || dropping_ ? owner_ : -1; }
    std::uint32_t Serial() const { return serial_.load(std::memory_order_relaxed); }   // one more for each session
    void Reset() {
        open_ = live_ = dropping_ = shown_ever_ = opened_once_ = false, owner_ = -1, since_end_ = 0, drop_for_ = 0;
    }

private:
    void BeginDrop(const char* why, Out& o) {
        dropping_ = true, open_ = false, live_ = false, drop_for_ = 0;
        o.dropped = why;
    }
    void FillDrop(const In& in, Out& o) const {
        o.drop_seat = owner_;
        o.hold_seat = sw_.hold && in.local ? owner_ : -1;
        // (a hit while the world runs on: still split, and the close's PostGamePause is still let go; a load, a cutscene
        // or another screen: as before)
        const bool running = in.local && !in.stop;
        o.window = running;
        o.may_post = running;
        o.epoch = epoch_;
        o.keep_split = sw_.split && running;
        o.carousel_time = running;
        o.hide_blur = !sw_.blur;
    }
    // True: a new session of the drop's seat began, Step goes on with it.
    bool StepDrop(const In& in, Out& o) {
        drop_for_++;
        const bool closed = in.local && !in.flag && !in.active && drop_for_ >= 2;
        const bool again = in.local && in.started && in.active && in.owner >= 0 && !in.stop && in.hazard == nullptr;
        if (closed || again || drop_for_ >= static_cast<std::uint32_t>(sw_.drop_frames)) {
            o.drop_ended = true, o.drop_closed = closed || (again && !in.flag), o.drop_new = again;
            o.drop_frames = drop_for_;
            Reset();
            return again;
        }
        FillDrop(in, o);
        return false;
    }

    Switches sw_;
    bool open_ = false, live_ = false, dropping_ = false, shown_ever_ = false, opened_once_ = false;
    int owner_ = -1;
    std::uint32_t since_end_ = 0, frame_ = 0, token_until_ = 0, epoch_ = 0, drop_for_ = 0;
    std::atomic<std::uint32_t> serial_{0};   // (review S2: read by the frame site)
};

// ---- The pause manager's entries and what to release (the frame site) ----------------------------------------------
struct Entry {
    std::uint64_t at = 0;        // the entry's guest address
    std::uint32_t id = 0;        // the type's Murmur3
    std::uint32_t counter = 0;   // the game's word (requests in the low 31 bits)
};
constexpr std::uint32_t Requests(std::uint32_t counter) { return counter & 0x7fffffffu; }
// The counter after one release, as SeqOneShotReleasePause makes it (never below 0; bit 31 kept).
constexpr std::uint32_t AfterRelease(std::uint32_t counter) { return Requests(counter) != 0 ? counter - 1 : counter; }

struct Release {
    std::uint64_t at = 0;
    std::uint32_t id = 0;
    std::uint32_t was = 0, now = 0;   // the counter before and after
};

// What the frame site knows when it plans (Live::Gate).
struct Gate {
    bool window = false, may_main = false, may_post = false;
    std::uint32_t epoch = 0, serial = 0;
    bool menu_held = false;        // a seat holds plus or minus now (the pad thread's latch)
    std::int64_t press_ms = 0;     // the last plus / minus press (any seat; 0: none)
    std::int64_t now_ms = 0;
};

class Releaser {
public:
    explicit Releaser(Switches sw = {}) : sw_(sw) {}

    // Returns what to release now. The base is what the game asked for before the press (kept each frame while the
    // window is shut, review S1); a type above it is released when its gate allows (N1's gates).
    std::vector<Release> Plan(const Gate& g, const std::vector<Entry>& entries) {
        std::vector<Release> out;
        blocked_now_ = false;
        if (!sw_.on) return out;
        if (!g.window) {
            Take(entries);   // (shut: whatever the game has now is its own)
            was_window_ = false;
            return out;
        }
        if (!was_window_ || g.serial != serial_) {
            // (a new window or session: the budgets start again; the base is the last one taken while shut)
            if (!was_window_) start_ms_ = g.now_ms;
            was_window_ = true, serial_ = g.serial;
            done_.fill(0), epoch_done_.fill(0);
        }
        const bool blocked = g.menu_held || (g.press_ms > 0 && g.press_ms >= start_ms_ && g.now_ms - g.press_ms < kPressBlockMs);
        for (const Entry& e : entries) {
            const int t = TypeIndex(e.id);
            if (t < 0) continue;
            const std::size_t i = static_cast<std::size_t>(t);
            const std::uint32_t r = Requests(e.counter);
            if (r < base_[i]) base_[i] = r;   // (something of the game's let go meanwhile)
            if (r <= base_[i]) continue;
            if (blocked) {
                // (a plus / minus press: what is asked for now is the pause screen's, never let go later either)
                base_[i] = r, blocked_now_ = true, held_back_++;
                continue;
            }
            const bool post = IsPost(e.id);
            if (post ? !g.may_post : (!g.may_main || epoch_done_[i] == g.epoch)) continue;
            if (done_[i] >= static_cast<std::uint32_t>(sw_.releases)) continue;
            done_[i]++, epoch_done_[i] = g.epoch;
            out.push_back(Release{e.at, e.id, e.counter, AfterRelease(e.counter)});
        }
        return out;
    }
    // Releases made for this type in this session.
    std::uint32_t Done(std::uint32_t id) const {
        const int t = TypeIndex(id);
        return t >= 0 ? done_[static_cast<std::size_t>(t)] : 0;
    }
    std::uint32_t Base(std::uint32_t id) const {
        const int t = TypeIndex(id);
        return t >= 0 ? base_[static_cast<std::size_t>(t)] : 0;
    }
    bool BlockedNow() const { return blocked_now_; }       // (the last Plan held a request back for a press)
    std::uint32_t HeldBack() const { return held_back_; }  // (requests held back for a press, all told)
    static int TypeIndex(std::uint32_t id) {
        for (std::size_t i = 0; i < kTypes.size(); i++)
            if (kTypes[i] == id) return static_cast<int>(i);
        return -1;
    }

private:
    void Take(const std::vector<Entry>& entries) {
        for (const Entry& e : entries) {
            const int t = TypeIndex(e.id);
            if (t >= 0) base_[static_cast<std::size_t>(t)] = Requests(e.counter);
        }
    }
    Switches sw_;
    bool was_window_ = false, blocked_now_ = false;
    std::uint32_t serial_ = 0, held_back_ = 0;
    std::int64_t start_ms_ = 0;
    std::array<std::uint32_t, 3> base_{}, done_{}, epoch_done_{};
};

// Reads the pause manager's entries (nullopt: not readable, or not what the game's code says it is).
using Read = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;
inline std::optional<std::vector<Entry>> ReadEntries(std::uint64_t main_base, const Read& read, std::uint64_t* manager = nullptr) {
    if (main_base == 0 || !read) return std::nullopt;
    std::uint64_t g = 0, p = 0, list = 0;
    std::uint32_t n = 0;
    if (!read(main_base + addr::kPauseMgrGot, &g, 8) || g == 0 || !read(g, &p, 8) || p == 0) return std::nullopt;
    if (!read(p + addr::kCount, &n, 4) || n == 0 || n > kMaxEntries || !read(p + addr::kEntries, &list, 8) || list == 0)
        return std::nullopt;
    std::vector<Entry> out;
    out.reserve(n);
    for (std::uint32_t i = 0; i < n; i++) {
        Entry e;
        e.at = list + addr::kEntrySize * i;
        if (!read(e.at + addr::kEntryId, &e.id, 4) || !read(e.at + addr::kEntryCounter, &e.counter, 4)) return std::nullopt;
        out.push_back(e);
    }
    if (manager) *manager = p;
    return out;
}

// (review S5) The notify call is made only when its vtable lies in main's image and its function in main's code.
inline bool NotifyOk(std::uint64_t main_base, std::uint64_t vt, std::uint64_t fn) {
    return main_base != 0 && vt >= main_base && vt < main_base + addr::kImageEnd && fn >= main_base &&
           fn < main_base + addr::kCodeEnd && (fn & 3) == 0;
}

// ---- The wraps' and pad sites' decisions (any thread) --------------------------------------------------------------
// One of wraps 20 / 21 after the node ran (it took controller 0's read). `seq_getmask`: the node is a
// SeqQueryControllerGetMask (the carousel's graph); `player`: CoopLocalInput::Players::Of its actor (0: not an extra
// player's); `is_p1`: its actor is player 1's own Player.
enum class NodeDo : std::uint8_t { leave, route, zero };
inline NodeDo ForNode(std::uint32_t wrap, bool seq_getmask, std::uint32_t index, int player, bool is_p1, int route_seat,
                      int hold_seat) {
    if (seq_getmask) return wrap == CoopLocalInput::kWrapNodeIndexed && index == 0 && route_seat >= 1 ? NodeDo::route : NodeDo::leave;
    if (hold_seat < 0) return NodeDo::leave;
    if (wrap == CoopLocalInput::kWrapNodeIndexed && index != 0) return NodeDo::leave;   // (a node that names another controller: not a Link's own read)
    if (hold_seat == 0 && player == 0 && is_p1) return NodeDo::zero;
    if (hold_seat >= 1 && player == hold_seat) return NodeDo::zero;
    return NodeDo::leave;
}

// Wrap 19 (getController), phase 0: the index to ask for instead. `player_read`: a Player's read is open on this
// thread (coop_local_input.h Thread: that one is the Player's own business).
inline std::optional<std::uint32_t> ForControllerGet(bool player_read, std::uint32_t index, int route_seat,
                                                     const std::function<bool(std::uint32_t)>& has) {
    if (player_read || index != 0 || route_seat < 1) return std::nullopt;
    const std::uint32_t want = static_cast<std::uint32_t>(route_seat);
    if (has && !has(want)) return std::nullopt;
    return want;
}

// A Link's pad read (patch 0024 sites 0 and 1): the controller to read instead (nullopt: as chosen). `seat`: the
// reading Player's (0 player 1, -1 not a local player's).
inline std::optional<std::uint64_t> ForLinkSite(int seat, int hold_seat, std::uint64_t idle) {
    if (hold_seat < 0 || seat != hold_seat || idle == 0) return std::nullopt;
    return idle;
}

// Controller 0's word (the pad thread, after the quick swap's own filter). `own`: player 1's own pad; `filtered`: what
// coop_local_quickswap.h made of it (the old way: under her carousel, her buttons; `filtered & kOpen` is her L / R once
// her session is ready, player 1's own L / R are never in it then). `owner_holds_open`: the drop's seat holds L or R.
struct PadIn {
    std::uint64_t own = 0, filtered = 0;
    int route_seat = -1;
    bool keep_open = false;
    int drop_seat = -1;          // (Live: the drop's latch, kept until its seat lets go)
    bool drop_done = false;      // (Live: the drop ended on the calc thread)
    bool owner_holds_open = false;
};
struct PadOut {
    std::uint64_t word = 0;
    bool own_stick = false;      // player 1's own sticks (not the quick swap filter's)
    bool clear_drop = false;     // the drop's latch can go
};
inline PadOut ForPad(const PadIn& p) {
    PadOut o;
    o.word = p.filtered;
    if (p.route_seat >= 1 || p.drop_seat >= 1) {
        // (N4: player 1's own pad, with her L / R only while it is armed; a drop: never)
        o.word = (p.own & ~kOpen) | (p.keep_open && p.drop_seat < 0 ? (p.filtered & kOpen) : 0);
        o.own_stick = true;
    }
    if (p.drop_seat >= 0) {
        o.word &= ~kOpen;   // (N6: the carousel sees its button let go; nobody opens one until the latch goes)
        o.clear_drop = p.drop_done && !p.owner_holds_open;
    }
    return o;
}

// N2: whether a keep-whole screen this frame is a menu (the carousel's backdrop alone is not, while it is ours).
inline bool MenuNow(bool canvas_menu, bool carousel_time, bool other_menu) {
    return canvas_menu && (!carousel_time || other_menu);
}

// The idle controller: one no seat uses and with no pad on it (its connected byte 0), from the top (as
// coop_local_pad.h IdleIndex). `slot(i)`: the manager's controller i (0: none); `connected(c)`: its byte.
inline std::uint64_t IdleController(const std::array<bool, 4>& in_use, const std::function<std::uint64_t(std::uint32_t)>& slot,
                                    const std::function<std::optional<std::uint8_t>(std::uint64_t)>& connected) {
    for (std::uint32_t i = 3; i >= 1; i--) {
        if (in_use[i]) continue;
        const std::uint64_t c = slot(i);
        if (c == 0) continue;
        const auto b = connected(c);
        if (b && *b == 0) return c;
    }
    return 0;
}

// The log's tally of where wrap 19's redirected reads come from (any thread; review S9). Up to kSlots return
// addresses (main offsets), the rest counted as "other".
class Callers {
public:
    static constexpr std::size_t kSlots = 6;
    void Note(std::uint64_t offset) {
        for (std::size_t i = 0; i < kSlots; i++) {
            std::uint64_t at = at_[i].load(std::memory_order_relaxed);
            if (at == 0 && at_[i].compare_exchange_strong(at, offset, std::memory_order_relaxed)) at = offset;
            if (at == offset) {
                n_[i].fetch_add(1, std::memory_order_relaxed);
                return;
            }
        }
        other_.fetch_add(1, std::memory_order_relaxed);
    }
    // "+0x28823e4 12 (UI), +0x17bd74 3, other 0" (empty: none)
    std::string Text() const {
        std::string s;
        char b[64];
        for (std::size_t i = 0; i < kSlots; i++) {
            const std::uint64_t at = at_[i].load(std::memory_order_relaxed);
            if (at == 0) continue;
            std::snprintf(b, sizeof b, "%s+%#llx %llu%s", s.empty() ? "" : ", ", static_cast<unsigned long long>(at),
                          static_cast<unsigned long long>(n_[i].load(std::memory_order_relaxed)),
                          at >= addr::kUiReadsFrom && at < addr::kUiReadsTo ? " (UI)" : "");
            s += b;
        }
        if (const std::uint64_t o = other_.load(std::memory_order_relaxed)) s += ", other " + std::to_string(o);
        return s;
    }
    void Clear() {
        for (std::size_t i = 0; i < kSlots; i++) at_[i].store(0, std::memory_order_relaxed), n_[i].store(0, std::memory_order_relaxed);
        other_.store(0, std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<std::uint64_t>, kSlots> at_{}, n_{};
    std::atomic<std::uint64_t> other_{0};
};

// ---- The state the threads share ----------------------------------------------------------------------------------
class Live {
public:
    explicit Live(Switches sw = Switches::FromEnv()) : sw_(sw), window_(sw), releaser_(sw) {}
    const Switches& Switch() const { return sw_; }

    // The calc thread, each frame after the quick swap's step.
    Out Frame(const In& in) {
        const Out o = window_.Step(in);
        route_seat_.store(o.route_seat, std::memory_order_relaxed);
        keep_open_.store(o.keep_open, std::memory_order_relaxed);
        hold_seat_.store(o.hold_seat, std::memory_order_relaxed);
        hide_blur_.store(o.hide_blur, std::memory_order_relaxed);
        local_.store(in.local, std::memory_order_relaxed);
        if (o.drop_seat >= 0) {
            drop_done_.store(false, std::memory_order_relaxed);
            drop_seat_.store(o.drop_seat, std::memory_order_relaxed);
        } else if (o.drop_ended) {
            drop_done_.store(true, std::memory_order_relaxed);
            if (o.drop_new) drop_seat_.store(-1, std::memory_order_relaxed);   // (her new press must reach the game)
        }
        // (the frame site's gate, published last: it reads window first)
        epoch_.store(o.epoch, std::memory_order_relaxed);
        may_main_.store(o.may_main, std::memory_order_relaxed);
        may_post_.store(o.may_post, std::memory_order_relaxed);
        window_on_.store(o.window, std::memory_order_release);
        last_ = o;
        return o;
    }
    // The calc thread: the carousel is on screen now (Session open while the world runs; for rc2ui-dim's shade).
    void SetUp(bool up) { up_.store(up, std::memory_order_relaxed); }
    void SetP1(std::uint64_t actor) { p1_actor_.store(actor, std::memory_order_relaxed); }
    void SetIdle(std::uint64_t controller) { idle_.store(controller, std::memory_order_relaxed); }
    void SetMainBase(std::uint64_t base) { main_base_.store(base, std::memory_order_relaxed); }

    // The pad thread (and the calc thread for the extra pads): plus / minus held on some seat now. A rise is a press.
    void NoteMenu(bool held, std::int64_t now_ms) {
        const bool was = menu_held_.exchange(held, std::memory_order_relaxed);
        if (held && !was) press_ms_.store(now_ms, std::memory_order_relaxed);
    }
    void NotePress(std::int64_t now_ms) { press_ms_.store(now_ms, std::memory_order_relaxed); }
    // (calc thread) plus / minus held now or pressed within kPressBlockMs: the full-screen pause's, never a drop.
    bool PressedRecently(std::int64_t now_ms) const {
        const std::int64_t p = press_ms_.load(std::memory_order_relaxed);
        return menu_held_.load(std::memory_order_relaxed) || (p > 0 && now_ms >= p && now_ms - p < kPressBlockMs);
    }

    // The frame site: what may be released now.
    Gate GateNow(std::int64_t now_ms) const {
        Gate g;
        g.window = window_on_.load(std::memory_order_acquire);
        g.may_main = may_main_.load(std::memory_order_relaxed);
        g.may_post = may_post_.load(std::memory_order_relaxed);
        g.epoch = epoch_.load(std::memory_order_relaxed);
        g.serial = window_.Serial();
        g.menu_held = menu_held_.load(std::memory_order_relaxed);
        g.press_ms = press_ms_.load(std::memory_order_relaxed);
        g.now_ms = now_ms;
        return g;
    }
    std::vector<Release> Plan(const Gate& g, const std::vector<Entry>& entries) { return releaser_.Plan(g, entries); }
    const Releaser& TheReleaser() const { return releaser_; }

    // The pad thread: controller 0's word (ForPad with this state); clears the drop's latch when it may.
    PadOut Pad(std::uint64_t own, std::uint64_t filtered, const std::function<bool(int seat)>& holds_open) {
        PadIn p;
        p.own = own, p.filtered = filtered;
        p.route_seat = route_seat_.load(std::memory_order_relaxed);
        p.keep_open = keep_open_.load(std::memory_order_relaxed);
        p.drop_seat = drop_seat_.load(std::memory_order_relaxed);
        p.drop_done = drop_done_.load(std::memory_order_relaxed);
        p.owner_holds_open = p.drop_seat >= 0 && holds_open && holds_open(p.drop_seat);
        const PadOut o = ForPad(p);
        if (o.clear_drop) {
            int seat = p.drop_seat;
            drop_seat_.compare_exchange_strong(seat, -1, std::memory_order_relaxed);
        }
        return o;
    }

    int RouteSeat() const { return route_seat_.load(std::memory_order_relaxed); }
    int HoldSeat() const { return hold_seat_.load(std::memory_order_relaxed); }
    int DropSeat() const { return drop_seat_.load(std::memory_order_relaxed); }
    bool HideBlur() const { return hide_blur_.load(std::memory_order_relaxed); }
    bool WindowOn() const { return window_on_.load(std::memory_order_relaxed); }
    bool Local() const { return local_.load(std::memory_order_relaxed); }
    bool Up() const { return up_.load(std::memory_order_relaxed); }
    std::uint64_t P1() const { return p1_actor_.load(std::memory_order_relaxed); }
    std::uint64_t Idle() const { return idle_.load(std::memory_order_relaxed); }
    std::uint64_t MainBase() const { return main_base_.load(std::memory_order_relaxed); }
    const Out& Last() const { return last_; }   // (calc thread)
    bool CarouselTime() const { return last_.carousel_time; }   // (calc thread: last frame's)
    bool Busy() const { return window_.Open() || window_.Dropping(); }   // (calc thread: Frame must run each frame)
    int Owner() const { return window_.Owner(); }   // (calc thread: the window's or the drop's seat, -1 none)

    // (the log: any thread)
    Callers& Redirects() { return redirects_; }
    std::atomic<std::uint64_t>& Routed() { return routed_; }
    std::atomic<std::uint64_t>& Zeroed() { return zeroed_; }
    std::atomic<std::uint64_t>& HeldReads() { return held_reads_; }

private:
    Switches sw_;
    Window window_;
    Releaser releaser_;
    Out last_;
    std::atomic<int> route_seat_{-1}, hold_seat_{-1}, drop_seat_{-1};
    std::atomic<bool> keep_open_{false}, hide_blur_{false}, window_on_{false}, up_{false}, local_{false};
    std::atomic<bool> may_main_{false}, may_post_{false}, drop_done_{false}, menu_held_{false};
    std::atomic<std::uint32_t> epoch_{0};
    std::atomic<std::int64_t> press_ms_{0};
    std::atomic<std::uint64_t> p1_actor_{0}, idle_{0}, main_base_{0};
    Callers redirects_;
    std::atomic<std::uint64_t> routed_{0}, zeroed_{0}, held_reads_{0};
};

// The module's one (coop_local_game.cpp).
inline Live& The() {
    static Live live;
    return live;
}

}  // namespace CoopLocalQsNoPause
