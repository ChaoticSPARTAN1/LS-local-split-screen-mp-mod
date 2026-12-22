// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-27, ledger B035b): the pause Map page of a dungeon opens on the floor of the player who
// opened the menu. Credit: ChaoticSPARTAN1.
//
// What the game does (host/oot_menu.c, patch 0018, read from its code; not seen in a split round yet):
//  - The Map page has no screen of its own. Its floors are the HUD screen's (0x84c08300): +0x1368 the floor chosen
//    (2F 1, 1F 0, B1 -1), +0x136c how many floors, +0x1370 the lowest (coop_map_page.h kHudFloors).
//  - The floor chosen moves one floor a notch of the pad's d-pad up / down (oot_menu.c's mouse path taps "UP" / "DOWN"
//    as many times as the floor clicked is from the floor chosen, 60 ms each, 150 ms apart).
//  - There is ONE HUD screen. [inference] It holds player 1's floor (the game's own Link, whose minimap it draws), so
//    when player 2 pauses in a dungeon, the Map page opens on HIS floor, not hers (B035b). The probe line below says
//    at every page show whether the floor it opened on is player 1's by the floor rule ("agrees"), which decides it.
//
// What this does: while player 2 is in play (local split) and the Map page of a dungeon comes up in a menu she opened
// (her Plus or Minus pressed last, kOpenWindowMs before the menu came up or while it is open), it waits kSettleMs for
// the page, then presses d-pad up / down in player 1's pad word (hos_coop_pad, where her pad is merged into the menus:
// coop_local_menu_merge.h; the pause screen's own reads take controller 0) as many times as her floor is from the
// floor the page shows, then checks the page's floor (one retry). A player's own d-pad up / down while it works stops
// it (they are browsing: left to them). Y to the World Map and back is a new page show (the game opens its own floor
// again [guess]; the plan then runs again, and does nothing when the page is already on her floor).
// It presses ONLY when the rule agrees with the game for player 1 (the page opened on his rule floor) and her rule
// floor is another one, at another height; else it logs and keeps the game's floor (floor edges: review 1, B1).
// Her floor: the MapParam floor rule (rc2hud-8, checked on all 569 room entrances of the 12 dungeons): MinFloor + the
// highest floor whose TransY is at or below her feet. Away from the entrances it is NOT proven: of coop_rooms.txt's
// 3,599 actor placements (where the game puts its actors, most of them not where a player stands: review 3, B4), 186
// get another floor by the rule than their room's own MapParam Room[].Floor, and 236 more are in rooms with no MapParam
// floor (review 2, B3). Whether the game picks its floor by height (then the rule holds) or by room is decided by
// TEST-MATRIX D-B035b M8; if by room, or if M8 is undecided, the default becomes log (BUILD-READY, Risks) until a later
// round gates on the players' rooms. Gerudo Training Ground and Ganon's Castle have no MapParam MapMode [inference:
// their Map page has no floor tabs]: the probe line only, never a press there (kNoFloorTabs).
// The table is the HUD pack's floors.txt (rc2hud-8's tools/puppet_pack/hud_keys.py; only its `dungeon` lines are read
// here). The table is used only when its lowest floor and floor count match the game's own for this dungeon (else:
// nothing done, logged).
// The water-level gauge beside the floor tabs is the dungeon's one water level (shared): nothing per player there.
// Player 1's menu: nothing changed (the game's own floor is his).
//
// Switch (read once): LICHII_COOP_LOCAL_P2_MAP_FLOOR
//   unset / 1 / on   (default) as above. Only ever acts with a player 2 in play (local split); single player and
//                    plain co-op never reach it.
//   log              the probe lines only (what the page opened on, both players' floors), no presses.
//   0 / off          nothing at all (no reads, no presses, no lines).
//
// Standard C++ only (tests/lichii/local_map_floor_test.cpp). The calc thread's sample: coop_local_map_floor_game.h;
// the pad thread's glue: hookshot/src/coop_local_map_floor_pad.h.
#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace CoopLocalMapFloor {

// ---- The switch ----------------------------------------------------------------------------------------------------
enum class Mode : std::uint8_t { off, log, on };
inline Mode ModeFrom(const char* v) {
    if (v == nullptr || *v == '\0') return Mode::on;
    std::string s(v);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (s == "0" || s == "off" || s == "no" || s == "false") return Mode::off;
    if (s == "log") return Mode::log;
    return Mode::on;
}
inline const char* NameOf(Mode m) { return m == Mode::off ? "0" : m == Mode::log ? "log" : "on"; }
inline Mode TheMode() {
    static const Mode m = ModeFrom(std::getenv("LICHII_COOP_LOCAL_P2_MAP_FLOOR"));
    return m;
}

// ---- Buttons (Switch NpadButton bits, as hos_coop_pad and hos_coop_pad_read give them) -----------------------------
inline constexpr std::uint64_t kY = 1ull << 3;
inline constexpr std::uint64_t kPlus = 1ull << 10, kMinus = 1ull << 11;
inline constexpr std::uint64_t kUp = 1ull << 13, kDown = 1ull << 15;   // (the d-pad's; oot_menu.c "UP" / "DOWN")
inline constexpr int kSeats = 4;   // player 1 and the three extra local players

// ---- The floors (floors.txt) ---------------------------------------------------------------------------------------
inline constexpr int kMostFloors = 12;   // (the game's count is 1..12: oot_menu.c map_floors)
struct Floors {
    int lowest = 0;           // MapParam MinFloor (the game's count: 1F 0, B1 -1)
    std::vector<float> y;     // each floor's TransY, lowest floor first, rising
    bool tabs = true;         // false: a dungeon in kNoFloorTabs (no presses there, the probe line only)
    int Count() const { return static_cast<int>(y.size()); }
    int Top() const { return lowest + Count() - 1; }
    bool operator==(const Floors&) const = default;
};
using Table = std::map<std::string, Floors, std::less<>>;
// The dungeons whose MapParam has no MapMode (the game's own MapParam, read by rc2hud-8: the other 10 have MapMode 1).
// [inference] Their Map page shows no floor tabs, and the N64 original has no dungeon map for either. Floors are still
// read (the probe line says what the game shows there), but nothing is ever pressed in them (review 3, B4).
inline constexpr std::array<std::string_view, 2> kNoFloorTabs{"GerudoTrainingGround", "InsideGanonCastle"};
inline bool HasFloorTabs(std::string_view dungeon) {
    return std::find(kNoFloorTabs.begin(), kNoFloorTabs.end(), dungeon) == kNoFloorTabs.end();
}

// floors.txt: '#' comments; `dungeon <name> <lowest> <y> [<y> ...]` (lowest first, rising); `label` lines (the floor
// words, rc2hud-8's) are skipped here. Any other line, or a dungeon line that does not read, is counted in `bad`.
inline Table ParseFloors(std::string_view text, int* bad = nullptr) {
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
    const auto integer = [](std::string_view s, int& out) {
        const std::string c(s);
        char* end = nullptr;
        const long v = std::strtol(c.c_str(), &end, 10);
        if (end == c.c_str() || *end != '\0' || v < -kMostFloors || v > kMostFloors) return false;
        out = static_cast<int>(v);
        return true;
    };
    const auto real = [](std::string_view s, float& out) {
        const std::string c(s);
        char* end = nullptr;
        const float v = std::strtof(c.c_str(), &end);
        if (end == c.c_str() || *end != '\0' || !std::isfinite(v)) return false;
        out = v;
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
        if (w.empty() || w[0].front() == '#' || w[0] == "label") continue;
        if (w[0] == "dungeon" && w.size() >= 4 && w.size() - 3 <= static_cast<std::size_t>(kMostFloors)) {
            Floors f;
            bool ok = integer(w[2], f.lowest);
            for (std::size_t i = 3; ok && i < w.size(); i++) {
                float y = 0;
                ok = real(w[i], y) && (f.y.empty() || y > f.y.back());
                f.y.push_back(y);
            }
            if (ok && f.Top() <= kMostFloors) {
                f.tabs = HasFloorTabs(w[1]);
                t[std::string(w[1])] = std::move(f);
                continue;
            }
        }
        skipped++;
    }
    if (bad) *bad = skipped;
    return t;
}

// The scene's name without its era (_Child / _Adult at the end).
inline std::string_view Bare(std::string_view scene) {
    for (const std::string_view era : {std::string_view("_Child"), std::string_view("_Adult")})
        if (scene.size() > era.size() && scene.substr(scene.size() - era.size()) == era)
            return scene.substr(0, scene.size() - era.size());
    return scene;
}
// The floors of the dungeon `scene` is (its MapParam name: the scene's), null for any other place.
inline const Floors* Find(const Table& t, std::string_view scene) {
    if (scene.empty()) return nullptr;
    const auto it = t.find(Bare(scene));
    return it != t.end() ? &it->second : nullptr;
}

// The floor (the game's count: 1F 0) feet at height `y` are on: the highest floor whose TransY is at or below y; below
// the lowest floor's: the lowest (rc2hud-8's rule). None for no floors or a height that is not a number.
inline std::optional<int> FloorOf(const Floors& f, float y) {
    if (f.y.empty() || !std::isfinite(y)) return std::nullopt;
    std::size_t best = 0;
    for (std::size_t i = 0; i < f.y.size(); i++)
        if (y >= f.y[i]) best = i;
    return f.lowest + static_cast<int>(best);
}
// "1F", "2F", "B1" (the game's words: LayoutMsg/MapMenu_00 Floor_NN).
inline std::string FloorName(int floor) {
    return floor >= 0 ? std::to_string(floor + 1) + "F" : "B" + std::to_string(-floor);
}
// A feet height for the log: two decimals ("104.91"), "not read" for none.
inline std::string Height(float y) {
    if (!std::isfinite(y)) return "not read";
    char b[32];
    std::snprintf(b, sizeof b, "%.2f", static_cast<double>(y));
    return b;
}

// ---- The game's floors (the HUD screen's +0x1368: chosen, count, lowest) -------------------------------------------
struct GameFloors {
    int floor = 0, count = 0, lowest = 0;
    int Top() const { return lowest + count - 1; }
    bool operator==(const GameFloors&) const = default;
};
// From the three s32 words; none unless they make sense (oot_menu.c map_floors' test).
inline std::optional<GameFloors> GameFloorsFrom(const std::int32_t f[3]) {
    if (f == nullptr || f[1] < 1 || f[1] > kMostFloors || f[2] < -kMostFloors || f[2] > kMostFloors) return std::nullopt;
    GameFloors g{f[0], f[1], f[2]};
    if (g.floor < g.lowest || g.floor > g.Top()) return std::nullopt;
    return g;
}
inline bool Same(const Floors& t, const GameFloors& g) { return t.lowest == g.lowest && t.Count() == g.count; }

// ---- The calc thread's sample (coop_local_map_floor_game.h), for the pad thread ------------------------------------
struct Sample {
    bool p2 = false;                // a player 2 in play (the game's second Player, under Saria's puppet)
    std::string scene;              // the game's scene (one for both players)
    const Floors* floors = nullptr; // its dungeon's floors (into the table, which lives for the run), null: no dungeon
    float p1_y = NAN, p2_y = NAN;   // each player's feet
};
class Board {
public:
    void Set(const Sample& s) {
        std::lock_guard lock(m_);
        s_ = s, has_ = true;
    }
    void Clear() {
        std::lock_guard lock(m_);
        has_ = false;
    }
    // (no age limit: the world, and so both players, stand still while a menu is up)
    std::optional<Sample> Get() const {
        std::lock_guard lock(m_);
        return has_ ? std::optional<Sample>(s_) : std::nullopt;
    }

private:
    mutable std::mutex m_;
    Sample s_;
    bool has_ = false;
};
inline Board& TheBoard() {
    static Board b;
    return b;
}

// ---- Who opened the menu -------------------------------------------------------------------------------------------
// A seat's Plus or Minus pressed at most this long before the menu was seen up (the menu takes a moment to come up),
// or while it is up (Minus in the pause turns to the Map's panel), is the one the page is for: the last one pressed.
inline constexpr std::int64_t kOpenWindowMs = 3000;
class Opener {
public:
    // Every pad call: `open` a menu is up now; `pads[0]` player 1's own buttons (before any merge), `pads[k]` extra
    // player k's (none: no pad).
    void Step(bool open, std::int64_t now_ms, const std::array<std::optional<std::uint64_t>, kSeats>& pads) {
        for (std::size_t i = 0; i < pads.size(); ++i) {
            const std::uint64_t b = pads[i].value_or(0);
            if ((b & ~was_[i] & (kPlus | kMinus)) != 0) rise_ms_[i] = now_ms;
            was_[i] = b;
        }
        if (open && !open_) open_ms_ = now_ms;
        open_ = open;
    }
    // The seat whose page it is: the last Plus / Minus from kOpenWindowMs before the menu came up on; none: `lock`
    // (the pad router's menu owner, CoopLocalPad MenuOwner: 0..3) if it is one, else player 1 (0). -1: no menu up.
    int Owner(int lock = -1) const {
        if (!open_) return -1;
        int best = -1;
        std::int64_t best_ms = 0;
        for (std::size_t i = 0; i < rise_ms_.size(); ++i) {
            const std::int64_t at = rise_ms_[i];
            if (at != kNever && at >= open_ms_ - kOpenWindowMs && (best < 0 || at > best_ms)) {
                best = static_cast<int>(i);
                best_ms = at;
            }
        }
        if (best >= 0) return best;
        return lock >= 0 && lock < kSeats ? lock : 0;
    }
    bool Open() const { return open_; }

private:
    static constexpr std::int64_t kNever = INT64_MIN;
    std::array<std::uint64_t, kSeats> was_{};
    std::array<std::int64_t, kSeats> rise_ms_{kNever, kNever, kNever, kNever};
    bool open_ = false;
    std::int64_t open_ms_ = 0;
};

// ---- Our place's map or the World Map --------------------------------------------------------------------------------
// Y on the Map page turns it to the World Map and back ("Current Location"): an odd count of Y presses since the page
// came up is not our dungeon's floors (as CoopMapPage::PageWatch counts them).
struct PageWatch {
    bool shown = false, y_was = false, ours = true;
    bool Update(bool map_page, bool y_down) {
        if (!map_page) {
            shown = false, y_was = false, ours = true;
            return false;
        }
        if (!shown) {
            shown = true, ours = true, y_was = y_down;   // (a Y held as the page came up is not a press on it)
        } else if (y_down && !y_was) {
            ours = !ours;
        }
        y_was = y_down;
        return ours;
    }
};

// ---- The plan --------------------------------------------------------------------------------------------------------
inline constexpr std::int64_t kSettleMs = 450;   // the page's coming in, before the first press
inline constexpr std::int64_t kPressMs = 60, kGapMs = 90;   // (as oot_menu.c's floor clicks: 60 ms held, 150 ms apart)
inline constexpr std::int64_t kVerifyMs = 300;   // after the last press, before the page's floor is read again
inline constexpr int kTries = 2;                 // plans (the first and one retry)
// Two players whose feet are closer in height than this are on one floor, whatever the rule says (they straddle a
// floor's TransY: an entrance or a floor's edge); and her feet less than this under the page's floor's TransY are at
// that floor's edge (kept). [guess] Floors in floors.txt are 6.4 or more apart.
inline constexpr float kSameHeight = 0.5f;
// The pad side's log lines: at most this many per page show, and this many in a run.
inline constexpr int kLinesPerShow = 8, kLinesPerRun = 600;

struct In {
    std::int64_t now_ms = 0;
    Mode mode = Mode::on;
    bool shown = false;                    // the Map page is up, on our place's map (PageWatch)
    int owner = -1;                        // Opener::Owner (0 player 1, k extra player k)
    std::optional<GameFloors> game;        // the page's floors now (the HUD screen's)
    const Floors* floors = nullptr;        // our dungeon's floors (Sample::floors), null: no dungeon
    float p1_y = NAN, p2_y = NAN;          // each player's feet (player 2: the game's second Player, Saria's)
    bool players_dpad = false;             // a player holds d-pad up or down now (the pads, before our presses)
};
struct Out {
    std::uint64_t buttons = 0;             // ORed into player 1's pad word
    std::optional<std::string> log;        // a line to log
};

// The end of every probe line (review 2): both players' feet heights, so a round can see where they settled after a
// `place` and which branch of the gate ran (TEST-MATRIX D-B035b M7, M8).
inline std::string Feet(const In& in) {
    return " [feet y: player 1 " + Height(in.p1_y) + ", player 2 " + Height(in.p2_y) + "]";
}

class Planner {
public:
    enum class State : std::uint8_t { idle, settle, press, release, verify, done };
    Out Step(const In& in) {
        Out out;
        if (!in.shown) {
            state_ = State::idle;
            return out;
        }
        switch (state_) {
        case State::idle:
            state_ = State::settle, at_ = in.now_ms;
            break;
        case State::settle:
            if (in.players_dpad) {   // (review 1, S1: they browse the floors before it planned)
                out.log = "a player pressed the d-pad's up or down as the Map page came up: left to them";
                state_ = State::done;
                break;
            }
            if (in.now_ms - at_ < kSettleMs) break;
            Decide(in, out);
            if (out.log) *out.log += Feet(in);   // (review 2: where both stood, so M7 / M8 show which branch ran)
            break;
        case State::press:
            if (in.players_dpad) {
                out.log = "a player pressed the d-pad's up or down while the floors were being moved: left to them";
                state_ = State::done;
                break;
            }
            out.buttons = dir_;
            if (in.now_ms - at_ >= kPressMs) state_ = State::release, at_ = in.now_ms;
            break;
        case State::release:
            if (in.players_dpad) {
                out.log = "a player pressed the d-pad's up or down while the floors were being moved: left to them";
                state_ = State::done;
                break;
            }
            if (in.now_ms - at_ < kGapMs) break;
            at_ = in.now_ms;
            state_ = --left_ > 0 ? State::press : State::verify;
            break;
        case State::verify:
            if (in.players_dpad) {   // (review 1, S1: no retry over a player's own browsing)
                out.log = "a player pressed the d-pad's up or down after the presses: left to them";
                state_ = State::done;
                break;
            }
            if (in.now_ms - at_ < kVerifyMs) break;
            if (in.game && in.game->floor == want_) {
                out.log = "the Map page is on player " + std::to_string(owner_ + 1) + "'s floor " + FloorName(want_) +
                          " now (" + std::to_string(taps_) + " press" + (taps_ == 1 ? "" : "es") + ")";
                state_ = State::done;
            } else if (in.game && tries_ < kTries) {
                tries_++;
                Plan(in.game->floor, in.now_ms);
                out.log = "the Map page shows " + FloorName(in.game->floor) + " after the presses, not " +
                          FloorName(want_) + ": pressing again (try " + std::to_string(tries_) + ")";
            } else {
                out.log = "the Map page did not reach " + FloorName(want_) + " (shows " +
                          (in.game ? FloorName(in.game->floor) : std::string("no floors")) +
                          "): its floors may not take player 1's pad word here (left as it is)";
                state_ = State::done;
            }
            break;
        case State::done:
            break;
        }
        return out;
    }
    State Now() const { return state_; }
    int Want() const { return want_; }

private:
    void Plan(int from, std::int64_t now_ms) {
        const int steps = want_ - from;
        left_ = std::min(std::abs(steps), kMostFloors);
        dir_ = steps > 0 ? kUp : kDown;
        taps_ += left_;
        state_ = left_ > 0 ? State::press : State::verify;
        at_ = now_ms;
    }
    void Decide(const In& in, Out& out) {
        state_ = State::done;
        if (in.floors == nullptr || !in.game) return;   // (an area's map: no floors; or the game gave none)
        const GameFloors g = *in.game;
        const auto p1 = FloorOf(*in.floors, in.p1_y), p2 = FloorOf(*in.floors, in.p2_y);
        const auto name = [](const std::optional<int>& f) { return f ? FloorName(*f) : std::string("not read"); };
        std::string line = "the Map page came up (player " + std::to_string(in.owner + 1) + "'s menu) on " +
                           FloorName(g.floor) + " (floors " + FloorName(g.lowest) + " to " + FloorName(g.Top()) +
                           "); by the floor rule player 1 is on " + name(p1) +
                           (p1 ? (*p1 == g.floor ? " (agrees: the page opened on player 1's floor)"
                                                 : " (DIFFERS: the page did not open on player 1's floor)")
                               : std::string()) +
                           ", player 2 on " + name(p2);
        if (!Same(*in.floors, g)) {
            out.log = line + "; floors.txt has another floor table for this dungeon (" + FloorName(in.floors->lowest) +
                      " to " + FloorName(in.floors->Top()) + "): nothing done";
            return;
        }
        if (in.owner < 1) {
            out.log = line + "; player 1's menu: the game's floor kept";
            return;
        }
        // (her own floor: players 3 and 4 have no sample yet, so only player 2's menu is moved)
        if (in.owner != 1 || !p2) {
            out.log = line + "; no floor read for player " + std::to_string(in.owner + 1) + ": the game's floor kept";
            return;
        }
        // Press ONLY when the rule is trusted here and the players are apart (review 1, B1): the rule must agree with
        // the game for player 1 (the page opened on his rule floor), and she must be on another floor by the rule,
        // at another height. Else the game's floor is kept: at a floor-edge entrance (feet exactly at a floor's
        // TransY, e.g. ShadowTemple's B3 at 49.342) the rule can read both players a floor low, and pressing there
        // would move a right page to a wrong floor.
        const std::string kept = "; the game's floor kept";
        if (!in.floors->tabs) {   // (review 3, B4: no MapMode in MapParam; the line still says what the game shows)
            out.log = line + kept +
                      ": this dungeon's MapParam has no MapMode (no floor tabs [inference]): never pressed here";
            return;
        }
        if (*p2 == g.floor) {
            out.log = line + "; already on her floor";
            return;
        }
        if (!p1) {
            out.log = line + kept + ": no floor read for player 1, so the rule cannot be checked here";
            return;
        }
        if (*p1 == *p2) {
            out.log = line + kept + ": same floor as player 1 by the rule";
            return;
        }
        if (*p1 != g.floor) {
            out.log = line + kept + ": the rule DIFFERS from the game here";
            return;
        }
        if (std::fabs(in.p1_y - in.p2_y) < kSameHeight) {
            out.log = line + kept + ": both players stand at one height (a floor's edge)";
            return;
        }
        if (const std::size_t k = static_cast<std::size_t>(g.floor - g.lowest);
            k < in.floors->y.size() && in.p2_y < in.floors->y[k] && in.p2_y >= in.floors->y[k] - kSameHeight) {
            // (her feet a hair under the page's floor's height: an entrance at that floor's edge reads a floor low)
            out.log = line + kept + ": player 2 stands at the edge of the page's floor";
            return;
        }
        if (in.mode != Mode::on) {   // (the same decision, said and not done)
            const int steps = *p2 - g.floor;
            out.log = line + " (LICHII_COOP_LOCAL_P2_MAP_FLOOR=log: no presses; on, it would press the d-pad's " +
                      (steps > 0 ? "up " : "down ") + std::to_string(std::abs(steps)) + " time" +
                      (std::abs(steps) == 1 ? "" : "s") + " to " + FloorName(*p2) + ")";
            return;
        }
        want_ = std::clamp(*p2, g.lowest, g.Top());
        owner_ = in.owner;
        taps_ = 0;
        tries_ = 1;
        Plan(g.floor, in.now_ms);
        out.log = line + "; " + std::to_string(left_) + " press" + (left_ == 1 ? "" : "es") + " of the d-pad's " +
                  (dir_ == kUp ? "up" : "down") + " to " + FloorName(want_);
    }

    State state_ = State::idle;
    std::int64_t at_ = 0;
    int want_ = 0, left_ = 0, taps_ = 0, tries_ = 0, owner_ = 0;
    std::uint64_t dir_ = 0;
};

// ---- After a menu we pressed in closes: player 1's minimap floor (review 1, B2; TEST-MATRIX D-B035b M2c) ----------
// The floor we moved is the game's ONE HUD screen's, which also draws player 1's minimap. Once a menu in which we
// pressed has closed, the HUD screen's floor is read kCloseCheckMs[0] and kCloseCheckMs[1] after it and logged with
// player 1's floor by the rule: "his" = the game put his floor back; "NOT his" = his minimap may show hers (then the
// default must become log: BUILD-READY). Only lines, never a press (in play the d-pad uses items).
inline constexpr std::array<std::int64_t, 2> kCloseCheckMs{1500, 5000};
class CloseCheck {
public:
    void Arm() { armed_ = true, closed_ = false, next_ = 0; }
    bool Armed() const { return armed_; }
    // Every pad call: `menu_up` a menu or the Map page is up; `game` the HUD screen's floors now; `p1` player 1's floor
    // by the rule now (none: not read).
    std::optional<std::string> Step(bool menu_up, std::int64_t now_ms, const std::optional<GameFloors>& game,
                                    const std::optional<int>& p1) {
        if (!armed_) return std::nullopt;
        if (menu_up) {   // (still up, or opened again before the checks: wait for its close)
            closed_ = false, next_ = 0;
            return std::nullopt;
        }
        if (!closed_) closed_ = true, at_ = now_ms;
        if (next_ >= kCloseCheckMs.size() || now_ms - at_ < kCloseCheckMs[next_]) return std::nullopt;
        const std::int64_t after = kCloseCheckMs[next_++];
        if (next_ >= kCloseCheckMs.size()) armed_ = false;
        std::string line = "after the menu with our presses closed (" + std::to_string(after) + " ms): the HUD's floor ";
        if (!game) return line + "not read";
        line += "(player 1's minimap) is " + FloorName(game->floor);
        if (!p1) return line + ", player 1's floor by the rule not read";
        return line + (game->floor == *p1 ? " = his by the rule (" + FloorName(*p1) + "): put back"
                                          : ", NOT his by the rule (" + FloorName(*p1) +
                                                "): his minimap may show another floor (BUILD-READY: default to log)");
    }

private:
    bool armed_ = false, closed_ = false;
    std::size_t next_ = 0;
    std::int64_t at_ = 0;
};

}  // namespace CoopLocalMapFloor
