// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-7): the game's map icons drawn into player 2's minimap picture (lichii/hook/
// coop_local_map_icons.h), for rc2ui-hud's DrawMinimap (coop_local_hud_draw.cpp, the draw thread). Credit:
// ChaoticSPARTAN1. Only included by coop_local_hud_draw.cpp (after its own includes: the log, fmt, the budget, PNGs).
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "coop_draw_budget.h"
#include "coop_local_map_icons.h"
#include "coop_picture_pool.h"   // (rc2r1-minimap-pool)
#include "coop_png.h"
#include "hos_coop_draw.h"

namespace CoopLocalMapIconsDraw {

// What DrawMinimap draws: `id` (a picture with the icons in it, `w` x `h`), or nothing this frame (`wait`: the area's
// flags are not read yet), or the plain picture as before (neither).
struct Pic {
    int id = 0, w = 0, h = 0;
    bool wait = false;
};

namespace detail {

inline std::string Key(const std::filesystem::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

// The pack's icons.txt, read once (the draw thread).
inline const CoopLocalMapIcons::Table& Icons(const std::filesystem::path& dir) {
    static const CoopLocalMapIcons::Table table = [&dir] {
        std::ifstream in(dir / "maps" / "icons.txt", std::ios::binary);
        if (!in) {
            LOG_INFO(Core, "coop: local co-op: player 2's minimap icons: the HUD pack has no maps/icons.txt (make the HUD pack "
                           "again): her minimap has the picture and arrows only");
            return CoopLocalMapIcons::Table{};
        }
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        int bad = 0;
        auto t = CoopLocalMapIcons::Table::Parse(text, &bad);
        LOG_INFO(Core, "coop: local co-op: player 2's minimap icons: {} icons in {} scenes from the HUD pack{}", t.Icons(), t.Scenes(),
                 bad ? fmt::format(" ({} bad lines skipped)", bad) : std::string());
        return t;
    }();
    return table;
}

// An icon's pixels (maps/icons/<picture>.png), read once each; empty when it would not load (logged once).
inline const CoopLocalMapIcons::Rgba& IconPixels(const std::filesystem::path& dir, const std::string& picture) {
    static std::map<std::string, CoopLocalMapIcons::Rgba> loaded;
    if (const auto it = loaded.find(picture); it != loaded.end()) return it->second;
    CoopLocalMapIcons::Rgba px;
    if (auto img = CoopPng::Load(dir / "maps" / "icons" / (picture + ".png"))) {
        px.w = img->width, px.h = img->height, px.px = std::move(img->rgba);
    } else {
        LOG_INFO(Core, "coop: local co-op: player 2's minimap icons: no picture maps/icons/{}.png (make the HUD pack again)", picture);
    }
    return loaded.emplace(picture, std::move(px)).first->second;
}

// (rc2r1-minimap-pool) The pictures made per area and mask (was a static inside Picture: the pool's let-go reaches it).
inline CoopLocalMapIcons::Made& TheMade() {
    static CoopLocalMapIcons::Made made;
    return made;
}

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

}  // namespace detail

// (rc2r1-minimap-pool) A picture of hers the pool let go: made again when next wanted.
inline void Dropped(int id) { detail::TheMade().DropId(id); }

// Her minimap's picture `map_file` for `cap` (her scene `scene`, `adult`) with the game's icons in it. Neither id nor
// wait: draw the plain picture (icons off, none for this area, or the picture would not load).
// (rc2r1-minimap-pool) Made through `pool` (the split HUD's, coop_picture_pool.h) as one of her minimap pictures (the map
// reserve; idle ones let go for room); what it did in `ev`.
inline Pic Picture(const HosCoopDraw& d, const std::filesystem::path& dir, const std::filesystem::path& map_file,
                   const coop::overlay::map::Capture& cap, const std::string& scene, bool adult, CoopPicturePool::Pool& pool,
                   CoopPicturePool::Events& ev) {
    static const bool on = CoopLocalMapIcons::On();
    if (!on) return {};
    const CoopLocalMapIcons::Kinds& kinds = CoopLocalMapIcons::TheKinds();
    const auto* icons = detail::Icons(dir).Find(scene, cap.location, adult);
    auto& board = CoopLocalMapIcons::TheBoard();
    if (icons == nullptr || icons->empty()) {
        board.Want({});
        return {};
    }
    board.Want(CoopLocalMapIcons::TermsOf(*icons, kinds));
    // (wait for the calc thread's answer for this area, kWaitMs at most: no picture made for flags not read yet)
    static std::string waiting_for;
    static std::int64_t since = 0;
    const std::string file = detail::Key(map_file);
    if (!board.Ready()) {
        const std::int64_t now = detail::NowMs();
        if (waiting_for != file) waiting_for = file, since = now;
        if (now - since < CoopLocalMapIcons::kWaitMs) return {0, 0, 0, true};
    } else {
        waiting_for.clear();   // (answered: the next area, or this one again later, waits afresh for its own answer)
    }
    const std::uint64_t mask = CoopLocalMapIcons::Mask(*icons, kinds, [&board](const CoopLocalMapIcons::Term& t) { return board.Value(t); });
    CoopLocalMapIcons::Made& made = detail::TheMade();
    static std::map<std::string, std::pair<int, int>> sizes;
    const auto step = made.For(file, mask);
    if (step.what != CoopLocalMapIcons::Made::Do::make) {
        if (step.id == 0) return {};
        pool.TouchId(step.id);   // (rc2r1-minimap-pool: drawn this frame, not let go)
        static std::atomic<bool> kept_said{false};
        if (step.what == CoopLocalMapIcons::Made::Do::keep && !kept_said.exchange(true))
            LOG_INFO(Core, "coop: local co-op: player 2's minimap icons: {} pictures made for {} already: the last one stays "
                           "(first time)", CoopLocalMapIcons::kMaxPerArea, map_file.filename().string());
        const auto& s = sizes[file];
        return {step.id, s.first, s.second, false};
    }
    // Make it: the map's pixels, each shown icon drawn in, one overlay picture.
    auto base = CoopPng::Load(map_file);
    if (!base) {
        made.Note(file, mask, 0);
        pool.TouchId(made.Last(file));
        return made.Last(file) != 0 ? Pic{made.Last(file), sizes[file].first, sizes[file].second, false} : Pic{};
    }
    CoopLocalMapIcons::Rgba pic;
    pic.w = base->width, pic.h = base->height, pic.px = std::move(base->rgba);
    int drawn = 0;
    std::string names;
    for (const std::size_t i : CoopLocalMapIcons::DrawOrder(*icons, mask)) {
        const CoopLocalMapIcons::Icon& icon = (*icons)[i];
        const auto& src = detail::IconPixels(dir, icon.picture);
        const auto at = CoopLocalMapIcons::PlaceOn(icon, cap, static_cast<float>(pic.w), static_cast<float>(pic.h));
        if (!src.Ok() || !at) continue;
        if (CoopLocalMapIcons::Compose(pic, src, *at) > 0) {
            drawn++;
            if (names.size() < 300) names += fmt::format(" {}@{:.0f},{:.0f}", CoopLocalMapIcons::NameOf(icon.kind), at->x, at->y);
        }
    }
    // (rc2r1-minimap-pool: was an optional picture kept for good; now one of her minimap pictures, through the pool)
    const auto& sw = CoopPicturePool::TheSwitches();
    const int id = CoopPicturePool::MakeIn(pool, CoopDrawBudget::The(), fmt::format("icons|{}|{:x}", file, mask), CoopDrawBudget::Kind::map,
                                           pic.w, pic.h, pic.px.data(),
                                           [&d](int w, int h, const unsigned char* px, CoopDrawBudget::Kind k) { return CoopDrawBudget::Make(d, w, h, px, k); },
                                           sw.forget ? CoopPicturePool::Forget().load(std::memory_order_acquire) : nullptr, sw, ev)
                       .id;
    made.Note(file, mask, id);
    sizes[file] = {pic.w, pic.h};
    static std::atomic<int> said{0};
    if (said.fetch_add(1) < 40) {
        // (probe: flags the game's tables do not know (a name that does not hash to one of its flags) read as false;
        // "unknown 0" in the round's log proves the names in icons.txt are the game's own)
        int known_true = 0, unknown = 0;
        const auto terms = CoopLocalMapIcons::TermsOf(*icons, kinds);
        for (const auto& t : terms) {
            const auto v = board.Value(t);
            if (!v) unknown++;
            else if (*v) known_true++;
        }
        LOG_INFO(Core, "coop: local co-op: player 2's minimap icons: {} for {} ({}): {} of {} icons drawn in (mask {:#x}{}; "
                       "flags {} asked, {} set, unknown {}){}; pictures {} of {}",
                 id != 0 ? "picture made" : "NO picture (no room left: the plain one)", scene, map_file.filename().string(),
                 drawn, icons->size(), mask, board.Ready() ? "" : ", flags not read yet", terms.size(), known_true, unknown,
                 names, CoopDrawBudget::The().Used(), CoopDrawBudget::The().Cap());
    }
    // (no room for a new one: the last one made for this area, else the plain picture)
    if (id == 0) {
        if (made.Last(file) != 0) pool.TouchId(made.Last(file));
        return made.Last(file) != 0 ? Pic{made.Last(file), pic.w, pic.h, false} : Pic{};
    }
    return {id, pic.w, pic.h, false};
}

}  // namespace CoopLocalMapIconsDraw
