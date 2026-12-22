// SPDX-License-Identifier: GPL-3.0-or-later
// Local split (module-only): P2 audio cue registry, SLink2-to-Haptics bridge, and distance-clamped audio proxy.
// Tracks P2's SLink2 UserInstance* handles (Player, Saria puppet, held weapons, active projectiles) refreshed each
// calc frame so:
//   1. Every P2 weapon/projectile/guard/impact SLink2 sound triggers matching physical haptics on P2's controller
//      (CoopLocalHaptics) on HOS_COOP_WRAP_SOUND_EMIT (phase 0).
//   2. When P2 is > kNearClampM (default 10 m) from P1's single 3D audio listener, temporarily proxies the SLink2
//      UserInstance's root position to a near-listener point panned gently toward P2's split-screen side (phase 0 ->
//      phase 1 restore), keeping P2's bow, slingshot, hookshot, boomerang, bomb, deku nut, and voice cues loud and
//      un-culled without ever touching ELink2 VFX emitters (flags & 0x1000 == 0 check).
// Credit: ChaoticSPARTAN1.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>

#include "coop_local_haptics.h"

namespace CoopLocalAudio {

using Vec3 = std::array<float, 3>;
using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
using WriteFn = std::function<bool(std::uint64_t, const void*, std::size_t)>;

namespace addr {
inline constexpr std::uint64_t kMinPtr = 0x1000000ull;
inline constexpr std::uint64_t kUserFlags = 0x18;          // xlink2::UserInstance flags (0x1000 = ELink effect user)
inline constexpr std::uint32_t kFlagEffect = 0x1000u;
inline constexpr std::uint64_t kReqNamePtr = 0x00;         // xlink2::EmitRequest + 0x00 -> const char* asset key
inline constexpr float kDefaultClampM = 10.0f;             // proxy P2 audio when > 10 m from P1's listener
}  // namespace addr

struct Switches {
    bool on = true;            // LICHII_COOP_LOCAL_P2_AUDIO=0 off
    bool debug = false;        // LICHII_COOP_DEBUG_P2_AUDIO=1 log
    float clamp_m = addr::kDefaultClampM;

    static Switches FromEnv() {
        Switches s;
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_P2_AUDIO")) {
            if (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0) s.on = false;
        }
        if (const char* d = std::getenv("LICHII_COOP_DEBUG_P2_AUDIO")) {
            if (std::strcmp(d, "1") == 0) s.debug = true;
        }
        if (const char* m = std::getenv("LICHII_COOP_LOCAL_P2_AUDIO_CLAMP_M")) {
            const float f = static_cast<float>(std::atof(m));
            if (std::isfinite(f) && f >= 2.0f && f <= 100.0f) s.clamp_m = f;
        }
        return s;
    }
};

inline const Switches& TheSwitches() {
    static const Switches sw = Switches::FromEnv();
    return sw;
}

inline bool Finite3(const Vec3& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

// Computes a near-listener virtual position (2.5 m forward, 1.8 m right for side-by-side P2 pane) so distant P2 SFX
// stay full volume and gently panned toward P2's split-screen side without triggering 40-60 m distance/dir culling.
inline Vec3 ProxyPosition(const Vec3& p1_eye, const Vec3& p1_target) {
    float fx = p1_target[0] - p1_eye[0];
    float fy = p1_target[1] - p1_eye[1];
    float fz = p1_target[2] - p1_eye[2];
    const float flen = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (!std::isfinite(flen) || !(flen > 1e-4f)) return p1_eye;
    fx /= flen;
    fy /= flen;
    fz /= flen;
    // right = normalize(forward x up(0,1,0)) = (-fz, 0, fx)
    float rx = -fz;
    float rz = fx;
    const float rlen = std::sqrt(rx * rx + rz * rz);
    if (std::isfinite(rlen) && rlen > 1e-4f) {
        rx /= rlen;
        rz /= rlen;
    } else {
        rx = 1.0f;
        rz = 0.0f;
    }
    return Vec3{
        p1_eye[0] + fx * 2.5f + rx * 1.8f,
        p1_eye[1] + fy * 2.5f,
        p1_eye[2] + fz * 2.5f + rz * 1.8f,
    };
}

class Board {
public:
    static constexpr std::size_t kMaxUsers = 32;

    struct Snap {
        std::array<std::uint64_t, kMaxUsers> users{};
        std::size_t count = 0;
        bool has_pos = false;
        Vec3 p1_eye{};
        Vec3 p1_target{};
        Vec3 p2_pos{};
        std::uint64_t proxy_buf = 0;
    };

    void UpdateUsers(const std::array<std::uint64_t, kMaxUsers>& users, std::size_t count) {
        std::lock_guard lk(mu_);
        snap_.has_pos = false;   // Wait for this frame's camera and Player.
        snap_.count = std::min(count, kMaxUsers);
        for (std::size_t i = 0; i < snap_.count; ++i) snap_.users[i] = users[i];
    }

    void UpdatePositions(const Vec3& p1_eye, const Vec3& p1_target, const Vec3& p2_pos) {
        if (!Finite3(p1_eye) || !Finite3(p1_target) || !Finite3(p2_pos)) return;
        std::lock_guard lk(mu_);
        snap_.has_pos = true;
        snap_.p1_eye = p1_eye;
        snap_.p1_target = p1_target;
        snap_.p2_pos = p2_pos;
    }

    void SetProxyBuf(std::uint64_t guest_addr) {
        std::lock_guard lk(mu_);
        snap_.proxy_buf = guest_addr;
    }

    void Clear() {
        std::lock_guard lk(mu_);
        snap_.count = 0;
        snap_.has_pos = false;
    }

    // Self-discovers the root-pos pointer offset inside xlink2::UserInstance once on a live Link SoundUser.
    void ProbeRootOffset(std::uint64_t user, std::uint64_t actor_pos_addr, const ReadFn& read) {
        if (user < addr::kMinPtr || actor_pos_addr < addr::kMinPtr || !read) return;
        std::lock_guard lk(mu_);
        if (root_off_ >= 0 || probe_tries_ >= 8) return;
        ++probe_tries_;
        std::uint32_t flags = 0;
        if (!read(user + addr::kUserFlags, &flags, 4) || (flags & addr::kFlagEffect) != 0) return;
        for (std::uint64_t off = 0x20; off <= 0x138; off += 8) {
            std::uint64_t ptr = 0;
            if (!read(user + off, &ptr, 8)) continue;
            if (ptr == actor_pos_addr) {
                root_off_ = static_cast<int>(off);
                root_is_mtx_ = false;
                return;
            }
            if (ptr >= addr::kMinPtr && (ptr & 3ull) == 0) {
                // Check if ptr points to a Matrix34f whose translation column (+0x0c, +0x1c, +0x2c) matches actor_pos.
                Vec3 a{}, m0{};
                float m[12]{};
                if (read(actor_pos_addr, a.data(), sizeof a) && read(ptr, m, sizeof m) && Finite3(a)) {
                    m0 = {m[3], m[7], m[11]};
                    const float dx = m0[0] - a[0], dy = m0[1] - a[1], dz = m0[2] - a[2];
                    if (Finite3(m0) && (dx * dx + dy * dy + dz * dz) < 0.04f &&
                        std::fabs(m[0] * m[0] + m[4] * m[4] + m[8] * m[8] - 1.0f) < 0.15f) {
                        root_off_ = static_cast<int>(off);
                        root_is_mtx_ = true;
                        return;
                    }
                }
            }
        }
    }

    struct SwapGuard {
        std::uint64_t field_addr = 0;
        std::uint64_t saved_ptr = 0;
        std::uint64_t proxy = 0;
        unsigned depth = 0;
    };

    // Called from HOS_COOP_WRAP_SOUND_EMIT (phase 0 = before, phase 1 = after) on the same game thread.
    void OnSoundEmit(int phase, std::uint64_t user, std::uint64_t req, const ReadFn& read, const WriteFn& write,
                     SwapGuard& guard, const std::function<void(const std::string&)>& log = {}) {
        if (phase == 1) {
            if (!guard.depth || --guard.depth != 0) return;
            if (guard.field_addr != 0) {
                std::uint64_t current = 0;
                if (read && write && read(guard.field_addr, &current, 8) && current == guard.proxy)
                    write(guard.field_addr, &guard.saved_ptr, 8);
                std::lock_guard lk(mu_);
                proxy_busy_ = false;
            }
            guard = SwapGuard{};
            return;
        }
        // Guest callbacks may emit another sound before this callback returns.
        if (guard.depth++ != 0) return;
        if (user < addr::kMinPtr || !read) return;

        Snap s;
        int roff = -1;
        bool is_mtx = false;
        {
            std::lock_guard lk(mu_);
            s = snap_;
            roff = root_off_;
            is_mtx = root_is_mtx_;
        }
        if (s.count == 0) return;

        bool is_p2 = false;
        for (std::size_t i = 0; i < s.count; ++i) {
            if (s.users[i] == user) {
                is_p2 = true;
                break;
            }
        }
        if (!is_p2) return;

        // Read SLink2 asset key string from asset cell ([[req]] -> const char*, matching CoopLinkSound::NameAt)
        // and trigger matching P2 physical haptics!
        std::string key;
        if (req >= addr::kMinPtr) {
            std::uint64_t asset = 0, kptr = 0;
            char buf[64]{};
            if (read(req + addr::kReqNamePtr, &asset, 8) && asset >= addr::kMinPtr) {
                if (read(asset, &kptr, 8) && kptr >= addr::kMinPtr && read(kptr, buf, sizeof(buf) - 1)) {
                    buf[sizeof(buf) - 1] = '\0';
                    key = buf;
                } else if (read(asset, buf, sizeof(buf) - 1) && buf[0] >= 0x20 && buf[0] <= 0x7e) {
                    buf[sizeof(buf) - 1] = '\0';
                    key = buf;
                }
            }
        }
        if (!key.empty()) {
            CoopLocalHaptics::The().OnSoundKey(key, 1.0f, log);
        }

        // Distance-clamped audio proxy when P2 is far from P1's single 3D audio listener.
        const Switches& sw = TheSwitches();
        if (!sw.on || !write || !s.has_pos || roff < 0 || s.proxy_buf < addr::kMinPtr) return;
        const float dx = s.p2_pos[0] - s.p1_eye[0];
        const float dy = s.p2_pos[1] - s.p1_eye[1];
        const float dz = s.p2_pos[2] - s.p1_eye[2];
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!std::isfinite(dist) || dist <= sw.clamp_m) return;

        // Safety: NEVER touch ELink2 effect users (flags & 0x1000).
        std::uint32_t flags = 0;
        if (!read(user + addr::kUserFlags, &flags, 4) || (flags & addr::kFlagEffect) != 0) return;

        // The proxy buffer belongs to a single emitter until the matching phase 1.
        // Leave other simultaneous cues at their native positions.
        std::unique_lock lock(mu_);
        if (proxy_busy_ || !snap_.has_pos || snap_.proxy_buf != s.proxy_buf ||
            std::find(snap_.users.begin(), snap_.users.begin() + snap_.count, user) == snap_.users.begin() + snap_.count)
            return;
        const Vec3 ppos = ProxyPosition(s.p1_eye, s.p1_target);
        if (is_mtx) {
            const std::array<float, 12> m{
                1.0f, 0.0f, 0.0f, ppos[0],
                0.0f, 1.0f, 0.0f, ppos[1],
                0.0f, 0.0f, 1.0f, ppos[2],
            };
            if (!write(s.proxy_buf, m.data(), sizeof m)) return;
        } else {
            if (!write(s.proxy_buf, ppos.data(), sizeof ppos)) return;
        }
        const std::uint64_t faddr = user + static_cast<std::uint64_t>(roff);
        std::uint64_t orig = 0;
        if (!read(faddr, &orig, 8) || orig < addr::kMinPtr) return;
        if (!write(faddr, &s.proxy_buf, 8)) return;
        guard.field_addr = faddr;
        guard.saved_ptr = orig;
        guard.proxy = s.proxy_buf;
        proxy_busy_ = true;
        lock.unlock();
        ++proxied_;
        if (log && (sw.debug || said_ < 12)) {
            ++said_;
            log("local co-op: p2_audio: proxied '" + key + "' from " +
                std::to_string(static_cast<int>(dist + 0.5f)) + " m to near-listener");
        }
    }

    int RootOffset() const {
        std::lock_guard lk(mu_);
        return root_off_;
    }
    std::uint64_t ProxiedCount() const { return proxied_; }

private:
    mutable std::mutex mu_;
    Snap snap_{};
    int root_off_ = -1;
    bool root_is_mtx_ = false;
    int probe_tries_ = 0;
    int said_ = 0;
    bool proxy_busy_ = false;
    std::atomic<std::uint64_t> proxied_{0};
};

inline Board& The() {
    static Board b;
    return b;
}

}  // namespace CoopLocalAudio
