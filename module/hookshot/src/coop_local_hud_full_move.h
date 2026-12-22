// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, player 1's full-size hearts (lichii/hook/coop_local_hud_full.h; stream rc2-auto-7, ledger bug 7,
// credit ChaoticSPARTAN1): the game's thread's part. At each hos_coop_frame (HOS_COOP_SITE_FRAME, the game's own frame,
// not the present thread) the Mover moves PlayerStatus_00's N_ScaleL_00 where the present thread's plan wants it, or
// back home, and says what it did (TheShared().Publish). From home it moves the pane only after the present thread
// said PlayerStatus_00 is hidden (State::ready, review 1 B4). The whole step runs in this thread's turn (review 2, B6:
// CoopLocalHudFull::GameStep), so no present runs inside it; the present in its own turn: nothing this frame.
// Guest memory only, no game function called.
// Nothing runs with LICHII_COOP_LOCAL_HUD_FULL=0 or _FULL_STATUS=0; nothing is written while no plan is up (no split).
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "common/logging.h"
#include "coop_local_hud_full.h"
#include "coop_runtime.h"

namespace CoopLocalHudFullMove {

inline void Frame() {
    static const bool on = CoopLocalHudFull::StatusOn();
    if (!on) return;
    static CoopLocalHudFull::Mover mover = [] {
        CoopLocalHudFull::Mover m;
        m.SetCas([](std::uint64_t a, std::uint32_t expected, std::uint32_t desired, std::uint32_t& seen) {
            if (!CoopRuntime::Cas32(a, expected, desired, seen)) {
                seen = expected;   // (the call itself failed: tried again, at most a few times)
                return false;
            }
            return seen == expected;
        });
        return m;
    }();
    static int said = 0;
    static std::uint64_t left = 0;
    // (what the present wants with its hide, the Mover's step and what it did, all in this thread's turn; the log after)
    const std::optional<CoopLocalHudFull::Out> o = CoopLocalHudFull::GameStep(
        CoopLocalHudFull::TheShared(), mover,
        [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); },
        [](std::uint64_t a, const void* in, std::size_t n) { return CoopRuntime::Write(a, in, n); });
    if (!o) {
        if (++left == 1 || left == 1000)
            LOG_INFO(Core, "coop: local co-op: HUD full size: the present was in its turn for {} ms: N_ScaleL_00's step left "
                           "to the next frame ({} times so far)", CoopLocalHudFull::kGameWait.count(), left);
        return;
    }
    for (const std::string& note : o->notes)
        if (said < 60) said++, LOG_INFO(Core, "coop: local co-op: {}", note);
}

}  // namespace CoopLocalHudFullMove
