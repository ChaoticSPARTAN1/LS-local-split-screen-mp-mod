// SPDX-License-Identifier: GPL-3.0-or-later
// Test only, the game side of `place2 X Y Z` (coop_test_place2.h): the present thread asks (coop_testinput.cpp), the
// calc thread moves. Player 2's actor is read from CoopLocalGame::Seats() on the calc thread only (the seats are the
// calc thread's), then moved the way CoopBoss's mover moves player 1's Link for `place`: its place written at +0x31c,
// then the actor's own set-matrix call (vtable slot 0x218, 0x4c6580(actor, 0)), so the physics body follows.
// Only included by coop_testinput.cpp's game part (LICHII_COOP). Off-switch: LICHII_COOP_TEST_PLACE2=0.
// Credit: ChaoticSPARTAN1.
#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "common/logging.h"
#include "coop_callers.h"
#include "coop_local_game.h"
#include "coop_puppet.h"
#include "coop_test_place2.h"

namespace CoopTestPlace2 {

inline constexpr int kCallerOrder = 51;  // just after CoopBoss's mover (50), which moves player 1 for `place`

class Mover {
public:
    // Present thread: queued for the next calc frame (a second ask before then replaces the first).
    void Want(std::uint64_t main, std::array<float, 3> at) {
        std::call_once(added_, [this] {
            CoopCallers::Add(kCallerOrder, [this](CoopPuppet::Guest& guest, bool after_call, std::uint64_t,
                                                  std::uint64_t) { return Step(guest, after_call); });
        });
        std::lock_guard lock(mutex_);
        want_ = Ask{main, at};
    }

    // Calc thread (a CoopCallers caller): one call at most, the set-matrix of player 2's Player.
    std::optional<CoopPuppet::Call> Step(CoopPuppet::Guest& guest, bool after_call) {
        if (after_call) return std::nullopt;
        std::optional<Ask> ask;
        {
            std::lock_guard lock(mutex_);
            ask = std::exchange(want_, std::nullopt);
        }
        if (!ask) return std::nullopt;
        const auto& at = ask->at;
        std::vector<Seat> seats;
        for (const CoopLocalGame::SeatNow& s : CoopLocalGame::Seats()) seats.push_back({s.player, s.actor});
        const Pick pick = ActorOf(seats, 1);
        std::uint32_t state = 0;
        const bool read = pick.why == Why::ok &&
                          guest.Read(pick.actor + CoopPuppet::addr::kActorState, &state, sizeof state);
        Why why = AfterPick(pick, read, state);
        if (why == Why::ok) {
            const float place[3] = {at[0], at[1], at[2]};
            if (!guest.Write(pick.actor + CoopPuppet::addr::kActorPosition, place, sizeof place)) {
                why = Why::not_written;
            }
        }
        LOG_INFO(Core, "{}", Line(why, at[0], at[1], at[2]));
        if (why != Why::ok) return std::nullopt;
        CoopPuppet::Call c;
        c.function = ask->main + CoopPuppet::addr::kSetMatrix;
        c.x[0] = pick.actor;
        c.x[1] = 0;
        return c;
    }

private:
    struct Ask {
        std::uint64_t main = 0;
        std::array<float, 3> at{};
    };
    std::once_flag added_;
    std::mutex mutex_;
    std::optional<Ask> want_;
};

inline Mover& TheMover() {
    static Mover mover;  // kept for the whole run: the callers list holds it
    return mover;
}

inline bool On() {
    static const bool on = OnFrom(std::getenv("LICHII_COOP_TEST_PLACE2"));
    return on;
}

// Present thread, from the test commands. True when asked (the calc thread then logs "coop: test P2 place ...:
// moved" or why not); false when refused here (and the refusal is logged).
inline bool Ask(std::uint64_t main, std::array<float, 3> at) {
    const Why why = Check(On(), main, at[0], at[1], at[2]);
    if (why != Why::ok) {
        LOG_INFO(Core, "{}", Line(why, at[0], at[1], at[2]));
        return false;
    }
    TheMover().Want(main, at);
    LOG_INFO(Core, "coop: test P2 place {:.2f} {:.2f} {:.2f}: asked", at[0], at[1], at[2]);
    return true;
}

}  // namespace CoopTestPlace2
