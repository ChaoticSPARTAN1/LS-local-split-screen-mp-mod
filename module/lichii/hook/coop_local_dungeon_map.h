// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's own DUNGEON minimap at the bottom right of her half, with both players on it, and her marker
// over player 1's game dungeon minimap (stream rc2-b023, 2026-11-21, ledger B023). Credit: ChaoticSPARTAN1.
// Builds on rc2ui-hud (her field minimap, coop_local_minimap.h: in a dungeon it drew nothing), rc2ui-hud2-b (both
// players and their view cones on the field minimaps, coop_local_map_marks.h) and rc2hud-8 (the dungeon floors and the
// floor rule, coop_local_dungeon_hud.h).
//
// What the game has (romfs, read-only; MapMenu_00.buil pane records: size at +0x2c, units of the 3840 x 2160 layout):
//  - The dungeon minimap is N_MiniMap_00 > N_Dungeon_01 (1536, -690; y up) > S_MapTex_00, a 552 x 552 window, over
//    N_ReverseDungeonMini_00 > P_ReplaceDungeonMini_00, a 1300 x 1300 picture that moves under the window. That picture
//    is the capture C_CaptureMap_00 (3000 x 3000) of N_DungeonMap_00: P_ReplaceMapAll_00 and P_ReplaceMap_00, 3000 x
//    2160 each, the floor's picture UI/CustomTex/Map/Dungeon/<Dungeon>_<Floor>[_State..]_Main (2000 x 1440) across the
//    capture's whole width. So the window shows 552 / 1300 of the floor picture's width.
//    (The field minimap is N_Field_01 (1490, -644) > S_FieldMini_00, the whole 960 x 960 Mini picture: rc2ui-hud.)
//  - Where a floor picture stands in the world: centred on the dungeon's MapCaptureInfo camera (coop_maps.txt centre x,
//    z) and its 2000 px WIDTH spans the capture's `height` metres (square pixels, so its 1440 px span height * 0.72).
//    Measured here, not assumed: DodongoCavern 1F and ForestTemple 1F, every MapParam door and room entrance of the
//    floor lands in its doorway on the picture with this rule (scratch/reg-*-w1.png); the "2000 / 1440 across" rule
//    the field pictures use misses by up to 70 px of 1000.
//  - MapParam's Room[] (index = the room's DefaultDungeonRoomIndex, as coop_rooms.txt counts them) gives each room a
//    CenterTrans, a ZoomScale and IsInvisibleMiniMap. [inference] the minimap centres the window on the room the
//    player is in, zoomed by its ZoomScale (a per-room centre and zoom only make sense for the minimap: the Map page
//    shows whole floors), and shows none in a room marked invisible (Dodongo's room 21, Shadow's 23, Spirit's 32).
//    LICHII_COOP_LOCAL_P2_DMAP_CENTRE=player centres it on her instead.
//
// Her minimap (the module's): the game's own floor picture of HER floor (rc2hud-8's floor rule on her feet), her
// room's centre and zoom (her room from coop_rooms.txt, CoopRooms::Tracker, the fairy's "only in our room"), in a
// window at the place and size of the game's N_Dungeon_01 in her half (rc2ui-hud's measured field window moved and
// sized by the panes' own numbers: Window()). No overlay picture is made for it: the overlay keeps every picture for
// the process's life (coop_draw_budget.h), so a picture per room would run the budget out. The floor picture is read
// on the CPU (CoopPng) and drawn as rows of flat rectangles clipped to the window (Runs(): each row's pixels merged
// while their colour stays within kTolerance), remade only when the floor, the centre or the window changes.
// On it: her green arrow and cone, Link's red arrow and white cone (rc2ui-hud2-b's looks); a player on another floor
// paler (kOtherFloorAlpha, as the network overlay draws one), a player outside the window held at its edge, paler.
//
// Player 1's half (the game's own minimap): her marker over it at her place relative to HIS room's centre and zoom, on
// his floor's window (OFF unless asked, as rc2ui-hud2-b's field marker: review B1 there, his minimap is not always up;
// LICHII_COOP_LOCAL_P1DMAP_MARKS=1 turns it on in dungeons alone, `follow` (default) follows
// LICHII_COOP_LOCAL_P1MAP_MARKS, 0 never), only while rc2ui-hud2-b's gate says his minimap is up.
//
// Switches (each read once; everything acts only in local split with player 2 in play: it is drawn from her HUD):
//  LICHII_COOP_LOCAL_P2_DMAP=0              no dungeon minimap for her (as before: none).
//  LICHII_COOP_LOCAL_P2_DMAP_NEED=map       hers only once the team has this dungeon's map (DungeonInfo.<d>.IsGetMap).
//                                           Default `none`: always [inference: the N64 original shows the room minimap
//                                           without the map]; the round compares her half with his (TEST-MATRIX B023).
//  LICHII_COOP_LOCAL_P2_DMAP_CENTRE=player  centred on her, not on her room.
//  LICHII_COOP_LOCAL_P1DMAP_MARKS           follow (default) / 1 / 0, above.
//  (rc2ui-hud2-b's LICHII_COOP_LOCAL_MAP_MARKS=0: her arrow alone on hers; LICHII_COOP_LOCAL_MAP_CONES=0: no cones.)
//
// Standard C++ only, so the tests build it (tests/lichii/local_dungeon_map_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "coop_local_dungeon_hud.h"   // (rc2hud-8: DungeonOf, the floor rule FloorOf, Hold)
#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_map_marks.h"
#include "coop_local_minimap.h"
#include "coop_local_minimap_scale.h"

namespace CoopLocalDungeonMap {

using CoopLocalHud::Box;

// ---- Switches ------------------------------------------------------------------------------------------------------
inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_DMAP")) { return !CoopLocalHud::Off(value); }
enum class Need : std::uint8_t { none, map };
inline Need NeedFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_DMAP_NEED")) {
    return value != nullptr && std::strcmp(value, "map") == 0 ? Need::map : Need::none;
}
enum class Centre : std::uint8_t { room, player };
inline Centre CentreFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_DMAP_CENTRE")) {
    return value != nullptr && std::strcmp(value, "player") == 0 ? Centre::player : Centre::room;
}
enum class P1Mode : std::uint8_t { follow, on, off };
inline P1Mode P1ModeFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P1DMAP_MARKS")) {
    if (value == nullptr) return P1Mode::follow;
    if (std::strcmp(value, "1") == 0 || std::strcmp(value, "on") == 0) return P1Mode::on;
    if (std::strcmp(value, "0") == 0 || std::strcmp(value, "off") == 0) return P1Mode::off;
    return P1Mode::follow;
}
// Whether her marker goes over his dungeon minimap: `p1map_marks` = rc2ui-hud2-b's LICHII_COOP_LOCAL_P1MAP_MARKS.
inline bool P1On(P1Mode m, bool p1map_marks) { return m == P1Mode::on || (m == P1Mode::follow && p1map_marks); }
inline const char* NameOf(P1Mode m) { return m == P1Mode::on ? "1" : m == P1Mode::off ? "0" : "follow"; }

// ---- The pack's table (maps/dungeon.txt, tools/puppet_pack/hud_dungeonmap.py) ---------------------------------------
struct Room {
    float x = 0, z = 0;          // CenterTrans
    float zoom = 1.0f;           // ZoomScale (none in MapParam: 1)
    bool hidden = false;         // IsInvisibleMiniMap
    std::vector<int> floors;     // the floors it is on (the game's count: 1F 0)
    bool operator==(const Room&) const = default;
};
struct Dungeon {
    CoopLocalDungeonHud::Floors floors;   // MinFloor + each floor's TransY, lowest first (rc2hud-8's rule)
    std::map<int, std::string> pictures;  // floor -> the pack's file (under maps/)
    std::map<int, Room> rooms;            // by room index
};
using Table = std::map<std::string, Dungeon, std::less<>>;

// Lines ('#' comments; a bad line is skipped and counted):
//   floors <dungeon> <lowest> <y> [<y> ...]
//   picture <dungeon> <floor> <file>
//   room <dungeon> <index> <x> <z> <zoom> <hidden 0|1> <floor,floor,...>
inline Table ParseTable(std::string_view text, int* bad = nullptr) {
    Table t;
    int skipped = 0;
    const auto words = [](std::string_view line) {
        std::vector<std::string_view> out;
        std::size_t i = 0;
        while (i < line.size()) {
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) i++;
            const std::size_t s = i;
            while (i < line.size() && line[i] != ' ' && line[i] != '\t') i++;
            if (i > s) out.push_back(line.substr(s, i - s));
        }
        return out;
    };
    const auto num_i = [](std::string_view s, int& out) {
        const std::string c(s);
        char* end = nullptr;
        const long v = std::strtol(c.c_str(), &end, 10);
        if (end == c.c_str() || *end != '\0' || v < -64 || v > 4096) return false;
        out = static_cast<int>(v);
        return true;
    };
    const auto num_f = [](std::string_view s, float& out) {
        const std::string c(s);
        char* end = nullptr;
        const float v = std::strtof(c.c_str(), &end);
        if (end == c.c_str() || *end != '\0' || !std::isfinite(v)) return false;
        out = v;
        return true;
    };
    std::size_t at = 0;
    while (at <= text.size()) {
        std::size_t nl = text.find('\n', at);
        if (nl == std::string_view::npos) nl = text.size();
        std::string_view line = text.substr(at, nl - at);
        at = nl + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const auto w = words(line);
        if (w.empty() || w[0].front() == '#') continue;
        if (w[0] == "floors" && w.size() >= 4) {
            CoopLocalDungeonHud::Floors f;
            bool ok = num_i(w[2], f.lowest) && f.lowest >= CoopLocalDungeonHud::kLowestLabel;
            for (std::size_t i = 3; ok && i < w.size(); i++) {
                float y = 0;
                ok = num_f(w[i], y) && (f.y.empty() || y > f.y.back());
                f.y.push_back(y);
            }
            if (!ok || f.y.empty()) { skipped++; continue; }
            t[std::string(w[1])].floors = std::move(f);
            continue;
        }
        if (w[0] == "picture" && w.size() == 4) {
            int floor = 0;
            if (!num_i(w[2], floor) || floor < -8 || floor > 8 || w[3].find("..") != std::string_view::npos ||
                w[3].front() == '/') { skipped++; continue; }
            t[std::string(w[1])].pictures[floor] = std::string(w[3]);
            continue;
        }
        if (w[0] == "room" && w.size() == 8) {
            int index = 0, hidden = 0;
            Room r;
            bool ok = num_i(w[2], index) && index >= 0 && num_f(w[3], r.x) && num_f(w[4], r.z) && num_f(w[5], r.zoom) &&
                      r.zoom > 0 && num_i(w[6], hidden) && (hidden == 0 || hidden == 1);
            r.hidden = hidden == 1;
            if (ok && w[7] != "-") {
                std::size_t i = 0;
                const std::string_view list = w[7];
                while (ok && i <= list.size()) {
                    std::size_t comma = list.find(',', i);
                    if (comma == std::string_view::npos) comma = list.size();
                    int f = 0;
                    ok = num_i(list.substr(i, comma - i), f) && f >= -8 && f <= 8;
                    if (ok) r.floors.push_back(f);
                    i = comma + 1;
                }
            }
            if (!ok) { skipped++; continue; }
            t[std::string(w[1])].rooms[index] = std::move(r);
            continue;
        }
        skipped++;
    }
    if (bad) *bad = skipped;
    return t;
}

// ---- Geometry ------------------------------------------------------------------------------------------------------
inline constexpr float kLayoutW = 3840.0f, kLayoutH = 2160.0f;
// The game's panes (MapMenu_00, y DOWN here): the field window N_Field_01 / S_FieldMini_00 and the dungeon window
// N_Dungeon_01 / S_MapTex_00, and the dungeon window's moving picture P_ReplaceDungeonMini_00.
inline constexpr float kFieldPaneX = 1490.0f, kFieldPaneY = 644.0f, kFieldPaneW = 960.0f;
inline constexpr float kDungeonPaneX = 1536.0f, kDungeonPaneY = 690.0f, kDungeonPaneW = 552.0f;
inline constexpr float kPicturePaneW = 1300.0f;
// The share of the floor picture's width the window shows (552 of 1300).
inline constexpr float kWindowShare = kDungeonPaneW / kPicturePaneW;

// The window in a half (`view`, window pixels): rc2ui-hud measured the game's FIELD window in player 1's half
// (CoopLocalMinimap kWinX/kWinY/kWinW in the bottom-right layout box); the dungeon window is the field window moved by
// the panes' difference and sized by their ratio, in the field window's own scale (988 / 960).
// (RC3.0.3) `full` and `scale` match CoopLocalMinimap::PictureBox (B118: 50 % toward bottom-right).
inline Box WindowBox(const Box& view, float whole_w, float whole_h, bool full = false, float scale = 1.0f) {
    using namespace CoopLocalHudAnchor;
    const Box whole = full ? FullBox(view, whole_w, whole_h, Anchor{V::Bottom, H::Right})
                           : AnchoredBox(view, whole_w, whole_h, Anchor{V::Bottom, H::Right});
    if (!(whole.w > 0) || !(whole.h > 0)) return {};
    return (scale > 0.0f && scale < 1.0f) ? CoopLocalMinimapScale::TowardBottomRight(whole, scale) : whole;
}
inline Box Window(const Box& view, float whole_w, float whole_h, bool full = false, float scale = 1.0f) {
    const Box box = WindowBox(view, whole_w, whole_h, full, scale);
    if (!(box.w > 0) || !(box.h > 0)) return {};
    const float u = box.h / kLayoutH;
    const float s = CoopLocalMinimap::kWinW / kFieldPaneW;
    const float cx = box.x + (kLayoutW * 0.5f + CoopLocalMinimap::kWinX + (kDungeonPaneX - kFieldPaneX) * s) * u;
    const float cy = box.y + (kLayoutH * 0.5f + CoopLocalMinimap::kWinY + (kDungeonPaneY - kFieldPaneY) * s) * u;
    const float w = kDungeonPaneW * s * u;
    return {cx - w * 0.5f, cy - w * 0.5f, w, w};
}
// The arrows' size: the field minimap's (CoopLocalMinimap::ArrowOn: 0.045 of its picture), the same in pixels.
inline float ArrowRadius(const Box& view, float whole_w, float whole_h, bool full = false, float scale = 1.0f) {
    const Box box = WindowBox(view, whole_w, whole_h, full, scale);
    if (!(box.h > 0)) return 0;
    return std::max(4.0f, CoopLocalMinimap::kWinH * box.h / kLayoutH * 0.045f);
}

// What the window shows: its box, the world point at its middle and the metres across it.
struct View {
    Box win;
    float centre_x = 0, centre_z = 0;
    float metres = 0;
    bool operator==(const View&) const = default;
};
// Metres across the window: the floor picture's width (the capture's `height`) times the share, over the room's zoom.
inline float WindowMetres(float capture_height, float zoom) {
    return capture_height > 0 ? capture_height * kWindowShare / (zoom > 0 ? zoom : 1.0f) : 0.0f;
}
// A world point (x, z) in window pixels (world +X right, +Z down), unclamped.
inline std::array<float, 2> ToScreen(const View& v, float x, float z) {
    if (!(v.metres > 0)) return {v.win.x + v.win.w * 0.5f, v.win.y + v.win.h * 0.5f};
    return {v.win.x + ((x - v.centre_x) / v.metres + 0.5f) * v.win.w, v.win.y + ((z - v.centre_z) / v.metres + 0.5f) * v.win.h};
}
// Where the floor picture stands: centred on the capture's middle, its width the capture's height (measured above).
struct Placement {
    float centre_x = 0, centre_z = 0, height = 0;   // coop_maps.txt's capture
};
// A world point (x, z) in the picture's pixels (pw x ph), unclamped.
inline std::array<float, 2> ToPicture(const Placement& p, int pw, int ph, float x, float z) {
    if (!(p.height > 0) || pw <= 0 || ph <= 0) return {-1, -1};
    const float across = p.height, down = p.height * static_cast<float>(ph) / static_cast<float>(pw);
    return {((x - p.centre_x) / across + 0.5f) * static_cast<float>(pw), ((z - p.centre_z) / down + 0.5f) * static_cast<float>(ph)};
}

// ---- Which floor, which room, which centre --------------------------------------------------------------------------
inline std::optional<int> FloorOf(const Dungeon& d, float y) { return CoopLocalDungeonHud::FloorOf(d.floors, y); }

// The room for the window: the placements' guess (coop_rooms.txt, CoopRooms::Tracker) when that room is on the
// player's floor (or lists none); else the room on that floor whose centre is nearest (x, z), within kRoomFar metres
// (rc2hud-27 found placements that sit in another room's floor); else none.
inline constexpr float kRoomFar = 60.0f;
inline std::optional<int> RoomFor(const Dungeon& d, std::optional<int> guess, std::optional<int> floor, float x, float z) {
    const auto on_floor = [&floor](const Room& r) {
        return !floor || r.floors.empty() || std::find(r.floors.begin(), r.floors.end(), *floor) != r.floors.end();
    };
    if (guess) {
        const auto it = d.rooms.find(*guess);
        if (it != d.rooms.end() && on_floor(it->second)) return guess;
    }
    std::optional<int> best;
    float best_d = kRoomFar * kRoomFar;
    for (const auto& [i, r] : d.rooms) {
        if (!floor || r.floors.empty() || !on_floor(r)) continue;
        const float dd = (r.x - x) * (r.x - x) + (r.z - z) * (r.z - z);
        if (dd <= best_d) best_d = dd, best = i;
    }
    return best;
}

// The window's centre for a player at (x, z) in room `room` (none: not known): the room's centre and zoom (Centre::room
// and the room is in the table), else the player's place at zoom 1. `hidden`: the room shows no minimap.
struct Pick {
    float x = 0, z = 0, zoom = 1.0f;
    bool hidden = false;
    bool by_room = false;
    bool operator==(const Pick&) const = default;
};
inline Pick CentreOf(const Dungeon& d, Centre mode, std::optional<int> room, float x, float z) {
    Pick p;
    p.x = x, p.z = z;
    if (room) {
        const auto it = d.rooms.find(*room);
        if (it != d.rooms.end()) {
            p.hidden = it->second.hidden;
            if (mode == Centre::room) p.x = it->second.x, p.z = it->second.z, p.zoom = it->second.zoom, p.by_room = true;
        }
    }
    return p;
}

// Why her dungeon minimap is not drawn (said once each), or drawn.
enum class Why : std::uint8_t { drawn, off, no_table, no_dungeon, no_floor, no_picture, need_map, hidden_room, no_view };
inline const char* NameOf(Why w) {
    switch (w) {
    case Why::drawn: return "drawn";
    case Why::off: return "LICHII_COOP_LOCAL_P2_DMAP=0";
    case Why::no_table: return "the HUD pack has no usable maps/dungeon.txt (make the HUD pack again)";
    case Why::no_dungeon: return "this dungeon has no minimap pictures in the HUD pack (the game has none for it either)";
    case Why::no_floor: return "her floor is not known (no height read, or no floors for this dungeon)";
    case Why::no_picture: return "no picture for her floor in the HUD pack";
    case Why::need_map: return "the team has no map of this dungeon yet (LICHII_COOP_LOCAL_P2_DMAP_NEED=map)";
    case Why::hidden_room: return "her room shows no minimap (MapParam IsInvisibleMiniMap)";
    case Why::no_view: return "no window in her half";
    }
    return "?";
}

// ---- The marks ------------------------------------------------------------------------------------------------------
inline constexpr float kOtherFloorAlpha = 0.55f;   // a player on another floor (coop_draw.cpp DrawMap's 0.55)
inline constexpr float kHeldAlpha = 0.75f;         // a player held at the window's edge (DrawMap's 0.75)
inline std::uint32_t Faded(std::uint32_t rgba, float k) {
    const auto a = static_cast<std::uint32_t>(std::lround(static_cast<float>((rgba >> 24) & 0xFFu) * std::clamp(k, 0.0f, 1.0f)));
    return (rgba & 0x00FFFFFFu) | (a << 24);
}
// One player's mark in the window: at (x, z) facing `rot`, their camera's `yaw` (cone), `player` 0 Link / 1 Saria,
// `other_floor`: not on the floor the window shows. Held inside the window by its radius `r`.
inline CoopLocalMapMarks::Mark MarkIn(const View& v, float r, float x, float z, const std::optional<std::array<float, 4>>& rot,
                                      std::optional<double> yaw, int player, bool other_floor) {
    CoopLocalMapMarks::Mark m;
    const auto at = ToScreen(v, x, z);
    m.arrow.r = r;
    m.arrow.x = std::clamp(at[0], v.win.x + r, v.win.x + v.win.w - r);
    m.arrow.y = std::clamp(at[1], v.win.y + r, v.win.y + v.win.h - r);
    m.arrow.clamped = m.arrow.x != at[0] || m.arrow.y != at[1];
    if (rot) m.arrow.angle = coop::overlay::map::map_angle(*rot);
    if (yaw && std::isfinite(*yaw) && !m.arrow.clamped) m.view = CoopLocalMapMarks::ViewAngle(*yaw);
    m.player = player;
    const float k = (other_floor ? kOtherFloorAlpha : 1.0f) * (m.arrow.clamped ? kHeldAlpha : 1.0f);
    m.fill = Faded(player == 1 ? CoopLocalMapMarks::kSariaFill : CoopLocalMapMarks::kLinkFill, k);
    m.cone = Faded(player == 1 ? CoopLocalMapMarks::kSariaCone : CoopLocalMapMarks::kLinkCone, k);
    return m;
}

// ---- The floor picture as rows of flat rectangles, clipped to the window -------------------------------------------
struct Run {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::uint32_t rgba = 0;   // IM_COL32 order (0xAABBGGRR)
    bool operator==(const Run&) const = default;
};
inline constexpr int kMaxCells = 160;       // cells across (and down) the window at most: about 1 per pixel at 1080 lines
inline constexpr int kTolerance = 12;       // a run goes on while each channel stays this close to its first pixel
inline constexpr int kEmptyAlpha = 48;      // a pixel this see-through or more is no part of the map

// `rgba`: the picture (pw x ph, straight alpha, rows top down), placed by `place`; `v`: the window and what it shows.
inline std::vector<Run> Runs(const std::uint8_t* rgba, int pw, int ph, const Placement& place, const View& v,
                             int max_cells = kMaxCells, int tolerance = kTolerance) {
    std::vector<Run> out;
    if (rgba == nullptr || pw <= 0 || ph <= 0 || !(v.win.w > 0) || !(v.win.h > 0) || !(v.metres > 0) || !(place.height > 0))
        return out;
    const int cells = std::clamp(static_cast<int>(std::lround(std::min(v.win.w, v.win.h))), 1, std::max(1, max_cells));
    const float cw = v.win.w / static_cast<float>(cells), ch = v.win.h / static_cast<float>(cells);
    // the picture's pixels per cell (for the samples' spread)
    const float m_per_cell = v.metres / static_cast<float>(cells);
    const float px_per_m = static_cast<float>(pw) / place.height;
    const float foot = m_per_cell * px_per_m;
    const int k = std::clamp(static_cast<int>(std::ceil(foot)), 1, 3);
    for (int j = 0; j < cells; j++) {
        bool open = false;
        int start = 0;
        std::array<int, 4> first{}, sum{};
        int n = 0;
        const auto close = [&](int end) {
            if (!open || n == 0) return;
            const auto c = [&](int i) { return static_cast<std::uint32_t>((sum[static_cast<std::size_t>(i)] + n / 2) / n); };
            out.push_back({v.win.x + cw * static_cast<float>(start), v.win.y + ch * static_cast<float>(j),
                           v.win.x + cw * static_cast<float>(end), v.win.y + ch * static_cast<float>(j + 1),
                           c(0) | (c(1) << 8) | (c(2) << 16) | (c(3) << 24)});
            open = false;
        };
        for (int i = 0; i < cells; i++) {
            const float wx = v.centre_x + ((static_cast<float>(i) + 0.5f) / static_cast<float>(cells) - 0.5f) * v.metres;
            const float wz = v.centre_z + ((static_cast<float>(j) + 0.5f) / static_cast<float>(cells) - 0.5f) * v.metres;
            const auto p = ToPicture(place, pw, ph, wx, wz);
            std::array<int, 4> c{};
            int got = 0;
            for (int sy = 0; sy < k; sy++)
                for (int sx = 0; sx < k; sx++) {
                    const int X = static_cast<int>(std::floor(p[0] + (static_cast<float>(sx) + 0.5f) / static_cast<float>(k) * foot - foot * 0.5f));
                    const int Y = static_cast<int>(std::floor(p[1] + (static_cast<float>(sy) + 0.5f) / static_cast<float>(k) * foot - foot * 0.5f));
                    got++;
                    if (X < 0 || Y < 0 || X >= pw || Y >= ph) continue;
                    const std::uint8_t* q = rgba + (static_cast<std::size_t>(Y) * static_cast<std::size_t>(pw) + static_cast<std::size_t>(X)) * 4;
                    const int a = q[3];
                    c[0] += q[0] * a, c[1] += q[1] * a, c[2] += q[2] * a, c[3] += a;
                }
            const int alpha = got > 0 ? c[3] / got : 0;
            if (alpha < kEmptyAlpha || c[3] == 0) {
                close(i);
                continue;
            }
            const std::array<int, 4> px{c[0] / c[3], c[1] / c[3], c[2] / c[3], alpha};
            bool near = open;
            if (near)
                for (int ch_i = 0; ch_i < 4; ch_i++)
                    if (std::abs(px[static_cast<std::size_t>(ch_i)] - first[static_cast<std::size_t>(ch_i)]) > tolerance) near = false;
            if (!near) {
                close(i);
                open = true, start = i, first = px, sum = {0, 0, 0, 0}, n = 0;
            }
            for (int ch_i = 0; ch_i < 4; ch_i++) sum[static_cast<std::size_t>(ch_i)] += px[static_cast<std::size_t>(ch_i)];
            n++;
        }
        close(cells);
    }
    return out;
}

// ---- The team's map of the dungeon (the calc thread's read, coop_local_dungeon_map_game.h) --------------------------
// -1: not read, 0: no map, 1: the map.
inline std::atomic<int>& HasMapNow() {
    static std::atomic<int> has{-1};
    return has;
}
inline std::uint32_t MapHash(std::string_view dungeon) {
    return coop::protocol::flag_hash("DungeonInfo." + std::string(dungeon) + ".IsGetMap");
}

}  // namespace CoopLocalDungeonMap
