// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (rc2-auto-24, ledger B085): the shot probe's game side (coop_local_shot_probe.h). Called from the hook's
// local frame (coop_hook.cpp LocalFrameOff) after CoopLocalGame::Frame. Reads only: the ammo flags, player 1's Link and
// player 2's Player (place, animation command) and the game's actor list. Nothing unless player 2's Player exists and
// LICHII_COOP_LOCAL_SHOT_PROBE is not 0. Credit: ChaoticSPARTAN1.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_fairy.h"
#include "coop_local_boss_camera.h"
#include "coop_local_aim_p1p2.h"
#include "coop_local_aim.h"
#include "coop_local_game.h"
#include "coop_local_shot_probe.h"
#include "coop_puppet.h"

namespace CoopLocalShotProbeGame {

// The actor list walk (CoopFairy::WalkActors) reads through a Guest: this one reads the game's memory and never writes.
class ReadOnlyGuest final : public CoopPuppet::Guest {
public:
    explicit ReadOnlyGuest(coop::host::GameMemory& memory) : memory_(memory) {}
    bool Read(std::uint64_t address, void* out, std::size_t size) override {
        return address != 0 && memory_.read(address, std::span<std::uint8_t>(static_cast<std::uint8_t*>(out), size));
    }
    bool Write(std::uint64_t, const void*, std::size_t) override { return false; }

private:
    coop::host::GameMemory& memory_;
};

inline void Frame(coop::host::GameMemory& memory, const std::optional<CoopPuppet::Vec3>& p1_position,
                  const std::function<void(const std::string&)>& log = {}) {
    namespace P = CoopLocalShotProbe;
    static const P::Switches& sw = P::TheSwitches();
    if (!sw.on) return;
    static P::Tracker tracker;
    static std::uint64_t next_ms = 0;
    std::uint64_t p2 = 0;
    for (const CoopLocalGame::SeatNow& s : CoopLocalGame::Seats())
        if (s.player == 1) p2 = s.actor;
    if (p2 == 0) {
        if (tracker.Tracks() != 0) tracker.Forget();
        return;
    }
    const std::uint64_t now_ms = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    if (now_ms < next_ms) return;
    next_ms = now_ms + sw.period_ms;

    coop::host::GameFlags flags(memory);
    P::Ammo ammo;
    ammo.arrows = flags.get_int(P::kArrowStock);
    ammo.arrow_cap = flags.get_int(P::kArrowCap);
    ammo.seeds = flags.get_int(P::kSeedStock);
    ammo.seed_cap = flags.get_int(P::kSeedCap);

    P::Who who;
    if (p1_position) who.p1 = P::V3{(*p1_position)[0], (*p1_position)[1], (*p1_position)[2]};
    coop::host::PlayerReader reader(memory);
    if (const auto a = reader.read_animation()) who.p1_anim = a->name;
    reader.set_actor(p2);
    if (const auto at = reader.read_position()) who.p2 = P::V3{(*at)[0], (*at)[1], (*at)[2]};
    if (const auto a = reader.read_animation()) who.p2_anim = a->name;
    if (CoopLocalAimP1P2::TheProbeOn()) {   // (rc2r1-aim-p1p2: which way each player aims / faces; reads only)
        namespace A = CoopLocalAimP1P2;
        who.headings = true;
        const auto face = [&](std::uint64_t actor) -> std::optional<A::F3> {
            std::array<float, 9> rows{};
            if (actor == 0 || !memory.read(actor + 0x328, std::span<std::uint8_t>(reinterpret_cast<std::uint8_t*>(rows.data()), sizeof rows)))
                return std::nullopt;
            return A::ForwardOfRows(rows);
        };
        coop::host::PlayerReader own(memory);
        who.refs.p1_face = face(own.find_player_actor().value_or(0));
        who.refs.p2_face = face(p2);
        if (CoopLocalAim::TheBoard().Get(1).aiming) who.refs.p2_view = A::TheViewNote().Get(now_ms);
    }

    ReadOnlyGuest guest(memory);
    std::vector<P::Seen> seen;
    std::optional<P::V3> gohma;
    CoopFairy::WalkActors(guest, memory.main_base(), [&](std::uint64_t actor) {
        if (seen.size() >= P::kMostTracks || !CoopFairy::ActorPresent(guest, actor)) return false;
        std::optional<P::Kind> kind;
        if (CoopFairy::ActorNamed(guest, actor, "NormalArrow")) kind = P::Kind::arrow;
        else if (CoopFairy::ActorNamed(guest, actor, "Shootable_DekuSeed")) kind = P::Kind::seed;
        else if (!gohma && CoopFairy::ActorNamed(guest, actor, "Enemy_DungeonBoss_Gohma")) {
            P::V3 pos{};
            if (guest.Read(actor + CoopPuppet::addr::kActorPosition, pos.data(), sizeof pos)) gohma = pos;
        }
        if (!kind) return false;
        P::V3 at{};
        if (!guest.Read(actor + CoopPuppet::addr::kActorPosition, at.data(), sizeof at)) return false;
        seen.push_back({actor, *kind, at});
        return false;
    });
    if (who.p1 && who.p2)
        CoopLocalBossCamera::TheBoard().Publish(gohma, *who.p1, *who.p2, CoopLocalBossCamera::Clock::now());
    for (const std::string& line : tracker.Step(now_ms, ammo, who, seen))
        if (log) log("local shots: " + line);
}

}  // namespace CoopLocalShotProbeGame
