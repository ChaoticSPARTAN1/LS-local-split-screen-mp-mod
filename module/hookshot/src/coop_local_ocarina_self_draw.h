// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the staff, notes and prompt of a local Saria's own Ocarina, drawn over the picture in her half with
// the game's own art from the HUD pack (coop_hud/ocarina/, tools/puppet_pack/hud_ocarina.py) and the game's font.
// The places are lichii/hook/coop_local_ocarina_staff.h; the session is coop_local_ocarina_self.h.
// Hookshot's draw thread, after player 2's HUD. Credit: ChaoticSPARTAN1.
// Nothing while no Ocarina of hers is out, the views are not split, or LICHII_COOP_LOCAL_OCARINA_SELF_STAFF=0. A
// picture the pack does not have gets a plain look (a dark panel, a plain strip, a letter in a disc), said once in the log.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

#include "common/logging.h"
#include "coop_draw.h"
#include "coop_draw_budget.h"
#include "coop_hud.h"
#include "coop_local_guide_sets.h"
#include "coop_local_guides.h"
#include "coop_local_hud_draw.h"
#include "coop_local_item_slot.h"
#include "coop_local_ocarina_self.h"
#include "coop_local_ocarina_staff.h"
#include "coop_local_prompt_live.h"
#include "coop_png.h"
#include "hos_coop_draw.h"

namespace CoopLocalOcarinaSelfDraw {

inline std::optional<std::pair<int, CoopLocalItemSlot::Scale>> KeysFontNow(const HosCoopDraw& d) {
    static const bool on = CoopLocalGuideSets::GlyphsOn();
    if (!on || d.use_font == nullptr) return std::nullopt;
    static CoopLocalItemSlot::KeysFont<HosCoopDraw> served(CoopLocalItemSlot::ServedFontPath());
    return served.Get(d, nullptr);
}

// The pack's pictures, made once each on the draw thread: an id, 0 for one that is missing or had no room.
// (the d-pad key's file is the one of the button that opens it, a switch read once)
inline int Picture(const HosCoopDraw& d, CoopLocalOcarinaStaff::Art art) {
    static const std::uint64_t open = CoopLocalOcarinaSelf::The().Switch().open;
    static std::array<int, static_cast<std::size_t>(CoopLocalOcarinaStaff::Art::Count)> ids{};
    static std::array<bool, static_cast<std::size_t>(CoopLocalOcarinaStaff::Art::Count)> tried{};
    static const std::optional<std::filesystem::path> dir = CoopHud::Folder();
    const auto i = static_cast<std::size_t>(art);
    if (i >= ids.size()) return 0;
    if (tried[i]) return ids[i];
    tried[i] = true;
    if (!dir || !d.image) return 0;
    const std::filesystem::path file = *dir / CoopLocalOcarinaStaff::ArtFile(art, open);
    const auto img = CoopPng::Load(file);
    if (img) ids[i] = CoopDrawBudget::Make(d, img->width, img->height, img->rgba.data(), true);
    if (ids[i] == 0)
        LOG_INFO(Core, "coop: local co-op: ocarina self: no picture '{}' ({}): a plain look for it; pictures {} of {}",
                 CoopLocalOcarinaStaff::ArtFile(art, open), img ? "no room left for an optional picture" : "not in the HUD pack: make it with tools/puppet_pack/hud_ocarina.py",
                 CoopDrawBudget::The().Used(), CoopDrawBudget::The().Cap());
    return ids[i];
}

inline void Draw(const HosCoopDraw& d, const CoopDraw::Look& look, std::uint64_t main_base, const CoopLocalHud::ReadFn& read) {
    namespace staff = CoopLocalOcarinaStaff;
    static const bool on = CoopLocalOcarinaSelf::The().Switch().on && CoopLocalOcarinaSelf::The().Switch().staff;
    if (!on || d.width <= 0 || d.height <= 0) return;
    const CoopLocalOcarinaSelf::Staff now = CoopLocalOcarinaSelf::The().StaffNow(1);   // (player 2: the one view this HUD knows)
    static std::atomic<int> said{0};   // 1: drawn, 2: not drawn
    if (!now.open) {
        said.store(0, std::memory_order_relaxed);
        return;
    }
    // (her part of the picture: the same source as her HUD's; nothing while the picture is whole or her HUD is off)
    const auto view = CoopLocalHudDraw::Find(main_base, read, d.width, d.height);
    if (!view || !d.rect || !d.text) {
        if (said.exchange(2) != 2)
            LOG_INFO(Core, "coop: local co-op: ocarina self: staff not drawn: {}",
                     view ? "this Hookshot's overlay has no rect or text call" : "no part of the picture for player 2's HUD now");
        return;
    }
    const bool game_font = look.On() && d.use_font != nullptr;
    if (game_font) d.use_font(d.user, look.regular);
    const staff::Layout l = staff::Place({view->view.x, view->view.y, view->view.w, view->view.h}, d.width, d.height, now,
                                         d.text_width ? staff::Measure([&d](float px, const std::string& s) {
                                             return d.text_width(d.user, px, s.c_str());
                                         }) : staff::Measure{});
    if (l.bar) {
        // (the game's own strip picture, CtrlGuideBG_00, drawn dark as the game's layout tints it; a plain strip without it)
        const int strip = d.draw_image ? Picture(d, staff::Art::Bar) : 0;
        if (strip != 0)
            d.draw_image(d.user, strip, l.bar->x, l.bar->y, l.bar->x + l.bar->w, l.bar->y + l.bar->h, staff::kBarTint);
        else
            d.rect(d.user, l.bar->x, l.bar->y, l.bar->x + l.bar->w, l.bar->y + l.bar->h, CoopDraw::Rgba(0, 0, 0, 150), l.bar->h * 0.2f);
    }
    const auto keys_font = KeysFontNow(d);
    static const std::uint64_t open = CoopLocalOcarinaSelf::The().Switch().open;
    for (const staff::Piece& p : l.pieces) {
        const char* glyph_name = staff::ArtGlyphName(p.art, open);
        if (keys_font && glyph_name[0] != '\0') {
            const std::string g8 = CoopLocalPromptLive::Glyph(1, glyph_name);
            if (!g8.empty()) {
                const bool on_bar = l.bar && (p.at.y + p.at.h * 0.5f) >= l.bar->y;
                const float cx = p.at.x + p.at.w * 0.5f, cy = p.at.y + p.at.h * 0.5f;
                // On the parchment staff: a bright cream inner fill behind a dark charcoal glyph so the cutout letter
                // matches the game's dark-disc / cream-letter note style; on the dark prompt strip: cream directly.
                if (!on_bar) {
                    if (p.art == staff::Art::KeyL || p.art == staff::Art::KeyR) {
                        const float bw = p.at.w * 0.62f, bh = p.at.h * 0.46f;
                        d.rect(d.user, cx - bw * 0.5f, cy - bh * 0.5f, cx + bw * 0.5f, cy + bh * 0.5f,
                               CoopDraw::Rgba(240, 236, 224, 255), bh * 0.25f);
                    } else if (d.circle) {
                        d.circle(d.user, cx, cy, p.at.w * 0.34f, CoopDraw::Rgba(240, 236, 224, 255), 0.0f);
                    }
                }
                CoopLocalItemSlot::Cap c;
                c.x = cx, c.y = cy;
                c.em = p.at.h / 0.62f;
                c.glyph = g8;
                const std::uint32_t col = on_bar ? CoopLocalItemSlot::kCapFill : CoopDraw::Rgba(38, 34, 30, 255);
                if (CoopLocalItemSlot::DrawGlyph(d, keys_font, c, col)) continue;
            }
        }
        const int id = d.draw_image ? Picture(d, p.art) : 0;
        if (id != 0) {
            d.draw_image(d.user, id, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, p.tint);
        } else if (p.art == staff::Art::Staff) {
            d.rect(d.user, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, CoopDraw::Rgba(24, 20, 14, 170), p.at.h * 0.06f);
        } else if (p.art != staff::Art::Shadow) {
            const float r = p.at.w * 0.5f, px = p.at.h * 0.62f;
            const char* letter = staff::ArtLetter(p.art);
            if (game_font) d.use_font(d.user, look.regular);
            if (d.circle) d.circle(d.user, p.at.x + r, p.at.y + r, r, CoopDraw::Rgba(245, 245, 245, 255), 0.0f);
            const float w = d.text_width ? d.text_width(d.user, px, letter) : px * 0.5f;
            d.text(d.user, p.at.x + r - w * 0.5f, p.at.y + r - px * 0.5f, px, CoopDraw::Rgba(20, 20, 20, 255), letter);
        }
    }
    if (game_font) d.use_font(d.user, look.regular);
    for (const staff::Text& t : l.texts) {
        // (the game's HUD text: the fill over a drop shadow, as coop_local_hud_draw.cpp GameText)
        const float o = std::max(1.0f, t.px / 16.0f);
        d.text(d.user, t.x + o, t.y + o * 1.3f, t.px, CoopDraw::Rgba(0, 0, 0, 150), t.s.c_str());
        d.text(d.user, t.x, t.y, t.px, CoopDraw::Rgba(255, 255, 255, 255), t.s.c_str());
    }
    if (game_font) d.use_font(d.user, 0);
    if (said.exchange(1) != 1)
        LOG_INFO(Core, "coop: local co-op: ocarina self: staff drawn in player 2's half: screen {:.0f},{:.0f} {:.0f}x{:.0f} in her part "
                       "{:.0f},{:.0f} {:.0f}x{:.0f}, {} notes, prompt {}, the game's font {}; pictures {} of {}",
                 l.screen.x, l.screen.y, l.screen.w, l.screen.h, view->view.x, view->view.y, view->view.w, view->view.h,
                 now.count, l.bar ? "shown" : "not yet", game_font ? "on" : "off", CoopDrawBudget::The().Used(),
                 CoopDrawBudget::The().Cap());
}

}  // namespace CoopLocalOcarinaSelfDraw
