// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 1's aim reticle (the game's own pointer screen) in the middle of HIS half (stream rc2hud-15,
// ledger B042, HUD-INVENTORY H23). Credit: ChaoticSPARTAN1.
//
// What the game shows while aiming: its UIPointerScreen, layout Pointer_00 (N_Arrow_00: bow / slingshot dot and lines,
// N_Boomerang_00: the boomerang's four marks, N_Hookshot_00 > N_HookshotLocator_00: the hookshot's four bars). All
// three groups sit at the layout's centre (0, 0 of the 3840 x 2160 layout; only their children are pushed out along
// their own turn: 48 / 60 / 300 units), so the reticle is the middle of the picture, as in single player.
//
// Which vtable it is: 0x84c0bea0. Its slot 111 (+0x378) is the function returning "UIPointerScreen" (0x83418360), the
// same slot that returns "UIPlayerStatusScreen" for 0x84c0b710, "UIPickUpScreen" for 0x84c0ac28 and
// "UISaveLoadIconScreen" for 0x84c0c5d0; its slots 96 and 98 call the function that loads "LayoutMsg/Pointer_00"
// (0x83417fd0). Read from the guest image (rc2hud-15 tools/vt.py, tools/names.py). The round saa6 log names this
// vtable at the HUD site: "screen vtable 0x84c0bea0 (not in the table) at the top middle of player 1's view (fit
// 0.500,0.500 at -0.500,0.500)".
//
// What went wrong (side by side): "not in the table" of coop_local_hud_anchor.h, so the pointer's canvas took player
// 1's TOP 16:9 box (960 x 540 at the top of his 960 x 1080 half): his reticle at y 270, not 540, while his aim camera
// looks at the middle of his half. Two more paths could take it out of his half altogether (coop_local_quickswap.h
// FitFor, read from the code, never seen): a screen "not in the table" counts as a carousel part, so (F3) while player
// 2's quick swap is open it is fitted into HER half, and (F6b/F6c) while it is drawn within the window after player 2's
// item press it is fitted into her half's top box. The game's pointer is player 1's only: in saa6 adult-hook-1-aim
// player 2 aims (her red sight line) and neither half shows the game's pointer. Player 2's reticle is the module's
// (stream rc2ui-aim, DrawAimReticle: the game's pointer pictures in the middle of her view, CoopLocalHud::P2View).
//
// The fix: the pointer's canvas is fitted, before any other rule, into player 1's view at the keep fit's scale, in the
// middle of it (both ways), so the reticle's centre is the centre of his half (side by side and stacked alike). With
// LICHII_COOP_LOCAL_HUD_FIT=stretch the whole-view stretch fit (its centre is his view's centre too).
//
// LICHII_COOP_LOCAL_HUD_POINTER=0: exactly as before (the top box, and the quick swap / prompt rules may move it).
// Nothing here acts unless the views are split (the HUD site's `on`), so the normal co-op launch is unchanged.
//
// [guess] The boomerang's marks and the hookshot's locator may be moved by the game's code onto a target (projected
// with the whole picture's camera). The keep box keeps the layout's shape, so a mark away from the middle would land
// at half its height from the middle of his half. The round decides it (BUILD-READY.md, matrix G-H23 step 3).
//
// Standard C++ only, so the tests build it.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>

#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_layout.h"
#include "coop_local_split.h"

namespace CoopLocalPointer {

inline constexpr std::uint64_t kPointerScreen = 0x84c0bea0;   // UIPointerScreen (layout Pointer_00)

inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_HUD_POINTER")) { return !CoopLocalHud::Off(value); }

// (rc2r1-aim-p1p2, ledger B114) Player 1's pointer at the whole picture's size. The keep box above fits the 3840 x 2160
// layout into his 960 x 1080 half at HALF size (round rc2.3s1: his reticle ~30 px across while player 2's, drawn at her
// full-size HUD box's scale since rc2-auto-7, is ~60 px; kid-it-SlingShot-p1-2-aim vs kid-it-SlingShot-2-aim), while
// every other screen of his that rc2-auto-7 takes is at "fit 1.000,1.000". With this, his pointer's canvas is
// CoopLocalHudAnchor::FullBox in the middle of his view (side by side: 1920 x 1080 centred on his half, its overhang
// past both edges; only the layout's middle has pieces, at most 300 units = 150 px out). Stacked, where the whole
// picture's scale does not fit, FullBox is the keep box (as before). Both halves' reticles are then the single-player
// size. LICHII_COOP_LOCAL_HUD_POINTER_FULL=0 (or LICHII_COOP_LOCAL_HUD_FULL=0): the half-size keep box, as RC2.3.
inline bool FullOn(const char* full = std::getenv("LICHII_COOP_LOCAL_HUD_FULL"),
                   const char* part = std::getenv("LICHII_COOP_LOCAL_HUD_POINTER_FULL")) {
    return CoopLocalHudAnchor::FullPartFrom(full, part);
}

// Player 1's fit for the pointer's canvas, if this rule has a say: the switch on, the views split (`split_on`, the HUD
// site's `on`), this canvas the pointer's, and a usable view. None: the HUD site's other rules, as before.
inline std::optional<CoopLocalSplit::Fit> P1Fit(std::uint64_t vtable, bool switch_on, bool split_on,
                                                const CoopLocalLayout::Rect& p1_view, int whole_w, int whole_h,
                                                CoopLocalHud::FitMode mode, bool full = false) {
    if (!switch_on || !split_on || vtable != kPointerScreen) return std::nullopt;
    if (whole_w <= 0 || whole_h <= 0 || p1_view.w <= 0 || p1_view.h <= 0) return std::nullopt;
    if (mode == CoopLocalHud::FitMode::Stretch) return CoopLocalHud::P1Fit(p1_view, whole_w, whole_h, mode);
    using namespace CoopLocalHudAnchor;
    const Box b = full ? FullBox(BoxOf(p1_view), static_cast<float>(whole_w), static_cast<float>(whole_h),
                                 Anchor{V::Middle, H::Middle})
                       : AnchoredBox(BoxOf(p1_view), static_cast<float>(whole_w), static_cast<float>(whole_h),
                                     Anchor{V::Middle, H::Middle});
    if (!(b.w > 0) || !(b.h > 0)) return std::nullopt;
    return FitOf(b, whole_w, whole_h);
}

// Where the layout's centre (the reticle's middle) lands in the whole picture (pixels, y down) under a canvas fit.
struct Point {
    double x = 0, y = 0;
};
inline Point CentreOf(const CoopLocalSplit::Fit& f, int whole_w, int whole_h) {
    return {(f.tx + 1.0) * 0.5 * whole_w, (1.0 - f.ty) * 0.5 * whole_h};
}

// The probe: one log line per run of the pointer on screen (a run = drawn without a break, CoopLocalPrompts), the
// first kRunsSaid runs. With rc2ui-aim's "aim: player N aims" lines it tells whose aim raised the game's pointer.
inline constexpr int kRunsSaid = 24;
class Said {
public:
    // True once for each new run start (`run`: the frame the pointer's current run began, none: not drawn).
    bool NewRun(std::optional<std::uint64_t> run) {
        if (!run) return false;
        const std::uint64_t key = *run + 1;
        if (last_.load(std::memory_order_relaxed) == key || said_.load(std::memory_order_relaxed) >= kRunsSaid)
            return false;
        last_.store(key, std::memory_order_relaxed);
        said_.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    // (rc2r1-aim-p1p2) The same for a pointer the prompts' tracker has no run for (round rc2.3s1: player 1 aimed and
    // no pointer line was ever said): a new run is a fit after more than kGapFrames frames without one.
    static constexpr std::uint64_t kGapFrames = 30;
    bool NewGap(std::uint64_t frame) {
        const std::uint64_t was = seen_.exchange(frame + 1, std::memory_order_relaxed);
        if (was != 0 && frame + 1 <= was + kGapFrames) return false;
        if (said_.load(std::memory_order_relaxed) >= kRunsSaid) return false;
        said_.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    int Count() const { return said_.load(std::memory_order_relaxed); }

private:
    std::atomic<std::uint64_t> last_{0};
    std::atomic<int> said_{0};
    std::atomic<std::uint64_t> seen_{0};   // (NewGap: the last fit's frame + 1)
};
inline Said& TheSaid() {
    static Said s;
    return s;
}

// The probe line for a run that began at frame `run` (the HUD site says it).
inline int Line(char* out, std::size_t n, std::uint64_t run, std::uint64_t frame, const CoopLocalSplit::Fit& f,
                int whole_w, int whole_h, const CoopLocalLayout::Rect& p1_view) {
    const Point c = CentreOf(f, whole_w, whole_h);
    return std::snprintf(out, n,
                         "HUD: pointer: the game's aim pointer (UIPointerScreen %#llx, Pointer_00) drawn since "
                         "frame %llu (now %llu): centred in player 1's view (%d,%d %dx%d) at %.0f,%.0f of %dx%d "
                         "(fit %.3f,%.3f at %.3f,%.3f)",
                         static_cast<unsigned long long>(kPointerScreen), static_cast<unsigned long long>(run),
                         static_cast<unsigned long long>(frame), p1_view.x, p1_view.y, p1_view.w, p1_view.h, c.x, c.y,
                         whole_w, whole_h, f.sx, f.sy, f.tx, f.ty);
}

}  // namespace CoopLocalPointer
