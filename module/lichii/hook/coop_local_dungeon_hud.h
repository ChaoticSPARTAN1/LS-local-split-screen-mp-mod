// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's dungeon HUD, the small-key / boss-key counter and the floor label, in her own half
// (stream rc2hud-8, 2026-11-21, HUD-INVENTORY H14, ledger B035). Credit: ChaoticSPARTAN1.
//
// What the game has (UI/Layout2Archive/Common...blarc, MapMenu_00.buil, read 2026-11-21; units of the 3840 x 2160
// layout, from its middle, y up):
//  - Pa_KeySmall_00 (part PaKeySmall_00), at the layout's root, so it is a HUD piece of its own, not the pause map's:
//    N_All_00 (-30, -220) > N_BossKeyIn_00 > the small key (P_NumBase_00 760 x 120 at 1360 on NumBaseSide_00, the
//    line NumBaseSide_01, Pa_ReplaceIcon_00 at (1474, 22) x 0.3 (its picture 512 square: 154) = Item_Dungeon_SmallKey, T_Num_00 120 x 80 at
//    1540) and N_BossKey_00 (+350) with its own base and Pa_ReplaceIcon_01 at (1474, 34) = Item_Dungeon_BossKey.
//    Animations BossKeyIn, Number, NumMin, NumVisible, Flash. The text LayoutMsg/MapMenu_00 SmallKeyNum is the number.
//  - S_Floor_00 (1706, -858) > T_Floor_00 (-16, -4), 171 x 80: the floor label at the bottom right of the dungeon
//    minimap's frame (P_MiniMapFrame_00 552 x 552 at 1536, -690), under N_EventEndIn_01 with the frame. Words
//    LayoutMsg/MapMenu_00 Floor_01..Floor_09 = B4, B3, B2, B1, 1F, 2F, 3F, 4F, 5F (floor -4..4).
//  - N_WaterLevel_00 (P_WaterLevel_00/01, MapDungeonWaterLevel_00) is under N_LocalMap_00 > N_Dungeon_00 >
//    N_FloorTab_00: the PAUSE screen's Map page (its floor tabs), not the HUD. The pause screen is whole in split and
//    the water level is one dungeon state, so there is nothing per half to draw for it here.
// What decides it (the game data):
//  - Keys: DungeonInfo.<dungeon>.SmallKeyNum (Int) and .IsGetBossKey (Bool), one save in local split: the same for
//    both players (they are always in the same dungeon: one game, one scene).
//  - Floor: Banc/BancBasedResource/MapParam per dungeon: MinFloor, FloorNum and each floor's TransY (lowest first).
//    The floor a point is on = MinFloor + the highest floor whose TransY is at or below its height: this rule puts
//    all 569 room entrances of MapParam on a floor their room lists (checked 2026-11-21, scratch/; 0.01 m of slack
//    already breaks 2). [inference] that the game's HUD uses the same rule for Link; the draw side logs whether the
//    rule agrees with the game's own floor for player 1 (the HUD screen's +0x1368, coop_map_page.h).
//
// Player 1's half: the game's own MapMenu_00 (fitted to his view's bottom right, coop_local_hud_anchor.h), his own
// floor and the shared keys: nothing changed there. Player 2's half: the module draws hers here, with the game's art
// (the HUD pack: key-base.png, key-line.png, icons/Item_Dungeon_SmallKey.png, icons/Item_Dungeon_BossKey.png,
// floors.txt; tools/puppet_pack/hud_keys.py), at the same layout places in the same bottom-right box her minimap uses.
//
// Switches (each read once):
//  LICHII_COOP_LOCAL_P2_DUNGEON=0  none of this (as before).
//  LICHII_COOP_LOCAL_P2_KEYS       `owned` (default): her counter while the team holds a small key or the boss key of
//                                  this dungeon; `always`: in every dungeon with keys data, 0 shown dimmed; `0`: none.
//                                  [guess] which one the game does: the round compares her half with his (B035 still).
//  LICHII_COOP_LOCAL_P2_FLOOR=1    her floor label (OFF by default, opt-in; review B1). ChaoticSPARTAN1's dungeon hardware photo
//                                  (rc2ui-hud2/REFERENCE-HARDWARE-HUD.png) shows no floor label at rest, so the game shows
//                                  T_Floor_00 only at times. [unknown] when: a pop-up on a floor change or entry, or tied
//                                  to the Dungeon Map, are guesses; the round decides (BUILD-READY K0). Her floor is
//                                  still worked out and logged with the rule check either way.
//
// Standard C++ and the protocol's flag_hash only, so the tests build it (tests/lichii/local_dungeon_hud_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "coop/protocol/codec.hpp"
#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_minimap_scale.h"

namespace CoopLocalDungeonHud {

using CoopLocalHud::Box;

// ---- Switches ------------------------------------------------------------------------------------------------------
inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_DUNGEON")) { return !CoopLocalHud::Off(value); }
enum class KeysMode : std::uint8_t { off, owned, always };
inline KeysMode KeysModeFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_KEYS")) {
    if (value == nullptr) return KeysMode::owned;
    if (std::strcmp(value, "0") == 0) return KeysMode::off;
    if (std::strcmp(value, "always") == 0) return KeysMode::always;
    return KeysMode::owned;
}
// (review B1) Opt-in ("1") until the round shows when the game shows its own floor label.
inline bool FloorOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_FLOOR")) {
    return value != nullptr && std::strcmp(value, "1") == 0;
}
inline const char* NameOf(KeysMode m) { return m == KeysMode::off ? "0" : m == KeysMode::always ? "always" : "owned"; }

// ---- Which dungeon -------------------------------------------------------------------------------------------------
// The DungeonInfo names (coop/host/src/game_items.cpp) a scene can be in. Dungeons are one scene for both eras (their
// scene name is this name); the Gerudo Fortress has a _Child and an _Adult scene and keys of its own.
inline constexpr std::array<std::string_view, 13> kDungeons{
    "InsideTheDekuTree", "DodongoCavern", "InsideJabuJabuBelly", "ForestTemple", "FireTemple", "WaterTemple",
    "ShadowTemple", "SpiritTemple", "BottomOfTheWell", "IceCavern", "GerudoTrainingGround", "InsideGanonCastle",
    "GerudoFortress"};
// The scene's name without its era (_Child / _Adult at the end).
inline std::string_view Bare(std::string_view scene) {
    for (const std::string_view era : {std::string_view("_Child"), std::string_view("_Adult")})
        if (scene.size() > era.size() && scene.substr(scene.size() - era.size()) == era)
            return scene.substr(0, scene.size() - era.size());
    return scene;
}
// The dungeon a scene is (its DungeonInfo name), or "" for any other place.
inline std::string DungeonOf(std::string_view scene) {
    const std::string_view bare = Bare(scene);
    for (const std::string_view d : kDungeons)
        if (bare == d) return std::string(d);
    return {};
}
inline std::uint32_t KeysHash(std::string_view dungeon) {
    return coop::protocol::flag_hash("DungeonInfo." + std::string(dungeon) + ".SmallKeyNum");
}
inline std::uint32_t BossKeyHash(std::string_view dungeon) {
    return coop::protocol::flag_hash("DungeonInfo." + std::string(dungeon) + ".IsGetBossKey");
}

// ---- Floors --------------------------------------------------------------------------------------------------------
inline constexpr int kLowestLabel = -5, kHighestLabel = 4;   // (Floor_00..Floor_09)
struct Floors {
    int lowest = 0;            // MapParam MinFloor (2F 1, 1F 0, B1 -1)
    std::vector<float> y;      // each floor's TransY, lowest floor first
    bool operator==(const Floors&) const = default;
};
struct Table {
    std::map<std::string, Floors, std::less<>> dungeons;
    std::map<int, std::string> labels;   // floor -> the game's word ("B1", "1F")
};

// floors.txt (tools/puppet_pack/hud_keys.py): '#' comments,
//   label <floor> <word>                    the game's word for a floor (the rest of the line)
//   dungeon <name> <lowest> <y> [<y> ...]   a dungeon's floors, lowest first, rising
// A bad line is skipped and counted.
inline Table ParseTable(std::string_view text, int* bad = nullptr) {
    Table t;
    int skipped = 0;
    const auto words = [](std::string_view line) {
        std::vector<std::string_view> out;
        std::size_t i = 0;
        while (i < line.size()) {
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) i++;
            const std::size_t s = i;
            while (i < line.size() && line[i] != ' ' && line[i] != '\t') i++;
            if (i > s) out.push_back(line.substr(s, i - s));
        }
        return out;
    };
    const auto number = [](std::string_view s, auto& out) {
        const std::string c(s);
        char* end = nullptr;
        if constexpr (std::is_same_v<std::decay_t<decltype(out)>, int>) {
            const long v = std::strtol(c.c_str(), &end, 10);
            if (end == c.c_str() || *end != '\0' || v < -64 || v > 64) return false;
            out = static_cast<int>(v);
        } else {
            const float v = std::strtof(c.c_str(), &end);
            if (end == c.c_str() || *end != '\0' || !std::isfinite(v)) return false;
            out = v;
        }
        return true;
    };
    std::size_t at = 0;
    while (at <= text.size()) {
        std::size_t nl = text.find('\n', at);
        if (nl == std::string_view::npos) nl = text.size();
        std::string_view line = text.substr(at, nl - at);
        at = nl + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const auto w = words(line);
        if (w.empty() || w[0].front() == '#') continue;
        if (w[0] == "label" && w.size() >= 3) {
            int floor = 0;
            if (!number(w[1], floor) || floor < kLowestLabel || floor > kHighestLabel) { skipped++; continue; }
            // (the word: the rest of the line after the floor, as written)
            const std::size_t from = static_cast<std::size_t>(w[2].data() - line.data());
            t.labels[floor] = std::string(line.substr(from));
            continue;
        }
        if (w[0] == "dungeon" && w.size() >= 4) {
            Floors f;
            bool ok = number(w[2], f.lowest);
            for (std::size_t i = 3; ok && i < w.size(); i++) {
                float y = 0;
                ok = number(w[i], y) && (f.y.empty() || y > f.y.back());
                f.y.push_back(y);
            }
            if (!ok || f.y.empty() || f.lowest + static_cast<int>(f.y.size()) - 1 > kHighestLabel || f.lowest < kLowestLabel) {
                skipped++;
                continue;
            }
            t.dungeons[std::string(w[1])] = std::move(f);
            continue;
        }
        skipped++;
    }
    if (bad) *bad = skipped;
    return t;
}

// The floor (the game's count: 1F 0) a point at height `y` (its feet) is on: the highest floor whose TransY is at or
// below y; below the lowest floor's: the lowest. None for no floors or a height that is not a number.
inline std::optional<int> FloorOf(const Floors& f, float y) {
    if (f.y.empty() || !std::isfinite(y)) return std::nullopt;
    std::size_t best = 0;
    for (std::size_t i = 0; i < f.y.size(); i++)
        if (y >= f.y[i]) best = i;
    return f.lowest + static_cast<int>(best);
}
inline std::string LabelOf(const Table& t, int floor) {
    const auto it = t.labels.find(floor);
    return it != t.labels.end() ? it->second : std::string();
}

// The shown floor changes only once a new floor has been read for kHoldMs (a jump or a fall past a floor's height
// does not blink the label). A gap of more than kGapMs (a load, the split whole) takes the next read at once.
class Hold {
public:
    static constexpr std::int64_t kHoldMs = 300, kGapMs = 1000;
    std::optional<int> Step(std::optional<int> read, std::int64_t now_ms) {
        if (stepped_ && (now_ms - at_ > kGapMs || now_ms < at_)) shown_.reset(), cand_.reset();
        stepped_ = true, at_ = now_ms;
        if (!read) {
            shown_.reset(), cand_.reset();
            return shown_;
        }
        if (!shown_) {
            shown_ = read, cand_.reset();
        } else if (*read == *shown_) {
            cand_.reset();
        } else if (!cand_ || cand_->first != *read) {
            cand_ = std::pair<int, std::int64_t>{*read, now_ms};
        } else if (now_ms - cand_->second >= kHoldMs) {
            shown_ = read, cand_.reset();
        }
        return shown_;
    }

private:
    std::optional<int> shown_;
    std::optional<std::pair<int, std::int64_t>> cand_;
    bool stepped_ = false;
    std::int64_t at_ = 0;
};

// ---- What the calc thread reads (coop_local_dungeon_hud_game.h) ----------------------------------------------------
struct Sample {
    std::string scene;          // the scene (both players: one game)
    std::string dungeon;        // DungeonOf(scene)
    int keys = -1;              // SmallKeyNum (-1: not read)
    bool boss = false;          // IsGetBossKey
    float p2_y = NAN, p1_y = NAN;   // each Link's height (its feet)
    bool operator==(const Sample& o) const {
        const auto same = [](float a, float b) { return (std::isnan(a) && std::isnan(b)) || a == b; };
        return scene == o.scene && dungeon == o.dungeon && keys == o.keys && boss == o.boss && same(p2_y, o.p2_y) &&
               same(p1_y, o.p1_y);
    }
};
class Board {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    using Clock = std::chrono::steady_clock;
    void Set(const Sample& s, Clock::time_point now = Clock::now()) {
        std::lock_guard lock(m_);
        s_ = s, at_ = now, has_ = true;
    }
    void Clear() {
        std::lock_guard lock(m_);
        has_ = false;
    }
    std::optional<Sample> Get(Clock::time_point now = Clock::now()) const {
        std::lock_guard lock(m_);
        if (!has_ || now - at_ > std::chrono::milliseconds(kStaleMs)) return std::nullopt;
        return s_;
    }

private:
    mutable std::mutex m_;
    Sample s_;
    Clock::time_point at_{};
    bool has_ = false;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

// ---- Whether her counter shows ------------------------------------------------------------------------------------
inline bool KeysShown(KeysMode m, const Sample& s) {
    if (m == KeysMode::off || s.dungeon.empty()) return false;
    if (m == KeysMode::always) return s.keys >= 0 || s.boss;
    return s.keys > 0 || s.boss;
}

// ---- Where it goes (player 2's half) -------------------------------------------------------------------------------
inline constexpr float kLayoutW = 3840.0f, kLayoutH = 2160.0f;
// Pa_KeySmall_00 (N_All_00 at -30, -220 added in): the small key's base, icon and number; the boss key's part.
inline constexpr float kAllX = -30.0f, kAllY = -220.0f;
inline constexpr float kBaseX = 1360.0f, kBaseW = 760.0f, kBaseH = 120.0f;
// (the icon: Pa_ReplaceIcon_00 at x 0.3; inside the part PaReplaceIcon_00 the picture P_ReplaceIcon_00 is 512 square,
// with a 616 drop shadow P_ReplaceIconSh_00 under it that is not drawn here)
inline constexpr float kKeyIconX = 1474.0f, kKeyIconY = 22.0f, kBossIconY = 34.0f, kIconPx = 0.3f * 512.0f;
inline constexpr float kNumX = 1540.0f, kNumW = 120.0f, kNumH = 80.0f;
inline constexpr float kBossX = 350.0f;   // N_BossKey_00
// [inference from the layout and its BossKeyIn animation's 350] With the boss key, the small key's part moves left by
// the boss key's width and the boss key takes its place at the right (the boss part at +350 would run past the
// layout's right edge otherwise).
inline constexpr float kBossInShift = -350.0f;
// S_Floor_00 + T_Floor_00: the floor label's middle and box.
inline constexpr float kFloorX = 1706.0f - 16.0f, kFloorY = -858.0f - 4.0f, kFloorW = 171.0f, kFloorH = 80.0f;
// Text size in the layout's units [guess: the text boxes are 80 high; the game's number font fills about 4/5].
inline constexpr float kTextPx = 64.0f;
// The base's colours [guess: the game's number bases are dark and see-through; the line is the mask's own alpha].
inline constexpr std::uint32_t kBaseTint = 0xB4000000u, kLineTint = 0xFFFFFFFFu;
inline constexpr std::uint32_t kDimAlpha = CoopLocalHud::kDimAlpha;   // a count of 0 (always mode): dimmed

enum class Art : std::uint8_t { Base, Line, SmallKey, BossKey };
inline const char* FileOf(Art a) {
    switch (a) {
    case Art::Base: return "key-base.png";
    case Art::Line: return "key-line.png";
    case Art::SmallKey: return "icons/Item_Dungeon_SmallKey.png";
    case Art::BossKey: return "icons/Item_Dungeon_BossKey.png";
    }
    return "";
}
struct Pic {
    Art art = Art::Base;
    Box at;
    std::uint32_t tint = 0xFFFFFFFFu;
    bool operator==(const Pic&) const = default;
};
struct Words {
    Box at;                  // the text's box (the text is centred in it)
    float px = 0;
    std::string s;
    std::uint32_t alpha = 255;
    bool operator==(const Words&) const = default;
};
struct Laid {
    std::vector<Pic> pics;
    std::vector<Words> texts;
};

// MapMenu_00's box in her half: matches CoopLocalDungeonMap::WindowBox (full + minimap scale toward bottom-right).
inline Box MapBox(const Box& view, float whole_w, float whole_h, bool full = false, float scale = 1.0f) {
    using namespace CoopLocalHudAnchor;
    const Box whole = full ? FullBox(view, whole_w, whole_h, Anchor{V::Bottom, H::Right})
                           : AnchoredBox(view, whole_w, whole_h, Anchor{V::Bottom, H::Right});
    if (!(whole.w > 0) || !(whole.h > 0)) return {};
    return (scale > 0.0f && scale < 1.0f) ? CoopLocalMinimapScale::TowardBottomRight(whole, scale) : whole;
}
// A box in the layout (middle lx, ly from the layout's middle, y up; w x h) in window pixels.
inline Box InBox(const Box& box, float lx, float ly, float w, float h) {
    const float u = box.h / kLayoutH;
    return {box.x + (kLayoutW * 0.5f + lx - w * 0.5f) * u, box.y + (kLayoutH * 0.5f - ly - h * 0.5f) * u, w * u, h * u};
}

// Her counter (keys shown) and her floor label (`floor_label`, "" for none) in `box` (MapBox).
inline Laid Place(const Box& box, const Sample& s, bool keys_shown, const std::string& floor_label) {
    Laid out;
    if (!(box.w > 0) || !(box.h > 0)) return out;
    const float u = box.h / kLayoutH;
    if (keys_shown) {
        const float shift = s.boss ? kBossInShift : 0.0f;
        const float gx = kAllX + shift;
        const bool dim = s.keys <= 0;
        const std::uint32_t a = dim ? kDimAlpha : 255u;
        const auto alpha = [a](std::uint32_t tint) {
            return (tint & 0x00FFFFFFu) | ((((tint >> 24) & 0xFFu) * a + 127) / 255 << 24);
        };
        out.pics.push_back({Art::Base, InBox(box, gx + kBaseX, kAllY, kBaseW, kBaseH), alpha(kBaseTint)});
        out.pics.push_back({Art::Line, InBox(box, gx + kBaseX, kAllY, kBaseW, kBaseH), alpha(kLineTint)});
        out.pics.push_back({Art::SmallKey, InBox(box, gx + kKeyIconX, kAllY + kKeyIconY, kIconPx, kIconPx), alpha(0xFFFFFFFFu)});
        out.texts.push_back({InBox(box, gx + kNumX, kAllY, kNumW, kNumH), kTextPx * u, std::to_string(std::clamp(s.keys, 0, 99)), a});
        if (s.boss) {
            const float bx = gx + kBossX;
            out.pics.push_back({Art::Base, InBox(box, bx + kBaseX, kAllY, kBaseW, kBaseH), kBaseTint});
            out.pics.push_back({Art::Line, InBox(box, bx + kBaseX, kAllY, kBaseW, kBaseH), kLineTint});
            out.pics.push_back({Art::BossKey, InBox(box, bx + kKeyIconX, kAllY + kBossIconY, kIconPx, kIconPx), 0xFFFFFFFFu});
        }
    }
    if (!floor_label.empty())
        out.texts.push_back({InBox(box, kFloorX, kFloorY, kFloorW, kFloorH), kTextPx * u, floor_label, 255u});
    return out;
}

// ---- The rule's check against the game, for player 1 (the log) -----------------------------------------------------
// The game's HUD screen holds the floor it shows player 1, how many floors and the lowest (coop_map_page.h kHudFloors).
struct GameFloors {
    int floor = 0, count = 0, lowest = 0;
};
enum class Check : std::uint8_t { agree, floor_differs, table_differs, unknown };
inline Check CheckP1(const Floors& f, float p1_y, const std::optional<GameFloors>& g) {
    const auto mine = FloorOf(f, p1_y);
    if (!g || !mine || g->count < 1 || g->count > 12) return Check::unknown;
    if (g->count != static_cast<int>(f.y.size()) || g->lowest != f.lowest) return Check::table_differs;
    return g->floor == *mine ? Check::agree : Check::floor_differs;
}
inline const char* NameOf(Check c) {
    switch (c) {
    case Check::agree: return "agrees with";
    case Check::floor_differs: return "DIFFERS from";
    case Check::table_differs: return "has another floor table than";
    default: return "cannot be checked against";
    }
}

}  // namespace CoopLocalDungeonHud
