// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: Player 2 single-actor minigame controller & camera handoff.
// Co-op-native minigames (Dampe's Race, Treasure Chest Shop, Gravedigging) remain split-screen so both players play
// together. Single-actor / rental-item / vehicle minigames (Shooting Gallery, Bombchu Bowling, Fishing Pond,
// Horseback Archery, Lon Lon Ranch Races, Lost Woods Skull Kid Ocarina Session) bind their rental item, camera, and
// counter to Player 1 in Grezzo's EventFlows; when P2 initiates one of these minigames, this module latches P2 as the
// active minigame owner, routes P2's full controller (both sticks + gameplay buttons) to the minigame, holds P2's
// actor idle (preventing bowling BreakIn / fishing exit triggers), and switches to the full native minigame camera.
//
// Standard C++ only, so unit tests build it (tests/lichii/local_minigame_test.cpp). Credit: ChaoticSPARTAN1.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "coop_local_p1map_probe.h"

namespace CoopLocalMinigame {

using CoopLocalP1MapProbe::Hash;

enum class Kind : std::uint8_t {
    none = 0,
    shooting_gallery,
    bombchu_bowling,
    fishing,
    horseback_archery,
    horse_race,
    skull_kid,
};

inline const char* NameOf(Kind k) {
    switch (k) {
    case Kind::shooting_gallery: return "Shooting Gallery";
    case Kind::bombchu_bowling: return "Bombchu Bowling";
    case Kind::fishing: return "Fishing Pond";
    case Kind::horseback_archery: return "Horseback Archery";
    case Kind::horse_race: return "Lon Lon Ranch Race";
    case Kind::skull_kid: return "Skull Kid Ocarina";
    default: return "none";
    }
}

inline constexpr bool IsHorseMinigame(Kind k) {
    return k == Kind::horse_race || k == Kind::horseback_archery;
}

// GameData challenge flags & active-step enum values (Murmur3 seed 0).
namespace flags {
inline constexpr std::uint32_t kHitTarget = Hash("MiniGame_HitTarget");
inline constexpr std::uint32_t kBombchuBowling = Hash("MiniGame_BombchuBowling");
inline constexpr std::uint32_t kFishing = Hash("MiniGame_Fishing");
inline constexpr std::uint32_t kHorsebackArchery = Hash("Minigame_HorsebackArchery");
inline constexpr std::uint32_t kHorseRace = Hash("MiniGame_HorseRace");
inline constexpr std::uint32_t kGetEpona = Hash("Get_Epona");
inline constexpr std::uint32_t kSkullKid = Hash("Minigame_SkullKidSession");

inline constexpr std::uint32_t kPlaying = Hash("Playing");
inline constexpr std::uint32_t kRetry = Hash("Retry");
inline constexpr std::uint32_t kStep01 = Hash("Step01");
inline constexpr std::uint32_t kGambleRacePlaying = Hash("GambleRacePlaying");
inline constexpr std::uint32_t kHorseRidingPlaying = Hash("HorseRidingPlaying");
}  // namespace flags

// Identify an active single-actor minigame from GameData enum values.
inline Kind Detect(const std::function<std::optional<std::uint32_t>(std::uint32_t)>& get_enum) {
    if (!get_enum) return Kind::none;
    if (const auto v = get_enum(flags::kHitTarget); v && (*v == flags::kPlaying || *v == flags::kRetry))
        return Kind::shooting_gallery;
    if (const auto v = get_enum(flags::kBombchuBowling); v && (*v == flags::kPlaying || *v == flags::kRetry))
        return Kind::bombchu_bowling;
    if (const auto v = get_enum(flags::kFishing); v && *v == flags::kStep01)
        return Kind::fishing;
    if (const auto v = get_enum(flags::kHorsebackArchery); v && *v == flags::kPlaying)
        return Kind::horseback_archery;
    if (const auto v = get_enum(flags::kHorseRace); v && *v == flags::kPlaying)
        return Kind::horse_race;
    if (const auto v = get_enum(flags::kGetEpona); v && (*v == flags::kGambleRacePlaying || *v == flags::kHorseRidingPlaying))
        return Kind::horse_race;
    if (const auto v = get_enum(flags::kSkullKid); v && *v == flags::kPlaying)
        return Kind::skull_kid;
    return Kind::none;
}

inline constexpr std::uint64_t kMenuButtons = (1ull << 10) | (1ull << 11);  // Plus | Minus
inline constexpr int kStarterMemoryFrames = 240;                            // ~4 s memory across talk -> Playing
inline constexpr int kEndGraceFrames = 12;                                  // tolerate brief Retry transition

struct Switches {
    bool on = true;     // LICHII_COOP_LOCAL_MINIGAME_P2=0 off
    bool whole = true;  // LICHII_COOP_LOCAL_MINIGAME_WHOLE=0 keep split instead of whole native camera

    static bool IsOff(const char* v) {
        return v != nullptr && (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0 || std::strcmp(v, "false") == 0);
    }
    static Switches FromEnv() {
        Switches s;
        if (IsOff(std::getenv("LICHII_COOP_LOCAL_MINIGAME_P2"))) s.on = false;
        if (IsOff(std::getenv("LICHII_COOP_LOCAL_MINIGAME_WHOLE"))) s.whole = false;
        return s;
    }
};

inline const Switches& TheSwitches() {
    static const Switches sw = Switches::FromEnv();
    return sw;
}

// Fresh-press guard so buttons held at dialogue end do not fire an unintended shot on frame 1 of the minigame.
class PadGuard {
public:
    void Arm() { armed_ = true; }
    void Disarm() { armed_ = false, held_ = 0; }
    std::uint64_t Filter(std::uint64_t buttons) {
        if (armed_) {
            held_ = buttons & ~kMenuButtons;
            armed_ = false;
        } else {
            held_ &= buttons;
        }
        return buttons & ~held_;
    }

private:
    bool armed_ = false;
    std::uint64_t held_ = 0;
};

// Route P2's full controller (both sticks + gameplay buttons) to the minigame while preserving P1's +/- menu buttons.
inline std::uint64_t ApplyMinigamePad(std::uint64_t p1_buttons, std::int32_t stick[4], std::uint64_t p2_buttons,
                                      const std::int32_t p2_stick[4], PadGuard* guard = nullptr) {
    if (stick != nullptr && p2_stick != nullptr) {
        for (int i = 0; i < 4; ++i) stick[i] = p2_stick[i];
    }
    const std::uint64_t p2_filtered = guard ? guard->Filter(p2_buttons) : p2_buttons;
    return (p1_buttons & kMenuButtons) | (p2_filtered & ~kMenuButtons);
}

struct In {
    bool in_play = false;  // 2+ players, game running, not loading
    bool event = false;
    int starter = 0;       // Starter::Who() (0 = P1, 1 = P2)
    int ocarina_owner = -1;// CoopLocalOcarinaP2::Owner() (1 = P2)
    bool p2_live = false;
    std::string scene;
    Kind active = Kind::none;
};

struct Out {
    bool p2_owns = false;
    bool whole = false;
    Kind kind = Kind::none;
    std::string note;
};

class Live {
public:
    explicit Live(Switches sw = Switches::FromEnv()) : sw_(sw) {}
    const Switches& Switch() const { return sw_; }

    Out Step(const In& in) {
        Out out;
        if (!sw_.on || !in.in_play || !in.p2_live) {
            if (owner_ != 0) {
                out.note = std::string("local co-op: minigame: P2 control ended (") + NameOf(kind_) + ")";
            }
            ResetLocked();
            Publish();
            return out;
        }

        const bool scene_changed = !scene_.empty() && !in.scene.empty() && in.scene != scene_;
        if (scene_changed) {
            if (owner_ != 0) {
                out.note = std::string("local co-op: minigame: P2 control ended on scene change (") + NameOf(kind_) + ")";
            }
            ResetLocked();
        }
        scene_ = in.scene;

        // Remember who started the most recent talk/event or Ocarina session for ~4 s across the event->Playing handoff.
        if (in.starter > 0) {
            recent_starter_ = in.starter;
            starter_ttl_ = kStarterMemoryFrames;
        } else if (in.ocarina_owner > 0) {
            recent_starter_ = in.ocarina_owner;
            starter_ttl_ = kStarterMemoryFrames;
        } else if (in.event && in.starter == 0 && kind_ == Kind::none) {
            // Explicit P1-started talk clears P2 starter memory so P1 starting a minigame never falsely hands off to P2.
            recent_starter_ = 0;
            starter_ttl_ = 0;
        } else if (starter_ttl_ > 0) {
            if (--starter_ttl_ == 0) recent_starter_ = 0;
        }

        if (in.active != Kind::none) {
            end_grace_ = 0;
            if (kind_ == Kind::none) {
                kind_ = in.active;
                if (recent_starter_ == 1) {
                    owner_ = 1;
                    pad_arm_.store(true, std::memory_order_relaxed);
                    out.note = std::string("local co-op: minigame: P2 took control of ") + NameOf(kind_) +
                               (sw_.whole ? " (whole native camera)" : " (split)");
                }
            } else {
                kind_ = in.active;
            }
        } else if (kind_ != Kind::none) {
            if (++end_grace_ >= kEndGraceFrames) {
                if (owner_ != 0) {
                    out.note = std::string("local co-op: minigame: P2 control finished (") + NameOf(kind_) + ")";
                }
                kind_ = Kind::none;
                owner_ = 0;
                end_grace_ = 0;
            }
        }

        out.kind = kind_;
        out.p2_owns = (owner_ == 1);
        out.whole = out.p2_owns && sw_.whole;
        Publish();
        return out;
    }

    // Lock-free hot-path queries (safe from any thread).
    bool P2Owns() const { return p2_owns_a_.load(std::memory_order_relaxed); }
    bool WholeWanted() const { return whole_a_.load(std::memory_order_relaxed); }
    bool HorseActive() const { return horse_a_.load(std::memory_order_relaxed); }
    bool HoldIdle(int seat) const { return seat == 1 && p2_owns_a_.load(std::memory_order_relaxed); }

    // Called from hos_coop_pad when P2Owns() is true.
    std::uint64_t RoutePad(std::uint64_t p1_buttons, std::int32_t stick[4], std::uint64_t p2_buttons,
                           const std::int32_t p2_stick[4]) {
        if (pad_arm_.exchange(false, std::memory_order_relaxed)) pad_guard_.Arm();
        return ApplyMinigamePad(p1_buttons, stick, p2_buttons, p2_stick, &pad_guard_);
    }

private:
    void ResetLocked() {
        kind_ = Kind::none;
        owner_ = 0;
        recent_starter_ = 0;
        starter_ttl_ = 0;
        end_grace_ = 0;
        scene_.clear();
    }
    void Publish() {
        const bool owns = (owner_ == 1);
        p2_owns_a_.store(owns, std::memory_order_relaxed);
        whole_a_.store(owns && sw_.whole, std::memory_order_relaxed);
        horse_a_.store(IsHorseMinigame(kind_), std::memory_order_relaxed);
    }

    Switches sw_;
    Kind kind_ = Kind::none;
    int owner_ = 0;
    int recent_starter_ = 0;
    int starter_ttl_ = 0;
    int end_grace_ = 0;
    std::string scene_;
    std::atomic<bool> p2_owns_a_{false};
    std::atomic<bool> whole_a_{false};
    std::atomic<bool> horse_a_{false};
    std::atomic<bool> pad_arm_{false};
    PadGuard pad_guard_{};
};

inline Live& The() {
    static Live live;
    return live;
}

}  // namespace CoopLocalMinigame
