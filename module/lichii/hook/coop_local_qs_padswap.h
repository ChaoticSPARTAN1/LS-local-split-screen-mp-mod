// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: each player's quick swap really answers to that player (round rc2.1r1, bugs B104, B002/B006, B102,
// B111). Credit: ChaoticSPARTAN1.
//
// What the round showed (Coop-v3/rounds/rc2.1r1b/last-run-log.txt, Coop-v3/evidence/rc2.1r1/):
//  - B104: under player 2's carousel the cursor followed PLAYER 1's stick and never hers. rc2-qs-nopause N4 gives the
//    carousel her pad through two doors only: wrap 20 (the SeqQueryControllerGetMask nodes: the L / R hold, button masks,
//    no stick) and wrap 19 (non-Player getController(0)). Every "window closed" line of the round says "routed so far:
//    getController to the opener none": wrap 19 never redirected one read under any of her carousels. The game reads
//    controller 0 without the function: SeqQueryControllerGetMask's own calc (main+0x66ce50) inlines it (it loads
//    [manager+0xb0] itself), and so does the code under the carousel's cursor [inferred: the only reads left; the probe
//    below decides]. Controller 0 is player 1's own pad then (N4: `return own & ~kOpen`, his sticks), so his stick moved
//    her cursor.
//  - B002/B006: while either carousel is up the world runs (P1 walked 1.4 m, "positions" lines) but the renderer is given
//    no gameplay view for EITHER half ("vk: views: ... view 0: 0 drawn, stale 1179; view 1: 0 drawn, stale 1177" in every
//    carousel, "views: squeezed: the renderer stopped acknowledging" at each opening). Both halves keep a picture of the
//    moment it opened under the game's blurred capture (UIShortCutBGScreen): the stills kid-qswalk-p1-2-walk-b6 /
//    -p2-2-walk-b6 show the opener's half and the walker's half blurred and still. rc2-qs-nopause N3 hides that capture
//    at the HUD site, but its canvas never comes there: no "screen vtable 0x84c0d098" line in rc2.1r1b or rc2.1r1c, and
//    round saa2 counted 6 x "the backdrop was not seen". Also, at every opening the view watch (coop_local_p1cam.h) saw
//    no depth probe for 1.5 s and made the picture whole for 15 / 30 / 60 / 120 frames, again and again (18 kicks in one
//    carousel): each split again is a new plan, and FSR 4 starts over (part of B103's notice).
//  - B102: the game's item tips box (ActionGuideTips_00: one of the HUD table's screens, so F3 never moves it; the
//    inventory's H19) came up in player 1's half for HIS pick (he was the owner in kid-qs-both). In kid-qswalk-p2-2-walk-b6
//    its text is as blurred as the trees beside it: it is part of the frozen capture, not a live box (B006). [guess: the
//    game shows the tips a few seconds after a pick; TEST-MATRIX D-QS4 times it]
//  - B111: the game has ONE carousel. A second player's L / R while the first's is up waits (coop_local_quickswap.h
//    Session `refused`), and today needs a new press after the first one closes. Two carousels at once would need a
//    second carousel the module draws itself (not in this stream).
//
// What this file adds (module only), each with its own switch, all only while local co-op split is on and rc2-qs-nopause
// is on (its window decides when):
//  S1 LICHII_COOP_LOCAL_QS_PADSWAP=0      the pad swap: while an extra player's carousel is shown (open or closing, the
//                                         nopause window live), the controller manager's controller 0 and that player's
//                                         controller trade places, so every read of controller 0 (the game's inlined
//                                         ones too) is HER pad. Player 1's Link keeps HIS controller at its pad sites
//                                         (patch 0024 sites 0, 1), her Link keeps hers (rc2-qs-nopause N5 still holds
//                                         it: at its pad sites AND at its AI input nodes, ForTradedNode, review B-1).
//                                         The module's own readers see the slots as they were (UnswappedRead).
//                                         Put back the moment the shown phase, the window, a drop or local play ends,
//                                         and on any surprise (the game changed a slot itself: given up for the run).
//  S2 LICHII_COOP_LOCAL_QS_BGOFF=0        the blurred capture is not asked for: once a carousel is shown (its opening is the
//                                         game's, untouched) and while the window is live, the capture bit
//                                         (0x20 of the screen's u16 at +0x1b0, the bit SeqOneShotRequestCaptureShortCutBG
//                                         sets through main+0x33f9250 and SeqOneShotDRequestCaptureBeforeShortCutBG
//                                         clears) of UIShortCutBGScreen is kept clear. The game's screen code
//                                         (main+0x2d2780) raises the UI's "covered from here down" layer from that bit.
//                                         [guess: that cover is what stops the gameplay views; the probe decides] Two
//                                         carousels in a row that never open with it gives it up for the run.
//  S3 LICHII_COOP_LOCAL_QS_WATCH_HOLD=0   the view watch makes no whole-picture kicks while the window is open.
//  S4 LICHII_COOP_LOCAL_QS_SWAP_PROBE=0   the round's probe line at each window's end (frames swapped, his Link's reads
//                                         from his own controller, her stick frames, the capture bit seen / cleared, the
//                                         capture canvas at the HUD site, kicks held back).
//  (B111's hand-over is in coop_local_quickswap.h: LICHII_COOP_LOCAL_QS_NEXT=0.)
//
// Threads: Step and the Backdrop on the calc thread; ForLinkSite, UnswappedRead, Active and the counters on any game
// thread (atomics only). Standard C++ only, so the tests build it (tests/lichii/local_qs_padswap_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>

#include "coop_local_input.h"
#include "coop_local_qs_nopause.h"   // (N5's node choice, which ForTradedNode keeps under the trade)

namespace CoopLocalQsPadSwap {

using Read = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;
using Write = std::function<bool(std::uint64_t address, const void* in, std::size_t size)>;

struct Switches {
    bool swap = true;        // S1
    bool bg_off = true;      // S2
    bool watch_hold = true;  // S3
    bool probe = true;       // S4

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        Switches s;
        s.swap = !off("LICHII_COOP_LOCAL_QS_PADSWAP");
        s.bg_off = !off("LICHII_COOP_LOCAL_QS_BGOFF");
        s.watch_hold = !off("LICHII_COOP_LOCAL_QS_WATCH_HOLD");
        s.probe = !off("LICHII_COOP_LOCAL_QS_SWAP_PROBE");
        // (rc2-qs-nopause off: the world stops under the carousel as before and none of this has a window)
        const char* np = get("LICHII_COOP_LOCAL_QS_NOPAUSE");
        if (np != nullptr && std::strcmp(np, "0") == 0) s.swap = s.bg_off = s.watch_hold = s.probe = false;
        return s;
    }
};

// Which extra player's controller trades places with controller 0 now (-1: none). `route_seat`: rc2-qs-nopause's
// (an extra player's live window, -1 otherwise); `shown`: her carousel is open or closing; `dropping`: a drop is on.
inline int Want(const Switches& sw, bool local, int route_seat, bool shown, bool dropping) {
    if (!sw.swap || !local || dropping || !shown) return -1;
    return route_seat >= 1 && route_seat <= CoopLocalInput::kMostExtra ? route_seat : -1;
}

// ---- S1: the swap (calc thread), and what the other threads ask of it ----------------------------------------------
class Swapper {
public:
    struct Out {
        bool began = false, ended = false, gave_up = false;
        const char* why = nullptr;   // (gave_up, or a begin that did not happen)
    };

    // `want`: Want's answer this frame. `manager`: [main+0x4e92f10] (0: none).
    Out Step(int want, std::uint64_t manager, const Read& read, const Write& write) {
        Out o;
        const int seat = seat_.load(std::memory_order_relaxed);
        if (seat >= 1 && (want != seat || manager != manager_.load(std::memory_order_relaxed) || manager == 0)) {
            Undo(read, write, manager == manager_.load(std::memory_order_relaxed), o);
            o.ended = true;
        }
        if (seat_.load(std::memory_order_relaxed) >= 1) {   // (still on: the game must not have touched a slot)
            if (!Check(read)) {
                Undo(read, write, true, o);
                o.ended = true, o.gave_up = true, o.why = "the game changed a controller slot while they were traded";
                given_up_ = true;
            } else {
                frames_.fetch_add(1, std::memory_order_relaxed);
            }
            return o;
        }
        if (want < 1 || given_up_ || manager == 0 || !read || !write) return o;
        std::uint64_t first = 0, hers = 0;
        const std::uint64_t at0 = manager + CoopLocalInput::ControllerSlot(0);
        const std::uint64_t atk = manager + CoopLocalInput::ControllerSlot(CoopLocalInput::ControllerFor(want));
        if (!read(at0, &first, 8) || !read(atk, &hers, 8) || first == 0 || hers == 0 || first == hers) {
            o.why = "controller 0 or hers is not there";
            return o;
        }
        // (the other threads learn both controllers first: from now on player 1's Link reads his own, whatever the slot
        // holds, so no frame reads hers by mistake)
        p1_.store(first, std::memory_order_relaxed);
        hers_.store(hers, std::memory_order_relaxed);
        manager_.store(manager, std::memory_order_relaxed);
        seat_.store(want, std::memory_order_release);
        if (!write(at0, &hers, 8) || !write(atk, &first, 8) || !Check(read)) {
            Undo(read, write, true, o);
            o.gave_up = true, o.why = "the controller slots could not be written";
            given_up_ = true;
            return o;
        }
        o.began = true;
        swaps_++;
        return o;
    }

    bool Active() const { return seat_.load(std::memory_order_acquire) >= 1; }
    int Seat() const { return seat_.load(std::memory_order_relaxed); }
    bool GivenUp() const { return given_up_; }
    std::uint64_t P1Controller() const { return p1_.load(std::memory_order_relaxed); }
    std::uint64_t SeatController() const { return hers_.load(std::memory_order_relaxed); }

    // A Link's pad site (any game thread): the controller its Player reads while traded (nullopt: as chosen). `seat`:
    // 0 player 1's Link, k an extra player's, -1 not a local player's.
    std::optional<std::uint64_t> ForLinkSite(int seat) const {
        const int s = seat_.load(std::memory_order_acquire);
        if (s < 1 || seat < 0) return std::nullopt;
        if (seat == 0) {
            p1_reads_.fetch_add(1, std::memory_order_relaxed);
            return p1_.load(std::memory_order_relaxed);
        }
        if (seat == s) return hers_.load(std::memory_order_relaxed);
        return std::nullopt;
    }

    // The module's own reads of the manager's slots: as they were before the trade (any thread).
    bool UnswappedRead(const Read& read, std::uint64_t at, void* out, std::size_t size) const {
        const int s = seat_.load(std::memory_order_acquire);
        if (s >= 1 && size == 8 && out != nullptr) {
            const std::uint64_t m = manager_.load(std::memory_order_relaxed);
            if (at == m + CoopLocalInput::ControllerSlot(0)) {
                const std::uint64_t v = p1_.load(std::memory_order_relaxed);
                std::memcpy(out, &v, 8);
                return true;
            }
            if (at == m + CoopLocalInput::ControllerSlot(CoopLocalInput::ControllerFor(s))) {
                const std::uint64_t v = hers_.load(std::memory_order_relaxed);
                std::memcpy(out, &v, 8);
                return true;
            }
        }
        return read && read(at, out, size);
    }
    Read Unswapped(Read read) const {
        return [this, read = std::move(read)](std::uint64_t at, void* out, std::size_t size) {
            return UnswappedRead(read, at, out, size);
        };
    }

    // (the probe) since the last Take: frames traded, player 1's Link reads answered with his own controller
    std::uint64_t Frames() const { return frames_.load(std::memory_order_relaxed); }
    std::uint64_t P1Reads() const { return p1_reads_.load(std::memory_order_relaxed); }
    void ClearCounts() { frames_.store(0, std::memory_order_relaxed), p1_reads_.store(0, std::memory_order_relaxed); }
    int Swaps() const { return swaps_; }
    void Reset() { given_up_ = false, swaps_ = 0; }   // (tests)

private:
    bool Check(const Read& read) const {
        const std::uint64_t m = manager_.load(std::memory_order_relaxed);
        const int s = seat_.load(std::memory_order_relaxed);
        std::uint64_t a = 0, b = 0;
        return read && read(m + CoopLocalInput::ControllerSlot(0), &a, 8) &&
               read(m + CoopLocalInput::ControllerSlot(CoopLocalInput::ControllerFor(s)), &b, 8) &&
               a == hers_.load(std::memory_order_relaxed) && b == p1_.load(std::memory_order_relaxed);
    }
    // Puts back whatever of the trade is still in the slots (only a slot that still holds what we wrote; with
    // `same_manager` false nothing is written: that manager is not the game's any more).
    void Undo(const Read& read, const Write& write, bool same_manager, Out& o) {
        const std::uint64_t m = manager_.load(std::memory_order_relaxed);
        const int s = seat_.load(std::memory_order_relaxed);
        const std::uint64_t first = p1_.load(std::memory_order_relaxed), hers = hers_.load(std::memory_order_relaxed);
        if (same_manager && m != 0 && s >= 1 && read && write) {
            const std::uint64_t at0 = m + CoopLocalInput::ControllerSlot(0);
            const std::uint64_t atk = m + CoopLocalInput::ControllerSlot(CoopLocalInput::ControllerFor(s));
            std::uint64_t a = 0, b = 0;
            if (read(at0, &a, 8) && a == hers) write(at0, &first, 8);
            if (read(atk, &b, 8) && b == first) write(atk, &hers, 8);
        }
        (void)o;
        // (the other threads let go last: until the slots are back, player 1's Link still reads his own)
        seat_.store(-1, std::memory_order_release);
    }

    std::atomic<int> seat_{-1};
    std::atomic<std::uint64_t> p1_{0}, hers_{0}, manager_{0};
    mutable std::atomic<std::uint64_t> p1_reads_{0};
    std::atomic<std::uint64_t> frames_{0};
    bool given_up_ = false;
    int swaps_ = 0;
};

// (review B-1) While the slots are traded: what one of wraps 20 / 21 does with a node that just took controller 0's read
// (HER pad now). In this order:
//  - the carousel's own graph (SeqQueryControllerGetMask, `seq_getmask`): left, whoever its actor seems to be; it reads
//    her pad by itself (no N4 routing under the trade);
//  - rc2-qs-nopause N5, decided exactly as without the trade (routing off): the opener's Link gets zeros. Under her
//    carousel that is HER Link: its input nodes read controller 0, which is her pad now, so without this it would take
//    her L / R hold, stick and buttons while she picks (the caller's extra-player path compares with the untraded
//    controller 0 and leaves them). The zero compares the node with controller 0 read RAW, the controller it read;
//  - player 1's Link (`is_p1`), a node of controller 0 only: his own controller's words;
//  - anything else: left (the caller's extra-player path).
// `player`: CoopLocalInput::Players::Of the node's actor (0: not an extra player's); `hold_seat`: rc2-qs-nopause's.
enum class TradedNode : std::uint8_t { leave, his_words, zero };
inline TradedNode ForTradedNode(std::uint32_t wrap, bool seq_getmask, std::uint32_t index, int player, bool is_p1,
                                int hold_seat) {
    if (seq_getmask) return TradedNode::leave;
    if (CoopLocalQsNoPause::ForNode(wrap, false, index, player, is_p1, -1, hold_seat) == CoopLocalQsNoPause::NodeDo::zero)
        return TradedNode::zero;
    if (is_p1 && !(wrap == CoopLocalInput::kWrapNodeIndexed && index != 0)) return TradedNode::his_words;
    return TradedNode::leave;
}

// ---- S2: the blurred capture & 3D world layer visibility (calc / main thread) ---------------------------------------
namespace addr {
inline constexpr std::uint64_t kUiScreensGot = 0x4c7e098;      // main+: [[this]] = the UI's screen list (main+0x32c4ed0's x0)
inline constexpr std::uint64_t kListCount = 0x8;               // u32
inline constexpr std::uint64_t kList = 0x10;                   // u64: the screens
inline constexpr std::uint64_t kBackdropVtable = 0x4bed098;    // main+: UIShortCutBGScreen (coop_local_quickswap.h kBackdropScreen)
inline constexpr std::uint64_t kScreenVisible = 0x1a8;         // u8: bit 0 visible (SeqOneShotSetScreenVisible / draw gate)
inline constexpr std::uint64_t kScreenFlags = 0x1b0;           // u16
inline constexpr std::uint16_t kCaptureBit = 0x20;
inline constexpr std::uint64_t kRenderer = 0x4e81cf0;          // main+: renderer pointer (matches CoopLocalView::kRenderer)
inline constexpr std::uint64_t kLayerCount = 0x20;             // u32
inline constexpr std::uint64_t kLayerArray = 0x28;             // u64: array of layer pointers
inline constexpr std::uint64_t kLayerFlags = 0x88;             // u16: bit 0 visible (SeqOneShotSetLayerVisible)
inline constexpr std::uint16_t kLayerVisibleBit = 0x1;
}  // namespace addr
inline constexpr std::uint32_t kMostScreens = 1024;
inline constexpr std::uint32_t kMostLayers = 32;
inline constexpr int kFailsToGiveUp = 2;

class Backdrop {
public:
    struct Out {
        bool found_now = false;      // the screen was found this frame (the first time, or again)
        bool cleared = false;        // its capture bit was cleared this frame
        bool hid_screen = false;     // its screen visibility bit (+0x1a8) was cleared this frame
        bool restored_screen = false;// its screen visibility bit (+0x1a8) was restored on close
        int layers_restored = 0;     // 3D world layers kept visible (+0x88 bit 0) this frame
        std::uint16_t flags = 0;     // its flags as read (before a clear)
        bool gave_up = false;        // (Session) given up for the run this time
    };
    // `want`: a carousel no-pause window is active (not dropped / not real pause). `main_base`: the game's main.
    // Thread-safe: called from both Game::See (calc/present) and QsNoPauseCall (sead::MainThread).
    Out Step(bool want, std::uint64_t main_base, const Read& read, const Write& write) {
        std::lock_guard<std::mutex> lk(mu_);
        Out o;
        if (main_base == 0 || !read || !write) return o;
        if (!want) {
            if (hid_screen_ && screen_ != 0 && IsBackdrop(main_base, screen_, read)) {
                std::uint8_t vis = 0;
                if (read(screen_ + addr::kScreenVisible, &vis, 1)) {
                    if ((vis & 1u) == 0) {
                        const std::uint8_t on = static_cast<std::uint8_t>(vis | 1u);
                        if (write(screen_ + addr::kScreenVisible, &on, 1)) o.restored_screen = true;
                    }
                }
            }
            hid_screen_ = false;
            hid_screen_flag_.store(false, std::memory_order_relaxed);
            SnapshotLayersLocked(main_base, read);
            return o;
        }
        if (given_up_) return o;
        if (screen_ == 0 || !IsBackdrop(main_base, screen_, read)) {
            screen_ = Find(main_base, read);
            if (screen_ == 0) {
                misses_++;
            } else {
                o.found_now = true;
            }
        }
        if (screen_ != 0) {
            std::uint16_t f = 0;
            if (read(screen_ + addr::kScreenFlags, &f, 2)) {
                o.flags = f;
                if (f != last_flags_) changes_++, last_flags_ = f;
                if (f & addr::kCaptureBit) {
                    seen_++;
                    const std::uint16_t g = static_cast<std::uint16_t>(f & ~addr::kCaptureBit);
                    if (write(screen_ + addr::kScreenFlags, &g, 2)) o.cleared = true, cleared_++, acted_ = true;
                }
            }
            std::uint8_t vis = 0;
            if (read(screen_ + addr::kScreenVisible, &vis, 1) && (vis & 1u) != 0) {
                const std::uint8_t off = static_cast<std::uint8_t>(vis & ~1u);
                if (write(screen_ + addr::kScreenVisible, &off, 1)) {
                    hid_screen_ = true;
                    hid_screen_flag_.store(true, std::memory_order_relaxed);
                    o.hid_screen = true;
                    vis_hidden_++;
                }
            }
        }
        o.layers_restored = RestoreLayersLocked(main_base, read, write);
        return o;
    }
    // A quick swap session ended (calc thread): `opened` it showed. Two in a row that acted and never opened: given up.
    bool SessionEnded(bool opened) {
        std::lock_guard<std::mutex> lk(mu_);
        if (acted_ && !opened) {
            if (++fails_ >= kFailsToGiveUp) given_up_ = true;
        } else if (opened) {
            fails_ = 0;
        }
        acted_ = false;
        return given_up_;
    }
    bool HidScreen() const { return hid_screen_flag_.load(std::memory_order_relaxed); }
    std::uint64_t Screen() const { std::lock_guard<std::mutex> lk(mu_); return screen_; }
    bool GivenUp() const { std::lock_guard<std::mutex> lk(mu_); return given_up_; }
    // (the probe, since ClearCounts)
    int Seen() const { std::lock_guard<std::mutex> lk(mu_); return seen_; }
    int Cleared() const { std::lock_guard<std::mutex> lk(mu_); return cleared_; }
    int Misses() const { std::lock_guard<std::mutex> lk(mu_); return misses_; }
    int Changes() const { std::lock_guard<std::mutex> lk(mu_); return changes_; }
    int VisHidden() const { std::lock_guard<std::mutex> lk(mu_); return vis_hidden_; }
    int LayersRestored() const { std::lock_guard<std::mutex> lk(mu_); return layers_restored_; }
    std::uint16_t LastFlags() const { std::lock_guard<std::mutex> lk(mu_); return last_flags_; }
    void ClearCounts() {
        std::lock_guard<std::mutex> lk(mu_);
        seen_ = cleared_ = misses_ = changes_ = vis_hidden_ = layers_restored_ = 0;
    }

    static bool IsBackdrop(std::uint64_t main_base, std::uint64_t screen, const Read& read) {
        std::uint64_t vt = 0;
        return screen != 0 && read(screen, &vt, 8) && vt == main_base + addr::kBackdropVtable;
    }
    // The UI's screen list: [[main+kUiScreensGot]] holds a u32 count at +0x8 and the screens at [+0x10].
    static std::uint64_t Find(std::uint64_t main_base, const Read& read) {
        std::uint64_t got = 0, list = 0, at = 0;
        std::uint32_t n = 0;
        if (!read(main_base + addr::kUiScreensGot, &got, 8) || got == 0 || !read(got, &list, 8) || list == 0) return 0;
        if (!read(list + addr::kListCount, &n, 4) || n == 0 || n > kMostScreens || !read(list + addr::kList, &at, 8) || at == 0)
            return 0;
        for (std::uint32_t i = 0; i < n; i++) {
            std::uint64_t s = 0;
            if (read(at + 8ull * i, &s, 8) && IsBackdrop(main_base, s, read)) return s;
        }
        return 0;
    }

private:
    void SnapshotLayersLocked(std::uint64_t main_base, const Read& read) {
        std::uint64_t renderer = 0, array = 0;
        std::uint32_t count = 0;
        if (!read(main_base + addr::kRenderer, &renderer, 8) || renderer == 0) return;
        if (!read(renderer + addr::kLayerCount, &count, 4) || count == 0) return;
        if (!read(renderer + addr::kLayerArray, &array, 8) || array == 0) return;
        const std::uint32_t n = std::min(count, kMostLayers);
        std::uint32_t mask = 0;
        for (std::uint32_t i = 0; i < n; i++) {
            std::uint64_t layer = 0;
            std::uint16_t fl = 0;
            if (read(array + 8ull * i, &layer, 8) && layer != 0 && read(layer + addr::kLayerFlags, &fl, 2)) {
                if ((fl & addr::kLayerVisibleBit) != 0) mask |= (1u << i);
            }
        }
        pre_vis_mask_ = mask;
        has_snapshot_ = true;
    }
    int RestoreLayersLocked(std::uint64_t main_base, const Read& read, const Write& write) {
        if (!has_snapshot_ || pre_vis_mask_ == 0) return 0;
        std::uint64_t renderer = 0, array = 0;
        std::uint32_t count = 0;
        if (!read(main_base + addr::kRenderer, &renderer, 8) || renderer == 0) return 0;
        if (!read(renderer + addr::kLayerCount, &count, 4) || count == 0) return 0;
        if (!read(renderer + addr::kLayerArray, &array, 8) || array == 0) return 0;
        const std::uint32_t n = std::min(count, kMostLayers);
        int kept = 0;
        for (std::uint32_t i = 0; i < n; i++) {
            if ((pre_vis_mask_ & (1u << i)) == 0) continue;
            std::uint64_t layer = 0;
            std::uint16_t fl = 0;
            if (!read(array + 8ull * i, &layer, 8) || layer == 0) continue;
            if (!read(layer + addr::kLayerFlags, &fl, 2)) continue;
            if ((fl & addr::kLayerVisibleBit) == 0) {
                const std::uint16_t on = static_cast<std::uint16_t>(fl | addr::kLayerVisibleBit);
                if (write(layer + addr::kLayerFlags, &on, 2)) kept++, layers_restored_++;
            }
        }
        return kept;
    }

    mutable std::mutex mu_;
    std::uint64_t screen_ = 0;
    bool given_up_ = false, acted_ = false, hid_screen_ = false, has_snapshot_ = false;
    std::atomic<bool> hid_screen_flag_{false};
    std::uint32_t pre_vis_mask_ = 0;
    int fails_ = 0, seen_ = 0, cleared_ = 0, misses_ = 0, changes_ = 0, vis_hidden_ = 0, layers_restored_ = 0;
    std::uint16_t last_flags_ = 0;
};

// ---- The whole of it (calc thread, but the atomics) -----------------------------------------------------------------
class Live {
public:
    explicit Live(Switches sw = Switches::FromEnv()) : sw_(sw) {}
    const Switches& Switch() const { return sw_; }
    Swapper& Swap() { return swap_; }
    const Swapper& Swap() const { return swap_; }
    Backdrop& Bg() { return bg_; }

    // S3: the view watch holds its kicks (any thread: the window is the nopause window).
    void SetWindow(bool on) { window_.store(on && sw_.watch_hold, std::memory_order_relaxed); }
    bool HoldWatch() const { return window_.load(std::memory_order_relaxed); }
    // Unified backdrop/layer suppression predicate shared between Game::See and QsNoPauseCall (prevents thread ping-pong).
    void SetWantBgHide(bool on) { want_bg_hide_.store(on && sw_.bg_off, std::memory_order_release); }
    bool WantBgHide() const { return want_bg_hide_.load(std::memory_order_acquire); }
    void NoteHeldKick() { held_kicks_.fetch_add(1, std::memory_order_relaxed); }
    // The capture canvas reached the HUD site (rc2-qs-nopause N3's place: whether N3 can act at all).
    void NoteBackdropCanvas() { bg_canvas_.fetch_add(1, std::memory_order_relaxed); }
    // (calc thread) her stick pushed past half while traded: frames
    void NoteStick(bool pushed) {
        if (pushed && swap_.Active()) stick_frames_++;
    }

    // S4: the probe line for a window that just ended ("" none). `owner`: whose window it was.
    std::string Probe(int owner) {
        if (!sw_.probe) return {};
        std::string s = "quick swap: pad swap probe (player " + std::to_string(owner + 1) + "'s window): ";
        if (owner >= 1)
            s += sw_.swap ? (swap_.GivenUp() ? "swap given up for the run" : "controller 0 was hers for " +
                             std::to_string(swap_.Frames()) + " frames, player 1's Link read his own controller " +
                             std::to_string(swap_.P1Reads()) + " times, her stick pushed in " +
                             std::to_string(stick_frames_) + " of them")
                          : "swap off (LICHII_COOP_LOCAL_QS_PADSWAP=0)";
        else
            s += "no swap (player 1's own carousel)";
        s += "; capture: ";
        if (!sw_.bg_off)
            s += "left to the game (LICHII_COOP_LOCAL_QS_BGOFF=0)";
        else if (bg_.GivenUp())
            s += "given up for the run (carousels did not open with it)";
        else {
            char b[48];
            std::snprintf(b, sizeof b, "%#06x", static_cast<unsigned>(bg_.LastFlags()));
            s += bg_.Screen() == 0 ? "UIShortCutBGScreen not found (" + std::to_string(bg_.Misses()) + " looks)"
                                   : "bit set " + std::to_string(bg_.Seen()) + " times, cleared " + std::to_string(bg_.Cleared()) +
                                         ", flags changed " + std::to_string(bg_.Changes()) + " times, last " + b +
                                         ", vis hidden " + std::to_string(bg_.VisHidden()) + ", layers kept " +
                                         std::to_string(bg_.LayersRestored());
        }
        s += "; its canvas at the HUD site " + std::to_string(bg_canvas_.exchange(0, std::memory_order_relaxed)) +
             " times; view watch held for " + std::to_string(held_kicks_.exchange(0, std::memory_order_relaxed)) + " steps";
        swap_.ClearCounts(), bg_.ClearCounts(), stick_frames_ = 0;
        return s;
    }

private:
    Switches sw_;
    Swapper swap_;
    Backdrop bg_;
    std::atomic<bool> window_{false};
    std::atomic<bool> want_bg_hide_{false};
    std::atomic<std::uint64_t> held_kicks_{0}, bg_canvas_{0};
    std::uint64_t stick_frames_ = 0;
};

// The module's one.
inline Live& The() {
    static Live live;
    return live;
}

}  // namespace CoopLocalQsPadSwap
