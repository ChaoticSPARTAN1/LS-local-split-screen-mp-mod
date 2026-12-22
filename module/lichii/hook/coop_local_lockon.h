// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the game's Z-target lock-on marker at its target in player 1's own view (stream rc2hud-16,
// Coop/HUD-INVENTORY.md H24, ledger B044). Credit: ChaoticSPARTAN1.
//
// What the game does (static reading of the game image, 2026-11-21; nothing run):
// - UIAttentionLockOnScreen (vtable 0x84c03f50) is built on the same UI screen base as PlayerStatus_00 (its vtable slots
//   4 to 92 are the same functions), so its canvas is at screen + 0x1b8 (CoopLocalSplit::kCanvasScreen) and the HUD site
//   notes it like any HUD screen.
// - Its set-up (vtable slot 93, f_833f4270) finds the animations LockOn, LockOff, OffsetPattern, IsNameOn and Type, and
//   the pane N_PosRoot_00, which it keeps at screen + 0x310.
// - Its update (slot 98, f_833f4920) calls f_833f45c0 each frame: the locked actor's place goes through main+0x215ec0.
//   That takes WORLD LAYER 0 ([[[main+0x4e81cf0]+0x28]]), the layer's camera (+0x78) and its projection (+0x80, sead's
//   project, main+0x20d890), and gives the point's NDC times (1920, 1080): a place on the game's 3840 x 2160 layout grid,
//   from its middle, y up. It only checks that the point is in front of the camera; there is no screen edge test (in
//   single player the screen edge clips it). The place goes to N_PosRoot_00's translate (pane + 0x6c, main+0x20a3e0)
//   and the pane is shown (pane + 0xa8 bit 0, main+0x20aea0); behind the camera it is hidden.
// - The locked actor: the screen keeps a weak actor handle at screen + 0x2f0 (its vtable; the actor at + 0x2f8; the
//   actor's id at + 0x300, checked against actor + 0x48). The constructor (f_833f4120) stores -1 in that id; slot 98 and
//   f_833f45c0 both return at once while it is -1, so no place is written and nothing is hidden then. Only the shown bit's
//   "behind the camera" case hides the pane; letting go does NOT hide it (the LockOn / LockOff animations at + 0x2b0 /
//   + 0x2b8 show and fade the art), and a layout pane is shown from the screen's first frame [inference]. So the shown bit
//   is NOT "locked on"; the id at + 0x300 is (kScreenTarget). Its writer is outside the screen's own functions (only the
//   constructor stores it there), so "-1 after letting go" is [inference]: the log's target lines settle it.
//
// Why it is wrong in split (B044): layer 0 is player 1's view, with HIS view's ratio (coop_local_camfeed.h Ratio), so
// that NDC is over HIS view. But the screen is "not in the table" of coop_local_hud_anchor.h, so it gets the keep fit's
// top box: side by side a 960 x 540 box at the top of his 960 x 1080 view. Across, the marker is right there (the box is
// as wide as his view); down, it is squeezed into the top half: a target in the middle of his view (y 540) is marked
// at y 270, one at its bottom edge at y 540. Stacked, it is squeezed across into the middle 960 of 1920 instead. And a
// target in front of him but off the side of his view (|NDC x| > 1) is marked in PLAYER 2's half.
//
// The fix: the lock-on screen gets its own fit, each frame (calc thread, the HUD canvases' Step):
// - "point" (the default): moved so the pane's place lands where that NDC is in HIS view:
//   x0 + (nx + 1) / 2 * w, y0 + (1 - ny) / 2 * h, at the WORLD's size in his view: one scale, his view's height over the
//   picture's (at most 1). His view is drawn with the game's own vertical angle over its whole height (coop_local_native.h,
//   the angle latched from his ordinary play), so his target is as big in his half as in the whole picture side by side
//   (scale 1, as single player on the hardware), and half that stacked; the marker keeps that size around its target.
//   (rc2-auto-7 gives his side screens and PlayerStatus_00 the same scale.) LICHII_COOP_LOCAL_LOCKON_SIZE=hud: the rest of
//   his HUD's fit's scale instead (today's keep fit: half size side by side).
//   A place outside his view: the screen is not drawn (kHiddenFit), as the screen edge hides it in single player.
//   LICHII_COOP_LOCAL_LOCKON_EDGE=clamp: kept at that edge of his view instead (as player 2's own marker is); =free: not
//   checked.
// - Alternate frames (the RC2 route): every other gameplay view build gets player 2's camera (hos_coop_view, AltView),
//   so layer 0's camera may hold HER camera when the screen is updated [inference: the build fills the layer's camera
//   from the eye and target it was answered; not proven]. The pane's place would then be the target as seen from her
//   camera. So a place is taken only while layer 0's camera's eye is not player 2's (CoopLocalCullFix::IsP2, the
//   uniform fill's own rule); else his last place is kept, for up to kHoldFrames frames.
//   LICHII_COOP_LOCAL_LOCKON_HOLD=0: every place is taken. The log decides it (below).
// - The lock state is the screen's target id (+ 0x300), never the shown bit. A NEW target (the id changes to another
//   actor) forgets his last place, so nothing of the previous lock-on is reused. With no target (-1) the game leaves the
//   pane where it was (the LockOff fade): his last place of that lock-on stays, frozen, with no age limit and whatever
//   camera layer 0 has, as single player leaves it at its last place; with none of his, where the game left it.
// - LICHII_COOP_LOCAL_LOCKON: unset = point; "stretch" = his whole view's stretch fit (the place is right, but side by
//   side the art is drawn twice as tall as it is wide, out of shape); "0" = as before (the top box, through
//   coop_local_hud_anchor.h).
// Player 2: the game keeps ONE lock-on, player 1's (coop_local_fairy_aim.h's Z guard keeps her ZL from her Player). Her
// marker is the module's own (target.png over her fairy's target, drawn in her part only); not changed here.
// Nothing here acts unless the views are split: while whole the HUD site gives every canvas the game's own matrices.
//
// Log (LICHII_COOP_LOCAL_LOCKON_LOG=0: none). A lock-on = a run of fitted frames whose target id is not -1.
// - once, the first time the screen is fitted: the switches, and that frame's target and pane (shown or not);
// - each of the first kSaidTargets changes of the target id (none -> id, id -> id, id -> none), with the fitted frame
//   and how many frames since the last change: this proves what + 0x300 means [inference until seen];
// - for the first kDetailLockOns lock-ons each of their first kDetailFrames frames: the pane's place, shown or not,
//   whether it moved since the last fitted frame, whose camera layer 0 had, what was used;
// - for the first kSaidLockOns lock-ons a line when it ends (frames, taken, kept, not drawn for her camera, hidden by
//   the game, outside his view, frames it moved, frames with her camera, new targets inside it, the widest jump between
//   two frames' places), and kAfterFrames frames later how often the pane moved and was shown with no target (0 moves =
//   the game leaves it, as read).
// A round decides with it whether the alternate frames really give her camera's places (HER lines, places that move
// every frame and jump), and whether the shown flag flickers on her frames.
//
// Standard C++ only, so the tests build it (tests/lichii/local_lockon_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_hud.h"
#include "coop_local_split.h"

namespace CoopLocalLockOn {

// ---- The game's own (static, the game image; see the top) -----------------------------------------------------------
inline constexpr std::uint64_t kScreenVtable = 0x84c03f50;   // UIAttentionLockOnScreen
inline constexpr std::uint64_t kScreenPane = 0x310;          // screen + this: N_PosRoot_00 (f_833f4270)
inline constexpr std::uint64_t kScreenTarget = 0x300;        // screen + this: u32, the locked actor's id (handle at + 0x2f0)
inline constexpr std::uint32_t kNoTarget = 0xffffffffu;      // ... none (f_833f4120 stores it; slot 98's first gate)
inline constexpr std::uint64_t kPaneTranslate = 0x6c;        // pane + this: x, y (main+0x20a3e0)
inline constexpr std::uint64_t kPaneFlags = 0xa8;            // pane + this: u32, bit 0 shown (main+0x20aea0)
inline constexpr std::uint64_t kRenderer = 0x4e81cf0;        // main + this: the scene renderer (as CoopLocalHud::LayerRect)
inline constexpr std::uint64_t kLayerCamera = 0x78;          // layer + this: its camera (0: the default one)
inline constexpr std::uint64_t kLayerFlags = 0x8a;           // layer + this: u16 (bit 1 with 0x21: the other camera)
inline constexpr std::uint64_t kLayerOther = 0x1f0;          // layer + this: the other camera's holder (+8: its camera)
inline constexpr std::uint64_t kDefaultCamera = 0x4e81c80;   // main + this: the camera a layer without one uses
inline constexpr std::uint64_t kCameraMatrix = 8;            // camera + this: 3 x 4 floats, row by row (R | t)
inline constexpr float kGridHalfW = 1920.0f, kGridHalfH = 1080.0f;   // the NDC's factors (main+0x215fb0)
inline constexpr float kMostPlace = 1920.0f * 16.0f;                 // a place beyond this is not a place (junk)

inline constexpr int kHoldFrames = 4;       // his last place is kept this long while layer 0 has her camera
inline constexpr int kSaidLockOns = 20;     // lock-ons with an end line
inline constexpr int kDetailLockOns = 2;    // lock-ons with a line per frame
inline constexpr int kDetailFrames = 16;    // ... for this many of their frames
inline constexpr int kSaidTargets = 40;     // changes of the target id with a line
inline constexpr int kAfterFrames = 30;     // frames after a lock-on ends that are counted for its after line

// The canvas fit that draws nothing (as CoopLocalGuides::kHidden): the whole canvas shifted off the picture at full
// scale, never a zero-scale matrix.
inline constexpr CoopLocalSplit::Fit kHiddenFit{1.0, 1.0, 4.0, 4.0};

// ---- Switches (read once) ------------------------------------------------------------------------------------------
enum class Mode : std::uint8_t { off, point, stretch };
enum class Edge : std::uint8_t { hide, clamp, free };
enum class Size : std::uint8_t { world, hud };
struct Switches {
    Mode mode = Mode::point;
    Edge edge = Edge::hide;
    Size size = Size::world;
    bool hold = true;
    bool log = true;
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return static_cast<const char*>(std::getenv(n));
    }) {
        const auto is = [&](const char* n, const char* w) {
            const char* v = get(n);
            return v != nullptr && std::string_view(v) == w;
        };
        Switches s;
        if (is("LICHII_COOP_LOCAL_LOCKON", "0")) s.mode = Mode::off;
        else if (is("LICHII_COOP_LOCAL_LOCKON", "stretch")) s.mode = Mode::stretch;
        if (is("LICHII_COOP_LOCAL_LOCKON_EDGE", "clamp")) s.edge = Edge::clamp;
        else if (is("LICHII_COOP_LOCAL_LOCKON_EDGE", "free")) s.edge = Edge::free;
        if (is("LICHII_COOP_LOCAL_LOCKON_SIZE", "hud")) s.size = Size::hud;
        s.hold = !is("LICHII_COOP_LOCAL_LOCKON_HOLD", "0");
        s.log = !is("LICHII_COOP_LOCAL_LOCKON_LOG", "0");
        return s;
    }
    std::string Text() const {
        std::string t = mode == Mode::off ? "off (LICHII_COOP_LOCAL_LOCKON=0: the top box, as before)"
                        : mode == Mode::stretch ? "his whole view's stretch fit (LICHII_COOP_LOCAL_LOCKON=stretch)"
                                                : "at its target in his view";
        if (mode == Mode::point) t += size == Size::world ? ", the world's size there" : ", his HUD's size (SIZE=hud)";
        if (mode == Mode::point)
            t += edge == Edge::hide ? ", not drawn outside his view" : edge == Edge::clamp ? ", kept at his view's edge (EDGE=clamp)"
                                                                                       : ", not checked against his view (EDGE=free)";
        t += hold ? ", her camera's places not taken" : ", every place taken (HOLD=0)";
        return t;
    }
};

// ---- Where the marker goes (pure) ------------------------------------------------------------------------------------
using CoopLocalHud::Box;
struct Place {
    float x = 0, y = 0;   // the pane's translate: the layout grid from its middle, y up
    bool operator==(const Place&) const = default;
};
inline bool Usable(const Place& p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::fabs(p.x) <= kMostPlace && std::fabs(p.y) <= kMostPlace;
}

// The window pixel the game means by `p`, in `view` (its NDC over that view; y down in the window).
inline std::array<float, 2> InView(const Box& view, const Place& p) {
    const float nx = p.x / kGridHalfW, ny = p.y / kGridHalfH;
    return {view.x + (nx + 1.0f) * 0.5f * view.w, view.y + (1.0f - ny) * 0.5f * view.h};
}

enum class Where : std::uint8_t { inside, clamped, outside, none };
struct Placed {
    CoopLocalSplit::Fit fit;
    Where where = Where::none;
    float wx = 0, wy = 0;   // where the pane's place lands, window pixels (after the edge rule)
};

// The world's size in `view` (window w x h): its height over the picture's, at most 1 (0: unusable).
inline double WorldScale(const Box& view, int whole_h) {
    if (whole_h <= 0 || !(view.h >= 1)) return 0.0;
    return std::min(1.0, static_cast<double>(view.h) / whole_h);
}

// The point fit. `scale_x` / `scale_y`: the clip-space scale (WorldScale both ways, or his HUD fit's sx / sy). `p`:
// the place whose NDC says where the marker goes (his camera's); `drawn`: the pane's place now, which the canvas draws
// (the same, except while his last place is kept over her camera's). `orig`: the canvas's own stored product
// (column-major M, CoopLocalSplit::HudCanvases), so `drawn` is taken where the canvas itself draws it (an ultrawide
// squeeze of M is kept). Empty for an unusable view or place.
inline std::optional<Placed> PointFit(const Box& view, int whole_w, int whole_h, double scale_x, double scale_y,
                                      const Place& p, const Place& drawn, const CoopLocalSplit::CanvasMtx& orig,
                                      Edge edge) {
    if (whole_w <= 0 || whole_h <= 0 || !(view.w >= 1) || !(view.h >= 1) || !Usable(p) || !Usable(drawn) || !(scale_x > 0) ||
        !(scale_y > 0) || !std::isfinite(scale_x) || !std::isfinite(scale_y))
        return std::nullopt;
    Placed o;
    auto [wx, wy] = InView(view, p);
    const bool in = wx >= view.x && wx <= view.x + view.w && wy >= view.y && wy <= view.y + view.h;
    o.where = in ? Where::inside : Where::outside;
    if (!in && edge == Edge::hide) {
        o.fit = kHiddenFit, o.wx = wx, o.wy = wy;
        return o;
    }
    if (!in && edge == Edge::clamp) {
        wx = std::clamp(wx, view.x, view.x + view.w), wy = std::clamp(wy, view.y, view.y + view.h);
        o.where = Where::clamped;
    }
    o.wx = wx, o.wy = wy;
    // where the canvas draws the pane now (clip, y up), and where it must go
    const double mx = double(orig[0]) * drawn.x + double(orig[4]) * drawn.y + orig[12];
    const double my = double(orig[1]) * drawn.x + double(orig[5]) * drawn.y + orig[13];
    const double cx = double(wx) / whole_w * 2.0 - 1.0, cy = 1.0 - double(wy) / whole_h * 2.0;
    o.fit.sx = scale_x, o.fit.sy = scale_y;
    o.fit.tx = cx - scale_x * mx, o.fit.ty = cy - scale_y * my;
    if (!std::isfinite(o.fit.tx) || !std::isfinite(o.fit.ty)) return std::nullopt;
    return o;
}

// ---- Her camera's frames and the lock state (pure) -------------------------------------------------------------------
// Each frame the screen is fitted: the pane's place now (none: not read), whether it is shown, the screen's target id
// (kNoTarget: none), and whether layer 0's camera is player 2's now. Gives the place to use (none: not drawn) and what
// was done.
enum class Took : std::uint8_t { taken, kept, hidden, none, frozen, idle };
inline const char* TookText(Took t) {
    switch (t) {
    case Took::taken: return "taken";
    case Took::kept: return "his last place kept";
    case Took::hidden: return "not drawn (her camera, no place of his)";
    case Took::frozen: return "no target: his last place, frozen";
    case Took::idle: return "no target: where the game left it";
    default: return "not drawn (the game hid it)";
    }
}
inline std::string TargetText(std::uint32_t t) {
    if (t == kNoTarget) return "none";
    char b[16];
    std::snprintf(b, sizeof b, "0x%08x", static_cast<unsigned>(t));
    return b;
}
class Hold {
public:
    struct Out {
        std::optional<Place> use;
        Took took = Took::none;
        bool new_target = false;   // a lock-on began, or switched to another actor, this frame: nothing older is used
    };
    Out Step(const std::optional<Place>& now, bool shown, std::uint32_t target, bool her_camera, bool hold_on) {
        Out o;
        if (!now || !Usable(*now)) {
            Reset();
            return o;
        }
        if (target != target_) {
            if (target != kNoTarget) last_.reset(), age_ = 0, o.new_target = true;
            target_ = target;
        }
        if (target == kNoTarget) {   // (the game writes no place now: the pane stays where its last update left it)
            if (!shown) return o;
            if (last_) o.use = last_, o.took = Took::frozen;
            else o.use = *now, o.took = Took::idle;
            return o;
        }
        if (hold_on && her_camera) {
            if (last_ && age_ < kHoldFrames) {
                age_++;
                o.use = last_, o.took = Took::kept;
            } else {
                o.took = Took::hidden;
            }
            return o;
        }
        if (!shown) {   // (the game hid it with his camera: the target behind him)
            last_.reset(), age_ = 0;
            return o;
        }
        last_ = *now, age_ = 0;
        o.use = *now, o.took = Took::taken;
        return o;
    }
    void Reset() { last_.reset(), age_ = 0, target_ = kNoTarget; }

private:
    std::optional<Place> last_;
    int age_ = 0;
    std::uint32_t target_ = kNoTarget;
};

// ---- The log (pure: lines out) ---------------------------------------------------------------------------------------
// A lock-on = a run of fitted frames whose target id is not kNoTarget (never the shown bit: the game does not hide the
// pane on letting go). Step once per fitted frame; returns lines to say. A frame with no pane read is skipped.
class Said {
public:
    std::vector<std::string> Step(const std::optional<Place>& now, bool shown, std::uint32_t target, bool her_camera,
                                  Took took, const std::optional<Placed>& placed) {
        std::vector<std::string> out;
        if (!now) {
            prev_at_.reset();
            return out;
        }
        fitted_++;
        const bool moved = prev_at_ && !(*now == *prev_at_);
        prev_at_ = now;
        const bool locked = target != kNoTarget;
        if (known_ && target != target_) {
            if (changes_ < kSaidTargets) {
                char line[300];
                std::snprintf(line, sizeof line,
                              "lock-on: the screen's target %s -> %s at fitted frame %llu, %llu frames since the last change; "
                              "the pane at %.1f, %.1f (%s)",
                              TargetText(target_).c_str(), TargetText(target).c_str(),
                              static_cast<unsigned long long>(fitted_), static_cast<unsigned long long>(fitted_ - changed_at_),
                              now->x, now->y, shown ? "shown" : "hidden");
                out.emplace_back(line);
            }
            changes_++, changed_at_ = fitted_;
        }
        const bool new_target = known_ && target != target_ && locked;
        known_ = true, target_ = target;
        if (locked && !running_) {
            if (after_on_) SayAfter(out, true);
            running_ = true, frames_ = taken_ = kept_ = hidden_ = gone_ = outside_ = moved_ = her_ = retargets_ = 0;
            jump_ = 0, prev_.reset();
            number_++;
        } else if (new_target && running_) {
            retargets_++, prev_.reset();   // (another actor: its first place is no jump)
        }
        if (!locked && running_) {
            if (number_ <= kSaidLockOns) {
                char line[400];
                std::snprintf(line, sizeof line,
                              "lock-on: player 1's lock-on %d ended after %d frames: %d places taken, %d kept from his camera, "
                              "%d not drawn for her camera, %d hidden by the game, %d outside his view; moved on %d, her "
                              "camera on %d, %d new targets inside it; widest jump between two frames %.0f px",
                              number_, frames_, taken_, kept_, hidden_, gone_, outside_, moved_, her_, retargets_, jump_);
                out.emplace_back(line);
                after_on_ = true, after_number_ = number_, after_frames_ = after_moved_ = after_shown_ = 0;
            }
            running_ = false;
        }
        if (!running_) {
            if (after_on_) {
                after_frames_++;
                if (moved) after_moved_++;
                if (shown) after_shown_++;
                if (after_frames_ >= kAfterFrames) SayAfter(out, false);
            }
            return out;
        }
        frames_++;
        if (took == Took::taken) taken_++;
        if (took == Took::kept) kept_++;
        if (took == Took::hidden) hidden_++;
        if (took == Took::none) gone_++;
        if (moved) moved_++;
        if (her_camera) her_++;
        if (placed && placed->where == Where::outside) outside_++;
        if (placed && placed->where != Where::none) {
            if (prev_) jump_ = std::max(jump_, std::hypot(placed->wx - (*prev_)[0], placed->wy - (*prev_)[1]));
            prev_ = std::array<float, 2>{placed->wx, placed->wy};
        }
        if (number_ <= kDetailLockOns && frames_ <= kDetailFrames) {
            std::string drawn;
            if (placed && placed->where != Where::none)
                drawn = ", drawn at " + std::to_string(static_cast<int>(placed->wx)) + "," +
                        std::to_string(static_cast<int>(placed->wy)) +
                        (placed->where == Where::outside   ? " (outside his view: not drawn)"
                         : placed->where == Where::clamped ? " (at his view's edge)"
                                                           : "");
            char line[360];
            std::snprintf(line, sizeof line,
                          "lock-on: %d frame %d: target %s, the pane at %.1f, %.1f (%s, %s), layer 0 has %s camera: %s%s",
                          number_, frames_, TargetText(target).c_str(), now->x, now->y, shown ? "shown" : "hidden",
                          moved ? "moved" : "still", her_camera ? "HER" : "his", TookText(took), drawn.c_str());
            out.emplace_back(line);
        }
        return out;
    }
    int Number() const { return number_; }

private:
    void SayAfter(std::vector<std::string>& out, bool cut) {
        char line[260];
        std::snprintf(line, sizeof line,
                      "lock-on: %d after letting go: the pane moved on %d of %d frames and was shown on %d%s",
                      after_number_, after_moved_, after_frames_, after_shown_,
                      cut ? " (a new lock-on began)" : after_moved_ == 0 ? " (the game leaves it, as read)"
                                                                         : " (something still moves it)");
        out.emplace_back(line);
        after_on_ = false;
    }
    bool known_ = false, running_ = false, after_on_ = false;
    std::uint32_t target_ = kNoTarget;
    unsigned long long fitted_ = 0, changed_at_ = 0;
    int changes_ = 0;
    int number_ = 0, frames_ = 0, taken_ = 0, kept_ = 0, hidden_ = 0, gone_ = 0, outside_ = 0, moved_ = 0, her_ = 0,
        retargets_ = 0;
    int after_number_ = 0, after_frames_ = 0, after_moved_ = 0, after_shown_ = 0;
    float jump_ = 0;
    std::optional<std::array<float, 2>> prev_;
    std::optional<Place> prev_at_;
};

// ---- Guest reads (any thread; a read function as CoopLocalHud::ReadFn) ----------------------------------------------
using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
struct Pane {
    Place at;
    bool shown = false;
    std::uint32_t target = kNoTarget;   // the screen's locked actor id (screen + kScreenTarget): the lock state
};
// The screen's N_PosRoot_00 and its target id from its canvas (canvas - kCanvasScreen = the screen).
inline std::optional<Pane> ReadPane(const ReadFn& read, std::uint64_t canvas) {
    if (!read || canvas < CoopLocalSplit::kCanvasScreen) return std::nullopt;
    const std::uint64_t screen = canvas - CoopLocalSplit::kCanvasScreen;
    std::uint64_t pane = 0;
    float xy[2] = {};
    std::uint32_t flags = 0, target = kNoTarget;
    if (!read(screen + kScreenPane, &pane, 8) || pane == 0 || !read(pane + kPaneTranslate, xy, sizeof xy) ||
        !read(pane + kPaneFlags, &flags, 4) || !read(screen + kScreenTarget, &target, 4))
        return std::nullopt;
    Pane p;
    p.at = {xy[0], xy[1]};
    p.shown = (flags & 1u) != 0;
    p.target = target;
    if (!Usable(p.at)) return std::nullopt;
    return p;
}
// The address of the view matrix main+0x215ec0 uses for layer 0 (its three cases).
inline std::optional<std::uint64_t> LayerCameraMatrix(const ReadFn& read, std::uint64_t main_base) {
    std::uint64_t renderer = 0, array = 0, layer = 0;
    if (!read || main_base == 0 || !read(main_base + kRenderer, &renderer, 8) || renderer == 0 ||
        !read(renderer + 0x28, &array, 8) || array == 0 || !read(array, &layer, 8) || layer == 0)
        return std::nullopt;
    std::uint16_t flags = 0;
    if (!read(layer + kLayerFlags, &flags, 2)) return std::nullopt;
    if ((flags & 0x21) != 0 && (flags & 2) != 0) {
        std::uint64_t other = 0;
        if (read(layer + kLayerOther, &other, 8) && other != 0) return other + 8 + kCameraMatrix;
    }
    std::uint64_t camera = 0;
    if (!read(layer + kLayerCamera, &camera, 8)) return std::nullopt;
    return (camera != 0 ? camera : main_base + kDefaultCamera) + kCameraMatrix;
}
// That camera's eye (CoopLocalSplit::ViewEye of its rows).
inline std::optional<CoopLocalSplit::Vec3> LayerEye(const ReadFn& read, std::uint64_t main_base) {
    const auto at = LayerCameraMatrix(read, main_base);
    float m[12] = {};
    if (!at || !read(*at, m, sizeof m)) return std::nullopt;
    const CoopLocalSplit::Vec3 e = CoopLocalSplit::ViewEye(m);
    if (!std::isfinite(e[0] + e[1] + e[2])) return std::nullopt;
    return e;
}

// ---- The whole of it, for the HUD site's fit (calc thread) -----------------------------------------------------------
struct In {
    std::uint64_t vtable = 0, canvas = 0;
    const CoopLocalSplit::CanvasMtx* orig = nullptr;   // the canvas's own product (none: not known)
    Box p1_view;                                       // his view, window pixels
    int whole_w = 0, whole_h = 0;
    CoopLocalSplit::Fit hud;                           // the rest of his HUD's fit (its scale is used with SIZE=hud)
    CoopLocalSplit::Fit stretch;                       // his whole view's stretch fit
    std::optional<Pane> pane;                          // ReadPane
    bool her_camera = false;                           // layer 0's camera is player 2's now
};
class Board {
public:
    explicit Board(Switches sw = Switches::FromEnv()) : sw_(sw) {}
    const Switches& Switch() const { return sw_; }
    // The lock-on screen's fit, or none (any other screen, or off: the usual fit). `say` gets the log's lines.
    std::optional<CoopLocalSplit::Fit> FitFor(const In& in, const std::function<void(const std::string&)>& say) {
        if (in.vtable != kScreenVtable || sw_.mode == Mode::off) return std::nullopt;
        if (!first_said_ && sw_.log && say) {
            first_said_ = true;
            std::string first = "lock-on: player 1's lock-on screen (UIAttentionLockOnScreen) in split: " + sw_.Text();
            if (in.pane) {
                char b[120];
                std::snprintf(b, sizeof b, "; first frame: target %s, the pane at %.1f, %.1f (%s)",
                              TargetText(in.pane->target).c_str(), in.pane->at.x, in.pane->at.y,
                              in.pane->shown ? "shown" : "hidden");
                first += b;
            }
            say(first);
        }
        if (sw_.mode == Mode::stretch) return in.stretch;
        std::optional<Place> now;
        if (in.pane) now = in.pane->at;
        const bool shown = in.pane && in.pane->shown;
        const std::uint32_t target = in.pane ? in.pane->target : kNoTarget;
        const Hold::Out h = hold_.Step(now, shown, target, in.her_camera, sw_.hold);
        std::optional<Placed> placed;
        std::optional<CoopLocalSplit::Fit> fit;
        if (!in.pane || !in.orig) {
            fit = in.stretch;   // (the pane cannot be read: the place still right, out of shape, as the stretch fit puts it)
        } else if (!h.use) {
            fit = kHiddenFit;   // (hidden by the game, or her camera's place with none of his for this target)
        } else {
            const double w = WorldScale(in.p1_view, in.whole_h);
            const double sx = sw_.size == Size::hud ? in.hud.sx : w, sy = sw_.size == Size::hud ? in.hud.sy : w;
            placed = PointFit(in.p1_view, in.whole_w, in.whole_h, sx, sy, *h.use, in.pane->at, *in.orig, sw_.edge);
            fit = placed ? placed->fit : in.stretch;
        }
        if (sw_.log && say)
            for (const std::string& line : said_.Step(now, shown, target, in.her_camera, h.took, placed)) say(line);
        return fit;
    }

private:
    Switches sw_;
    Hold hold_;
    Said said_;
    bool first_said_ = false;
};

}  // namespace CoopLocalLockOn
