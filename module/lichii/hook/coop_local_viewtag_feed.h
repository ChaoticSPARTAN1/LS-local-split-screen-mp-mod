// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen with an upscaler per view: from the camera feed's note of a view build (coop_local_camfeed.h, the
// view manager's) to what the stamp code is told about it (coop_local_viewtag.h). One function, so the same lines
// run in the module and in tests/lichii/local_viewtag_test.cpp. Credit: ChaoticSPARTAN1.
#pragma once

#include <cstddef>

#include "coop_local_camfeed.h"
#include "coop_local_viewmgr.h"
#include "coop_local_viewtag.h"

namespace CoopLocalViewTag {

/// Pre: note.player is 0 or 1 (a note of nobody's build is not passed on).
/// - wish: the latched plan asks for stamped builds AND its route is the alternate one. A native build is never
///   stamped by this code (contract section 6 item 4 is not written), a squeezed one never by the plan.
/// - ratio: the part's ratio, the same number the ratio hook gives the CPU projection for this build.
/// - stacked: the part is less than three quarters of the picture's height (top and bottom).
inline ViewStamp::BuildIn FromNote(const CoopLocalCamFeed::BuildNote& note) {
    ViewStamp::BuildIn in;
    in.player = note.player;
    in.wish = note.stamp && note.route == CoopLocalViewMgr::Route::Alt;
    in.cut = note.cut;
    in.has_eye = note.has_eye;
    for (std::size_t i = 0; i < 3; i++) in.eye[i] = note.eye[i];
    in.ratio = CoopLocalLayout::Ratio(note.rect);
    in.out_w = note.out_w, in.out_h = note.out_h;
    in.stacked = note.out_h > 0 && note.rect.h * 4 < note.out_h * 3;
    return in;
}

}  // namespace CoopLocalViewTag
