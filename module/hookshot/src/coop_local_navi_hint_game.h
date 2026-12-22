// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-3): the game's Navi hint as seen in PlayerStatus_00's panes (lichii/hook/
// coop_local_navi_hint.h, "How the game's hint is seen"), and the probe of whether it is seen while the game's d-pad row
// is hidden, on the game's thread. Credit: ChaoticSPARTAN1.
// Only included by coop_hookshot.cpp (after its own includes: the log, CoopRuntime, CoopMapPage, CoopLocalGame).
//
// Each frame with a context that may call (hos_coop_frame, beside CoopMapPage::Frame), while local co-op has a second
// player in play:
//  1. PlayerStatus_00's screen as noted at patch 0024's HUD site (TheScreen). A new screen, or a new layout on the same
//     screen (review S2: a screen made again at the same address), is searched ONCE: its layout (screen +
//     CoopMapPage::kScreenLayout) is used only when it is the same kind of object as the HUD screen's layout that patch
//     0018 names (both layouts' first word, their vtable, equal): the layout offset is proven for that screen only
//     (coop_map_page.h), so this keeps the game's lookup from ever being handed something else. Then P_NaviEffect_00,
//     N_NaviHint_00 (the watch), Pa_GuideCross_00 and N_Navi_00 (the probe) are found by name with the game's own
//     lookup (kFindPane, as the map page's).
//  2. The watch's two panes' global matrices (+0x28) are read each frame; its answer goes on the board (player 1's
//     module Navi icon with rc2hud-1's row, player 2's icon with mirror) and every change is logged.
//  3. The probe (LICHII_COOP_LOCAL_NAVI_PROBE): the two row panes' byte windows and the screen's IsOpenShortCut word,
//     logged on change and every 2 s with the watch's values (CoopLocalNaviHint::Probe).
// Nothing is written to the game.
#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>

#include "coop_local_navi_hint.h"
#include "coop_map_page.h"
#include "hos_coop_api.h"

namespace CoopLocalNaviHintGame {

inline constexpr const char* kEffectPane = "P_NaviEffect_00";
inline constexpr const char* kHintPane = "N_NaviHint_00";

struct State {
    std::uint64_t searched = 0, layout = 0;  // the screen and its layout searched last (0: none)
    std::uint64_t effect = 0, hint = 0;      // its panes (0: not found)
    std::uint64_t cross = 0, navi = 0;       // the probe's panes (0: not found)
    CoopLocalNaviHint::Watch watch;
    CoopLocalNaviHint::Probe probe;
    bool was_up = false;
    int lines = 0;
};
inline State& TheState() {   // (the game's thread only)
    static State s;
    return s;
}

inline std::uint64_t Read64(std::uint64_t a) {
    std::uint64_t v = 0;
    return CoopRuntime::Read(a, &v, sizeof v) ? v : 0;
}

inline std::uint64_t FindPane(void* ctx, const HosCoopApi* api, std::uint64_t layout, const char* name) {
    const std::uint64_t at = api->scratch(ctx, name, std::strlen(name) + 1);
    if (at == 0) return 0;
    HosCoopCall k{};
    k.function = CoopMapPage::kFindPane;
    k.x[0] = layout;
    k.x[1] = at;
    std::uint64_t pane = 0;
    return api->call(ctx, &k, &pane) ? pane : 0;
}

inline std::optional<CoopLocalNaviHint::Window> WindowOf(std::uint64_t pane) {
    CoopLocalNaviHint::Window w{};
    if (pane == 0 || !CoopRuntime::Read(pane + CoopLocalNaviHint::kProbeFrom, w.data(), w.size())) return std::nullopt;
    return w;
}

inline std::optional<CoopLocalNaviHint::Matrix> MatrixOf(std::uint64_t pane) {
    CoopLocalNaviHint::Matrix m{};
    if (pane == 0 || !CoopRuntime::Read(pane + CoopMapPage::kPaneMatrix, m.data(), sizeof m)) return std::nullopt;
    return m;
}

inline void Frame(void* ctx, const HosCoopApi* api, bool second_player) {
    const CoopLocalNaviHint::Switches& sw = CoopLocalNaviHint::TheSwitches();
    if (!sw.watch || !second_player || ctx == nullptr || api == nullptr || api->call == nullptr ||
        api->size < offsetof(HosCoopApi, scratch) + sizeof(api->scratch) || api->scratch == nullptr)
        return;
    State& st = TheState();
    const std::uint64_t screen = CoopLocalNaviHint::TheScreen().Screen();
    const std::uint64_t now_layout = screen != 0 ? Read64(screen + CoopMapPage::kScreenLayout) : 0;
    if (screen != 0 && (screen != st.searched || now_layout != st.layout)) {
        const auto menu = CoopMapPage::MenuState();
        const std::uint64_t known = menu && menu->hud_screen != 0 ? Read64(menu->hud_screen + CoopMapPage::kScreenLayout) : 0;
        if (known != 0) {   // (none yet, or no patch 0018: nothing searched, looked at again next frame, no line)
            st.searched = screen, st.layout = now_layout, st.effect = st.hint = st.cross = st.navi = 0;
            const std::uint64_t kind = now_layout != 0 ? Read64(now_layout) : 0;
            const bool same = kind != 0 && kind == Read64(known);
            if (same) {
                st.effect = FindPane(ctx, api, now_layout, kEffectPane);
                st.hint = FindPane(ctx, api, now_layout, kHintPane);
                if (sw.probe) {
                    st.cross = FindPane(ctx, api, now_layout, CoopLocalNaviHint::kCrossPane);
                    st.navi = FindPane(ctx, api, now_layout, CoopLocalNaviHint::kNaviPane);
                }
            }
            LOG_INFO(Core, "coop: local co-op: Navi hint watch: PlayerStatus_00 screen {:#x}, layout {:#x} ({}): {} {:#x}, {} {:#x}"
                           "; probe {} {:#x}, {} {:#x}{}",
                     screen, now_layout, same ? "the HUD layout's kind" : "NOT the HUD layout's kind: not searched", kEffectPane,
                     st.effect, kHintPane, st.hint, CoopLocalNaviHint::kCrossPane, st.cross, CoopLocalNaviHint::kNaviPane, st.navi,
                     st.effect != 0 && st.hint != 0 ? "" : " (the game's hint not seen: every module Navi / fairy icon stays at rest)");
        }
    }
    const std::int64_t now_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const CoopLocalNaviHint::Seen seen = st.watch.Step(MatrixOf(st.effect), MatrixOf(st.hint), now_ms);
    if (st.effect != 0 && st.hint != 0) CoopLocalNaviHint::TheBoard().Set(seen);
    if (seen.up != st.was_up && st.lines < 40) {
        st.lines++;
        LOG_INFO(Core, "coop: local co-op: Navi's hint (the game's, seen in PlayerStatus_00's panes): {} (rays turned {:.3f} rad, "
                       "size {:.3f} of its parent); player 1's module Navi icon (rc2hud-1's row, LICHII_COOP_LOCAL_P1_NAVI_ICON={}): {}; "
                       "player 2's icon (LICHII_COOP_LOCAL_P2_NAVI_HINT={}): {}",
                 seen.up ? "UP, Navi has advice" : "down", seen.turn, seen.scale, CoopLocalNaviHint::Name(sw.p1),
                 CoopLocalNaviHint::DecideFor(0, sw, seen).up ? "glows" : "at rest", CoopLocalNaviHint::Name(sw.hint),
                 CoopLocalNaviHint::DecideFor(1, sw, seen).up ? "glows" : "at rest");
    }
    st.was_up = seen.up;
    if (sw.probe) {   // (does the watch see the hint while the game's row is hidden? coop_local_navi_hint.h "The probe")
        CoopLocalNaviHint::ProbeIn in;
        in.cross = WindowOf(st.cross), in.navi = WindowOf(st.navi), in.seen = seen;
        std::uint64_t word = 0;
        if (screen != 0 && CoopRuntime::Read(screen + CoopLocalNaviHint::kShortCutWord, &word, sizeof word)) in.shortcut = word;
        const CoopLocalNaviHint::Probe::Say say = st.probe.Step(in, now_ms);
        if (say == CoopLocalNaviHint::Probe::Say::change)
            LOG_INFO(Core, "coop: local co-op: Navi probe (changed): IsOpenShortCut word {}; {} name at +{:#x} bytes {}; {} name at "
                           "+{:#x} bytes {}; the watch {} (rays turned {:.4f} rad, size {:.4f})",
                     in.shortcut ? fmt::format("{:#x}", *in.shortcut) : std::string("not read"), CoopLocalNaviHint::kCrossPane,
                     in.cross ? CoopLocalNaviHint::NameAt(*in.cross, CoopLocalNaviHint::kCrossPane) : -1, CoopLocalNaviHint::Hex(in.cross),
                     CoopLocalNaviHint::kNaviPane, in.navi ? CoopLocalNaviHint::NameAt(*in.navi, CoopLocalNaviHint::kNaviPane) : -1,
                     CoopLocalNaviHint::Hex(in.navi), seen.up ? "UP" : "down", seen.turn, seen.scale);
        else if (say == CoopLocalNaviHint::Probe::Say::tick)
            LOG_INFO(Core, "coop: local co-op: Navi probe (every 2 s): the watch {} (rays turned {:.4f} rad, size {:.4f}); "
                           "IsOpenShortCut word {}",
                     seen.up ? "UP" : "down", seen.turn, seen.scale,
                     in.shortcut ? fmt::format("{:#x}", *in.shortcut) : std::string("not read"));
    }
}

}  // namespace CoopLocalNaviHintGame
