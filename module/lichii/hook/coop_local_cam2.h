// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's own camera in its own view (PLAN-local-splitscreen.md "P2's own camera").
//
// The second world layer (coop_local_layer.h, LICHII_COOP_LOCAL_LAYER=1) has its own sead::LookAtCamera at
// layer+0x78. Until now the layer research aimed it at the FIRST Link (a fixed spot in front of him), which is why
// the right half followed player 1. Here player 2's FollowCam (coop_local_split.h) frames player 2's Link instead:
// - Driver (the calc thread): player 2's feet, sticks and ZL in, its camera's eye and target out, plus how far to turn
//   its walking stick so "up" walks away from its own camera (CoopLocalPad::Router::SetTurn).
// - Board (any thread): what the calc thread made, for the game's other threads:
//   - hos_coop_view2(view, eye, target) (Hookshot patch 0037: hos_oot_free_view asks it for each non-gameplay
//     LookAtCamera view): player 2's eye and target when `view` is the second layer's camera, else nothing;
//   - hos_coop_local_view_layout(int out[2]) (Longshot patch 0036): {2, 0} while player 2's view is live and the
//     picture is split, so the renderer upscales each view into its own half; else {1, 0}.
// Every part has its own off-switch (Switches), and nothing here runs unless the layer research runs.
// The game's axes: y up, metres; a yaw is the eye's direction from the target, atan2(x, z) (coop_local_split.h).
#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>

#include "coop_local_cam2_floor.h"
#include "coop_local_live.h"
#include "coop_local_split.h"

namespace CoopLocalCam2 {

using Vec3 = CoopLocalSplit::Vec3;

// Off-switches, read once (ChaoticSPARTAN1's batch rule). Unset or anything but "0": on.
struct Switches {
    bool cam = true;      // LICHII_COOP_LOCAL_CAM2=0: the research camera again (in front of the first Link)
    bool view2 = true;    // LICHII_COOP_LOCAL_VIEW2=0: hos_coop_view2 answers nothing (the game frames the view)
    bool layout = true;   // LICHII_COOP_LOCAL_LAYOUT=0: the renderer is told one view (as before)
    bool stick = true;    // LICHII_COOP_LOCAL_CAM2_STICK=0: player 2's right stick and ZL leave its camera alone
    bool turn = true;     // LICHII_COOP_LOCAL_CAM2_TURN=0: player 2's walking stick stays relative to player 1's camera
    int turn_sign = 1;    // LICHII_COOP_LOCAL_TURN_SIGN=-1: the turn the other way
    // (RC3.0.2) Full P1-parity vertical ROM (-80..+85 deg with look-up pull-in & target lift, clear=0, distance 3.5/4.0 m,
    // rest pitch 10/5 deg matching romfs PlayerCamera Normal_Child / Normal). LICHII_COOP_LOCAL_CAM2_FULL_ROM=0 reverts
    // to RC3.0.1's 2.5 m / 18 deg / clear=2.5 m / [-25, +60] deg.
    bool full_rom = true;     // LICHII_COOP_LOCAL_CAM2_FULL_ROM=0: legacy M8b camera
    bool invert_y = false;    // LICHII_COOP_LOCAL_CAM2_INVERT_Y=1: legacy inverted right-stick Y
    bool floor = true;        // LICHII_COOP_LOCAL_CAM2_FLOOR=0: disable walked-terrain floor lift (B079)
    bool settings = true;     // LICHII_COOP_LOCAL_CAM2_SETTINGS=0: ignore Longshot camera_speed / disable_camera_centering
    double distance = 3.5;        // LICHII_COOP_LOCAL_CAM2_DIST=<metres, 1 to 12>
    double distance_adult = 4.0;  // adult default (overridden to distance when _DIST is explicitly set or full_rom=false)
    double pitch_deg = 10.0;      // LICHII_COOP_LOCAL_CAM2_PITCH=<degrees above level at rest, 0 to 45>
    double pitch_deg_adult = 5.0; // adult rest pitch (overridden to pitch_deg when _PITCH is set or full_rom=false)
    double clear = 0.0;           // LICHII_COOP_LOCAL_CAM2_CLEAR=<metres, 0 (off) to 6>
    double height_kid = 1.1;
    double height_adult = 1.5;
    // (polish5) A new start when its Link jumps (a respawn or a void-out that moves the same Link, a teleport): behind it
    // instead of the spring carrying the target across the jump.
    bool restart = true;       // LICHII_COOP_LOCAL_CAM2_RESTART=0: off

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        const auto is = [&](const char* n, const char* w) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, w) == 0;
        };
        Switches s;
        s.cam = !off("LICHII_COOP_LOCAL_CAM2");
        s.view2 = !off("LICHII_COOP_LOCAL_VIEW2");
        s.layout = !off("LICHII_COOP_LOCAL_LAYOUT");
        s.stick = !off("LICHII_COOP_LOCAL_CAM2_STICK");
        s.turn = !off("LICHII_COOP_LOCAL_CAM2_TURN");
        s.restart = !off("LICHII_COOP_LOCAL_CAM2_RESTART");
        s.full_rom = !off("LICHII_COOP_LOCAL_CAM2_FULL_ROM");
        s.invert_y = is("LICHII_COOP_LOCAL_CAM2_INVERT_Y", "1");
        s.floor = !off("LICHII_COOP_LOCAL_CAM2_FLOOR");
        s.settings = !off("LICHII_COOP_LOCAL_CAM2_SETTINGS");
        if (!s.full_rom) {
            s.distance = s.distance_adult = 2.5;
            s.pitch_deg = s.pitch_deg_adult = 18.0;
            s.clear = 2.5;
        }
        if (const char* v = get("LICHII_COOP_LOCAL_TURN_SIGN"); v != nullptr && std::strcmp(v, "-1") == 0) s.turn_sign = -1;
        if (const char* v = get("LICHII_COOP_LOCAL_CAM2_DIST"); v != nullptr) {
            const double d = std::atof(v);
            if (d >= 1.0 && d <= 12.0) s.distance = s.distance_adult = d;
        }
        if (const char* v = get("LICHII_COOP_LOCAL_CAM2_PITCH"); v != nullptr) {
            const double d = std::atof(v);
            if (d >= 0.0 && d <= 45.0) s.pitch_deg = s.pitch_deg_adult = d;
        }
        if (const char* v = get("LICHII_COOP_LOCAL_CAM2_CLEAR"); v != nullptr) {
            const double d = std::atof(v);
            if (d >= 0.0 && d <= 6.0) s.clear = d;
        }
        return s;
    }
};

// Switch NpadButton ZL (bit 8).
inline constexpr std::uint64_t kButtonZl = 1ull << 8;
inline constexpr double kStickMax = 32767.0;
inline constexpr double kMovedPerFrame = 0.005;   // legacy floor (metres)
inline constexpr double kMovedSpeed = 0.15;       // metres/sec: below this the Link stands (dt-scaled)
inline constexpr double kJump = 5.0;              // metres in one step: a respawn or teleport, not a walk (polish5)
inline constexpr double kLockNear = 0.75;         // metres: nearer than this a Z-target does not turn the camera
inline constexpr double kResnap = 20.0 * 3.14159265358979323846 / 180.0;   // (rc2-auto-15, B078) the settle's snap
inline constexpr int kMostResnaps = 3;            // (rc2-auto-15, B078) ... at most this often for one start
inline constexpr float kSettleStick = 0.25f;      // (rc2-auto-15, B078) a right stick past this is its player's own turn
// (fairy fix round 2) Framing a Z-target: the look-at point goes this share of the way to the framed point, In::
// frame_most metres at most, eased in and out in kFrameEaseS.
inline constexpr double kFrameShare = 0.3;
inline constexpr double kFrameEaseS = 0.25;
// Its Link stays in its picture from the knees up: the look-at point never goes so far that the point kFrameKnee of
// its height over its feet is more than this angle off the camera's line (21.5 degrees: just inside the bottom edge
// at the 45 degree angle of view coop_look_view.h measured). With the camera as it is by default (2.5 m off, its eye
// 2.5 m over the feet: 34 degrees down) its feet and a target 6 m off span more than the whole picture, so its feet
// leave the picture while it frames a target, as Link's do under the game's own lock-on camera.
inline constexpr double kFrameFeet = 21.5 * 3.14159265358979323846 / 180.0;
inline constexpr double kFrameKnee = 0.4;
// While it frames a target the camera also looks down no more steeply than this (it comes down behind its Link, at
// the same distance, as the game's own camera does for a lock-on), but its eye never comes lower than the `clear`
// rule holds it over its Link's feet. Round ff1: it looked down so steeply that a target a few metres off was above
// the top of its part.
inline constexpr double kFramePitch = 14.0 * 3.14159265358979323846 / 180.0;
// The eye turned down about `target` to `pitch` at most (mix 0: not at all), not below `floor_y`.
inline Vec3 Lowered(const Vec3& eye, const Vec3& target, double mix, double floor_y) {
    const double dx = eye[0] - target[0], dy = eye[1] - target[1], dz = eye[2] - target[2];
    const double flat = std::hypot(dx, dz), dist = std::sqrt(flat * flat + dy * dy);
    if (!std::isfinite(dist) || !(dist > 1e-6) || !(flat > 1e-6) || !(mix > 0.0)) return eye;
    const double now = std::atan2(dy, flat);
    double want = std::min(now, kFramePitch);
    const double need = (floor_y - target[1]) / dist;   // (the sine of the least pitch that keeps the eye over floor_y)
    if (need > -1.0) want = std::max(want, need >= 1.0 ? now : std::asin(need));
    want = std::min(want, now);
    const double pitch = now + (want - now) * std::min(mix, 1.0);
    const double h = std::cos(pitch) * dist / flat;
    return Vec3{target[0] + dx * h, target[1] + std::sin(pitch) * dist, target[2] + dz * h};
}
// The angle at `eye` between the ways to `a` and to `b`.
inline double AngleAt(const Vec3& eye, const Vec3& a, const Vec3& b) {
    const double ax = a[0] - eye[0], ay = a[1] - eye[1], az = a[2] - eye[2];
    const double bx = b[0] - eye[0], by = b[1] - eye[1], bz = b[2] - eye[2];
    const double la = std::sqrt(ax * ax + ay * ay + az * az), lb = std::sqrt(bx * bx + by * by + bz * bz);
    if (!(la > 1e-9) || !(lb > 1e-9)) return 0.0;
    return std::acos(std::clamp((ax * bx + ay * by + az * bz) / (la * lb), -1.0, 1.0));
}
// The look-at point moved toward `point` (mix 0: not at all, 1: the whole share).
inline Vec3 Framed(const Vec3& target, const Vec3& point, double mix, double most) {
    const double dx = point[0] - target[0], dy = point[1] - target[1], dz = point[2] - target[2];
    const double len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!std::isfinite(len) || !(len > 1e-6) || !(mix > 0.0) || !(most > 0.0)) return target;
    const double k = std::min(kFrameShare, most / len) * std::min(mix, 1.0);
    return Vec3{target[0] + dx * k, target[1] + dy * k, target[2] + dz * k};
}

struct Look {
    Vec3 eye{}, target{};
};

// What the calc thread knows of player 2 this frame.
struct In {
    std::optional<Vec3> feet;           // its Link's place (actor+0x31c); none: not in play
    // (rc2-auto-15, B078, coop_local_cam2_start.h) The camera yaw behind its Link's own facing, when known.
    std::optional<double> own_yaw;
    double settle_s = 0.0;
    // (rc2-auto-15, B079, coop_local_cam2_floor.h) The other player's feet, when known: where he walked is ground too.
    std::optional<Vec3> other;
    bool adult = false;
    std::optional<std::array<std::int32_t, 4>> sticks;   // its pad's sticks (left x, y, right x, y)
    std::uint64_t buttons = 0;
    std::optional<double> game_yaw;     // the game camera's (player 1's) yaw, when known
    // (coop_local_fairy_aim.h) Its own Z-target's place while it has one (a local Saria's fairy flies to it): its
    // camera then swings behind its Link, facing the target. None: as before.
    std::optional<Vec3> lock;
    // (fairy fix round 2) With `lock`: the point over its target that its picture should hold.
    std::optional<Vec3> frame;
    double frame_most = 1.2;
    double dt = 1.0 / 30.0;
    // (rc2ui-aim, coop_local_aim.h) While its Player aims: the yaw its camera is held at.
    std::optional<double> hold_yaw;
    // (RC3.0.2) Longshot settings: camera_speed / 100.0 and !disable_camera_centering.
    double speed_scale = 1.0;
    bool auto_center = true;
};

struct Out {
    std::optional<Look> look;   // none: no camera for player 2 this frame
    float turn = 0.0f;          // radians for SetTurn (0: not turned)
    bool restarted = false;     // (polish5) a new start this frame (a new Link or a jump): drop any pull-in kept
};

// The walking direction's camera yaw: the camera sits behind a Link walking (dx, dz), so it looks along the walk.
inline double HeadingYaw(double dx, double dz) { return std::atan2(-dx, -dz); }

class Driver {
public:
    explicit Driver(Switches s = {}) : s_(s), cam_(Params(s)) {}

    Out Step(const In& in) {
        Out out;
        if (s_.floor) {
            if (in.other) floor_.NoteOther(*in.other);
            else floor_.ResetOther();
        }
        if (!s_.cam || !in.feet) {
            if (started_) cam_.Reset(), started_ = false;
            last_.reset(), heading_.reset();
            frame_.reset(), frame_mix_ = 0.0;
            floor_.Reset();
            return out;
        }
        // (polish5) its Link jumped (a respawn or a void-out of the same Link): start again behind it
        if (s_.restart && started_ && last_ &&
            std::hypot((*in.feet)[0] - (*last_)[0], (*in.feet)[1] - (*last_)[1], (*in.feet)[2] - (*last_)[2]) > kJump)
            cam_.Reset(), started_ = false, last_.reset(), heading_.reset(), frame_.reset(), frame_mix_ = 0.0, floor_.Reset();
        // (rc2-auto-15, B078) Still settling after a start: its Link turned since, and player has not touched camera or walked.
        bool resnap = false;
        if (started_ && in.own_yaw && since_start_ < in.settle_s && !touched_ && !in.lock && start_resnaps_ < kMostResnaps &&
            std::fabs(CoopLocalSplit::Wrap(*in.own_yaw - start_yaw_)) > kResnap)
            cam_.Reset(), started_ = false, resnaps_++, start_resnaps_++, resnap = true;
        out.restarted = !started_;
        CoopLocalSplit::CamIn c;
        c.feet = *in.feet;
        c.adult = in.adult;
        c.speed_scale = s_.settings ? in.speed_scale : 1.0;
        c.auto_center = s_.settings ? in.auto_center : true;
        c.facing = started_ ? cam_.Yaw() : in.own_yaw ? *in.own_yaw : in.game_yaw.value_or(0.0);
        if (!started_) {
            start_yaw_ = c.facing, started_by_own_ = in.own_yaw.has_value();
            if (!resnap) since_start_ = 0.0, touched_ = false, start_resnaps_ = 0;
        }
        const double clamped_dt = std::clamp(std::isfinite(in.dt) ? in.dt : 0.0, 0.0, 0.1);
        if (last_) {
            const double dx = c.feet[0] - (*last_)[0], dz = c.feet[2] - (*last_)[2];
            const double moved_thresh = std::max(0.002, kMovedSpeed * clamped_dt);
            c.moving = std::hypot(dx, dz) > moved_thresh;
            if (c.moving) c.heading = HeadingYaw(dx, dz), heading_ = c.heading;
        }
        last_ = c.feet;
        if (s_.stick && in.sticks) {
            c.has_left_stick = true;
            c.left_x = static_cast<float>((*in.sticks)[0] / kStickMax);
            c.left_y = static_cast<float>((*in.sticks)[1] / kStickMax);
            c.stick_x = static_cast<float>((*in.sticks)[2] / kStickMax);
            c.stick_y = static_cast<float>((*in.sticks)[3] / kStickMax);
            const bool zl = (in.buttons & kButtonZl) != 0;
            c.recentre = zl && !zl_was_;
            zl_was_ = zl;
            // ZL recentre: prefer real actor facing (own_yaw), then last walking heading, then current yaw; also reset pitch.
            if (c.recentre) {
                c.facing = in.own_yaw ? *in.own_yaw : heading_.value_or(cam_.Yaw());
                c.recentre_pitch = true;
            }
        }
        if (in.lock) {
            // Behind its Link, looking at its target; right stick Y still pitches up/down freely.
            const double lx = (*in.lock)[0] - c.feet[0], lz = (*in.lock)[2] - c.feet[2];
            if (std::isfinite(lx + lz) && std::hypot(lx, lz) > kLockNear) {
                c.recentre = true;
                c.locked = true;
                c.recentre_pitch = false;
                c.facing = HeadingYaw(lx, lz);
            }
        }
        if (in.hold_yaw && std::isfinite(*in.hold_yaw)) {
            c.recentre = true;
            c.locked = true;
            c.recentre_pitch = false;
            c.facing = *in.hold_yaw;
        }
        const CoopLocalSplit::CamOut o = cam_.Step(in.dt, c);
        started_ = true;
        out.look = Look{o.eye, o.target};
        {
            // (fairy fix round 2) The framed point, eased in while there is one and out after it.
            const bool framing = in.lock && in.frame && std::isfinite((*in.frame)[0] + (*in.frame)[1] + (*in.frame)[2]);
            if (framing) frame_ = in.frame, frame_most_ = in.frame_most;
            const double step = clamped_dt / kFrameEaseS;
            frame_mix_ = std::clamp(frame_mix_ + std::clamp((framing ? 1.0 : 0.0) - frame_mix_, -step, step), 0.0, 1.0);
            if (frame_mix_ <= 0.0) frame_.reset();
            if (frame_) {
                // Lower eye behind Link (at least 0.55 m or clear over feet), then move look-at toward target.
                const Vec3 eye = Lowered(o.eye, o.target, frame_mix_, c.feet[1] + std::max(s_.clear, 0.55));
                const Vec3 knee{c.feet[0], c.feet[1] + kFrameKnee * (o.target[1] - c.feet[1]), c.feet[2]};
                double most = frame_most_;
                Vec3 aim = Framed(o.target, *frame_, frame_mix_, most);
                for (int i = 0; i < 12 && AngleAt(eye, aim, knee) > kFrameFeet &&
                                AngleAt(eye, aim, knee) > AngleAt(eye, o.target, knee); ++i) {
                    most *= 0.75;
                    aim = Framed(o.target, *frame_, frame_mix_, most);
                }
                out.look->eye = eye;
                out.look->target = aim;
            }
        }
        // (rc2-auto-15, B079) Walked-terrain floor lift (only when looking down or level, never fights deliberate look-up
        // past ground safety: Floor only activates when eye is within 0.5 m of walked ground behind her).
        if (s_.floor) {
            floor_.Note(c.feet);
            if (const double lift = floor_.Lift(out.look->eye, c.feet, in.dt); lift > 0.0) out.look->eye[1] += lift;
        }
        since_start_ += clamped_dt;
        if (c.moving || c.recentre || std::fabs(c.stick_x) > kSettleStick || std::fabs(c.stick_y) > kSettleStick)
            touched_ = true;
        if (s_.turn && in.game_yaw) out.turn = CoopLocalSplit::TurnFor(o.yaw, *in.game_yaw, s_.turn_sign);
        return out;
    }
    const Switches& Sw() const { return s_; }
    double FrameMix() const { return frame_mix_; }
    double StartYaw() const { return start_yaw_; }
    bool StartedByOwn() const { return started_by_own_; }
    int Resnaps() const { return resnaps_; }
    double FloorLift() const { return floor_.Lifted(); }
    std::size_t FloorPoints() const { return floor_.Points(); }
    std::size_t FloorOtherPoints() const { return floor_.OtherPoints(); }
    double Pitch() const { return cam_.Pitch(); }

private:
    static CoopLocalSplit::CamParams Params(const Switches& s) {
        CoopLocalSplit::CamParams p;
        p.distance = s.distance;
        p.distance_adult = s.distance_adult;
        p.pitch0 = s.pitch_deg * CoopLocalSplit::kPi / 180.0;
        p.pitch0_adult = s.pitch_deg_adult * CoopLocalSplit::kPi / 180.0;
        p.clear = s.clear;
        p.height = s.height_kid;
        p.height_adult = s.height_adult;
        p.full_rom = s.full_rom;
        p.invert_y = s.invert_y;
        if (!s.full_rom) {
            p.pitch_min = -25.0 * CoopLocalSplit::kPi / 180.0;
            p.pitch_max = 60.0 * CoopLocalSplit::kPi / 180.0;
            p.yaw_rate = 3.0;
            p.dead = 0.15;
        }
        return p;
    }
    Switches s_;
    CoopLocalSplit::FollowCam cam_;
    bool started_ = false;
    bool zl_was_ = false;
    std::optional<Vec3> last_;
    std::optional<double> heading_;
    std::optional<Vec3> frame_;
    double frame_mix_ = 0.0, frame_most_ = 1.2;
    double start_yaw_ = 0.0, since_start_ = 0.0;
    bool touched_ = false, started_by_own_ = false;
    int resnaps_ = 0, start_resnaps_ = 0;
    CoopLocalCam2Floor::Floor floor_;
};

// What the calc thread made, for the view-build thread (hos_coop_view2) and the renderer (the layout).
class Board {
public:
    explicit Board(Switches s = {}) : s_(s) {}

    // The calc thread, each frame: player 2's camera object (the layer's, guest address) and look, or none.
    // `split`: the picture is split now (no menu, pause or cutscene: coop_local_game's split).
    void Publish(std::uint64_t camera, const std::optional<Look>& look, bool split) {
        std::lock_guard lk(mu_);
        camera_ = look ? camera : 0;
        if (look) look_ = *look;
        live_.store(camera_ != 0 && split, std::memory_order_release);
    }
    // hos_coop_view2: 1 with eye and target replaced when `view` is player 2's camera.
    int Answer(std::uint64_t view, double eye[3], double target[3]) {
        if (!s_.view2 || view == 0 || eye == nullptr || target == nullptr) return 0;
        std::lock_guard lk(mu_);
        if (view != camera_ || camera_ == 0) {
            others_.fetch_add(1, std::memory_order_relaxed);
            for (auto& v : seen_) {   // (research: which other views the game builds)
                if (v == view) break;
                if (v == 0) {
                    v = view;
                    break;
                }
            }
            return 0;
        }
        for (int i = 0; i < 3; i++) eye[i] = look_.eye[i], target[i] = look_.target[i];
        mine_.fetch_add(1, std::memory_order_relaxed);
        return 1;
    }
    // hos_coop_local_view_layout: {views, stacked}.
    void Layout(int out[2]) const {
        if (out == nullptr) return;
        out[0] = CoopLocalLive::Live().Layout(s_.layout) && live_.load(std::memory_order_acquire) ? 2 : 1;   // (LICHII_COOP_LOCAL_LIVE may change it)
        out[1] = 0;   // (the layer research's view is the right half: side by side)
    }
    // Calls of hos_coop_view2 since the last Take: for player 2's camera, and for other views.
    std::array<std::uint64_t, 2> Take() {
        return {mine_.exchange(0, std::memory_order_relaxed), others_.exchange(0, std::memory_order_relaxed)};
    }

    // The other views hos_coop_view2 was asked for (up to 8, first seen first; 0: none).
    std::array<std::uint64_t, 8> Seen() const {
        std::lock_guard lk(mu_);
        return seen_;
    }

private:
    Switches s_;
    std::array<std::uint64_t, 8> seen_{};
    mutable std::mutex mu_;
    std::uint64_t camera_ = 0;
    Look look_{};
    std::atomic<bool> live_{false};
    std::atomic<std::uint64_t> mine_{0}, others_{0};
};

}  // namespace CoopLocalCam2
