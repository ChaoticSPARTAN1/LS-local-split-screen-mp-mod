// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-5): player 2's item slot as the game's own (lichii/hook/coop_local_item_slot.h), drawn with
// her HUD (coop_local_hud_draw.cpp, the draw thread, inside hos_coop_draw2). Credit: ChaoticSPARTAN1.
// Only included by coop_local_hud_draw.cpp (after its own includes: the log, CoopDraw and the HUD pack).
// The HUD pack's slot-shadow.png, slot-bg.png, slot-deco.png (tools/puppet_pack/hud.py: the game's SelectItemBaseGlow_00,
// SelectItemBase_00, SelectItemBase_01) and icons/<item>.png; without the frame pictures a plain dark frame is drawn.
// Not drawn while her quick swap carousel is up (rc2ui-hud2's gate, coop_local_hud2_gate.h): the game blurs its own slot
// under a carousel, so nothing sharp sits over hers.
// The labels: the game's button glyphs from the served font (CoopLocalItemSlot::KeysFont, DrawGlyph); the drawn key cap
// (DrawCap) only when that font cannot be had, said in the log with the reason (each change, 20 lines at most).
#pragma once

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "coop_draw_budget.h"   // (rc2r1-itemslot: the probe of an icon the budget refused)
#include "coop_local_hud.h"
#include "coop_local_hud2_gate.h"
#include "coop_local_hud_draw.h"
#include "coop_local_item_slot.h"
#include "coop_local_prompt_live.h"
#include "coop_local_slot_same.h"   // (rc2r1-itemslot, B099)

namespace CoopLocalItemSlotDraw {

// (a picture of the HUD pack, and its size once loaded)
using PictureFn = std::function<int(const std::filesystem::path&, bool optional)>;
using SizeFn = std::function<std::pair<int, int>(const std::filesystem::path&)>;

// The switch, read once.
inline bool OnNow() {
    static const bool on = CoopLocalItemSlot::On();
    return on;
}

// The count's letters: the fill over a solid dark rim (the game's count has a thick dark edge, unlike the soft rim of
// the HUD's other text), every alpha times `alpha`.
inline void RimmedText(const HosCoopDraw& d, float x, float y, float px, std::uint32_t fill, float alpha, const char* s) {
    const auto a = [alpha](std::uint32_t v) {
        return static_cast<std::uint32_t>(static_cast<float>(v) * std::clamp(alpha, 0.0f, 1.0f) + 0.5f);
    };
    const float o = std::max(1.0f, px / 14.0f);
    static constexpr float kAround[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-0.7f, -0.7f}, {0.7f, -0.7f}, {-0.7f, 0.7f}, {0.7f, 0.7f}};
    for (const auto& k : kAround) d.text(d.user, x + k[0] * o, y + k[1] * o, px, CoopDraw::Rgba(8, 6, 4, a(230)), s);
    d.text(d.user, x, y, px, (fill & 0x00FFFFFFu) | (a((fill >> 24) & 0xFFu) << 24), s);
}

// The fallback key cap (no served button font): the cap, then its word centred in it.
inline void DrawCap(const HosCoopDraw& d, const CoopDraw::Look& look, const CoopLocalItemSlot::Cap& c, float u) {
    const float px = c.letters / std::max(0.2f, look.regular_metrics.cap);
    d.use_font(d.user, look.medium != 0 ? look.medium : look.regular);
    const float tw = d.text_width ? d.text_width(d.user, px, c.word.c_str()) : px * 0.6f * static_cast<float>(c.word.size());
    const CoopLocalHud::Box b = CoopLocalItemSlot::CapBox(c, tw, u);
    if (d.rect) d.rect(d.user, b.x, b.y, b.x + b.w, b.y + b.h, CoopLocalItemSlot::kCapFill, CoopLocalItemSlot::kCapRound * u);
    d.text(d.user, c.x - tw * 0.5f, CoopDraw::MidTop(look.regular_metrics, px, c.y), px, CoopLocalItemSlot::kCapText, c.word.c_str());
    d.use_font(d.user, 0);
}

// Her slot. Returns whether it drew (false: the old round button is wanted, LICHII_COOP_LOCAL_P2_SLOT=0).
inline bool Draw(const HosCoopDraw& d, const CoopDraw::Look& look, const CoopLocalHudDraw::Now& now,
                 const std::filesystem::path& dir, const PictureFn& picture, const SizeFn& size_of) {
    using namespace CoopLocalItemSlot;
    if (!OnNow()) return false;
    static const Keys keys = KeysFrom();
    static const bool low = LowFrom();
    static const bool count_on = CountFrom();
    static const bool glyphs = GlyphsFrom();
    State s;
    s.icon = now.stats.item;
    // (rc2r1-itemslot, coop_local_slot_same.h, B099) a worn piece (mask, lens, boots) or an unknown value on the item
    // button: the frame alone, as the game's own slot in player 1's half (LICHII_COOP_LOCAL_P2_SLOT_SAME=0: as RC2.1)
    if (CoopLocalSlotSame::FrameOnlyNow(s.icon)) s.icon.clear(), s.frame_only = true;
    s.b = now.stats.b;
    s.keys = keys, s.low = low, s.count_on = count_on;
    if (const auto c = TheBoard().Get(s.icon)) s.count = *c;
    const std::filesystem::path icon_file = dir / "icons" / (s.icon + ".png");
    int icon = 0;
    float icon_px = 0;
    if (!s.icon.empty()) {
        icon = picture(icon_file, false);
        icon_px = static_cast<float>(size_of(icon_file).first);
        if (!icon && s.icon.rfind("Item_Bottle_", 0) == 0) {
            // Older local HUD packs may have only the empty bottle.
            const auto generic = dir / "icons" / "Item_Bottle.png";
            icon = picture(generic, false);
            icon_px = static_cast<float>(size_of(generic).first);
        }
        // (rc2r1-itemslot probe, B109b: her slot's frame with no icon) an icon that could not be made, once per icon
        static const bool probe = CoopLocalSlotSame::ProbeOn();
        static std::set<std::string> not_made;
        if (icon == 0 && probe && static_cast<int>(not_made.size()) < CoopLocalSlotSame::kMostIcons && not_made.insert(s.icon).second)
            LOG_INFO(Core, "coop: {}", CoopLocalSlotSame::IconNotMade(s.icon, static_cast<int>(icon_px), CoopDrawBudget::The().Used(),
                                                                      CoopDrawBudget::The().Cap(), CoopDrawBudget::The().Refused()));
    }
    // (rc2-auto-7 merge) At full size `now.hud` keeps to her view's left and runs off the window: the slot goes in the box
    // at her view's right (P2HudRight; HudBox, which is `now.hud`, when not full or stacked)
    const CoopLocalHud::Box box = CoopLocalHudAnchor::P2HudRight(now.view, static_cast<float>(d.width), static_cast<float>(d.height),
                                                                  CoopLocalHudAnchor::P2FullOn());
    const auto slot = Place(box, s, icon_px);
    // (0: no slot, 1: drawn, 2: under her carousel, 3: drawn as the frame alone (rc2r1-itemslot); said when it changes, 20 at
    // most)
    static std::atomic<int> said{-1};
    static std::atomic<int> times{0};
    const bool free = CoopLocalHud2Gate::FreeNow(1);
    const int state = !slot ? 0 : !free ? 2 : s.frame_only ? 3 : 1;
    if (said.exchange(state) != state && times.fetch_add(1) < 20) {
        if (state == 3)
            LOG_INFO(Core, "coop: local co-op: player 2's item slot drawn as the frame alone (the game's look for '{}' on the item "
                           "button: no icon, no count) at {:.0f},{:.0f} {:.0f}x{:.0f}",
                     CoopLocalSlotSame::TheBoard().Get().value_or(CoopLocalSlotSame::Look{}).name, slot->frame.x, slot->frame.y,
                     slot->frame.w, slot->frame.h);
        else if (state == 1)
            LOG_INFO(Core, "coop: local co-op: player 2's item slot drawn (the game's look): {} at {:.0f},{:.0f} {:.0f}x{:.0f}, "
                           "icon {} px, count {}{}, labels {}{}",
                     s.icon, slot->frame.x, slot->frame.y, slot->frame.w, slot->frame.h, icon_px,
                     s.count.n >= 0 ? std::to_string(s.count.n) : std::string("none"),
                     s.count.max > 0 ? " of " + std::to_string(s.count.max) : std::string(),
                     keys == Keys::none ? "none" : glyphs ? "the game's glyphs" : keys == Keys::nx ? "caps R/ZR" : "caps RB/RT",
                     s.b == CoopLocalHud::BLook::dim ? ", dimmed (her Link cannot use it now)" : "");
        else if (state == 2)
            LOG_INFO(Core, "coop: local co-op: player 2's carousel is up: her item slot kept out of her half");
        else
            LOG_INFO(Core, "coop: local co-op: player 2's item slot not shown ({})",
                     s.icon.empty() ? "no item assigned" : s.b == CoopLocalHud::BLook::hidden ? "her event: the game's HUD is away" : "no HUD box");
    }
    if (!slot || !free) return true;
    const float u = box.h / kHudH;
    // The labels' font: the game's served button font (looked at again every KeysFont::kRecheck draws), or none.
    std::optional<std::pair<int, Scale>> keys_font;
    std::string keys_why = "LICHII_COOP_LOCAL_P2_SLOT_GLYPHS=0";
    if (glyphs && (slot->short_cut || slot->assign)) {
        static KeysFont<HosCoopDraw> served(ServedFontPath());
        keys_font = served.Get(d, &keys_why);
    }
    const auto label = [&](const Cap& c, std::string_view key_name) {
        Cap live = c;
        if (keys_font) {
            const std::string g = CoopLocalPromptLive::Glyph(1, key_name);
            if (!g.empty()) live.glyph = g;
        }
        if (!DrawGlyph(d, keys_font, live, kCapFill)) DrawCap(d, look, c, u);
    };
    if (slot->short_cut || slot->assign) {
        // (said when the way changes: 1 the game's glyphs, 2 the fallback caps; 20 lines at most)
        static std::atomic<int> keys_said{0};
        static std::atomic<int> keys_times{0};
        const int how = keys_font ? 1 : 2;
        if (keys_said.exchange(how) != how && keys_times.fetch_add(1) < 20) {
            if (how == 1)
                LOG_INFO(Core, "coop: local co-op: player 2's item slot labels: the game's button glyphs ({})", keys_why);
            else
                LOG_INFO(Core, "coop: local co-op: player 2's item slot labels: drawn key caps {} instead of the game's button "
                               "glyphs ({})",
                         keys == Keys::nx ? "R/ZR" : "RB/RT", keys_why);
        }
    }
    if (d.rect)
        for (const Dot& o : slot->dots) d.rect(d.user, o.at.x, o.at.y, o.at.x + o.at.w, o.at.y + o.at.h, o.rgba, 0.0f);
    if (slot->short_cut) label(*slot->short_cut, "R");
    // The frame: the game's three pictures; without them a plain dark square (said once).
    bool framed = false;
    for (const Pic& p : slot->pics) {
        if (p.art == Art::icon) continue;
        const char* f = p.art == Art::shadow ? "slot-shadow.png" : p.art == Art::base ? "slot-bg.png" : "slot-deco.png";
        if (const int id = picture(dir / f, false); id != 0) {
            d.draw_image(d.user, id, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, p.tint);
            framed = framed || p.art == Art::base;
        }
    }
    if (!framed) {
        static std::atomic<bool> plain_said{false};
        if (!plain_said.exchange(true))
            LOG_INFO(Core, "coop: local co-op: player 2's item slot: the HUD pack has no slot-bg.png (make the HUD pack again): "
                           "a plain frame instead");
        const float in = slot->frame.w * 0.2f;   // (the pictures' empty margin)
        if (d.rect)
            d.rect(d.user, slot->frame.x + in, slot->frame.y + in, slot->frame.x + slot->frame.w - in,
                   slot->frame.y + slot->frame.h - in, kFallbackFrame, 0.0f);
    }
    if (slot->assign) label(*slot->assign, "ZR");
    for (const Pic& p : slot->pics)
        if (p.art == Art::icon && icon != 0) d.draw_image(d.user, icon, p.at.x, p.at.y, p.at.x + p.at.w, p.at.y + p.at.h, p.tint);
    if (slot->num && d.text_width) {
        const NumText& t = *slot->num;
        const float px = t.cap / std::max(0.2f, look.regular_metrics.cap);
        d.use_font(d.user, look.regular);
        const float w = d.text_width(d.user, px, t.s.c_str());
        RimmedText(d, t.right - w, CoopDraw::MidTop(look.regular_metrics, px, t.mid_y), px, t.rgba, t.alpha, t.s.c_str());
        d.use_font(d.user, 0);
    }
    return true;
}

}  // namespace CoopLocalItemSlotDraw
