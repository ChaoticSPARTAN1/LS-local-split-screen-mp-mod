// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op (split screen): what a local Saria's own Z-target does besides moving her fairy
// (coop_local_fairy_flight.h). Credit: ChaoticSPARTAN1.
//
// The game keeps ONE lock-on for the whole scene, and Navi's own nodes ask it (coop_local_fairy_flight.h). Player 2's
// Player is a real Player that reads her own pad, ZL included. So that the game's lock-on, and with it Navi, stays
// player 1's alone, and her fairy's target is never a second pick beside the game's:
//
// 1. The Z guard. While her fairy is flown (she is shown, not parked), her Player does not see ZL. Read from the game's
//    code (static, main+0x574ab0, the Player's pad read; scratch/re2/a_80594ab0.txt): right after patch 0024's site 0
//    it takes its controller's words +0x8, +0xc and +0x114 once, and never again (rc2-linkz: +0x8 is pressed this
//    frame, +0xc released this frame, +0x114 held; coop_local_fairy_flight.h kPadHeld; the guard clears all three, so
//    it is unchanged by this); bit 2 of +0x8 and of
//    +0x114 (ZL in the controller's own bit order: A 0, B 1, ZL 2, X 3, Y 4, ZR 5, L 13, R 14, the cross 16 to 19)
//    becomes bit 6 of the Player's own hold masks. The guard clears bit 2 in those three words of HER controller at
//    site 0 and puts it back at site 1 (the sticks: the same function, later, the same thread), so nothing else that
//    reads her controller sees a change. Player 1's controller (the one the game loaded) is never written. The AI
//    nodes' copies (wraps 20 and 21, coop_local_game.cpp NodeWrap) get the same mask.
//    What she loses with it: whatever the game's own Player does on ZL (the target stance; not known what else).
//    LICHII_COOP_LOCAL_FAIRY_ZGUARD=0: off (her Player sees ZL as before; for the probe round).
// 2. Her camera frames her target. Player 2's camera is the module's own (coop_local_cam2.h). While she has a target
//    it swings behind her, facing the target; her walking stick is turned to her camera as always, so forward walks
//    at the target and left / right circle it. LICHII_COOP_LOCAL_FAIRY_CAMERA=0: off.
// 3. A marker over her target, in HER part of the picture only: the game's own small down arrow (the HUD pack's
//    target.png, from Nt_ArrowS_01 of the game's UI pictures), drawn with player 2's HUD
//    (hookshot/src/coop_local_hud_draw.cpp). Without the picture nothing is drawn. LICHII_COOP_LOCAL_FAIRY_MARK=0: off.
//    Where it lands comes from her camera's eye and target and the game's vertical angle of view, 45 degrees as
//    coop_look_view.h measured it (LICHII_COOP_LOCAL_FAIRY_MARK_FOV=<degrees> for another).
//
//
// (fix round 2, after round ff1: the marker was drawn once, tiny, at the top edge, because her camera looks down at
// her and her target sat above the top of her part)
//    - Her camera also FRAMES her target: its look-at point goes a little of the way from her to the point over her
//      target (coop_local_cam2.h In::frame), eased in and out, so the target is in her picture, not above it.
//      LICHII_COOP_LOCAL_FAIRY_CAMERA=turn: it only turns, as before. LICHII_COOP_LOCAL_FAIRY_FRAME=<metres, 0 to 4>:
//      how far the look-at point may go (1.2; more shows more of a far target and less of her). With the default
//      camera (2.5 m off, its eye 2.5 m over her feet) her feet leave her picture while she frames a target more
//      than about 4 m off: she stays in it from the knees up (coop_local_cam2.h kFrameFeet), and the eye itself
//      does not move (the `clear` rule holds its height): only the look-at point does (review 2, N3).
//    - The marker is kept INSIDE her part: where the point over her target is outside it (above the top edge, off a
//      side), the arrow sits at that edge of HER part, never past it and never in another player's part. It is not
//      smaller than an eighteenth of her part's height. LICHII_COOP_LOCAL_FAIRY_MARK=strict: wholly inside or not at
//      all, as before.
//    - Her own camera and her part's shape are kept on the board for her fairy too (coop_local_fairy_sense.h View).
// All three only with LICHII_COOP_LOCAL_FAIRY=1 and her Z-target on (LICHII_COOP_LOCAL_FAIRY_TARGET not 0).
// Plain logic only (no game, no emulator): tests/lichii/local_fairy_aim_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "coop_local_attention.h"
#include "coop_local_fairy.h"
#include "coop_local_fairy_flight.h"
#include "coop_local_mark_point.h"

namespace CoopLocalFairyAim {

using Vec3 = std::array<float, 3>;
using Vec3d = std::array<double, 3>;

inline constexpr int kMostPlayers = 3;   // local players beyond the first, as CoopLocalInput::kMostExtra

struct Switches {
    bool guard = false;
    bool camera = false;
    bool mark = false;
    float fov_deg = 45.0f;
    bool frame = false;        // (fix round 2) her camera frames her target (camera on and not "turn")
    bool clamp = false;        // (fix round 2) the marker is kept inside her part (mark on and not "strict")
    float frame_most = 1.2f;   // LICHII_COOP_LOCAL_FAIRY_FRAME
    // (fix round 3) LICHII_COOP_LOCAL_FAIRY_MARK_ANCHOR: unset: the arrow's tip goes over the target at the highest
    // of a few heights (from a little over where her fairy circles down to just over its feet) at which the WHOLE
    // arrow is in her part, so it is drawn over the target, not at the top edge; "old": the one height and the edge
    // clamp of fix round 2. Only with the marker kept inside her part (`clamp`).
    bool anchor = false;

    // `master`: LICHII_COOP_LOCAL_FAIRY is on; `target`: her Z-target is on. Each of the three: on unless "0".
    static Switches Parse(bool master, bool target, std::string_view guard, std::string_view camera,
                          std::string_view mark, std::string_view fov, std::string_view frame = {},
                          std::string_view anchor = {}) {
        Switches s;
        const bool on = master && target;
        // Z-guard strips ZL from P2's Player, which also disables Shield Guard, Crouch Guard, backflip, and sidehop.
        // Default OFF so P2 can always raise her shield on ZL; opt-in via LICHII_COOP_LOCAL_FAIRY_ZGUARD=1.
        s.guard = on && guard == "1";
        s.camera = on && camera != "0";
        s.mark = on && mark != "0";
        s.frame = s.camera && camera != "turn";
        s.clamp = s.mark && mark != "strict";
        s.anchor = s.clamp && anchor != "old" && anchor != "0";
        if (!frame.empty()) {
            const double d = std::atof(std::string(frame).c_str());
            if (d >= 0.0 && d <= 4.0) s.frame_most = static_cast<float>(d);
        }
        if (!fov.empty()) {
            const double d = std::atof(std::string(fov).c_str());
            if (d >= 20.0 && d <= 90.0) s.fov_deg = static_cast<float>(d);
        }
        return s;
    }
    constexpr bool Any() const { return guard || camera || mark; }
};

inline const Switches& TheSwitches() {
    static const Switches s = [] {
        const auto env = [](const char* name) {
            const char* v = std::getenv(name);
            return std::string(v != nullptr ? v : "");
        };
        return Switches::Parse(CoopLocalFairy::TheSwitches().on, CoopLocalFairyFlight::TheSwitches().target,
                               env("LICHII_COOP_LOCAL_FAIRY_ZGUARD"), env("LICHII_COOP_LOCAL_FAIRY_CAMERA"),
                               env("LICHII_COOP_LOCAL_FAIRY_MARK"), env("LICHII_COOP_LOCAL_FAIRY_MARK_FOV"),
                               env("LICHII_COOP_LOCAL_FAIRY_FRAME"), env("LICHII_COOP_LOCAL_FAIRY_MARK_ANCHOR"));
    }();
    return s;
}

// The clock the fairies' glue uses (coop_fairy.cpp Publish).
inline std::uint64_t NowMs() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

// --- What the present thread knows of each local fairy, for the game's threads and the draw thread -----------------

// Her owner's target: where it stands and how high over its feet the mark goes.
struct Aim {
    std::uint64_t id = 0;
    Vec3 at{};
    float height = 0.0f;
};
struct Look {
    Vec3d eye{}, target{};
};

// How high the mark sits over a target's feet, by its kind (a little over where her fairy circles).
constexpr float MarkHeight(CoopLocalFairyFlight::Kind kind, const CoopLocalFairyFlight::FlightSettings& s = {}) {
    using CoopLocalFairyFlight::Kind;
    return (kind == Kind::person ? s.hover_person : kind == Kind::sign ? s.hover_sign : s.hover_enemy) + 0.3f;
}
inline Aim AimOf(const CoopLocalFairyFlight::Candidate& c) { return Aim{c.id, c.at, MarkHeight(c.kind)}; }

class Board {
public:
    // Older than this, a note counts as gone (the present thread stopped, a load).
    static constexpr std::uint64_t kFreshMs = 500;

    // The present thread: player `player`'s fairy was flown this frame (shown, not parked), with her target or none.
    void Flown(int player, const std::optional<Aim>& aim, std::uint64_t now_ms) {
        if (!Ok(player)) return;
        std::lock_guard lock(mutex_);
        One& one = ones_[I(player)];
        one.aim = aim;
        one.flown_ms = now_ms;
        flown_[I(player)].store(now_ms == 0 ? 1 : now_ms, std::memory_order_relaxed);
    }
    // The present thread: she is parked or gone.
    void Parked(int player) {
        if (!Ok(player)) return;
        std::lock_guard lock(mutex_);
        ones_[I(player)].aim.reset();
        ones_[I(player)].flown_ms = 0;
        flown_[I(player)].store(0, std::memory_order_relaxed);
    }
    // Any thread: her fairy is being flown now (the Z guard's condition). No lock taken.
    bool Piloted(int player, std::uint64_t now_ms) const {
        if (!Ok(player)) return false;
        const std::uint64_t at = flown_[I(player)].load(std::memory_order_relaxed);
        return at != 0 && now_ms - std::min(now_ms, at) <= kFreshMs;
    }
    // Any thread: her target now.
    std::optional<Aim> Target(int player, std::uint64_t now_ms) const {
        if (!Piloted(player, now_ms)) return std::nullopt;
        std::lock_guard lock(mutex_);
        return ones_[I(player)].aim;
    }
    // The calc thread: her camera as it was made this frame.
    void SetLook(int player, const Vec3d& eye, const Vec3d& target, std::uint64_t now_ms) {
        if (!Ok(player)) return;
        std::lock_guard lock(mutex_);
        ones_[I(player)].look = Look{eye, target};
        ones_[I(player)].look_ms = now_ms == 0 ? 1 : now_ms;
    }
    std::optional<Look> LookOf(int player, std::uint64_t now_ms) const {
        if (!Ok(player)) return std::nullopt;
        std::lock_guard lock(mutex_);
        const One& one = ones_[I(player)];
        if (one.look_ms == 0 || now_ms - std::min(now_ms, one.look_ms) > kFreshMs) return std::nullopt;
        return one.look;
    }
    // (fix round 2) The draw thread: her part's shape (width over height) as it is drawn.
    void SetShape(int player, double aspect) {
        if (!Ok(player) || !(aspect > 0.05) || !(aspect < 20.0)) return;
        std::lock_guard lock(mutex_);
        ones_[I(player)].aspect = aspect;
    }
    // Any thread: her own camera now with her part's shape (side by side at 16:9 until the draw thread said), for her
    // fairy (coop_local_fairy_sense.h). None: no fresh camera.
    std::optional<CoopLocalFairySense::View> ViewOf(int player, std::uint64_t now_ms, double fov_deg) const {
        if (!Ok(player)) return std::nullopt;
        std::lock_guard lock(mutex_);
        const One& one = ones_[I(player)];
        if (one.look_ms == 0 || now_ms - std::min(now_ms, one.look_ms) > kFreshMs) return std::nullopt;
        CoopLocalFairySense::View v;
        v.eye = one.look.eye;
        v.target = one.look.target;
        if (one.aspect > 0.0) v.aspect = one.aspect;
        v.fov_deg = fov_deg;
        return v;
    }
    void Clear() {
        for (int k = 1; k <= kMostPlayers; ++k) Parked(k);
        std::lock_guard lock(mutex_);
        for (One& one : ones_) one.look_ms = 0;
    }

private:
    struct One {
        std::optional<Aim> aim;
        std::uint64_t flown_ms = 0;
        Look look{};
        std::uint64_t look_ms = 0;
        double aspect = 0.0;   // 0: not said yet
    };
    static constexpr bool Ok(int player) { return player >= 1 && player <= kMostPlayers; }
    static constexpr std::size_t I(int player) { return static_cast<std::size_t>(player - 1); }
    mutable std::mutex mutex_;
    std::array<One, kMostPlayers> ones_{};
    std::array<std::atomic<std::uint64_t>, kMostPlayers> flown_{};
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

// --- 1. The Z guard --------------------------------------------------------------------------------------------------

namespace pad {
inline constexpr std::uint32_t kZl = CoopLocalFairyFlight::kPadZl;     // ZL in the controller's own words (bit 2)
inline constexpr std::array<std::uint64_t, 3> kWords = {0x8, 0xc, 0x114};   // what the Player's read takes (see above)
inline constexpr std::uint64_t kComponentActor = 0x18;                 // as CoopLocalPad::addr::kComponentActor
}  // namespace pad

// The mask for a copy of her controller's button words (the AI nodes' fields): ZL out while the guard is live.
constexpr std::uint32_t Keep(bool live) { return live ? ~pad::kZl : ~0u; }

class Guard {
public:
    // Patch 0024's Link sites, any game thread. `site` 0: the buttons (the strip), 1: the sticks (the give-back).
    // `controller`: what this Player's read takes; `first`: the controller the game loaded (player 1's: never
    // written); `live`: the guard is on and this player's fairy is flown now. `read` / `write`: guest memory,
    // (address, bytes, size) -> bool.
    template <typename R, typename W>
    void OnLinkRead(int site, int player, std::uint64_t controller, std::uint64_t first, bool live, R&& read,
                    W&& write) {
        if (player < 1 || player > kMostPlayers || (site != 0 && site != 1)) return;
        std::lock_guard lock(mutex_);
        Saved& s = saved_[static_cast<std::size_t>(player - 1)];
        if (site == 1) {
            if (s.controller == 0) return;
            for (std::size_t i = 0; i < pad::kWords.size(); ++i) {
                std::uint32_t word = 0;
                if (s.removed[i] == 0 || !read(s.controller + pad::kWords[i], &word, sizeof(word))) continue;
                word |= s.removed[i];
                write(s.controller + pad::kWords[i], &word, sizeof(word));
            }
            s = Saved{};
            given_back_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        if (s.controller != 0) {
            // No stick read came after the last strip. Her controller has been filled anew since: nothing to give back.
            s = Saved{};
            dropped_.fetch_add(1, std::memory_order_relaxed);
        }
        if (!live || controller == 0 || controller == first) return;
        Saved now;
        bool any = false;
        for (std::size_t i = 0; i < pad::kWords.size(); ++i) {
            std::uint32_t word = 0;
            if (!read(controller + pad::kWords[i], &word, sizeof(word)) || (word & pad::kZl) == 0) continue;
            const std::uint32_t stripped = word & ~pad::kZl;
            if (!write(controller + pad::kWords[i], &stripped, sizeof(stripped))) continue;
            now.removed[i] = pad::kZl;
            any = true;
        }
        if (any) {
            now.controller = controller;
            s = now;
            stripped_.fetch_add(1, std::memory_order_relaxed);
        }
    }

    // Reads of hers with ZL taken out; of those, given back at the stick read; left without one.
    std::uint64_t Stripped() const { return stripped_.load(std::memory_order_relaxed); }
    std::uint64_t GivenBack() const { return given_back_.load(std::memory_order_relaxed); }
    std::uint64_t Dropped() const { return dropped_.load(std::memory_order_relaxed); }
    // True once, at the first strip (for one log line).
    bool SayFirst() { return Stripped() != 0 && !said_.exchange(true); }
    // True once, the first time a strip was left without its stick read (for one log line: her controller then
    // kept ZL out until the game filled it anew, which other readers of it could see).
    bool SayDropped() { return Dropped() != 0 && !said_dropped_.exchange(true); }

private:
    struct Saved {
        std::uint64_t controller = 0;
        std::array<std::uint32_t, 3> removed{};
    };
    std::mutex mutex_;
    std::array<Saved, kMostPlayers> saved_{};
    std::atomic<std::uint64_t> stripped_{0}, given_back_{0}, dropped_{0};
    std::atomic<bool> said_{false}, said_dropped_{false};
};
inline Guard& TheGuard() {
    static Guard guard;
    return guard;
}

// Whether player `player`'s ZL is kept from her Player now.
inline bool GuardLive(int player) { return TheSwitches().guard && TheBoard().Piloted(player, NowMs()); }

// coop_local_game.cpp, Game::PadCtl, after the router chose: a Link site's read. `players.Of(actor)`: the local
// player whose Player that actor is (0: player 1's or a remote one's). `log`: called once, at the first strip.
// `read` and `write` must be callable (the caller checks its own).
template <typename Players, typename R, typename W, typename Log>
void GuardLink(int site, std::uint64_t component, std::uint64_t chosen, std::uint64_t first, const Players& players,
               R&& read, W&& write, Log&& log) {
    if (!TheSwitches().guard || (site != 0 && site != 1) || component == 0) return;
    std::uint64_t actor = 0;
    if (!read(component + pad::kComponentActor, &actor, sizeof(actor))) return;
    const int player = players.Of(actor);
    if (player == 0) return;
    Guard& guard = TheGuard();
    guard.OnLinkRead(site, player, chosen, first, TheBoard().Piloted(player, NowMs()), read, write);
    if (guard.SayFirst()) {
        log("fairy: player " + std::to_string(player + 1) +
            "'s ZL is kept from her Player while her fairy is flown (the Z guard): the game's lock-on stays player 1's "
            "(LICHII_COOP_LOCAL_FAIRY_ZGUARD=0: off)");
    }
    if (guard.SayDropped()) {
        log("fairy: the Z guard: a read of player " + std::to_string(player + 1) +
            "'s buttons was not followed by her stick read (patch 0024's site 1), so her ZL was not put back that frame");
    }
}

// --- 2. Her camera -----------------------------------------------------------------------------------------------------

inline Aim AimOfAttention(const CoopLocalAttention::Target& t) {
    using CoopLocalFairyFlight::Kind;
    Kind k = CoopLocalFairyFlight::KindOf(t.name);
    if (k == Kind::none) k = Kind::enemy;
    return Aim{t.actor, t.feet, MarkHeight(k)};
}

// Active target for player `player`: prefers parallel AttentionSystem (CoopLocalAttention::TheBoard,
// updated synchronously on the calc thread every frame) and falls back to the legacy fairy board.
inline std::optional<Aim> ActiveAim(int player, std::uint64_t now_ms,
                                    std::optional<CoopLocalAttention::Target>* attn_out = nullptr) {
    if (const auto snap = CoopLocalAttention::TheBoard().Get(player, now_ms)) {
        if (snap->locked) {
            if (attn_out != nullptr) *attn_out = *snap->locked;
            return AimOfAttention(*snap->locked);
        }
        return std::nullopt;
    }
    return TheBoard().Target(player, now_ms);
}

// Her target for her camera, or none (coop_local_cam2.h In::lock).
inline std::optional<Vec3d> CameraLock(int player) {
    if (!TheSwitches().camera) return std::nullopt;
    const std::optional<Aim> aim = ActiveAim(player, NowMs());
    if (!aim || !std::isfinite(aim->at[0] + aim->at[1] + aim->at[2])) return std::nullopt;
    return Vec3d{aim->at[0], aim->at[1], aim->at[2]};
}

inline constexpr float kAnchorLowest = 0.45f;
// coop_hookshot.cpp, around player 2's camera step: `in` a CoopLocalCam2::In, `out` its Out.
// (fix round 2) The point her camera frames: over her target, where the marker's tip goes.
inline std::optional<Vec3d> CameraFrame(int player) {
    if (!TheSwitches().frame) return std::nullopt;
    const std::uint64_t now = NowMs();
    std::optional<CoopLocalAttention::Target> attn;
    const std::optional<Aim> aim = ActiveAim(player, now, &attn);
    if (!aim || !std::isfinite(aim->at[0] + aim->at[1] + aim->at[2] + aim->height)) return std::nullopt;
    if (attn && attn->cursor_pos) {
        return Vec3d{(*attn->cursor_pos)[0],
                     static_cast<double>((*attn->cursor_pos)[1]) + CoopLocalMarkPoint::TheSwitches().lift,
                     (*attn->cursor_pos)[2]};
    }
    const auto pt = CoopLocalMarkPoint::TheSwitches().on ? CoopLocalMarkPoint::TheBoard().Of(aim->id, now) : std::nullopt;
    const auto anchor = CoopLocalMarkPoint::AnchorOf(pt, aim->at, aim->height, kAnchorLowest);
    return Vec3d{anchor.base[0], static_cast<double>(anchor.base[1]) + anchor.height, anchor.base[2]};
}
template <typename In>
void BeforeCamera(int player, In& in) {
    static std::array<bool, kMostPlayers> zl_was{};
    const bool zl = (in.buttons & CoopLocalFairyFlight::kButtonZ) != 0;
    const bool ok = player >= 1 && player <= kMostPlayers;
    const bool zl_rising = ok && zl && !zl_was[static_cast<std::size_t>(player - 1)];
    if (ok) zl_was[static_cast<std::size_t>(player - 1)] = zl;

    if (const std::optional<Vec3d> lock = CameraLock(player)) {
        in.lock = *lock;
        if (const std::optional<Vec3d> frame = CameraFrame(player)) {
            in.frame = *frame;
            in.frame_most = TheSwitches().frame_most;
        }
        return;
    }
    // On the exact ZL rising edge before LookForLocalTargets has run its calc step, immediately frame
    // the pre-lock hover target so CoopLocalCam2 never swings behind Saria first.
    if (zl_rising && TheSwitches().camera) {
        const std::uint64_t now = NowMs();
        if (const auto snap = CoopLocalAttention::TheBoard().Get(player, now); snap && snap->hover) {
            const auto& h = *snap->hover;
            if (std::isfinite(h.feet[0] + h.feet[1] + h.feet[2])) {
                in.lock = Vec3d{h.feet[0], h.feet[1], h.feet[2]};
                if (TheSwitches().frame) {
                    const Vec3 pt = h.cursor_pos ? *h.cursor_pos : h.attn_pos;
                    in.frame = Vec3d{pt[0], static_cast<double>(pt[1]) + CoopLocalMarkPoint::TheSwitches().lift, pt[2]};
                    in.frame_most = TheSwitches().frame_most;
                }
            }
        }
    }
}
template <typename Out>
void AfterCamera(int player, const Out& out) {
    // (fix round 2: kept whenever her fairy is on, for her fairy's own rules too, not only for the marker)
    if (CoopLocalFairy::TheSwitches().on && out.look) TheBoard().SetLook(player, out.look->eye, out.look->target, NowMs());
}

// --- 3. The marker -----------------------------------------------------------------------------------------------------

struct Box {
    float x = 0, y = 0, w = 0, h = 0;   // pixels of the window's image, from its top left
};
struct Mark {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // where the picture goes
    std::uint32_t tint = 0;
};

// The game's own yellow of a target's arrow (red in the low byte, alpha in the high one).
inline constexpr std::uint32_t kMarkTint = 0xFF28DCFFu;
// Where the arrow's tip is in the picture (Nt_ArrowS_01: a down arrow in the middle of a square), from its top.
inline constexpr float kTipY = 0.66f;

// Where a point of the world lands in a view (fractions of the view, y down; nullopt behind the eye), for a camera
// at `eye` looking at `target` with the vertical angle `fov_y` and the view's own shape. The axes are
// coop_look_view.cpp's (the game's views: yaw as atan2(x, z) of the way from the target to the eye).
inline std::optional<std::array<double, 2>> Project(const Look& look, const Vec3d& point, double aspect, double fov_y) {
    return CoopLocalFairySense::ProjectTo(look.eye, look.target, point, aspect, fov_y);   // (one implementation)
}

// The marker for `aim` in player 2's view `view`, or none (no view, behind her camera, outside her part).
inline std::optional<Mark> PlaceMark(const Look& look, const Aim& aim, const Box& view, float fov_deg,
                                     std::uint64_t now_ms) {
    if (!(view.w > 8.0f) || !(view.h > 8.0f)) return std::nullopt;
    const Vec3d point{aim.at[0], static_cast<double>(aim.at[1]) + aim.height, aim.at[2]};
    const double fov = static_cast<double>(fov_deg) * 3.14159265358979323846 / 180.0;
    const auto at = Project(look, point, static_cast<double>(view.w) / view.h, fov);
    if (!at) return std::nullopt;
    const double far = std::hypot(point[0] - look.eye[0], point[1] - look.eye[1], point[2] - look.eye[2]);
    // A twelfth of the view's height at 5 units, smaller farther off, within bounds.
    const float size = std::clamp(view.h / 12.0f * static_cast<float>(5.0 / std::max(far, 0.5)), view.h / 30.0f,
                                  view.h / 9.0f);
    const float t = static_cast<float>(now_ms % 60000ULL) / 1000.0f;
    const float bob = size * 0.12f * std::sin(6.28318530718f * 1.2f * t);
    const float x = view.x + static_cast<float>((*at)[0]) * view.w;
    const float y = view.y + static_cast<float>((*at)[1]) * view.h - bob;
    Mark m;
    m.x0 = x - size * 0.5f;
    m.x1 = x + size * 0.5f;
    m.y0 = y - size * kTipY;
    m.y1 = m.y0 + size;
    m.tint = kMarkTint;
    // Wholly inside her part, or not at all: it is hers alone and never crosses into the other player's picture.
    if (m.x0 < view.x || m.x1 > view.x + view.w || m.y0 < view.y || m.y1 > view.y + view.h) return std::nullopt;
    return m;
}

// (fix round 2) The marker kept inside her part. The point over her target is projected as PlaceMark does; where it
// is outside her part (round ff1: above its top edge), the arrow sits at that edge of HER part, `edge` of the arrow's
// size inside it. None only with no view, or with her target behind her camera. `clamped` (out): it was moved.
// It never leaves `view`: checked at the end, whatever the numbers were.
inline std::optional<Mark> PlaceMarkIn(const Look& look, const Aim& aim, const Box& view, float fov_deg,
                                       std::uint64_t now_ms, bool* clamped = nullptr) {
    if (clamped != nullptr) *clamped = false;
    if (!(view.w > 8.0f) || !(view.h > 8.0f)) return std::nullopt;
    const Vec3d point{aim.at[0], static_cast<double>(aim.at[1]) + aim.height, aim.at[2]};
    const double fov = static_cast<double>(fov_deg) * 3.14159265358979323846 / 180.0;
    const auto at = Project(look, point, static_cast<double>(view.w) / view.h, fov);
    if (!at) return std::nullopt;
    const double far = std::hypot(point[0] - look.eye[0], point[1] - look.eye[1], point[2] - look.eye[2]);
    // A tenth of the view's height at 5 units, smaller farther off, never under an eighteenth (ff1: a few pixels).
    float size = std::clamp(view.h / 10.0f * static_cast<float>(5.0 / std::max(far, 0.5)), view.h / 18.0f, view.h / 9.0f);
    size = std::min(size, std::min(view.w, view.h) * 0.5f);
    const float t = static_cast<float>(now_ms % 60000ULL) / 1000.0f;
    const float bob = size * 0.12f * std::sin(6.28318530718f * 1.2f * t);
    const float edge = size * 0.15f;
    float x = view.x + static_cast<float>((*at)[0]) * view.w;
    float y0 = view.y + static_cast<float>((*at)[1]) * view.h - bob - size * kTipY;
    const float x_lo = view.x + edge + size * 0.5f, x_hi = view.x + view.w - edge - size * 0.5f;
    const float y_lo = view.y + edge, y_hi = view.y + view.h - edge - size;
    if (!std::isfinite(x + y0) || !(x_lo <= x_hi) || !(y_lo <= y_hi)) return std::nullopt;
    const float cx = std::clamp(x, x_lo, x_hi), cy = std::clamp(y0, y_lo, y_hi);
    // (the bob alone never counts as moved)
    if (clamped != nullptr) *clamped = std::fabs(cx - x) > 0.5f || std::fabs(cy - y0) > size * 0.13f;
    Mark m;
    m.x0 = cx - size * 0.5f;
    m.x1 = cx + size * 0.5f;
    m.y0 = cy;
    m.y1 = cy + size;
    m.tint = kMarkTint;
    if (m.x0 < view.x || m.x1 > view.x + view.w || m.y0 < view.y || m.y1 > view.y + view.h) return std::nullopt;
    return m;
}

// (fix round 3) Rounds fx1 / fx2r: the point over her target (a sign 2.8 m off, its feet + 1.6) was above the top of
// her part while her camera eased in its framing, so the arrow sat at the top edge (25 of 120 frames, still d-2),
// and the soldier's at a side edge while her camera had not come round. Here the tip is tried at heights from
// `aim.height` down to kLowest over the target's feet, in kStep steps; the first at which the whole arrow is inside
// her part is taken (so it is drawn over the target, a little lower over a tall one when her camera is close).
// Only when none fits (the target itself is outside her part: a side, or behind her camera's swing) is the arrow put
// at the edge as PlaceMarkIn does. `lowered` (out): the metres it came down from `aim.height`.
inline constexpr float kAnchorStep = 0.15f;
// A height "fits" when the arrow, without its bob, is inside her part with this share of its size clear of the top
// edge (the edge's own margin, the bob and a little more: an arrow that only just fits would still hug the edge).
// The fit is judged without the bob, so the height never changes with the bob's phase.
inline constexpr float kAnchorRoom = 0.45f;
// (rc2r1-ztarget) `lowest`: the lowest height tried (kAnchorLowest over the feet; 0 over the game's own lock-on point,
// coop_local_mark_point.h).
inline std::optional<Mark> PlaceMarkOver(const Look& look, const Aim& aim, const Box& view, float fov_deg,
                                         std::uint64_t now_ms, bool* clamped = nullptr, float* lowered = nullptr,
                                         float lowest = kAnchorLowest) {
    if (clamped != nullptr) *clamped = false;
    if (lowered != nullptr) *lowered = 0.0f;
    if (!(view.w > 8.0f) || !(view.h > 8.0f) || !std::isfinite(aim.height) || !std::isfinite(lowest)) return std::nullopt;
    const float top = std::max(aim.height, lowest);
    for (float h = top; h >= lowest - 1.0e-4f; h -= kAnchorStep) {
        Aim at = aim;
        at.height = h;
        bool moved = true;
        const std::optional<Mark> still = PlaceMarkIn(look, at, view, fov_deg, 0, &moved);   // (t 0: no bob)
        if (!still) return std::nullopt;   // (no view, or behind her camera: so at every height)
        if (!moved && still->y0 >= view.y + (still->y1 - still->y0) * kAnchorRoom) {
            if (lowered != nullptr) *lowered = top - h;
            return PlaceMarkIn(look, at, view, fov_deg, now_ms, clamped);
        }
    }
    return PlaceMarkIn(look, aim, view, fov_deg, now_ms, clamped);
}

// (rc2r1-ztarget, B101) The aim the marker is placed by: the arrow's tip `anchor.height` over `anchor.base` (the game's
// own lock-on point of the target, coop_local_mark_point.h, or the old height over its feet). Her camera keeps `aim`.
inline Aim MarkAim(const Aim& aim, const CoopLocalMarkPoint::Anchor& anchor) {
    return Aim{aim.id, anchor.base, anchor.height};
}

// The draw thread: player `player`'s marker now for her view, or none. `clamped` (out): it sits at an edge of her
// part because her target is outside it. `from` (out, rc2r1-ztarget): her target and what the arrow was put over.
struct From {
    std::uint64_t id = 0;
    CoopLocalMarkPoint::Anchor anchor;
};
inline std::optional<Mark> MarkNow(int player, const Box& view, bool* clamped = nullptr, From* from = nullptr) {
    if (clamped != nullptr) *clamped = false;
    if (from != nullptr) *from = From{};
    const Switches& sw = TheSwitches();
    if (CoopLocalFairy::TheSwitches().on && view.h > 8.0f) TheBoard().SetShape(player, static_cast<double>(view.w) / view.h);
    if (!sw.mark) return std::nullopt;
    const std::uint64_t now = NowMs();
    std::optional<CoopLocalAttention::Target> attn;
    const std::optional<Aim> aim = ActiveAim(player, now, &attn);
    const std::optional<Look> look = TheBoard().LookOf(player, now);
    if (!aim || !look) return std::nullopt;
    // (rc2r1-ztarget) Over the game's own lock-on point of her target when it has one (LICHII_COOP_LOCAL_FAIRY_MARK_POINT=0:
    // the old height by kind, as RC2.1; then the anchor is the aim itself and every line below is as before).
    std::optional<CoopLocalMarkPoint::Board::Entry> pt;
    if (attn && attn->cursor_pos) {
        pt = CoopLocalMarkPoint::Board::Entry{attn->cursor_pos, attn->feet, CoopLocalMarkPoint::Why::ok, now};
    } else if (CoopLocalMarkPoint::TheSwitches().on) {
        pt = CoopLocalMarkPoint::TheBoard().Of(aim->id, now);
    }
    const CoopLocalMarkPoint::Anchor anchor = CoopLocalMarkPoint::AnchorOf(pt, aim->at, aim->height, kAnchorLowest);
    if (from != nullptr) *from = From{aim->id, anchor};
    const Aim at = MarkAim(*aim, anchor);
    if (!sw.clamp) return PlaceMark(*look, at, view, sw.fov_deg, now);
    if (sw.anchor) return PlaceMarkOver(*look, at, view, sw.fov_deg, now, clamped, nullptr, anchor.lowest);
    return PlaceMarkIn(*look, at, view, sw.fov_deg, now, clamped);
}

// Pre-lock hover arrow (State 0/1, matching P1's Idle Cursor_LockOn) or locked next-target switch
// preview arrow (State 2/3 with >= 2 targets, matching P1's Cursor_NextLockOnTarget). Always drawn
// strictly inside player 2's view (never clamped to edges, never crosses into P1's half).
inline constexpr std::uint32_t kHoverMarkTint = 0xD828DCFFu;
inline constexpr std::uint32_t kNextMarkTint = 0x9928DCFFu;

inline std::optional<Mark> PlacePreviewMark(const Look& look, const CoopLocalAttention::Target& target,
                                            const Box& view, float fov_deg, std::uint64_t now_ms, bool is_next) {
    Aim aim = AimOfAttention(target);
    float lowest = kAnchorLowest;
    if (target.cursor_pos) {
        aim.at = *target.cursor_pos;
        aim.height = CoopLocalMarkPoint::TheSwitches().lift;
        lowest = 0.0f;
    } else if (CoopLocalMarkPoint::Sane(target.attn_pos, target.feet) &&
               std::fabs(target.attn_pos[1] - target.feet[1]) > 0.05f) {
        aim.at = target.attn_pos;
        aim.height = 0.25f;
        lowest = 0.0f;
    }
    const auto fit = [&](const Aim& a) -> std::optional<Mark> {
        auto m = PlaceMark(look, a, view, fov_deg, now_ms);
        if (!m) return std::nullopt;
        // Scale slightly smaller around the arrow's tip so active lock-on clearly stands out.
        const float scale = is_next ? 0.65f : 0.78f;
        const float cx = (m->x0 + m->x1) * 0.5f;
        const float tip_y = m->y0 + (m->y1 - m->y0) * kTipY;
        const float sz = (m->x1 - m->x0) * scale;
        m->x0 = cx - sz * 0.5f;
        m->x1 = cx + sz * 0.5f;
        m->y0 = tip_y - sz * kTipY;
        m->y1 = m->y0 + sz;
        m->tint = is_next ? kNextMarkTint : kHoverMarkTint;
        if (m->x0 < view.x || m->x1 > view.x + view.w || m->y0 < view.y || m->y1 > view.y + view.h) return std::nullopt;
        return m;
    };
    if (auto m = fit(aim)) return m;
    // Close or tall targets inside P2's horizontal view: gently step down toward the target body so the hover arrow
    // stays visible over the target (matching PlaceMarkOver, without edge-clamping off-screen targets).
    const float top = std::max(aim.height, lowest);
    for (float h = top - kAnchorStep; h >= lowest - 1.0e-4f; h -= kAnchorStep) {
        Aim lowered = aim;
        lowered.height = h;
        if (auto m = fit(lowered)) return m;
    }
    return std::nullopt;
}

inline std::optional<Mark> PreviewMarkNow(int player, const Box& view, bool* is_next_out = nullptr) {
    if (is_next_out != nullptr) *is_next_out = false;
    const Switches& sw = TheSwitches();
    const auto& asw = CoopLocalAttention::TheSwitches();
    if (!sw.mark || !asw.on) return std::nullopt;
    const std::uint64_t now = NowMs();
    const auto snap = CoopLocalAttention::TheBoard().Get(player, now);
    const auto look = TheBoard().LookOf(player, now);
    if (!snap || !look) return std::nullopt;
    if (snap->locked) {
        if (!asw.next || !snap->next) return std::nullopt;
        if (is_next_out != nullptr) *is_next_out = true;
        return PlacePreviewMark(*look, *snap->next, view, sw.fov_deg, now, true);
    }
    if (!asw.hover || !snap->hover) return std::nullopt;
    return PlacePreviewMark(*look, *snap->hover, view, sw.fov_deg, now, false);
}

// (fix round 2) Player `player`'s own camera now, for her fairy's rules (the pilot's Sense).
inline std::optional<CoopLocalFairySense::View> ViewNow(int player) {
    return TheBoard().ViewOf(player, NowMs(), TheSwitches().fov_deg);
}

}  // namespace CoopLocalFairyAim
