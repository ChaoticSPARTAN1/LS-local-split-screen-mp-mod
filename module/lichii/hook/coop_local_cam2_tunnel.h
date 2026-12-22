// SPDX-License-Identifier: GPL-3.0-or-later
// A follow camera several metres behind the player sits outside the tunnel walls.
// Keep the eye inside the passage, then release it as the player clears the mouth.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

#include "coop_local_cam2.h"

namespace CoopLocalCam2Tunnel {
using CoopLocalCam2::Look;
using CoopLocalCam2::Vec3;

inline std::atomic<std::uint64_t> crawling_actor{0};

// The maze uses the ordinary crouched movement animation. Confirm its
// context from this actor's Crawl prompt just before the entrance aligns her.
class Passage {
public:
    bool AtMouth() const { return prompt_frames_ > 0; }

    bool Step(std::uint64_t actor, std::string_view animation, bool offered, bool interact) {
        if (actor != owner_ || !actor) {
            *this = {};
            owner_ = actor;
        }
        if (!actor) return false;
        // The prompt disappears before the game finishes walking and turning the
        // player into the opening. Measure this in game frames, including at low FPS.
        if (offered) prompt_frames_ = 5;
        if (prompt_frames_ > 0) {
            if (interact && !held_) align_frames_ = 180;
            --prompt_frames_;
        }
        held_ = interact;
        const bool crouching = animation == "Crouch" || animation == "CrouchLockOnMove" ||
                               animation == "CrouchLockOnMoveEnd" || animation == "CrouchLockOnWait";
        inside_ = animation.starts_with("Tunnel_") || (crouching && (inside_ || align_frames_ > 0));
        if (inside_ || animation.starts_with("Damage") || animation.starts_with("Cut") ||
            animation.starts_with("Jump")) align_frames_ = 0;
        else if (align_frames_ > 0) --align_frames_;
        return inside_;
    }
private:
    std::uint64_t owner_ = 0;
    int prompt_frames_ = 0;
    int align_frames_ = 0;
    bool inside_ = false;
    bool held_ = false;
};

class Camera {
public:
    bool Apply(std::uint64_t actor, bool crawling, const std::optional<Vec3>& feet,
               std::optional<double> facing_yaw, Look& look) {
        if (!actor || !feet || actor != owner_) {
            lip_.reset();
            owner_ = actor;
        }
        if (!actor || !feet) return false;
        if (crawling && facing_yaw && std::isfinite(*facing_yaw)) {
            lip_ = feet;
            const double x = -std::sin(*facing_yaw), z = -std::cos(*facing_yaw);
            look.eye = {(*feet)[0] + .55 * x, (*feet)[1] + .48, (*feet)[2] + .55 * z};
            look.target = {look.eye[0] + x, look.eye[1], look.eye[2] + z};
            return true;
        }
        if (!lip_) return false;
        const double clear = std::hypot((*feet)[0] - (*lip_)[0], (*feet)[2] - (*lip_)[2]);
        if (clear > 4 || std::abs((*feet)[1] - (*lip_)[1]) > 1.5) {
            lip_.reset();
            return false;
        }
        const double dx = look.eye[0] - look.target[0], dy = look.eye[1] - look.target[1];
        const double dz = look.eye[2] - look.target[2];
        const double distance = std::hypot(dx, dy, dz);
        const double limit = .55 + clear;
        if (distance <= limit || !std::isfinite(distance)) return false;
        const double scale = limit / distance;
        look.eye = {look.target[0] + dx * scale, look.target[1] + dy * scale, look.target[2] + dz * scale};
        return true;
    }

    void Reset() { lip_.reset(); owner_ = 0; }

private:
    std::optional<Vec3> lip_;
    std::uint64_t owner_ = 0;
};
}  // namespace CoopLocalCam2Tunnel
