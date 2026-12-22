// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the view manager in the module (Coop/plans/split-architecture/03-plan-final.md, phase 1).
// Credit: ChaoticSPARTAN1.
//
// What coop_hookshot.cpp calls. EVERYTHING here is off unless the start asks for it (Enabled below): without one of
// those switches every function returns "not mine" at once and the module behaves exactly as before this file.
//
// On when at least one holds:
//   LICHII_COOP_LOCAL_ROUTE=auto|native|alt|poc     (a route is asked for by name)
//   HOS_COOP_SPLIT_VIEWS set and not 0              (the boot flag of the scene-slot patch: the native research)
//   LICHII_COOP_LOCAL_NATIVE_DIAG=1                 (the native read-outs in the log)
//   LICHII_COOP_LOCAL_LIVE_FILE=<file>              (keys view=, route=, layout=, twin=)
// The other switches (LICHII_COOP_LOCAL_NATIVE_ARM / _PROJ / _FOV, _AUTO, _AUTO_TEST, _TWIN, _VIEW, _ALT_HOLD,
// _CAM_AT_BUILD, _STATE_FILE) only change what an enabled manager does.
#pragma once

#include <cstdint>
#include <string>

struct HosCoopViewState;
struct HosCoopViewReport;

namespace CoopLocalViews {

bool Enabled();
// True once Shutdown ran (never false again in this process): Frame and every hook below return "not mine".
bool Stopped();

// CALC thread, the every-frame site, after the alternate-frame step. Nothing unless Enabled.
void Frame();
// CALC thread: player 2's camera of this frame as the module's own driver made it (null: none); `restarted`: it
// started anew (a new Link or a jump).
void PublishP2(const double eye[3], const double target[3], bool restarted);
// CALC thread: the second world layer and its camera as the layer code has them (0: not made).
void NoteLayers(std::uint64_t layer1, std::uint64_t camera1);
// Whether layer 1's shown bytes, rect and projection are this file's (the layer code then leaves them alone).
// False unless Enabled and the native route is armed.
bool OwnsLayer1();
// Any thread: the picture's size in pixels as last drawn.
void NoteOutput(int w, int h);

// VIEW thread. hos_coop_view: -1 not mine, 0 unchanged, 1 P2 replacement, 2 corrected P1 eye.
int AnswerGameplay(double eye[3], double target[3]);
// hos_coop_view2: -1 not mine, 0 / 1 as the export answers.
int AnswerOther(std::uint64_t view, double eye[3], double target[3]);
// hos_coop_local_view_ratio: true when answered here.
bool Ratio(std::uint64_t projection, float* ratio);
// hos_coop_local_view_rows / _shift: true when the build is an unsqueezed one (the rows are left alone or stamped;
// the shift is 0 0), so today's squeeze must not run.
bool Rows(std::uint64_t view, float* r0, float* r1, const float* r3, int site);
bool Shift(float out[2]);
// hos_coop_local_view_layout: true when answered here.
bool Layout(int out[2]);

// The line for player 2's overlay now ("": none). Any thread.
std::string NoticeText();

// The module's shutdown. ANY thread (the host calls it from its exit handler while the calc and view threads may
// still run): it only sets the stop flag and writes clean=1 to the stage file. No manager, feed, driver or guest
// access. (Player 2 leaving is seen by Frame itself, on the calc thread.)
void Shutdown();

}  // namespace CoopLocalViews
