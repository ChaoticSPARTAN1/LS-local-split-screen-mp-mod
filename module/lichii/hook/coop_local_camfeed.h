// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the per-player camera feed (Coop/plans/split-architecture/03-plan-final.md sections 3, 5.1, 5.2, 7.2,
// 10; Coop/plans/SPLIT-CONTRACT.md sections 2 and 6). Credit: ChaoticSPARTAN1.
//
// The calc thread publishes each extra player's camera pose; the view-build thread answers the game's view builds
// from the latest pose. One feed for both routes:
// - native: layer 1's camera asks through hos_coop_view2(view, ...): AnswerOther;
// - alternate frames: the gameplay view asks through hos_coop_view(...): AnswerGameplay, every other build.
//
// WHO A BUILD BELONGS TO is decided here, where the camera is answered, and handed on as a BuildNote (to the FSR 4
// stream's stamp code once that is in the build). The uniform fill never re-derives the player from an eye distance.
// This file does not stamp, jitter or encode anything.
//
// THE PLAN IS LATCHED ONCE PER BUILD: the answer functions read the plan once and put what the build needs (player,
// stamped or squeezed, cut, the rect for the ratio) into the note. The ratio hook and the fill use that note. A plan
// stepped between a build and its fill changes nothing for that build.
//
// Against the plan's stub: the pose is PUBLISHED to the feed (Publish), it is not stepped by a second FollowCam in
// here. integration8's camera for player 2 (CoopLocalCam2::Driver with the pull-in, the menu hold and the spawn yaw)
// stays the one camera; StepAndPublish with an own FollowCam is kept for tests and for a build without that driver.
//
// Plain logic: tests/lichii/local_camfeed_test.cpp.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string_view>
#include <utility>

#include "coop_local_split.h"     // FollowCam, CamIn
#include "coop_local_viewmgr.h"   // Plan, Route, Screen

namespace CoopLocalCamFeed {

using Vec3 = std::array<double, 3>;
inline constexpr int kPlayers = 2;

// One player's camera at one moment.
struct Pose {
    Vec3 eye{}, target{};
    double yaw = 0.0;
    float fov_y = 0.0f;         // radians; 0 = "none of its own": the native driver then keeps the LATCHED angle of
                                // ordinary play (plan 7.2), never player 1's live angle
    std::uint64_t seq = 0;      // +1 per publish
    std::uint64_t frame = 0;    // the calc frame it was stepped in
    bool cut = false;           // the camera jumped (return to split after an event, scene change, recentre)
    bool valid = false;
};

// What one view build was answered as.
struct BuildNote {
    int player = -1;                // 0, 1; -1: not ours (a reflection, a portrait, a whole frame): nothing is noted
    bool replaced = false;          // eye / target were written
    bool stamp = false;             // this build may be stamped (unsqueezed + view code): the latched plan is Split,
                                    // its route is Native or Alt and the plan asks for stamped builds
    bool cut = false;               // the player's camera does not continue its last build (the code's cut bit)
    bool preroll = false;           // the latched plan's phase is Entering (HUD still whole on this frame)
    CoopLocalViewMgr::Route route = CoopLocalViewMgr::Route::None;   // the latched plan's route
    Vec3 eye{};                     // the build's eye, for the latch's match at the fill (1 cm)
    bool has_eye = false;
    std::uint64_t fill_hint = 0;    // native only: the view object, for the latch's address key
    std::uint64_t calc_frame = 0;   // the module's frame number: the jitter index on native
    std::uint32_t generation = 0;   // the latched plan's
    CoopLocalLayout::Rect rect{};   // the latched plan's rect of this player: the ratio hook's input
    int out_w = 0, out_h = 0;
};

struct Switches {
    bool step_at_build = false;     // LICHII_COOP_LOCAL_CAM_AT_BUILD=1
    int alt_hold = 0;               // LICHII_COOP_LOCAL_ALT_HOLD=1/2: every alternate-frame build is that player's
                                    // (measurement G-REF: the reference still of player 2's pose)
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return static_cast<const char*>(std::getenv(n));
    }) {
        Switches s;
        if (const char* v = get("LICHII_COOP_LOCAL_CAM_AT_BUILD")) s.step_at_build = std::string_view(v) == "1";
        if (const char* v = get("LICHII_COOP_LOCAL_ALT_HOLD")) {
            if (std::string_view(v) == "1") s.alt_hold = 1;
            else if (std::string_view(v) == "2") s.alt_hold = 2;
        }
        return s;
    }
};

class Feed {
public:
    using PlanFn = std::function<CoopLocalViewMgr::Plan()>;
    explicit Feed(Switches s = Switches::FromEnv(), PlanFn latest = [] { return CoopLocalViewMgr::Manager().Latest(); })
        : sw_(s), latest_(std::move(latest)) {}

    // ---- CALC thread ----------------------------------------------------------------------------------------------
    // Player `player`'s pose of this calc frame (1: player 2). Post: Latest(player) returns it with seq grown by 1.
    // Twin test (`twin`, player 1 only): what is published is player 1's last BUILT pose, bit for bit. That pose is
    // one frame old, so the two views are the same picture only with a still camera (gate G-TWIN says so). With
    // step_at_build the pose is copied at view 1's build instead and the twin also holds while the camera moves.
    void Publish(int player, Pose pose, bool twin = false) {
        if (player < 0 || player >= kPlayers) return;
        twin_.store(twin && player == 1, std::memory_order_release);
        if (twin && player == 1) {
            const Pose built = built_p1_.Read();
            if (built.valid) {
                const std::uint64_t frame = pose.frame;
                pose = built, pose.frame = frame, pose.cut = false;
            }
        }
        pose.seq = ++seq_[static_cast<std::size_t>(player)];
        slot_[static_cast<std::size_t>(player)].Write(pose);
    }
    // The same from an own FollowCam (tests; a build without CoopLocalCam2::Driver). `cut` forces Pose::cut and
    // resets the camera behind the Link.
    void StepAndPublish(std::uint64_t frame, double dt, const CoopLocalSplit::CamIn& in, bool cut, bool twin) {
        if (cut) cam_.Reset();
        const CoopLocalSplit::CamOut out = cam_.Step(dt, in);
        Pose p;
        p.eye = out.eye, p.target = out.target, p.yaw = out.yaw, p.frame = frame, p.cut = cut, p.valid = true;
        Publish(1, p, twin);
    }
    // Player `player` has no camera now (its Link is gone): its builds are not answered.
    void Clear(int player) {
        if (player < 0 || player >= kPlayers) return;
        Pose none;
        none.seq = ++seq_[static_cast<std::size_t>(player)];
        slot_[static_cast<std::size_t>(player)].Write(none);
    }

    // Layer 1's camera object (guest address), once the native driver made it; 0 clears. CALC thread.
    void SetNativeCamera(std::uint64_t view_address) { native_camera_.store(view_address, std::memory_order_release); }
    void SetCalcFrame(std::uint64_t frame) { calc_frame_.store(frame, std::memory_order_release); }

    // ---- VIEW thread (the game's thread at the view build) ---------------------------------------------------------
    // The gameplay view (hos_coop_view). Pre: eye/target hold the game's own values, or are null.
    // Post: reads the plan ONCE, then:
    // - plan Whole: {player -1}: nothing replaced, nothing noted;
    // - route Native while Split: {player 0, replaced false, stamp per the plan, rect = the plan's rect[0]} (player
    //   1 keeps the game camera; the rect feeds Ratio() below, which must answer on native too);
    // - route Alt / Poc while Split: phase Entering -> {player 1, replaced, preroll} (the first build after an event
    //   is player 2's); Steady -> the players in turn, starting with player 1 after an Entering frame and with
    //   player 2 otherwise (today's order), player 2's builds replaced with Latest(1). The turn restarts whenever
    //   the plan's generation changes. A build that would be player 2's while it has no valid pose is player 1's.
    //   alt_hold forces the player.
    BuildNote AnswerGameplay(std::uint64_t projection, double eye[3], double target[3]) {
        (void)projection;
        const CoopLocalViewMgr::Plan plan = latest_();   // (the ONE read of this build)
        BuildNote n;
        n.generation = plan.generation;
        n.route = plan.route;
        n.calc_frame = calc_frame_.load(std::memory_order_acquire);
        n.out_w = plan.out_w, n.out_h = plan.out_h;
        if (eye != nullptr && target != nullptr) {   // (player 1's built pose, for the twin test)
            Pose built;
            for (int i = 0; i < 3; i++) built.eye[static_cast<std::size_t>(i)] = eye[i], built.target[static_cast<std::size_t>(i)] = target[i];
            built.yaw = CoopLocalSplit::YawOf(built.eye, built.target);
            built.valid = true;
            built_p1_.Write(built);
        }
        using CoopLocalViewMgr::Phase;
        using CoopLocalViewMgr::Route;
        using CoopLocalViewMgr::Screen;
        if (plan.screen != Screen::Split || plan.route == Route::None) {
            turn_started_ = false;
            return Keep(n);
        }
        int player = 0;
        if (plan.route != Route::Native) {
            if (!turn_started_ || plan.generation != turn_generation_) {
                next_player_ = last_preroll_ ? 0 : 1;
                turn_started_ = true, turn_generation_ = plan.generation;
            }
            if (plan.phase == Phase::Entering) player = 1, next_player_ = 0;
            else player = next_player_, next_player_ = 1 - next_player_;
            if (sw_.alt_hold == 1 || sw_.alt_hold == 2) player = sw_.alt_hold - 1;
            n.preroll = plan.phase == Phase::Entering;
        } else {
            turn_started_ = false;
        }
        last_preroll_ = n.preroll;
        Pose pose;
        if (player == 1) {
            pose = slot_[1].Read();
            if (!pose.valid || eye == nullptr || target == nullptr) player = 0;   // (no camera for player 2: player 1's)
        }
        n.player = player;
        n.rect = plan.rect[static_cast<std::size_t>(player)];
        n.stamp = plan.stamped && (plan.route == Route::Native || plan.route == Route::Alt);
        n.cut = plan.cut;
        if (player == 1) {
            for (int i = 0; i < 3; i++) eye[i] = pose.eye[static_cast<std::size_t>(i)], target[i] = pose.target[static_cast<std::size_t>(i)];
            n.replaced = true;
            n.cut = n.cut || pose.cut;
        }
        if (eye != nullptr) {
            for (int i = 0; i < 3; i++) n.eye[static_cast<std::size_t>(i)] = eye[i];
            n.has_eye = true;
        }
        return Keep(n);
    }

    // Any other LookAtCamera view (hos_coop_view2).
    // Post: view == the native camera && the plan is Split by Native && player 2 has a pose: its pose written,
    // {player 1, replaced, stamp per the plan, fill_hint = view}. Anything else: {player -1}; reflection views and
    // the like stay the game's and are counted (round N1r, plan 7.3 "water reflection").
    BuildNote AnswerOther(std::uint64_t view, double eye[3], double target[3]) {
        using CoopLocalViewMgr::Route;
        using CoopLocalViewMgr::Screen;
        BuildNote n;
        const std::uint64_t mine = native_camera_.load(std::memory_order_acquire);
        if (view == 0 || view != mine || eye == nullptr || target == nullptr) {
            reflections_.fetch_add(1, std::memory_order_relaxed);
            return n;
        }
        const CoopLocalViewMgr::Plan plan = latest_();   // (the ONE read of this build)
        n.generation = plan.generation;
        n.route = plan.route;
        n.calc_frame = calc_frame_.load(std::memory_order_acquire);
        n.out_w = plan.out_w, n.out_h = plan.out_h;
        if (plan.screen != Screen::Split || plan.route != Route::Native) return n;
        Pose pose = slot_[1].Read();
        if (twin_.load(std::memory_order_acquire) && sw_.step_at_build) {
            const Pose built = built_p1_.Read();
            if (built.valid) pose = built;
        }
        if (!pose.valid) return n;
        for (int i = 0; i < 3; i++) eye[i] = pose.eye[static_cast<std::size_t>(i)], target[i] = pose.target[static_cast<std::size_t>(i)];
        n.player = 1;
        n.replaced = true;
        n.stamp = plan.stamped;
        n.cut = plan.cut || pose.cut;
        n.eye = pose.eye, n.has_eye = true;
        n.fill_hint = view;
        n.rect = plan.rect[1];
        other_calls_.fetch_add(1, std::memory_order_relaxed);
        return n;
    }

    // A gameplay build that is not answered by the feed (today's squeezed route, a whole frame): the thread's note
    // is emptied, so the ratio hook of that build finds nothing of an earlier one.
    void NotMine() { Keep(BuildNote{}); }

    // The note of the last gameplay build on this thread (the ratio hook runs inside the same build, after
    // hos_coop_view: patch 0026's site at main+0x4c5334). nullptr before any build on this thread.
    const BuildNote* Current() const {
        const Kept& k = Slot();
        return k.owner == this ? &k.note : nullptr;
    }

    // ---- any thread ------------------------------------------------------------------------------------------------
    Pose Latest(int player) const {
        return player >= 0 && player < kPlayers ? slot_[static_cast<std::size_t>(player)].Read() : Pose{};
    }
    std::uint64_t OtherCalls() const { return other_calls_.load(std::memory_order_relaxed); }      // (watchdog, N4)
    std::uint64_t ReflectionBuilds() const { return reflections_.load(std::memory_order_relaxed); }

private:
    // One writer, any reader.
    struct Seq {
        void Write(const Pose& p) {
            seq.fetch_add(1, std::memory_order_acq_rel);
            std::memcpy(static_cast<void*>(&pose), static_cast<const void*>(&p), sizeof pose);
            seq.fetch_add(1, std::memory_order_release);
        }
        Pose Read() const {
            Pose out;
            for (;;) {
                const std::uint32_t a = seq.load(std::memory_order_acquire);
                if (a & 1u) continue;
                std::memcpy(static_cast<void*>(&out), static_cast<const void*>(&pose), sizeof out);
                if (seq.load(std::memory_order_acquire) == a) return out;
            }
        }
        std::atomic<std::uint32_t> seq{0};
        Pose pose{};
    };
    struct Kept {
        const Feed* owner = nullptr;
        BuildNote note{};
    };
    static Kept& Slot() {
        thread_local Kept k;
        return k;
    }
    BuildNote Keep(const BuildNote& n) {
        Kept& k = Slot();
        k.owner = this, k.note = n;
        return n;
    }

    Switches sw_;
    PlanFn latest_;
    CoopLocalSplit::FollowCam cam_;
    std::array<Seq, kPlayers> slot_{};
    std::array<std::uint64_t, kPlayers> seq_{};   // (calc thread)
    Seq built_p1_;                                // (written on the view thread: player 1's last built pose)
    // (the view-build thread's turn on the alternate routes)
    bool turn_started_ = false, last_preroll_ = false;
    std::uint32_t turn_generation_ = 0;
    int next_player_ = 1;
    std::atomic<bool> twin_{false};
    std::atomic<std::uint64_t> native_camera_{0}, calc_frame_{0};
    std::atomic<std::uint64_t> other_calls_{0}, reflections_{0};
};

inline Feed& TheFeed() {
    static Feed f;
    return f;
}

// VIEW thread: hos_coop_local_view_ratio (patch 0026's site, main+0x4c5334). The CPU projection's ratio for the
// GAMEPLAY view build (the projection matrix and the culling read it).
//
// Rule (proven: the gameplay view build stores the camera's own ratio into layer 0's projection +0xb0 at EVERY
// build, image main+0x4c5334..0x4c533c, after calc): whatever the native driver wrote for layer 0 on calc is
// overwritten before the frame is drawn. This hook is therefore the ONLY place layer 0's ratio can be set:
//   note != null, note->player >= 0 (the latched plan was Split, any route):   *ratio = rect.w / rect.h
//   note == null, player -1 (the latched plan was Whole), or an empty rect:    *ratio untouched
// Returns whether it answered. Without this rule view 0 would be drawn 16:9 into a half rect on native, be classed
// WHOLE by the renderer's shape check, and two coded cameras would never arrive.
inline bool Ratio(const BuildNote* note, std::uint64_t projection, float* ratio) {
    (void)projection;
    if (note == nullptr || ratio == nullptr || note->player < 0) return false;
    const float r = CoopLocalLayout::Ratio(note->rect);
    if (!(r > 0.0f)) return false;
    *ratio = r;
    return true;
}

}  // namespace CoopLocalCamFeed
