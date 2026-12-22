// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2ui-hud2): where the stream's HUD pieces may draw now. Credit: ChaoticSPARTAN1.
//
// rc2ui-hud2 review B2 (2026-11-21): rc2-qs-nopause (on by default) keeps the views split under a quick swap carousel,
// so player 2's HUD draw runs on under it, and every piece this stream adds would sit sharp over the carousel and its
// dark backdrop: her d-pad row, the rupee pop-up, both players' marks on the minimaps and her marker in player 1's
// half. This stream does not make a second carousel gate: it asks rc2ui-hud's (coop_local_guides.h CarouselBoard, set
// by the frame site from the quick swap session; its own switch LICHII_COOP_LOCAL_QS_HUD_GATE=0 turns it off for
// everyone). LICHII_COOP_LOCAL_HUD2_QS_GATE=0: this stream's pieces only are drawn over a carousel again.
//
// Standard C++ only, so the tests build it (tests/lichii/local_hud2_test.cpp).
#pragma once

#include <cstdint>
#include <cstdlib>

#include "coop_local_guides.h"
#include "coop_local_hud.h"

namespace CoopLocalHud2Gate {

inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_HUD2_QS_GATE")) { return !CoopLocalHud::Off(value); }

// Whether the stream's pieces may draw in `seat`'s half (0 player 1, 1 player 2): not while that seat's carousel is
// up, nor while a carousel covers every half (the quick swap's half switch off). Gate off: always.
inline bool Free(int seat, bool on, const CoopLocalGuides::CarouselBoard& board, std::int64_t now_ms) {
    return !on || !board.Covers(seat, now_ms);
}
// The draw thread, now (rc2ui-hud's one board).
inline bool FreeNow(int seat) {
    static const bool on = On();
    return Free(seat, on, CoopLocalGuides::Carousel(), CoopLocalGuides::Board::NowMs());
}

}  // namespace CoopLocalHud2Gate
