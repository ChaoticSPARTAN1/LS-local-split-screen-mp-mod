// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2ui-hud2): both players' arrows and view cones on both minimaps (lichii/hook/
// coop_local_map_marks.h), drawn with player 2's HUD (coop_local_hud_draw.cpp, the draw thread). Credit: ChaoticSPARTAN1.
// Only included by coop_local_hud_draw.cpp (after its own includes: the log, fmt, CoopMaps).
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "coop_local_hud2_gate.h"
#include "coop_local_map_marks.h"
#include "coop_local_minimap.h"
#include "coop_local_p1map_seen.h"
#include "coop_map_page.h"
#include "coop_maps.h"
#include "hos_coop_draw.h"

namespace CoopLocalMapMarksDraw {

inline void Fill(const HosCoopDraw& d, const std::vector<CoopLocalMapMarks::Shape>& shapes) {
    for (const CoopLocalMapMarks::Shape& s : shapes) d.triangle(d.user, s.p[0], s.p[1], s.p[2], s.p[3], s.p[4], s.p[5], s.rgba);
}

// Unified overworld minimap marks for either player (owner_seat 0 = P1 Link on top, 1 = P2 Saria on top).
// Both players' arrows and color-coded vision cones render identically on P1 and P2 minimaps with zero flicker.
inline bool OnMap(const HosCoopDraw& d, const CoopLocalHud::Box& pic, const coop::overlay::map::Capture& cap, int owner_seat) {
    static const bool on = CoopLocalMapMarks::On();
    static const bool cones = CoopLocalMapMarks::ConesOn();
    if (!on || !d.triangle) return false;
    const auto her = CoopLocalMinimap::TheBoard().Get();
    const auto him = CoopLocalMapMarks::TheP1Board().Get();
    if (owner_seat == 1 && !her) return false;
    if (owner_seat == 0 && !him) return false;
    const auto& cams = CoopLocalMapMarks::TheCams();
    std::vector<CoopLocalMapMarks::Mark> marks;
    const bool her_here = her && CoopLocalMapMarks::SameMap(CoopMaps::Maps().find(her->scene), &cap);
    const bool his_here = him && CoopLocalMapMarks::SameMap(CoopMaps::Maps().find(him->scene), &cap);
    if (her_here)
        if (const auto m = CoopLocalMapMarks::MarkOn(pic, cap, *her, cams.Get(1), 1)) marks.push_back(*m);
    if (his_here)
        if (const auto m = CoopLocalMapMarks::MarkOn(pic, cap, *him, cams.Get(0), 0)) marks.push_back(*m);
    if (marks.empty()) return false;
    Fill(d, CoopLocalMapMarks::Shapes(owner_seat, marks, cones));
    static std::array<std::atomic<int>, 2> said{};
    static std::array<std::atomic<int>, 2> times{};
    const std::size_t idx = owner_seat == 0 ? 0u : 1u;
    const bool both = her_here && his_here;
    const int state = both ? 1 : 2;
    if (said[idx].exchange(state) != state && times[idx].fetch_add(1) < 12)
        LOG_INFO(Core, "coop: local co-op: minimaps: player {}'s shows {} (her cone {}, his cone {})",
                 owner_seat + 1, both ? "both players" : "owner alone (other player not on this map)",
                 cams.Get(1) ? "on" : "none", cams.Get(0) ? "on" : "none");
    return true;
}

// Player 2's minimap wrapper (kept for callers).
inline bool OnP2Map(const HosCoopDraw& d, const CoopLocalHud::Box& pic, const coop::overlay::map::Capture& cap) {
    return OnMap(d, pic, cap, 1);
}

// Player 1's half: her arrow and cone over the game's own minimap, at her place on its picture. Review B1: opt-in
// (LICHII_COOP_LOCAL_P1MAP_MARKS=1), and only while his minimap is known to be up (coop_local_p1map_seen.h); review B2:
// never over his carousel.
inline void OnP1Map(const HosCoopDraw& d, const std::filesystem::path& dir, const CoopLocalHud::Box& p1_view) {
    static const bool on = CoopLocalMapMarks::P1On();
    static const bool cones = CoopLocalMapMarks::ConesOn();
    if (!on || !d.triangle) return;
    {
        CoopLocalP1MapSeen::In in;
        in.on = on;
        in.carousel_free = CoopLocalHud2Gate::FreeNow(0);
        const auto menu = CoopMapPage::MenuState();
        in.menu_open = menu && menu->menu_open;
        in.screen = CoopLocalP1MapSeen::The().ScreenUp();
        in.event = CoopLocalP1MapSeen::The().EventNow();
        const CoopLocalP1MapSeen::Why why = CoopLocalP1MapSeen::WhyOf(in);
        static std::atomic<int> said{-1};   // (said when the answer changes, 40 times at most: the round's evidence)
        static std::atomic<int> times{0};
        if (said.exchange(static_cast<int>(why)) != static_cast<int>(why) && times.fetch_add(1) < 40)
            LOG_INFO(Core, "coop: local co-op: minimaps: player 2's marker over player 1's minimap: {}{}",
                     why == CoopLocalP1MapSeen::Why::up ? "drawn" : "not drawn: ", why == CoopLocalP1MapSeen::Why::up ? "" : CoopLocalP1MapSeen::NameOf(why));
        if (why != CoopLocalP1MapSeen::Why::up) return;
    }
    const auto him = CoopLocalMapMarks::TheP1Board().Get();
    const auto her = CoopLocalMinimap::TheBoard().Get();
    if (!him || !her) return;
    const coop::overlay::map::Capture* cap = CoopMaps::Maps().find(him->scene);
    if (cap == nullptr || cap->dungeon || !CoopLocalMapMarks::SameMap(cap, CoopMaps::Maps().find(her->scene))) return;
    // The picture's size (the game's Mini picture as the HUD pack has it), from its PNG header, once per file.
    static std::map<std::string, std::optional<std::pair<int, int>>> sizes;
    const std::filesystem::path file = dir / CoopLocalMinimap::MapFile(cap->location, him->adult);
    const auto u = file.u8string();
    const std::string key(u.begin(), u.end());
    auto it = sizes.find(key);
    if (it == sizes.end()) {
        unsigned char head[24]{};
        std::ifstream in(file, std::ios::binary);
        const bool got = static_cast<bool>(in.read(reinterpret_cast<char*>(head), sizeof head));
        it = sizes.emplace(key, got ? CoopLocalMapMarks::PngSize(head, sizeof head) : std::nullopt).first;
        if (!it->second)
            LOG_INFO(Core, "coop: local co-op: minimaps: no picture {} (make the HUD pack again): no marker for player 2 over "
                           "player 1's minimap here", file.filename().string());
    }
    if (!it->second) return;
    const CoopLocalHud::Box pic = CoopLocalMinimap::PictureBox(p1_view, d.width, d.height, static_cast<float>(it->second->first),
                                                               static_cast<float>(it->second->second),
                                                               CoopLocalHudAnchor::P1SidesFullNow(),   // (rc2-auto-7: where the game's is at full size)
                                                               CoopLocalHudAnchor::P1MapScaleNow());   // (RC3.0.1, B118: as his map's canvas)
    if (!(pic.w > 0) || !(pic.h > 0)) return;
    std::vector<CoopLocalMapMarks::Mark> marks;
    if (const auto m = CoopLocalMapMarks::MarkOn(pic, *cap, *her, CoopLocalMapMarks::TheCams().Get(1), 1)) marks.push_back(*m);
    if (marks.empty()) return;
    Fill(d, CoopLocalMapMarks::Shapes(0, marks, cones));
    static std::atomic<bool> said{false};
    if (!said.exchange(true))
        LOG_INFO(Core, "coop: local co-op: minimaps: player 2's marker over player 1's minimap (first time): {} at {:.0f},{:.0f} "
                       "{:.0f}x{:.0f}, her arrow at {:.0f},{:.0f}{}", file.filename().string(), pic.x, pic.y, pic.w, pic.h,
                 marks[0].arrow.x, marks[0].arrow.y, marks[0].arrow.clamped ? " (held at the edge)" : "");
}

}  // namespace CoopLocalMapMarksDraw
