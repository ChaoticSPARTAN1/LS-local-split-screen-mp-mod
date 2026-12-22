// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2-b023): player 2's dungeon minimap with both players, and her marker over player 1's game
// dungeon minimap (lichii/hook/coop_local_dungeon_map.h), drawn with player 2's HUD (coop_local_hud_draw.cpp, the draw
// thread). Credit: ChaoticSPARTAN1.
// Only included by coop_local_hud_draw.cpp (after its own includes: the log, fmt, CoopMaps, CoopPng, the marks).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "coop_fairy.h"   // (CoopFairy::RoomTable: coop_rooms.txt, the rooms' placements)
#include "coop_local_dungeon_map.h"
#include "coop_local_hud2_gate.h"
#include "coop_local_map_marks.h"
#include "coop_local_minimap.h"
#include "coop_local_p1map_seen.h"
#include "coop_map_page.h"
#include "coop_maps.h"
#include "coop_png.h"
#include "coop_rooms.h"
#include "hos_coop_draw.h"

namespace CoopLocalDungeonMapDraw {

using CoopLocalDungeonMap::Why;

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The pack's table, read once (the draw thread).
inline const CoopLocalDungeonMap::Table& TheTable(const std::filesystem::path& dir) {
    static const CoopLocalDungeonMap::Table table = [&dir] {
        std::ifstream in(dir / "maps" / "dungeon.txt", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        int bad = 0;
        auto t = CoopLocalDungeonMap::ParseTable(text, &bad);
        LOG_INFO(Core, "coop: local co-op: dungeon minimap: {} dungeons in the HUD pack's maps/dungeon.txt{}", t.size(),
                 bad ? fmt::format(" ({} bad lines skipped)", bad) : std::string());
        return t;
    }();
    return table;
}
// The rooms' placements (coop_rooms.txt), read once; each player's room kept with its slack (CoopRooms::Tracker).
inline CoopRooms::Tracker& TheRooms() {
    static CoopRooms::Tracker rooms(CoopFairy::RoomTable());
    return rooms;
}
// The dungeon's table entry for a scene (its DungeonInfo name, else the capture's location), or null.
inline const CoopLocalDungeonMap::Dungeon* DungeonFor(const CoopLocalDungeonMap::Table& t, const std::string& scene,
                                                      const coop::overlay::map::Capture& cap, std::string* name = nullptr) {
    for (const std::string& n : {CoopLocalDungeonHud::DungeonOf(scene), cap.location}) {
        if (n.empty()) continue;
        const auto it = t.find(n);
        if (it != t.end()) {
            if (name) *name = n;
            return &it->second;
        }
    }
    return nullptr;
}
// A floor picture on the CPU (never an overlay picture: coop_local_dungeon_map.h), the last few kept.
inline const CoopPng::Image* FloorPicture(const std::filesystem::path& file) {
    static std::vector<std::pair<std::string, std::optional<CoopPng::Image>>> kept;   // newest last, 3 at most
    const auto u = file.u8string();
    const std::string key(u.begin(), u.end());
    for (std::size_t i = 0; i < kept.size(); i++)
        if (kept[i].first == key) {
            if (i + 1 != kept.size()) std::rotate(kept.begin() + static_cast<std::ptrdiff_t>(i), kept.begin() + static_cast<std::ptrdiff_t>(i) + 1, kept.end());
            return kept.back().second ? &*kept.back().second : nullptr;
        }
    if (kept.size() >= 3) kept.erase(kept.begin());
    auto img = CoopPng::Load(file);
    if (img && (img->width <= 0 || img->height <= 0 || img->rgba.size() < static_cast<std::size_t>(img->width) * img->height * 4))
        img.reset();
    kept.emplace_back(key, std::move(img));
    return kept.back().second ? &*kept.back().second : nullptr;
}

inline void Fill(const HosCoopDraw& d, const std::vector<CoopLocalMapMarks::Shape>& shapes) {
    for (const CoopLocalMapMarks::Shape& s : shapes) d.triangle(d.user, s.p[0], s.p[1], s.p[2], s.p[3], s.p[4], s.p[5], s.rgba);
}

// Unified dungeon minimap for either player (owner_seat 0 = P1, 1 = P2), with per-seat floor hold & run caches.
inline void OnMap(const HosCoopDraw& d, const std::filesystem::path& dir, const CoopLocalHud::Box& view,
                  const coop::overlay::map::Capture& cap, const CoopLocalMinimap::Place& owner, int owner_seat) {
    namespace M = CoopLocalDungeonMap;
    static const bool on = M::On();
    static const M::Need need = M::NeedFrom();
    static const M::Centre centre = M::CentreFrom();
    static const bool marks = CoopLocalMapMarks::On();
    static const bool cones = CoopLocalMapMarks::ConesOn();
    const std::size_t si = owner_seat == 0 ? 0u : 1u;
    static std::array<std::array<std::atomic<bool>, 9>, 2> said{};
    const auto why_not = [&](Why w, const std::string& where) {
        if (!said[si][static_cast<std::size_t>(w)].exchange(true))
            LOG_INFO(Core, "coop: local co-op: player {}'s dungeon minimap not drawn (first time for this reason, {}): {}",
                     owner_seat + 1, where, M::NameOf(w));
    };
    if (!on) return why_not(Why::off, cap.location);
    if (!d.rect || !d.triangle) return;
    const M::Table& table = TheTable(dir);
    if (table.empty()) return why_not(Why::no_table, cap.location);
    std::string name;
    const M::Dungeon* dg = DungeonFor(table, owner.scene, cap, &name);
    if (dg == nullptr) return why_not(Why::no_dungeon, cap.location);
    if (need == M::Need::map && M::HasMapNow().load(std::memory_order_relaxed) != 1) return why_not(Why::need_map, name);
    static std::array<CoopLocalDungeonHud::Hold, 2> hold{};
    const auto floor = hold[si].Step(M::FloorOf(*dg, owner.pos[1]), NowMs());
    if (!floor) return why_not(Why::no_floor, name);
    const auto pic_it = dg->pictures.find(*floor);
    const CoopPng::Image* img = pic_it != dg->pictures.end() ? FloorPicture(dir / "maps" / pic_it->second) : nullptr;
    if (img == nullptr) return why_not(Why::no_picture, name + " floor " + std::to_string(*floor));
    const std::optional<int> room = M::RoomFor(
        *dg, TheRooms().Update(owner_seat + 1, owner.scene, CoopRooms::Vec3{owner.pos[0], owner.pos[1], owner.pos[2]}),
        floor, owner.pos[0], owner.pos[2]);
    const M::Pick pick = M::CentreOf(*dg, centre, room, owner.pos[0], owner.pos[2]);
    if (pick.hidden) return why_not(Why::hidden_room, name + " room " + std::to_string(room.value_or(-1)));
    M::View v;
    const bool full_mode = owner_seat == 0 ? CoopLocalHudAnchor::P1SidesFullNow() : CoopLocalHudAnchor::P2FullOn();
    const float map_scale = CoopLocalHudAnchor::P1MapScaleNow();
    v.win = M::Window(view, static_cast<float>(d.width), static_cast<float>(d.height), full_mode, map_scale);
    if (!(v.win.w > 0)) return why_not(Why::no_view, name);
    v.centre_x = pick.x, v.centre_z = pick.z;
    v.metres = M::WindowMetres(cap.height, pick.zoom);
    const M::Placement place{cap.centre_x, cap.centre_z, cap.height};
    static std::array<std::string, 2> runs_file{};
    static std::array<M::View, 2> runs_view{};
    static std::array<std::vector<M::Run>, 2> runs{};
    if (runs_file[si] != pic_it->second || !(runs_view[si] == v)) {
        runs[si] = M::Runs(img->rgba.data(), img->width, img->height, place, v);
        runs_file[si] = pic_it->second, runs_view[si] = v;
    }
    for (const M::Run& r : runs[si]) d.rect(d.user, r.x0, r.y0, r.x1, r.y1, r.rgba, 0.0f);
    const float rad = M::ArrowRadius(view, static_cast<float>(d.width), static_cast<float>(d.height), full_mode, map_scale);
    const auto& cams = CoopLocalMapMarks::TheCams();
    std::vector<CoopLocalMapMarks::Mark> list;
    CoopLocalMapMarks::Mark mine = M::MarkIn(v, rad, owner.pos[0], owner.pos[2], owner.rot,
                                             marks ? cams.Get(owner_seat) : std::nullopt, owner_seat, false);
    if (!marks && owner_seat == 1) mine.fill = CoopLocalMinimap::kArrowFill;
    list.push_back(mine);
    const int other_seat = 1 - owner_seat;
    const auto other = other_seat == 0 ? CoopLocalMapMarks::TheP1Board().Get() : CoopLocalMinimap::TheBoard().Get();
    std::optional<int> other_floor;
    bool other_here = false;
    if (marks && other && other->scene == owner.scene) {
        other_here = true;
        other_floor = M::FloorOf(*dg, other->pos[1]);
        list.push_back(M::MarkIn(v, rad, other->pos[0], other->pos[2], other->rot, cams.Get(other_seat), other_seat,
                                 other_floor != floor));
    }
    Fill(d, CoopLocalMapMarks::Shapes(owner_seat, list, marks && cones));
    static std::array<std::string, 2> said_state{};
    static std::array<int, 2> times{};
    const std::string state = name + "|" + std::to_string(*floor) + "|" + std::to_string(room.value_or(-1)) + "|" +
                              (other_here ? (other_floor == floor ? "same" : "other") : "none");
    if (state != said_state[si] && times[si] < 40) {
        times[si]++;
        said_state[si] = state;
        LOG_INFO(Core, "coop: local co-op: player {}'s dungeon minimap drawn: {} floor {} ({}), window {:.0f},{:.0f} {:.0f}x{:.0f}, "
                       "{} rects; arrow at {:.0f},{:.0f}",
                 owner_seat + 1, name, *floor, pic_it->second, v.win.x, v.win.y, v.win.w, v.win.h, runs[si].size(),
                 mine.arrow.x, mine.arrow.y);
    }
}

inline void OnP2Map(const HosCoopDraw& d, const std::filesystem::path& dir, const CoopLocalHud::Box& view,
                    const coop::overlay::map::Capture& cap, const CoopLocalMinimap::Place& her) {
    OnMap(d, dir, view, cap, her, 1);
}

// Player 1's half: her arrow and cone over the game's own dungeon minimap, at her place in HIS window (his floor, his
// room's centre and zoom). Off unless asked (LICHII_COOP_LOCAL_P1DMAP_MARKS / LICHII_COOP_LOCAL_P1MAP_MARKS), and only
// while rc2ui-hud2-b's gate says his minimap is up.
inline void OnP1Map(const HosCoopDraw& d, const std::filesystem::path& dir, const CoopLocalHud::Box& p1_view) {
    namespace M = CoopLocalDungeonMap;
    static const bool on = M::P1On(M::P1ModeFrom(), CoopLocalMapMarks::P1On());
    static const M::Centre centre = M::CentreFrom();
    static const bool cones = CoopLocalMapMarks::ConesOn();
    if (!on || !d.triangle) return;
    const auto him = CoopLocalMapMarks::TheP1Board().Get();
    const auto her = CoopLocalMinimap::TheBoard().Get();
    if (!him) return;
    const coop::overlay::map::Capture* cap = CoopMaps::Maps().find(him->scene);
    if (cap == nullptr || !cap->dungeon) return;   // (the field: rc2ui-hud2-b's OnP1Map)
    enum class P1Why : int { drawn, gate, no_table, no_dungeon, no_floor, hidden, not_here, no_view };
    P1Why why = P1Why::drawn;
    CoopLocalP1MapSeen::Why gate = CoopLocalP1MapSeen::Why::up;
    {
        CoopLocalP1MapSeen::In in;
        in.on = true;
        in.carousel_free = CoopLocalHud2Gate::FreeNow(0);
        const auto menu = CoopMapPage::MenuState();
        in.menu_open = menu && menu->menu_open;
        in.screen = CoopLocalP1MapSeen::The().ScreenUp();
        in.event = CoopLocalP1MapSeen::The().EventNow();
        gate = CoopLocalP1MapSeen::WhyOf(in);
    }
    const M::Table& table = TheTable(dir);
    std::string name;
    const M::Dungeon* dg = table.empty() ? nullptr : DungeonFor(table, him->scene, *cap, &name);
    std::optional<int> floor, room;
    M::Pick pick;
    if (gate != CoopLocalP1MapSeen::Why::up) why = P1Why::gate;
    else if (table.empty()) why = P1Why::no_table;
    else if (dg == nullptr) why = P1Why::no_dungeon;
    else if (!(floor = M::FloorOf(*dg, him->pos[1]))) why = P1Why::no_floor;
    else {
        room = M::RoomFor(*dg, TheRooms().Update(1, him->scene, CoopRooms::Vec3{him->pos[0], him->pos[1], him->pos[2]}), floor,
                          him->pos[0], him->pos[2]);
        pick = M::CentreOf(*dg, centre, room, him->pos[0], him->pos[2]);
        if (pick.hidden) why = P1Why::hidden;
        else if (!her || her->scene != him->scene) why = P1Why::not_here;
    }
    M::View v;
    const bool p1_full = CoopLocalHudAnchor::P1SidesFullNow();
    const float map_scale = CoopLocalHudAnchor::P1MapScaleNow();
    if (why == P1Why::drawn) {
        v.win = M::Window(p1_view, static_cast<float>(d.width), static_cast<float>(d.height), p1_full, map_scale);
        v.centre_x = pick.x, v.centre_z = pick.z, v.metres = M::WindowMetres(cap->height, pick.zoom);
        if (!(v.win.w > 0)) why = P1Why::no_view;
    }
    static std::atomic<int> said{-1}, said_gate{-1};
    static std::atomic<int> times{0};
    if ((said.exchange(static_cast<int>(why)) != static_cast<int>(why) ||
         (why == P1Why::gate && said_gate.exchange(static_cast<int>(gate)) != static_cast<int>(gate))) &&
        times.fetch_add(1) < 40) {
        static constexpr const char* kText[] = {"drawn", "", "the HUD pack has no usable maps/dungeon.txt",
                                                "this dungeon has no minimap in the HUD pack", "his floor is not known",
                                                "his room shows no minimap (IsInvisibleMiniMap)", "player 2 is not in his dungeon",
                                                "no window in his half"};
        LOG_INFO(Core, "coop: local co-op: dungeon minimap: player 2's marker over player 1's: {}{}",
                 why == P1Why::drawn ? "" : "not drawn: ",
                 why == P1Why::gate ? CoopLocalP1MapSeen::NameOf(gate) : kText[static_cast<int>(why)]);
    }
    if (why != P1Why::drawn) return;
    const float rad = M::ArrowRadius(p1_view, static_cast<float>(d.width), static_cast<float>(d.height), p1_full, map_scale);
    const auto her_floor = M::FloorOf(*dg, her->pos[1]);
    std::vector<CoopLocalMapMarks::Mark> list{M::MarkIn(v, rad, her->pos[0], her->pos[2], her->rot,
                                                        CoopLocalMapMarks::TheCams().Get(1), 1, her_floor != floor)};
    Fill(d, CoopLocalMapMarks::Shapes(0, list, cones));
    static std::string said_state;
    static int state_times = 0;
    const std::string state = name + "|" + std::to_string(*floor) + "|" + std::to_string(room.value_or(-1));
    if (state != said_state && state_times < 40) {
        state_times++;
        said_state = state;
        LOG_INFO(Core, "coop: local co-op: dungeon minimap: player 2's marker over player 1's: {} his floor {}, {} at {:.1f},{:.1f} "
                       "zoom {:.2f}, window {:.0f},{:.0f} {:.0f}x{:.0f}; her arrow at {:.0f},{:.0f}{}{}",
                 name, *floor, pick.by_room ? fmt::format("his room {}", *room) : std::string("centred on him"), v.centre_x,
                 v.centre_z, pick.zoom, v.win.x, v.win.y, v.win.w, v.win.h, list[0].arrow.x, list[0].arrow.y,
                 list[0].arrow.clamped ? " (held at the edge)" : "", her_floor != floor ? ", she is on another floor (paler)" : "");
    }
}

}  // namespace CoopLocalDungeonMapDraw
