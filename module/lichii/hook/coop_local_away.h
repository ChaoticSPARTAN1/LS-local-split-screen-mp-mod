// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op: when an extra player's Link is away, and how it comes back (ChaoticSPARTAN1, 2026-11-15).
//
// - Its controller is lost (unplugged, flat battery): the Link stands still (CoopLocalPad's idle controller) and its
//   view says to reconnect the controller. After kHideAfterS it hides: it is not made (the puppet Director deletes it)
//   and waits beside player 1. When the controller is back it is made again beside player 1, with the teleport
//   effect's arrival (PLAN-teleport-fx.md, CoopWarpFx: Kind::arrive).
// - A cutscene: it hides at once and comes back beside player 1, with the arrival, when the cutscene ends.
//
// One Seat per extra player, stepped on the calc thread. Plain logic, tested without a game; the game side leaves a
// hidden seat out of the Director's targets and asks for the arrival effect (wiring: splitscreen/patches).
#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace CoopLocalAway {

inline constexpr double kHideAfterS = 30.0;

enum class Why : std::uint8_t { here, lost_pad, cutscene };

struct In {
    bool lost = false;       // its controller is gone (CoopLocalGame: Extra::lost or retake_failed)
    bool cutscene = false;   // an event plays (Longshot's [[0x84c9e090]+104] != 0)
};

struct Out {
    bool message = false;   // "reconnect the controller" on its view (drawn in the game's own style, later)
    bool hidden = false;    // not made: left out of the Director's targets
    bool arrive = false;    // this frame it comes back beside player 1: the arrival effect
    Why why = Why::here;    // why it is hidden (here when it is not)
    bool operator==(const Out&) const = default;
};

// LICHII_COOP_LOCAL_AWAY=0: never hidden (the message still shows; a cutscene leaves it standing).
inline bool AwayOn(const char* value = std::getenv("LICHII_COOP_LOCAL_AWAY")) {
    return value == nullptr || std::strcmp(value, "0") != 0;
}

// Cutscene-end settle frames before unhiding extra players: avoids mid-chain spawns between back-to-back cutscenes and
// lets player 1's post-cutscene position settle. Off-switch: LICHII_COOP_LOCAL_CUTSCENE_SETTLE=0.
inline constexpr int kCutsceneSettleFrames = 10;
inline int CutsceneSettleFrames(const char* value = std::getenv("LICHII_COOP_LOCAL_CUTSCENE_SETTLE")) {
    if (value == nullptr) return kCutsceneSettleFrames;
    if (std::strcmp(value, "0") == 0 || std::strcmp(value, "off") == 0) return 0;
    char* end = nullptr;
    const long n = std::strtol(value, &end, 10);
    if (end == value || *end != '\0' || n < 0 || n > 120) return kCutsceneSettleFrames;
    return static_cast<int>(n);
}

class Seat {
public:
    explicit Seat(bool on = true, int cutscene_settle = 0)
        : on_(on), cutscene_settle_(cutscene_settle > 0 ? cutscene_settle : 0) {}

    Out Step(double now_s, const In& in) {
        Out out;
        out.message = in.lost;
        if (in.lost && !lost_) lost_since_ = now_s;
        lost_ = in.lost;
        const bool long_lost = in.lost && now_s - lost_since_ >= kHideAfterS;
        bool hide = on_ && (in.cutscene || long_lost);
        if (hide) {
            settle_ = 0;
            out.hidden = true;
            out.why = long_lost ? Why::lost_pad : Why::cutscene;
        } else if (hidden_ && why_ == Why::cutscene && on_ && cutscene_settle_ > 0 && settle_ < cutscene_settle_) {
            settle_++;
            hide = true;
            out.hidden = true;
            out.why = Why::cutscene;
        } else if (hidden_) {
            settle_ = 0;
            out.arrive = true;   // (back: made again beside player 1)
        }
        hidden_ = hide;
        why_ = out.why;
        return out;
    }
    void Reset() { lost_ = hidden_ = false; settle_ = 0; why_ = Why::here; }

private:
    bool on_;
    int cutscene_settle_ = 0;
    int settle_ = 0;
    bool lost_ = false, hidden_ = false;
    Why why_ = Why::here;
    double lost_since_ = 0.0;
};

}  // namespace CoopLocalAway
