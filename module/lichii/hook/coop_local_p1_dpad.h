// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 1's d-pad shortcut row (the Ocarina, the d-pad mark, Navi) in his own half, under his hearts, as
// the real hardware shows it (stream rc2hud-1, HUD-INVENTORY H03, ledger B030, 2026-11-21; review round 1 the same day).
// Credit: ChaoticSPARTAN1.
//
// What the hardware shows (ChaoticSPARTAN1's photos Coop/work-split/rc2ui-hud2/REFERENCE-HARDWARE-HUD.png and -2.jpg, single player):
// directly under the hearts (and the magic bar) the game's PaGuideCross_00 part of PlayerStatus_00: the Ocarina
// (d-pad left), the d-pad mark, Navi (d-pad right) as a FLAT pale lavender silhouette with no glow (its rest look; the
// glow is the game's "Navi has advice" look). It comes with the Ocarina (Kokiri Forest without it: hearts only,
// SP-v3/rounds/t1/04-ingame.png).
//
// Why player 1's half had none (B030), as far as known: the adult round copies (saa6, saa7, saa9; read offline with
// Coop/work-split/rc2hud-1/scratch/ocarina_flags.py) hold PlayerStatus.EquipOcarina 'Item_Ocarina_Time', IsGet and
// StockNum 1, yet no still of those rounds shows the game's row in player 1's half (saa6 adult-00-start,
// adult-it-Bow-0-before, p1one-1; saa9 adult-00-start, s-01-split, j-01-p2-saria). The same stills also miss his game
// minimap (ledger B022) and show a rupee counter at rest: possibly ONE split-wide HUD state, not a d-pad row matter.
// The cause is NOT proven [inference: PlayerStatus_00's state IsOpenShortCut, its handle at screen +0x2c8; its setter
// not traced]. So (review round 1, B1):
//  - The probe (coop_local_p1_dpad_probe.h, read-only, its own switch) logs the game's Pa_GuideCross_00 and the
//    IsOpenShortCut words from the run's first split frame on (split and whole-picture moments after it), and says
//    whether the game's row is known hidden.
//  - The module draws his row ONLY when asked (LICHII_COOP_LOCAL_P1_DPAD, default "0": none, the game's own row only,
//    exactly RC2) and, in "auto", only while the probe says the game's row is hidden: never two rows.
//  - Deciding it (BUILD-READY.md "B1 stills"): a split still of player 1's half and a single-player still of the SAME
//    save copy at the same spot, with the probe's lines. Then the default can change.
//
// The switch LICHII_COOP_LOCAL_P1_DPAD:
//  - unset / "0": none (RC2: the game's own row only).
//  - "auto" (or "1"): his row while the shared Ocarina is had, his HUD is up (below) AND the probe's verdict is
//    "hidden" (the game's row drawn at no size, or the rule LICHII_COOP_LOCAL_P1_DPAD_HIDDEN matches).
//  - "on": the same without the probe's verdict (the round's A/B still only: if the game's row is up, two rows show).
//  - "always": "on", also without the Ocarina (a test: the d-pad mark and Navi alone).
// His HUD is up when ALL of: the game's PlayerStatus_00 (his hearts' screen) was drawn in the last 200 ms (the HUD
// site notes it, Game::HudFit); his own Link's B look is not "hidden" (an event, the Ocarina played, a talk; read on the
// calc thread from his Link, in the last second); his quick swap carousel is not up (coop_local_hud2_gate.h); no game
// menu in front (patch 0018).
//
// Where (review round 1, B2): on the box the game's PlayerStatus_00 is drawn in, in his half: the HUD's top box of his
// half (AnchoredBox, half size) as RC2 and the HUD stack draw it; at the whole picture's size (FullLeftBox) while
// rc2-auto-7 draws PlayerStatus_00 full (its decision is passed here by the glue patch
// rc2hud-1-full.after-rc2-auto-7.patch: TheStatusFit()); nothing while auto-7 has it off the window. So it stays under
// his own game hearts at their size.
// What (review round 1, B3 / B4 / S1): the same builder as player 2's (CoopLocalDpadRow::Place, rc2ui-hud2-a), on his
// own hearts' count (his Link's Life, HisMaxLife(); hers only until his is read) and the shared magic bar. Navi in
// the game's REST look (RestLayers: the game's Navi body as a flat pale lavender silhouette over its soft rim, the
// HUD pack's fairy-rest.png and fairy-shadow.png, colour and alpha as rc2hud-3 measured on ChaoticSPARTAN1's photos); the hint
// look comes only from rc2hud-3's watch of the game's Navi (its joint patch). Stream rc2hud-2 adds his d-pad up / down
// slots and the magic bar's push to this row (its glue patch rc2hud-2-p1.after-rc2hud-1.patch calls P1RowState and
// DrawP1Row on HudBoxOf's box), so they show exactly when this row shows.
// It is drawn inside player 2's split HUD draw (coop_local_hud_draw.cpp), so LICHII_COOP_LOCAL_P2HUD=0, or no fresh
// stats of hers, also leaves his row out (review S2).
//
// Standard C++ only, so the tests build it (tests/lichii/local_p1_dpad_test.cpp).
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <string>

#include "coop_local_dpad_row.h"
#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_p1_dpad_probe.h"
#include "coop_local_p1map_seen.h"

namespace CoopLocalP1Dpad {

using CoopLocalHud::Box;
using CoopLocalP1DpadProbe::Verdict;

// ---- The switch ----------------------------------------------------------------------------------------------------
enum class Mode : std::uint8_t { off, automatic, on, always };
inline Mode ModeFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P1_DPAD")) {
    const auto is = [value](const char* s) { return value != nullptr && std::strcmp(value, s) == 0; };
    if (is("auto") || is("1")) return Mode::automatic;
    if (is("on")) return Mode::on;
    if (is("always")) return Mode::always;
    return Mode::off;   // (unset, "0" or anything else: RC2)
}
inline const char* NameOf(Mode m) {
    return m == Mode::automatic ? "auto" : m == Mode::on ? "on" : m == Mode::always ? "always" : "0";
}

// ---- Whether his HUD is up -----------------------------------------------------------------------------------------
inline constexpr std::uint64_t kPlayerStatusScreen = 0x84c0b710;   // PlayerStatus_00 (coop_local_hud_anchor.h kScreens)
// PlayerStatus_00 drawn (the canvas thread, Game::HudFit) and his HUD away or not (the calc thread: his B look hidden).
inline CoopLocalP1MapSeen::Seen& Status() {
    static CoopLocalP1MapSeen::Seen s;
    return s;
}

// His own Link's max life (the calc thread, from his Life; review S1), for his row's height. None: not read lately.
class Life {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    void Set(int max_life, std::int64_t now_ms = CoopLocalP1MapSeen::NowMs()) {
        max_.store(max_life, std::memory_order_relaxed);
        at_.store(now_ms, std::memory_order_relaxed);
    }
    std::optional<int> Get(std::int64_t now_ms = CoopLocalP1MapSeen::NowMs()) const {
        const std::int64_t at = at_.load(std::memory_order_relaxed);
        if (at == kNever || now_ms < at || now_ms - at > kStaleMs) return std::nullopt;
        const int m = max_.load(std::memory_order_relaxed);
        return m > 0 ? std::optional<int>(m) : std::nullopt;
    }

private:
    static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::min();
    std::atomic<int> max_{-1};
    std::atomic<std::int64_t> at_{kNever};
};
inline Life& HisLife() {
    static Life l;
    return l;
}
inline std::optional<int> HisMaxLife() { return HisLife().Get(); }

// The answer, with its reason (the first that holds, in this order).
enum class Why : std::uint8_t { up, off, no_ocarina, game_shown, game_unknown, carousel, menu, no_screen, away, away_unknown, no_box };
inline const char* NameOf(Why w) {
    switch (w) {
    case Why::up: return "drawn";
    case Why::off: return "not drawn: off (LICHII_COOP_LOCAL_P1_DPAD unset or 0: the game's own row only)";
    case Why::no_ocarina: return "not drawn: no Ocarina (PlayerStatus.EquipOcarina names none)";
    case Why::game_shown: return "not drawn: the probe sees the game's own row up in his half";
    case Why::game_unknown: return "not drawn: the probe has not seen the game's own row hidden (auto draws only then)";
    case Why::carousel: return "not drawn: his quick swap carousel is up";
    case Why::menu: return "not drawn: a game menu is in front";
    case Why::no_screen: return "not drawn: the game's PlayerStatus_00 (his hearts) is not drawn";
    case Why::away: return "not drawn: his HUD is away (an event, the Ocarina or a talk)";
    case Why::away_unknown: return "not drawn: his Link's B look is not read";
    case Why::no_box: return "not drawn: his PlayerStatus_00 is off the window (rc2-auto-7 moving it)";
    }
    return "?";
}
struct In {
    Mode mode = Mode::off;
    std::string ocarina;             // CoopLocalDpadRow::OcarinaIcon of the shared EquipOcarina ("" none)
    Verdict game = Verdict::unknown; // the probe: the game's own row in his half (CoopLocalP1DpadProbe::TheBoard)
    bool carousel_free = true;       // CoopLocalHud2Gate::FreeNow(0)
    bool menu_open = false;          // CoopMapPage::MenuState()->menu_open (no patch 0018: false)
    bool screen = false;             // Status().ScreenUp()
    std::optional<bool> away;        // Status().EventNow(): his B look hidden
    bool box = true;                 // his PlayerStatus_00 is on the window (TheStatusFit() is not away)
};
inline Why WhyOf(const In& in) {
    if (in.mode == Mode::off) return Why::off;
    if (in.mode != Mode::always && in.ocarina.empty()) return Why::no_ocarina;
    if (in.mode == Mode::automatic && in.game == Verdict::shown) return Why::game_shown;
    if (in.mode == Mode::automatic && in.game != Verdict::hidden) return Why::game_unknown;
    if (!in.carousel_free) return Why::carousel;
    if (in.menu_open) return Why::menu;
    if (!in.screen) return Why::no_screen;
    if (!in.away) return Why::away_unknown;
    if (*in.away) return Why::away;
    if (!in.box) return Why::no_box;
    return Why::up;
}

// ---- Where: the box PlayerStatus_00 is drawn in -------------------------------------------------------------------
// How the HUD site draws his PlayerStatus_00 now: the HUD's top box of his half (old, RC2 and the HUD stack), the
// whole picture's size (full, rc2-auto-7), or off the window (away, rc2-auto-7 moving its left group).
enum class StatusFit : std::uint8_t { old, full, away };
// Set each calc frame by rc2-auto-7's HUD site (glue patch rc2hud-1-full.after-rc2-auto-7.patch); stale or never set:
// old (without auto-7 nothing sets it, and old is what the HUD site does).
class StatusFitBoard {
public:
    static constexpr std::int64_t kStaleMs = 200;
    void Set(StatusFit f, std::int64_t now_ms = CoopLocalP1MapSeen::NowMs()) {
        f_.store(static_cast<int>(f), std::memory_order_relaxed);
        at_.store(now_ms, std::memory_order_relaxed);
    }
    StatusFit Get(std::int64_t now_ms = CoopLocalP1MapSeen::NowMs()) const {
        const std::int64_t at = at_.load(std::memory_order_relaxed);
        if (at == kNever || now_ms < at || now_ms - at > kStaleMs) return StatusFit::old;
        return static_cast<StatusFit>(f_.load(std::memory_order_relaxed));
    }

private:
    static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::min();
    std::atomic<int> f_{0};
    std::atomic<std::int64_t> at_{kNever};
};
inline StatusFitBoard& TheStatusFit() {
    static StatusFitBoard b;
    return b;
}

// The whole picture's HUD at the whole picture's scale (the view's height over the picture's, at most 1) at the view's
// top left: where rc2-auto-7 puts PlayerStatus_00's left group (its hearts, magic and d-pad row) in his half (its
// coop_local_hud_anchor.h FullBox(view, w, h, {Top, Left}) = P2Hud(view, w, h, true); the glue patch tests them equal).
// When that is no wider than the view (stacked), the old box, as FullBox.
inline Box FullLeftBox(const Box& view, float whole_w, float whole_h) {
    if (!(view.w > 0) || !(view.h > 0) || !(whole_w > 0) || !(whole_h > 0)) return {};
    const float s = std::min(1.0f, view.h / whole_h);
    if (!(whole_w * s > view.w + 0.5f)) return CoopLocalHudAnchor::AnchoredBox(view, whole_w, whole_h, CoopLocalHudAnchor::kTop);
    return Box{view.x, view.y, whole_w * s, whole_h * s};
}
// The box the HUD site draws his PlayerStatus_00 in (window w x h), for `fit`. Empty for an unusable view or away.
inline Box HudBoxOf(const Box& p1_view, float w, float h, StatusFit fit) {
    if (fit == StatusFit::away) return {};
    if (fit == StatusFit::full) return FullLeftBox(p1_view, w, h);
    return CoopLocalHudAnchor::AnchoredBox(p1_view, w, h, CoopLocalHudAnchor::AnchorOf(kPlayerStatusScreen));
}
// The same for the HUD site's fit now (TheStatusFit()).
inline Box HudBoxOf(const Box& p1_view, float w, float h) { return HudBoxOf(p1_view, w, h, TheStatusFit().Get()); }

// ---- What ----------------------------------------------------------------------------------------------------------
// His row's state: the shared Ocarina, Navi on, HIS hearts (his own Link's max life: `his`, by default read now; hers,
// `her_max_life`, only until his is read) and the shared magic bar.
inline CoopLocalDpadRow::State StateOf(const std::string& ocarina, int her_max_life, int mp_max,
                                       std::optional<int> his = HisMaxLife()) {
    CoopLocalDpadRow::State s;
    s.ocarina = ocarina;
    s.fairy = true;
    s.b = CoopLocalHud::BLook::shown;
    s.max_life = his.value_or(her_max_life), s.mp_max = mp_max;
    return s;
}

// Navi's rest look (ChaoticSPARTAN1's photos: flat, pale lavender, partly see-through, no glow; rc2hud-3's measure and its
// pictures): the game's Navi body as a white silhouette, tinted, over its soft dark rim. IM_COL32 order 0xAABBGGRR.
inline constexpr std::uint32_t kRestTint = 0xB3EEC8BEu;     // RGB 190, 200, 238 at alpha 0.7 (rc2hud-3 kRestRgb, kRestAlpha)
inline constexpr std::uint32_t kRestRimTint = 0x80000000u;  // black at alpha 0.5 (rc2hud-3 kRestShadowAlpha)
inline constexpr float kBodyUnits = 140.0f, kRimUnits = 180.0f;   // the panes' sizes in the game's layout
inline constexpr char kRestFile[] = "fairy-rest.png", kRimFile[] = "fairy-shadow.png";
// Her row's fairy pictures (CoopLocalDpadRow::Place: the hint look) swapped for the rest look, at the body's place.
inline void RestLayers(CoopLocalDpadRow::Row& row) {
    std::optional<Box> body;
    for (const CoopLocalDpadRow::Pic& p : row.pics)
        if (p.file == "fairy-body.png") body = p.at;
    std::erase_if(row.pics, [](const CoopLocalDpadRow::Pic& p) { return p.file == "fairy-body.png" || p.file == "fairy-flare.png"; });
    if (!body) return;
    const float cx = body->x + body->w * 0.5f, cy = body->y + body->h * 0.5f, rim = body->w * kRimUnits / kBodyUnits;
    row.pics.push_back({kRimFile, Box{cx - rim * 0.5f, cy - rim * 0.5f, rim, rim}, kRestRimTint});
    row.pics.push_back({kRestFile, *body, kRestTint});
}

// His row on `hud` (the box PlayerStatus_00 is drawn in).
inline CoopLocalDpadRow::Row PlaceOn(const Box& hud, const CoopLocalDpadRow::State& s) {
    CoopLocalDpadRow::Row row = CoopLocalDpadRow::Place(hud, s, 0xFFFFFFFFu);
    RestLayers(row);
    return row;
}
// His row in the window, on the box the HUD site draws his PlayerStatus_00 in now.
inline CoopLocalDpadRow::Row Place(const Box& p1_view, float w, float h, const CoopLocalDpadRow::State& s) {
    return PlaceOn(HudBoxOf(p1_view, w, h), s);
}

}  // namespace CoopLocalP1Dpad
