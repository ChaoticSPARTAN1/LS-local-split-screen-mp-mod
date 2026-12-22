// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the second copy of the game's shared screens (lichii/hook/coop_local_mirror.h), drawn in every other
// half while the game draws the original. Hookshot's draw thread, from coop_local_hud_draw.cpp's Draw only (one includer,
// so the inline functions' statics are one). Reads guest memory only. Credit: ChaoticSPARTAN1. Stream rc2hud-10-b.
// From the HUD pack (tools/puppet_pack/hud_mirror.py): mirror-saveicon.png, mirror-saveicon-sh.png,
// mirror-challenge-band.png, mirror-timer-band.png, mirror-count-band.png, mirror-finish-band.png, mirror.json (the
// game's words); the place card's font-place.otf (the game's ZeldaGlyphDeco). A missing picture is left out; missing
// words leave that copy out (said once).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include <fmt/format.h>

#include "common/logging.h"
#include "coop_draw.h"
#include "coop_hud.h"
#include "coop_hud_places.h"
#include "coop_local_guides.h"
#include "coop_local_hud.h"
#include "coop_local_mirror.h"
#include "hos_coop_draw.h"

namespace CoopLocalMirrorDraw {

using PictureFn = std::function<int(const std::filesystem::path&)>;

namespace detail {

// The pack's words (mirror.json), read once.
inline const CoopLocalMirror::PackWords& Words(const std::filesystem::path& dir) {
    static const CoopLocalMirror::PackWords w = [&dir] {
        CoopLocalMirror::PackWords o;
        std::ifstream in(dir / "mirror.json", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto parsed = CoopHudPlaces::Parse(text);
        if (!parsed) {
            LOG_INFO(Core, "coop: local co-op: mirror: the HUD pack has no mirror.json (make the HUD pack again): the copies "
                           "with the game's fixed words (Saving..., Ready... Go!, Finished!) are left out");
            o.slash = "/";
            return o;
        }
        const auto get = [&parsed](const char* k) {
            const auto it = parsed->find(std::string_view(k));
            return it != parsed->end() ? it->second : std::string();
        };
        o.saving = get("saving"), o.ready = get("ready"), o.go = get("go"), o.finished = get("finished");
        o.cleared = get("cleared"), o.record = get("record"), o.slash = get("slash");
        if (o.slash.empty()) o.slash = "/";
        LOG_INFO(Core, "coop: local co-op: mirror: the game's words from mirror.json: '{}' '{}' '{}' '{}' '{}' '{}'", o.saving,
                 o.ready, o.go, o.finished, o.cleared, o.record);
        return o;
    }();
    return w;
}

struct Font {
    int id = 0;
    CoopDraw::FontMetrics m;
};
// The game's ZeldaGlyphDeco (the place card's font-place.otf); the HUD font when it is not in the pack.
inline const Font& Deco(const HosCoopDraw& d, const CoopDraw::Look& look, const std::filesystem::path& dir) {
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
            if (std::ifstream in(file, std::ios::binary); in)
                f.m = CoopDraw::MetricsOf({std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()});
        } else {
            f.id = look.medium, f.m = look.regular_metrics;
        }
    }
    return f;
}

// The game's HUD words (as coop_local_hud_draw.cpp GameText: a soft dark rim, a drop shadow, the fill), faded.
inline void Text(const HosCoopDraw& d, float x, float y, float px, float a, const char* s) {
    using CoopLocalMirror::WithAlpha;
    const float o = std::max(1.0f, px / 16.0f);
    static constexpr float kAround[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (const auto& k : kAround)
        d.text(d.user, x + k[0] * o * 0.8f, y + k[1] * o * 0.8f, px, WithAlpha(CoopDraw::Rgba(0, 0, 0, 70), a), s);
    d.text(d.user, x + o, y + o * 1.3f, px, WithAlpha(CoopDraw::Rgba(0, 0, 0, 150), a), s);
    d.text(d.user, x, y, px, WithAlpha(CoopDraw::Rgba(255, 255, 255, 255), a), s);
}

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// One screen's state on the draw thread.
struct State {
    std::uint64_t screen = 0;                 // the screen the panes below belong to
    std::array<std::uint64_t, 2> panes{};     // its text panes (looked up once per screen)
    bool looked = false;
    int look_tries = 0;
    bool drawn = false;                       // the game drew it last frame
    std::string sticky;                       // READYGO's last word
    std::string why;                          // the last "no copy" reason said
    int probe_lines = 0, why_lines = 0;
    CoopLocalMirror::Fade fade;
    std::array<bool, 2> said_drawn{};
};
inline std::array<State, CoopLocalMirror::kCount>& States() {
    static std::array<State, CoopLocalMirror::kCount> s;
    return s;
}

inline constexpr int kLookTries = 30;

// The text panes a live-words copy reads.
inline std::array<const char*, 2> PaneNames(CoopLocalMirror::Key k) {
    using K = CoopLocalMirror::Key;
    switch (k) {
    case K::challenge: return {"T_Title_00", "T_ChallengeText_00"};
    case K::timer: return {"T_NumLoop_00", "T_Num_00"};
    case K::mgcount: return {"T_Num_00", "T_Total_00"};
    default: return {nullptr, nullptr};
    }
}

inline CoopLocalMirror::Live ReadLive(const CoopLocalHud::ReadFn& read, const CoopLocalMirror::Spec& s, State& st) {
    using namespace CoopLocalMirror;
    Live l;
    switch (s.key) {
    case Key::autosave: l.a = ReadAnim(read, st.screen, addr::kSaveEnableText); break;
    case Key::readygo: l.a = ReadAnim(read, st.screen, addr::kReady), l.b = ReadAnim(read, st.screen, addr::kGo); break;
    case Key::finish: l.a = ReadAnim(read, st.screen, addr::kFinishType), l.b = ReadAnim(read, st.screen, addr::kFinishRecords); break;
    default: {
        // (the panes once per screen; again on later frames, up to kLookTries, while none was found)
        if (!st.looked && st.look_tries < kLookTries) {
            st.look_tries++;
            std::uint64_t layout = 0;
            if (read(st.screen + addr::kLayout, &layout, 8) && layout != 0) {
                const auto names = PaneNames(s.key);
                for (std::size_t i = 0; i < 2; i++) st.panes[i] = names[i] ? PaneByName(read, layout, names[i]) : 0;
            }
            st.looked = st.panes[0] != 0 || st.panes[1] != 0;
            if (st.looked || st.look_tries == kLookTries) {   // (the probe: did the pane walk find them)
                const auto names = PaneNames(s.key);
                LOG_INFO(Core, "coop: local co-op: mirror: the game's {} panes: {} {}, {} {}{}", s.layout, names[0],
                         st.panes[0] ? fmt::format("at {:#x}", st.panes[0]) : std::string("not found"), names[1],
                         st.panes[1] ? fmt::format("at {:#x}", st.panes[1]) : std::string("not found"),
                         st.looked ? "" : " (no copy of its words)");
            }
        }
        for (std::size_t i = 0; i < 2; i++)
            if (st.panes[i] != 0) l.words[i] = TextOf(read, st.panes[i]);
        break;
    }
    }
    return l;
}

}  // namespace detail

// `p2_view`: player 2's part of the picture; `p1_view`: player 1's (window pixels). Called from coop_local_hud_draw.cpp's
// Draw once player 2's HUD is found (split, player 2 in play), before her HUD pieces.
inline void Draw(const HosCoopDraw& d, const CoopDraw::Look& look, const CoopLocalHud::Box& p2_view,
                 const std::optional<CoopLocalHud::Box>& p1_view, const CoopLocalHud::ReadFn& read, const PictureFn& picture) {
    using namespace CoopLocalMirror;
    static const Config c = Config::From();
    static const std::optional<std::filesystem::path> dir = CoopHud::Folder();
    static const bool anchors = CoopLocalHudAnchor::AnchorOn();
    if (!c.Any() || !read || !d.text || !d.use_font || !d.text_width || d.width <= 0 || d.height <= 0) return;
    const std::int64_t now = detail::NowMs();
    const auto plan = TheBoard().Get(now);
    if (!plan || !plan->split) return;
    const std::array<std::optional<CoopLocalHud::Box>, kSeats> views{p1_view, p2_view};
    for (int i = 0; i < kCount; i++) {
        const Spec& s = kSpecs[static_cast<std::size_t>(i)];
        const Mode mode = c.mode[static_cast<std::size_t>(i)];
        detail::State& st = detail::States()[static_cast<std::size_t>(i)];
        if (mode == Mode::off) continue;
        const std::uint64_t screen = TheWatch().Screen(i);
        if (screen != st.screen) st = detail::State{}, st.screen = screen;
        const auto base = ReadBase(read, screen, s.vtable);
        const bool drawn = base && GameDraws(*base);
        const float alpha = st.fade.Step(drawn, base ? PhaseOf(*base) : Phase::closed, now);
        if (!drawn && !st.drawn) continue;
        const Live live = drawn || base ? detail::ReadLive(read, s, st) : Live{};
        static const PackWords kNoWords{};
        const PackWords& pack = dir ? detail::Words(*dir) : kNoWords;
        const Show show = drawn ? ShowOf(s.key, live, pack, &st.sticky) : Show{};
        const int original = plan->original[static_cast<std::size_t>(i)];
        const std::uint32_t seats = CopySeats(original, plan->seats);
        if (drawn != st.drawn) {
            st.drawn = drawn;
            if (!drawn) st.sticky.clear();
            if (c.probe_lines && st.probe_lines < kProbeLines && base) {
                st.probe_lines++;
                LOG_INFO(Core, "coop: local co-op: {}; switch {}", ProbeLine(s, drawn, *base, live, show, seats, original),
                         SwitchOf(s.name));
            }
        }
        if (!drawn || mode != Mode::on || !dir) continue;
        if (show.why != st.why) {
            st.why = show.why;
            if (!show.why.empty() && st.why_lines < kProbeLines) {
                st.why_lines++;
                LOG_INFO(Core, "coop: local co-op: mirror: no copy of the game's {} ({}): {}", s.layout, s.what, show.why);
            }
        }
        if (!show.why.empty() || alpha <= 0.004f) continue;
        const float scale = c.scale[static_cast<std::size_t>(i)];
        for (int seat = 0; seat < kSeats; seat++) {
            if ((seats & (1u << seat)) == 0 || !views[static_cast<std::size_t>(seat)]) continue;
            if (CoopLocalGuides::Carousel().Covers(seat)) continue;   // (a quick swap carousel up in that half)
            const CoopLocalHud::Box& view = *views[static_cast<std::size_t>(seat)];
            const Grid g = GridFor(CopyBox(view, static_cast<float>(d.width), static_cast<float>(d.height), s, anchors), s, scale);
            if (!(g.box.w > 0)) continue;
            if (show.pics && picture && d.draw_image)
                for (const Pic& p : s.pics) {
                    if (p.file == nullptr) continue;
                    const int id = picture(*dir / p.file);
                    if (id == 0) continue;
                    const CoopLocalHud::Box b = g.Of(p);
                    d.draw_image(d.user, id, b.x, b.y, b.x + b.w, b.y + b.h, WithAlpha(p.tint, alpha));
                }
            const detail::Font deco = s.deco ? detail::Deco(d, look, *dir) : detail::Font{look.medium, look.regular_metrics};
            if (deco.id == 0) continue;
            d.use_font(d.user, deco.id);
            for (std::size_t k = 0; k < show.lines.size(); k++) {
                const std::string& w = show.lines[k];
                if (w.empty() || s.lines[k].em <= 0.0f) continue;
                const float px = g.Px(s.lines[k].em);
                const TextAt t = Place(g, s.lines[k], d.text_width(d.user, px, w.c_str()), deco.m.ascent, deco.m.cap);
                detail::Text(d, t.x, t.y, t.px, alpha, w.c_str());
            }
            d.use_font(d.user, 0);
            if (!st.said_drawn[static_cast<std::size_t>(seat)]) {
                st.said_drawn[static_cast<std::size_t>(seat)] = true;
                LOG_INFO(Core, "coop: local co-op: mirror: the copy of the game's {} ({}) drawn in player {}'s half (first time): "
                               "box {:.0f},{:.0f} {:.0f}x{:.0f}, '{}' '{}'",
                         s.layout, s.what, seat + 1, g.box.x, g.box.y, g.box.w, g.box.h, show.lines[0], show.lines[1]);
            }
        }
    }
}

}  // namespace CoopLocalMirrorDraw
