// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (RC3.0.2): keep both players' movement sticks exact across alternate-frame view builds.
// Credit: ChaoticSPARTAN1.
//
// Why: in alternate-frame split-screen (hos_main.c oot_coop_view), player 2's odd-frame view build overwrites
// the shared sead::LookAtCamera 3x4 view matrix at view + 8 .. view + 52 in-place with player 2's matrix and
// leaves it there until the next even-frame view build. Gameplay input (f_80594ab0) reads view + 0x28/+0x30
// during the calc frame right after calling hos_coop_local_turn:
//  - Without live-view-yaw awareness, player 2's stick was double-rotated on odd frames (wrong by +delta),
//    player 1's stick was pulled toward player 2's camera on odd frames, and FollowCam's auto-follow fed
//    the drift into a positive-feedback loop driving delta toward 180 degrees.
//
// Fix (100% read-only by default; zero writes to view + 8, zero race with moduleDraw_ or CoopLocalLockOn):
//  1. NoteWrittenView (hos_coop_view, only while local co-op has seats): records the exact yaw of player 1's
//     even-frame view and player 2's odd-frame view and keeps the validated gameplay LookAtCamera address warm.
//  2. ReadLiveYaw (hos_coop_local_turn, only while players_.Any()): reads atan2(m[2][0], m[2][2]) directly
//     from view + 0x28 / +0x30 (the exact two floats f_80594ab0 consumes ~100 instructions later on the same
//     thread), so TurnLive computes exact stick rotation for BOTH player 1 and player 2 on every frame.
//  3. Optional view + 8 save/restore (LICHII_COOP_LOCAL_VIEW_RESTORE=1, OFF by default): retained as an
//     opt-in diagnostic/fallback with vtable + compare-before-write protection.
//
// Off-switches (read once):
//   LICHII_COOP_LOCAL_LIVE_TURN=0      disable live view + 8 yaw inside PadTurn
//   LICHII_COOP_LOCAL_VIEW_RESTORE=1   opt-in write restore of view + 8 (default 0 / off)
// Nothing runs outside local split-screen.
// Standard C++ only, tested in tests/lichii/local_view_restore_test.cpp.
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

namespace CoopLocalViewRestore {

using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
using WriteFn = std::function<bool(std::uint64_t, const void*, std::size_t)>;
using Mat34 = std::array<float, 12>;

// Build e0f3ccfa offsets from main_base (0x80020000).
inline constexpr std::uint64_t kCameraMgrSingletonOff = 0x4c86bc0;   // 0x84ca6bc0 (hos_main.c oot_gameplay_view)
inline constexpr std::uint64_t kCameraMgrFallbackOff = 0x4e919e0;    // 0x84eb19e0 (f_80594ab0: *(main+off)->+0x248->+0x8)
inline constexpr std::uint64_t kLookAtVtableOff = 0x4bf8a88;         // 0x84c18a88 (sead::LookAtCamera vtable)
inline constexpr std::uint64_t kViewMatOff = 8;                      // 3x4 float matrix (48 bytes)
inline constexpr std::uint64_t kViewBackXOff = 0x28;                 // m[2][0] (row 2 col 0)
inline constexpr std::uint64_t kViewBackZOff = 0x30;                 // m[2][2] (row 2 col 2)

struct Switches {
    bool restore = false;    // LICHII_COOP_LOCAL_VIEW_RESTORE=1: opt-in write restore (off by default: read-only live_turn avoids moduleDraw_/LockOn races)
    bool live_turn = true;   // LICHII_COOP_LOCAL_LIVE_TURN=0: off

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto is = [&](const char* n, const char* w) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, w) == 0;
        };
        Switches s;
        s.restore = is("LICHII_COOP_LOCAL_VIEW_RESTORE", "1");
        s.live_turn = !is("LICHII_COOP_LOCAL_LIVE_TURN", "0");
        return s;
    }
};

inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// Compute the exact 3x4 view matrix hos_main.c oot_coop_view writes into view + 8 .. view + 52.
inline bool BuildViewMatrix(const double eye[3], const double target[3], Mat34& out) {
    if (eye == nullptr || target == nullptr) return false;
    const double x = eye[0] - target[0], y = eye[1] - target[1], z = eye[2] - target[2];
    const double flat = std::hypot(x, z);
    if (!(flat > 1e-6) || !std::isfinite(x + y + z)) return false;
    const double yaw = std::atan2(x, z), pitch = std::atan2(y, flat);
    const double sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
    const double axes[3][3] = {{cy, 0.0, -sy}, {-sp * sy, cp, -sp * cy}, {cp * sy, sp, cp * cy}};
    for (int row = 0; row < 3; ++row) {
        const double* axis = axes[row];
        out[static_cast<std::size_t>(row * 4 + 0)] = static_cast<float>(axis[0]);
        out[static_cast<std::size_t>(row * 4 + 1)] = static_cast<float>(axis[1]);
        out[static_cast<std::size_t>(row * 4 + 2)] = static_cast<float>(axis[2]);
        out[static_cast<std::size_t>(row * 4 + 3)] =
            static_cast<float>(-(axis[0] * eye[0] + axis[1] * eye[1] + axis[2] * eye[2]));
    }
    return true;
}

inline bool FiniteMat(const Mat34& m) {
    for (const float v : m)
        if (!std::isfinite(v)) return false;
    return true;
}

inline bool MatchesMat(const Mat34& a, const Mat34& b, float eps = 1e-4f) {
    for (std::size_t i = 0; i < a.size(); ++i)
        if (!std::isfinite(a[i]) || !std::isfinite(b[i]) || std::fabs(a[i] - b[i]) > eps) return false;
    return true;
}

// Resolve the gameplay sead::LookAtCamera pointer, verified against its vtable.
inline std::uint64_t ResolveGameplayView(const ReadFn& read, std::uint64_t main_base) {
    if (!read || main_base == 0) return 0;
    const std::uint64_t want_vt = main_base + kLookAtVtableOff;
    const auto check_vt = [&](std::uint64_t view) -> std::uint64_t {
        if (view == 0) return 0;
        std::uint64_t vt = 0;
        return read(view, &vt, sizeof vt) && vt == want_vt ? view : 0;
    };
    // Primary chain: hos_main.c oot_gameplay_view
    std::uint64_t singleton = 0, manager = 0, cameras = 0, camera = 0, view = 0;
    std::uint32_t count = 0;
    if (read(main_base + kCameraMgrSingletonOff, &singleton, 8) && singleton != 0 &&
        read(singleton, &manager, 8) && manager != 0 &&
        read(manager + 32, &count, 4) && count > 0 &&
        read(manager + 40, &cameras, 8) && cameras != 0 &&
        read(cameras, &camera, 8) && camera != 0 &&
        read(camera + 120, &view, 8)) {
        if (const std::uint64_t ok = check_vt(view)) return ok;
    }
    // Fallback chain: f_80594ab0 (obj = *(main + 0x4e919e0); holder = *(obj + 0x248); cam = *(holder + 0x8))
    std::uint64_t obj = 0, holder = 0, cam = 0;
    if (read(main_base + kCameraMgrFallbackOff, &obj, 8) && obj != 0 &&
        read(obj + 0x248, &holder, 8) && holder != 0 &&
        read(holder + 0x8, &cam, 8) && cam != 0) {
        if (const std::uint64_t ok = check_vt(cam)) return ok;
    }
    return 0;
}

// Resolve the EXACT sead::LookAtCamera pointer that f_80594ab0 (main+0x575148) dereferences for stick-to-world math:
// *(main + 0x4e919e0) -> +0x248 -> +0x8 first, falling back to ResolveGameplayView only if unavailable.
inline std::uint64_t ResolveInputView(const ReadFn& read, std::uint64_t main_base) {
    if (!read || main_base == 0) return 0;
    const std::uint64_t want_vt = main_base + kLookAtVtableOff;
    std::uint64_t obj = 0, holder = 0, cam = 0, vt = 0;
    if (read(main_base + kCameraMgrFallbackOff, &obj, 8) && obj != 0 &&
        read(obj + 0x248, &holder, 8) && holder != 0 &&
        read(holder + 0x8, &cam, 8) && cam != 0 &&
        read(cam, &vt, sizeof vt) && vt == want_vt) {
        return cam;
    }
    return ResolveGameplayView(read, main_base);
}

struct Stats {
    std::uint64_t saved = 0;
    std::uint64_t restored = 0;
    std::uint64_t skipped_changed = 0;
    std::uint64_t resolve_failed = 0;
    std::uint64_t p1_live_fixes = 0;
    std::uint64_t p2_live_diffs = 0;
};

struct WrittenYaws {
    std::optional<double> p1;
    std::optional<double> p2;
};

class Guard {
public:
    explicit Guard(Switches sw = {}) : sw_(sw) {}
    const Switches& Switch() const { return sw_; }

    // View thread (hos_coop_view, only while local co-op has seats): record the exact yaw written for P1 (even)
    // or P2 (odd) and keep the gameplay LookAtCamera address warm.
    void NoteWrittenView(const ReadFn& read, std::uint64_t main_base, int player, const double eye[3],
                         const double target[3]) {
        if (eye != nullptr && target != nullptr) {
            const double x = eye[0] - target[0], z = eye[2] - target[2];
            if (std::isfinite(x + z) && std::hypot(x, z) > 1e-6) {
                const double yaw = std::atan2(x, z);
                if (player == 0) {
                    p1_written_yaw_.store(yaw, std::memory_order_relaxed);
                    p1_written_ok_.store(true, std::memory_order_relaxed);
                } else if (player == 1) {
                    p2_written_yaw_.store(yaw, std::memory_order_relaxed);
                    p2_written_ok_.store(true, std::memory_order_relaxed);
                }
            }
        }
        if (main_base == 0 || !read) return;
        const std::uint64_t cached = last_view_.load(std::memory_order_relaxed);
        if (cached != 0) {
            std::uint64_t vt = 0;
            if (read(cached, &vt, sizeof vt) && vt == main_base + kLookAtVtableOff) return;
        }
        if (const std::uint64_t view = ResolveGameplayView(read, main_base))
            last_view_.store(view, std::memory_order_relaxed);
    }

    WrittenYaws LastWrittenYaws() const {
        WrittenYaws w;
        if (p1_written_ok_.load(std::memory_order_relaxed)) w.p1 = p1_written_yaw_.load(std::memory_order_relaxed);
        if (p2_written_ok_.load(std::memory_order_relaxed)) w.p2 = p2_written_yaw_.load(std::memory_order_relaxed);
        return w;
    }

    // Optional (LICHII_COOP_LOCAL_VIEW_RESTORE=1): capture P1's 48-byte matrix before oot_coop_view overwrites it.
    bool SaveBeforeOverwrite(const ReadFn& read, std::uint64_t main_base, const double p2_eye[3],
                             const double p2_target[3]) {
        NoteWrittenView(read, main_base, 1, p2_eye, p2_target);
        if (!sw_.restore || !read || main_base == 0) return false;
        const std::uint64_t view = ResolveGameplayView(read, main_base);
        if (view == 0) {
            resolve_failed_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        last_view_.store(view, std::memory_order_relaxed);
        Mat34 p1{}, p2{};
        if (!read(view + kViewMatOff, p1.data(), sizeof p1) || !FiniteMat(p1)) return false;
        if (!BuildViewMatrix(p2_eye, p2_target, p2)) return false;
        {
            std::lock_guard lk(mu_);
            view_ = view;
            p1_mat_ = p1;
            p2_mat_ = p2;
            pending_ = true;
        }
        saved_.fetch_add(1, std::memory_order_relaxed);
        return true;
    }

    // Optional (LICHII_COOP_LOCAL_VIEW_RESTORE=1): restore P1's matrix if view + 8 holds P2's overwritten matrix.
    bool RestoreIfPending(const ReadFn& read, const WriteFn& write, std::uint64_t main_base) {
        if (!sw_.restore || !read || !write || main_base == 0) return false;
        std::uint64_t view = 0;
        Mat34 p1{}, p2{};
        {
            std::lock_guard lk(mu_);
            if (!pending_) return false;
            view = view_;
            p1 = p1_mat_;
            p2 = p2_mat_;
            pending_ = false;
        }
        std::uint64_t vt = 0;
        if (view == 0 || !read(view, &vt, sizeof vt) || vt != main_base + kLookAtVtableOff) {
            skipped_changed_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        Mat34 cur{};
        if (!read(view + kViewMatOff, cur.data(), sizeof cur) || !MatchesMat(cur, p2)) {
            skipped_changed_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        if (!write(view + kViewMatOff, p1.data(), sizeof p1)) return false;
        restored_.fetch_add(1, std::memory_order_relaxed);
        return true;
    }

    // Any game thread (hos_coop_local_turn): read the live camera yaw atan2(m[2][0], m[2][2]) directly
    // from the EXACT LookAtCamera pointer f_80594ab0 consumes ~100 instructions later (*(main+0x4e919e0)->+0x248->+0x8).
    std::optional<double> ReadLiveYaw(const ReadFn& read, std::uint64_t main_base) const {
        if (!sw_.live_turn || !read || main_base == 0) return std::nullopt;
        const std::uint64_t want_vt = main_base + kLookAtVtableOff;
        std::uint64_t view = last_input_view_.load(std::memory_order_relaxed);
        std::uint64_t vt = 0;
        if (view == 0 || !read(view, &vt, sizeof vt) || vt != want_vt) {
            view = ResolveInputView(read, main_base);
            if (view == 0) return std::nullopt;
            last_input_view_.store(view, std::memory_order_relaxed);
        }
        float mx = 0.0f, mz = 0.0f;
        if (!read(view + kViewBackXOff, &mx, sizeof mx) || !read(view + kViewBackZOff, &mz, sizeof mz))
            return std::nullopt;
        if (!std::isfinite(mx) || !std::isfinite(mz) || std::hypot(static_cast<double>(mx), static_cast<double>(mz)) < 1e-4)
            return std::nullopt;
        return std::atan2(static_cast<double>(mx), static_cast<double>(mz));
    }

    std::uint64_t LastRenderView() const { return last_view_.load(std::memory_order_relaxed); }
    std::uint64_t LastInputView() const { return last_input_view_.load(std::memory_order_relaxed); }

    void Clear() {
        std::lock_guard lk(mu_);
        pending_ = false;
        view_ = 0;
        last_view_.store(0, std::memory_order_relaxed);
        last_input_view_.store(0, std::memory_order_relaxed);
        p1_written_ok_.store(false, std::memory_order_relaxed);
        p2_written_ok_.store(false, std::memory_order_relaxed);
    }

    void NoteP1LiveFix() const { p1_live_fixes_.fetch_add(1, std::memory_order_relaxed); }
    void NoteP2LiveDiff() const { p2_live_diffs_.fetch_add(1, std::memory_order_relaxed); }

    Stats Snapshot() const {
        return {saved_.load(std::memory_order_relaxed), restored_.load(std::memory_order_relaxed),
                skipped_changed_.load(std::memory_order_relaxed), resolve_failed_.load(std::memory_order_relaxed),
                p1_live_fixes_.load(std::memory_order_relaxed), p2_live_diffs_.load(std::memory_order_relaxed)};
    }

private:
    Switches sw_;
    mutable std::mutex mu_;
    std::uint64_t view_ = 0;
    Mat34 p1_mat_{}, p2_mat_{};
    bool pending_ = false;
    mutable std::atomic<std::uint64_t> last_view_{0};
    mutable std::atomic<std::uint64_t> last_input_view_{0};
    std::atomic<double> p1_written_yaw_{0.0}, p2_written_yaw_{0.0};
    std::atomic<bool> p1_written_ok_{false}, p2_written_ok_{false};
    std::atomic<std::uint64_t> saved_{0}, restored_{0}, skipped_changed_{0}, resolve_failed_{0};
    mutable std::atomic<std::uint64_t> p1_live_fixes_{0}, p2_live_diffs_{0};
};

inline Guard& The() {
    static Guard g{TheSwitches()};
    return g;
}

}  // namespace CoopLocalViewRestore
