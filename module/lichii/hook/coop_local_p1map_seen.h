// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2ui-hud2): whether player 1's own game minimap is known to be on screen, for player 2's
// marker over it (coop_local_map_marks.h, LICHII_COOP_LOCAL_P1MAP_MARKS). Credit: ChaoticSPARTAN1.
//
// rc2ui-hud2 review B1 (2026-11-21): her marker over player 1's minimap was drawn whenever his area has a map picture.
// Round saa6 (HyruleField_Adult, KokiriForest_Adult: both have one) shows NO game minimap in player 1's half in any
// still, so the marker would have floated alone on the scenery; the same in his events and under his carousel.
// What is known about the game's minimap, and what this gate asks:
//  - its screen is MapMenu_00 (vtable 0x84c08300, coop_local_hud_anchor.h). The HUD site (Game::HudFit, the canvas
//    thread) notes each frame that draws it (Screen). Drawn in the last kScreenMs: maybe up. Not drawn: surely not.
//    NOT enough on its own: saa6's log notes and fits MapMenu_00 the same way as sak12's (last-run-log 3022 / 4127),
//    yet saa6 shows no minimap. The screen also holds the small keys and the pause Map page, so its canvas may be
//    drawn with the minimap's part hidden [the pane's own visibility is not read yet: the follow-up].
//  - player 1 in an event or a talk: the game puts its HUD away (read_event_running of his Link, the calc thread at the
//    HUD's 10-a-second pace). Not read in the last kEventStaleMs: not known, so not up.
//  - player 1's quick swap carousel up (rc2ui-hud's board, coop_local_hud2_gate.h), or a game menu in front
//    (patch 0018's menu state): not up.
// Since none of this proves the minimap is up, LICHII_COOP_LOCAL_P1MAP_MARKS is OFF unless "1" (opt-in) until a real
// visibility signal exists. Every change of the answer is said in the log (with its reason), so a round with
// LICHII_COOP_LOCAL_P1MAP_MARKS=1 and stills tells whether the screen note follows what the game shows.
//
// Standard C++ only (tests/lichii/local_map_marks_test.cpp); also included by coop_local_game.cpp (the note).
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>

namespace CoopLocalP1MapSeen {

inline constexpr std::uint64_t kMapMenuScreen = 0x84c08300;   // MapMenu_00 (coop_local_hud_anchor.h kScreens)
inline constexpr std::int64_t kScreenMs = 200;                // drawn within this: its screen is up (about 6 frames at 30)
inline constexpr std::int64_t kEventStaleMs = 1000;           // his event flag older than this: not known

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

class Seen {
public:
    // The canvas thread: MapMenu_00 drawn now.
    void Screen(std::int64_t now_ms = NowMs()) { screen_.store(now_ms, std::memory_order_relaxed); }
    // The calc thread: player 1's Link in an event or not (none: not read).
    void Event(std::optional<bool> running, std::int64_t now_ms = NowMs()) {
        if (!running) return;
        event_.store(*running ? 1 : 0, std::memory_order_relaxed);
        event_at_.store(now_ms, std::memory_order_relaxed);
    }
    bool ScreenUp(std::int64_t now_ms = NowMs()) const { return Fresh(screen_.load(std::memory_order_relaxed), now_ms, kScreenMs); }
    std::optional<bool> EventNow(std::int64_t now_ms = NowMs()) const {
        if (!Fresh(event_at_.load(std::memory_order_relaxed), now_ms, kEventStaleMs)) return std::nullopt;
        return event_.load(std::memory_order_relaxed) != 0;
    }

private:
    static bool Fresh(std::int64_t at, std::int64_t now_ms, std::int64_t within) {
        return at != kNever && now_ms >= at && now_ms - at <= within;
    }
    static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::min();
    std::atomic<std::int64_t> screen_{kNever}, event_at_{kNever};
    std::atomic<int> event_{0};
};
inline Seen& The() {
    static Seen s;
    return s;
}

// The answer, with its reason (the first that holds, in this order).
enum class Why : std::uint8_t { up, off, carousel, menu, no_screen, event, event_unknown };
inline const char* NameOf(Why w) {
    switch (w) {
    case Why::up: return "up";
    case Why::off: return "off (LICHII_COOP_LOCAL_P1MAP_MARKS is not 1)";
    case Why::carousel: return "his quick swap carousel is up";
    case Why::menu: return "a game menu is in front";
    case Why::no_screen: return "the game's MapMenu_00 is not drawn";
    case Why::event: return "player 1 is in an event";
    case Why::event_unknown: return "player 1's event flag is not read";
    }
    return "?";
}
struct In {
    bool on = false;                 // LICHII_COOP_LOCAL_P1MAP_MARKS=1
    bool carousel_free = true;       // CoopLocalHud2Gate::FreeNow(0)
    bool menu_open = false;          // CoopMapPage::MenuState()->menu_open (no patch 0018: false)
    bool screen = false;             // Seen::ScreenUp
    std::optional<bool> event;       // Seen::EventNow
};
inline Why WhyOf(const In& in) {
    if (!in.on) return Why::off;
    if (!in.carousel_free) return Why::carousel;
    if (in.menu_open) return Why::menu;
    if (!in.screen) return Why::no_screen;
    if (!in.event) return Why::event_unknown;
    if (*in.event) return Why::event;
    return Why::up;
}

}  // namespace CoopLocalP1MapSeen
