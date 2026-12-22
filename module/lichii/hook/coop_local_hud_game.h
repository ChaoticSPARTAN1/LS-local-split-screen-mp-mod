// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, player 2's HUD (coop_local_hud.h): the calc thread's sample of what it shows, for the draw thread.
// Called from the hook's local frame (coop_hook.cpp LocalFrameOff) after CoopLocalGame::Frame. Reads only.
#pragma once

#include "coop_local_bottle_icon.h"
#include "coop_local_hearts_fx_game.h"   // (rc2hud-0)

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include "coop_local_hud_say.h"   // (rc2-auto-5) LICHII_COOP_LOCAL_HUD_SAY / _P1
#include <optional>
#include <string>
#include <string_view>

#include "coop_local_dpad_row.h"   // (rc2ui-hud2)
#include "coop_local_dpad_ud.h"   // (rc2hud-2)
#include "coop_local_map_marks.h"   // (rc2ui-hud2)
#include "coop_local_map_icons.h"   // (rc2hud-7)
#include "coop_local_p1map_seen.h"   // (rc2ui-hud2)
#include "coop_local_p1map_game.h"   // (rc2-b022)
#include "coop_local_pickup_game.h"   // (rc2hud-9)
#include "coop_local_item_slot.h"   // (rc2hud-5)
#include "coop_local_p1_dpad_game.h"   // (rc2hud-1)

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_docommand_game.h"   // (rc2hud-10: each player's own action prompt)
#include "coop_local_game.h"
#include "coop_local_hud.h"
#include "coop_local_guides.h"
#include "coop_local_guide_sets.h"   // (rc2hud-10-a: every guide set of the game, each player's own)
#include "coop_local_minimap.h"
#include "coop_local_tandem.h"
#include "coop_local_dungeon_hud_game.h"   // (rc2hud-8)
#include "coop_local_dungeon_map_game.h"   // (rc2-b023)

namespace CoopLocalHud {

// Player 2's Link (local player 1 of the extras), 0 while there is none.
inline std::uint64_t P2Actor() {
    for (const CoopLocalGame::SeatNow& s : CoopLocalGame::Seats())
        if (s.player == 1) return s.actor;
    return 0;
}

inline void Frame(coop::host::GameMemory& memory, bool adult,
                  const std::function<void(const std::string&)>& log = {}) {
    // (rc2hud-9, coop_local_pickup_game.h) who picked a thing up, for the game's pick-up screens' half; each frame,
    // its own pace, before player 2's HUD switch (the screens are the game's, not her module HUD)
    CoopLocalPickupGame::Step(memory, P2Actor(), log);
    // (rc2-b022, coop_local_p1map_game.h) player 1's minimap probe and her own minimap toggle; before her checks, so the
    // probe can also run with no seat for her (LICHII_COOP_LOCAL_P1MAP_PROBE=always, round only)
    CoopLocalP1MapGame::Frame(memory, log);
    static const bool on = P2On();
    static Pace pace;
    if (!on) return;
    const std::uint64_t actor = P2Actor();
    if (actor == 0) {
        TheBoard().Clear();
        CoopLocalGuides::TheBoard().Clear();
        CoopLocalMinimap::TheBoard().Clear();
        CoopLocalDoCommand::TheBoard().Clear();
        return;
    }
    if (!pace.Due()) return;
    coop::host::GameFlags flags(memory);
    Reads r;
    r.read = [&memory](std::uint64_t a, void* out, std::size_t n) {
        return memory.read(a, std::span<std::uint8_t>(static_cast<std::uint8_t*>(out), n));
    };
    r.get_int = [&flags](std::uint32_t h) { return flags.get_int(h); };
    r.get_enum = [&flags](std::uint32_t h) { return flags.get_enum(h); };
    r.get_string64 = [&flags](std::uint32_t h) { return flags.get_string64(h); };
    // (rc2hud-0, coop_local_hearts_fx_game.h) double defence and a new heart container for her hearts; both Links' life
    CoopLocalHeartsFx::Sample(memory, flags, r.read, actor, log);
    Stats now = Sample(r, actor, adult);
    // (coop_local_quickswap.h: each player's own item pick; only with LICHII_COOP_LOCAL_ITEM_PER_SEAT=1; else the game's one value)
    auto assigned = CoopLocalGame::SeatItem(1);
    if (assigned) now.item = ItemIcon(*assigned);
    if (now.item == "Item_Bottle") {
        if (!assigned) assigned = r.get_enum(adult ? hash::kItemAdult : hash::kItemChild);
        if (assigned) now.item = BottleIcon(*assigned, flags);
    }
    // (rc2hud-5, coop_local_item_slot.h) her item slot's count: the game's pouch count of her item's ammo, and its bag's size
    static const bool slot_on = CoopLocalItemSlot::On();
    if (slot_on) CoopLocalItemSlot::TheBoard().Set(now.item, CoopLocalItemSlot::Sample(now.item, r.get_int));
    // (rc2r1-itemslot, coop_local_slot_same.h, B099) the game's own look for that value: a worn piece = the frame alone
    if (slot_on) CoopLocalSlotSame::Step(r.get_enum, adult, CoopLocalGame::SeatItem(1), log);
    // (rc2ui-hud2, coop_local_dpad_row.h) the shared Ocarina for player 2's d-pad row (PlayerStatus.EquipOcarina)
    static const bool dpad_on = CoopLocalDpadRow::ModeFrom() != CoopLocalDpadRow::Mode::off ||
                                CoopLocalP1Dpad::ModeFrom() != CoopLocalP1Dpad::Mode::off;   // (rc2hud-1: his row too)
    if (dpad_on)
        CoopLocalDpadRow::TheBoard().Set(CoopLocalDpadRow::OcarinaIcon(flags.get_string64(CoopLocalDpadRow::kEquipOcarina).value_or("")));
    // (rc2hud-2, coop_local_dpad_ud.h) the worn mask and boots (and PlayerStatus's two unnamed String64s, logged) for
    // the d-pad's up / down slots; the age decides which slot may show
    static const bool ud_on = CoopLocalDpadUd::ModeFrom() != CoopLocalDpadUd::Mode::off;
    if (ud_on) {
        CoopLocalDpadUd::Reads ud;
        ud.head = flags.get_string64(CoopLocalDpadUd::kEquipHeadArmor).value_or("");
        ud.boot = flags.get_string64(CoopLocalDpadUd::kEquipBoot).value_or("");
        ud.a = flags.get_string64(CoopLocalDpadUd::kUnnamedA).value_or("");
        ud.b = flags.get_string64(CoopLocalDpadUd::kUnnamedB).value_or("");
        ud.adult = adult;
        CoopLocalDpadUd::TheBoard().Set(ud);
    }
    // (rc2ui-hud2, coop_local_map_marks.h) player 1's place, for his marker on her minimap and hers over his
    static const bool marks_on = CoopLocalMapMarks::On() || CoopLocalMapMarks::P1On();
    if (marks_on) {
        coop::host::PlayerReader p1(memory);
        const auto pos = p1.read_position();
        const auto scene = p1.read_scene();
        // (review B1, coop_local_p1map_seen.h) his event: the game's HUD, his minimap with it, is away
        if (CoopLocalMapMarks::P1On()) CoopLocalP1MapSeen::The().Event(p1.read_event_running());
        if (pos && scene) {
            CoopLocalMinimap::Place place;
            place.pos = {(*pos)[0], (*pos)[1], (*pos)[2]};
            if (const auto q = p1.read_rotation()) place.rot = std::array<float, 4>{(*q)[0], (*q)[1], (*q)[2], (*q)[3]};
            place.scene = *scene;
            place.adult = adult;
            CoopLocalMapMarks::TheP1Board().Set(place);
        } else {
            CoopLocalMapMarks::TheP1Board().Clear();
        }
    }
    // (rc2hud-25, coop_local_mp_bar.h) what player 2's magic bar is drawn as, when her MPMax changes (B090 probe)
    if (log)
        if (const auto mp_said = CoopLocalMpBar::Probe(now.mp_max)) log(*mp_said);
    // (round polish) player 2's B button by the game's data for its own Link: the event flag and its AS command
    static const bool b_rules = BRulesOn();
    if (b_rules) {
        coop::host::PlayerReader reader(memory);
        const bool event = reader.read_event_running().value_or(false);
        reader.set_actor(actor);
        const auto anim = reader.read_animation();
        now.b = CoopLocalTandem::The().Riding(1)
                    ? BLook::hidden
                    : BOf(event, anim ? std::optional<std::string_view>(anim->name) : std::nullopt);
        static BLook said_b = BLook::shown;
        static int b_times = 0;
        if (log && now.b != said_b && b_times < 40) {
            b_times++;
            said_b = now.b;
            log(std::string("local co-op: player 2's B button ") +
                (now.b == BLook::hidden ? "hidden" : now.b == BLook::dim ? "dimmed" : "shown") + " (" +
                (event ? "an event" : anim ? "command " + anim->name : "no command read") + ")");
        }
    }
    TheBoard().Set(now);
    CoopLocalP1Dpad::Frame(memory);   // (rc2hud-1, coop_local_p1_dpad_game.h) his HUD away or not, for his d-pad row
    // (rc2ui-hud) Each player's own control guide (coop_local_guides.h) and player 2's place for her minimap
    // (coop_local_minimap.h), from each player's own Link.
    {
        static const bool guides_on = CoopLocalGuides::On();
        static const bool map_on = CoopLocalMinimap::On();
        coop::host::PlayerReader p2(memory);
        p2.set_actor(actor);
        if (guides_on) {
            // (review B2: LICHII_COOP_LOCAL_GUIDES_HIDE, coop_local_guides.h; what is out in each Link's hand counts in
            // the "unknown" mode only, each with its own kept slot state as PlayerReader asks)
            static const CoopLocalGuides::HideMode mode = CoopLocalGuides::HideModeOf();
            static coop::host::PlayerReader::DrawnState d1, d2;
            coop::host::PlayerReader p1(memory, &d1);
            coop::host::PlayerReader p2h(memory, &d2);
            p2h.set_actor(actor);
            const bool event = p1.read_event_running().value_or(false);
            const auto a1 = p1.read_animation();
            const auto a2 = p2h.read_animation();
            const auto out = [](coop::host::PlayerReader& r) -> std::optional<bool> {
                const auto e = r.read_equipment();
                return e ? CoopLocalGuides::ItemOut(e->drawn, e->weapon_slot) : std::nullopt;
            };
            // (rc2hud-10-a, coop_local_guide_sets.h) every guide set of the game, each from its own Link: every AS
            // slot's command and what is out in each hand slot. LICHII_COOP_LOCAL_GUIDE_SETS=0: rc2ui-hud's swim-only
            // model below, exactly as RC2.1 (the hand is then read only in the "unknown" hide mode, as before).
            static const CoopLocalGuideSets::Mode sets = CoopLocalGuideSets::ModeOf();
            const bool sets_on = sets != CoopLocalGuideSets::Mode::off;
            const bool hand_old = mode == CoopLocalGuides::HideMode::unknown && !sets_on;
            const std::optional<bool> o1 = hand_old ? out(p1) : std::optional<bool>(false);
            const std::optional<bool> o2 = hand_old ? out(p2h) : std::optional<bool>(false);
            static CoopLocalGuides::Steady g1, g2;
            static CoopLocalGuideSets::CarryKind k1, k2;
            static CoopLocalGuideSets::Probe probe;
            std::string why1, why2;
            const auto set_of = [&](coop::host::PlayerReader& pr, std::uint64_t link, CoopLocalGuideSets::CarryKind& kind,
                                    std::string& why, int player) {
                const std::vector<std::string> cmds = CoopLocalGuideSets::Commands(r.read, link);
                std::optional<CoopLocalGuideSets::Hand> hand;
                if (const auto e = pr.read_equipment(); e && e->drawn) {
                    hand.emplace();
                    hand->drawn = *e->drawn;
                    const std::optional<std::string>* n[7] = {&e->weapon_slot, &e->sub_weapon, &e->third_weapon, &e->held,
                                                              nullptr, &e->tool, &e->sub_tool};
                    for (std::size_t i = 0; i < 7; i++)
                        if (n[i] != nullptr && n[i]->has_value()) hand->names[i] = **n[i];
                }
                why = CoopLocalGuideSets::Said(cmds, hand);
                const CoopLocalGuides::Guide g = CoopLocalGuideSets::GuideOf(event, cmds, hand, kind.Step(cmds), sets);
                if (log && !event)
                    if (const auto line = probe.Step(player, g, sets, why, cmds.empty() ? std::string_view() : std::string_view(cmds[0])))
                        log(*line);
                return g;
            };
            const auto s1 = g1.Step(CoopLocalGuides::ForMode(
                sets_on ? set_of(p1, p1.find_player_actor().value_or(0), k1, why1, 1)
                        : CoopLocalGuides::GuideOf(event, a1 ? std::optional<std::string_view>(a1->name) : std::nullopt, o1),
                mode));
            const CoopLocalGuides::Guide raw_s2 =
                (!event && CoopLocalTandem::The().Riding(1))
                    ? (CoopLocalTandem::The().P2Drives() ? CoopLocalGuides::Guide::tandem_drive
                                                         : CoopLocalGuides::Guide::tandem_ride)
                    : CoopLocalGuides::ForMode(
                          sets_on ? set_of(p2h, p2h.find_player_actor().value_or(0), k2, why2, 2)
                                  : CoopLocalGuides::GuideOf(event, a2 ? std::optional<std::string_view>(a2->name) : std::nullopt, o2),
                          mode);
            const auto s2 = g2.Step(raw_s2);
            const int words = CoopLocalGuides::WordsState().load(std::memory_order_relaxed);
            const CoopLocalGuides::Plan plan = CoopLocalGuides::PlanFor(true, true, words != 0, s1, s2, mode);
            CoopLocalGuides::TheBoard().Set(plan);
            static CoopLocalGuides::Plan said;
            static CoopLocalGuides::Guide said1 = CoopLocalGuides::Guide::none, said2 = CoopLocalGuides::Guide::none;
            static int plan_times = 0;
            if (log && (!(plan == said) || s1 != said1 || s2 != said2) && plan_times < 60) {
                plan_times++;
                said = plan, said1 = s1, said2 = s2;
                const auto held = [](const std::optional<bool>& o) { return !o ? ", hand not read" : *o ? ", an item out" : ""; };
                // (rc2hud-10-a: with the sets on, every slot's command and the hand, and the sets' mode)
                log(std::string("local co-op: guides (hide ") + CoopLocalGuides::NameOf(mode) +
                    (sets_on ? std::string(", sets ") + CoopLocalGuideSets::NameOf(sets) : std::string()) + "): player 1 " +
                    CoopLocalGuides::NameOf(s1) + " (" + (sets_on ? why1 : (a1 ? a1->name : std::string("no command")) + held(o1)) +
                    "), player 2 " + CoopLocalGuides::NameOf(s2) + " (" +
                    (sets_on ? why2 : (a2 ? a2->name : std::string("no command")) + held(o2)) +
                    "): the game's guide " + (plan.hide_game ? "HIDDEN, each player's modelled guide drawn in their half" : "as the game draws it") +
                    (plan.p2 != CoopLocalGuides::Guide::none ? ", player 2's drawn in her half" : ""));
            }
        }
        // (rc2hud-8) Her small-key / boss-key counter and her floor label (coop_local_dungeon_hud_game.h; own anchor,
        // review B2).
        CoopLocalDungeonHudGame::Frame(memory, flags, actor, log);
        CoopLocalDungeonMapGame::Frame(memory, flags, actor, adult, log);   // (rc2-b023: her dungeon minimap's reads)
        if (map_on) {
            CoopLocalMinimap::Place place;
            const auto scene = p2.read_scene();
            if (CoopLocalTandem::The().Riding(1) && scene) {
                const CoopLocalTandem::Snapshot snap = CoopLocalTandem::The().Snap();
                place.pos = snap.saddle_pos;
                place.rot = snap.saddle_rot;
                place.scene = *scene;
                place.adult = adult;
                CoopLocalMinimap::TheBoard().Set(place);
            } else if (const auto pos = p2.read_position(); pos && scene) {
                place.pos = {(*pos)[0], (*pos)[1], (*pos)[2]};
                if (const auto q = p2.read_rotation()) place.rot = std::array<float, 4>{(*q)[0], (*q)[1], (*q)[2], (*q)[3]};
                place.scene = *scene;
                place.adult = adult;
                CoopLocalMinimap::TheBoard().Set(place);
            } else {
                CoopLocalMinimap::TheBoard().Clear();
            }
            // (rc2hud-7, coop_local_map_icons.h) the flags her minimap's icons ask about (which places are open, which
            // heart pieces taken), read for the draw thread
            static const bool icons_on = CoopLocalMapIcons::On();
            if (icons_on)
                CoopLocalMapIcons::AnswerNow(
                    CoopLocalMapIcons::TheBoard(),
                    [&flags](const std::string& name) { return flags.get_bool(coop::host::flag_hash(name)); },
                    [&flags](std::uint64_t key) { return flags.get_key64(key); });
        }
    }
    // (round M8: what player 2's HUD has to show, said when it changes, 12 times at most: the magic bar needs
    // MPMax > 0, the B button an equipped sword, the item button an assigned item)
    static Stats said;
    static int times = 0;
    // (rc2-auto-5, coop_local_hud_say.h) player 1's life when it changes: only with LICHII_COOP_LOCAL_HUD_SAY_P1=1
    static CoopLocalHudSay::P1Life p1_life;
    if (log && CoopLocalHudSay::P1On())
        if (const auto p1_said = p1_life.Step(LifeOf(r.read, coop::host::PlayerReader(memory).find_player_actor().value_or(0)),
                                              CoopLocalHudSay::Most()))
            log(*p1_said);
    if (log && times < CoopLocalHudSay::Most() && !(now == said)) {   // (LICHII_COOP_LOCAL_HUD_SAY)
        times++;
        said = now;
        log("local co-op: player 2's HUD reads: life " + std::to_string(now.life) + "/" + std::to_string(now.max_life) +
            ", magic " + std::to_string(now.mp) + "/" + std::to_string(now.mp_max) + ", rupees " +
            std::to_string(now.rupees) + ", sword " + SwordText(now) +
            (NoBNow() ? " (no B button drawn: the hardware HUD has none)" : "") + ", item '" + now.item + "'");
    }
    CoopLocalDoCommandGame::Sample(memory, actor, log);   // (rc2hud-10: each player's own action prompt, coop_local_docommand.h)
}

}  // namespace CoopLocalHud
