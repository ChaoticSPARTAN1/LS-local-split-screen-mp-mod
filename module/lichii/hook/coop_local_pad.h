// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op, phase 1: each local player's Link reads its own controller, and player 2's buttons reach the game's
// menus (docs/local-coop.md; Hookshot patch 0024, its nx2/coop_local_pad.py; hos_coop_local.h).
//
// The game's code (Longshot rc.3, build e0f3ccfa; read from the code, phase 0's E1 checks it running):
// - The Player's pad read, main+0x574ab0, runs once for each Player actor (slot 51 of the Player's vtable, through
//   main+0x4b7190). x19 is that Player's input component, its actor at [x19+0x18]. It loads controller 0 twice,
//   getController inlined as `ldr x20, [x22, #0xb0]` (x22 the controller manager): the buttons at main+0x574b44
//   and the sticks at main+0x574f20.
// - The menus' read, main+0x3303ca0 (requester "UI"), loads it the same way at main+0x3303d18 and tests only the
//   pressed word (+0x8) there, for the pause and map buttons.
// - Each site then asks the controller's slot 4 (main+0x3b28180: the byte at +0x178, "connected") and zeroes what it
//   reads when that is 0.
// Patch 0024 puts C after each of those loads: x20 = hos_coop_local_ctl(site, x19, x22, x20) when the module has the
// export. This file is what the module answers. No game code: guest reads come in as a function, for the tests.
//
// ChaoticSPARTAN1's rules (2026-11-15, PLAN-local-splitscreen.md "ChaoticSPARTAN1's answers to the phase-1 prep questions"):
// - The pause menu belongs to whoever opened it: while it is open only that player's buttons reach the menu reads.
// - A talk belongs to whoever started it: while a talk is up (its plain text and its choices alike) only that player's
//   buttons reach the menu reads (ChaoticSPARTAN1, 2026-11-16: the other player cannot skip lines).
// The game side tells the Router each frame whether a menu, a talk and a choice are up (Moments); where those flags
// are in the game is not known yet (phase 0, E10). Until they are, nothing is locked and the merge rule applies.
//
// Threads: Plan runs on the calc thread each frame; Choose runs on whichever game thread updates a Player, for P1 and
// P2 at the same time on different threads. Choose writes nothing the game sees and keeps no shared state but
// relaxed atomics, so no lock is needed.
#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string_view>

#include "coop_local_input.h"

namespace CoopLocalPad {

// The sites (HOS_COOP_LOCAL_SITE_*, hos_coop_local.h). 3 to 5 are other "UI" reads of controller 0 found by their
// form (main+0x570d78, +0x57273c, +0x287fe30); what they read for is not known yet (phase 0, E9).
enum class Site : int { LinkButtons = 0, LinkSticks = 1, Menu = 2, MenuMore1 = 3, MenuMore2 = 4, MenuMore3 = 5 };
inline constexpr int kSites = 6;
constexpr bool IsLink(Site s) { return s == Site::LinkButtons || s == Site::LinkSticks; }
constexpr bool IsMenuMore(Site s) { return s == Site::MenuMore1 || s == Site::MenuMore2 || s == Site::MenuMore3; }

namespace addr {
inline constexpr std::uint64_t kComponentActor = 0x18;   // the Player's input component: its actor
inline constexpr std::uint64_t kPressed = 0x8;           // u32: pressed this frame (the word the menus test)
inline constexpr std::uint64_t kHeld = 0x114;            // u32: held [inference until E0]
inline constexpr std::uint64_t kSticks = 0x120;          // 2 x (f32 x, f32 y): +0x120 and +0x128
inline constexpr std::uint64_t kConnected = 0x178;       // u8: what the controller's slot 4 returns
}  // namespace addr

// A stick past this counts as used (the menus' extra sites, MenuMore).
inline constexpr float kStickUsed = 0.25f;

// Off-switches, one per feature (ChaoticSPARTAN1's batch rule), read once at start. Unset or anything but "0": on.
// MenuMore is the other way round: off unless LICHII_COOP_LOCAL_MENU_MORE=1 (its sites' meaning is not known yet).
struct Switches {
    bool own_pads = true;    // LICHII_COOP_LOCAL_OWN_PADS=0: every Link reads controller 0 again (both move together)
    bool menu = true;        // LICHII_COOP_LOCAL_MENU=0: only player 1's buttons open the menus
    bool idle = true;        // LICHII_COOP_LOCAL_IDLE=0: a lost pad's Link keeps reading its own controller
    bool menu_more = false;  // LICHII_COOP_LOCAL_MENU_MORE=1: player 2 also reaches sites 3 to 5
    bool locks = true;       // LICHII_COOP_LOCAL_LOCKS=0: no owner of an open menu or choice (the merge rule only)
    bool turn = true;        // LICHII_COOP_LOCAL_TURN=0: an extra player's stick is never turned to its camera
    bool turn_b = false;     // LICHII_COOP_LOCAL_TURN_STICK=b: turn the +0x128 pair (if E0 shows it is the left stick)

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        const auto on = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "1") == 0;
        };
        Switches s;
        s.own_pads = !off("LICHII_COOP_LOCAL_OWN_PADS");
        s.menu = !off("LICHII_COOP_LOCAL_MENU");
        s.idle = !off("LICHII_COOP_LOCAL_IDLE");
        s.menu_more = on("LICHII_COOP_LOCAL_MENU_MORE");
        s.locks = !off("LICHII_COOP_LOCAL_LOCKS");
        s.turn = !off("LICHII_COOP_LOCAL_TURN");
        const char* stick = get("LICHII_COOP_LOCAL_TURN_STICK");
        s.turn_b = stick != nullptr && std::strcmp(stick, "b") == 0;
        return s;
    }
};

using Read = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;

// The manager's controller to hand a Link whose pad is gone: one no seat uses and with no pad on it (its connected
// byte 0), so the game's own check zeroes everything read from it and the Link stands still. From the top (3, 2,
// 1): a seat made later is the least likely to want it. `in_use` by controller index (0 is player 1's);
// `connected` answers nullopt for a controller the manager does not have.
inline std::optional<std::uint32_t> IdleIndex(const std::array<bool, 4>& in_use,
                                              const std::function<std::optional<std::uint8_t>(std::uint32_t)>& connected) {
    for (std::uint32_t i = 3; i >= 1; i--) {
        if (in_use[i]) continue;
        const std::optional<std::uint8_t> c = connected(i);
        if (c && *c == 0) return i;
    }
    return std::nullopt;
}

// What the game shows this frame (the calc thread; phase 0's E10 finds the flags). `talk` alone locks a talk to its
// talker; `choice` is kept for the log and later rules (a choice is always inside a talk).
struct Moments {
    bool menu = false;     // a pause, map or item menu is open
    bool talk = false;     // a textbox or talk is up
    bool choice = false;   // a choice (Yes / No, a shop's) is up in it
};

// A press this many frames before a talk opens names its talker (the latest one wins; none: player 1).
inline constexpr std::uint32_t kTalkWindow = 30;

// One extra player's seat, as the game side knows it this frame.
struct Seat {
    bool wanted = false;   // a seat for this player (CoopLocalGame: Extra::wanted)
    bool lost = false;     // its pad is gone (CoopLocalGame::Game::Follow)
};
using Seats = std::array<Seat, CoopLocalInput::kMostExtra>;

// What Plan found, for the log (said when it changes).
struct Plan {
    std::uint64_t manager = 0;
    std::array<std::uint64_t, CoopLocalInput::kMostExtra> route{};   // what player k's Link reads (0: left alone)
    std::array<bool, CoopLocalInput::kMostExtra> idle{};             // route is the idle controller
    std::array<bool, CoopLocalInput::kMostExtra> follows_first{};    // wanted, but no controller of its own or idle
    bool operator==(const Plan&) const = default;
};

class Router {
public:
    explicit Router(Switches switches = {}) : sw_(switches) {}

    const Switches& Switch() const { return sw_; }

    // The calc thread, each frame: where each extra player's reads go. `manager` = [main+0x4e92f10].
    Plan Step(std::uint64_t manager, const Seats& seats, const Read& read) {
        Plan plan;
        plan.manager = manager;
        std::array<std::uint64_t, CoopLocalInput::kMostExtra> own{};
        std::array<bool, 4> in_use{true, false, false, false};
        const auto slot = [&](std::uint32_t index) {
            std::uint64_t c = 0;
            return manager != 0 && read(manager + CoopLocalInput::ControllerSlot(index), &c, 8) ? c : 0;
        };
        for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
            own[I(k)] = slot(CoopLocalInput::ControllerFor(k));
            if (seats[I(k)].wanted) in_use[CoopLocalInput::ControllerFor(k)] = true;
        }
        std::uint64_t idle = 0;
        if (sw_.idle) {
            const auto connected = [&](std::uint32_t index) -> std::optional<std::uint8_t> {
                const std::uint64_t c = slot(index);
                std::uint8_t b = 0;
                if (c == 0 || !read(c + addr::kConnected, &b, 1)) return std::nullopt;
                return b;
            };
            if (const auto i = IdleIndex(in_use, connected)) idle = slot(*i);
        }
        for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
            const Seat& s = seats[I(k)];
            std::uint64_t r = 0;
            if (s.wanted) {
                if ((s.lost && sw_.idle) || own[I(k)] == 0) {
                    r = idle;
                    plan.idle[I(k)] = idle != 0;
                } else {
                    r = own[I(k)];
                }
                plan.follows_first[I(k)] = r == 0;
            }
            plan.route[I(k)] = r;
            own_[I(k)].store(s.wanted && !s.lost ? own[I(k)] : 0, std::memory_order_relaxed);
            route_[I(k)].store(r, std::memory_order_relaxed);
        }
        manager_.store(manager, std::memory_order_relaxed);
        frame_.fetch_add(1, std::memory_order_relaxed);
        return plan;
    }

    // The calc thread, each frame after Step: who owns an open menu or choice. A menu's owner is the player whose
    // buttons the menu reads took last (MenuBy) when it opened; a talk's is the player whose Link pressed a button
    // last within kTalkWindow frames before it opened (player 1 when none did). An owner whose pad is lost gives the
    // lock back to player 1, so a menu never waits on a pad that is gone.
    void See(const Moments& m) {
        if (!sw_.locks) {
            menu_owner_.store(-1, std::memory_order_relaxed);
            talk_owner_.store(-1, std::memory_order_relaxed);
            return;
        }
        if (m.menu && !moments_.menu) menu_owner_.store(MenuBy(), std::memory_order_relaxed);
        if (!m.menu) menu_owner_.store(-1, std::memory_order_relaxed);
        if (m.talk && !moments_.talk) talk_owner_.store(Talker(), std::memory_order_relaxed);
        if (!m.talk) talk_owner_.store(-1, std::memory_order_relaxed);
        for (std::atomic<int>* o : {&menu_owner_, &talk_owner_}) {
            const int k = o->load(std::memory_order_relaxed);
            if (k >= 1 && own_[I(k)].load(std::memory_order_relaxed) == 0) o->store(0, std::memory_order_relaxed);
        }
        moments_ = m;
        choice_.store(m.choice, std::memory_order_relaxed);
    }
    // The calc thread (split screen): how far to turn player k's walking stick, radians counter-clockwise, so it walks
    // relative to its own camera (its camera's yaw minus the game camera's). 0: not turned.
    void SetTurn(int player, float radians) {
        if (player >= 1 && player <= CoopLocalInput::kMostExtra) turn_[I(player)].store(radians, std::memory_order_relaxed);
    }
    // (RC3.0.2) Also publish player k's camera yaw and player 1's game camera yaw so TurnLive can compute the exact
    // stick turn against the live view + 8 matrix that f_80594ab0 is about to consume.
    void SetCameraYaws(int player, double cam_yaw, std::optional<double> game_yaw, int sign, bool active) {
        if (player < 1 || player > CoopLocalInput::kMostExtra) return;
        const bool ok = active && std::isfinite(cam_yaw);
        cam_yaw_[I(player)].store(ok ? cam_yaw : 0.0, std::memory_order_relaxed);
        cam_active_[I(player)].store(ok, std::memory_order_relaxed);
        if (game_yaw && std::isfinite(*game_yaw)) {
            game_yaw_.store(*game_yaw, std::memory_order_relaxed);
            game_yaw_valid_.store(true, std::memory_order_relaxed);
        } else if (!active) {
            game_yaw_valid_.store(false, std::memory_order_relaxed);
        }
        turn_sign_.store(sign < 0 ? -1 : 1, std::memory_order_relaxed);
    }
    // Ladder and vine commands already read the stick in climbing coordinates. Applying the
    // yaw between player views here can turn an upward climb into a descent or a sideways move.
    // Keep both axes raw only while this actor is attached, including when traversing a corner.
    static bool Climbing(std::string_view command) {
        return (command.starts_with("Ladder") && !command.starts_with("LadderJump") &&
                !command.starts_with("LadderLand")) ||
               command == "ClimbSt" || command == "ClimbWait" || command == "ClimbMove" || command == "ClimbEd";
    }
    void ObserveClimb(int seat, std::uint64_t actor, std::string_view command) {
        if (seat < 0 || seat > CoopLocalInput::kMostExtra) return;
        climbing_[static_cast<std::size_t>(seat)].store(Climbing(command) ? actor : 0, std::memory_order_relaxed);
    }
    // Any game thread (hos_coop_local_turn, patch 0024's stick site): the sticks just loaded, a = +0x120, b = +0x128.
    void Turn(std::uint64_t component, float a[2], float b[2], const CoopLocalInput::Players& players,
              const Read& read) const {
        TurnLive(component, a, b, players, read, std::nullopt);
    }
    // (RC3.0.2) Same as Turn, using the live yaw from view + 8 when known so both players always walk relative to their
    // own camera on both even (P1 view + 8) and odd (P2 view + 8) frames without writing view + 8.
    void TurnLive(std::uint64_t component, float a[2], float b[2], const CoopLocalInput::Players& players,
                  const Read& read, std::optional<double> live_view_yaw, bool* p1_fixed = nullptr,
                  bool* p2_diffed = nullptr, std::optional<double> written_p1_yaw = std::nullopt,
                  std::optional<double> written_p2_yaw = std::nullopt) const {
        if (!sw_.turn || !players.Any() || component == 0) return;
        std::uint64_t actor = 0;
        if (!read(component + addr::kComponentActor, &actor, 8)) return;
        const int k = players.Of(actor);
        if (actor && actor == climbing_[static_cast<std::size_t>(k)].load(std::memory_order_relaxed)) return;
        constexpr double kPi = 3.14159265358979323846;
        const auto wrap = [](double d) {
            if (!std::isfinite(d)) return 0.0;
            while (d > kPi) d -= 2.0 * kPi;
            while (d < -kPi) d += 2.0 * kPi;
            return d;
        };
        float t = 0.0f;
        if (k == 0) {
            // Player 1: compensate only when split-screen is active AND view + 8 genuinely holds player 2's camera.
            bool any_cam_active = false;
            for (int e = 1; e <= CoopLocalInput::kMostExtra; ++e)
                if (cam_active_[I(e)].load(std::memory_order_relaxed)) any_cam_active = true;
            if (!any_cam_active || !live_view_yaw || !std::isfinite(*live_view_yaw)) return;
            const bool have_p1 = (written_p1_yaw && std::isfinite(*written_p1_yaw)) ||
                                 game_yaw_valid_.load(std::memory_order_relaxed);
            if (!have_p1) return;
            const double gy = (written_p1_yaw && std::isfinite(*written_p1_yaw))
                                  ? *written_p1_yaw
                                  : game_yaw_.load(std::memory_order_relaxed);
            const double diff_p1 = wrap(gy - *live_view_yaw);
            if (std::fabs(diff_p1) <= 0.015) return;
            bool matches_extra = false;
            // Exact match against the yaw hos_coop_view literally just wrote for P2 (zero 1-frame turn skew).
            if (written_p2_yaw && std::isfinite(*written_p2_yaw) &&
                std::fabs(wrap(*written_p2_yaw - *live_view_yaw)) < 0.05) {
                matches_extra = true;
            }
            if (!matches_extra) {
                for (int e = 1; e <= CoopLocalInput::kMostExtra; ++e) {
                    if (!cam_active_[I(e)].load(std::memory_order_relaxed)) continue;
                    if (std::fabs(wrap(cam_yaw_[I(e)].load(std::memory_order_relaxed) - *live_view_yaw)) < 0.20) {
                        matches_extra = true;
                        break;
                    }
                }
            }
            if (!matches_extra) return;
            t = static_cast<float>(turn_sign_.load(std::memory_order_relaxed) * diff_p1);
            if (p1_fixed != nullptr) *p1_fixed = true;
        } else {
            t = turn_[I(k)].load(std::memory_order_relaxed);
            if (live_view_yaw && std::isfinite(*live_view_yaw) && cam_active_[I(k)].load(std::memory_order_relaxed)) {
                const double py = cam_yaw_[I(k)].load(std::memory_order_relaxed);
                const float live_t = static_cast<float>(turn_sign_.load(std::memory_order_relaxed) * wrap(py - *live_view_yaw));
                if (p2_diffed != nullptr && std::isfinite(t) &&
                    std::fabs(wrap(static_cast<double>(live_t) - static_cast<double>(t))) > 0.05)
                    *p2_diffed = true;
                t = live_t;
            }
        }
        if (t == 0.0f || !std::isfinite(t)) return;
        float* v = sw_.turn_b ? b : a;
        const float c = std::cos(t), sn = std::sin(t), x = v[0], y = v[1];
        v[0] = c * x - sn * y;
        v[1] = sn * x + c * y;
    }

    // -1: no lock; 0 player 1; k an extra player.
    int MenuOwner() const { return menu_owner_.load(std::memory_order_relaxed); }
    int TalkOwner() const { return talk_owner_.load(std::memory_order_relaxed); }

    // Any game thread (hos_coop_local_ctl): the controller the read at `site` takes. `controller` is what the game
    // loaded (controller 0), and is the answer whenever nothing changes.
    std::uint64_t Choose(Site site, std::uint64_t component, std::uint64_t manager, std::uint64_t controller,
                         const CoopLocalInput::Players& players, const Read& read) const {
        const int s = static_cast<int>(site);
        if (s < 0 || s >= kSites || controller == 0 || !players.Any() ||
            manager != manager_.load(std::memory_order_relaxed)) {
            return controller;   // (no plan for this manager yet: the frame after a new one, or no extra player)
        }
        if (IsLink(site)) {
            if (!sw_.own_pads) return Kept(s, controller);
            std::uint64_t actor = 0;
            if (component == 0 || !read(component + addr::kComponentActor, &actor, 8)) return Kept(s, controller);
            const int k = players.Of(actor);
            if (k == 0) {   // (player 1's Link, or a remote player's)
                if (site == Site::LinkButtons && Pressed(controller, read)) Note(0);
                return Kept(s, controller);
            }
            const std::uint64_t r = route_[I(k)].load(std::memory_order_relaxed);
            if (site == Site::LinkButtons && r != 0 && Pressed(r, read)) Note(k);
            return r != 0 ? Turned(s, r) : Kept(s, controller);
        }
        // A menu read: player 1 first; else the first extra player in play who uses its pad this frame.
        if (!sw_.menu || (IsMenuMore(site) && !sw_.menu_more)) return Kept(s, controller);
        // An open menu, then an open talk (text and choices), has one owner: only that player's controller reaches it.
        // (TalkOwner is -1 while no talk is up, and 0 when its talker's pad was lost: player 1, so text never sticks.)
        int owner = MenuOwner();
        if (owner < 0) owner = TalkOwner();
        if (owner == 0) return Kept(s, controller);
        if (owner >= 1) {
            const std::uint64_t own = own_[I(owner)].load(std::memory_order_relaxed);
            return own != 0 ? Turned(s, own) : Kept(s, controller);
        }
        const bool sticks = IsMenuMore(site);
        if (Uses(controller, sticks, read)) {
            menu_by_.store(0, std::memory_order_relaxed);
            return Kept(s, controller);
        }
        for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
            const std::uint64_t own = own_[I(k)].load(std::memory_order_relaxed);
            if (own == 0 || players.ActorOf(k) == 0 || !Uses(own, sticks, read)) continue;
            menu_by_.store(k, std::memory_order_relaxed);
            return Turned(s, own);
        }
        return Kept(s, controller);
    }

    // Whose buttons the last menu read that saw any took: 0 player 1, k an extra player (the pause close-up shows
    // that player's character, phase 4).
    int MenuBy() const { return menu_by_.load(std::memory_order_relaxed); }
    // The calc thread (split screen moments): who pressed a button last within kTalkWindow frames (0: player 1 or nobody).
    int TalkerNow() const { return Talker(); }
    // Notes an explicit interact (Npad A button) rising edge so P1 slashing/jumping across the room cannot steal P2's
    // chest/shop/NPC starter ownership.
    void NoteInteract(int player) const {
        if (player < 0 || player > CoopLocalInput::kMostExtra) return;
        last_interact_[static_cast<std::size_t>(player)].store(frame_.load(std::memory_order_relaxed) + 1,
                                                               std::memory_order_relaxed);
    }

    // Reads turned and kept, by site (LICHII_COOP_DEBUG_LOCAL lines).
    std::uint64_t TurnedAt(int site) const { return site >= 0 && site < kSites ? turned_[site].load() : 0; }
    std::uint64_t KeptAt(int site) const { return site >= 0 && site < kSites ? kept_[site].load() : 0; }

private:
    static std::size_t I(int player) { return static_cast<std::size_t>(player - 1); }

    static bool Pressed(std::uint64_t c, const Read& read) {
        std::uint32_t pressed = 0;
        return read(c + addr::kPressed, &pressed, 4) && pressed != 0;
    }
    void Note(int player) const {
        last_press_[static_cast<std::size_t>(player)].store(frame_.load(std::memory_order_relaxed) + 1,
                                                            std::memory_order_relaxed);
    }
    int Talker() const {
        const std::uint64_t now = frame_.load(std::memory_order_relaxed) + 1;
        // Prefer an explicit A-button interact press within kTalkWindow so P1 combat inputs never steal P2's chest/shop/talk.
        int a_who = -1;
        std::uint64_t a_best = 0;
        for (int k = 0; k <= CoopLocalInput::kMostExtra; k++) {
            const std::uint64_t at = last_interact_[static_cast<std::size_t>(k)].load(std::memory_order_relaxed);
            if (at == 0 || at + kTalkWindow < now) continue;
            if (at > a_best) a_best = at, a_who = k;
        }
        if (a_who >= 0) return a_who;
        int who = 0;
        std::uint64_t best = 0;
        for (int k = 0; k <= CoopLocalInput::kMostExtra; k++) {
            const std::uint64_t at = last_press_[static_cast<std::size_t>(k)].load(std::memory_order_relaxed);
            if (at == 0 || at + kTalkWindow < now) continue;
            if (at > best) best = at, who = k;   // (two in the same frame: the lower seat, player 1 first)
        }
        return who;
    }

    // A controller that has a pad and some input: a pressed button (+0x8) or, with `sticks`, a stick past kStickUsed.
    static bool Uses(std::uint64_t c, bool sticks, const Read& read) {
        std::uint8_t connected = 0;
        if (!read(c + addr::kConnected, &connected, 1) || connected == 0) return false;
        std::uint32_t pressed = 0;
        if (read(c + addr::kPressed, &pressed, 4) && pressed != 0) return true;
        if (!sticks) return false;
        float f[4] = {};
        if (!read(c + addr::kSticks, f, sizeof f)) return false;
        for (const float v : f)
            if (v > kStickUsed || v < -kStickUsed) return true;
        return false;
    }
    std::uint64_t Turned(int s, std::uint64_t c) const {
        turned_[s].fetch_add(1, std::memory_order_relaxed);
        return c;
    }
    std::uint64_t Kept(int s, std::uint64_t c) const {
        kept_[s].fetch_add(1, std::memory_order_relaxed);
        return c;
    }

    Switches sw_;
    std::atomic<std::uint64_t> manager_{0};
    std::array<std::atomic<std::uint64_t>, CoopLocalInput::kMostExtra> own_{};     // its own pad's controller, live
    std::array<std::atomic<std::uint64_t>, CoopLocalInput::kMostExtra> route_{};   // what its Link reads now
    mutable std::atomic<int> menu_by_{0};
    std::atomic<std::uint64_t> frame_{0};
    mutable std::array<std::atomic<std::uint64_t>, CoopLocalInput::kMostExtra + 1> last_press_{};      // frame + 1
    mutable std::array<std::atomic<std::uint64_t>, CoopLocalInput::kMostExtra + 1> last_interact_{};   // frame + 1 (Npad A)
    std::atomic<int> menu_owner_{-1}, talk_owner_{-1};
    std::atomic<bool> choice_{false};
    std::array<std::atomic<float>, CoopLocalInput::kMostExtra> turn_{};
    std::array<std::atomic<std::uint64_t>, CoopLocalInput::kMostExtra + 1> climbing_{};
    std::array<std::atomic<double>, CoopLocalInput::kMostExtra> cam_yaw_{};
    std::array<std::atomic<bool>, CoopLocalInput::kMostExtra> cam_active_{};
    std::atomic<double> game_yaw_{0.0};
    std::atomic<bool> game_yaw_valid_{false};
    std::atomic<int> turn_sign_{1};
    Moments moments_;   // (the calc thread's own)
    mutable std::array<std::atomic<std::uint64_t>, kSites> turned_{}, kept_{};
};

}  // namespace CoopLocalPad
