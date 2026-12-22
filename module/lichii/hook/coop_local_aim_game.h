// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, aiming in the aiming player's own half: the game side of coop_local_aim.h (stream rc2ui-aim). Credit:
// ChaoticSPARTAN1.
//  - Frame (the calc thread, coop_hook.cpp's local frame after CoopLocalGame::Frame): what each player holds and does
//    (player 1: the hook's own full reading; player 2: her Player through PlayerReader::set_actor, her pad's ZR), each
//    player's Detector, the board.
//  - BeforeCamera / AfterCamera (the calc thread, coop_hookshot.cpp around player 2's CoopLocalCam2::Driver::Step): her
//    follow camera held behind her while she aims, then her aim look eased over it.
//  - OnBuild (the view thread, hos_coop_local_view_ratio): the angle of view of player 2's gameplay builds.
//  - Fx (any thread, hos_coop_local_view_fx): the edge blur the renderer draws in one player's view.
// Reads only, except OnBuild's four floats of the gameplay projection (the build's own angle and its sin / cos / tan,
// written again before the build sets its dirty byte; never on player 1's builds). Nothing unless local split is on,
// a second player is seated and someone aims; LICHII_COOP_LOCAL_AIM=0: nothing at all.
#pragma once

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_aim.h"
#include "coop_local_aim_p1p2.h"   // (rc2r1-aim-p1p2: probes)
#include "coop_local_boomerang.h"   // (rc2r1-boomerang)
#include "coop_local_haptics.h"
#include "coop_local_cam2.h"
#include "coop_local_game.h"

namespace CoopLocalAimGame {

using LogFn = std::function<void(const std::string&)>;
using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
using WriteFn = std::function<bool(std::uint64_t, const void*, std::size_t)>;

inline constexpr std::uint64_t kButtonZr = 1ull << 9;      // hos_coop_pad_read's ZR, as CoopLocalQuickSwap::kZR ("use item")
inline constexpr std::uint64_t kActorRotation = 0x328;     // its rotation rows, 9 floats (as CoopPuppet::addr)
inline constexpr std::uint64_t kProjAngle = 0xa0;          // as CoopLocalNative::kProjAngle
inline constexpr std::uint64_t kProjTrig = 0xa4;           // sin, cos, tan of half of it (CoopLocalNative::kProjTrig)
inline constexpr double kStickMax = 32767.0;

// The protocol's hand slots with their drawn bits (messages.hpp Equipment: held 3, weapon_slot 0, sub_weapon 1,
// third_weapon 2, tool 5, sub_tool 6).
inline std::vector<CoopLocalAim::Hand> HandsOf(const coop::protocol::Equipment& e) {
    const unsigned drawn = e.drawn.value_or(0);
    const auto one = [drawn](const std::optional<std::string>& n, unsigned bit) {
        return CoopLocalAim::Hand{n.value_or(std::string()), ((drawn >> bit) & 1u) != 0};
    };
    return {one(e.held, 3), one(e.weapon_slot, 0), one(e.sub_weapon, 1), one(e.third_weapon, 2), one(e.tool, 5),
            one(e.sub_tool, 6)};
}

// The calc thread's own.
struct State {
    std::array<CoopLocalAim::Detector, CoopLocalAim::kPlayers> det;
    std::chrono::steady_clock::time_point last{};
    bool have_last = false;
    CoopLocalAim::AimCam cam;
    bool cam_aiming = false;
    std::optional<CoopLocalAim::Look> look;   // player 2's aim look this frame (BeforeCamera -> AfterCamera)
    double look_mix = 0.0;
    int said = 0;
    std::set<std::string> commands_said;      // (each player's commands while an aim item is in hand: the round learns them)
    // Each player's drawn memo, kept across frames (player_reader.hpp: "give every frame's reader the same DrawnState,
    // or drawn pieces are lost"; as coop_local_saria.cpp and coop_hook.cpp's drawn_state_ do).
    std::array<coop::host::PlayerReader::DrawnState, CoopLocalAim::kPlayers> drawn{};
};
inline State& St() {
    static State s;
    return s;
}

inline void Frame(coop::host::GameMemory& memory, const std::optional<coop::host::PlayerReading>& first,
                  const LogFn& log = {}) {
    using namespace CoopLocalAim;
    const Switches& sw = TheSwitches();
    if (!sw.on) return;
    State& st = St();
    Board& board = TheBoard();
    const auto now = std::chrono::steady_clock::now();
    const double dt = st.have_last ? std::chrono::duration<double>(now - st.last).count() : 0.0;
    st.last = now, st.have_last = true;
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (game == nullptr || !game->HasSeats()) {
        if (st.det[0].Mix() > 0.0 || st.det[1].Mix() > 0.0 || st.det[0].On() || st.det[1].On()) {
            for (Detector& d : st.det) d.Reset();
            board.Clear();
        }
        return;
    }
    const bool split = game->SplitNow();
    std::array<Sense, kPlayers> s{};
    std::array<std::string, kPlayers> command{};
    if (first) {   // (player 1: the hook's own full reading of his Player; his hands through a reader with his kept memo)
        coop::host::PlayerReader own(memory, &st.drawn[0]);
        if (const auto e = own.read_equipment()) s[0].item = InHand(HandsOf(*e));
        if (first->animation) command[0] = first->animation->name, s[0].command = AimCommand(command[0], sw.anims);
        if (sw.p1_by_fov) {
            const float a = board.P1Angle();
            s[0].narrow = a > 0.0f && a < static_cast<float>(sw.p1_fov_deg * kDeg);
        }
    }
    bool p2_hook_hit_valid = false;
    for (const CoopLocalGame::SeatNow& seat : game->Seats()) {   // (player 2: her own Player and her own pad)
        if (seat.player != 1 || seat.actor == 0) continue;
        coop::host::PlayerReader reader(memory, &st.drawn[1]);
        reader.set_actor(seat.actor);
        if (const auto e = reader.read_equipment()) s[1].item = InHand(HandsOf(*e));
        // (rc2r1-boomerang, B096: the kid's boomerang is in no hand slot; the gear side saw it pinned at her Player's
        // hand. LICHII_COOP_LOCAL_BOOM_AIM=0: as RC2.1)
        if (CoopLocalBoomerang::AimHolds(s[1].item != Item::none, seat.player, CoopLocalBoomerang::SteadyMs()))
            s[1].item = Item::boomerang;
        if (const auto a = reader.read_animation()) command[1] = a->name, s[1].command = AimCommand(command[1], sw.anims);
        std::uint64_t buttons = 0;
        std::int32_t stick[4] = {};
        if (game->ReadPad(1, &buttons, stick)) s[1].trigger = (buttons & kButtonZr) != 0;
        // Read HookshotComponent+0x6b4 (3 = valid stickable wooden target) on P2's held slot-3 Hookshot/Longshot.
        if (s[1].item == Item::hookshot || s[1].item == Item::longshot) {
            const auto rd = [&memory](std::uint64_t a, auto& out) {
                return memory.read(a, std::span<std::uint8_t>(reinterpret_cast<std::uint8_t*>(&out), sizeof(out)));
            };
            std::uint64_t parts = 0, eu = 0, holder = 0, wep = 0, wparts = 0, hc = 0;
            std::uint32_t id = 0xFFFFFFFFu, stick_st = 0;
            constexpr std::uint64_t kSlot3 = 0x20ull + 0x18ull * 3ull;
            if (rd(seat.actor + 0x270ull, parts) && parts > 0x1000000ull &&
                rd(parts + 0x1e0ull, eu) && eu > 0x1000000ull &&
                rd(eu + kSlot3 + 0x10ull, id) && id != 0xFFFFFFFFu &&
                rd(eu + kSlot3 + 0x08ull, holder) && holder > 0x1000000ull &&
                rd(holder + 0x40ull, wep) && wep > 0x1000000ull &&
                rd(wep + 0x270ull, wparts) && wparts > 0x1000000ull &&
                rd(wparts + 0x298ull, hc) && hc > 0x1000000ull &&
                rd(hc + 0x6b4ull, stick_st)) {
                p2_hook_hit_valid = (stick_st == 3u);
            }
        }
    }
    const bool adult = game->FirstAdult();
    for (int p = 0; p < kPlayers; p++) {
        const std::size_t i = static_cast<std::size_t>(p);
        const Detector::Out o = st.det[i].Step(split && Aiming(s[i]), s[i].item, dt, sw);
        PlayerNow n;
        n.mix = o.mix, n.aiming = o.aiming, n.item = o.item;
        if (p == 1) {
            n.hit_valid = p2_hook_hit_valid;
            static bool prev_hook_valid = false;
            if (p2_hook_hit_valid && !prev_hook_valid) {
                CoopLocalHaptics::The().Trigger(CoopLocalHaptics::Event::hook_stick, 1.0f, log);
            }
            prev_hook_valid = p2_hook_hit_valid;
        }
        if (p == 1 && sw.cam && o.item != Item::none) n.aim_fov_rad = ParamsFor(o.item, adult).fovy_deg * kDeg;
        board.Set(p, n);
        if (!log) continue;
        if ((o.started || o.ended) && st.said < 80) {
            st.said++;
            if (o.started)
                log("local co-op: aim: player " + std::to_string(p + 1) + " aims the " + ItemText(o.item) + " (by " +
                    HowText(s[i]) + ", command '" + command[i] + "'): " +
                    (p == 1 ? std::string(sw.cam ? "her aim camera" : "her follow camera (LICHII_COOP_LOCAL_AIM_CAM=0)") +
                                  (sw.fov ? ", her own angle" : "") + (sw.reticle ? ", her reticle" : "")
                            : std::string("the game's aim camera and pointer")) +
                    (sw.BlurFor(p) ? ", the edge blur in this player's view only" : ", no edge blur of ours"));
            else
                log("local co-op: aim: player " + std::to_string(p + 1) + " stops aiming (command '" + command[i] + "')");
        }
        if (s[i].item != Item::none && !command[i].empty() && st.commands_said.size() < 48 &&
            st.commands_said.insert(std::to_string(p + 1) + command[i]).second)
            log("local co-op: aim: player " + std::to_string(p + 1) + " holds the " + ItemText(s[i].item) + ", command '" +
                command[i] + "' (" + (AimCommand(command[i], sw.anims) ? "an aiming command" : "not an aiming command") +
                (s[i].trigger ? ", the item button held" : "") + ")");
    }
}

// Player 2's camera, before its Driver steps: her follow camera held behind her while she aims; her aim look kept for
// AfterCamera. `actor`: her Player (0: none).
inline void BeforeCamera(int player, std::uint64_t actor, const ReadFn& read, CoopLocalCam2::In& in) {
    using namespace CoopLocalAim;
    State& st = St();
    st.look.reset(), st.look_mix = 0.0;
    const Switches& sw = TheSwitches();
    if (player != 1 || !sw.on || !sw.cam) return;
    const PlayerNow n = TheBoard().Get(1);
    Detector::Out d;
    d.aiming = n.aiming, d.mix = n.mix, d.item = n.item, d.started = n.aiming && !st.cam_aiming;
    st.cam_aiming = n.aiming;
    if (n.mix <= 0.0 && !n.aiming) {
        (void)st.cam.Step(d, AimCam::In{}, sw);   // (forgets its yaw)
        return;
    }
    AimCam::In ci;
    ci.feet = in.feet, ci.adult = in.adult, ci.dt = in.dt, ci.speed_scale = in.speed_scale;
    if (in.sticks) {
        ci.stick_x = static_cast<float>((*in.sticks)[2] / kStickMax);
        ci.stick_y = static_cast<float>((*in.sticks)[3] / kStickMax);
    }
    std::array<float, 9> rows{};
    if (actor != 0 && read && read(actor + kActorRotation, rows.data(), sizeof rows))
        ci.forward = Vec3{rows[2], rows[5], rows[8]};
    std::optional<double> hold;
    st.look = st.cam.Step(d, ci, sw, &hold);
    st.look_mix = n.mix;
    if (hold) in.hold_yaw = hold;
}
// ... and after it: her aim look eased over the follow look it made.
inline void AfterCamera(int player, CoopLocalCam2::Out& out) {
    State& st = St();
    if (player != 1 || !st.look || !out.look || !(st.look_mix > 0.0)) return;
    const CoopLocalAim::Look follow{out.look->eye, out.look->target};
    const CoopLocalAim::Look b = CoopLocalAim::Blend(follow, *st.look, st.look_mix);
    out.look->eye = b.eye, out.look->target = b.target;
    if (CoopLocalAimP1P2::TheProbeOn())   // (rc2r1-aim-p1p2: her aim view's way, for the shot probe's heading check)
        CoopLocalAimP1P2::TheViewNote().Set(b.eye, b.target, static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                                 std::chrono::steady_clock::now().time_since_epoch()).count()));
}

// The view thread, hos_coop_local_view_ratio (patch 0026, main+0x4c5334: the build stored the camera's angle at
// projection +0xa0 and its sin / cos / tan at +0xa4..+0xac, and sets the dirty byte right after this hook). `player`:
// whose build (0, 1; -1: not a split build). Player 1's builds are read, never written.
inline void OnBuild(int player, std::uint64_t projection, const ReadFn& read, const WriteFn& write, const LogFn& log = {}) {
    using namespace CoopLocalAim;
    const Switches& sw = TheSwitches();
    if (!sw.on || projection == 0 || player < 0 || player >= kPlayers || !read) return;
    const CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (game == nullptr || !game->HasSeats() || !game->SplitNow()) return;
    float live = 0.0f;
    if (!read(projection + kProjAngle, &live, sizeof live) || !std::isfinite(live)) return;
    Board& board = TheBoard();
    if (player == 0) board.NoteP1Angle(live);
    if (player == 0 && log && CoopLocalAimP1P2::TheProbeOn()) {   // (rc2r1-aim-p1p2, B114: whose aim view his half shows)
        static CoopLocalAimP1P2::AngleSettle settle;   // (the view thread's own)
        if (const auto deg = settle.Step(board.Get(0).aiming, live)) log(CoopLocalAimP1P2::AngleLine(*deg));
    }
    if (!sw.fov || !write) return;
    static FovLatch latch;   // (the view thread's own)
    const PlayerNow p1 = board.Get(0), p2 = board.Get(1);
    const std::optional<float> angle = latch.Build(player, live, p1.mix, p2.mix, p2.aim_fov_rad, sw);
    if (!angle) return;
    const std::array<float, 3> trig = TrigOf(*angle);
    const bool ok = write(projection + kProjAngle, &*angle, sizeof(float)) &&
                    write(projection + kProjTrig, trig.data(), sizeof trig);
    static int said = 0;
    if (log && said < 20 && (p2.aiming || p1.aiming)) {
        static bool p2_was = false, p1_was = false;
        if (p2.aiming != p2_was || p1.aiming != p1_was) {
            said++;
            log("local co-op: aim: player 2's builds get the angle " + std::to_string(*angle / kDeg).substr(0, 5) +
                " degrees (the build had " + std::to_string(live / kDeg).substr(0, 5) + (p2.aiming ? "; she aims" : "") +
                (p1.aiming ? "; player 1 aims: his narrowed angle stays in his half" : "") + ")" + (ok ? "" : ": NOT written"));
        }
        p2_was = p2.aiming, p1_was = p1.aiming;
    }
}

// Any thread (the renderer's present thread): the edge blur for `player`'s view, or 0.
inline int Fx(int player, float out[4]) {
    using namespace CoopLocalAim;
    if (out == nullptr) return 0;
    const Switches& sw = TheSwitches();
    if (!sw.on) return 0;
    const CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (game == nullptr || !game->HasSeats() || !game->SplitNow()) return 0;
    const auto f = FxFor(player, TheBoard().Get(player).mix, sw);
    if (!f) return 0;
    out[0] = f->strength, out[1] = f->start, out[2] = f->end, out[3] = f->radius_px;
    return 1;
}

}  // namespace CoopLocalAimGame
