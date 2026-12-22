// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: one whole picture from a scene change's event to its load (ledger B080). Credit: ChaoticSPARTAN1.
//
// What went wrong (every two-player scene change in the logs, 164 of 164 taken through a loading zone): the game's
// own scene-change event made the picture whole, and then, in about a fifth of a second before the load,
//   1. the game set up its loading fade (UILoadingFadeScreen, vtable main+0x4be7b30, one of the four keep-whole
//      canvases). CoopLocalSplit::MenuWatch counts every keep-whole canvas as "a menu is open" for three frames, so
//      for those frames the moment was "a menu or the pause screen": player 2's pad was merged into player 1's and the
//      pause close-up's manager saw "a menu opened";
//   2. the event flag dropped two to four frames before the game's load flag rose. In that gap nothing said "whole":
//      the views split again, the HUD was fitted into player 1's view and put back, and player 2 "came back": its
//      target went back to the Director for the frames right before the scene was taken down.
//
// The fix, three small parts, each with its own off-switch:
// - Fade: the loading fade's set-up is not a menu (FadeWatch counts it instead of MenuWatch).
// - Bridge: from that set-up on, a scene change is under way. While its event still plays nothing changes (the event
//   keeps the picture whole). Once the event has ended and until the load begins (the game's load flag, no Link to
//   read, or a new scene), the picture stays whole (CoopLocalMoments::Why::leaving). A load that does not come within
//   `frames` frames ends the bridge: the usual rules again, and a log line that says so.
// - Hide: an extra player that the event hid stays hidden over the bridge and the load, so its target is not handed
//   back a few frames before the scene goes (after a long event the Director has deleted its Player by then, and
//   would be asked to make it again). An extra player the event did not hide (its own talk or door) is left alone.
//
// Off-switches, read once. Unset or anything but "0": on. Nothing here acts unless the split is wanted (two or more
// views); single player and the plain co-op launch never reach it.
//   LICHII_COOP_LOCAL_LEAVE=0          all three off (as before)
//   LICHII_COOP_LOCAL_LEAVE_FADE=0     the loading fade's set-up counts as a menu canvas again
//   LICHII_COOP_LOCAL_LEAVE_BRIDGE=0   no bridge: the views split again between the event's end and the load
//   LICHII_COOP_LOCAL_LEAVE_HIDE=0     an extra player comes back at the event's end, as before
//   LICHII_COOP_LOCAL_LEAVE_FRAMES=<1 to 600>   the longest bridge, in calc frames (60)
//   LICHII_COOP_LOCAL_LEAVE_PROBE=0    no log lines about keep-whole screens (log only)
//
// Standard C++ only, so the tests build it.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>

namespace CoopLocalLeave {

// The four screens that keep the whole picture (CoopLocalSplit::kKeepCanvases, Longshot's nx2/oot_wide.py
// KEEP_VTABLES), by the class each vtable's factory makes.
inline constexpr std::uint64_t kQuickSwapBackdrop = 0x80020000 + 0x4bed098;   // UIShortCutBGScreen
inline constexpr std::uint64_t kCommonScreen = 0x80020000 + 0x4be4fb0;        // UICommonScreen (pause, system menus)
inline constexpr std::uint64_t kEventFadeScreen = 0x80020000 + 0x4be61c8;     // UIEventFadeScreen
inline constexpr std::uint64_t kLoadingFadeScreen = 0x80020000 + 0x4be7b30;   // UILoadingFadeScreen
inline const char* KeepName(std::uint64_t vtable) {
    switch (vtable) {
    case kQuickSwapBackdrop: return "the quick swap's backdrop";
    case kCommonScreen: return "a pause or system menu's backdrop";
    case kEventFadeScreen: return "the event fade";
    case kLoadingFadeScreen: return "the loading fade";
    default: return "not a keep-whole screen";
    }
}

inline constexpr int kFrames = 60;       // the longest bridge (the gap was 2 to 4 frames in every logged scene change)
inline constexpr int kFramesMost = 600;
// The fade stays "a scene change under way" this long while its event still plays (a fade that no load follows).
inline constexpr int kArmedMost = 900;

struct Switches {
    bool fade = true;     // LICHII_COOP_LOCAL_LEAVE_FADE
    bool bridge = true;   // LICHII_COOP_LOCAL_LEAVE_BRIDGE
    bool hide = true;     // LICHII_COOP_LOCAL_LEAVE_HIDE
    bool probe = true;    // LICHII_COOP_LOCAL_LEAVE_PROBE
    int frames = kFrames; // LICHII_COOP_LOCAL_LEAVE_FRAMES

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        Switches s;
        s.fade = !off("LICHII_COOP_LOCAL_LEAVE_FADE");
        s.bridge = !off("LICHII_COOP_LOCAL_LEAVE_BRIDGE");
        s.hide = !off("LICHII_COOP_LOCAL_LEAVE_HIDE");
        s.probe = !off("LICHII_COOP_LOCAL_LEAVE_PROBE");
        if (const char* v = get("LICHII_COOP_LOCAL_LEAVE_FRAMES"); v != nullptr && *v != '\0') {
            char* end = nullptr;
            const long n = std::strtol(v, &end, 10);
            if (end != v && *end == '\0' && n >= 1 && n <= kFramesMost) s.frames = static_cast<int>(n);
        }
        if (off("LICHII_COOP_LOCAL_LEAVE")) s.fade = s.bridge = s.hide = false;
        if (!s.bridge) s.hide = false;   // (the hide follows the bridge: without it nothing says how long)
        return s;
    }
};

// The loading fade's set-ups, counted. Canvas comes on the canvas's thread (patch 0024's HUD site, which runs once
// when a screen is set up); the calc thread reads the count. A count, not a frame number: a set-up is never missed
// or seen twice, however the two threads' frames fall.
class FadeWatch {
public:
    void Canvas(std::uint64_t vtable) {
        if (vtable == kLoadingFadeScreen) count_.fetch_add(1, std::memory_order_relaxed);
    }
    std::uint64_t Count() const { return count_.load(std::memory_order_relaxed); }

private:
    std::atomic<std::uint64_t> count_{0};
};

// Whether a keep-whole canvas still counts as a menu canvas for MenuWatch: everything but the loading fade, and that
// one too with the switch off or while no split is wanted (`live` false: single player, plain co-op; as before).
inline bool CountsAsMenu(const Switches& s, bool live, std::uint64_t vtable) {
    return !(s.fade && live && vtable == kLoadingFadeScreen);
}

// The menu canvases' watch (CoopLocalSplit::MenuWatch) with the loading fade taken out while a split is wanted. It has
// the calls of the watch it wraps, so the HUD site's and the calc thread's lines stay as they are. Canvas comes on the
// canvas's thread, everything else on the calc thread.
template <class Watch>
class Menus {
public:
    explicit Menus(Switches s = {}) : s_(s) {}
    void Canvas(std::uint64_t vtable, std::uint64_t frame) {
        fades_.Canvas(vtable);
        if (vtable == kQuickSwapBackdrop || vtable == kCommonScreen || vtable == kEventFadeScreen || vtable == kLoadingFadeScreen) {
            keep_last_.store(vtable, std::memory_order_relaxed);
            keeps_.fetch_add(1, std::memory_order_relaxed);
        }
        if (CountsAsMenu(s_, live_.load(std::memory_order_relaxed), vtable)) watch_.Canvas(vtable, frame);
    }
    bool Open(std::uint64_t frame) const { return watch_.Open(frame); }
    void Live(bool split_wanted) { live_.store(split_wanted, std::memory_order_relaxed); }
    std::uint64_t Fades() const { return fades_.Count(); }
    // The keep-whole screens set up so far and the last one's vtable, for the log.
    std::uint64_t Keeps() const { return keeps_.load(std::memory_order_relaxed); }
    std::uint64_t KeepLast() const { return keep_last_.load(std::memory_order_relaxed); }

private:
    Switches s_;
    Watch watch_;
    FadeWatch fades_;
    std::atomic<bool> live_{false};
    std::atomic<std::uint64_t> keeps_{0}, keep_last_{0};
};

// The bridge (calc thread, each frame the moments step).
class Bridge {
public:
    enum class Phase : std::uint8_t { idle, armed, loading };
    // What happened this frame, for the log.
    enum class Edge : std::uint8_t {
        none,
        began,     // the loading fade was set up: a scene change is under way
        load,      // the load began (armed -> loading): `gap` frames were bridged
        timeout,   // no load within `frames` frames of the event's end: the usual rules again
        expired,   // the event went on for kArmedMost frames with no load: the fade is forgotten
        arrived,   // the load is over (loading -> idle)
        off,       // the split is no longer wanted
    };
    struct In {
        bool on = false;           // the split is wanted, and the moments watch loads
        std::uint64_t fades = 0;   // FadeWatch::Count()
        bool event = false;        // an event plays
        bool loading = false;      // the load has begun: the game's load flag, no Link to read, or a new scene held
    };
    struct Out {
        bool leaving = false;   // whole this frame because of the bridge: no event plays and the load has not begun
        bool hide = false;      // an extra player the event hid stays hidden (armed or loading)
        Edge edge = Edge::none;
        int gap = 0;            // frames bridged so far (at Edge::load: in all); 0 while idle
        int armed = 0;          // frames since the fade was set up; 0 while idle
        bool operator==(const Out&) const = default;
    };

    explicit Bridge(Switches s = {}) : s_(s) {}

    Out Step(const In& in) {
        Out o;
        const bool fresh = in.fades != seen_;
        seen_ = in.fades;   // (a set-up while off or loading starts nothing later)
        if (!s_.bridge || !in.on) {
            if (phase_ != Phase::idle) o.edge = Edge::off;
            phase_ = Phase::idle, armed_ = 0, gap_ = 0;
            return o;
        }
        if (phase_ == Phase::idle) {
            if (fresh && !in.loading) phase_ = Phase::armed, armed_ = 0, gap_ = 0, o.edge = Edge::began;
        } else if (phase_ == Phase::armed) {
            if (in.loading) phase_ = Phase::loading, o.edge = Edge::load;
        } else if (!in.loading) {
            phase_ = Phase::idle, o.edge = Edge::arrived;
        }
        if (phase_ == Phase::armed) {
            armed_++;
            gap_ = in.event ? 0 : gap_ + 1;
            if (gap_ > s_.frames) phase_ = Phase::idle, o.edge = Edge::timeout;
            else if (armed_ > kArmedMost) phase_ = Phase::idle, o.edge = Edge::expired;
            else o.leaving = !in.event;
        }
        o.hide = s_.hide && phase_ != Phase::idle;
        o.gap = gap_, o.armed = armed_;
        if (phase_ == Phase::idle) armed_ = 0, gap_ = 0;   // (said once, on the frame it ended)
        return o;
    }
    Phase Now() const { return phase_; }

private:
    Switches s_;
    Phase phase_ = Phase::idle;
    std::uint64_t seen_ = 0;
    int armed_ = 0, gap_ = 0;
};

// Whether an extra player's seat is hidden as "a cutscene" this frame (CoopLocalAway::In::cutscene): an event that
// hides it, or the bridge keeping a seat the event had hidden. A seat that was not hidden is never hidden by the
// bridge (its own talk or door: its Link is in the event and stays until the load takes it).
inline bool HidesSeat(bool event_hides, bool bridge_hide, bool was_hidden_by_cutscene) {
    return event_hides || (bridge_hide && was_hidden_by_cutscene);
}

}  // namespace CoopLocalLeave
