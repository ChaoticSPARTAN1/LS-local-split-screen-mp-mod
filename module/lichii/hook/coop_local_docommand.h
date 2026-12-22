// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: each player's own action button prompt ("A Talk", "A Open", "A Check"...: the game's DoCommand_00) in
// their own half, for their own Link. Credit: ChaoticSPARTAN1. Stream rc2hud-10 (HUD-INVENTORY H17, ledger B036).
//
// What the game does (read from its code, build e0f3ccfa, 2026-11-21; main = guest 0x80020000):
//  - Every Player has an action component: [[actor + 0x270] + 0x358] (its actor back at +0x18). Each frame the Player's
//    update (main+0x2e73160, called from the actor's component update main+0x2c1d740) clears the component's command
//    word (+0x1850, u32), works out what A would do now (main+0x203b70 writes +0x1850: an NPC to talk to, a chest, a
//    sign...), and then:
//      command 0                       -> main+0x444a90 (source 0): the prompt screen is closed if it was ours;
//      command in the Player's own set -> main+0x340bdf0 (command, source 0): the ONE DoCommand_00 screen is set to it.
//    Unless a game-wide gate is up ([[main+0x4e94840] + 0x68] != 0): then no Player sets a prompt. That gate is the
//    game's "an event is running" flag, the one the module already reads (PlayerReader::read_event_running,
//    Game::StepAway's cutscene_): one fact, read here both ways.
//  - main+0x340bdf0 turns the command into a DoCommand_00.msbt label (its jump table, decoded below: kCommands) and
//    shows "A <word>"; the screen remembers the source (+0x2e0). The game's own logic nodes (.ainb) set it too (main+0x28f8500, source 1).
//  - The command enum (37 values, reflected names at guest 0x83f0dc90 and 0x83f0de20, joined by main+0xe6f010):
//    None Talk Awake Lift OpenDoor OpenShutter OpenTreasureBox PickUp Take Sleep Check Buy Ride PullOut Crawl Grab
//    BringAlong UseBeansHole Catch PutIn OpenForEvent Rematch Touch GrabSword OpenChainLock BlueFireTarget FatalBlow
//    BlueFishTarget DiggingHoleTour | TalkOnRide Climb Hang Have Open CheckOnRide GrabForPushOnly Dive.
//
// Why split screen showed it wrong (B036): in split both Players run that update, at the same time on different
// threads (coop_local_pad.h). Player 1 next to a Kokiri sets "Talk"; player 2, next to nothing, closes the same screen a
// moment later. So player 1's half blinks or loses his prompt, it shows player 2's prompt when she is the one next to
// something, and player 2's half never has one (the game has one screen, fitted into player 1's half).
//
// What this file does, only while the views are split and player 2 is in play (LICHII_COOP_LOCAL_DOCMD=0, or the
// routing table's LICHII_COOP_LOCAL_UIROUTE_DOCMD=0 / LICHII_COOP_LOCAL_UIROUTE=0, coop_local_route.h: none of it, as
// before; LICHII_COOP_LOCAL_P2HUD=0 too, because the sample and the draw ride on player 2's HUD):
//  - Each player's prompt comes from that player's OWN action component (the command word above), sampled with the
//    rest of the HUD (10 a second). Event running or the game's gate up: none, as the game does.
//  - The game's DoCommand_00 canvas is hidden while split (LICHII_COOP_LOCAL_DOCMD_HIDE, below) and the module draws each
//    player's prompt in their own half: the game's art (DoCommandBase_00 bar, DoCommandSubBase_00 button, KeyTexFont
//    letters: the HUD pack's docmd-bar.png, docmd-button.png, key-a/b/x/y.png), the game's words (docommand.json from
//    LayoutMsg/DoCommand_00.msbt) and the game's font, at the game's own place (N_PosType_00, measured on the
//    full-picture still sak13 go-castle-gate-kid).
//  - Fail-open: the game's screen is left as it was (player 1's half) and nothing is hidden when a player's command
//    cannot be read (the component chain does not lead back to its actor), and unless the draw side has just said
//    that it can draw each player's own prompt (Art below: the pack's art and words, a look, a pack folder, a view
//    for each player). A draw side that never ran, said no, or stopped coming hides nothing.
//    The same when player 1's prompt is one the pack has no word for (WordMask below): his stays the game's.
//  - A quick swap carousel over a half: the module's prompt stays out of that half (rc2ui-hud's CarouselBoard).
//  - Same mechanism as rc2ui-hud's control guides (coop_local_guides.h): one game screen with two writers is hidden
//    with the guides' kHidden fit and drawn per player by the module; HideWorks and the carousel gate are shared.
//
// Switches (read once):
//   LICHII_COOP_LOCAL_DOCMD=0         off: the game's one prompt in player 1's half, none in player 2's (RC2).
//   LICHII_COOP_LOCAL_DOCMD_HIDE      unset/always: the game's prompt is hidden for the whole split, both drawn by the
//                                     module (0 blink frames by construction). differ (or 0): hidden only while the
//                                     two players' prompts differ; while they match the game's stays in player 1's half.
//   LICHII_COOP_LOCAL_DOCMD_GATE=0    neither read of the game's event flag blanks a prompt (a prompt is drawn
//                                     whenever the command is set). A probe for a build where the flag moved.
//   LICHII_COOP_LOCAL_DOCMD_FAINT=0   no faint B / X / Y letters around the A button (the game shows them with it).
//   LICHII_COOP_LOCAL_DOCMD_PROVE=0   the game's prompt is hidden from the start. Default: only after a command word was
//                                     read as a real prompt (1..36) once since the game started, so a word that never
//                                     reads right (another game build) can never take player 1's prompt away.
//
// Standard C++ only, so the tests build it (tests/lichii/local_docommand_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"

namespace CoopLocalDoCommand {

// (also off with the routing's master switch and with the prompt's switch in its table, coop_local_route.h: the same
// names as CoopLocalRoute::kMaster and SwitchOf("DOCMD"), the tests hold them together. Never the view manager's
// LICHII_COOP_LOCAL_ROUTE: that is the split renderer's route word.)
inline constexpr const char* kSwitch = "LICHII_COOP_LOCAL_DOCMD";
inline constexpr const char* kRouteMaster = "LICHII_COOP_LOCAL_UIROUTE";
inline constexpr const char* kRouteSwitch = "LICHII_COOP_LOCAL_UIROUTE_DOCMD";
inline bool On(const char* value = std::getenv(kSwitch), const char* route = std::getenv(kRouteMaster),
               const char* route_docmd = std::getenv(kRouteSwitch)) {
    return !CoopLocalHud::Off(value) && !CoopLocalHud::Off(route) && !CoopLocalHud::Off(route_docmd);
}
inline bool GateOn(const char* value = std::getenv("LICHII_COOP_LOCAL_DOCMD_GATE")) { return !CoopLocalHud::Off(value); }
inline bool FaintOn(const char* value = std::getenv("LICHII_COOP_LOCAL_DOCMD_FAINT")) { return !CoopLocalHud::Off(value); }
inline bool ProveOn(const char* value = std::getenv("LICHII_COOP_LOCAL_DOCMD_PROVE")) { return !CoopLocalHud::Off(value); }

enum class HideMode : std::uint8_t { differ, always };
inline HideMode HideModeOf(const char* value = std::getenv("LICHII_COOP_LOCAL_DOCMD_HIDE")) {
    if (value != nullptr && (std::strcmp(value, "0") == 0 || std::strcmp(value, "differ") == 0)) return HideMode::differ;
    return HideMode::always;
}
inline const char* NameOf(HideMode m) { return m == HideMode::differ ? "differ" : "always"; }

// The game's prompt screen (coop_local_hud_anchor.h kScreens: DoCommand_00).
inline constexpr std::uint64_t kDoCommand = 0x84c05a50;

// ---- The game's data ------------------------------------------------------------------------------------------------
namespace addr {
inline constexpr std::uint64_t kActorComponents = 0x270;   // actor -> its component table (as coop_colors.h)
inline constexpr std::uint64_t kActionComponent = 0x358;   // table -> the Player's action component
inline constexpr std::uint64_t kComponentActor = 0x18;     // component -> its actor
inline constexpr std::uint64_t kCommand = 0x1850;          // component -> u32 command (0..36)
inline constexpr std::uint64_t kGateVar = 0x4e94840;       // main + this: the game-wide gate's object (a pointer; the event manager)
inline constexpr std::uint64_t kGateField = 0x68;          // that object + this: u64, not 0 = an event runs, no Player prompt
}  // namespace addr

// One command: its name in the game's enum, the DoCommand_00.msbt label main+0x340bdf0 shows for it (nullptr: it shows
// nothing; a label without a word in the game's text shows nothing either), and whether the Player's own update sets
// it (main+0x2e73160's mask 0x1cf1edffce). The others are set by the game's own logic nodes (doors, held things); a player's
// command word still names them, so they are drawn for that player too [inference: the round checks a door, G12].
struct Command {
    const char* name;
    const char* label;
    bool player_set;
};
inline constexpr int kCount = 37;
inline constexpr std::array<Command, kCount> kCommands{{
    {"None", nullptr, false},           {"Talk", "Talk", true},
    {"Awake", "Awake", true},           {"Lift", "Have", true},
    {"OpenDoor", "Open", false},        {"OpenShutter", "Open", false},
    {"OpenTreasureBox", "Open", true},  {"PickUp", "PickUp", true},
    {"Take", "Take", true},             {"Sleep", "Sleep", true},
    {"Check", "Check", true},           {"Buy", "Buy", true},
    {"Ride", "Ride", true},             {"PullOut", "PullOut", true},
    {"Crawl", "Crawl", true},           {"Grab", "Grab", true},
    {"BringAlong", "BringAlong", true}, {"UseBeansHole", nullptr, false},
    {"Catch", "Catch", true},           {"PutIn", "PutIn", true},
    {"OpenForEvent", "Open", false},   {"Rematch", "Rematch", true},
    {"Touch", "Touch", true},           {"GrabSword", "GrabSword", true},
    {"OpenChainLock", "Open", true},    {"BlueFireTarget", nullptr, false},
    {"FatalBlow", "FatalBlow", false},  {"BlueFishTarget", nullptr, false},
    {"DiggingHoleTour", "DiggingHoleTour", true},
    {"TalkOnRide", "Talk", true},       {"Climb", nullptr, true},
    {"Hang", "Hang", true},             {"Have", "Have", false},
    {"Open", "Open", false},            {"CheckOnRide", "Check", true},
    {"GrabForPushOnly", "GrabForPushOnly", true},
    {"Dive", "Dive", true},
}};
inline constexpr std::uint64_t kPlayerSetMask = 0x1cf1edffceull;   // (main+0x2e73f54: the same set, as the game has it)

inline const char* NameOfCommand(int c) { return c >= 0 && c < kCount ? kCommands[static_cast<std::size_t>(c)].name : "?"; }
inline const char* LabelOf(int c) { return c > 0 && c < kCount ? kCommands[static_cast<std::size_t>(c)].label : nullptr; }

// Reads one guest range (the module's GameMemory, or a test's map).
using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;

// Why a command was not read (for the log).
enum class Miss : std::uint8_t { none, no_actor, no_table, no_component, not_its_actor, no_word, out_of_range };
inline const char* NameOf(Miss m) {
    switch (m) {
    case Miss::no_actor: return "no Link";
    case Miss::no_table: return "no component table";
    case Miss::no_component: return "no action component";
    case Miss::not_its_actor: return "the component is not this Link's (address changed?)";
    case Miss::no_word: return "the command word did not read";
    case Miss::out_of_range: return "a command out of the game's 37";
    default: return "read";
    }
}

// A player's command word: [[[actor + 0x270] + 0x358] + 0x1850], checked by the component's way back to its actor.
inline std::optional<int> ReadCommand(std::uint64_t actor, const ReadFn& read, Miss* why = nullptr) {
    const auto miss = [why](Miss m) -> std::optional<int> {
        if (why != nullptr) *why = m;
        return std::nullopt;
    };
    if (actor == 0 || !read) return miss(Miss::no_actor);
    std::uint64_t table = 0, comp = 0, back = 0;
    if (!read(actor + addr::kActorComponents, &table, 8) || table == 0) return miss(Miss::no_table);
    if (!read(table + addr::kActionComponent, &comp, 8) || comp == 0) return miss(Miss::no_component);
    if (!read(comp + addr::kComponentActor, &back, 8) || back != actor) return miss(Miss::not_its_actor);
    std::uint32_t c = 0;
    if (!read(comp + addr::kCommand, &c, 4)) return miss(Miss::no_word);
    if (c >= static_cast<std::uint32_t>(kCount)) return miss(Miss::out_of_range);
    if (why != nullptr) *why = Miss::none;
    return static_cast<int>(c);
}

// The game-wide gate (the event flag, as the Player's own update reads it): up (no Player prompt), down, or not read
// (nothing: counts as down, fail-open).
inline std::optional<bool> ReadGate(std::uint64_t main_base, const ReadFn& read) {
    if (main_base == 0 || !read) return std::nullopt;
    std::uint64_t obj = 0, v = 0;
    if (!read(main_base + addr::kGateVar, &obj, 8)) return std::nullopt;
    if (obj == 0) return false;
    if (!read(obj + addr::kGateField, &v, 8)) return std::nullopt;
    return v != 0;
}

// ---- What each player sees ------------------------------------------------------------------------------------------
// A prompt: 0 none, 1..36 a command with a label, kUnknown the command was not read.
inline constexpr int kUnknown = -1;

// `event`: an event is running (the game's HUD is away; the picture goes whole), by the module's own read. `gate`: the
// game-wide gate is up, by the Player update's read. Both read the same flag; either one blanks the prompt.
inline int PromptOf(bool event, bool gate, std::optional<int> command) {
    if (event) return 0;
    if (!command) return kUnknown;
    if (gate) return 0;
    return LabelOf(*command) != nullptr ? *command : 0;
}

// A prompt shows at once (the game's does) and changes or goes only after kSteadySamples samples in a row that are
// not it, so a one-sample gap (the game clears the word each frame before it works it out again) never blinks it. It
// then becomes the last real prompt seen in those samples, or none when there was none: a new prompt that itself
// reads with gaps (Open, none, Open...) still takes over (review S5: it used to keep the old one for as long as the
// new one alternated). An unknown counts at once (fail-open: the game's screen comes back).
inline constexpr int kSteadySamples = 2;
class Steady {
public:
    int Step(int seen) {
        if (seen == now_) return away_ = 0, next_ = 0, now_;
        if (seen == kUnknown || now_ == 0 || now_ == kUnknown) return now_ = seen, away_ = 0, next_ = 0, now_;
        if (seen > 0) next_ = seen;
        if (++away_ >= kSteadySamples) now_ = next_, away_ = 0, next_ = 0;
        return now_;
    }
    int Now() const { return now_; }
    void Reset() { now_ = next_ = 0, away_ = 0; }

private:
    int now_ = 0, next_ = 0, away_ = 0;   // next_: the last real prompt seen while away from now_
};

struct Plan {
    bool hide_game = false;   // the game's DoCommand_00 canvas is fitted to nothing
    int p1 = 0;               // drawn by the module in player 1's half (only while hide_game)
    int p2 = 0;               // drawn by the module in player 2's half
    bool operator==(const Plan&) const = default;
};
// `have_art`: the draw side has just said it can draw a prompt (Art::Can below: never "assumed"; a draw side that has
// not looked yet, said no, or stopped coming means no). `proven`: a command word has been read as a real prompt at
// least once (Proven below); until then nothing is hidden. `p1_can`: the draw side can draw player 1's too (Art::CanP1:
// he has a view); not: his stays the game's.
inline Plan PlanFor(bool on, bool have_art, int p1, int p2, HideMode mode = HideMode::always, bool proven = true,
                    bool p1_can = true) {
    Plan p;
    if (!on || !have_art) return p;
    const auto drawn = [](int c) { return c > 0 ? c : 0; };
    if (p1 == kUnknown || p2 == kUnknown || !proven || !p1_can) {   // (fail-open: the game's as before; hers still drawn when known)
        p.p2 = drawn(p2);
        return p;
    }
    p.hide_game = mode == HideMode::always || p1 != p2;
    p.p1 = p.hide_game ? drawn(p1) : 0;
    p.p2 = drawn(p2);
    return p;
}

// Whether the command word is live: one read of a real prompt (1..36) from either player proves it, for good.
class Proven {
public:
    bool Step(std::optional<int> c1, std::optional<int> c2) {
        if ((c1 && *c1 > 0 && *c1 < kCount) || (c2 && *c2 > 0 && *c2 < kCount)) yes_ = true;
        return yes_;
    }
    bool Yes() const { return yes_; }

private:
    bool yes_ = false;
};

// The calc thread's plan for the HUD site (same thread) and the draw thread. Stale after kStaleMs: nothing hidden.
class Board {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    static std::int64_t NowMs() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void Set(const Plan& p, std::int64_t now_ms = NowMs()) {
        const auto c = [](int v) { return static_cast<unsigned>(std::clamp(v, 0, 63)); };
        bits_.store((p.hide_game ? 1u : 0u) | (c(p.p1) << 1) | (c(p.p2) << 7), std::memory_order_relaxed);
        at_.store(now_ms, std::memory_order_relaxed);
    }
    void Clear() { at_.store(0, std::memory_order_relaxed); }
    std::optional<Plan> Get(std::int64_t now_ms = NowMs()) const {
        const std::int64_t at = at_.load(std::memory_order_relaxed);
        if (at == 0 || now_ms - at > kStaleMs || now_ms < at) return std::nullopt;
        const unsigned b = bits_.load(std::memory_order_relaxed);
        Plan p;
        p.hide_game = (b & 1u) != 0;
        p.p1 = static_cast<int>((b >> 1) & 0x3Fu);
        p.p2 = static_cast<int>((b >> 7) & 0x3Fu);
        return p;
    }
    // The HUD site: the game's prompt screen is to be hidden now.
    bool HidesGame(std::uint64_t vtable, std::int64_t now_ms = NowMs()) const {
        if (vtable != kDoCommand) return false;
        const auto p = Get(now_ms);
        return p && p->hide_game;
    }

private:
    std::atomic<unsigned> bits_{0};
    std::atomic<std::int64_t> at_{0};
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

// ---- Whether the draw side can draw the prompts (the fail-safe's other half) ----------------------------------------
// The draw thread says it each frame it gets as far as the prompts; the calc thread's sample reads it. The game's
// prompt is hidden only while the last word is a fresh yes. Everything else leaves the game's prompt alone (review 1,
// B2: "not looked yet" used to count as yes, and nothing took a yes back):
//  - never said: no HUD draw call has reached the prompts yet (no HUD pack folder: its pack block is skipped for the
//    whole run; or this Hookshot never calls it);
//  - said no: no prompt art or words in the pack, no game look, no view for player 2;
//  - a yes older than kStaleMs: the draw side stopped coming (the HUD draw returns early for a reason of its own).
// While the picture is whole (an event, a menu) the draw side keeps a yes alive (Keep), so the first sample after the
// views split again still hides: no flash of the game's one prompt in player 1's half.
class Art {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    enum : int { kNotLooked = -1, kNone = 0, kThere = 1, kP2Only = 2 };
    // `can`: a prompt can be drawn now. `p1`: player 1's too (he has a view); not: only player 2's is drawn and the
    // game's own prompt stays.
    void Say(bool can, bool p1 = true, std::int64_t now_ms = Board::NowMs()) {
        state_.store(!can ? kNone : p1 ? kThere : kP2Only, std::memory_order_relaxed);
        at_.store(now_ms, std::memory_order_relaxed);
    }
    // A frame on which no prompt is due (the picture is whole): a yes stays a yes. Never makes one.
    void Keep(std::int64_t now_ms = Board::NowMs()) {
        if (state_.load(std::memory_order_relaxed) > kNone) at_.store(now_ms, std::memory_order_relaxed);
    }
    int State() const { return state_.load(std::memory_order_relaxed); }
    bool Fresh(std::int64_t now_ms = Board::NowMs()) const {
        const std::int64_t at = at_.load(std::memory_order_relaxed);
        return at != 0 && now_ms >= at && now_ms - at <= kStaleMs;
    }
    bool Can(std::int64_t now_ms = Board::NowMs()) const { return State() > kNone && Fresh(now_ms); }
    bool CanP1(std::int64_t now_ms = Board::NowMs()) const { return State() == kThere && Fresh(now_ms); }
    // For the log: why the game's prompt is not hidden (Lack::none while Can and CanP1).
    enum class Lack : std::uint8_t { none, not_looked, cannot, stale, no_p1 };
    Lack Why(std::int64_t now_ms = Board::NowMs()) const {
        const int s = State();
        if (s == kNotLooked) return Lack::not_looked;
        if (s == kNone) return Lack::cannot;
        if (!Fresh(now_ms)) return Lack::stale;
        return s == kP2Only ? Lack::no_p1 : Lack::none;
    }
    static const char* NameOf(Lack l) {
        switch (l) {
        case Lack::not_looked: return "the draw side has not said it can draw a prompt: no HUD pack folder, or its HUD draw has not run yet";
        case Lack::cannot: return "the draw side cannot draw a prompt: no prompt art or words in the HUD pack, no game look, or no view";
        case Lack::stale: return "the draw side has not drawn for a second";
        case Lack::no_p1: return "the draw side has no view for player 1";
        default: return "";
        }
    }
    void Reset() { state_.store(kNotLooked, std::memory_order_relaxed), at_.store(0, std::memory_order_relaxed); }

private:
    std::atomic<int> state_{kNotLooked};
    std::atomic<std::int64_t> at_{0};
};
inline Art& TheArt() {
    static Art art;
    return art;
}

// ---- A command the module has no word for (review 1, S2) ------------------------------------------------------------
// The pack's words come from the game's own DoCommand_00.msbt; six commands' labels have no word there (Awake, PickUp,
// Sleep, Buy, Catch, Rematch: whether the game ever shows them is not known). The module cannot draw such a prompt,
// so for player 1 it counts as "not read": the game's own prompt stays, as in RC2. Player 2's half has none either
// way. The draw side sets the mask when it reads the pack's words (bit c: command c has a word); 0 until then.
inline std::atomic<std::uint64_t>& WordMask() {
    static std::atomic<std::uint64_t> mask{0};
    return mask;
}
inline std::uint64_t MaskOf(const std::function<bool(const char* label)>& has_word) {
    std::uint64_t mask = 0;
    for (int c = 1; c < kCount; c++)
        if (const char* l = LabelOf(c); l != nullptr && has_word && has_word(l)) mask |= std::uint64_t{1} << c;
    return mask;
}
inline bool HasWord(int prompt, std::uint64_t word_mask) {
    return prompt > 0 && prompt < kCount && ((word_mask >> prompt) & 1u) != 0;
}
// Player 1's prompt as the plan takes it.
inline int P1ForPlan(int p1, std::uint64_t word_mask) { return p1 > 0 && !HasWord(p1, word_mask) ? kUnknown : p1; }

// ---- Where a prompt goes --------------------------------------------------------------------------------------------
// In the game's 3840 x 2160 layout (y down from the top left here), in the HUD box at the bottom middle of the view
// (coop_local_hud_anchor.h: the box the game's DoCommand_00 is fitted into). DoCommand_00's N_PosType_00 is at
// (+234, -660) from the middle: the middle of the button cross. On the full-picture still sak13 go-castle-gate-kid
// (1920 x 1080, half a unit per pixel) the A button is under it: its middle at (1076, 911) = cross + (0, +80) units, the
// faint X left, B right, Y above it at 80 units; the white button 45 units round, its dark rim 64; "Talk" from 64 units
// right of the button's middle, 64 units high; the dark bar 102 units high from 64 left of the button's middle, fading
// out about 336 to its right (the bar picture's own alpha: 460 x 160 units, 29 units of edge).
inline constexpr float kLayoutW = 3840.0f, kLayoutH = 2160.0f;
inline constexpr float kCrossX = 234.0f, kCrossY = 660.0f, kStep = 80.0f;
inline constexpr float kFaceR = 45.0f, kRimR = 64.0f, kKeyHalf = 40.0f, kFaintHalf = 34.0f;
inline constexpr float kBarLeft = 93.0f, kBarW = 460.0f, kBarH = 160.0f, kBarTail = 140.0f;
inline constexpr float kTextX = 64.0f, kTextPx = 64.0f;

struct Laid {
    CoopLocalHud::Box bar, rim, face, key;   // key: the A letter on the button
    float text_x = 0, text_y = 0, text_px = 0;
    std::string word;
    std::array<std::pair<char, CoopLocalHud::Box>, 3> faint{};   // B, X, Y around the cross
};
using WidthFn = std::function<float(const std::string&, float)>;
// `word`: the game's word for the prompt; `width(s, px)`: how wide the font draws it (nothing: the bar keeps its size).
inline std::optional<Laid> Lay(const CoopLocalHud::Box& view, float whole_w, float whole_h, const std::string& word,
                               const WidthFn& width = {}) {
    using namespace CoopLocalHudAnchor;
    if (word.empty()) return std::nullopt;
    const CoopLocalHud::Box box = AnchoredBox(view, whole_w, whole_h, Anchor{V::Bottom, H::Middle});
    if (!(box.w > 0) || !(box.h > 0)) return std::nullopt;
    const float u = box.h / kLayoutH;
    const float cx = box.x + box.w * 0.5f + kCrossX * u, cy = box.y + box.h * 0.5f + kCrossY * u;
    const float ax = cx, ay = cy + kStep * u;
    const auto sq = [](float x, float y, float half) { return CoopLocalHud::Box{x - half, y - half, 2 * half, 2 * half}; };
    Laid l;
    l.word = word;
    l.text_px = kTextPx * u;
    l.text_x = ax + kTextX * u;
    l.text_y = ay - l.text_px * 0.5f;
    float bar_w = kBarW * u;
    if (width) bar_w = std::max(bar_w, (kBarLeft + kTextX + kBarTail) * u + width(word, l.text_px));
    l.bar = {ax - kBarLeft * u, ay - kBarH * u * 0.5f, bar_w, kBarH * u};
    l.rim = sq(ax, ay, kRimR * u);
    l.face = sq(ax, ay, kFaceR * u);
    l.key = sq(ax, ay, kKeyHalf * u);
    l.faint = {{{'B', sq(cx + kStep * u, cy, kFaintHalf * u)},
                {'X', sq(cx - kStep * u, cy, kFaintHalf * u)},
                {'Y', sq(cx, cy - kStep * u, kFaintHalf * u)}}};
    return l;
}

// The colours (Dear ImGui's IM_COL32 order: alpha high, red low). The game's pieces are white masks it tints; on the
// still the bar is a see-through black, the button an ivory white with a dark rim, the letter dark, B / X / Y faint.
inline constexpr std::uint32_t kBarTint = 0xB0000000u;
inline constexpr std::uint32_t kRimTint = 0xD8101010u;
inline constexpr std::uint32_t kFaceTint = 0xFFEAF8FFu;
inline constexpr std::uint32_t kKeyTint = 0xFF262626u;
inline constexpr std::uint32_t kFaintTint = 0x66FFFFFFu;

// The pack's files.
inline constexpr const char* kBarFile = "docmd-bar.png";
inline constexpr const char* kButtonFile = "docmd-button.png";
inline constexpr const char* kWordsFile = "docommand.json";
inline const char* FaintFile(char k) { return k == 'B' ? "key-b.png" : k == 'X' ? "key-x.png" : k == 'Y' ? "key-y.png" : ""; }

}  // namespace CoopLocalDoCommand
