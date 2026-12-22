// SPDX-License-Identifier: GPL-3.0-or-later
// The character selector (Coop/PLAN-local-splitscreen.md, "Character selector (ChaoticSPARTAN1, 2026-11-15)"): on every co-op
// start each local player picks Link (and his tunic colour) or Saria, with their own pad, the last choice already
// chosen (one press keeps it), with a picture of the choice; the choice is kept with the co-op save, can be changed
// later from the co-op menu (Multiplayer tab, Character), and co-op saves carry a "Co-op" badge on the title.
//
// This file is the rules alone (no game, no files, no drawing), so the tests drive it. The module's side is
// coop_charselect_live.cpp; the choice itself goes to lichii/hook/coop_character.h, the shared API.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_character.h"

namespace CoopCharSelect {

using CoopCharacter::Character;
using CoopCharacter::Pick;

// --- The pad (Switch nn::hid::NpadButton bits, as hos_coop_pad and hos_coop_pad_read give them) ---
inline constexpr std::uint64_t kA = 1ull << 0;
inline constexpr std::uint64_t kB = 1ull << 1;
inline constexpr std::uint64_t kLeft = 1ull << 12;
inline constexpr std::uint64_t kUp = 1ull << 13;
inline constexpr std::uint64_t kRight = 1ull << 14;
inline constexpr std::uint64_t kDown = 1ull << 15;
inline constexpr std::uint64_t kStickLeft = 1ull << 16;
inline constexpr std::uint64_t kStickUp = 1ull << 17;
inline constexpr std::uint64_t kStickRight = 1ull << 18;
inline constexpr std::uint64_t kStickDown = 1ull << 19;

struct PadIn {
    std::uint64_t buttons = 0;
    std::int32_t lx = 0, ly = 0;   // the left stick, -32767..32767, up positive
};

enum class Dir : std::uint8_t { none, left, right, up, down };

// A pad's presses for the selector: A and B on their press, a direction on its press and again while held (after
// kRepeatFirstMs, every kRepeatMs). Buttons held when Arm is called count only once let go, so the A that opened the
// selector never also picks.
class Keys {
public:
    static constexpr std::uint64_t kRepeatFirstMs = 400;
    static constexpr std::uint64_t kRepeatMs = 160;
    static constexpr std::int32_t kStickPress = 16384;   // half way

    struct Out {
        bool a = false;
        bool b = false;
        Dir dir = Dir::none;
        bool any() const { return a || b || dir != Dir::none; }
    };
    void Arm(const PadIn& in);
    Out Step(const PadIn& in, std::uint64_t now_ms);

    static Dir DirOf(const PadIn& in);

private:
    std::uint64_t last_ = 0;     // (held at Arm: a press only once let go)
    Dir held_ = Dir::none;
    bool dir_masked_ = false;    // the direction held at Arm
    std::uint64_t next_ms_ = 0;
};

// Why the selector is up.
enum class Why : std::uint8_t {
    title_new,        // New Game pressed on the title with co-op on
    title_continue,   // Continue pressed on the title with co-op on
    menu,             // Character in the co-op menu (Multiplayer tab)
    join,             // a local player joined during play: only that player picks
};
// The title's buttons that start a game. The title has two orders (OpenTitle.module.ainb asks SeqQueryIsExistSave):
//  - no save yet: Pa_Button_00 "0000" New Game, Pa_Button_01 "0002" Options; Pa_Button_02 "0001" Continue is hidden
//    (a guest's AutoLoad shows it for the host's save, coop_title.cpp);
//  - a save on this account: Continue first, then New Game, then Options. Round M10a (2026-11-17): Continue at the
//    top with the cursor on it, the title's focus on button 0, and its A went on to the load box, but the selector
//    said "New Game". [guess] New Game is button 1 and Options button 2 there (the order shown, top to bottom).
// `continue_first`: the account has a save (a slot_NN with its progress.sav). Options never opens the selector.
// LICHII_COOP_CHARSELECT_CONTINUE_FIRST=0: the first order always (as before round M10a's fix).
inline constexpr int kNewGameButton = 0;
inline constexpr int kContinueButton = 2;
inline constexpr int kContinueFirstButton = 0;   // with a save: Continue
inline constexpr int kNewGameSecondButton = 1;   // with a save: New Game [guess]
inline std::optional<Why> StartOf(int focused_button, bool continue_first = false) {
    if (continue_first) {
        if (focused_button == kContinueFirstButton) return Why::title_continue;
        if (focused_button == kNewGameSecondButton) return Why::title_new;
        return std::nullopt;
    }
    if (focused_button == kNewGameButton) return Why::title_new;
    if (focused_button == kContinueButton) return Why::title_continue;
    return std::nullopt;
}

enum class Row : std::uint8_t { character, tunic };

// One player's part of the selector.
struct Panel {
    int seat = 0;          // CoopCharacter's seat: 0 player 1, k the local extra player k
    Pick pick;
    Row row = Row::character;
    bool ready = false;
    bool operator==(const Panel&) const = default;
};

class Selector {
public:
    enum class Result : std::uint8_t { none, changed, ready, unready, done, cancelled };

    // Opens for these players, each with the pick shown first (the last choice). Not done before every one is ready.
    void Open(Why why, std::vector<Panel> panels);
    bool open() const { return open_; }
    Why why() const { return why_; }
    const std::vector<Panel>& panels() const { return panels_; }
    const Panel* PanelOf(int seat) const;
    bool Has(int seat) const { return PanelOf(seat) != nullptr; }
    // A player's presses:
    //  - Left / Right change the row's value (Link or Saria; the tunic's colour, round the list);
    //  - Up / Down go between the rows (the tunic row only for Link);
    //  - A: ready (done once every player is); B: not ready again, or, on player 1's panel before it is ready (and
    //    never for a join), closes with nothing chosen (`cancelled`).
    Result Press(int seat, const Keys::Out& k);
    // A player is gone (their pad, or they left local co-op): their panel goes; done when the rest are ready, closed
    // (`cancelled`) when no panel is left.
    Result Drop(int seat);
    // A player came while it is open (local co-op, player 2 joined): a panel for them.
    void Add(const Panel& panel);
    // What was chosen (after `done`); closes.
    std::vector<Panel> Take();
    void Close() { open_ = false, panels_.clear(); }

private:
    bool AllReady() const;
    bool open_ = false;
    Why why_ = Why::menu;
    std::vector<Panel> panels_;
};

// The next value of a row, `step` (+1 / -1) round its list.
Pick Turn(const Pick& p, Row row, int step);

// --- The record kept with the co-op save: coop-characters.ini in the save folder (beside slot_NN) ---
//   last.p1 = link blue        the last choice of player 1 (any save)
//   slot_00.p1 = link blue     the choice made for that save slot (a co-op save: it was played in co-op)
//   slot_00.p2 = saria
inline constexpr const char* kRecordFile = "coop-characters.ini";
std::string RecordKey(const std::optional<std::string>& slot, int seat);
// The pick shown first: the slot's own, else the last choice, else nothing.
std::optional<Pick> Recorded(std::string_view text, const std::optional<std::string>& slot, int seat);
// The text with the pick written as the last choice and (with a slot) as that slot's.
std::string Remember(std::string_view text, const std::optional<std::string>& slot, int seat, const Pick& p);
// A slot is a co-op save when the record has a choice for it.
bool IsCoopSave(std::string_view text, std::string_view slot);
// The characters of a co-op save, player 1 first (players with no record left out).
std::vector<Pick> SaveCharacters(std::string_view text, std::string_view slot);
// With nothing recorded: player 1 is Link in the tunic they wear (CoopLook's, "" the game's green); player k + 1 is
// Link in their player number's colour (1 blue, 2 red, 3 green, 4 yellow: coop::protocol::slot_color).
Pick DefaultFor(int seat, std::string_view worn_tunic);

// A save slot's folder and its progress.sav's write time (any clock, the same for both lists).
struct SlotTime {
    std::string slot;   // "slot_00"
    std::int64_t time = 0;
    bool operator==(const SlotTime&) const = default;
};
// The slot written most lately (Continue's likely file), nothing when there is none.
std::optional<std::string> Newest(const std::vector<SlotTime>& now);
// The choice of the seats that waits for the save the game writes next (Watch): `later` joins it, a seat's later
// choice over its earlier one (player 2 picking after player 1 chose at the title keeps player 1's choice).
std::vector<Panel> MergePicks(const std::vector<Panel>& earlier, const std::vector<Panel>& later);
// The slot the game wrote since `before` (the save being played: the game saves at every door): one that is new or
// newer, the newest of those. Nothing while none changed.
std::optional<std::string> PlayedSlot(const std::vector<SlotTime>& before, const std::vector<SlotTime>& now);

// --- The title: when the selector opens and when the start goes on ---
// Each pad poll on the title (hos_coop_pad): the player's own presses come in first, then AutoLoad's (a join presses
// Continue for the player; coop_title_menu.h AutoLoad), so a selector up holds both back.
class TitleGate {
public:
    static constexpr std::uint64_t kPressMs = 120;       // the A put in for the player after they picked
    static constexpr std::uint64_t kGoneMs = 1500;       // the title away this long: the next visit asks again

    struct In {
        bool title_up = false;
        int focused = -1;         // the title's focused button
        bool coop_on = false;
        std::uint64_t now_ms = 0;
        bool continue_first = false;   // the title shows Continue first (StartOf)
    };
    // A new A on the title (the player's, or AutoLoad's when `by_auto`): whether it opens the selector (and is held
    // back). Not while a start already went through on this visit of the title.
    std::optional<Why> OnA(const In& in, bool by_auto);
    // Each poll: the title's state (a long absence ends the visit).
    void See(const In& in);
    // The selector is done: the start goes on. The player's own A is put in again (once they let A go) for kPressMs;
    // AutoLoad's comes again by itself.
    void Done(bool by_auto, std::uint64_t now_ms);
    // Closed with B: the title as it was, nothing put in.
    void Cancelled() { pending_ = false, pressing_ = false; }
    // Whether to put an A in on this poll. `a_held_raw`: the player holds A now (it must be let go first).
    bool PressNow(bool a_held_raw, std::uint64_t now_ms);
    bool cleared() const { return cleared_; }

private:
    bool cleared_ = false;      // a start went through on this visit
    bool pending_ = false;      // an A to put in once A is let go
    bool pressing_ = false;
    std::uint64_t press_from_ = 0;
    std::uint64_t gone_since_ = 0;
    bool was_up_ = false;
};

// --- Drawing's layout (the module draws it: coop_charselect_live.cpp) ---
struct Box {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float w() const { return x1 - x0; }
    float h() const { return y1 - y0; }
};
// The 16:9 picture inside a width x height window (the game's 1280 x 720 units: u pixels each).
struct Picture {
    float left = 0, top = 0, width = 0, height = 0, u = 1;
};
Picture PictureOf(float width, float height);
// Where the players' panels go: one alone in the middle; two or more side by side in the picture, each in its
// player's view when the views are split (`views`: 0 none, else each player's view rectangle by seat order,
// as fractions of the window).
std::vector<Box> PanelBoxes(float width, float height, std::size_t count, const std::vector<Box>& views = {});
// The Co-op badge on the title: bottom left, over the "(-) Multiplayer" line.
Box BadgeBox(float width, float height);

// A Link tunic picture in another colour: every green texel (the tunic) takes the colour, each as bright against the
// green's average as it was, so the folds stay; the rest stays. `rgba` w*h*4 straight alpha. Green: unchanged.
void Recolour(std::vector<std::uint8_t>& rgba, std::uint32_t rgb);

}  // namespace CoopCharSelect
