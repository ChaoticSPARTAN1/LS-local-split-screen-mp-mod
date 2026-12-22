// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the cameras around a pause (stream p1camlock, round M13a k-02 and k-05..k-12). Credit: ChaoticSPARTAN1.
//
// 1. Player 2's right stick belongs to the open menu, not to its world camera. Player 2's own camera (FollowCam,
//    coop_hookshot.cpp LocalAltStep) read its pad every frame, also while the pause screen was open, so the right stick
//    meant for the pause close-up (merged into player 1's pad, coop_local_menu_merge.h) also turned player 2's world
//    camera behind the menu (M13a k-02). While the picture is whole (a menu, the pause screen, a cutscene or a load:
//    Game::SplitNow false) its camera gets no right stick and no ZL; the left stick and its feet still count, so it
//    follows its Link as before. LICHII_COOP_LOCAL_CAM2_MENU_HOLD=0: off (its stick turns it at any time, as before).
//
// 2. A split the renderer did not take back is noticed and made again. Rounds M13a, C2-C6: when a pause closes, the
//    views split again and the game's scene goes from the whole picture's size (1536x864) to player 1's part's
//    (768x864). About one close in eight, the Longshot POC renderer's split keep never picks the new scene up: its
//    log has no "768x864" line after "views: split", and it upscales the picture without the keep (its "typed upscale
//    helper" stands in). Each half then shows a wrong picture: the M13a "fixed low shot" over the stream, or in C3 a
//    view from inside a Link with only its shadow. It lasted until the next pause, whose own whole/split change put the
//    keep back. Proven in C3 (pause Saria off), C4 (HUD anchors off) and C5 (ChaoticSPARTAN1's installed 8d4dbc78), so it is not
//    pausedraw's or hudfit's. The renderer's depth probe (hos_coop_local_view_probe) comes from that same keep, once
//    per player 2 frame; in every bad state it stopped (M13a's frozen "probes 2249", C3's "probes 1726"). So: once the
//    probe was seen in this session, a split with player 2's camera live and no probe for kQuietS is a split the
//    renderer did not take, and the views go whole for kKickFrames frames and split again, as a pause does.
//    kMostKicks in a row at most; any probe ends the run. LICHII_COOP_LOCAL_VIEW_WATCH=0: off.
//
// Standard C++ only, so the tests build it.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>

namespace CoopLocalP1Cam {

struct Switches {
    bool menu_hold = true;   // LICHII_COOP_LOCAL_CAM2_MENU_HOLD=0: off
    bool watch = true;       // LICHII_COOP_LOCAL_VIEW_WATCH=0: off

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0);
        };
        Switches s;
        s.menu_hold = !off("LICHII_COOP_LOCAL_CAM2_MENU_HOLD");
        s.watch = !off("LICHII_COOP_LOCAL_VIEW_WATCH");
        return s;
    }
};

// Switch NpadButton ZL (bit 8), as coop_local_cam2.h reads it.
inline constexpr std::uint64_t kZl = 1ull << 8;

// Player 2's sticks and buttons for its own camera this frame: unchanged while split; while whole, the right stick
// (sticks 2 and 3) at rest and ZL up. Returns true when something was held back.
inline bool HoldWhileWhole(const Switches& s, bool split, std::optional<std::array<std::int32_t, 4>>& sticks,
                           std::uint64_t& buttons) {
    if (!s.menu_hold || split) return false;
    bool held = (buttons & kZl) != 0;
    buttons &= ~kZl;
    if (sticks) {
        held = held || (*sticks)[2] != 0 || (*sticks)[3] != 0;
        (*sticks)[2] = 0;
        (*sticks)[3] = 0;
    }
    return held;
}

// ---- 2. The split the renderer did not take back ----------------------------------------------------------------
inline constexpr double kQuietS = 1.5;      // no probe for this long after the split (or the last probe): not taken
inline constexpr int kKickFrames = 15;      // the first kick's frames whole (about 0.3 s), then split again
// Each further kick in a row twice as long, up to 120 frames (about 2.5 s, as short as a pause that always fixed it):
// 15, 30, 60, 120, 120. (Round C8: 15-frame kicks fixed about half the bad splits at once.)
inline constexpr int KickFrames(int kick) {
    return kick <= 1 ? kKickFrames : kick == 2 ? 2 * kKickFrames : kick == 3 ? 4 * kKickFrames : 8 * kKickFrames;
}
inline constexpr double kAfterKickS = 2.0;  // the next look after a kick has ended (the split comes back first)
inline constexpr int kMostKicks = 5;        // kicks with no probe between them, then it waits for a probe

// The renderer's depth probes so far (hos_coop_local_view_probe, the renderer's thread).
inline std::atomic<std::uint64_t>& Probes() {
    static std::atomic<std::uint64_t> n{0};
    return n;
}

class Watch {
public:
    struct In {
        double now_s = 0;
        bool split = false;          // Game::SplitNow
        bool p2_camera = false;      // player 2's camera is answered on its builds (alternate frames, a look)
        std::uint64_t probes = 0;    // probes the renderer gave so far (any part)
    };
    enum class Act { none, kick, gave_up };
    Act Step(const Switches& s, const In& in) {
        if (in.probes != probes_) {   // (the renderer's keep runs: healthy)
            probes_ = in.probes;
            if (in.split && in.p2_camera) seen_ = true;
            last_ = in.now_s;
            kicks_ = 0;
            gave_up_ = false;
        }
        if (!s.watch || !in.split || !in.p2_camera) {
            since_ = -1.0;
            return Act::none;
        }
        if (since_ < 0) since_ = in.now_s;   // (a new split)
        if (!seen_ || gave_up_ || in.now_s < next_) return Act::none;
        const double from = last_ > since_ ? last_ : since_;
        if (in.now_s - from < kQuietS) return Act::none;
        if (kicks_ >= kMostKicks) {
            gave_up_ = true;
            return Act::gave_up;
        }
        kicks_++, total_++;
        next_ = in.now_s + kAfterKickS + KickFrames(kicks_) / 50.0;
        return Act::kick;
    }
    int Kicks() const { return total_; }
    int InARow() const { return kicks_; }   // (this kick's place in the run: KickFrames)

private:
    std::uint64_t probes_ = 0;
    bool seen_ = false;      // a probe came while split: this renderer gives them
    double last_ = -1.0;     // the last probe's time
    double since_ = -1.0;    // this split's start (-1: not split)
    double next_ = 0.0;
    int kicks_ = 0;          // kicks since the last probe
    int total_ = 0;
    bool gave_up_ = false;
};

}  // namespace CoopLocalP1Cam
