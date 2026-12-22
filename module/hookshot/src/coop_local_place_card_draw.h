// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's copy of the game's place-name card (lichii/hook/coop_local_place_card.h), drawn in her view
// while the game's own card is up in player 1's. Hookshot's draw thread, from coop_local_hud_draw.cpp's Draw only (one
// includer, so the inline functions' statics are one). Reads guest memory only. Credit: ChaoticSPARTAN1.
// Pictures and font from the HUD pack (tools/puppet_pack/place_card.py): font-place.otf, place-line-<0|1>-bar.png,
// place-line-<0|1>-end.png and the same with -sh- (the shadow). No font-place.otf: the HUD font; no line pictures: the
// words alone.
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <fmt/format.h>

#include "common/logging.h"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_draw.h"
#include "coop_hud.h"
#include "coop_local_place_card.h"
#include "hos_coop_draw.h"

namespace CoopLocalPlaceCardDraw {

using PictureFn = std::function<int(const std::filesystem::path&)>;

namespace detail {

class ReadMemory final : public coop::host::GameMemory {
public:
    ReadMemory(std::uint64_t main_base, const CoopLocalHud::ReadFn& read) : base_(main_base), read_(read) {}
    std::uint64_t main_base() const override { return base_; }
    bool read(std::uint64_t address, std::span<std::uint8_t> out) override {
        return read_ && read_(address, out.data(), out.size());
    }

private:
    std::uint64_t base_;
    const CoopLocalHud::ReadFn& read_;
};

struct Font {
    int id = 0;
    CoopDraw::FontMetrics m;
    bool own = false;   // font-place.otf (else the HUD font)
};
inline const Font& FontOf(const HosCoopDraw& d, const CoopDraw::Look& look, const std::filesystem::path& dir) {
    static Font f;
    static bool tried = false;
    if (!tried) {
        tried = true;
        const auto file = dir / "font-place.otf";
        if (d.font != nullptr) {
            const auto u = file.u8string();
            f.id = d.font(d.user, std::string(u.begin(), u.end()).c_str());
        }
        if (f.id != 0) {
            f.own = true;
            if (std::ifstream in(file, std::ios::binary); in)
                f.m = CoopDraw::MetricsOf({std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()});
        } else {
            f.id = look.medium, f.m = look.regular_metrics;
        }
        LOG_INFO(Core, "coop: local co-op: place card: player 2's copy uses {} (ascent {:.3f}, capitals {:.3f})",
                 f.own ? "the card's own font (font-place.otf)" : "the HUD font (no font-place.otf in the HUD pack: make it again)",
                 f.m.ascent, f.m.cap);
    }
    return f;
}

inline std::uint32_t WithAlpha(std::uint32_t rgba, float a) {
    const auto base = static_cast<float>((rgba >> 24) & 0xFFu);
    const auto out = static_cast<std::uint32_t>(std::clamp(base * a + 0.5f, 0.0f, 255.0f));
    return (rgba & 0x00FFFFFFu) | (out << 24);
}

}  // namespace detail

// The game's card text colour (cream, measured on the game's card) and its soft dark shadow.
inline constexpr std::uint32_t kInk = CoopDraw::Rgba(240, 236, 214, 255);
inline constexpr std::uint32_t kShadow = CoopDraw::Rgba(0, 0, 0, 150);

// `view`: player 2's whole part of the picture (window pixels). Nothing unless the switch is on, the game's card is up
// and the copy has a font. Called from coop_local_hud_draw.cpp's Draw once player 2's HUD is found (FindWhy), before
// her HUD pieces (so her own HUD and quick-swap carousel are drawn over it).
inline void Draw(const HosCoopDraw& d, const CoopDraw::Look& look, const CoopLocalHud::Box& view, std::uint64_t main_base,
                 const CoopLocalHud::ReadFn& read, const PictureFn& picture) {
    using namespace CoopLocalPlaceCard;
    static const std::optional<std::filesystem::path> dir = CoopHud::Folder();   // (the HUD pack, as Draw's own)
    static const bool on = On();
    static const SizeMode size_mode = SizeFrom();
    static const bool pane_text = PaneTextOn();
    static const bool anchor = CoopLocalHudAnchor::AnchorOn();
    static const CoopLocalHud::FitMode fit = CoopLocalHud::FitFrom();
    static Runs runs;
    static std::atomic<int> said_why{-1};
    static int why_lines = 0, run_lines = 0;
    static std::string words;   // this run's words
    static PaneText small_text, large_text;
    static const bool reread = RereadOn(), stuck_guard = StuckOn();   // (fix round 1: B1, B2)
    static Fresh fresh;
    static Stuck stuck;
    static int again_lines = 0, stuck_lines = 0;
    if (!on || !dir || !d.text || !d.use_font || !d.text_width || !d.draw_image || d.width <= 0 || d.height <= 0) return;
    const auto now_ms = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    Card card;
    const ReadWhy why = ReadCard(TheWatch().Screen(), read, card);
    if (why != ReadWhy::ok) {
        if (said_why.exchange(static_cast<int>(why)) != static_cast<int>(why) && why_lines++ < 20)
            LOG_INFO(Core, "coop: local co-op: place card: the game's card is not read ({}); player 2 gets no copy", WhyText(why));
        runs.Step(false);
        fresh.Step(false, 0.0f, now_ms);
        stuck.Step(false, 0.0f, now_ms);
        return;
    }
    if (said_why.exchange(0) != 0 && why_lines++ < 20)
        LOG_INFO(Core, "coop: local co-op: place card: the game's Location_00 screen is read (LocationIn {} frames)", card.in.frames);
    const bool up = Up(card);
    const Runs::Edge edge = runs.Step(up);
    // B1: a new place's card that came up while the copy was not drawn (a zone change's load) is no new run for Runs.
    const Fresh::Why fresh_why = fresh.Step(up, card.in.frame, now_ms);
    const bool again = reread && edge == Runs::Edge::none && Fresh::Again(fresh_why);
    // B2: a card frame that does not move is no card (the game stopped updating it some other way than its own end).
    const Stuck::Answer held = stuck.Step(up, card.in.frame, now_ms);
    const Variant variant = VariantOf(card, size_mode);
    const int region = RegionOf(card);
    if (edge == Runs::Edge::began || again) {
        // The words, once a run (and again after a gap or a restart): the game's own from its text pane when known,
        // else the scene's place name.
        detail::ReadMemory memory(main_base, read);
        const std::string scene = coop::host::PlayerReader(memory).read_scene().value_or(std::string{});
        const std::string expected = scene.empty() ? std::string{} : CoopHud::PlaceName(scene);
        words = expected;
        if (pane_text) {
            std::uint64_t pane = 0;
            read(TheWatch().Screen() + (variant == Variant::Small ? addr::kPaneSmall : addr::kPaneLarge), &pane, 8);
            PaneText& pt = variant == Variant::Small ? small_text : large_text;
            const PaneText::Answer a = pt.Words(pane, read, expected);
            words = a.text;
            if (a.locked_now)
                LOG_INFO(Core, "coop: local co-op: place card: the game's own words are read from its text pane (+{:#x})",
                         *pt.Locked());
        }
    }
    if (again && again_lines < 20) {
        again_lines++;
        LOG_INFO(Core, "coop: local co-op: place card: the words are read again ({}; LocationIn frame {:.1f} of {}); "
                       "player 2's copy '{}'",
                 FreshText(fresh_why), card.in.frame, card.in.frames, words);
    }
    if (stuck_guard && (held.stuck_now || held.moved_again) && stuck_lines < 20) {
        stuck_lines++;
        if (held.stuck_now)
            LOG_INFO(Core, "coop: local co-op: place card: the game's card frame is stuck at {:.1f} of {} ({} ms of drawn "
                           "frames); player 2's copy is hidden until it moves",
                     card.in.frame, card.in.frames, Stuck::kStuckMs);
        else
            LOG_INFO(Core, "coop: local co-op: place card: the game's card frame moves again ({:.1f} of {}); player 2's "
                           "copy is shown again",
                     card.in.frame, card.in.frames);
    }
    if (edge != Runs::Edge::none && run_lines < 40) {
        run_lines++;
        LOG_INFO(Core, "coop: local co-op: place card: the game's card {} (LocationIn frame {:.1f} of {}, Size {:.1f} = {}, "
                       "RegionType {:.1f} = {}, ForceOut {:.1f} of {}); player 2's copy '{}'",
                 up ? "came up" : "went away", card.in.frame, card.in.frames, card.size.frame,
                 variant == Variant::Small ? "small" : "large", card.region.frame, region == 0 ? "field" : "dungeon",
                 card.out.frame, card.out.frames, words);
    }
    if (!up || words.empty() || (stuck_guard && held.hide)) return;
    const float alpha = AlphaOf(card);
    if (alpha <= 0.004f) return;
    const detail::Font& font = detail::FontOf(d, look, *dir);
    if (font.id == 0) return;
    const Box box = CardBox(view, d.width, d.height, anchor, fit);
    d.use_font(d.user, font.id);
    const float w1 = d.text_width(d.user, 100.0f, words.c_str()) / 100.0f;
    const Placed p = Place(box, variant, w1, font.m.ascent, font.m.cap);
    if (p.line && picture) {
        const std::string v = std::to_string(region);
        const auto pic = [&](const char* part) { return picture(*dir / ("place-line-" + v + part + ".png")); };
        const auto put = [&](int id, const Box& b, std::uint32_t tint) {
            if (id != 0 && b.w > 0 && b.h > 0) d.draw_image(d.user, id, b.x, b.y, b.x + b.w, b.y + b.h, tint);
        };
        if (d.draw_image) {
            const std::uint32_t sh = detail::WithAlpha(CoopDraw::Rgba(0, 0, 0, 170), alpha);
            put(pic("-sh-bar"), p.bar, sh);
            put(pic("-sh-end"), p.end, sh);
            const std::uint32_t ink = detail::WithAlpha(CoopDraw::Rgba(255, 255, 255, 255), alpha);
            put(pic("-bar"), p.bar, ink);
            put(pic("-end"), p.end, ink);
        }
    }
    const float o = std::max(1.0f, p.px / 22.0f);
    d.text(d.user, p.x + o, p.y + o * 1.2f, p.px, detail::WithAlpha(kShadow, alpha), words.c_str());
    d.text(d.user, p.x, p.y, p.px, detail::WithAlpha(kInk, alpha), words.c_str());
    d.use_font(d.user, 0);
}

}  // namespace CoopLocalPlaceCardDraw
