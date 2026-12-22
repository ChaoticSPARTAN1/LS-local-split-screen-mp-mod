// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (campause): the plus / minus press window ends the moment the pause it opened is gone.
//
// Round M8 made a press of plus or minus while split take the whole picture at once for kPressWholeMs (700 ms,
// coop_local_split.h PressWhole), because the world freezes (the pause screen is up) about 250 ms after the press and
// the frozen world only then takes over. A pause opened and closed again inside those 700 ms kept the picture whole
// until the window ran out, after the world was already moving again. Now, once the world has frozen after a press
// (the pause, the map: the game's own menu is up) and moves again (the menu is gone), that press no longer keeps the
// picture whole: the split comes back on the first frame the world moves.
// Only the frozen world arms it (not the menu canvas watch: a keep-whole canvas is noted once when the pause screen is
// set up, about 25 ms after the press, well before the world freezes, and would end the window too early).
// Off: LICHII_COOP_LOCAL_PRESS_END=0 (the full 700 ms as in round M8).
// Standard C++ only, so the tests build it.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace CoopLocalPressEnd {

inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_PRESS_END")) {
    return !(value != nullptr && std::strcmp(value, "0") == 0);
}

class Window {
public:
    explicit Window(bool on = On()) : on_(on) {}
    // Each frame (the calc thread): `in_window` the press's own window (PressWhole), `press_ms` that press (0: none),
    // `frozen` the world is frozen now. Whether the press still keeps the picture whole.
    bool Step(bool in_window, std::int64_t press_ms, bool frozen) {
        if (press_ms != press_ms_) press_ms_ = press_ms, froze_ = false, ended_ = false;
        if (frozen) froze_ = true;
        if (on_ && froze_ && !frozen && in_window) ended_ = true;
        return in_window && !(on_ && ended_);
    }
    // Whether the last Step ended a press window early (for the log).
    bool Ended() const { return ended_; }

private:
    bool on_ = true;
    std::int64_t press_ms_ = 0;
    bool froze_ = false, ended_ = false;
};

}  // namespace CoopLocalPressEnd
