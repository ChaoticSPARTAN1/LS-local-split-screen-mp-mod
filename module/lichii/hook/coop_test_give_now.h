// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the test command `give` applied at once when no co-op frame applies it. Credit: ChaoticSPARTAN1.
//
// `give NAME` (coop_testinput.cpp) only queues the gift; CoopCheats::Frame applies the queue on the online co-op
// frame. Split screen runs with co-op off (LocalFrameOff), so that frame never runs and no gift was ever applied:
// every split round's log has "coop: test give ...: queued" and not one "coop: cheat:" line (b6r1, saa0, sak0, sak0r2,
// sak12, so1b, so2, so4; so1 ran with the cheats off). Bug #5 of the RC2 list (no bomb bag, so Saria's hurt cell
// did nothing) is one result.
//
// LICHII_COOP_TEST_GIVE_NOW:
//   unset, empty, "1" or "auto": give at once only when no co-op frame applied the queue in the last 2 s (split
//                                screen; an online co-op launch keeps its frame, so nothing changes there)
//   "always":                    give at once every time (tests)
//   "0" or "off":                never: RC2 exactly (queued only)
//   anything else:               auto
// Read once. Standard C++ only: tests/lichii/test_give_now_test.cpp.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <string_view>

namespace CoopTestGiveNow {

enum class Mode { off, automatic, always };

// A co-op frame that applied the queue this long ago or longer is not running.
inline constexpr std::uint64_t kStaleUs = 2'000'000;

// `value`: the switch's text (nullptr: unset).
inline Mode Parse(const char* value) {
    if (value == nullptr) return Mode::automatic;
    const std::string_view text(value);
    if (text == "0" || text == "off") return Mode::off;
    if (text == "always") return Mode::always;
    return Mode::automatic;
}

inline Mode Get() {
    static const Mode mode = Parse(std::getenv("LICHII_COOP_TEST_GIVE_NOW"));
    return mode;
}

// `last_frame_us`: when a co-op frame last applied the queue (0: never). `now_us` >= 1.
inline bool Now(Mode mode, std::uint64_t now_us, std::uint64_t last_frame_us) {
    if (mode == Mode::off) return false;
    if (mode == Mode::always) return true;
    if (last_frame_us == 0) return true;
    if (now_us < last_frame_us) return false;   // a frame stamped after this reading: it runs
    return now_us - last_frame_us >= kStaleUs;
}

}  // namespace CoopTestGiveNow
