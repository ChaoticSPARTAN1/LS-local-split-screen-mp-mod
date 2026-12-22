// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: each player's own action button prompt drawn in their own half (lichii/hook/coop_local_docommand.h).
// Hookshot's draw thread, called from player 2's HUD draw (coop_local_hud_draw.cpp). Credit: ChaoticSPARTAN1.
// Stream rc2hud-10.
#pragma once

#include <array>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>

#include "common/logging.h"
#include "coop_draw.h"
#include "coop_hud_places.h"
#include "coop_local_docommand.h"
#include "coop_local_guide_sets.h"
#include "coop_local_guides.h"
#include "coop_local_hud.h"
#include "coop_local_item_slot.h"
#include "coop_local_prompt_live.h"
#include "hos_coop_draw.h"

namespace CoopLocalDoCommandDraw {

// The pack's words (docommand.json: DoCommand_00 label -> the game's word), read once. Empty: none.
inline const CoopHudPlaces::Places& Words(const std::filesystem::path& dir) {
    static const CoopHudPlaces::Places words = [&dir] {
        std::ifstream in(dir / CoopLocalDoCommand::kWordsFile, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto parsed = CoopHudPlaces::Parse(text);
        if (!parsed || parsed->empty()) {
            LOG_INFO(Core, "coop: local co-op: action prompts: the HUD pack has no {} (make the HUD pack again): the game's "
                           "prompt is left as it is (player 1's half) and player 2 has none", CoopLocalDoCommand::kWordsFile);
            return CoopHudPlaces::Places{};
        }
        LOG_INFO(Core, "coop: local co-op: action prompts: {} words from the HUD pack's {}", parsed->size(),
                 CoopLocalDoCommand::kWordsFile);
        return std::move(*parsed);
    }();
    return words;
}

using PictureFn = std::function<int(const std::filesystem::path&, bool optional)>;
using TextFn = std::function<void(float x, float y, float px, const char* s)>;

// The HUD draw's early ways out (coop_local_hud_draw.cpp; review 1, B2). Each tells the calc side, which hides the
// game's prompt only on a fresh yes (CoopLocalDoCommand::Art):
//  - Cannot: this frame the HUD draw cannot get to the prompts while the views are split (no game look, no view for
//    player 2). Nothing is hidden.
//  - Idle: no prompt is due this frame (the picture is whole, no player 2). A yes said before stays a yes, so the
//    first split frame after an event still hides; it never makes a yes.
//  - No pack folder: the HUD draw skips its pack block for the whole run (its folder is looked up once), so Ready
//    below is never called and no yes is ever said: "not looked yet", which hides nothing. No call is needed for it.
// (the log: each change to "cannot", kSaidMost times at most for all reasons together)
inline constexpr int kSaidMost = 12;
inline bool SayMore() {
    static std::atomic<int> said{0};
    return said.fetch_add(1, std::memory_order_relaxed) < kSaidMost;
}
inline void Cannot(const char* why) {
    static const bool on = CoopLocalDoCommand::On();
    if (!on) return;
    const int was = CoopLocalDoCommand::TheArt().State();
    CoopLocalDoCommand::TheArt().Say(false);
    if (was != CoopLocalDoCommand::Art::kNone && SayMore())
        LOG_INFO(Core, "coop: local co-op: action prompts: the module cannot draw a prompt ({}): the game's prompt is left "
                       "as it is (player 1's half)", why);
}
inline void Idle() { CoopLocalDoCommand::TheArt().Keep(); }

// Tells the calc side whether a prompt can be drawn now (the pack's bar, button and A letter pictures, its words, the
// font's widths; `p1_view`: player 1 has a view, so his can be drawn too). Not: nothing is hidden (fail-open). Called
// each frame the HUD draw gets to the prompts.
inline bool Ready(const HosCoopDraw& d, const std::filesystem::path& dir, const PictureFn& picture, bool p1_view = true) {
    static const bool on = CoopLocalDoCommand::On();
    if (!on) return false;
    const bool ok = d.text_width != nullptr && d.draw_image != nullptr && !Words(dir).empty() &&
                    picture(dir / CoopLocalDoCommand::kBarFile, false) != 0 &&
                    picture(dir / CoopLocalDoCommand::kButtonFile, false) != 0 && picture(dir / "key-a.png", false) != 0;
    if (ok) {   // (review S2: which commands the pack has a word for, once; before the yes, so the plan never sees a yes without it)
        static const bool mask_set = [&dir] {
            const auto& words = Words(dir);
            CoopLocalDoCommand::WordMask().store(CoopLocalDoCommand::MaskOf([&words](const char* label) {
                const auto it = words.find(std::string_view(label));
                return it != words.end() && !it->second.empty();
            }), std::memory_order_relaxed);
            return true;
        }();
        (void)mask_set;
    }
    const int was = CoopLocalDoCommand::TheArt().State();
    CoopLocalDoCommand::TheArt().Say(ok, p1_view);
    if (!ok && was != CoopLocalDoCommand::Art::kNone && SayMore())
        LOG_INFO(Core, "coop: local co-op: action prompts: no prompt art ({}, {}, key-a.png) or words in the HUD pack: "
                       "the game's prompt is left as it is", CoopLocalDoCommand::kBarFile, CoopLocalDoCommand::kButtonFile);
    if (ok && !p1_view && was != CoopLocalDoCommand::Art::kP2Only && SayMore())
        LOG_INFO(Core, "coop: local co-op: action prompts: no view for player 1: his prompt stays the game's own, player 2's "
                       "is drawn in her half");
    return ok;
}

// Served button font (cache/prompts/External.bfotf.zs) so the action button and faint cross icons follow the active
// controller face and layout preset instead of static Switch letter PNGs.
inline std::optional<std::pair<int, CoopLocalItemSlot::Scale>> KeysFontNow(const HosCoopDraw& d) {
    static const bool on = CoopLocalGuideSets::GlyphsOn();
    if (!on || d.use_font == nullptr) return std::nullopt;
    static CoopLocalItemSlot::KeysFont<HosCoopDraw> served(CoopLocalItemSlot::ServedFontPath());
    return served.Get(d, nullptr);
}

// One player's prompt at the game's place in `view`. `player` 1 or 2 (said once each).
inline void DrawOne(const HosCoopDraw& d, const CoopDraw::Look& look, const std::filesystem::path& dir,
                    const PictureFn& picture, const TextFn& text, const CoopLocalHud::Box& view, int command, int player) {
    using namespace CoopLocalDoCommand;
    const char* label = LabelOf(command);
    if (label == nullptr) return;
    const auto& words = Words(dir);
    const auto it = words.find(std::string_view(label));
    if (it == words.end() || it->second.empty()) {
        static std::array<std::atomic<bool>, kCount> said{};
        if (!said[static_cast<std::size_t>(command)].exchange(true))
            LOG_INFO(Core, "coop: local co-op: action prompts: no word for {} ('{}') in the game's text: not drawn (the game "
                           "shows none either)", NameOfCommand(command), label);
        return;
    }
    d.use_font(d.user, look.regular);
    const auto width = [&d](const std::string& s, float px) { return d.text_width(d.user, px, s.c_str()); };
    const auto laid = Lay(view, d.width, d.height, it->second, width);
    if (!laid) {
        d.use_font(d.user, 0);
        return;
    }
    const int bar = picture(dir / kBarFile, false), button = picture(dir / kButtonFile, false);
    const auto put = [&d](int id, const CoopLocalHud::Box& b, std::uint32_t tint) {
        if (id != 0) d.draw_image(d.user, id, b.x, b.y, b.x + b.w, b.y + b.h, tint);
    };
    const int seat = player >= 1 && player <= 2 ? player - 1 : 0;
    const auto keys_font = KeysFontNow(d);
    const auto draw_key_glyph = [&](std::string_view name, const CoopLocalHud::Box& b, std::uint32_t tint) -> bool {
        if (!keys_font) return false;
        CoopLocalItemSlot::Cap c;
        c.x = b.x + b.w * 0.5f, c.y = b.y + b.h * 0.5f;
        c.em = b.w / 0.62f;   // (served button glyphs sit ~0.62 em tall inside their em square)
        c.glyph = CoopLocalPromptLive::Glyph(seat, name);
        return CoopLocalItemSlot::DrawGlyph(d, keys_font, c, tint);
    };
    static const bool faint_on = FaintOn();
    if (faint_on) {
        for (const auto& [k, at] : laid->faint) {
            const char name[2] = {k, '\0'};
            if (!draw_key_glyph(std::string_view(name, 1), at, kFaintTint))
                put(picture(dir / FaintFile(k), true), at, kFaintTint);
        }
    }
    put(bar, laid->bar, kBarTint);
    put(button, laid->rim, kRimTint);
    if (!draw_key_glyph("A", laid->face, kFaceTint)) {
        put(button, laid->face, kFaceTint);
        put(picture(dir / "key-a.png", false), laid->key, kKeyTint);
    }
    d.use_font(d.user, look.regular);
    text(laid->text_x, laid->text_y, laid->text_px, laid->word.c_str());
    d.use_font(d.user, 0);
    static std::array<std::atomic<bool>, 2> said{};
    if (player >= 1 && player <= 2 && !said[static_cast<std::size_t>(player - 1)].exchange(true))
        LOG_INFO(Core, "coop: local co-op: action prompts: player {}'s own prompt drawn in its half (first time): '{}' "
                       "({}, keys: {}), button at {:.0f},{:.0f}, bar {:.0f},{:.0f} {:.0f}x{:.0f}",
                 player, laid->word, NameOfCommand(command), keys_font ? "served button glyphs" : "pack key pictures",
                 laid->face.x + laid->face.w * 0.5f, laid->face.y + laid->face.h * 0.5f, laid->bar.x, laid->bar.y,
                 laid->bar.w, laid->bar.h);
}

// Both halves: player 2's always (her own prompt), player 1's only while the game's screen is hidden and the HUD site
// can hide it (as rc2ui-hud's guides: never two prompts in his half). Not in a half with a quick swap carousel up.
inline void Draw(const HosCoopDraw& d, const CoopDraw::Look& look, const std::filesystem::path& dir,
                 const PictureFn& picture, const TextFn& text, const CoopLocalHud::Box& p2_view,
                 const std::optional<CoopLocalHud::Box>& p1_view) {
    if (!Ready(d, dir, picture, p1_view.has_value())) return;
    const auto plan = CoopLocalDoCommand::TheBoard().Get();
    if (!plan) return;
    const bool p1_qs = CoopLocalGuides::Carousel().Covers(0), p2_qs = CoopLocalGuides::Carousel().Covers(1);
    if (plan->p2 > 0 && !p2_qs) DrawOne(d, look, dir, picture, text, p2_view, plan->p2, 2);
    if (plan->hide_game && plan->p1 > 0 && p1_view && !p1_qs && CoopLocalGuides::HideWorks().load(std::memory_order_relaxed))
        DrawOne(d, look, dir, picture, text, *p1_view, plan->p1, 1);
}

}  // namespace CoopLocalDoCommandDraw
