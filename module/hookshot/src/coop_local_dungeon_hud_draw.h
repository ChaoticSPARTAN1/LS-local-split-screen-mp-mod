// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-8): player 2's dungeon HUD, her small-key / boss-key counter and her own floor label
// (lichii/hook/coop_local_dungeon_hud.h), drawn with the rest of her HUD (coop_local_hud_draw.cpp, the draw thread,
// inside hos_coop_draw2). Credit: ChaoticSPARTAN1.
// Only included by coop_local_hud_draw.cpp, right after its own header (a line no other stream's patch touches,
// review B2), so it brings what it needs itself: the log and fmt (also for coop_local_hud2_draw.h).
// Not drawn in a half whose player has a quick swap carousel up (rc2ui-hud's gate, as rc2ui-hud2's pieces:
// coop_local_hud2_gate.h), nor while her B button is hidden (her own event or Ocarina: the game's HUD is away then).
// Its pictures are optional (the budget keeps room for her needed pieces).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>

#include <fmt/format.h>

#include "common/logging.h"
#include "coop_local_dungeon_hud.h"
#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_hud2_draw.h"
#include "coop_local_hud2_gate.h"
#include "coop_local_hud_draw.h"
#include "coop_local_map_marks.h"
#include "coop_map_page.h"
#include "coop_runtime.h"
#include "hos_coop_draw.h"

namespace CoopLocalDungeonHudDraw {

using PictureFn = std::function<int(const std::filesystem::path&, bool optional)>;

// The pack's floors.txt (floor words and each dungeon's floors), read once (the draw thread).
inline const CoopLocalDungeonHud::Table& TheTable(const std::filesystem::path& dir) {
    static const CoopLocalDungeonHud::Table table = [&dir] {
        std::ifstream in(dir / "floors.txt", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        int bad = 0;
        CoopLocalDungeonHud::Table t = CoopLocalDungeonHud::ParseTable(text, &bad);
        if (t.dungeons.empty() || t.labels.empty())
            LOG_INFO(Core, "coop: local co-op: dungeon HUD: the HUD pack has no usable floors.txt ({} dungeons, {} floor words, "
                           "{} bad lines; make the HUD pack again): no floor label for player 2",
                     t.dungeons.size(), t.labels.size(), bad);
        else
            LOG_INFO(Core, "coop: local co-op: dungeon HUD: floors.txt: {} dungeons, {} floor words ({} bad lines)",
                     t.dungeons.size(), t.labels.size(), bad);
        return t;
    }();
    return table;
}

// The game's own floor for player 1 (the HUD screen's floor shown, count, lowest), if patch 0018 gives the screen.
inline std::optional<CoopLocalDungeonHud::GameFloors> GameP1Floors() {
    const auto menu = CoopMapPage::MenuState();
    if (!menu || menu->hud_screen == 0) return std::nullopt;
    std::int32_t f[3] = {};
    if (!CoopRuntime::Read(menu->hud_screen + CoopMapPage::kHudFloors, f, sizeof f)) return std::nullopt;
    return CoopLocalDungeonHud::GameFloors{f[0], f[1], f[2]};
}

// The text centred in its box, in the game's HUD style (rc2ui-hud2's FadedText).
inline void Centred(const HosCoopDraw& d, const CoopLocalDungeonHud::Words& w) {
    const float tw = d.text_width ? d.text_width(d.user, w.px, w.s.c_str()) : w.px * 0.6f * static_cast<float>(w.s.size());
    const float x = w.at.x + (w.at.w - tw) * 0.5f, y = w.at.y + (w.at.h - w.px) * 0.5f;
    CoopLocalHud2Draw::FadedText(d, x, y, w.px, w.s.c_str(), static_cast<float>(w.alpha) / 255.0f);
}

inline void Draw(const HosCoopDraw& d, const CoopDraw::Look& look, const CoopLocalHudDraw::Now& now,
                 const std::optional<std::filesystem::path>& dir, const PictureFn& picture) {
    using namespace CoopLocalDungeonHud;
    static const bool on = On();
    static const KeysMode keys_mode = KeysModeFrom();
    static const bool floor_on = FloorOn();
    if (!on || !dir || !d.draw_image || !d.text || !d.use_font) return;
    const auto s = TheBoard().Get();
    if (!s || s->dungeon.empty()) return;
    static std::atomic<bool> first{false};
    if (!first.exchange(true))
        LOG_INFO(Core, "coop: local co-op: dungeon HUD: player 2's key counter (LICHII_COOP_LOCAL_P2_KEYS={}) and floor label ({}) "
                       "in her half from now on (first dungeon: {})",
                 NameOf(keys_mode), floor_on ? "LICHII_COOP_LOCAL_P2_FLOOR=1" : "off, opt-in LICHII_COOP_LOCAL_P2_FLOOR=1", s->dungeon);
    const std::int64_t ms = CoopLocalHud2Draw::NowMs();
    // Her floor, and the rule's check against the game's own floor for player 1 (log only; 40 lines at most). Both run
    // with the label off too (review B1: the round needs the log); `label` is drawn only with LICHII_COOP_LOCAL_P2_FLOOR=1.
    std::string label;
    const Table* table = &TheTable(*dir);
    const Floors* floors = nullptr;
    if (table != nullptr)
        if (const auto it = table->dungeons.find(s->dungeon); it != table->dungeons.end()) floors = &it->second;
    static Hold hold;
    if (floors != nullptr) {
        if (const auto f = hold.Step(FloorOf(*floors, s->p2_y), ms)) label = LabelOf(*table, *f);
        static std::atomic<int> said_check{-1};
        static std::atomic<int> check_times{0};
        static Hold p1_hold;
        const auto p1_floor = p1_hold.Step(FloorOf(*floors, s->p1_y), ms);
        const auto game = GameP1Floors();
        const Check c = CheckP1(*floors, s->p1_y, game);
        const int key = static_cast<int>(c) * 100 + (p1_floor ? *p1_floor + 50 : 0);
        if (said_check.exchange(key) != key && check_times.fetch_add(1) < 40)
            LOG_INFO(Core, "coop: local co-op: dungeon HUD: {}: the floor rule {} the game for player 1 (rule {} at y {:.2f}, "
                           "game {}); player 2 at y {:.2f} gets '{}'",
                     s->dungeon, NameOf(c), p1_floor ? LabelOf(*table, *p1_floor) : std::string("-"), s->p1_y,
                     game ? fmt::format("{} of {} from {}", game->floor, game->count, game->lowest) : std::string("not read"),
                     s->p2_y, label);
    } else {
        hold.Step(std::nullopt, ms);
    }
    if (!floor_on) label.clear();
    const bool keys = KeysShown(keys_mode, *s);
    if (!keys && label.empty()) return;
    const auto draw_strip = [&](const CoopLocalHud::Box& box, bool full, const std::string& fl) {
        const Laid l = Place(MapBox(box, static_cast<float>(d.width), static_cast<float>(d.height), full,
                                    CoopLocalHudAnchor::P1MapScaleNow()),
                             *s, keys, fl);
        int n = 0;
        for (const Pic& p : l.pics)
            if (const int id = picture(*dir / FileOf(p.art), true); id != 0)
                d.draw_image(d.user, id, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, p.tint), n++;
        if (!l.texts.empty()) {
            d.use_font(d.user, look.regular);
            for (const Words& w : l.texts) Centred(d, w);
            d.use_font(d.user, 0);
        }
        return std::pair<int, std::size_t>{n, l.pics.size()};
    };
    // Player 1's key strip when the unified module minimap replaces native MapMenu_00 in P1's half.
    if (now.p1_view && CoopLocalMapMarks::P1UnifiedOn() && !CoopLocalMapMarks::P1Hidden().load(std::memory_order_relaxed) &&
        CoopLocalHud2Gate::FreeNow(0)) {
        (void)draw_strip(*now.p1_view, CoopLocalHudAnchor::P1SidesFullNow(), std::string{});
    }
    // (the game's HUD is away in her event; her carousel: rc2ui-hud's gate)
    if (now.stats.b == CoopLocalHud::BLook::hidden || !CoopLocalHud2Gate::FreeNow(1)) return;
    const auto [drawn, total_pics] = draw_strip(now.view, CoopLocalHudAnchor::P2FullOn(), label);
    static std::atomic<int> said{-1};
    static std::atomic<int> times{0};
    const int state = (keys ? 1 : 0) + (s->boss ? 2 : 0) + (label.empty() ? 0 : 4) + std::max(s->keys, 0) * 8;
    if (said.exchange(state) != state && times.fetch_add(1) < 30)
        LOG_INFO(Core, "coop: local co-op: dungeon HUD: player 2's half shows {}{}{} ({} of {} pictures drawn; {})",
                 keys ? fmt::format("small keys {}", s->keys) : std::string("no key counter"),
                 s->boss && keys ? " + the boss key" : "", label.empty() ? std::string(", no floor label") : ", floor " + label,
                 drawn, total_pics, s->dungeon);
}

}  // namespace CoopLocalDungeonHudDraw
