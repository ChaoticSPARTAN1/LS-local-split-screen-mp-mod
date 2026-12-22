// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, phase 3b (PLAN-local-splitscreen.md, "Phase 3b design"): the module's own parts of player 2's view.
// Plain math, tested without a game:
// - FollowCam: player 2's camera until the native one (phase 4): behind and above player 2, turned by player 2's
//   right stick, recentred behind player 2 on ZL, following its walking direction when the stick rests.
// - TurnFor: how far player 2's walking stick turns so "up" is "away from player 2's camera" (CoopLocalPad SetTurn).
// - HudFit: the orthographic HUD's projection squeezed into one view (patch 0024-style site on the HUD's canvas set-up,
//   main+0x774368, the same place nx2/oot_wide.py squeezes it for ultrawide).
// - Picture: which upscaler draws the split picture (ChaoticSPARTAN1: FSR 4 from the start, "smooth" as an option).
// The game's axes: y up, metres (hos_coop_view.h), yaw 0 looking down -z [guess: checked against the game camera in
// the phase-3b run].
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>   // (rc2-b022: HudCanvases::SeenOf)
#include <string_view>
#include <vector>

#include "coop_local_layout.h"

namespace CoopLocalSplit {

using Vec3 = std::array<double, 3>;
inline constexpr double kPi = 3.14159265358979323846;

struct CamParams {
    double distance = 3.5;          // metres behind the target (child; P1 PlayerCamera Normal_Child = 3.5 m)
    double distance_adult = 4.0;    // metres behind an adult target (P1 PlayerCamera Normal = 4.0 m; <=0 uses distance)
    double height = 1.1;            // the target above the Link's feet (child)
    double height_adult = 1.5;      // the target above the Link's feet (adult)
    double pitch0 = 10.0 * kPi / 180.0;       // child rest pitch (P1 PlayerCamera Normal_Child Lat = 10 deg)
    double pitch0_adult = 5.0 * kPi / 180.0;  // adult rest pitch (P1 PlayerCamera Normal Lat = 5 deg; <0 uses pitch0)
    double pitch_min = -80.0 * kPi / 180.0, pitch_max = 85.0 * kPi / 180.0;   // P1-parity vertical ROM
    double radius_min_up = 1.1;     // P1 RadiusMin when looking steeply up (prevents ground clip without clear lock)
    double lift_up_child = 0.75;    // P1 OffsetYExtraOnLookUp (child)
    double lift_up_adult = 0.89;    // P1 OffsetYExtraOnLookUp (adult)
    double yaw_rate = 2.8;          // rad/s at full right stick (matches P1 lat/lng ratio ~1.75)
    double pitch_rate = 1.6;
    double follow_rate = 1.2;       // rad/s the camera swings behind a walking Link after the stick rested `rest_s`
    double rest_s = 1.0;
    double recentre_s = 0.15;       // ZL: behind the Link in this long
    double spring_s = 0.15;         // the target's smoothing (critically damped)
    double dead = 0.08;             // radial stick dead zone (pad_sdl.c already applies radial deadzone)
    double clear = 0.0;             // optional eye clearance floor over feet (metres; 0: off)
    bool full_rom = true;           // look-up radius pull-in & target lift (LICHII_COOP_LOCAL_CAM2_FULL_ROM=0: off)
    bool invert_y = false;          // false: stick UP (+y) looks UP (-pitch), matching P1; true: legacy inverted
};

struct CamIn {
    Vec3 feet{};                // player 2's position
    double facing = 0.0;        // player 2's yaw (from its rotation at actor+0x328)
    bool moving = false;        // its position changed this frame (walking)
    double heading = 0.0;       // its walking direction's yaw while moving
    float stick_x = 0.0f, stick_y = 0.0f;   // its right stick (-1..1, y up)
    bool has_left_stick = false;            // true when left stick axes are supplied (gates auto-center to active lateral steering)
    float left_x = 0.0f, left_y = 0.0f;     // its left stick (-1..1, y up)
    bool recentre = false;      // ZL pressed this frame (and not locked on), or lock/hold yaw drive
    bool recentre_pitch = false; // also ease pitch back toward rest pitch0 during ZL recentre
    bool locked = false;        // Z-locked or aim-held: yaw driven by recentre, stick Y still adjusts pitch
    bool adult = false;
    double speed_scale = 1.0;   // Longshot camera_speed / 100.0
    bool auto_center = true;    // false when Longshot disable_camera_centering is enabled
};

struct CamOut {
    Vec3 eye{}, target{};
    double yaw = 0.0;           // the camera's yaw (for TurnFor)
};

inline double Wrap(double a) {
    while (a > kPi) a -= 2 * kPi;
    while (a < -kPi) a += 2 * kPi;
    return a;
}
inline double Toward(double from, double to, double step) {
    const double d = Wrap(to - from);
    return Wrap(from + std::clamp(d, -step, step));
}
inline double DampAxis(double x, double goal, double& vel, double smooth_s, double dt) {
    if (!(dt > 0.0)) return x;
    const double w = 2.0 / std::max(smooth_s, 1e-3);
    const double k = w * dt;
    const double e = 1.0 / (1.0 + k + 0.48 * k * k + 0.235 * k * k * k);
    const double change = x - goal;
    const double temp = (vel + w * change) * dt;
    vel = (vel - w * temp) * e;
    double out = goal + (change + temp) * e;
    if ((goal - x > 0.0) == (out > goal) && out != goal) out = goal, vel = 0.0;
    return out;
}

class FollowCam {
public:
    explicit FollowCam(CamParams p = {}) : p_(p), pitch_(p.pitch0) {}

    CamOut Step(double dt, const CamIn& in) {
        dt = std::clamp(std::isfinite(dt) ? dt : 0.0, 0.0, 0.1);
        const double rest_pitch = (in.adult && p_.pitch0_adult >= 0.0) ? p_.pitch0_adult : p_.pitch0;
        const Vec3 want{in.feet[0], in.feet[1] + (in.adult ? p_.height_adult : p_.height), in.feet[2]};
        if (!started_) {
            target_ = want;
            vel_ = {};
            yaw_ = in.facing;
            pitch_ = std::clamp(rest_pitch, p_.pitch_min, p_.pitch_max);
            started_ = true;
        }
        // Smooth radial deadzone with rescaling and gentle curve (fine control near center, full speed at edge).
        double sx = 0.0, sy = 0.0;
        const double mag = std::hypot(static_cast<double>(in.stick_x), static_cast<double>(in.stick_y));
        const bool stick = std::isfinite(mag) && mag > p_.dead;
        if (stick) {
            const double norm = std::min(1.0, (mag - p_.dead) / std::max(1.0 - p_.dead, 1e-6));
            const double curved = std::pow(norm, 1.35);
            sx = (static_cast<double>(in.stick_x) / mag) * curved;
            sy = (static_cast<double>(in.stick_y) / mag) * curved;
        }
        const double spd = std::clamp(std::isfinite(in.speed_scale) ? in.speed_scale : 1.0, 0.1, 4.0);
        const double y_sign = p_.invert_y ? 1.0 : -1.0;   // stick UP (+y) decreases pitch -> camera looks UP (matches P1)
        rest_ = stick ? 0.0 : rest_ + dt;
        if (in.recentre) {
            recentre_left_ = p_.recentre_s;
            recentre_to_ = in.facing;
            recentre_pitch_ = in.recentre_pitch;
        }
        // Manual right-stick input immediately cancels a plain ZL recentre (never fights the player).
        if (stick && !in.locked && !in.recentre && recentre_left_ > 0.0) {
            recentre_left_ = 0.0;
            recentre_pitch_ = false;
        }
        if (recentre_left_ > 0.0) {
            const double frac = std::min(1.0, dt / recentre_left_);
            const double step = std::fabs(Wrap(recentre_to_ - yaw_)) * frac;
            yaw_ = Toward(yaw_, recentre_to_, step + 1e-9);
            if (recentre_pitch_) {
                const double p_step = std::fabs(rest_pitch - pitch_) * frac;
                pitch_ = pitch_ + std::clamp(rest_pitch - pitch_, -p_step, p_step);
            }
            recentre_left_ = std::max(0.0, recentre_left_ - dt);
            if (recentre_left_ <= 0.0) recentre_pitch_ = false;
            // While Z-locked, still allow right-stick Y to pitch up/down (e.g. tall or flying targets).
            if (in.locked && stick && std::fabs(sy) > 0.0) {
                pitch_ = std::clamp(pitch_ + y_sign * sy * p_.pitch_rate * spd * dt, p_.pitch_min, p_.pitch_max);
            }
        } else if (stick) {
            yaw_ = Wrap(yaw_ - sx * p_.yaw_rate * spd * dt);
            pitch_ = std::clamp(pitch_ + y_sign * sy * p_.pitch_rate * spd * dt, p_.pitch_min, p_.pitch_max);
        } else if (in.moving && in.auto_center && rest_ >= p_.rest_s &&
                   (!in.has_left_stick || std::fabs(static_cast<double>(in.left_x)) > 0.25)) {
            yaw_ = Toward(yaw_, in.heading, p_.follow_rate * dt);
        }
        // Critically damped spring on the target (exact analytic step, stable at any dt).
        for (int i = 0; i < 3; i++) {
            target_[i] = DampAxis(target_[i], want[i], vel_[i], p_.spring_s, dt);
        }
        const double base_dist = (in.adult && p_.distance_adult > 0.0) ? p_.distance_adult : p_.distance;
        // Clamp pitch_ itself against ClearPitch when clear > 0 so there is zero integrator wind-up.
        double dist = base_dist;
        double lift = 0.0;
        if (p_.full_rom && pitch_ < 0.0) {
            const double u = std::clamp(-pitch_ / (80.0 * kPi / 180.0), 0.0, 1.0);
            const double r_min = std::min(base_dist, p_.radius_min_up);
            dist = base_dist - (base_dist - r_min) * std::pow(u, 0.75);
            lift = (in.adult ? p_.lift_up_adult : p_.lift_up_child) * u;
        }
        CamOut out;
        out.target = {target_[0], target_[1] + lift, target_[2]};
        out.yaw = yaw_;
        const double pitch = ClearPitch(pitch_, out.target[1], in.feet[1], dist);
        pitch_ = pitch;
        // At the top of a free look the shortened orbit previously ran from
        // inside the child's neck through her face. Slide the whole sightline
        // to her shoulder as the view gets steep, keeping its pitch and yaw.
        if (p_.full_rom && !in.locked && pitch < -55.0 * kPi / 180.0) {
            const double u = std::clamp((-pitch * 180.0 / kPi - 55.0) / 25.0, 0.0, 1.0);
            const double shoulder = (in.adult ? 0.55 : 0.48) * u * u * (3.0 - 2.0 * u);
            out.target[0] += std::cos(yaw_) * shoulder;
            out.target[2] -= std::sin(yaw_) * shoulder;
        }
        const double h = std::cos(pitch) * dist;
        // (yaw 0 looks down -z: the eye sits at +z behind the target)
        out.eye = {out.target[0] + std::sin(yaw_) * h, out.target[1] + std::sin(pitch) * dist,
                   out.target[2] + std::cos(yaw_) * h};
        return out;
    }
    void Reset() { started_ = false, pitch_ = p_.pitch0, recentre_left_ = 0.0, recentre_pitch_ = false, rest_ = 0.0; }
    // The pitch that puts the eye `clear` above the feet (never lower than `pitch`, never past pitch_max).
    double ClearPitch(double pitch, double target_y, double feet_y, double dist = -1.0) const {
        const double d = dist > 0.0 ? dist : p_.distance;
        if (!(p_.clear > 0.0) || !(d > 0.0)) return pitch;
        const double need = (feet_y + p_.clear - target_y) / d;
        if (need <= -1.0) return pitch;
        const double p = need >= 1.0 ? p_.pitch_max : std::asin(need);
        return std::clamp(std::max(pitch, p), p_.pitch_min, p_.pitch_max);
    }
    double Yaw() const { return yaw_; }
    double Pitch() const { return pitch_; }

private:
    CamParams p_;
    bool started_ = false;
    Vec3 target_{}, vel_{};
    double yaw_ = 0.0, pitch_ = 0.0, rest_ = 0.0, recentre_left_ = 0.0, recentre_to_ = 0.0;
    bool recentre_pitch_ = false;
};

// The camera's yaw from its eye and target (hos_coop_view's eye/target, or the game camera's view+96 / view+120).
inline double YawOf(const Vec3& eye, const Vec3& target) { return std::atan2(eye[0] - target[0], eye[2] - target[2]); }

// How far player 2's walking stick turns (CoopLocalPad::Router::SetTurn): the Link's own code makes the stick relative
// to the game camera (player 1's); turned by this, it is relative to player 2's camera. `sign` is +1 or -1, settled in
// the phase-3b run (LICHII_COOP_LOCAL_TURN_SIGN): which way the game measures yaw is not known yet.
inline float TurnFor(double p2_cam_yaw, double game_cam_yaw, int sign = 1) {
    return static_cast<float>(sign * Wrap(p2_cam_yaw - game_cam_yaw));
}

// The HUD's orthographic projection into one view: clip x' = sx * x + tx, y' = sy * y + ty, for a view rect inside the
// whole picture (pixels, y down). The whole picture: sx = sy = 1, tx = ty = 0. Applied by scaling the projection's first
// two rows and adding the offsets to their translation column.
struct Fit {
    double sx = 1, sy = 1, tx = 0, ty = 0;
};
inline Fit HudFit(const CoopLocalLayout::Rect& view, int whole_w, int whole_h) {
    Fit f;
    if (whole_w <= 0 || whole_h <= 0 || view.w <= 0 || view.h <= 0) return f;
    f.sx = static_cast<double>(view.w) / whole_w;
    f.sy = static_cast<double>(view.h) / whole_h;
    const double cx = (view.x + view.w * 0.5) / whole_w * 2.0 - 1.0;   // the view's centre in clip space
    const double cy = 1.0 - (view.y + view.h * 0.5) / whole_h * 2.0;   // (clip y up)
    f.tx = cx, f.ty = cy;
    return f;
}

// The HUD canvas's projection rows (patch 0024's HUD site, after `ldp q1, q4, [x2]` at main+0x774368, after
// nx2/oot_wide.py's own edit there): row 0 and row 1 of the UI's orthographic projection. Only the game's full-screen UI
// projection (m11 = 2 / 2160, the 3840x2160 grid oot_wide checks; m00 may be squeezed by oot_wide) on a canvas that is
// not one of the screens that keep the whole picture (oot_wide's KEEP_VTABLES: the item wheel's and the pause / system
// menus' backgrounds, the fades) is fitted.
inline constexpr std::array<std::uint64_t, 4> kKeepCanvases = {0x80020000 + 0x4bed098, 0x80020000 + 0x4be4fb0,
                                                               0x80020000 + 0x4be61c8, 0x80020000 + 0x4be7b30};
inline bool IsHudProjection(const float r1[4]) { return r1[1] == 2.0f / 2160.0f; }
inline bool KeepsWhole(std::uint64_t canvas_vtable) {
    return std::find(kKeepCanvases.begin(), kKeepCanvases.end(), canvas_vtable) != kKeepCanvases.end();
}
// Row 0 and row 1 into the view: x' = sx * x + tx (the translation in each row's 4th column; w = 1 [guess: the run
// shows whether the canvas's other matrix keeps w at 1]).
inline void ApplyFit(float r0[4], float r1[4], const Fit& f) {
    for (int k = 0; k < 4; k++) {
        r0[k] = static_cast<float>(r0[k] * f.sx);
        r1[k] = static_cast<float>(r1[k] * f.sy);
    }
    r0[3] = static_cast<float>(r0[3] + f.tx);
    r1[3] = static_cast<float>(r1[3] + f.ty);
}

// ---- A view in its part of the picture (patch 0026, PLAN "Game-side split") ----------------------------------------
// Two halves of one change, so each half is framed as a picture of its own shape, not a crop:
// - the CPU's projection (the camera's ratio, copied into the projection at main+0x4c5334, which culling also reads)
//   takes the view's own shape: ratio = the game's ratio * fw / fh;
// - the GPU's copy of the projection (the uniform-buffer fill main+0x6bc520, beside Longshot's jitter) is squeezed
//   into the view's rect: clip x' = fw * x + cx * w, y' = fh * y + cy * w. With a perspective projection's w row
//   (0, 0, -1, 0) that is row 0 times fw, minus cx in its third column (and row 1 the same with fh, cy).
// Side by side this equals the shifted crop of the first stills; stacked it keeps the whole height of the frame (the
// crop cut the Links at the seam), with the wider sides culled correctly because the CPU's ratio is the view's.
struct ViewXform {
    bool on = false;
    float fw = 1, fh = 1, cx = 0, cy = 0;   // the view's size (fractions) and centre (clip space, y up)
    float ratio_scale = 1;                  // the CPU projection's ratio is the game's times this (fw / fh)
};
inline ViewXform XformFor(const CoopLocalLayout::Rect& r, int whole_w, int whole_h) {
    ViewXform x;
    if (whole_w <= 0 || whole_h <= 0 || r.w <= 0 || r.h <= 0 || (r.w == whole_w && r.h == whole_h)) return x;
    x.on = true;
    x.fw = static_cast<float>(r.w) / whole_w;
    x.fh = static_cast<float>(r.h) / whole_h;
    x.cx = static_cast<float>((r.x + r.w * 0.5) / whole_w * 2.0 - 1.0);
    x.cy = static_cast<float>(1.0 - (r.y + r.h * 0.5) / whole_h * 2.0);
    x.ratio_scale = x.fw / x.fh;
    return x;
}
// A perspective projection's w row, as the GPU gets it.
inline bool PerspectiveW(const float r3[4]) {
    return r3[0] == 0.0f && r3[1] == 0.0f && r3[2] == -1.0f && r3[3] == 0.0f;
}
// The view's projection rows have the ratio the CPU side gave the world view (P[1][1] / P[0][0]), within 0.1%.
inline bool HasRatio(const float r0[4], const float r1[4], float ratio) {
    if (!(r0[0] > 0.0f) || !(ratio > 0.0f)) return false;
    const float a = r1[1] / r0[0];
    return std::fabs(a - ratio) <= 1e-3f * ratio;
}
inline void ApplyRow(float r[4], float f, float c) {
    for (int k = 0; k < 4; k++) r[k] *= f;
    r[2] -= c;
}

// ---- Split screen by alternate frames (LICHII_COOP_LOCAL_ALT=1, or by default with RX_VK_SPLIT_POC=1, AltFrom; ROUTE-REVIEW-2026-11-16 step 5) --------
// Every other gameplay view build is player 2's camera; ViewRows puts the view whose eye is player 2's into player 2's
// part, the renderer (Longshot POC patch, RX_VK_SPLIT_POC=1) keeps the part the other frame drew. A fallback / proof:
// each part is new every other frame.
// A view's eye from its 3x4 view matrix rows (R | t) as the uniform-buffer fill's view holds them: -R^T t.
inline Vec3 ViewEye(const float m[12]) {
    Vec3 e{};
    for (int i = 0; i < 3; i++) e[i] = -(double(m[i]) * m[3] + double(m[4 + i]) * m[7] + double(m[8 + i]) * m[11]);
    return e;
}
// Two eyes within `within` metres (finite only).
inline bool NearEye(const Vec3& a, const Vec3& b, double within = 0.5) {
    const double dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return std::isfinite(dx + dy + dz) && dx * dx + dy * dy + dz * dz < within * within;
}
// Which gameplay view build is player 2's: every other one while the picture is split and player 2 has a camera; none
// otherwise (player 1's camera on every build: menus, the pause screen, cutscenes). The view-build thread only.
// Whether split screen is by alternate frames, from the environment's words (nullptr: unset). LICHII_COOP_LOCAL_ALT=1
// or 0 says it outright. Unset, it is on when the renderer's keep is asked for (RX_VK_SPLIT_POC=1: the Longshot POC
// renderer keeps the part the other frame drew, the only split that shows both players today), so local co-op turned
// on from the Multiplayer tab splits with no module switch; off with the research views (LICHII_COOP_LOCAL_LAYER=1, or
// the exe's HOS_COOP_SPLIT_VIEWS), which bring their own second view. Without the POC renderer it stays off: alternate
// frames with no keep would show each half only every other frame.
enum class AltWhy { off_unset, on_switch, off_switch, on_renderer, off_research };
inline AltWhy AltFrom(const char* alt, const char* poc, const char* layer, const char* split_views) {
    const auto is = [](const char* v, const char* w) { return v != nullptr && std::string_view(v) == w; };
    if (is(alt, "1") || is(alt, "on")) return AltWhy::on_switch;
    if (is(alt, "0") || is(alt, "off")) return AltWhy::off_switch;
    if (!is(poc, "1")) return AltWhy::off_unset;
    if (is(layer, "1") || (split_views != nullptr && *split_views != '\0' && !is(split_views, "0"))) return AltWhy::off_research;
    return AltWhy::on_renderer;
}
inline bool AltOn(AltWhy w) { return w == AltWhy::on_switch || w == AltWhy::on_renderer; }
inline const char* AltText(AltWhy w) {
    switch (w) {
    case AltWhy::on_switch: return "on (LICHII_COOP_LOCAL_ALT=1)";
    case AltWhy::off_switch: return "off (LICHII_COOP_LOCAL_ALT=0)";
    case AltWhy::on_renderer: return "on (the POC renderer's keep, RX_VK_SPLIT_POC=1)";
    case AltWhy::off_research: return "off (the research views: LICHII_COOP_LOCAL_LAYER / HOS_COOP_SPLIT_VIEWS)";
    default: return "off (no POC renderer keep: RX_VK_SPLIT_POC unset)";
    }
}
class AltParity {
public:
    bool Next(bool split_with_p2) {
        if (!split_with_p2) return odd_ = false;
        odd_ = !odd_;
        return odd_;
    }

private:
    bool odd_ = false;
};

// Menus and the pause screen stay full screen: a canvas of the screens that keep the whole picture (kKeepCanvases:
// the item wheel's and the pause / system menus' backgrounds, the fades) was drawn this frame or the one before.
// Canvas calls come on the canvas's thread (patch 0024's HUD site), the frame count from the calc thread.
class MenuWatch {
public:
    void Canvas(std::uint64_t vtable, std::uint64_t frame) {
        if (KeepsWhole(vtable)) last_.store(frame + 1, std::memory_order_relaxed);
    }
    bool Open(std::uint64_t frame) const {
        const std::uint64_t l = last_.load(std::memory_order_relaxed);
        return l != 0 && l + 2 >= frame + 1;
    }

private:
    std::atomic<std::uint64_t> last_{0};   // (frame + 1 of the last keep-whole canvas; 0 never)
};

// ---- The HUD's stored matrices (round M8, rc.4) --------------------------------------------------------------------
// The HUD site (main+0x774368) is in f_80794330, which the screen's set-up (f_80793b90, its virtual Init, x0 =
// screen + 0x1b8) calls once per screen: it multiplies the layout's projection (x2) by its view (x1) and stores the
// product M twice, column by column (float [j * 4 + i] = M[i][j]): at canvas + 8, and at canvas + 72 with row 1
// negated (a y-flipped copy). Every frame's draw then uses the stored matrices; the site does not run again (round
// M7b: 0 calls in 10 s of play with the HUD on screen). So fitting the rows at the site only fits a screen set up while
// the picture was already split: player 1's HUD was never fitted. Instead the site only notes each HUD canvas (the
// full-screen UI projection, not a keep-whole screen), and the calc thread writes the fitted (or the original) matrices
// into the noted canvases each frame. A canvas is written only while the screen's vtable is still the one noted and
// the stored matrices are the original or what was last written (a freed or set-up-again screen is left alone).
// The other calls of f_80794330 (f_81540c80, every frame: small canvases, m11 = 2 / 112 or 2 / 256) are not HUD rows.
inline constexpr std::uint64_t kCanvasScreen = 0x1b8;   // the screen's vtable this far before the canvas
inline constexpr std::uint64_t kCanvasMtx = 8;          // M, then its y-flipped copy at kCanvasMtx + 64
inline constexpr int kCanvasFloats = 32;
using CanvasMtx = std::array<float, kCanvasFloats>;
// The fit on the stored product (column-major M, then the copy): row 0 = sx * row 0 + tx * row 3, row 1 = sy * row 1
// + ty * row 3 (the projection's rows fitted, with its row 3 (0, 0, 0, 1)); in the copy, whose row 1 is -M's,
// row 1 = sy * row 1 - ty * row 3. `flip`: 1 the copy's row 1 is -M's (checked when noted), 0 the copy is left as it is.
inline CanvasMtx FitStored(const CanvasMtx& m, const Fit& f, int flip) {
    CanvasMtx o = m;
    if (f.sx == 1 && f.sy == 1 && f.tx == 0 && f.ty == 0) return o;   // (the whole picture: the original's own bits)
    for (int j = 0; j < 4; j++) {
        o[j * 4 + 0] = static_cast<float>(f.sx * m[j * 4 + 0] + f.tx * m[j * 4 + 3]);
        o[j * 4 + 1] = static_cast<float>(f.sy * m[j * 4 + 1] + f.ty * m[j * 4 + 3]);
        if (flip == 1) {
            o[16 + j * 4 + 0] = static_cast<float>(f.sx * m[16 + j * 4 + 0] + f.tx * m[16 + j * 4 + 3]);
            o[16 + j * 4 + 1] = static_cast<float>(f.sy * m[16 + j * 4 + 1] - f.ty * m[16 + j * 4 + 3]);
        }
    }
    return o;
}
// The copy is M with row 1 negated (1), or not that shape (0: left alone).
inline int FlipOf(const CanvasMtx& m) {
    for (int j = 0; j < 4; j++) {
        const int k = j * 4;
        if (m[16 + k + 0] != m[k + 0] || m[16 + k + 1] != -m[k + 1] || m[16 + k + 2] != m[k + 2] || m[16 + k + 3] != m[k + 3])
            return 0;
    }
    return 1;
}
inline bool SameBits(const CanvasMtx& a, const CanvasMtx& b) {
    return std::memcmp(a.data(), b.data(), sizeof(float) * kCanvasFloats) == 0;
}
// An affine 2D product: M's row 3 is (0, 0, 0, 1).
inline bool Affine(const CanvasMtx& m) { return m[3] == 0.0f && m[7] == 0.0f && m[11] == 0.0f && m[15] == 1.0f; }

class HudCanvases {
public:
    using Read = std::function<bool(std::uint64_t, void*, std::size_t)>;
    using Write = std::function<bool(std::uint64_t, const void*, std::size_t)>;
    static constexpr std::size_t kMost = 48;
    static constexpr std::uint64_t kSettleFrames = 2;   // (the site runs before the store: the original is read later)

    // The canvas's thread (the HUD site): a HUD canvas set up (again). True when it is new.
    bool Note(std::uint64_t canvas, std::uint64_t vtable, std::uint64_t frame) {
        std::lock_guard lk(mu_);
        for (Entry& e : list_)
            if (e.canvas == canvas) {
                e.vtable = vtable, e.have = false, e.noted = frame;
                return false;
            }
        if (list_.size() >= kMost) return false;
        Entry e;
        e.canvas = canvas, e.vtable = vtable, e.noted = frame;
        list_.push_back(e);
        noted_++;
        return true;
    }
    // The calc thread, each frame: every noted canvas's matrices to the fit (on) or back to the original (off).
    // Returns how many canvases were written.
    int Step(bool on, const Fit& f, std::uint64_t frame, const Read& read, const Write& write) {
        return Step(on, [&f](std::uint64_t) { return f; }, frame, read, write);
    }
    // (hudfit) The same with each screen's own fit, by its vtable (coop_local_hud_anchor.h).
    int Step(bool on, const std::function<Fit(std::uint64_t)>& fit_of, std::uint64_t frame, const Read& read,
             const Write& write) {
        std::lock_guard lk(mu_);
        if (!read || !write) return 0;
        int wrote = 0;
        for (std::size_t i = 0; i < list_.size();) {
            Entry& e = list_[i];
            std::uint64_t vt = 0;
            if (e.canvas < kCanvasScreen || !read(e.canvas - kCanvasScreen, &vt, 8) || vt != e.vtable) {
                list_.erase(list_.begin() + static_cast<std::ptrdiff_t>(i));   // (gone, or another object now)
                dropped_++;
                continue;
            }
            i++;
            CanvasMtx cur{};
            if (!read(e.canvas + kCanvasMtx, cur.data(), sizeof cur)) continue;
            if (!e.have) {
                if (frame < e.noted + kSettleFrames) continue;
                e.orig = cur, e.last = cur, e.flip = FlipOf(cur), e.have = true;
            }
            if (!SameBits(cur, e.orig) && !SameBits(cur, e.last)) {
                // (set up again without the site seeing it: its matrices are the original now, when they look like one)
                if (!Affine(cur)) continue;
                e.orig = cur, e.last = cur, e.flip = FlipOf(cur);
            }
            if (!Affine(e.orig)) continue;   // (not an affine 2D product: left alone)
            fitting_ = e.canvas, fitting_orig_ = &e.orig;   // (rc2hud-16: for fit_of, Fitting())
            const CanvasMtx want = on ? FitStored(e.orig, fit_of(e.vtable), e.flip) : e.orig;
            fitting_ = 0, fitting_orig_ = nullptr;
            if (SameBits(cur, want)) continue;
            if (write(e.canvas + kCanvasMtx, want.data(), sizeof want)) e.last = want, wrote++;
        }
        return wrote;
    }
    std::size_t Size() const {
        std::lock_guard lk(mu_);
        return list_.size();
    }
    // (rc2-auto-7) The first noted canvas of a screen with this vtable (0: none).
    std::uint64_t CanvasOf(std::uint64_t vtable) const {
        std::lock_guard lk(mu_);
        for (const Entry& e : list_)
            if (e.vtable == vtable) return e.canvas;
        return 0;
    }
    // (rc2-auto-7) That canvas holds the fit `f` now (read back; false: none, not set up, or another matrix).
    bool Holds(std::uint64_t vtable, const Fit& f, const Read& read) const {
        std::lock_guard lk(mu_);
        if (!read) return false;
        for (const Entry& e : list_) {
            if (e.vtable != vtable) continue;
            CanvasMtx cur{};
            if (!e.have || !Affine(e.orig) || !read(e.canvas + kCanvasMtx, cur.data(), sizeof cur)) return false;
            return SameBits(cur, FitStored(e.orig, f, e.flip));
        }
        return false;
    }
    // (rc2-b022 probe, coop_local_p1map_probe.h) A screen's noted canvas: whether its original is read and whether
    // what was last written is a fit, not the original. None: that screen's canvas is not noted (or was dropped).
    struct Seen {
        std::uint64_t canvas = 0;
        bool have = false, fitted = false;
    };
    std::optional<Seen> SeenOf(std::uint64_t vtable) const {
        std::lock_guard lk(mu_);
        for (const Entry& e : list_)
            if (e.vtable == vtable) return Seen{e.canvas, e.have, e.have && !SameBits(e.last, e.orig)};
        return std::nullopt;
    }
    // (research: canvases noted and dropped since the start)
    std::array<std::uint64_t, 2> Counts() const {
        std::lock_guard lk(mu_);
        return {noted_, dropped_};
    }
    // (rc2hud-16, coop_local_lockon.h) Only from inside Step's fit_of, on its thread: the canvas being fitted and its
    // own stored product (0 / nullptr anywhere else). No lock: Step holds it.
    std::uint64_t Fitting() const { return fitting_; }
    const CanvasMtx* FittingOrig() const { return fitting_orig_; }

private:
    struct Entry {
        std::uint64_t canvas = 0, vtable = 0, noted = 0;
        bool have = false;
        int flip = 0;
        CanvasMtx orig{}, last{};
    };
    mutable std::mutex mu_;
    std::vector<Entry> list_;
    std::uint64_t noted_ = 0, dropped_ = 0;
    std::uint64_t fitting_ = 0;
    const CanvasMtx* fitting_orig_ = nullptr;
};

// Plus or minus (Switch NpadButton bits 10 and 11) pressed: the pause screen or the map is about to open (round M8:
// the world froze before the moments saw it, so the pause screen's backdrop kept player 2's half). Rising edges only.
inline constexpr std::uint64_t kMenuButtons = (1ull << 10) | (1ull << 11);
inline bool MenuPressed(std::uint64_t now, std::uint64_t before) { return ((now & ~before) & kMenuButtons) != 0; }
// How long a press keeps the picture whole on its own (the frozen world takes over once the pause screen is open).
inline constexpr std::int64_t kPressWholeMs = 700;
inline bool PressWhole(std::int64_t now_ms, std::int64_t press_ms) {
    return press_ms > 0 && now_ms >= press_ms && now_ms - press_ms < kPressWholeMs;
}

// The split picture's upscaler (ChaoticSPARTAN1: FSR 4 from the start; "smooth" a menu option).
enum class Picture { Fsr4, Smooth };
enum class Upscaler { Fsr4TwoCameras, GamesOwn, AsChosen };
struct PictureNow {
    Upscaler upscaler = Upscaler::AsChosen;
    int view_scale = 100;   // percent (CoopLocalLayout's view scale)
};
// `split`: two views this frame (no cutscene); `two_cameras`: Longshot's chain takes a camera per view (phase 3b's
// Longshot patch). Without it FSR 4 would smear player 2's half, so the game's own upscaler stands in, and says so.
inline PictureNow PictureFor(Picture want, bool split, bool two_cameras) {
    if (!split) return {Upscaler::AsChosen, 100};
    if (want == Picture::Smooth) return {Upscaler::GamesOwn, 85};
    return two_cameras ? PictureNow{Upscaler::Fsr4TwoCameras, 100} : PictureNow{Upscaler::GamesOwn, 100};
}

}  // namespace CoopLocalSplit
