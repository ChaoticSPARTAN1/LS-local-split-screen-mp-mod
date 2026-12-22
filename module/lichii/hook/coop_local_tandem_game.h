// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: tandem co-op horseback riding (coop_local_tandem.h) game-side per-frame step.
// Called each frame from CoopHook (coop_hook.cpp) before CoopLocalHud::Frame and CoopPuppet::Publish.
// Credit: ChaoticSPARTAN1.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop/host/scene.hpp"
#include "coop_character.h"
#include "coop_local_game.h"
#include "coop_local_guide_sets.h"
#include "coop_local_hud.h"
#include "coop_local_minigame.h"
#include "coop_local_ocarina_self.h"
#include "coop_local_saria.h"
#include "coop_local_tandem.h"

namespace CoopLocalTandemGame {

inline bool IsHorseAnim(std::string_view a) {
    if (CoopLocalHud::StartsWith(a, "HorseAccess")) return false;
    return CoopLocalGuideSets::Riding(a) || coop::host::activity_of(a) == coop::host::Activity::riding ||
           CoopLocalHud::StartsWith(a, "Horse") || CoopLocalHud::StartsWith(a, "Mount") ||
           CoopLocalHud::StartsWith(a, "Dismoun") || CoopLocalHud::StartsWith(a, "GetOnHorse");
}

// Call BEFORE CoopLocalGame::Frame so AddTargets & spawn_trail_ see P1's mounted state on the exact frame P1 mounts.
inline void NoteMountBeforeLocal(const std::optional<coop::host::PlayerReading>& full) {
    CoopLocalTandem::Live& tandem = CoopLocalTandem::The();
    if (!tandem.Switch().on || !full) return;
    const bool on_horse = full->animation && IsHorseAnim(full->animation->name);
    tandem.NoteP1Mount(on_horse, full->position, full->rotation);
}

inline void Frame(coop::host::GameMemory& memory, const std::optional<coop::host::PlayerReading>& full,
                  const std::function<void(const std::string&)>& log = {}) {
    CoopLocalTandem::Live& tandem = CoopLocalTandem::The();
    if (!tandem.Switch().on) return;

    const CoopLocalGame::Game* game = CoopLocalGame::Installed();
    std::uint64_t p2_actor = 0;
    if (game != nullptr) {
        for (const CoopLocalGame::SeatNow& s : game->Seats()) {
            if (s.player == 1) {
                p2_actor = s.actor;
                break;
            }
        }
    }

    CoopLocalTandem::FrameIn in;
    in.split = game != nullptr && game->SplitNow();
    in.in_horse_minigame = CoopLocalMinigame::The().HorseActive();
    in.p2_actor = p2_actor;
    in.p2_saria = true;  // both Saria and Link-P2 ride tandem cleanly via CoopPuppet
    in.p2_ocarina = CoopLocalOcarinaSelf::The().IsOut(1);

    coop::host::PlayerReader p1(memory);
    in.p1_actor = p1.find_player_actor().value_or(0);
    std::optional<std::string> p1_anim;
    if (full) {
        in.event = full->event_running.value_or(false);
        if (full->scene) in.scene = *full->scene;
        in.p1_pos = full->position;
        in.p1_rot = full->rotation;
        if (full->animation) p1_anim = full->animation->name;
    } else if (in.p1_actor != 0) {
        in.event = p1.read_event_running().value_or(false);
        if (const auto sc = p1.read_scene()) in.scene = *sc;
        in.p1_pos = p1.read_position();
        in.p1_rot = p1.read_rotation();
        if (const auto a = p1.read_animation()) p1_anim = a->name;
    }
    if (p1_anim) {
        const std::string_view a(*p1_anim);
        in.p1_riding = CoopLocalGuideSets::Riding(a);
        in.p1_dismounting = CoopLocalHud::StartsWith(a, "Dismoun") || CoopLocalHud::StartsWith(a, "HorseDead");
    }

    // Keep P1's grounded beside-horse anchor updated even while P2 is hidden during mount cutscenes.
    const bool p1_on_horse = in.p1_riding || in.p1_dismounting || (p1_anim && IsHorseAnim(*p1_anim));
    tandem.NoteP1Mount(p1_on_horse, in.p1_pos, in.p1_rot, in.horse_pos);

    if (game == nullptr || p2_actor == 0) {
        if (tandem.Riding(1) || tandem.CanMount(1) || tandem.HoldIdle(1)) {
            const auto out = tandem.Step({});
            if (!out.note.empty() && log) log(out.note);
        }
        return;
    }

    // Only read P2's position and pad when either already riding or P1 is mounted on a horse (keeps solo/on-foot cheap).
    if (in.p1_riding || tandem.Riding(1) || tandem.CanMount(1) || tandem.HoldIdle(1)) {
        coop::host::PlayerReader p2(memory);
        p2.set_actor(p2_actor);
        in.p2_pos = p2.read_position();
        std::uint64_t buttons = 0;
        std::int32_t stick[4] = {};
        if (game->ReadPad(1, &buttons, stick)) in.p2_buttons = buttons;
    }

    const CoopLocalTandem::FrameOut out = tandem.Step(in);
    if (out.warp_p2) {
        CoopLocalGame::MoveSeatActor(1, *out.warp_p2);
    }
    if (!out.note.empty() && log) log(out.note);
}

}  // namespace CoopLocalTandemGame
