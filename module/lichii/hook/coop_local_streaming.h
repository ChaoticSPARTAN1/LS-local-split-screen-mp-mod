// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: multi-player streaming, PVS, AreaCulling, and floor-loss safety guard (ledger B120).
// Keeps both players' rooms and zones loaded and rendered cleanly when separated in large open areas (Hyrule Field)
// and multi-room scenes (Kokiri Forest, towns, dungeons) without crashing or stripping collision under player 2.
//
// Three layers (all module-only, strictly validated, zero action outside active split):
//   1. PreComputedCullingMgr multi-anchor PVS: registers both P2 and P1 torso positions each frame via the engine's
//      own mutex-locked AddPreComputedCullingBasePos (main+0x2bc01d0), so the game natively unions both players' PVS.
//   2. AreaCullingMgr separation guard: validates AreaCullingMgr's vtable (main+0x4ba0520) and suppresses single-anchor
//      AreaCullingTargetArea deactivation (engine NaN sentinel 0x7fc00000 at +0x440 + clear active ring at +0x57c)
//      whenever P1 and P2 are separated past areacull_dist (default 15 m), preventing B120 room/collision unloading.
//   3. Floor-loss pre-voidout rescue: if a far-apart P2 suddenly plunges > 12 m below her last grounded Y, seamlessly
//      warps P2 back to P1 before a scene void-out occurs.
//
// Standard C++ only, so unit tests build it (tests/lichii/local_streaming_test.cpp). Credit: ChaoticSPARTAN1.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>

#include "coop_puppet.h"

namespace CoopLocalStreaming {

using Vec3 = std::array<float, 3>;
using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
using WriteFn = std::function<bool(std::uint64_t, const void*, std::size_t)>;

// Verified offsets into main of OoT 1.1.1 build e0f3ccfaf50065ae.
namespace addr {
inline constexpr std::uint64_t kPreComputedCullingMgrPtr = 0x4e21108;
inline constexpr std::uint64_t kAddPreComputedCullingBasePos = 0x2bc01d0;  // (mgr, const float pos[3])
inline constexpr std::uint64_t kSceneModulePtr = 0x4e97648;
inline constexpr std::uint64_t kSceneComps = 0x1f0;
inline constexpr std::uint64_t kCompsCount = 0x50;                         // u32, must be >= 0x1e
inline constexpr std::uint64_t kCompsArray = 0x58;                         // pointer to component pointer array
inline constexpr std::uint64_t kAreaCullingSlotOff = 0xe8;                 // component index 0x1d * 8
inline constexpr std::uint32_t kAreaCullingMinCount = 0x1e;
inline constexpr std::uint64_t kAreaCullingMgrVtable = 0x4ba0520;
inline constexpr std::uint64_t kAreaCullingPos = 0x440;                    // float[3], 0x7fc00000 = engine NaN skip
inline constexpr std::uint64_t kAreaCullingHeadCount = 0x57c;              // u32 head + u32 count (u64 = 0 clears ring)
inline constexpr std::uint32_t kNanSentinel = 0x7fc00000u;
inline constexpr std::uint64_t kMinValidPtr = 0x1000000ull;
inline constexpr std::uint64_t kScratchBytes = 32;                         // two float[3] anchors (0 and +12)
inline constexpr float kAnchorEyeOffsetY = 0.8f;                           // torso height cleanly inside room PVS box
}  // namespace addr

struct Switches {
    bool pvs_p2 = true;              // LICHII_COOP_LOCAL_PVS_P2=0 off
    bool areacull_guard = true;      // LICHII_COOP_LOCAL_AREACULL_GUARD=0 off
    bool floor_rescue = true;        // LICHII_COOP_LOCAL_FLOOR_RESCUE=0 off
    float areacull_dist = 15.0f;     // LICHII_COOP_LOCAL_AREACULL_DIST (metres)
    float floor_rescue_dist = 40.0f; // only trigger sudden-plunge floor rescue when separated > 40 m
    float floor_drop = 12.0f;        // sudden vertical drop below last grounded Y (metres)

    static bool IsOff(const char* v) {
        return v != nullptr && (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0 || std::strcmp(v, "false") == 0);
    }
    static float EnvFloat(const char* name, float fallback) {
        const char* v = std::getenv(name);
        if (v == nullptr || *v == 0) return fallback;
        char* end = nullptr;
        const float parsed = std::strtof(v, &end);
        return (end != v && std::isfinite(parsed) && parsed >= 0.0f) ? parsed : fallback;
    }
    static Switches FromEnv() {
        Switches s;
        if (IsOff(std::getenv("LICHII_COOP_LOCAL_PVS_P2"))) s.pvs_p2 = false;
        if (IsOff(std::getenv("LICHII_COOP_LOCAL_AREACULL_GUARD"))) s.areacull_guard = false;
        if (IsOff(std::getenv("LICHII_COOP_LOCAL_FLOOR_RESCUE"))) s.floor_rescue = false;
        s.areacull_dist = EnvFloat("LICHII_COOP_LOCAL_AREACULL_DIST", s.areacull_dist);
        s.floor_rescue_dist = EnvFloat("LICHII_COOP_LOCAL_FLOOR_RESCUE_DIST", s.floor_rescue_dist);
        s.floor_drop = EnvFloat("LICHII_COOP_LOCAL_FLOOR_DROP", s.floor_drop);
        return s;
    }
    bool AnyCallerWork() const { return pvs_p2 || areacull_guard; }
};

inline const Switches& TheSwitches() {
    static const Switches sw = Switches::FromEnv();
    return sw;
}

inline bool Finite3(const Vec3& v) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

inline float Dist3(const Vec3& a, const Vec3& b) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

struct Want {
    bool active = false;
    Vec3 p1{};
    Vec3 p2{};
};

class Board {
public:
    void Set(const Want& w) {
        std::lock_guard<std::mutex> lk(mu_);
        want_ = w;
    }
    void Clear() {
        std::lock_guard<std::mutex> lk(mu_);
        want_ = {};
    }
    Want Snapshot() const {
        std::lock_guard<std::mutex> lk(mu_);
        return want_;
    }

private:
    mutable std::mutex mu_;
    Want want_{};
};

inline Board& TheBoard() {
    static Board b;
    return b;
}

// Actors cache the first containing AreaCulling key (main+0x2c22ef8). A key missing from
// the active PVS makes the actor stop updating. In particular, a tunnel can open into
// a room below the lower face of every visibility cell at the player's X/Z.
// The ordinary room index is separate from the activation/target ring. Use the same
// inverse transforms and skip bit as the game, only on occupied, unconditional rooms.
// Leave the camera index, visibility tree and all event-controlled records alone.
class OccupiedRooms {
    // Main+0x3271100 allocates 640 records, addressed via signed 16-bit chains.
    static constexpr std::size_t kSlots = 640;
    static constexpr std::uint64_t kRecords = 0x4e0, kCount = 0x4f8, kHeads = 0x500, kRevision = 0x528;
    static constexpr std::uint8_t kSkip = 8;
    struct Room {
        float transform[4][4];
        float center[4];
        std::uint64_t key, unused;
        float radius2;
        std::int16_t next, partner;
        std::uint32_t condition;
        std::uint8_t flags, pad[3];

        bool Contains(const Vec3& p) const {
            if (!std::isfinite(radius2) || radius2 <= 0) return false;
            const Vec3 origin{center[0], center[1], center[2]};
            if (!Finite3(origin) || Dist3(origin, p) > std::sqrt(radius2)) return false;
            for (int i = 0; i < 3; ++i) {
                const float local = transform[3][i] + transform[0][i] * p[0] +
                                    transform[1][i] * p[1] + transform[2][i] * p[2];
                if (!std::isfinite(local) || std::abs(local) > 0.5f ||
                    (transform[0][i] == 0 && transform[1][i] == 0 && transform[2][i] == 0)) return false;
            }
            return true;
        }
    };
    static_assert(sizeof(Room) == 0x70 && offsetof(Room, flags) == 0x6c);

public:
    bool Held() const { return held_ != 0; }

    void Step(std::uint64_t ac, const Want* pair, const ReadFn& read, const WriteFn& write, std::string* note) {
        std::uint64_t records = 0, heads = 0;
        std::uint32_t count = 0, revision = 0;
        if (!read(ac + kRecords, &records, 8) || records < addr::kMinValidPtr ||
            !read(ac + kCount, &count, 4) || !count || count > 4096 ||
            !read(ac + kHeads, &heads, 8) || heads < addr::kMinValidPtr ||
            !read(ac + kRevision, &revision, 4)) return;
        if (ac != ac_ || records != records_) {
            changes_ = {};
            held_ = 0;
            ac_ = ac;
            records_ = records;
        }
        std::array<std::int16_t, 4096> bucket;
        if (!read(heads, bucket.data(), count * sizeof(bucket[0]))) return;

        // Never follow a stale pointer during a load. Only touch entries reachable
        // through this frame's index. Bound walks even on a cycle or corrupt index.
        std::array<bool, kSlots> seen{};
        const auto before = held_;
        bool changed = false;
        for (std::size_t i = 0; i < count; ++i) {
            for (int slot = bucket[i]; slot >= 0 && slot < static_cast<int>(kSlots) && !seen[slot];) {
                seen[slot] = true;
                const auto at = records + slot * sizeof(Room);
                Room room;
                if (!read(at, &room, sizeof room)) break;
                auto& ours = changes_[slot];
                slot = room.next;
                if (ours && (ours != room.key || !(room.flags & kSkip) || room.condition)) {
                    ours = 0;
                    --held_;
                }
                if (!room.key || room.condition || (!ours && (room.flags & kSkip))) continue;
                const bool want = pair && (room.Contains(pair->p1) || room.Contains(pair->p2));
                if (want == (ours != 0)) continue;
                // Other bits still belong to the game throughout the hold.
                const std::uint8_t flags = want ? room.flags | kSkip : room.flags & ~kSkip;
                // The actor caches its room until it moves a metre or the manager
                // revision changes. Advance once per batch, including on restoration.
                if (!changed) {
                    ++revision;
                    if (!write(ac + kRevision, &revision, 4)) return;
                    changed = true;
                }
                if (!write(at + offsetof(Room, flags), &flags, 1)) continue;
                ours = want ? room.key : 0;
                held_ += want ? 1 : -1;
            }
        }
        for (std::size_t i = 0; i < kSlots; ++i)
            if (!seen[i] && changes_[i]) {
                changes_[i] = 0;
                --held_;
            }
        if (note && before != held_)
            *note = "streaming: ordinary areas kept active for either player: " + std::to_string(held_);
    }

private:
    std::uint64_t ac_ = 0, records_ = 0;
    std::array<std::uint64_t, kSlots> changes_{};
    int held_ = 0;
};

// Calc-thread / sead::MainThread runner driven by CoopCallers.
class Runner {
public:
    explicit Runner(Switches sw = Switches::FromEnv()) : sw_(sw) {}

    bool Active() const { return stage_ != Stage::idle; }

    std::optional<CoopPuppet::Call> Step(std::uint64_t main_base, const Want& w, const ReadFn& read, const WriteFn& write,
                                         bool after_call, std::uint64_t result, std::string* note = nullptr) {
        if (main_base == 0 || !read || !write) {
            stage_ = Stage::idle;
            return std::nullopt;
        }
        if (main_base != main_base_) {
            main_base_ = main_base;
            scratch_ = 0;
            stage_ = Stage::idle;
            area_guarded_ = false;
            rooms_ = {};
            pvs_logged_ = false;
        }

        if (after_call) {
            if (stage_ == Stage::allocating) {
                stage_ = Stage::idle;
                if (result >= addr::kMinValidPtr) {
                    scratch_ = result;
                    // Fall through to immediately register both PVS anchors this same frame.
                } else {
                    alloc_failed_ = true;
                    return std::nullopt;
                }
            } else if (stage_ == Stage::pvs_p2) {
                // P2 anchor registered; now register P1 anchor so both rooms stay in PVS on odd frames too.
                stage_ = Stage::pvs_p1;
                CoopPuppet::Call c;
                c.function = main_base + addr::kAddPreComputedCullingBasePos;
                c.x[0] = pvs_mgr_;
                c.x[1] = scratch_ + 12;
                return c;
            } else {
                stage_ = Stage::idle;
                return std::nullopt;
            }
        }

        if (!w.active || !Finite3(w.p1) || !Finite3(w.p2)) {
            if (rooms_.Held()) GuardAreaCulling(main_base, read, write, nullptr, note);
            if (area_guarded_) {
                area_guarded_ = false;
                if (note) *note = "streaming: AreaCulling guard released (split inactive)";
            }
            stage_ = Stage::idle;
            return std::nullopt;
        }

        // Layer 2: AreaCullingMgr separation guard (prevents B120 unloading under P2 in Kokiri Forest & Hyrule Field).
        if (sw_.areacull_guard) {
            const float d = Dist3(w.p1, w.p2);
            if (d > sw_.areacull_dist) {
                if (GuardAreaCulling(main_base, read, write, &w, note) && !area_guarded_) {
                    area_guarded_ = true;
                    if (note) {
                        *note = "streaming: AreaCulling guard ENGAGED (P1/P2 separated " +
                                std::to_string(static_cast<int>(std::lround(d))) + " m)";
                    }
                }
            } else if (area_guarded_ || rooms_.Held()) {
                if (rooms_.Held()) GuardAreaCulling(main_base, read, write, nullptr, note);
                area_guarded_ = false;
                if (note) *note = "streaming: AreaCulling guard released (players reunited)";
            }
        }

        // Layer 1: PreComputedCullingMgr multi-anchor PVS (unions P2 + P1 rooms every frame).
        if (!sw_.pvs_p2 || alloc_failed_) return std::nullopt;

        std::uint64_t mgr = 0;
        if (!read(main_base + addr::kPreComputedCullingMgrPtr, &mgr, sizeof mgr) || mgr < addr::kMinValidPtr) {
            return std::nullopt;
        }

        if (scratch_ == 0) {
            stage_ = Stage::allocating;
            CoopPuppet::Call c;
            c.function = main_base + CoopPuppet::addr::kMalloc;
            c.x[0] = addr::kScratchBytes;
            return c;
        }

        const float anchors[6] = {
            w.p2[0], w.p2[1] + addr::kAnchorEyeOffsetY, w.p2[2],
            w.p1[0], w.p1[1] + addr::kAnchorEyeOffsetY, w.p1[2],
        };
        if (!write(scratch_, anchors, sizeof anchors)) return std::nullopt;

        pvs_mgr_ = mgr;
        stage_ = Stage::pvs_p2;
        if (!pvs_logged_) {
            pvs_logged_ = true;
            if (note && note->empty()) {
                *note = "streaming: multi-anchor PreComputedCulling PVS active for P1+P2";
            }
        }
        CoopPuppet::Call c;
        c.function = main_base + addr::kAddPreComputedCullingBasePos;
        c.x[0] = mgr;
        c.x[1] = scratch_;
        return c;
    }

    bool AreaGuarded() const { return area_guarded_ || rooms_.Held(); }
    std::uint64_t Scratch() const { return scratch_; }

private:
    bool GuardAreaCulling(std::uint64_t main_base, const ReadFn& read, const WriteFn& write,
                          const Want* pair, std::string* note) {
        std::uint64_t scene = 0, comps = 0, arr = 0, ac = 0, vtable = 0;
        std::uint32_t count = 0;
        if (!read(main_base + addr::kSceneModulePtr, &scene, sizeof scene) || scene < addr::kMinValidPtr) return false;
        if (!read(scene + addr::kSceneComps, &comps, sizeof comps) || comps < addr::kMinValidPtr) return false;
        if (!read(comps + addr::kCompsCount, &count, sizeof count) || count < addr::kAreaCullingMinCount) return false;
        if (!read(comps + addr::kCompsArray, &arr, sizeof arr) || arr < addr::kMinValidPtr) return false;
        if (!read(arr + addr::kAreaCullingSlotOff, &ac, sizeof ac) || ac < addr::kMinValidPtr) return false;
        if (!read(ac, &vtable, sizeof vtable) || vtable != main_base + addr::kAreaCullingMgrVtable) return false;

        rooms_.Step(ac, pair, read, write, note);
        if (!pair) return true;
        const std::uint32_t nan = addr::kNanSentinel;
        const std::uint64_t zero_ring = 0;
        const bool ok1 = write(ac + addr::kAreaCullingPos, &nan, sizeof nan);
        const bool ok2 = write(ac + addr::kAreaCullingHeadCount, &zero_ring, sizeof zero_ring);
        return ok1 && ok2;
    }

    enum class Stage : std::uint8_t { idle, allocating, pvs_p2, pvs_p1 };
    Switches sw_;
    Stage stage_ = Stage::idle;
    std::uint64_t main_base_ = 0;
    std::uint64_t scratch_ = 0;
    std::uint64_t pvs_mgr_ = 0;
    bool alloc_failed_ = false;
    OccupiedRooms rooms_;
    bool area_guarded_ = false;
    bool pvs_logged_ = false;
};

inline Runner& TheRunner() {
    static Runner r;
    return r;
}

// Layer 3: Pre-voidout floor-loss rescue when P2 is far from P1 and suddenly plunges far below her last grounded Y.
class FloorRescue {
public:
    explicit FloorRescue(Switches sw = Switches::FromEnv()) : sw_(sw) {}

    struct In {
        bool active = false;
        bool tandem = false;
        std::string scene;
        Vec3 p1{};
        Vec3 p2{};
        std::optional<Vec3> safe_p1;  // grounded anchor (e.g. beside Epona when P1 is mounted)
        bool approaching_lava = false;
    };
    struct Out {
        std::optional<Vec3> warp_p2;
        std::string note;
    };

    Out Step(const In& in) {
        Out out;
        if (!sw_.floor_rescue || !in.active || in.tandem || !Finite3(in.p1) || !Finite3(in.p2)) {
            Reset();
            return out;
        }
        if (!scene_.empty() && !in.scene.empty() && in.scene != scene_) {
            Reset();
        }
        scene_ = in.scene;
        if (cooldown_ > 0) --cooldown_;

        if (have_last_) {
            const float hstep = std::hypot(in.p2[0] - last_pos_[0], in.p2[2] - last_pos_[2]);
            if (hstep > 8.0f) {
                // Horizontal warp/teleport (not a vertical plunge through missing floor): re-establish grounded Y.
                have_grounded_ = false;
                steady_ = 0;
            } else {
                const float dy = std::fabs(in.p2[1] - last_pos_[1]);
                if (dy < 0.15f) {
                    if (++steady_ >= 5) {
                        grounded_y_ = in.p2[1];
                        have_grounded_ = true;
                    }
                } else {
                    steady_ = 0;
                }
            }
        }
        last_pos_ = in.p2;
        have_last_ = true;

        if (have_grounded_ && cooldown_ == 0) {
            const float d = Dist3(in.p1, in.p2);
            const float drop = grounded_y_ - in.p2[1];
            // Let a real lava fall reach the event gate. If the floor actually
            // went missing, the band ends below the lava and rescue resumes.
            if (d > sw_.floor_rescue_dist && drop > sw_.floor_drop && !in.approaching_lava) {
                const Vec3 dst = (in.safe_p1 && Finite3(*in.safe_p1)) ? *in.safe_p1 : in.p1;
                out.warp_p2 = Vec3{dst[0], dst[1] + 0.05f, dst[2]};
                out.note = "streaming: floor-loss rescue warped P2 back beside P1 (dropped " +
                           std::to_string(static_cast<int>(std::lround(drop))) + " m at " +
                           std::to_string(static_cast<int>(std::lround(d))) + " m separation)";
                have_grounded_ = false;
                steady_ = 0;
                cooldown_ = 60;
            }
        }
        return out;
    }

    void Reset() {
        have_last_ = false;
        have_grounded_ = false;
        steady_ = 0;
        cooldown_ = 0;
    }

private:
    Switches sw_;
    std::string scene_;
    bool have_last_ = false;
    bool have_grounded_ = false;
    Vec3 last_pos_{};
    float grounded_y_ = 0.0f;
    int steady_ = 0;
    int cooldown_ = 0;
};

}  // namespace CoopLocalStreaming
