// SPDX-License-Identifier: GPL-3.0-or-later
// Puppet actors the game has handed over but not finished: none is ever left behind. Credit: ChaoticSPARTAN1.
//
// The fault (round TS1, 2026-11-17): player 2's Saria changes tunic in the pause menu, so the Director deletes her
// puppet and creates the outfit one (CoopSaria_Adult_Goron) while the world is frozen. The game takes the request and
// hands the actor over, but does not finish making it in a pause: it stays in state 3. After its create timeout the
// Director gave up, and its next create forgot that actor (slot.taken = 0) without deleting it. Twice in that round
// (a Goron and a Zora one). On unpause the game finished both: two more Saria actors standing in her, each in Link's
// tunic and cap the game puts on a puppet from the game data (never taken off, never posed, never deleted). That was
// the dark pointed cap, the hair tuft, the straps and the second boots around her, for the rest of the scene.
//
// The rule now, for every puppet of the Director's:
//   - A create that has timed out is waited for as long as the game still has its actor and has not finished it
//     (Keeper::kStuckMs at most): no second actor is made beside it. When the game finishes it, it goes live as any
//     puppet does and is deleted the usual way if another actor is wanted by then.
//   - An actor the Director does give up on (still unfinished after kStuckMs, or a tunic actor's fallback timeout) is
//     kept on the Keeper's list. When the game has finished it, it is parked under the floor at once and deleted with
//     the game's own call. An address that is freed, or is another actor by then, is never written or deleted.
//
// Switch (read once): LICHII_COOP_PUPPET_KEEP_MADE
//   unset  on while local co-op is installed (split screen), off otherwise: the normal co-op launch as before
//   1/on   on everywhere
//   0/off  never: a timed-out actor is forgotten, as before (the fault above)
//
// No emulator code here, and nothing of coop_puppet.h: tested in tests/lichii/puppet_made_test.cpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace CoopPuppetMade {

enum class Mode : std::uint8_t { off, local, on };
// From the variable's value (null: unset).
Mode ModeFrom(const char* value);
// The process's mode (read once).
Mode TheMode();
constexpr bool On(Mode mode, bool local_coop) { return mode == Mode::on || (mode == Mode::local && local_coop); }

// Guest memory and where an actor keeps what is read (the Director's own addresses, CoopPuppet::addr).
struct Memory {
    std::function<bool(std::uint64_t, void*, std::size_t)> read;
    std::function<bool(std::uint64_t, const void*, std::size_t)> write;
};
struct Layout {
    std::uint64_t state = 0x2c;             // u32
    std::uint64_t position = 0x31c;         // 3 floats
    std::uint64_t position_request = 0x358; // 3 floats
    std::uint64_t name = 0x260;             // char*
    std::uint32_t present = 4;
    float drop = 500.0f;                    // a parked actor is this far under where it was made
};
// The engine has deleted it, or is deleting it (as the Director's Gone: main+0x37cca0).
constexpr bool Gone(std::uint32_t state) { return state >= 7 && state <= 11; }

// What a create that has run past its timeout does.
enum class Timeout : std::uint8_t {
    retry,     // as before: nothing was handed over (or the switch is off); try again
    wait,      // the game has the actor and is still making it: wait for it
    give_up,   // try again, and the actor goes on the list (Keeper::GiveUp)
};

class Keeper {
public:
    static constexpr std::uint64_t kStuckMs = 60000;      // an unfinished actor is waited for this long in all
    static constexpr std::uint64_t kAskAgainMs = 5000;    // a delete the game did not act on is asked again
    static constexpr int kAsks = 3;                       // this often; then it stays parked, with one line
    static constexpr std::size_t kMost = 32;              // (a bound, never reached in play)

    using Log = std::function<void(const std::string&)>;

    // `on`: the switch. `have`: the actor was handed over and is still that actor (its vtable), with `state` read.
    // `fallback`: this timeout counts towards a fallback (a tunic actor before any was proven): not waited for.
    // `waited_ms`: since the create.
    static Timeout OnTimeout(bool on, bool have, std::uint32_t state, bool fallback, std::uint64_t waited_ms);

    // The Director gives up on a handed-over actor: remembered until the game has finished it.
    void GiveUp(const Memory& memory, const Layout& layout, std::uint8_t number, const std::string& name,
                std::uint64_t actor, std::uint64_t vtable, std::uint64_t now_ms, const Log& log);
    // Once a calc frame. `in_use`: the actors the Director's slots hold now (never touched here). Drops what is
    // gone, parks what the game has finished.
    void Frame(const Memory& memory, const Layout& layout, const std::vector<std::uint64_t>& in_use,
               std::uint64_t now_ms, const Log& log);
    // The next actor to delete with the game's call (actor, 0), if one is due. The caller then calls Asked with
    // the call's result, or NotAsked when the call was not made.
    std::optional<std::uint64_t> NextDelete(std::uint64_t now_ms);
    void Asked(std::uint64_t result, const Log& log);
    void NotAsked();

    std::size_t Size() const { return kept_.size(); }
    bool Holds(std::uint64_t actor) const;

private:
    struct Kept {
        std::uint8_t number = 0;
        std::string name;
        std::uint64_t actor = 0;
        std::uint64_t vtable = 0;
        bool named = false;             // its name was read as `name` when it was given up: checked from then on
        bool parked = false;
        std::array<float, 3> park{};    // where it is held once the game has finished it
        int asks = 0;
        std::uint64_t asked_ms = 0;
    };
    static std::string Who(const Kept& k);
    std::vector<Kept> kept_;
    std::uint64_t asking_ = 0;   // the actor of the delete call being made; 0 none
};

}  // namespace CoopPuppetMade
