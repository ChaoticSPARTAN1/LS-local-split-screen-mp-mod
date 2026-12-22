// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's HUD (coop_local_hud_draw.h).
#include "coop_local_hud_draw.h"
#include "coop_local_dungeon_hud_draw.h"   // (rc2hud-8: player 2's key counter and floor label; own anchor, review B2)
#include "coop_local_hud_anchor.h"
#include "coop_local_guides.h"
#include "coop_local_guide_sets.h"   // (rc2hud-10-a: the game's button glyphs for the guides' keys)
#include "coop_local_item_slot.h"    // (rc2hud-10-a: the served button font, rc2hud-5's KeysFont)
#include "coop_local_prompt_live.h"  // live per-seat controller face & bindings for button prompts
#include "coop_local_minimap.h"
#include "coop_local_p1map_probe.h"   // (rc2-b022: her own left-stick toggle of her minimap)
#include "coop_hud_places.h"
#include "coop_maps.h"

#include <algorithm>
#include <array>
#include "coop_local_place_card_draw.h"   // (rc2-auto-10: player 2's copy of the place-name card)
#include "coop_local_mirror_draw.h"   // (rc2hud-10-b: a copy of the shared screens in the other half)
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>

#include <fmt/format.h>
#include "coop_local_lens_game.h"   // (rc2hud-24)

#include "common/logging.h"
#include "coop_draw_budget.h"
#include "coop_picture_pool.h"   // (rc2r1-minimap-pool: the split HUD's pictures let go when idle, B105)
#include "coop_local_hearts_fx_draw.h"   // (rc2hud-0: the game's effects on player 2's hearts)
#include "coop_hud.h"
#include "coop_local.h"
#include "coop_local_fairy_aim.h"
#include "coop_local_heart_draw.h"   // (rc2-auto-11: player 2's hearts with the game's empty look)
#include "coop_local_layout.h"
#include "coop_local_notice_fit.h"
#include "coop_local_game.h"
#include "coop_local_view_exports.h"
#include "coop_local_docommand_draw.h"   // (rc2hud-10: each player's own action prompt, "A Talk")
#include "coop_png.h"
#include "coop_local_hud2_draw.h"   // (rc2ui-hud2: the rupee pop-ups, player 2's d-pad row)
#include "coop_local_agony_draw.h"   // (rc2hud-4: player 2's Stone of Agony indicator)
#include "coop_local_map_marks_draw.h"   // (rc2ui-hud2: both players and their view cones on both minimaps)
#include "coop_local_map_icons_draw.h"   // (rc2hud-7: the game's map icons in her minimap picture)
#include "coop_local_item_slot_draw.h"   // (rc2hud-5: player 2's item slot as the game's own)
#include "coop_local_p1_dpad_draw.h"   // (rc2hud-1: player 1's d-pad row in his half)
#include "coop_local_dungeon_map_draw.h"   // (rc2-b023: player 2's dungeon minimap, her marker over his)

namespace CoopLocalHudDraw {
namespace {

using CoopLocalHud::Art;

// (rc2r1-minimap-pool) The pictures loaded through the table (the draw thread only), by file: coop_picture_pool.h
// (was a map by file that kept every id for good and never tried one again that had no room: ledger B105).
CoopPicturePool::Pool& ThePool() {
    static CoopPicturePool::Pool pool = [] {
        CoopPicturePool::Pool p;
        // (her minimap pictures with icons: the icons' table forgets the id before Hookshot can hand it out again)
        p.OnDrop([](const std::string& key, int id) {
            if (key.rfind("icons|", 0) == 0) CoopLocalMapIconsDraw::Dropped(id);
        });
        return p;
    }();
    return pool;
}

// (rc2r1-minimap-pool) Each loaded picture's size, by file (the minimap fits its picture by it). Kept when the picture
// is let go (the file does not change).
std::map<std::string, std::pair<int, int>>& Sizes() {
    static std::map<std::string, std::pair<int, int>> sizes;
    return sizes;
}

// (rc2r1-minimap-pool) What a Get / MakeIn did, said in the log (the B105 probe: who holds the places when one is
// refused; each let-go), LICHII_COOP_LOCAL_PICTURE_PROBE lines at most.
void Tell(const CoopPicturePool::Events& ev, const std::string& key, CoopDrawBudget::Kind kind) {
    const auto& sw = CoopPicturePool::TheSwitches();
    static int lines = 0;
    auto& budget = CoopDrawBudget::The();
    for (const auto& g : ev.let_go) {
        if (lines < sw.probe_lines) {
            lines++;
            LOG_INFO(Core, "coop: local co-op: pictures: let go of {} (not drawn for {} frames) to make {}; {} of {} used, {} let go "
                           "so far", CoopPicturePool::FileName(g.key), g.idle, CoopPicturePool::FileName(key), budget.Used(),
                     budget.Cap(), ThePool().LetGoTotal());
        }
    }
    if (!ev.refused) return;
    static std::map<std::string, bool> said;   // (each refused picture said once)
    if (lines >= sw.probe_lines || said[key]) return;
    said[key] = true, lines++;
    const CoopPicturePool::ForgetFn forget = CoopPicturePool::Forget().load(std::memory_order_acquire);
    const int held = ThePool().Held();
    LOG_INFO(Core, "coop: local co-op: pictures (B105 probe): no room for {} ({}): {} of {} used (maps {}, map reserve {}, {} of it "
                   "kept free), {} refused so far; the split HUD holds {}: {}; the other {} (the selector, hearts, aim and "
                   "Z-target pictures) are never let go; letting go: {}",
             CoopPicturePool::FileName(key), kind == CoopDrawBudget::Kind::map ? "her minimap" : kind == CoopDrawBudget::Kind::optional ? "optional" : "needed",
             budget.Used(), budget.Cap(), budget.Maps(), budget.MapReserve(), budget.MapHold(), budget.Refused(), held,
             ThePool().HeldText(), std::max(0, budget.Used() - held),
             !sw.forget ? std::string("switched off (LICHII_COOP_LOCAL_PICTURE_FORGET=0)")
             : forget == nullptr ? std::string("not possible (this Hookshot has no forget_image: RC2.1's renderer)")
                                 : fmt::format("on, {} let go so far; none of the split HUD's is idle for {} frames now, or {} "
                                               "were let go this frame already", ThePool().LetGoTotal(), sw.idle_frames,
                                               CoopPicturePool::kLetGoPerFrame));
}

// `kind`: (rc2ui-hud) optional ones are made only while the budget keeps room for the needed pictures
// (CoopDrawBudget); (rc2r1-minimap-pool) her minimap pictures take the map reserve.
int PictureOf(const HosCoopDraw& d, const std::filesystem::path& file, CoopDrawBudget::Kind kind) {
    const auto u = file.u8string();
    const std::string key(u.begin(), u.end());
    const auto& sw = CoopPicturePool::TheSwitches();
    CoopPicturePool::Events ev;
    const CoopPicturePool::Entry e = CoopPicturePool::Get(
        ThePool(), CoopDrawBudget::The(), key, kind,
        [&]() -> std::optional<CoopPng::Image> {
            if (!d.image) return std::nullopt;   // (no table to make it with: as a file that would not load)
            auto img = CoopPng::Load(file);
            if (img) Sizes()[key] = {img->width, img->height};
            return img;
        },
        [&d](int w, int h, const unsigned char* px, CoopDrawBudget::Kind k) { return CoopDrawBudget::Make(d, w, h, px, k); },
        sw.forget ? CoopPicturePool::Forget().load(std::memory_order_acquire) : nullptr, sw, ev);
    if (!ev.let_go.empty() || ev.refused) Tell(ev, key, kind);
    return e.id;
}
int Picture(const HosCoopDraw& d, const std::filesystem::path& file, bool optional = false) {
    return PictureOf(d, file, optional ? CoopDrawBudget::Kind::optional : CoopDrawBudget::Kind::needed);
}

// (rc2r1-minimap-pool) Once a frame her HUD is drawn: the pool's draw frame, and the map reserve set (from the first such
// frame on, so a run that is never split keeps the budget exactly as before). Said once.
void Tick() {
    ThePool().Frame();
    static std::atomic<bool> said{false};
    if (said.exchange(true)) return;
    const auto& sw = CoopPicturePool::TheSwitches();
    auto& budget = CoopDrawBudget::The();
    static const bool map_on = CoopLocalMinimap::On();   // (her minimap off, LICHII_COOP_LOCAL_P2MAP=0: no reserve for it)
    const int reserve = map_on ? sw.map_reserve : 0;
    budget.SetMapReserve(reserve);
    const CoopPicturePool::ForgetFn forget = CoopPicturePool::Forget().load(std::memory_order_acquire);
    LOG_INFO(Core, "coop: local co-op: pictures (first split HUD frame): {} of {} used; map reserve {} for her minimap "
                   "(LICHII_COOP_LOCAL_MAP_RESERVE{}); letting go of pictures not drawn for {} frames: {}",
             budget.Used(), budget.Cap(), reserve, map_on ? "" : "; her minimap is off", sw.idle_frames,
             !sw.forget ? "switched off (LICHII_COOP_LOCAL_PICTURE_FORGET=0)"
             : forget == nullptr ? "not possible (this Hookshot has no forget_image: every picture stays, as RC2.1)" : "on");
}
std::pair<int, int> SizeOf(const std::filesystem::path& file) {
    const auto u = file.u8string();
    const std::string key(u.begin(), u.end());
    const auto it = Sizes().find(key);
    return it != Sizes().end() ? it->second : std::pair<int, int>{0, 0};
}

// The game's HUD text (as coop_draw.cpp GameText): the fill over a soft dark rim and a drop shadow.
void GameText(const HosCoopDraw& d, float x, float y, float px, const char* s) {
    const float o = std::max(1.0f, px / 16.0f);
    static constexpr float kAround[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (const auto& k : kAround) d.text(d.user, x + k[0] * o * 0.8f, y + k[1] * o * 0.8f, px, CoopDraw::Rgba(0, 0, 0, 70), s);
    d.text(d.user, x + o, y + o * 1.3f, px, CoopDraw::Rgba(0, 0, 0, 150), s);
    d.text(d.user, x, y, px, CoopDraw::Rgba(255, 255, 255, 255), s);
}

// Why player 2's HUD is not drawn this frame (said once each in the log, the draw thread: LICHII_COOP_LOCAL_P2HUD=0
// is the only switch). The first frame it is drawn is said too.
enum class Skip : int { None, Off, NoStats, NotSplit, NoView, NoLook, Count };
const char* SkipText(Skip k) {
    switch (k) {
    case Skip::Off: return "LICHII_COOP_LOCAL_P2HUD=0";
    case Skip::NoStats: return "no fresh sample of player 2 (no Link of its own, or the calc step did not run for 1 s)";
    case Skip::NotSplit: return "the picture is whole now (moments: a menu, a load, a cutscene; or not split)";
    case Skip::NoView: return "no part of the picture for player 2 (the layer rect and the layout gave none)";
    case Skip::NoLook: return "no game look (the HUD pack's font or hearts, or this Hookshot has no hos_coop_draw2)";
    default: return "?";
    }
}
std::atomic<int> g_skip{static_cast<int>(Skip::None)};

std::optional<Now> FindWhy(std::uint64_t main_base, const CoopLocalHud::ReadFn& read, float w, float h, Skip& why) {
    static const bool on = CoopLocalHud::P2On();
    why = Skip::None;
    if (!on) return why = Skip::Off, std::nullopt;
    const auto stats = CoopLocalHud::TheBoard().Get();
    if (!stats) return why = Skip::NoStats, std::nullopt;
    // (whole now: one source, CoopLocalGame::Game::SplitNow, which moments drives; the layer rect then says where)
    if (const auto* game = CoopLocalGame::Installed(); game == nullptr || !game->SplitNow())
        return why = Skip::NotSplit, std::nullopt;
    std::optional<CoopLocalHud::Box> view, p1;
    if (const auto r = CoopLocalHud::LayerRect(main_base, read)) {
        view = CoopLocalHud::P2View((*r)[0], (*r)[1], (*r)[2], (*r)[3], w, h);
        p1 = CoopLocalHudAnchor::P1View((*r)[0], (*r)[1], (*r)[2], (*r)[3], w, h);
    }
    if (!view) {
        // (the layer's rect not readable, or not moved yet this frame: the layout the views follow, as the selector's
        // panels place themselves)
        const auto st = CoopLocal::Get();
        const auto place = CoopLocalLayout::Place(2, st.split, 10000, 10000);
        if (place.count == 2) {
            const auto box = [w, h](const CoopLocalLayout::Rect& r) {
                return CoopLocalHud::Box{r.x / 10000.0f * w, r.y / 10000.0f * h, r.w / 10000.0f * w, r.h / 10000.0f * h};
            };
            view = box(place.rect[1]);
            p1 = box(place.rect[0]);
        }
    }
    if (!view || !(view->w > 0) || !(view->h > 0)) return why = Skip::NoView, std::nullopt;
    // (hudfit: the rupees at the bottom left of each player's view; LICHII_COOP_LOCAL_HUD_ANCHOR=0 the top box, as before)
    static const bool anchor = CoopLocalHudAnchor::AnchorOn();
    static const bool p1_rupees = CoopLocalHudAnchor::P1RupeesOn();
    Now now{CoopLocalHud::HudBox(*view, w, h), *stats, CoopLocalHudAnchor::RupeeBox(*view, w, h, anchor), std::nullopt, *view, std::nullopt};
    if (p1 && p1->w > 0 && p1->h > 0) now.p1_view = *p1;
    if (p1_rupees && p1 && p1->w > 0 && p1->h > 0) now.p1_low = CoopLocalHudAnchor::RupeeBox(*p1, w, h, true);
    // (rc2-auto-7, bug 7: the whole picture's size in each half, coop_local_hud_anchor.h P2Hud; the item buttons go in
    // P2HudRight, made from `view` where they are placed. LICHII_COOP_LOCAL_HUD_FULL=0 / _FULL_P2=0: the boxes above)
    static const bool full = CoopLocalHudAnchor::P2FullOn();
    if (full) {
        now.hud = CoopLocalHudAnchor::P2Hud(*view, w, h, true);
        now.low = CoopLocalHudAnchor::RupeeBox(*view, w, h, anchor, true);
        if (now.p1_low) now.p1_low = CoopLocalHudAnchor::RupeeBox(*p1, w, h, true, true);
    }
    return now;
}

void Said(Skip k, const CoopLocalHud::Box* box = nullptr) {
    static std::array<std::atomic<bool>, static_cast<std::size_t>(Skip::Count)> said{};
    if (said[static_cast<std::size_t>(k)].exchange(true)) return;
    if (k == Skip::None) {
        LOG_INFO(Core, "coop: local co-op: player 2's HUD drawn (first time) at {:.0f},{:.0f} {:.0f}x{:.0f}; pictures {} of {}",
                 box ? box->x : 0.0f, box ? box->y : 0.0f, box ? box->w : 0.0f, box ? box->h : 0.0f,
                 CoopDrawBudget::The().Used(), CoopDrawBudget::The().Cap());
    } else {
        LOG_INFO(Core, "coop: local co-op: player 2's HUD not drawn (first time for this reason): {}", SkipText(k));
    }
}

}  // namespace

std::optional<Now> Find(std::uint64_t main_base, const CoopLocalHud::ReadFn& read, float w, float h) {
    Skip why = Skip::None;
    return FindWhy(main_base, read, w, h, why);
}

std::filesystem::path ArtFile(const std::filesystem::path& dir, Art art, const std::string& icon) {
    switch (art) {
    case Art::MpBase: return dir / "mp-base.png";
    case Art::MpFill: return dir / "mp-fill.png";
    case Art::Rupee: return dir / "rupee.png";
    case Art::ItemBase: return dir / "item-base.png";
    case Art::KeyB: return dir / "key-b.png";
    case Art::Icon: return dir / "icons" / (icon + ".png");
    default: return {};
    }
}

// (the view manager, coop_local_view_exports.h) One line for 5 s when the split changed by itself or dropped below what
// the rows ask ("Split screen: Compatibility mode (keeping the frame rate up)"): the game's font, at the lower left of
// player 2's view, or of the whole picture while it is not split. Nothing without a line (the manager off: never).
void DrawNotice(const HosCoopDraw& d, const CoopDraw::Look& look, const CoopLocalHud::Box* view) {
    const std::string line = CoopLocalViews::NoticeText();
    if (line.empty() || !look.On() || !d.text || !d.use_font || d.width <= 0 || d.height <= 0) return;
    const float h = static_cast<float>(d.height);
    const float px = std::max(14.0f, h / 40.0f);
    const float x = (view != nullptr ? view->x : 0.0f) + px, y = h - px * 3.0f;
    d.use_font(d.user, look.regular);
    // (fitted into the view it is drawn in: broken into lines, the reason in brackets on its own, so a long line is not
    //  cut at the right edge of player 2's half. LICHII_COOP_LOCAL_NOTICE_FIT=0: one line, as before)
    static const bool fit_on = [] {
        const char* v = std::getenv("LICHII_COOP_LOCAL_NOTICE_FIT");
        return v == nullptr || std::strcmp(v, "0") != 0;
    }();
    const float room = CoopLocalHudAnchor::NoticeRoom(view, static_cast<float>(d.width), px);   // (rc2-auto-7, review 1 B3)
    if (!fit_on || d.text_width == nullptr || !(room > 0.0f)) {
        GameText(d, x, y, px, line.c_str());
    } else {
        const CoopLocalNoticeFit::Fit fit = CoopLocalNoticeFit::Wrap(
            line, room, [&d, px](std::string_view piece) { return d.text_width(d.user, px, std::string(piece).c_str()); });
        for (std::size_t i = 0; i < fit.lines.size(); i++)
            GameText(d, x, CoopLocalNoticeFit::LineTop(y, px, fit.scale, i, fit.lines.size()), px * fit.scale, fit.lines[i].c_str());
    }
    d.use_font(d.user, 0);
}

namespace {

// ---- (rc2ui-hud) Each player's own control guide, player 2's own minimap -----------------------------------------

// The guide's backdrop: the game's CtrlGuideBG_00 is a white mask; the game shows it dark and see-through (round sak12).
constexpr std::uint32_t kGuideBackTint = 0x9C000000u;   // IM_COL32(0, 0, 0, 156)

// The pack's guide words (guides.json: CtrlGuide_00 label -> the game's word, and "Hold"), read once (draw thread).
const CoopHudPlaces::Places& GuideWords() {
    static const CoopHudPlaces::Places words = [] {
        const auto dir = CoopHud::Folder();
        CoopHudPlaces::Places none;
        if (!dir) {
            CoopLocalGuides::WordsState().store(0, std::memory_order_relaxed);
            return none;
        }
        std::ifstream in(*dir / "guides.json", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto parsed = CoopHudPlaces::Parse(text);
        if (!parsed || parsed->empty()) {
            CoopLocalGuides::WordsState().store(0, std::memory_order_relaxed);
            LOG_INFO(Core, "coop: local co-op: guides: the HUD pack has no guides.json (make the HUD pack again): the game's "
                           "guide is left as it is and player 2 has none");
            return none;
        }
        CoopLocalGuides::WordsState().store(1, std::memory_order_relaxed);
        LOG_INFO(Core, "coop: local co-op: guides: {} words from the HUD pack's guides.json", parsed->size());
        return std::move(*parsed);
    }();
    return words;
}

// (rc2hud-10-a) The game's served button font for the guides' keys (rc2hud-5's KeysFont), or none: the key pictures
// (A / B / X / Y) and no key for ZR and the sticks. LICHII_COOP_LOCAL_GUIDE_GLYPHS=0: never.
std::optional<std::pair<int, CoopLocalItemSlot::Scale>> GuideKeysFont(const HosCoopDraw& d) {
    static const bool on = CoopLocalGuideSets::GlyphsOn();
    std::optional<std::pair<int, CoopLocalItemSlot::Scale>> font;
    std::string why = "LICHII_COOP_LOCAL_GUIDE_GLYPHS=0";
    if (on) {
        static CoopLocalItemSlot::KeysFont<HosCoopDraw> served(CoopLocalItemSlot::ServedFontPath());
        font = served.Get(d, &why);
    }
    static std::atomic<int> how_said{0}, times{0};
    const int how = font ? 1 : 2;
    if (how_said.exchange(how) != how && times.fetch_add(1) < 12)
        LOG_INFO(Core, "coop: local co-op: guides: the keys of the game's other guide sets are {} ({})",
                 font ? "the game's button glyphs" : "the key pictures (A, B, X, Y only; no key for ZR or a stick)", why);
    return font;
}

// One player's guide at the bottom middle of `view` (the game's words, key pictures / button glyphs, and backdrop).
void DrawGuide(const HosCoopDraw& d, const CoopDraw::Look& look, const std::filesystem::path& dir,
               const CoopLocalHud::Box& view, CoopLocalGuides::Guide g, int player) {
    const auto& words = GuideWords();
    if (words.empty() || g == CoopLocalGuides::Guide::none || g == CoopLocalGuides::Guide::unknown || !d.text_width) return;
    const auto word = [&words](std::string_view label) -> std::optional<std::string> {
        const auto it = words.find(label);
        if (it == words.end()) return std::nullopt;
        return it->second;
    };
    const auto hold_it = words.find(std::string_view("Hold"));
    const std::string hold = hold_it != words.end() ? hold_it->second : std::string();
    // (rc2hud-10-a: the served button font for every guide set including swim; its advance at an em, then back to the words')
    const auto keys_font = d.use_font != nullptr ? GuideKeysFont(d) : std::nullopt;
    const int seat = player >= 1 && player <= 2 ? player - 1 : 0;
    CoopLocalGuides::WidthFn glyph_width;
    if (keys_font && keys_font->first != 0 && keys_font->second.em_per_px > 0)
        glyph_width = [&d, &look, &keys_font, seat](const std::string& s, float em) {
            const std::string live = CoopLocalPromptLive::TranslateGuideGlyph(seat, s);
            d.use_font(d.user, keys_font->first);
            const float w = d.text_width(d.user, em / keys_font->second.em_per_px, live.c_str());
            d.use_font(d.user, look.regular);
            return w;
        };
    d.use_font(d.user, look.regular);
    const auto width = [&d](const std::string& s, float px) { return d.text_width(d.user, px, s.c_str()); };
    const auto laid = CoopLocalGuides::Lay(view, d.width, d.height, g, word, hold, width, glyph_width,
                                           CoopLocalHudAnchor::P2FullOn());   // (rc2-auto-7 + rc2hud-10-a)
    if (!laid) {
        d.use_font(d.user, 0);
        return;
    }
    if (const int bg = Picture(d, dir / "guide-bg.png", true); bg != 0)
        d.draw_image(d.user, bg, laid->back.x, laid->back.y, laid->back.x + laid->back.w, laid->back.y + laid->back.h,
                     kGuideBackTint);
    for (const CoopLocalGuides::TextAt& t : laid->texts) GameText(d, t.x, t.y, t.px, t.s.c_str());
    d.use_font(d.user, 0);
    int keys = 0;
    for (const CoopLocalGuides::KeyAt& k : laid->keys) {
        if (!k.glyph.empty()) {   // (rc2hud-10-a: the game's glyph, centred in its cell, in the game's key colour)
            CoopLocalItemSlot::Cap c;
            c.x = k.at.x + k.at.w * 0.5f, c.y = k.at.y + k.at.h * 0.5f, c.em = k.em;
            c.glyph = CoopLocalPromptLive::TranslateGuideGlyph(seat, k.glyph);
            if (CoopLocalItemSlot::DrawGlyph(d, keys_font, c, CoopLocalItemSlot::kCapFill)) keys++;
            continue;
        }
        const std::string f = CoopLocalGuides::KeyFile(k.key);
        if (f.empty()) continue;
        if (const int id = Picture(d, dir / f, true); id != 0)
            d.draw_image(d.user, id, k.at.x, k.at.y, k.at.x + k.at.w, k.at.y + k.at.h, 0xFFFFFFFFu), keys++;
    }
    // (rc2hud-10-a: said the first time each player's half draws each guide, with the guide's name and glyph count)
    static std::array<std::atomic<std::uint32_t>, 2> said{};
    const std::uint32_t bit = 1u << (static_cast<unsigned>(g) & 31u);
    if (player >= 1 && player <= 2 && (said[static_cast<std::size_t>(player - 1)].fetch_or(bit) & bit) == 0)
        LOG_INFO(Core, "coop: local co-op: guides: player {}'s own {} guide drawn in its half (first time): {} words, {} keys "
                       "({} as the game's button glyphs), backdrop at {:.0f},{:.0f} {:.0f}x{:.0f}",
                 player, CoopLocalGuides::NameOf(g), laid->texts.size(), keys,
                 std::count_if(laid->keys.begin(), laid->keys.end(), [](const CoopLocalGuides::KeyAt& k) { return !k.glyph.empty(); }),
                 laid->back.x, laid->back.y, laid->back.w, laid->back.h);
}

// Unified minimap at the bottom right of seat's view (seat 0 = P1, seat 1 = P2). Identical size, icons, arrows,
// and color-coded vision cones on both halves with zero alternating-frame flicker.
void DrawMinimap(const HosCoopDraw& d, const std::filesystem::path& dir, const CoopLocalHud::Box& view, int seat = 1) {
    static const bool on = CoopLocalMinimap::On();
    if (!on || !d.triangle) return;
    const auto place = seat == 0 ? CoopLocalMapMarks::TheP1Board().Get() : CoopLocalMinimap::TheBoard().Get();
    if (!place) return;
    const std::size_t si = seat == 0 ? 0u : 1u;
    static std::array<std::array<std::atomic<bool>, 4>, 2> said{};   // no map, dungeon, no pic, drawn
    const auto once = [](std::atomic<bool>& b) { return !b.exchange(true); };
    const coop::overlay::map::Capture* cap = CoopMaps::Maps().find(place->scene);
    if (cap == nullptr) {
        if (once(said[si][0])) LOG_INFO(Core, "coop: local co-op: player {}'s minimap: no map for scene '{}' (coop_maps.txt)", seat + 1, place->scene);
        return;
    }
    if (cap->dungeon) {
        if (once(said[si][1])) LOG_INFO(Core, "coop: local co-op: player {}'s minimap: a dungeon ({}): the dungeon minimap", seat + 1, cap->location);
        CoopLocalDungeonMapDraw::OnMap(d, dir, view, *cap, *place, seat);
        return;
    }
    const std::filesystem::path file = dir / CoopLocalMinimap::MapFile(cap->location, place->adult);
    CoopPicturePool::Events ev;
    const CoopLocalMapIconsDraw::Pic iconed = CoopLocalMapIconsDraw::Picture(d, dir, file, *cap, place->scene, place->adult, ThePool(), ev);
    if (!ev.let_go.empty() || ev.refused) {
        const auto u = file.u8string();
        Tell(ev, "icons|" + std::string(u.begin(), u.end()), CoopDrawBudget::Kind::map);
    }
    if (iconed.wait) return;
    const int id = iconed.id != 0 ? iconed.id : PictureOf(d, file, CoopDrawBudget::Kind::map);
    const auto [pw, ph] = iconed.id != 0 ? std::pair<int, int>{iconed.w, iconed.h} : SizeOf(file);
    if (id == 0 || pw <= 0 || ph <= 0) {
        if (once(said[si][2])) LOG_INFO(Core, "coop: local co-op: player {}'s minimap: no picture {} (pictures: {} of {})",
                                        seat + 1, file.filename().string(), CoopDrawBudget::The().Used(), CoopDrawBudget::The().Cap());
        return;
    }
    const bool full_mode = seat == 0 ? CoopLocalHudAnchor::P1SidesFullNow() : CoopLocalHudAnchor::P2FullOn();
    const CoopLocalHud::Box pic = CoopLocalMinimap::PictureBox(view, d.width, d.height, static_cast<float>(pw), static_cast<float>(ph),
                                                               full_mode, CoopLocalHudAnchor::P1MapScaleNow());
    if (!(pic.w > 0) || !(pic.h > 0)) return;
    d.draw_image(d.user, id, pic.x, pic.y, pic.x + pic.w, pic.y + pic.h, 0xFFFFFFFFu);
    const auto arrow = CoopLocalMinimap::ArrowOn(pic, *cap, place->pos, place->rot);
    if (!CoopLocalMapMarksDraw::OnMap(d, pic, *cap, seat) && arrow) {
        for (const auto& [k, c] : {std::pair<float, std::uint32_t>{1.35f, CoopLocalMinimap::kArrowRim},
                                   std::pair<float, std::uint32_t>{1.0f, CoopLocalMinimap::kArrowFill}}) {
            const auto p = CoopLocalMinimap::ArrowCorners(*arrow, k);
            d.triangle(d.user, p[0], p[1], p[2], p[3], p[4], p[5], c);
        }
    }
    if (once(said[si][3]))
        LOG_INFO(Core, "coop: local co-op: player {}'s minimap drawn (first time): {} at {:.0f},{:.0f} {:.0f}x{:.0f} ({:.0f} % of its "
                       "full size), arrow {}",
                 seat + 1, file.filename().string(), pic.x, pic.y, pic.w, pic.h, CoopLocalHudAnchor::P1MapScaleNow() * 100.0f,
                 arrow ? fmt::format("at {:.0f},{:.0f}{}", arrow->x, arrow->y, arrow->clamped ? " (held at the edge)" : "")
                       : std::string("not placed"));
}

}  // namespace

void Draw(const HosCoopDraw& d, const CoopDraw::Look& look, std::uint64_t main_base, const CoopLocalHud::ReadFn& read) {
    static const bool guides_on = CoopLocalGuides::On();
    Skip why = Skip::None;
    const auto now = FindWhy(main_base, read, d.width, d.height, why);
    if (now) Tick();   // (rc2r1-minimap-pool: the pool's draw frame and the map reserve, split with her HUD only)
    DrawNotice(d, look, now ? &now->hud : nullptr);
    // (rc2-auto-10, coop_local_place_card.h) The game's place-name card, copied into player 2's view while it is up.
    if (now && look.On()) CoopLocalPlaceCardDraw::Draw(d, look, now->view, main_base, read, [&d](const std::filesystem::path& f) { return Picture(d, f); });
    // (rc2hud-10-b, coop_local_mirror.h) The autosave icon, challenge banner and minigame screens copied into the other half.
    if (now && look.On()) CoopLocalMirrorDraw::Draw(d, look, now->view, now->p1_view, read, [&d](const std::filesystem::path& f) { return Picture(d, f, true); });
    if (!now) {
        // (a player 2 in play whose HUD is not drawn: why, once per reason; nothing said while there is no player 2)
        if (why != Skip::NoStats || CoopLocalGame::HasSeats()) Said(why);
        // (rc2hud-10 review B2: no view for player 2 while split: no prompt can be drawn, so none is hidden)
        if (why == Skip::NoView) CoopLocalDoCommandDraw::Cannot("no part of the picture for player 2");
        else CoopLocalDoCommandDraw::Idle();
        return;
    }
    if (!look.On() || !d.draw_image || !d.text || !d.use_font || d.width <= 0 || d.height <= 0) {
        CoopLocalGuides::WordsState().store(0, std::memory_order_relaxed);   // (rc2ui-hud: nothing could be drawn: hide nothing)
        CoopLocalDoCommandDraw::Cannot("no game look");   // (rc2hud-10 review B2: the same for the action prompt)
        Said(Skip::NoLook);
        return;
    }
    Said(Skip::None, &now->hud);
    // (rc2ui-hud: says to the calc side whether the pack has the guides' words; only once split with player 2 in play,
    // so a normal co-op launch reads and says nothing. Review S4: no text width, no guide can be drawn: hide nothing)
    if (guides_on) {
        GuideWords();
        if (!d.text_width) CoopLocalGuides::WordsState().store(0, std::memory_order_relaxed);
    }
    // (rc2ui-hud2, coop_local_rupee_pop.h) The rupee counters pop up on a change only: drawn below, not here.
    static const bool rupees_pop = CoopLocalRupeePop::On();
    static std::atomic<bool> rupees_said{false};
    if (!rupees_said.exchange(true))   // (rc2ui-hud2 review S3: with the pop-ups the boxes below are not drawn at rest)
        LOG_INFO(Core, "coop: local co-op: rupees (first time): player 2's box at {:.0f},{:.0f} {:.0f}x{:.0f}; player 1's {}",
                 now->low.x, now->low.y, now->low.w, now->low.h,
                 rupees_pop ? std::string("left to the game's own (the module's counters pop up on a change only)")
                 : now->p1_low ? fmt::format("at {:.0f},{:.0f} {:.0f}x{:.0f}", now->p1_low->x, now->p1_low->y, now->p1_low->w, now->p1_low->h)
                               : std::string("not drawn"));
    static const bool buttons = CoopLocalHud::ButtonsOn();
    static const std::optional<std::filesystem::path> dir = CoopHud::Folder();
    CoopLocalHud::Stats fixed = now->stats;
    if (rupees_pop) fixed.rupees = -1;
    if (buttons && CoopLocalItemSlotDraw::OnNow()) fixed.item.clear();   // (rc2hud-5: her slot below, not the round button)
    CoopLocalHud::Layout l = CoopLocalHudAnchor::PlaceIn(now->view, d.width, d.height, now->hud, fixed, buttons,   // (rc2-auto-7)
                                                 CoopLocalHud::ButtonTop(now->hud, static_cast<float>(d.width)), &now->low);
    if (now->p1_low && !rupees_pop) CoopLocalHud::PlaceRupees(*now->p1_low, now->stats.rupees, l);   // (player 1's: the same wallet)
    for (const CoopLocalHud::Piece& p : l.pieces) {
        if (&p == l.pieces.data()) CoopLocalHeartsFxDraw::Under(d, l, now->stats);   // (rc2hud-0: her hearts' effects)
        int id = 0;
        const int a = static_cast<int>(p.art);
        if (a <= static_cast<int>(Art::Heart4)) {
            id = CoopLocalHeartDraw::Heart(d, look.hearts[static_cast<std::size_t>(a)], p, now->stats, [&d](bool ring) {
                return dir ? CoopLocalHeartDraw::Make(d, *dir, ring) : CoopLocalHeartLook::Pictures{CoopLocalHeartLook::Why::NoFolder};
            });   // (rc2-auto-11)
        } else if (dir) {
            id = Picture(d, ArtFile(*dir, p.art, p.icon));
        }
        if (id != 0) d.draw_image(d.user, id, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, p.tint);
        CoopLocalHeartsFxDraw::Over(d, l, p);   // (rc2hud-0: her hearts' rim, low-life ring, "Born" sparkle)
    }
    if (!l.texts.empty()) {
        d.use_font(d.user, look.regular);
        for (const CoopLocalHud::Text& t : l.texts) GameText(d, t.x, t.y, t.px, t.s.c_str());
        d.use_font(d.user, 0);
    }
    // (rc2hud-5, coop_local_item_slot.h) Player 2's item slot as the game's: frame, icon, count, labels, page dots.
    if (buttons && dir)
        CoopLocalItemSlotDraw::Draw(d, look, *now, *dir, [&d](const std::filesystem::path& f, bool optional) { return Picture(d, f, optional); },
                                    [](const std::filesystem::path& f) { return SizeOf(f); });
    // (rc2ui-hud) Player 2's own minimap and control guide in her half; player 1's own guide in his while the game's one
    // guide screen is hidden (coop_local_guides.h, coop_local_minimap.h). Review B1: none of it in a half whose player
    // has a quick swap carousel up (LICHII_COOP_LOCAL_QS_HUD_GATE=0: drawn as before). Review S3: player 1's only when
    // the HUD site can hide the game's (else the two would double up).
    if (dir) {
        const bool p1_qs = CoopLocalGuides::Carousel().Covers(0), p2_qs = CoopLocalGuides::Carousel().Covers(1);
        static std::array<std::atomic<bool>, 2> qs_said{};
        for (const int seat : {0, 1})
            if ((seat == 0 ? p1_qs : p2_qs) && !qs_said[static_cast<std::size_t>(seat)].exchange(true))
                LOG_INFO(Core, "coop: local co-op: guides: player {}'s carousel is up: the module's guide{} kept out of that half "
                               "(first time)", seat + 1, seat == 1 ? " and minimap" : "");
        if (!p2_qs && !CoopLocalP1MapProbe::P2Hidden()) DrawMinimap(d, *dir, now->view, 1);   // (rc2-b022: her own toggle)
        const bool p1_unified = CoopLocalMapMarks::P1UnifiedOn();
        if (p1_unified && now->p1_view && !p1_qs && !CoopLocalMapMarks::P1Hidden().load(std::memory_order_relaxed))
            DrawMinimap(d, *dir, *now->p1_view, 0);
        // (rc2hud-8: small-key / boss-key counter and floor label)
        CoopLocalDungeonHudDraw::Draw(d, look, *now, dir, [&d](const std::filesystem::path& f, bool optional) { return Picture(d, f, optional); });
        // Legacy overlay over native MapMenu_00 only when LICHII_COOP_LOCAL_P1MAP_UNIFIED=0
        if (!p1_unified && now->p1_view) CoopLocalMapMarksDraw::OnP1Map(d, *dir, *now->p1_view);
        if (const auto plan = guides_on ? CoopLocalGuides::TheBoard().Get() : std::nullopt) {
            if (!p2_qs) DrawGuide(d, look, *dir, now->view, plan->p2, 2);
            if (plan->hide_game && now->p1_view && !p1_qs && CoopLocalGuides::HideWorks().load(std::memory_order_relaxed))
                DrawGuide(d, look, *dir, *now->p1_view, plan->p1, 1);
        }
        // (rc2hud-10, coop_local_docommand.h) each player's own action prompt ("A Talk") in their own half
        CoopLocalDoCommandDraw::Draw(d, look, *dir, [&d](const std::filesystem::path& f, bool optional) { return Picture(d, f, optional); },
                                     [&d](float x, float y, float px, const char* s) { GameText(d, x, y, px, s); }, now->view, now->p1_view);
    }
    if (dir)   // (rc2hud-24: her own lens on: her bar's fill drawn again over it, pulsing; LICHII_COOP_LOCAL_LENS_GLOW=0 none)
        for (const CoopLocalHud::Piece& p : CoopLocalLens::GlowPieces(l, CoopLocalLens::TheBoard().GlowNow(), CoopLocalLensGame::NowMs(),
                                                                      CoopLocalLens::TheSwitches().glow_rgb))
            if (const int id = Picture(d, ArtFile(*dir, p.art, p.icon)); id != 0)
                d.draw_image(d.user, id, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, p.tint);
    // (coop_local_fairy_aim.h) The marker over player 2's own Z-target, in its part of the picture only: the game's
    // small down arrow (the HUD pack's target.png). No picture, no target or outside its part: nothing.
    if (dir) {
        bool clamped = false;   // (fix round 2: kept inside its part; at an edge of it when its target is outside it)
        CoopLocalFairyAim::From from;   // (rc2r1-ztarget) what the arrow was put over
        if (const auto mark = CoopLocalFairyAim::MarkNow(1, {now->view.x, now->view.y, now->view.w, now->view.h}, &clamped, &from)) {
            static std::atomic<int> said{0};   // 1: drawn, 2: no picture
            static std::atomic<unsigned> drawn{0}, at_edge{0};
            const int id = Picture(d, *dir / "target.png");
            // (rc2r1-ztarget, B101, coop_local_mark_point.h) the first 20 targets: over what her arrow is, and its tip
            static std::atomic<std::uint64_t> last_target{0};
            static std::atomic<int> targets_said{0};
            if (CoopLocalMarkPoint::TheSwitches().log && from.id != 0 && last_target.exchange(from.id) != from.id &&
                targets_said.fetch_add(1) < 20)
                LOG_INFO(Core, "coop: local co-op: fairy: the marker over player 2's Z-target 0x{:x}: {}, its tip at {:.0f},{:.0f} "
                               "({:.0f} px, her part {:.0f},{:.0f} {:.0f}x{:.0f}{}) (LICHII_COOP_LOCAL_FAIRY_MARK_POINT=0: the old height)",
                         from.id,
                         from.anchor.game ? fmt::format("over the game's own lock-on point, {:.2f} m over its feet, the tip {:.2f} m over that",
                                                        from.anchor.over_feet, from.anchor.height)
                                          : fmt::format("the old height, {:.2f} m over its feet ({})", from.anchor.height,
                                                        CoopLocalMarkPoint::WhyText(from.anchor.why)),
                         (mark->x0 + mark->x1) * 0.5f, mark->y0 + (mark->y1 - mark->y0) * CoopLocalFairyAim::kTipY,
                         mark->x1 - mark->x0, now->view.x, now->view.y, now->view.w, now->view.h,
                         clamped ? ", at an edge of its part" : "");
            if (id != 0) d.draw_image(d.user, id, mark->x0, mark->y0, mark->x1, mark->y1, mark->tint);
            if (const int state = id != 0 ? 1 : 2; said.exchange(state) != state)
                LOG_INFO(Core, "coop: local co-op: fairy: the marker over player 2's Z-target {}",
                         id != 0 ? fmt::format("is drawn in its part (first at {:.0f},{:.0f}, {:.0f} px, its part {:.0f},{:.0f} "
                                               "{:.0f}x{:.0f}{})",
                                               mark->x0, mark->y0, mark->x1 - mark->x0, now->view.x, now->view.y,
                                               now->view.w, now->view.h, clamped ? ", at an edge of its part" : "")
                                 : std::string("has no picture (the HUD pack has no target.png: make the HUD pack again)"));
            if (id != 0) {
                const unsigned n = drawn.fetch_add(1) + 1, e = at_edge.fetch_add(clamped ? 1 : 0) + (clamped ? 1 : 0);
                if (n % 120 == 0)   // (for tools/flight-check.sh marker-free: was it ever over its target, not at an edge)
                    LOG_INFO(Core, "coop: local co-op: fairy: the marker over player 2's Z-target: {} frames drawn, {} of them "
                                   "at an edge of its part, now at {:.0f},{:.0f}", n, e, mark->x0, mark->y0);
            }
        }
        // Parallel AttentionSystem pre-lock hover arrow (Idle/SwitchWindow) or next-target switch arrow (Locked with >= 2).
        if (const auto preview = CoopLocalFairyAim::PreviewMarkNow(1, {now->view.x, now->view.y, now->view.w, now->view.h})) {
            if (const int id = Picture(d, *dir / "target.png"); id != 0)
                d.draw_image(d.user, id, preview->x0, preview->y0, preview->x1, preview->y1, preview->tint);
        }
    }
    // (rc2ui-hud2) Player 2's d-pad row under her hearts and the rupee pop-ups (coop_local_hud2_draw.h).
    CoopLocalHud2Draw::Draw(d, look, *now, dir, [&d](const std::filesystem::path& f, bool optional) { return Picture(d, f, optional); });
    // (rc2hud-4) Player 2's Stone of Agony indicator under her d-pad row (coop_local_agony_draw.h).
    CoopLocalAgonyDraw::Draw(d, *now, dir, [&d](const std::filesystem::path& f, bool optional) { return Picture(d, f, optional); });
    // (rc2hud-1) Player 1's d-pad row in his half, the same builder as hers (coop_local_p1_dpad_draw.h).
    if (dir) CoopLocalP1DpadDraw::Draw(d, *now, *dir, [&d](const std::filesystem::path& f, bool optional) { return Picture(d, f, optional); });
    // (rc2-b023) Legacy overlay over native dungeon minimap only when LICHII_COOP_LOCAL_P1MAP_UNIFIED=0.
    if (dir && now->p1_view && !CoopLocalMapMarks::P1UnifiedOn()) CoopLocalDungeonMapDraw::OnP1Map(d, *dir, *now->p1_view);
}

}  // namespace CoopLocalHudDraw

// (rc2r1-minimap-pool) Hookshot hands its forget_image once; an older Hookshot never calls this, and then no picture is
// ever let go (as RC2.1). Only the split HUD's pool uses it (coop_picture_pool.h). The parameter is spelled out
// (= CoopPicturePool::ForgetFn): the typedefs hos_coop_forget_image_fn / hos_coop_draw_forget_fn are in the renderer's
// gpu/vk/hos_coop_draw.h only (v3.1 stack step 31); the module's hos_coop_draw.h stays the bridge patch 0001's copy
// (tests/hookshot/module_test.cpp checks that). The same ABI: void(void (*)(int)).
#if defined(_WIN32)
#define COOP_PICTURE_POOL_EXPORT extern "C" __declspec(dllexport)
#else
#define COOP_PICTURE_POOL_EXPORT extern "C" __attribute__((visibility("default")))
#endif
COOP_PICTURE_POOL_EXPORT void hos_coop_draw_forget(void (*forget)(int)) {
    const bool had = CoopPicturePool::Forget().exchange(forget, std::memory_order_acq_rel) != nullptr;
    if (!had && forget != nullptr)
        LOG_INFO(Core, "coop: pictures: Hookshot can let go of pictures (forget_image); the split HUD lets go of ones not drawn "
                       "for a while when room is needed{}",
                 CoopPicturePool::TheSwitches().forget ? "" : " (switched off: LICHII_COOP_LOCAL_PICTURE_FORGET=0)");
}
