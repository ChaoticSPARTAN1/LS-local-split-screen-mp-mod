// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the game's own moments take the whole picture, and play goes back to split afterwards
// (PLAN-local-splitscreen.md 4.2 "Lifecycle rules", ChaoticSPARTAN1's answers 2026-11-15).
//
// - Watch (calc thread, each frame): whether the views are made whole this frame, and why. Menus, the pause screen,
//   the map and item screens and the fades (MenuWatch's keep-whole canvases), events (cutscenes, talks, signs, chests:
//   the event flag), scene loads (Sequence_IsLoadingBanc, a new scene, no Link to read: the title, file select and the
//   load itself), player 1 down (the game's own game over), and an extra player not in play yet (joining, made again
//   after a load or a cutscene). After a load the split comes back only once every extra player is live again and
//   `settle` frames have passed with nothing whole, so a half never shows an empty or half-loaded scene.
// - Doors take both (ChaoticSPARTAN1): a loading zone is the game's own scene change, which takes the whole game, whoever took
//   it. Both Links arrive: the game moves player 1 to the new start, and the game's scene change deletes the extra
//   Players. Watch then holds them back (`hold`: left out of the Director's targets) until player 1 stands in the new
//   scene, so they are made beside player 1's new place, never at a stale one from the scene before.
// - Talks: who started an event is the player who pressed a button last just before it began (CoopLocalPad's talk
//   window). An event an extra player started (its talk, sign, chest) does not hide that player: its Link is in the
//   event. Any other event hides it as before (CoopLocalAway, "cutscenes: player 2 hides").
// - Respawn (ChaoticSPARTAN1: "player 2 has their own hearts and reappears next to player 1 when they run out"): an extra
//   player's last heart is held back in the game's Life step (Guard), so its death never starts the game's game over.
//   Then it hides (deleted by the Director), is made again beside player 1, and is given its full hearts. When the
//   extra player's Life component shares player 1's life entry (shared hearts), nothing is held: the game's own death.
//
// Off-switches (ChaoticSPARTAN1's batch rule), read once. Unset or anything but "0": on. Everything here only acts while the
// views are split (local co-op with two or more views) or extra local players are in play.
// The game's facts used (the reads are in coop_local_game.cpp): the event flag [[main+0x4e94840]+104] (Longshot
// oot_fov.c), Sequence_IsLoadingBanc (docs/scenes.md), the scene (PlayerReader::read_scene), a Player's life through
// [[[actor+0x270]+0x2b8]+0x1c10]+8 and its most +0x1c18 (coop_objects.cpp LifeValue).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "coop_local_leave.h"   // (B080: one whole picture from a scene change's event to its load)

namespace CoopLocalMoments {

inline constexpr int kMostExtra = 3;

struct Switches {
    bool on = true;        // LICHII_COOP_LOCAL_MOMENTS=0: only menus and events make the views whole (as before)
    bool loads = true;     // LICHII_COOP_LOCAL_MOMENTS_LOAD=0: loads, the title, a joining player and a game over leave
                           //   the split as it is (as before), and nothing is held after a scene change
    bool hold = true;      // LICHII_COOP_LOCAL_P2_HOLD=0: extra players are made again at once after a scene change
    bool talk = true;      // LICHII_COOP_LOCAL_P2_TALK=0: an extra player's own talk hides it like any event (as before)
    bool respawn = true;   // LICHII_COOP_LOCAL_P2_RESPAWN=0: an extra player's life is the game's own (its death too)
    int settle = 20;       // LICHII_COOP_LOCAL_SETTLE=<0 to 300>: frames after a load before the split comes back
    CoopLocalLeave::Switches leave;   // LICHII_COOP_LOCAL_LEAVE...=0 (coop_local_leave.h): the bridge to a scene's load

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        Switches s;
        s.on = !off("LICHII_COOP_LOCAL_MOMENTS");
        s.loads = !off("LICHII_COOP_LOCAL_MOMENTS_LOAD");
        s.hold = !off("LICHII_COOP_LOCAL_P2_HOLD");
        s.talk = !off("LICHII_COOP_LOCAL_P2_TALK");
        s.respawn = !off("LICHII_COOP_LOCAL_P2_RESPAWN");
        if (const char* v = get("LICHII_COOP_LOCAL_SETTLE"); v != nullptr && *v != '\0') {
            char* end = nullptr;
            const long n = std::strtol(v, &end, 10);
            if (end != v && *end == '\0' && n >= 0 && n <= 300) s.settle = static_cast<int>(n);
        }
        if (!s.on) s.loads = s.hold = s.talk = s.respawn = false;
        s.leave = CoopLocalLeave::Switches::FromEnv(get);
        return s;
    }
};

// Why the views are whole this frame (split: they are not).
enum class Why : std::uint8_t { split, menu, event, no_link, load, scene, p1_down, joining, settle, leaving };
inline const char* Text(Why w) {
    switch (w) {
    case Why::split: return "split";
    case Why::menu: return "a menu or the pause screen";
    case Why::event: return "a cutscene or a talk";
    case Why::no_link: return "no Link in play (the title, file select or a load)";
    case Why::load: return "a scene load";
    case Why::scene: return "a new scene, player 1 not settled yet";
    case Why::p1_down: return "player 1 is down (the game's game over)";
    case Why::joining: return "an extra player is not in play yet";
    case Why::settle: return "settling after a load";
    case Why::leaving: return "a scene change, its event over and its load not begun (the loading fade is up)";
    }
    return "?";
}

// What the calc thread knows this frame.
struct In {
    bool views = false;          // the split is wanted (two or more views)
    bool game = false;           // a Link in play and its scene known (CoopLocalGame::Facts::game)
    bool menu = false;           // a keep-whole canvas this frame or the one before (MenuWatch)
    bool event = false;          // an event plays
    bool loading = false;        // Sequence_IsLoadingBanc
    std::string_view scene;      // the scene ("": not known)
    bool players_live = true;    // every extra player asked for has its Player (hidden or being made: not)
    bool p1_down = false;        // player 1's life is 0
    std::optional<std::array<float, 3>> first;   // player 1's place
    std::uint64_t fades = 0;     // the loading fade's set-ups so far (CoopLocalLeave::FadeWatch::Count)
};

struct Out {
    bool whole = false;          // one view this frame
    Why why = Why::split;
    bool hold = false;           // leave the extra players out of the Director's targets
    bool scene_changed = false;  // this frame: a scene other than the last one known
    bool leave_hide = false;     // (coop_local_leave.h) a scene change is under way: a seat its event hid stays hidden
    bool operator==(const Out&) const = default;
};

// Player 1 has settled in a new scene once it moved less than this between frames (metres) for `settle` frames
// (at least kHoldMin): a load's first frames can still give the old scene's place, or none.
inline constexpr float kStillStep = 1.0f;
inline constexpr int kHoldMin = 5;

class Watch {
public:
    explicit Watch(Switches s = {}) : s_(s), quiet_(s.settle), leave_(s.leave) {}

    Out Step(const In& in) {
        Out o;
        if (!in.scene.empty() && in.scene != scene_) {
            o.scene_changed = !scene_.empty();
            scene_ = std::string(in.scene);
            if (o.scene_changed && s_.loads) holding_ = true, still_ = 0, last_.reset();
        }
        StepHold(in);
        o.hold = holding_ && s_.hold;
        // (coop_local_leave.h) the game's loading fade was set up: whole from its event's end to the load
        leave_now_ = leave_.Step({in.views && s_.on && s_.loads, in.fades, in.event, !in.game || in.loading || holding_});
        o.leave_hide = leave_now_.hide;
        if (!in.views) {
            quiet_ = s_.settle;   // (no split: nothing to wait for when it starts)
            return o;
        }
        if (!s_.on) {   // (as before: menus and events only)
            if (in.menu || in.event) o.whole = true, o.why = in.menu ? Why::menu : Why::event;
            return o;
        }
        Why why = Why::split;
        bool loadlike = false;   // (resets the settle count)
        if (s_.loads) {
            if (!in.game) why = Why::no_link, loadlike = true;
            else if (in.loading) why = Why::load, loadlike = true;
            else if (holding_) why = Why::scene, loadlike = true;
        }
        if (why == Why::split) {
            if (in.menu) why = Why::menu;
            else if (in.event) why = Why::event;
            else if (leave_now_.leaving) why = Why::leaving;
            else if (s_.loads && in.p1_down) why = Why::p1_down, loadlike = true;
            else if (s_.loads && !in.players_live) why = Why::joining, loadlike = true;
        }
        if (loadlike) quiet_ = 0;
        else if (why == Why::split && quiet_ < s_.settle) why = Why::settle, quiet_++;
        o.why = why;
        o.whole = why != Why::split;
        return o;
    }
    const std::string& Scene() const { return scene_; }
    const CoopLocalLeave::Bridge::Out& Leave() const { return leave_now_; }   // (this frame's, for the log)

private:
    void StepHold(const In& in) {
        if (!holding_) return;
        if (!in.game || in.loading || !in.first) {
            still_ = 0, last_.reset();
            return;
        }
        if (last_) {
            const float dx = (*in.first)[0] - (*last_)[0], dy = (*in.first)[1] - (*last_)[1],
                        dz = (*in.first)[2] - (*last_)[2];
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            still_ = std::isfinite(d) && d <= kStillStep ? still_ + 1 : 0;
        }
        last_ = in.first;
        if (still_ >= std::max(s_.settle, kHoldMin)) holding_ = false;
    }

    Switches s_;
    std::string scene_;
    int quiet_ = 0;   // frames with nothing load-like, up to settle
    bool holding_ = false;
    int still_ = 0;
    std::optional<std::array<float, 3>> last_;
    CoopLocalLeave::Bridge leave_;
    CoopLocalLeave::Bridge::Out leave_now_;
};

// Who started an event: CoopLocalPad's talker when it began (0 player 1 or nobody, k an extra player). Kept while
// the event plays; an extra player is not hidden in its own event.
class Starter {
public:
    explicit Starter(bool on = true) : on_(on) {}
    // The calc thread, each frame: `talker` is asked only on the frame the event begins.
    void Step(bool event, const std::function<int()>& talker) {
        if (event && !was_) who_ = on_ ? talker() : 0;
        if (!event) who_ = 0;
        was_ = event;
    }
    // Whether the event now hides extra player k (1 to 3).
    bool Hides(int player) const { return was_ && who_ != player; }
    int Who() const { return who_; }

private:
    bool on_;
    bool was_ = false;
    int who_ = 0;
};

// ---- Respawn -----------------------------------------------------------------------------------------------------

namespace addr {
inline constexpr std::uint64_t kActorComponents = 0x270;   // the actor's component table
inline constexpr std::uint64_t kComponentLife = 0x2b8;     // its Life component
inline constexpr std::uint64_t kLifeValue = 0x1c10;        // the life entry (s32 at +8, quarter hearts)
inline constexpr std::uint64_t kLifeMax = 0x1c18;          // the most entry (s32 at +8)
inline constexpr std::uint64_t kEntryValue = 8;
}  // namespace addr

using Read = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;

struct Life {
    std::uint64_t component = 0;   // the Life component (what the Life step is called with)
    std::uint64_t entry = 0;       // its life entry (shared hearts: player 1's is the same)
    std::uint64_t most_entry = 0;  // its max-life entry (per-actor; +0x1c18)
    std::int32_t life = 0, most = 0;
};
inline std::optional<Life> LifeOf(const Read& read, std::uint64_t actor) {
    if (actor == 0 || !read) return std::nullopt;
    Life l;
    std::uint64_t table = 0;
    if (!read(actor + addr::kActorComponents, &table, 8) || table == 0) return std::nullopt;
    if (!read(table + addr::kComponentLife, &l.component, 8) || l.component == 0) return std::nullopt;
    if (!read(l.component + addr::kLifeValue, &l.entry, 8) || l.entry == 0) return std::nullopt;
    if (!read(l.component + addr::kLifeMax, &l.most_entry, 8) || l.most_entry == 0) return std::nullopt;
    if (!read(l.entry + addr::kEntryValue, &l.life, 4) || !read(l.most_entry + addr::kEntryValue, &l.most, 4))
        return std::nullopt;
    if (l.life < 0 || l.most <= 0 || l.most > 80 || l.life > l.most) return std::nullopt;   // (20 hearts at most)
    return l;
}

// The Life step's guard (any game thread): an extra player's last heart is held back. Components are set by the calc
// thread (0: none guarded).
class Guard {
public:
    void Set(int player, std::uint64_t component) {
        if (player >= 1 && player <= kMostExtra) c_[I(player)].store(component, std::memory_order_release);
    }
    // The player whose component this is (0: none).
    int Whose(std::uint64_t component) const {
        if (component == 0) return 0;
        for (int k = 1; k <= kMostExtra; k++)
            if (c_[I(k)].load(std::memory_order_acquire) == component) return k;
        return 0;
    }
    // The sum the Life step takes off `life` (a positive sum is damage): never the last quarter heart.
    std::int32_t Step(std::uint64_t component, std::int32_t life, std::int32_t sum) {
        const int k = Whose(component);
        if (k == 0 || sum <= 0 || life <= 0 || sum < life) return sum;
        lethal_[I(k)].store(true, std::memory_order_release);
        return life - 1;
    }
    bool TakeLethal(int player) {
        return player >= 1 && player <= kMostExtra && lethal_[I(player)].exchange(false, std::memory_order_acq_rel);
    }

private:
    static std::size_t I(int player) { return static_cast<std::size_t>(player - 1); }
    std::array<std::atomic<std::uint64_t>, kMostExtra> c_{};
    std::array<std::atomic<bool>, kMostExtra> lethal_{};
};

inline constexpr double kDownS = 1.5;      // hidden at least this long once down (the Director deletes it)
inline constexpr double kGoneWaitS = 6.0;  // ... and made again after this even if it was never seen deleted
inline constexpr double kBackWaitS = 10.0; // made again: its hearts are given within this, else left as the game has them

// One extra player's respawn (calc thread).
class Respawn {
public:
    enum class Phase : std::uint8_t { up, down, back };
    struct In {
        bool on = false;                 // the switch, and the seat in play with the split on
        std::uint64_t actor = 0;         // its Player (0: none now)
        std::optional<Life> life;        // its life
        std::uint64_t first_entry = 0;   // player 1's life entry (0: not known)
        bool lethal = false;             // the guard held back a lethal hit since the last frame
        double now_s = 0.0;
    };
    struct Out {
        std::uint64_t guard = 0;               // the component to guard (0: none)
        bool hidden = false;                   // left out of the Director's targets
        bool down = false;                     // this frame it went down
        bool arrive = false;                   // this frame it is back beside player 1 with its hearts
        bool shared = false;                   // its hearts are player 1's (nothing held)
        std::optional<std::int32_t> write;     // its life to write now (into life->entry)
    };

    Out Step(const In& in) {
        Out o;
        if (!in.on) {
            phase_ = Phase::up;
            return o;
        }
        o.shared = in.life && in.first_entry != 0 && in.life->entry == in.first_entry;
        switch (phase_) {
        case Phase::up:
            if (o.shared || in.actor == 0 || !in.life) break;
            o.guard = in.life->component;
            if (in.lethal || in.life->life <= 0) {
                phase_ = Phase::down, since_ = in.now_s, seen_gone_ = false;
                o.down = true, o.hidden = true, o.guard = 0;
            }
            break;
        case Phase::down:
            o.hidden = true;
            if (in.actor == 0) seen_gone_ = true;
            if (in.now_s - since_ >= kGoneWaitS || (seen_gone_ && in.now_s - since_ >= kDownS))
                phase_ = Phase::back, since_ = in.now_s, o.hidden = false;
            break;
        case Phase::back:
            if (in.actor != 0 && in.life && !o.shared) {
                if (in.life->life < in.life->most) o.write = in.life->most;
                o.arrive = true;
                phase_ = Phase::up;
            } else if (in.now_s - since_ >= kBackWaitS || (in.actor != 0 && o.shared)) {
                phase_ = Phase::up;
            }
            break;
        }
        return o;
    }
    Phase Now() const { return phase_; }

private:
    Phase phase_ = Phase::up;
    double since_ = 0.0;
    bool seen_gone_ = false;
};

}  // namespace CoopLocalMoments
