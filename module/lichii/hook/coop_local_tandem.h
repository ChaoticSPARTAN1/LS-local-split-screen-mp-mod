// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: tandem co-op horseback riding on Epona (player 2 rides behind player 1 with hands on hips, and can
// swap reins with Y so either player can drive). Credit: ChaoticSPARTAN1.
//
// Standard C++ only, so the tests build it (tests/lichii/local_tandem_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>

namespace CoopLocalTandem {

using Vec3 = std::array<float, 3>;
using Quat = std::array<float, 4>;  // x, y, z, w
using Mat3 = std::array<float, 9>;  // row-major 3x3: col 0 = Left (+X), col 1 = Up (+Y), col 2 = Forward (+Z)

// Switch NpadButton bits (hos_coop_pad / CoopLocalGame::ReadPad).
inline constexpr std::uint64_t kButtonA = 1ull << 0;
inline constexpr std::uint64_t kButtonB = 1ull << 1;
inline constexpr std::uint64_t kButtonX = 1ull << 2;
inline constexpr std::uint64_t kButtonY = 1ull << 3;
inline constexpr std::uint64_t kButtonZl = 1ull << 8;

inline constexpr int kP1OffGraceFrames = 15;   // tolerate brief horse anim transitions (jumps, turns)
inline constexpr int kParkCooldownFrames = 12; // throttle hidden P2 kSetMatrix parking warps
inline constexpr int kDismountHoldMax = 12;    // hold P2 idle briefly after B-dismount so B doesn't swing sword

struct Switches {
    bool on = true;
    float seat_back = 0.46f;       // metres behind P1 along Epona's back axis
    float seat_up = 0.02f;         // metres above P1 along Epona's up axis
    float hip_fwd = 0.38f;         // IK wrist target forward from Saria's hips toward P1's waist (metres)
    float hip_width = 0.19f;       // IK wrist target +/- lateral offset onto P1's hips (metres)
    float hip_up = -0.02f;         // IK wrist target vertical offset from Saria's hips (belt/hip level)
    float mount_dist = 4.5f;       // max distance from mounted P1 for P2's Mount prompt
    float park_back = 3.6f;        // hidden P2 park distance behind Epona (outside collision capsule)
    float park_up = 0.15f;         // vertical clearance above P1 saddle origin when parking
    float park_min = 2.4f;         // re-park if hidden P2 gets too close to Epona
    float park_max = 6.5f;         // re-park if hidden P2 falls too far behind Epona
    float dismount_side = 1.50f;   // lateral dismount offset to Epona's right side
    float dismount_up = 0.05f;     // ground-level dismount clearance above horse hooves
    float horse_saddle_h = 1.75f;  // fallback saddle-to-ground height when horse actor pos unavailable

    static float EnvFloat(const char* name, float fallback) {
        const char* v = std::getenv(name);
        if (v == nullptr || *v == 0) return fallback;
        char* end = nullptr;
        const float parsed = std::strtof(v, &end);
        return (end != v && std::isfinite(parsed)) ? parsed : fallback;
    }

    static Switches FromEnv() {
        Switches s;
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_TANDEM");
            v != nullptr && (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0 || std::strcmp(v, "false") == 0)) {
            s.on = false;
        }
        s.seat_back = EnvFloat("LICHII_COOP_LOCAL_TANDEM_BACK", s.seat_back);
        s.seat_up = EnvFloat("LICHII_COOP_LOCAL_TANDEM_UP", s.seat_up);
        s.hip_fwd = EnvFloat("LICHII_COOP_LOCAL_TANDEM_HIP_FWD", s.hip_fwd);
        s.hip_width = EnvFloat("LICHII_COOP_LOCAL_TANDEM_HIP_WIDTH", s.hip_width);
        s.hip_up = EnvFloat("LICHII_COOP_LOCAL_TANDEM_HIP_UP", s.hip_up);
        s.mount_dist = EnvFloat("LICHII_COOP_LOCAL_TANDEM_MOUNT_DIST", s.mount_dist);
        s.park_back = EnvFloat("LICHII_COOP_LOCAL_TANDEM_PARK_BACK", s.park_back);
        s.dismount_side = EnvFloat("LICHII_COOP_LOCAL_TANDEM_DISMOUNT_SIDE", s.dismount_side);
        return s;
    }
};

inline const Switches& TheSwitches() {
    static const Switches sw = Switches::FromEnv();
    return sw;
}

// Same convention as CoopPuppet::QuatToMatrix: row-major 3x3 (col 0 = Left, col 1 = Up, col 2 = Forward).
inline Mat3 QuatToRows(const Quat& q) {
    const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(len > 1e-6f)) return {1, 0, 0, 0, 1, 0, 0, 0, 1};
    const float x = q[0] / len, y = q[1] / len, z = q[2] / len, w = q[3] / len;
    return {
        1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),
        2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
        2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y),
    };
}

inline Vec3 SaddleOffset(const Vec3& p1_pos, const Mat3& rows, float back, float up) {
    return {
        p1_pos[0] - rows[2] * back + rows[1] * up,
        p1_pos[1] - rows[5] * back + rows[4] * up,
        p1_pos[2] - rows[8] * back + rows[7] * up,
    };
}

inline Vec3 ParkPos(const Vec3& p1_pos, const Mat3& rows, float back, float up_y) {
    // Keep horizontal offset directly behind Epona, world-Y clearance so hidden P2 never clips terrain.
    float fx = rows[2], fz = rows[8];
    const float fl = std::hypot(fx, fz);
    if (fl > 1e-4f) {
        fx /= fl;
        fz /= fl;
    } else {
        fx = 0.0f;
        fz = 1.0f;
    }
    return {p1_pos[0] - fx * back, p1_pos[1] + up_y, p1_pos[2] - fz * back};
}

inline Vec3 DismountPos(const Vec3& p1_pos, const Mat3& rows, float side, float up_y) {
    // Right side of Epona is -col0 (-rows[0], -rows[6]).
    float lx = rows[0], lz = rows[6];
    const float ll = std::hypot(lx, lz);
    if (ll > 1e-4f) {
        lx /= ll;
        lz /= ll;
    } else {
        lx = 1.0f;
        lz = 0.0f;
    }
    return {p1_pos[0] - lx * side, p1_pos[1] + up_y, p1_pos[2] - lz * side};
}

inline float Dist3(const Vec3& a, const Vec3& b) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// Route P2's steering (left stick) and spur (A) into P1's horse pad while P2 holds the reins, keeping P1's right stick
// for P1's own camera and P1's B for full-horse dismount.
inline std::uint64_t ApplyDriverPad(std::uint64_t p1_buttons, std::int32_t p1_stick[4], std::uint64_t p2_buttons,
                                    const std::int32_t p2_stick[4]) {
    if (p1_stick != nullptr && p2_stick != nullptr) {
        p1_stick[0] = p2_stick[0];
        p1_stick[1] = p2_stick[1];
    }
    constexpr std::uint64_t kSteerButtons = kButtonA | kButtonZl;
    return (p1_buttons & ~kSteerButtons) | (p2_buttons & kSteerButtons);
}

struct FrameIn {
    bool split = false;
    bool event = false;
    bool in_horse_minigame = false;  // keep tandem active across horse-race / archery countdown talk
    std::string scene;
    std::uint64_t p1_actor = 0;
    bool p1_riding = false;
    bool p1_dismounting = false;
    std::optional<Vec3> p1_pos;
    std::optional<Quat> p1_rot;
    std::optional<Vec3> horse_pos;   // grounded horse actor feet pos (hooves), avoids mid-air saddle spawns
    std::uint64_t p2_actor = 0;
    bool p2_saria = true;            // true for Saria or Link-P2 (both supported via puppet)
    bool p2_ocarina = false;
    std::optional<Vec3> p2_pos;
    std::uint64_t p2_buttons = 0;
};

struct FrameOut {
    bool riding = false;
    bool can_mount = false;
    bool p2_drives = false;
    std::optional<Vec3> warp_p2;
    std::string note;
};

struct Snapshot {
    bool riding = false;
    bool can_mount = false;
    bool p2_drives = false;
    std::uint64_t p1_actor = 0;
    Vec3 saddle_pos{};
    Quat saddle_rot{0, 0, 0, 1};
    Mat3 saddle_rows{1, 0, 0, 0, 1, 0, 0, 0, 1};
};

class Live {
public:
    explicit Live(Switches sw = Switches::FromEnv()) : sw_(sw) {}

    const Switches& Switch() const { return sw_; }

    FrameOut Step(const FrameIn& in) {
        FrameOut out;
        if (!sw_.on) {
            ResetLocked();
            Publish();
            return out;
        }
        constexpr std::uint64_t kSwapButtons = kButtonX | kButtonY;
        const bool a_edge = (in.p2_buttons & kButtonA) != 0 && (prev_buttons_ & kButtonA) == 0;
        const bool b_edge = (in.p2_buttons & kButtonB) != 0 && (prev_buttons_ & kButtonB) == 0;
        const bool y_edge = (in.p2_buttons & kSwapButtons) != 0 && (prev_buttons_ & kSwapButtons) == 0;
        prev_buttons_ = in.p2_buttons;

        if (dismount_hold_ > 0) {
            if ((in.p2_buttons & kButtonB) == 0) dismount_hold_ = 0;
            else --dismount_hold_;
        }

        const bool have_actors = in.p1_actor != 0 && in.p2_actor != 0 && in.p1_pos.has_value() && in.p2_pos.has_value();
        const Quat p1_q = in.p1_rot.value_or(Quat{0, 0, 0, 1});
        const Mat3 p1_rows = QuatToRows(p1_q);
        // Track whether P1 is mounted and compute grounded beside-horse anchor so unhides/rescues/dismounts never float.
        p1_mounted_.store(in.p1_riding || in.p1_dismounting, std::memory_order_relaxed);
        if (in.p1_pos && (in.p1_riding || in.p1_dismounting)) {
            Vec3 base = in.horse_pos.value_or(Vec3{(*in.p1_pos)[0], (*in.p1_pos)[1] - sw_.horse_saddle_h, (*in.p1_pos)[2]});
            const Vec3 beside = DismountPos(base, p1_rows, sw_.dismount_side, sw_.dismount_up);
            std::lock_guard<std::mutex> lk(mu_);
            horse_beside_ = beside;
            have_horse_beside_ = true;
        } else if (!in.p1_riding && !in.p1_dismounting) {
            std::lock_guard<std::mutex> lk(mu_);
            have_horse_beside_ = false;
        }

        if (riding_) {
            const bool scene_changed = !scene_.empty() && !in.scene.empty() && in.scene != scene_;
            const bool actor_changed = in.p1_actor != p1_actor_ || in.p2_actor != p2_actor_;
            if (in.p1_riding) p1_off_frames_ = 0;
            else ++p1_off_frames_;

            const char* stop_why = nullptr;
            if (!in.split && !in.in_horse_minigame) stop_why = "split ended";
            else if (in.event && !in.in_horse_minigame) stop_why = "event started";
            else if (scene_changed) stop_why = "scene changed";
            else if (!have_actors || actor_changed) stop_why = "actor gone";
            else if (!in.p2_saria) stop_why = "character changed";
            else if (in.p1_dismounting) stop_why = "player 1 dismounted";
            else if (p1_off_frames_ >= kP1OffGraceFrames && !in.in_horse_minigame) stop_why = "player 1 no longer riding";
            else if (b_edge && !in.in_horse_minigame) stop_why = "player 2 pressed B";

            if (stop_why != nullptr) {
                Vec3 ref_pos = in.p1_pos.value_or(last_p1_pos_);
                if (in.horse_pos) {
                    ref_pos = *in.horse_pos;
                } else if (in.p1_riding) {
                    ref_pos[1] -= sw_.horse_saddle_h;
                }
                const Mat3 ref_rows = in.p1_pos ? p1_rows : last_p1_rows_;
                const bool place_beside = have_actors && in.split && !in.event && !scene_changed;
                if (place_beside) out.warp_p2 = DismountPos(ref_pos, ref_rows, sw_.dismount_side, sw_.dismount_up);
                if (b_edge) dismount_hold_ = kDismountHoldMax;
                out.note = std::string("local co-op: tandem horse: player 2 dismounted (") + stop_why + ")";
                riding_ = false;
                p2_drives_ = false;
                can_mount_ = false;
                p1_off_frames_ = 0;
                park_cooldown_ = 0;
                Publish();
                return out;
            }

            if (y_edge) {
                p2_drives_ = !p2_drives_;
                out.note = p2_drives_ ? "local co-op: tandem horse: player 2 took the reins (driver swap)"
                                      : "local co-op: tandem horse: player 1 took the reins";
            }

            last_p1_pos_ = *in.p1_pos;
            last_p1_rot_ = p1_q;
            last_p1_rows_ = p1_rows;
            saddle_pos_ = SaddleOffset(last_p1_pos_, p1_rows, sw_.seat_back, sw_.seat_up);

            if (park_cooldown_ > 0) --park_cooldown_;
            const float d = Dist3(*in.p2_pos, last_p1_pos_);
            if (park_cooldown_ == 0 && (d < sw_.park_min || d > sw_.park_max)) {
                out.warp_p2 = ParkPos(last_p1_pos_, p1_rows, sw_.park_back, sw_.park_up);
                park_cooldown_ = kParkCooldownFrames;
            }

            out.riding = true;
            out.p2_drives = p2_drives_;
            Publish();
            return out;
        }

        // Not riding: check whether P2 is beside mounted P1 and can hop on.
        const bool eligible = in.split && !in.event && have_actors && in.p1_riding && !in.p1_dismounting &&
                              in.p2_saria && !in.p2_ocarina &&
                              Dist3(*in.p2_pos, *in.p1_pos) <= sw_.mount_dist;
        can_mount_ = eligible;
        if (eligible && a_edge) {
            riding_ = true;
            can_mount_ = false;
            p2_drives_ = false;
            p1_actor_ = in.p1_actor;
            p2_actor_ = in.p2_actor;
            scene_ = in.scene;
            p1_off_frames_ = 0;
            last_p1_pos_ = *in.p1_pos;
            last_p1_rot_ = p1_q;
            last_p1_rows_ = p1_rows;
            saddle_pos_ = SaddleOffset(last_p1_pos_, p1_rows, sw_.seat_back, sw_.seat_up);
            out.warp_p2 = ParkPos(last_p1_pos_, p1_rows, sw_.park_back, sw_.park_up);
            park_cooldown_ = kParkCooldownFrames;
            out.riding = true;
            out.note = "local co-op: tandem horse: player 2 mounted behind player 1 (Y swaps reins, B dismounts)";
        }
        out.can_mount = can_mount_;
        Publish();
        return out;
    }

    // Lock-free hot-path checks (safe from any thread).
    bool Riding(int seat) const { return seat == 1 && riding_a_.load(std::memory_order_relaxed); }
    bool CanMount(int seat) const { return seat == 1 && can_mount_a_.load(std::memory_order_relaxed); }
    bool HoldIdle(int seat) const { return seat == 1 && hold_idle_a_.load(std::memory_order_relaxed); }
    bool P2Drives() const { return p2_drives_a_.load(std::memory_order_relaxed); }
    bool P1Mounted() const { return p1_mounted_.load(std::memory_order_relaxed); }

    // Called every frame (even while P2 is hidden during cutscenes) so cutscene-end unhides beside a mounted P1 land on ground.
    void NoteP1Mount(bool mounted, const std::optional<Vec3>& p1_pos, const std::optional<Quat>& p1_rot,
                     const std::optional<Vec3>& horse_pos = std::nullopt) {
        std::lock_guard<std::mutex> lk(mu_);
        if (mounted && p1_pos) {
            mount_off_frames_ = 0;
            p1_mounted_.store(true, std::memory_order_relaxed);
            const Mat3 rows = QuatToRows(p1_rot.value_or(Quat{0, 0, 0, 1}));
            const Vec3 base = horse_pos.value_or(Vec3{(*p1_pos)[0], (*p1_pos)[1] - sw_.horse_saddle_h, (*p1_pos)[2]});
            horse_beside_ = DismountPos(base, rows, sw_.dismount_side, sw_.dismount_up);
            have_horse_beside_ = true;
        } else if (!mounted) {
            if (++mount_off_frames_ >= 5) {
                p1_mounted_.store(false, std::memory_order_relaxed);
                have_horse_beside_ = false;
            }
        }
    }

    std::optional<Vec3> HorseBesidePos() const {
        if (!p1_mounted_.load(std::memory_order_relaxed)) return std::nullopt;
        std::lock_guard<std::mutex> lk(mu_);
        return have_horse_beside_ ? std::optional<Vec3>(horse_beside_) : std::nullopt;
    }

    Snapshot Snap() const {
        std::lock_guard<std::mutex> lk(mu_);
        return snap_;
    }

private:
    void ResetLocked() {
        riding_ = false;
        can_mount_ = false;
        p2_drives_ = false;
        dismount_hold_ = 0;
        p1_off_frames_ = 0;
        park_cooldown_ = 0;
        p1_actor_ = 0;
        p2_actor_ = 0;
        scene_.clear();
    }

    void Publish() {
        riding_a_.store(riding_, std::memory_order_relaxed);
        can_mount_a_.store(can_mount_, std::memory_order_relaxed);
        hold_idle_a_.store(riding_ || dismount_hold_ > 0, std::memory_order_relaxed);
        p2_drives_a_.store(riding_ && p2_drives_, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lk(mu_);
        snap_.riding = riding_;
        snap_.can_mount = can_mount_;
        snap_.p2_drives = riding_ && p2_drives_;
        snap_.p1_actor = riding_ ? p1_actor_ : 0;
        snap_.saddle_pos = saddle_pos_;
        snap_.saddle_rot = last_p1_rot_;
        snap_.saddle_rows = last_p1_rows_;
    }

    Switches sw_;
    bool riding_ = false;
    bool can_mount_ = false;
    bool p2_drives_ = false;
    int dismount_hold_ = 0;
    int p1_off_frames_ = 0;
    int park_cooldown_ = 0;
    std::uint64_t prev_buttons_ = 0;
    std::uint64_t p1_actor_ = 0;
    std::uint64_t p2_actor_ = 0;
    std::string scene_;
    Vec3 last_p1_pos_{};
    Quat last_p1_rot_{0, 0, 0, 1};
    Mat3 last_p1_rows_{1, 0, 0, 0, 1, 0, 0, 0, 1};
    Vec3 saddle_pos_{};

    std::atomic<bool> riding_a_{false};
    std::atomic<bool> can_mount_a_{false};
    std::atomic<bool> hold_idle_a_{false};
    std::atomic<bool> p2_drives_a_{false};
    std::atomic<bool> p1_mounted_{false};
    mutable std::mutex mu_;
    Snapshot snap_{};
    Vec3 horse_beside_{};
    bool have_horse_beside_ = false;
    int mount_off_frames_ = 0;
};

inline Live& The() {
    static Live live;
    return live;
}

}  // namespace CoopLocalTandem
