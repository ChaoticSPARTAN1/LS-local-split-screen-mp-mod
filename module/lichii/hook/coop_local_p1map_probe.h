// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, ledger B022: player 1's own game minimap (MapMenu_00 > N_MiniMap_00) is missing in some launches.
// Credit: ChaoticSPARTAN1. Stream rc2-b022.
//
// What the RC2 rounds prove (Coop/work-split/rc2-b022/BUILD-READY.md has the numbers):
// - The same module and renderer drew his minimap in every still of round sak12 and in none of sak13 / saa6, on every
//   place those rounds visited. The game's MapMenu_00 canvas was noted at the same address, fitted to the same box
//   (bottom right of his half) with the same canvas counts in all three: the HUD fit is the same, so it is not the fit.
// - rc2ui-hud / rc2ui-hud2 were not in that build; their code only notes MapMenu_00 (rc2ui-hud2-b's seen-gate) and
//   never fits, hides or draws over it.
// - The launches differ in the SAVE loaded (sak12 slot 2, a manual save by the Kokiri shop; sak13 slot 0, the game's
//   start in Link's house; saa6 slot 1, an autosave at Hyrule Field's Kokiri Forest entrance). The options file was the
//   same (OptionData.DisplayMode = Normal); no saved flag about maps differs. So the game itself chose not to show it.
// - The game's own switches for its minimap, found in its data: UI_MapMenuIsUnvisibleByLsPush (a GameData bool, NOT
//   saved: pressing the left stick hides / shows the minimap, as the L button did on the N64), OptionData.DisplayMode
//   (Normal / Pro / Master: "Pro: display with minimal information"), events (EventTriggerSetDisplayMiniMap,
//   OpenCloseUnuseUIForEvent), and dungeon areas marked IsInvisibleMiniMap (Banc/BancBasedResource/MapParam).
// - One split path reaches that toggle: the pause / load merge (coop_local_menu_merge.h) ORs player 2's buttons into
//   player 1's pad word while a menu is up or the world is frozen, so her left-stick push there toggles HIS minimap.
//
// This file (pure, standard C++; tests/lichii/local_p1map_probe_test.cpp):
// 1. The probe (LICHII_COOP_LOCAL_P1MAP_PROBE: `split` default = while player 2 has a seat; `always` = also alone,
//    for the round's single-player still before she joins; `0` = off): one log line when it starts and on every change
//    of what decides his minimap: the game's toggle, display mode, map type, field area number, his event, the
//    MapMenu_00 canvas (noted / fitted), his scene and place; with a verdict naming the cause, and who flipped the
//    toggle (his own left-stick push, hers merged into his pad, or no push seen).
// 2. Fix A (LICHII_COOP_LOCAL_MERGE_LS=1 turns it off): an extra player's left-stick push is never merged into
//    player 1's pad word, so she cannot hide his minimap from a menu or a load. Every other button merges as before.
// 3. Fix B (LICHII_COOP_LOCAL_P2MAP_TOGGLE=0 turns it off): her own left-stick push hides / shows HER module minimap
//    (rc2ui-hud M1, with rc2hud-7's icons, rc2ui-hud2-b's marks and any dungeon minimap drawn inside it), as the game's
//    toggle does his: each player toggles only their own. Not while a menu merges the pads or her carousel is up.
// All of it acts only in local split with a seat for player 2 (the probe's `always` is a round-only opt-in); a normal
// co-op launch and single player never reach it.
//
// RC2.1 round rc2.1r1 (2026-11-22 re-read): his game minimap is in EVERY kid gameplay still of both launches (r1b, r1c)
// and in NO adult still (KokiriForest_Adult, KakarikoVillage_Adult, HyruleField_Adult; adult reached by the renderer's
// Debug "Switch age" = Sequence_IsChildhood flipped + a teleport). Ledger B105 (her module minimap: "no room left for
// pictures: 60 of 60") is the module's own overlay picture budget (coop_draw_budget.h: Hookshot's Dear ImGui pool);
// the game draws MapMenu_00 itself, from its own textures, so that budget cannot hide HIS minimap: RC2's saa6 / sak13
// had no minimap for him with the budget at 16 of 60 and nothing refused. Different causes; the probe line says both
// (the budget, and the facts that can hide his: the left-stick toggle, the saved map-hiding area flag
// MapIconDeactivateByAreaActor that a teleport can leave set, his age, the location's visited flag, whether the game
// draws MapMenu_00 at all) so the next round's stills decide which one it is.
#pragma once

#include <array>
#include <cstddef>
#include <initializer_list>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace CoopLocalP1MapProbe {

// ---- The game's names --------------------------------------------------------------------------------------------

// Murmur3 x86 32, seed 0: the game's GameData hash of a name (coop::protocol::flag_hash, here constexpr for checks).
constexpr std::uint32_t Hash(std::string_view s) {
    const std::uint32_t c1 = 0xcc9e2d51u, c2 = 0x1b873593u;
    std::uint32_t h = 0;
    const std::size_t n = s.size(), whole = n - n % 4;
    const auto byte = [&s](std::size_t i) { return static_cast<std::uint32_t>(static_cast<unsigned char>(s[i])); };
    for (std::size_t i = 0; i < whole; i += 4) {
        std::uint32_t k = byte(i) | byte(i + 1) << 8 | byte(i + 2) << 16 | byte(i + 3) << 24;
        k *= c1, k = (k << 15) | (k >> 17), k *= c2;
        h ^= k, h = (h << 13) | (h >> 19), h = h * 5 + 0xe6546b64u;
    }
    std::uint32_t k = 0;
    switch (n & 3) {
    case 3: k ^= byte(whole + 2) << 16; [[fallthrough]];
    case 2: k ^= byte(whole + 1) << 8; [[fallthrough]];
    case 1: k ^= byte(whole); k *= c1, k = (k << 15) | (k >> 17), k *= c2, h ^= k; break;
    default: break;
    }
    h ^= static_cast<std::uint32_t>(n);
    h ^= h >> 16, h *= 0x85ebca6bu, h ^= h >> 13, h *= 0xc2b2ae35u, h ^= h >> 16;
    return h;
}

inline constexpr std::uint32_t kToggle = 0xaebda346u;       // UI_MapMenuIsUnvisibleByLsPush (Bool, not saved)
inline constexpr std::uint32_t kDisplayMode = 0x4e767f10u;  // OptionData.DisplayMode (Enum, option.sav)
inline constexpr std::uint32_t kModeNormal = 0x390b012du, kModePro = 0xd4b93848u, kModeMaster = 0x9fcb2a79u;
inline constexpr std::uint32_t kFieldArea = 0x3236ac10u;    // UI_FieldMapPlayerAreaNo
inline constexpr std::uint32_t kMapType = 0xcd8a5407u;      // UI_CurrentMapType
static_assert(Hash("UI_MapMenuIsUnvisibleByLsPush") == kToggle);
static_assert(Hash("OptionData.DisplayMode") == kDisplayMode);
static_assert(Hash("Normal") == kModeNormal && Hash("Pro") == kModePro && Hash("Master") == kModeMaster);
static_assert(Hash("UI_FieldMapPlayerAreaNo") == kFieldArea && Hash("UI_CurrentMapType") == kMapType);
// A map-hiding area actor's saved Bool (the renderer's teleport restores it when it was set on leaving: host/hos_main.c,
// "the area left had hidden the minimap"); Link's age (the Debug tab's Switch age flips it).
inline constexpr std::uint32_t kAreaHider = 0x9a4dd779u;   // MapIconDeactivateByAreaActor (Bool, saved)
inline constexpr std::uint32_t kChildhood = 0xcea220d3u;   // Sequence_IsChildhood (Bool, saved)
inline constexpr std::uint32_t kDmTimeTemple0065 = 0xc1b29b0au;  // HavePlayedEvent.Dm_TimeTemple_0065 (Bool, saved; gates adult minimap)
static_assert(Hash("MapIconDeactivateByAreaActor") == kAreaHider && Hash("Sequence_IsChildhood") == kChildhood &&
              Hash("HavePlayedEvent.Dm_TimeTemple_0065") == kDmTimeTemple0065);

// The game's location of a scene (MapMenuInfo LocationName: the Banc name without _Child / _Adult) and its
// IsVisitLocation.<location> Bool (a GameDataList flag, e.g. IsVisitLocation.KokiriForest). [guess: whether the game
// gates a minimap on it is not known; the line shows it so a round can compare kid and adult]
inline std::string LocationOf(std::string_view scene) {
    for (std::string_view tail : {std::string_view("_Child"), std::string_view("_Adult")})
        if (scene.size() > tail.size() && scene.substr(scene.size() - tail.size()) == tail)
            return std::string(scene.substr(0, scene.size() - tail.size()));
    return std::string(scene);
}
inline std::uint32_t VisitHash(std::string_view scene) { return Hash("IsVisitLocation." + LocationOf(scene)); }

inline constexpr std::uint64_t kMapMenuScreen = 0x84c08300ull;   // MapMenu_00's screen vtable (coop_local_hud_anchor.h)
inline constexpr std::uint64_t kLsPush = 1ull << 4;              // Switch NpadButton StickL (A 0, B 1, X 2, Y 3, StickL 4)
inline constexpr int kSeats = 4;                                 // player 1 and CoopLocalInput::kMostExtra (3) extras

// ---- Switches (read once by the callers) -------------------------------------------------------------------------

enum class ProbeMode { off, split, always };
inline ProbeMode ProbeModeFrom(const char* v = std::getenv("LICHII_COOP_LOCAL_P1MAP_PROBE")) {
    if (v == nullptr || *v == '\0') return ProbeMode::split;
    if (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0) return ProbeMode::off;
    if (std::strcmp(v, "always") == 0) return ProbeMode::always;
    return ProbeMode::split;
}
// true = merge an extra player's left-stick push into player 1's pad as before (fix A off).
inline bool MergeLsFrom(const char* v = std::getenv("LICHII_COOP_LOCAL_MERGE_LS")) {
    return v != nullptr && (std::strcmp(v, "1") == 0 || std::strcmp(v, "on") == 0);
}
inline bool P2ToggleFrom(const char* v = std::getenv("LICHII_COOP_LOCAL_P2MAP_TOGGLE")) {
    return !(v != nullptr && (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0));
}

// ---- Left-stick pushes -------------------------------------------------------------------------------------------

struct Press {
    std::int64_t ms = -1;   // when the last push began (-1: none yet)
    bool merged = false;    // (extras) it went into player 1's pad word (a menu merge with fix A off)
    int count = 0;
};

// Rising edges of the left-stick push per seat (0 = player 1's own pad word, 1.. = the extras' own pads).
class LsWatch {
public:
    // True on a rising edge.
    bool Step(int seat, std::uint64_t buttons, std::int64_t now_ms) {
        if (seat < 0 || seat >= kSeats) return false;
        const bool down = (buttons & kLsPush) != 0;
        const bool edge = down && !down_[static_cast<std::size_t>(seat)];
        down_[static_cast<std::size_t>(seat)] = down;
        if (edge) {
            Press& p = last_[static_cast<std::size_t>(seat)];
            p.ms = now_ms, p.merged = false, p.count++;
        }
        return edge;
    }
    void Merged(int seat) {
        if (seat > 0 && seat < kSeats) last_[static_cast<std::size_t>(seat)].merged = true;
    }
    Press Last(int seat) const { return seat >= 0 && seat < kSeats ? last_[static_cast<std::size_t>(seat)] : Press{}; }

private:
    std::array<bool, kSeats> down_{};
    std::array<Press, kSeats> last_{};
};

// Who flipped the game's toggle, seen by the calc thread at `flip_ms` (its pace: up to a few hundred ms late).
enum class Who { p1, extra_merged, extra_own, none };
inline constexpr std::int64_t kFlipWindowMs = 1000;
inline Who WhoFlipped(const Press& p1, const Press& extra, std::int64_t flip_ms, std::int64_t window = kFlipWindowMs) {
    const auto close_to = [&](const Press& p) { return p.ms >= 0 && flip_ms >= p.ms && flip_ms - p.ms <= window; };
    if (close_to(p1)) return Who::p1;
    if (close_to(extra)) return extra.merged ? Who::extra_merged : Who::extra_own;
    return Who::none;
}
inline const char* WhoText(Who w) {
    switch (w) {
    case Who::p1: return "player 1's own left-stick push";
    case Who::extra_merged: return "player 2's left-stick push, merged into player 1's pad by a menu or a load";
    case Who::extra_own: return "no push of player 1's (player 2 pushed hers, not merged): the game itself";
    default: return "no left-stick push seen: the game itself (an event or a sequence)";
    }
}

// Her own toggle (fix B): each push flips her module minimap, when allowed (split, no menu merge, no carousel of hers).
class P2Toggle {
public:
    bool Push(bool allowed) {
        if (!allowed) return false;
        hidden_ = !hidden_;
        flips_++;
        return true;
    }
    bool Hidden() const { return hidden_; }
    int Flips() const { return flips_; }
    void Reset() { hidden_ = false; }

private:
    bool hidden_ = false;
    int flips_ = 0;
};

// ---- The probe -----------------------------------------------------------------------------------------------------

// The MapMenu_00 canvas at the HUD site (CoopLocalSplit::HudCanvases::SeenOf).
enum class Canvas { unknown, not_noted, noted_unread, original, fitted };
inline const char* CanvasText(Canvas c) {
    switch (c) {
    case Canvas::not_noted: return "not noted at the HUD site";
    case Canvas::noted_unread: return "noted, its matrices not read yet";
    case Canvas::original: return "noted, the game's own matrices";
    case Canvas::fitted: return "noted, fitted into player 1's view";
    default: return "unknown (the stored-matrix HUD fit is off)";
    }
}
template <class Seen>
inline Canvas CanvasOf(const std::optional<Seen>& s) {
    if (!s) return Canvas::not_noted;
    if (!s->have) return Canvas::noted_unread;
    return s->fitted ? Canvas::fitted : Canvas::original;
}

struct Facts {
    bool seated = false;                 // player 2 has a seat
    bool split = false;                  // the views are split now (his HUD goes into his view)
    std::optional<bool> toggle;          // UI_MapMenuIsUnvisibleByLsPush (true: hidden by the left-stick toggle)
    std::optional<std::uint32_t> mode;   // OptionData.DisplayMode
    std::optional<std::int32_t> area;    // UI_FieldMapPlayerAreaNo
    std::optional<std::uint32_t> map_type;
    std::optional<bool> event;           // his event (talk, cutscene)
    Canvas canvas = Canvas::unknown;
    std::string scene;                   // his scene ("" not read)
    std::optional<std::array<float, 3>> pos;
    std::optional<bool> hider;           // MapIconDeactivateByAreaActor (true: a map-hiding area hides it)
    std::optional<bool> child;           // Sequence_IsChildhood
    std::optional<bool> dm_time_temple_65;  // HavePlayedEvent.Dm_TimeTemple_0065 (required for adult minimap)
    std::optional<bool> visited;         // IsVisitLocation.<his location>
    bool screen = false;                 // MapMenu_00 drawn in the last 200 ms (CoopLocalP1MapSeen; split: the HUD site runs)
    // The module's own overlay picture budget (CoopDrawBudget: her minimap's picture comes from it, B105), not the game's.
    int pictures = -1, pictures_cap = 0, pictures_refused = 0;
    bool BudgetFull() const { return pictures >= 0 && (pictures >= pictures_cap || pictures_refused > 0); }
};

enum class Verdict {
    toggle,
    area_hider,
    display_mode,
    adult_story_gate,
    event,
    module_not_noted,
    module_not_fitted,
    not_drawn,
    game_shows,
    unread
};
inline Verdict VerdictOf(const Facts& f) {
    if (f.toggle && *f.toggle) return Verdict::toggle;
    if (f.hider && *f.hider) return Verdict::area_hider;
    if (f.mode && *f.mode != kModeNormal) return Verdict::display_mode;
    if (f.child && !*f.child && f.dm_time_temple_65 && !*f.dm_time_temple_65) return Verdict::adult_story_gate;
    if (f.event && *f.event) return Verdict::event;
    if (f.split && f.canvas == Canvas::not_noted) return Verdict::module_not_noted;
    if (f.split && (f.canvas == Canvas::original || f.canvas == Canvas::noted_unread)) return Verdict::module_not_fitted;
    if (!f.toggle || !f.mode) return Verdict::unread;
    if (f.split && !f.screen) return Verdict::not_drawn;   // (split: the HUD site runs, so "not drawn" is known)
    return Verdict::game_shows;
}
inline const char* VerdictText(Verdict v) {
    switch (v) {
    case Verdict::toggle: return "HIDDEN BY THE GAME: its left-stick minimap toggle is on (UI_MapMenuIsUnvisibleByLsPush = 1)";
    case Verdict::area_hider:
        return "HIDDEN BY THE GAME: a map-hiding area's saved flag is on (MapIconDeactivateByAreaActor = 1; a debug teleport "
               "or age switch that skips the area's exit can leave it set)";
    case Verdict::display_mode: return "HIDDEN BY THE GAME (guess: Options > display mode Pro / Master, the minimal HUD)";
    case Verdict::adult_story_gate:
        return "HIDDEN BY THE GAME (B022): adult age without HavePlayedEvent.Dm_TimeTemple_0065 (Temple of Time awakening)";
    case Verdict::event: return "hidden by the game for his event";
    case Verdict::module_not_noted: return "MODULE: MapMenu_00 is not noted at the HUD site, so it is not fitted into his view";
    case Verdict::module_not_fitted: return "MODULE: MapMenu_00 is noted but keeps the whole-picture matrices while split";
    case Verdict::not_drawn:
        return "the GAME does not draw MapMenu_00 now, with none of its known switches on and the canvas fitted (its own "
               "choice for this place, age or progress: the single-player still at the same spot decides split or not)";
    case Verdict::game_shows:
        return "the game's switches say SHOWN (toggle 0, display Normal, no event, the canvas as it should be): a still "
               "without his minimap here means the game hides it for this place or this save's progress (compare the "
               "single-player still at the same spot)";
    default: return "not decided: the game's toggle or display mode could not be read";
    }
}
inline std::string ModeText(const std::optional<std::uint32_t>& m) {
    if (!m) return "unread";
    if (*m == kModeNormal) return "Normal";
    if (*m == kModePro) return "Pro";
    if (*m == kModeMaster) return "Master";
    char b[16];
    std::snprintf(b, sizeof b, "%#010x", static_cast<unsigned>(*m));
    return b;
}
inline std::string MapTypeText(const std::optional<std::uint32_t>& m) {
    if (!m) return "unread";
    for (const char* n : {"Field", "Dungeon", "Dungeon_Icon", "World", "WorldZoom", "MapInvisible_GuideOff",
                          "MapInvisible_GuideOn", "None", "Invalid"})
        if (*m == Hash(n)) return n;
    char b[16];
    std::snprintf(b, sizeof b, "%#010x", static_cast<unsigned>(*m));
    return b;
}

// What a change is judged on (not his place: that moves all the time).
struct Key {
    Verdict v = Verdict::unread;
    int toggle = -1, event = -1;
    std::uint32_t mode = 0, map_type = 0;
    std::int32_t area = -1;
    Canvas canvas = Canvas::unknown;
    bool split = false, seated = false;
    std::string scene;
    int hider = -1, child = -1, visited = -1;
    bool screen = false, budget_full = false;
    bool operator==(const Key& o) const {
        return v == o.v && toggle == o.toggle && event == o.event && mode == o.mode && map_type == o.map_type &&
               area == o.area && canvas == o.canvas && split == o.split && seated == o.seated && scene == o.scene &&
               hider == o.hider && child == o.child && visited == o.visited && screen == o.screen &&
               budget_full == o.budget_full;
    }
};
inline Key KeyOf(const Facts& f) {
    Key k;
    k.v = VerdictOf(f);
    k.toggle = f.toggle ? (*f.toggle ? 1 : 0) : -1;
    k.event = f.event ? (*f.event ? 1 : 0) : -1;
    k.mode = f.mode.value_or(0), k.map_type = f.map_type.value_or(0), k.area = f.area.value_or(-1);
    k.canvas = f.canvas, k.split = f.split, k.seated = f.seated, k.scene = f.scene;
    const auto tri = [](const std::optional<bool>& b) { return b ? (*b ? 1 : 0) : -1; };
    k.hider = tri(f.hider), k.child = tri(f.child), k.visited = tri(f.visited);
    k.screen = f.screen, k.budget_full = f.BudgetFull();
    return k;
}

// The RC2.1 additions to the line: the map-hiding area flag, his age, the location's visited flag, whether the game
// draws MapMenu_00, and the module's picture budget with what a full one means (B105 is not B022).
inline std::string Extra(const Facts& f) {
    const auto b = [](const std::optional<bool>& v) { return std::string(v ? (*v ? "1" : "0") : "unread"); };
    std::string s = "; map-hiding area flag (MapIconDeactivateByAreaActor) " + b(f.hider) + ", age " +
                    (f.child ? (*f.child ? "kid" : "adult") : "unread") + ", IsVisitLocation." +
                    (f.scene.empty() ? std::string("?") : LocationOf(f.scene)) + " " + b(f.visited) + ", MapMenu_00 " +
                    (f.screen ? "drawn" : "NOT drawn in the last 200 ms") + "; module pictures ";
    if (f.pictures < 0) return s + "not read";
    s += std::to_string(f.pictures) + " of " + std::to_string(f.pictures_cap) + ", " + std::to_string(f.pictures_refused) +
         " refused";
    if (f.BudgetFull())
        s += " (FULL: player 2's minimap picture cannot be made, ledger B105; that is the overlay's own pool, not the "
             "game's: it does not hide player 1's game minimap)";
    return s;
}

inline std::string Line(const Facts& f, const Press& p1, const Press& p2, int kept_out, std::int64_t now_ms) {
    const auto ago = [now_ms](const Press& p) {
        if (p.ms < 0) return std::string("none");
        return std::to_string(p.count) + ", last " + std::to_string(now_ms - p.ms) + " ms ago";
    };
    char where[96] = "not read";
    if (f.pos) std::snprintf(where, sizeof where, "(%.1f, %.1f, %.1f)", (*f.pos)[0], (*f.pos)[1], (*f.pos)[2]);
    return std::string("local co-op: minimap probe (B022): player 1's game minimap: ") + VerdictText(VerdictOf(f)) +
           "; toggle " + (f.toggle ? (*f.toggle ? "1" : "0") : "unread") + ", display mode " + ModeText(f.mode) +
           ", map type " + MapTypeText(f.map_type) + ", field area " + (f.area ? std::to_string(*f.area) : "unread") +
           ", event " + (f.event ? (*f.event ? "1" : "0") : "unread") + ", MapMenu_00 canvas " + CanvasText(f.canvas) +
           ", views " + (f.split ? "split" : "whole") + ", player 2 " + (f.seated ? "seated" : "not seated") + ", scene " +
           (f.scene.empty() ? "not read" : f.scene) + " at " + where + "; left-stick pushes: player 1 " + ago(p1) +
           ", player 2 " + ago(p2) + (p2.merged ? " (merged into player 1's)" : "") + ", " + std::to_string(kept_out) +
           " of hers kept out of player 1's pad" + Extra(f);
}

// ---- The board (pad thread writes the pushes, calc thread the canvas; any thread reads) -----------------------------

class Board {
public:
    // The pad thread (Game::MenuMerge), each read of player 1's pad: player 1's own word and each extra's own pad
    // (`read(k, &buttons)`: false = no pad for that seat). `allowed_p2`: her toggle may flip now (split, no menu merge,
    // no carousel of hers). Returns nothing: the board keeps it.
    template <class Read>
    void Pads(std::uint64_t p1_buttons, std::int64_t now_ms, bool allowed_p2, bool p2_toggle_on, const Read& read) {
        std::lock_guard lk(mu_);
        watch_.Step(0, p1_buttons, now_ms);
        for (int k = 1; k < kSeats; k++) {
            std::uint64_t b = 0;
            if (!read(k, &b)) {
                watch_.Step(k, 0, now_ms);
                continue;
            }
            if (watch_.Step(k, b, now_ms) && k == 1 && p2_toggle_on) p2_.Push(allowed_p2);
        }
    }
    // The pad thread, in the menu merge (after Pads): an extra's pad word as it goes into player 1's. Fix A strips the
    // left-stick push (each push counted once); with LICHII_COOP_LOCAL_MERGE_LS=1 it goes in, marked as merged.
    std::uint64_t Merged(int seat, std::uint64_t buttons, bool merge_ls) {
        if ((buttons & kLsPush) == 0 || seat <= 0 || seat >= kSeats) return buttons;
        std::lock_guard lk(mu_);
        if (merge_ls) {
            watch_.Merged(seat);
            return buttons;
        }
        const std::int64_t began = watch_.Last(seat).ms;
        if (began != counted_[static_cast<std::size_t>(seat)]) counted_[static_cast<std::size_t>(seat)] = began, kept_out_++;
        return buttons & ~kLsPush;
    }
    void SetCanvas(Canvas c, bool split) {
        std::lock_guard lk(mu_);
        canvas_ = c, split_ = split;
    }
    Canvas CanvasNow() const {
        std::lock_guard lk(mu_);
        return canvas_;
    }
    bool SplitNow() const {
        std::lock_guard lk(mu_);
        return split_;
    }
    Press Last(int seat) const {
        std::lock_guard lk(mu_);
        return watch_.Last(seat);
    }
    int KeptOut() const {
        std::lock_guard lk(mu_);
        return kept_out_;
    }
    bool P2Hidden() const {
        std::lock_guard lk(mu_);
        return p2_.Hidden();
    }
    int P2Flips() const {
        std::lock_guard lk(mu_);
        return p2_.Flips();
    }
    void P2Reset() {   // (she left: her next seat starts with her minimap shown)
        std::lock_guard lk(mu_);
        p2_.Reset();
    }

private:
    mutable std::mutex mu_;
    LsWatch watch_;
    P2Toggle p2_;
    Canvas canvas_ = Canvas::unknown;
    bool split_ = false;
    int kept_out_ = 0;
    std::array<std::int64_t, kSeats> counted_{-2, -2, -2, -2};
};
inline Board& TheBoard() {
    static Board b;
    return b;
}
// The draw thread: player 2's module minimap hidden by her own toggle (fix B on).
inline bool P2Hidden() {
    static const bool on = P2ToggleFrom();
    return on && TheBoard().P2Hidden();
}

}  // namespace CoopLocalP1MapProbe
