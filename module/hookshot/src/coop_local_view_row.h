// SPDX-License-Identifier: GPL-3.0-or-later
// The row "Upscaler in split" of the Local co-op page, as the module's stamping half has it
// (hookshot/src/coop_local_game_views.cpp fills these, lichii/hook/coop_local_viewtag.h has the words).
// Coop/plans/fsr4-split/03-plan-final.md sections 2.1 and 10. ChaoticSPARTAN1 2026-11-19: FSR 4 is the default once it works,
// Smooth stays selectable on the row. Credit: ChaoticSPARTAN1.
//
// The row exists only while the stamp code is in (the seam is filled: LICHII_COOP_LOCAL_UPSCALER, its test file, or
// the default's switch LICHII_COOP_LOCAL_UPSCALER_DEFAULT=fsr4). Otherwise Get().shown is false, the page has no such
// row and SetSaved does nothing: the module is the view manager's own, as before.
#pragma once

#include <string>

namespace CoopLocalViewRow {

struct State {
    bool shown = false;      // the page draws the row
    bool fixed = false;      // the environment or the test file decided: the row cannot be changed
    bool fsr4 = false;       // the choice now (false: Smooth)
    std::string value;       // "FSR 4", "Smooth", "FSR 4 (now: Smooth)"
    std::string help;        // what it is, and why Smooth runs when it does
};

// Any thread (atomics only). `seated`: a second player is seated (the page knows: Player 2 "Joined").
State Get(bool seated);

// The saved word (coop-options.ini `split_upscaler`: "fsr4", "smooth", "" = not saved): at the module's start
// (at_boot) and each time the row changes it. The environment and the test file count over it. Calc or menu thread.
void SetSaved(const std::string& word, bool at_boot);

}  // namespace CoopLocalViewRow
