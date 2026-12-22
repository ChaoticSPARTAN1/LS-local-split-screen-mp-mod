// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: each player's own control guide (the game's CtrlGuide_00, "Dash (X)  Dive (Hold) (A)" at the bottom
// middle), in their own half, and no blinking guide in player 1's half. Credit: ChaoticSPARTAN1. Stream rc2ui-hud.
//
// What was wrong (round sak12, ChaoticSPARTAN1 2026-11-21): player 1's bottom guide blinked on and off every few frames. Player 1
// stood on land; player 2 (Saria) swam (log: "player 2's B button dimmed (command SwimMove)"). The guide that blinked
// is the game's SWIM guide: its words are CtrlGuide_00.msbt "Accelerate" = "Dash" and "Dive" = "Dive", and the game's
// own table (UI/CtrlGuideSetTable) has exactly these two for its GuideType "Dive". So player 1's half showed player 2's
// guide on some frames and player 1's own (none) on the others. The game has ONE guide screen; both Players set it, and
// they update at the same time on different threads (coop_local_pad.h), so which one wins changes from frame to frame
// [inference from the log and the stills; the guide's own state word in memory is not known].
//
// What this file does, only while the views are split and player 2 is in play (LICHII_COOP_LOCAL_GUIDES=0: none of it,
// as before):
//  - Each player's guide is worked out from that player's OWN Link: the AS command in its main slot (as the P2 HUD's B
//    rule reads it, coop_local_hud.h BOf), through the game's own guide sets. Only the swim guide is in the table
//    (seen in the game, round sak12); a state that is not in it is "none".
//  - When the two players' guides differ and one of them is not none, the game's guide screen is a fight: it is hidden
//    (its canvas fitted to nothing) and each player's own guide is drawn by the module in their own half, with the
//    game's words (guides.json), its key pictures (key-a/x/y.png) and its guide backdrop (guide-bg.png).
//  - When both have the same guide (both swim, or both none) the game's guide stays as it is in player 1's half, and
//    player 2 gets the same guide drawn in hers.
//  - A guide changes only after it was seen in kSteadySamples samples in a row (the HUD sample is 10 a second), so a
//    one-sample flicker of the command (SwimWait -> SwimMove) never blinks the guide.
//  Without the pack's guides.json nothing is hidden and nothing drawn (as before), and the log says why once.
//
// Review fixes (rc2ui-hud review B1-B3, 2026-11-21):
//  - B2: the same blink is in every item step (round sak12 kid-it-DekuStick: player 2's "Swing (RT) / Put Away (B)"
//    blinked in player 1's half). Only the swim guide is modelled, so a state this file cannot model (an item out of
//    its slot, a command not on the short list of plain moves below, a command not read) is "unknown": never drawn by
//    the module. How the game's guide is hidden (LICHII_COOP_LOCAL_GUIDES_HIDE):
//      always   (the default) the game's guide screen is hidden for the whole split with player 2 in play, and each
//               player's modelled guide is drawn by the module in their own half. 0 blink frames by construction:
//               the 10-a-second sample can never be late for a guide the game shows at once, and guides that hang on
//               the world around a player (Z-target, jump) cannot be modelled at all. Both halves always match.
//      unknown  hidden while the two players' guides differ or either is unknown (the fail-safe of the review); an
//               unknown hides at once and is let go only after kUnknownRelease samples in a row.
//      0        (or "differ") the first patch: hidden only while the two modelled guides differ (an unknown is none).
//  - B1: the module's guide and player 2's minimap are not drawn in a half whose player has a quick swap carousel up
//    (CarouselBoard, published by the frame site from the quick swap session). LICHII_COOP_LOCAL_QS_HUD_GATE=0: drawn
//    as before.
//  - B3: the hidden fit is a full-scale shift off the picture, never a zero-scale matrix.
//
// (rc2hud-10-a, ledger B037) Every other guide set of the game too (carry "Throw ZR", Deku Stick, bombs, slingshot,
// bow, boomerang, hookshot, hammer, horse, climbing, a ledge, the shield, bottles): which one each player has is worked
// out in coop_local_guide_sets.h (LICHII_COOP_LOCAL_GUIDE_SETS: all / seen / 0 = the swim-only model above); here are
// only their entries (EntriesOf) and the keys drawn as the game's button glyphs (KeyGlyph, Lay's glyph_width).
//
// Standard C++ only, so the tests build it (tests/lichii/local_guides_test.cpp).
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
#include <vector>

#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_split.h"

namespace CoopLocalGuides {

inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_GUIDES")) { return !CoopLocalHud::Off(value); }

// The game's guide screen (coop_local_hud_anchor.h kScreens: CtrlGuide_00).
inline constexpr std::uint64_t kCtrlGuide = 0x84c05318;

// ---- Whose guide is what -------------------------------------------------------------------------------------------

// `unknown`: a state this file cannot model (rc2ui-hud review B2). Never drawn; it may hide the game's guide.
// (rc2hud-10-a, coop_local_guide_sets.h) The rest are the game's other guide sets (UI/CtrlGuideSetTable), each player's
// own from their own Link: carrying ("Throw ZR"), the Deku Stick, bombs, aimed and held items, the horse, ladders and
// vines, a ledge, the shield, the bottles. The Board packs a guide in 5 bits: keep the count at 32 or below.
enum class Guide : std::uint8_t {
    none, swim, unknown,
    carry, deku_stick, bomb, bombchu, slingshot, bow, boomerang, hookshot, hammer, horse, tandem_ride, tandem_drive, climb, let_go, move_shield,
    bottle_use, bottle_take_out, bottle_drink, bottle_read,
    count_
};
static_assert(static_cast<unsigned>(Guide::count_) <= 32, "the Board packs a guide in 5 bits");
inline const char* NameOf(Guide g) {
    switch (g) {
    case Guide::swim: return "swim";
    case Guide::unknown: return "unknown";
    case Guide::carry: return "carry";
    case Guide::deku_stick: return "deku stick";
    case Guide::bomb: return "bomb";
    case Guide::bombchu: return "bombchu";
    case Guide::slingshot: return "slingshot";
    case Guide::bow: return "bow";
    case Guide::boomerang: return "boomerang";
    case Guide::hookshot: return "hookshot";
    case Guide::hammer: return "hammer";
    case Guide::horse: return "horse";
    case Guide::tandem_ride: return "tandem ride";
    case Guide::tandem_drive: return "tandem drive";
    case Guide::climb: return "climb";
    case Guide::let_go: return "let go";
    case Guide::move_shield: return "move shield";
    case Guide::bottle_use: return "bottle use";
    case Guide::bottle_take_out: return "bottle take out";
    case Guide::bottle_drink: return "bottle drink";
    case Guide::bottle_read: return "bottle read";
    default: return "none";
    }
}

// How the game's one guide screen is hidden in split (header above). Unset: always.
enum class HideMode : std::uint8_t { differ, unknown, always };
inline HideMode HideModeOf(const char* value = std::getenv("LICHII_COOP_LOCAL_GUIDES_HIDE")) {
    if (value == nullptr || *value == 0) return HideMode::always;
    if (std::strcmp(value, "0") == 0 || std::strcmp(value, "differ") == 0) return HideMode::differ;
    if (std::strcmp(value, "unknown") == 0) return HideMode::unknown;
    return HideMode::always;
}
inline const char* NameOf(HideMode m) { return m == HideMode::differ ? "differ" : m == HideMode::unknown ? "unknown" : "always"; }

// One entry of a guide: its word (a CtrlGuide_00.msbt label), its key (the letter on the key picture; 0: none) and
// whether "(Hold)" follows the word.
// (rc2hud-10-a) `glyph`: the game's GuideKey name ("ZR", "B", "LS_Down"...). When it is set and the game's button font
// can be had (CoopLocalItemSlot::KeysFont, rc2hud-5), the key is drawn as that font's glyph; otherwise `key`.
struct Entry {
    const char* label;
    char key;
    bool hold;
    const char* glyph = nullptr;
    const char* fallback = nullptr;
};

// The game's guide sets (UI/CtrlGuideSetTable, read 2026-11-21) for the guides this file knows. GuideType "Dive":
// Accelerate with the jump key (shown as X in round sak12), then Dive with no key of its own, which the game shows as
// "Dive (Hold)" with A (round sak12 still kid-qs-p2-own-0-before.png).
// (rc2hud-10-a) All sets from UI/CtrlGuideSetTable, including swim, use the game's served button glyphs when available
// so face-button prompts follow the active controller face and layout preset (falling back to key-*.png otherwise).
inline std::vector<Entry> EntriesOf(Guide g) {
    switch (g) {
    case Guide::swim: return {{"Accelerate", 'X', false, "X"}, {"Dive", 'A', true, "A"}};
    case Guide::carry: return {{"Throw", 0, false, "ZR"}};                                              // 14 Throw
    case Guide::deku_stick: return {{"Swing", 0, false, "ZR"}, {"PutAway", 'B', false, "B"}};           // 5 DekuStick
    case Guide::bomb: return {{"Throw", 0, false, "ZR"}, {"Put", 'A', false, "A"}, {"PutAway", 'B', false, "B"}};   // 7 Bomb
    case Guide::bombchu: return {{"FireBombchu", 0, false, "ZR"}, {"PutAway", 'B', false, "B"}};       // 8 Bombchu
    case Guide::slingshot: return {{"ShootSeed", 0, false, "ZR"}};                                      // 16 SlingShot
    case Guide::bow: return {{"ShootArrow", 0, false, "ZR"}};                                           // 17 Bow
    case Guide::boomerang: return {{"Throw", 0, false, "ZR"}};                                          // 18 Boomerang
    case Guide::hookshot: return {{"Fire", 0, false, "ZR"}};                                            // 19 Hookshot
    case Guide::hammer: return {{"Hit", 0, false, "ZR"}};                                               // 20 Hammer
    case Guide::horse: return {{"Brake", 0, false, "LS_Down"}, {"Go", 'A', false, "A"}, {"GetOff", 'B', false, "B"}};   // 21 Horse
    case Guide::tandem_ride:
        return {{"SwapReins", 'Y', false, "Y", "Swap Reins"}, {"GetOff", 'B', false, "B"}};                         // Tandem passenger
    case Guide::tandem_drive:
        return {{"Brake", 0, false, "LS_Down"},
                {"Go", 'A', false, "A"},
                {"SwapReins", 'Y', false, "Y", "Swap Reins"},
                {"GetOff", 'B', false, "B"}};                                                                        // Tandem driver
    case Guide::climb: return {{"Climb", 0, false, "LS"}};                                              // 15 Climb
    case Guide::let_go: return {{"ReleaseHand", 'B', false, "B"}};                                      // 2 ReleaseHand
    case Guide::move_shield: return {{"MoveShield", 0, false, "RS"}};                                   // 37 MoveShield
    case Guide::bottle_use: return {{"Use", 0, false, "ZR"}};                                           // 9
    case Guide::bottle_take_out: return {{"TakeOut", 0, false, "ZR"}};                                  // 10
    case Guide::bottle_drink: return {{"Drink", 0, false, "ZR"}};                                       // 11
    case Guide::bottle_read: return {{"Read", 0, false, "ZR"}};                                          // 12
    default: return {};
    }
}

// (rc2hud-10-a) The game's button font's code point of a GuideKey name, as UTF-8 ("" for a name not here).
inline std::string KeyGlyph(std::string_view key) {
    struct K {
        std::string_view name;
        char32_t cp;
    };
    static constexpr K kKeys[] = {
        {"A", 0xE040},       {"B", 0xE041},        {"X", 0xE042},        {"Y", 0xE043},          {"L", 0xE044},
        {"R", 0xE045},       {"ZL", 0xE046},       {"ZR", 0xE047},       {"Plus", 0xE04B},       {"Minus", 0xE04C},
        {"LS_Down", 0xE050}, {"RS_Down", 0xE051},  {"LS_Up", 0xE052},    {"RS_Up", 0xE053},      {"LS_LeftRight", 0xE054},
        {"RS_LeftRight", 0xE055}, {"LS_Push", 0xE056}, {"RS_Push", 0xE057}, {"LS_Right", 0xE058}, {"RS_Right", 0xE059},
        {"LS_Left", 0xE05A}, {"RS_Left", 0xE05B},  {"LS_UpDown", 0xE05C}, {"RS_UpDown", 0xE05D}, {"LS", 0xE05E},
        {"RS", 0xE05F},      {"Up", 0xE060},       {"Down", 0xE061},     {"Left", 0xE062},       {"Right", 0xE063},
        {"UpDown", 0xE064},  {"LeftRight", 0xE065}, {"B_OptionX", 0xE041}, {"X_OptionB", 0xE042},
    };
    for (const K& k : kKeys) {
        if (k.name != key) continue;
        const char32_t c = k.cp;
        return std::string{static_cast<char>(0xE0 | (c >> 12)), static_cast<char>(0x80 | ((c >> 6) & 0x3F)),
                           static_cast<char>(0x80 | (c & 0x3F))};
    }
    return {};
}

// The plain moves that show no guide of their own (seen in the round logs with nothing in hand). Anything else that is
// not a swim command is unknown: Z-target (LockOn*), ladders and climbing, swings, aiming, carrying, horses...
inline bool PlainMove(std::string_view a) {
    for (const std::string_view m : {"Wait", "Move", "Walk", "Run", "Dash", "Turn", "Brake", "Land", "Fall", "Rolling",
                                     "SideStep", "Slide", "SlideLand", "WallHit"})
        if (a == m) return true;
    return false;
}

// Whether something other than the sword or the shield is out in a Link's hand, from its equipment slots
// (coop/host PlayerReader::read_equipment: `drawn` bit i = slot i in hand; slot 0 the sword hand, 4 the shield; the
// Deku Stick and a bottle are seen in slot 1, the slingshot in 3, docs/puppet.md). `slot0`: the actor in slot 0 (a
// Deku Stick may stand there in place of the sword). Nothing: not read.
inline std::optional<bool> ItemOut(std::optional<std::uint8_t> drawn, const std::optional<std::string>& slot0) {
    if (!drawn) return std::nullopt;
    constexpr std::uint8_t kItemSlots = (1u << 1) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 6);
    if ((*drawn & kItemSlots) != 0) return true;
    if ((*drawn & 1u) != 0 && slot0 && !slot0->empty() && !CoopLocalHud::StartsWith(*slot0, "Weapon_Sword")) return true;
    return false;
}

// A player's guide from their Link's AS command in its main slot and what is out in its hand. The swim commands are
// the ones the B rule already counts as swimming (coop_local_hud.h BOf): Swim*, EvtSwim*, Float*. In an event the
// game's HUD goes away: none. A plain move with nothing out: none. Anything else, or nothing read: unknown.
// (`item_out` defaults to "nothing out", the first patch's call.)
inline Guide GuideOf(bool event, std::optional<std::string_view> anim, std::optional<bool> item_out = false) {
    if (event) return Guide::none;
    if (!anim) return Guide::unknown;
    const std::string_view a = *anim;
    using CoopLocalHud::StartsWith;
    if (StartsWith(a, "Swim") || StartsWith(a, "EvtSwim") || StartsWith(a, "Float")) return Guide::swim;
    if (!item_out || *item_out) return Guide::unknown;
    return PlainMove(a) ? Guide::none : Guide::unknown;
}

// What a mode makes of a sample: the first patch (differ) knew no unknown, it was none there.
inline Guide ForMode(Guide g, HideMode mode) { return mode == HideMode::differ && g == Guide::unknown ? Guide::none : g; }

// A guide that only changes after it was seen kSteadySamples times in a row. An unknown counts at once (the fail-safe:
// hide first) and is let go only after kUnknownRelease samples in a row of something else.
inline constexpr int kSteadySamples = 2;
inline constexpr int kUnknownRelease = 5;
class Steady {
public:
    Guide Step(Guide seen) {
        if (seen == now_) {
            run_ = 0;
            return now_;
        }
        if (seen == Guide::unknown) {
            now_ = next_ = seen, run_ = 0;
            return now_;
        }
        if (seen != next_) next_ = seen, run_ = 0;
        if (++run_ >= (now_ == Guide::unknown ? kUnknownRelease : kSteadySamples)) now_ = seen, run_ = 0;
        return now_;
    }
    Guide Now() const { return now_; }
    void Reset() { now_ = next_ = Guide::none, run_ = 0; }

private:
    Guide now_ = Guide::none, next_ = Guide::none;
    int run_ = 0;
};

// What the HUD shows of the guides this frame.
struct Plan {
    bool hide_game = false;          // the game's guide screen is fitted to nothing
    Guide p1 = Guide::none;          // drawn by the module in player 1's half (only while hide_game)
    Guide p2 = Guide::none;          // drawn by the module in player 2's half
    bool operator==(const Plan&) const = default;
};
// `split`: the views are split and player 2 is in play. `have_words`: the pack's guides.json is there. An unknown guide
// is never drawn. `mode` differ is the first patch (an unknown counts as none there).
inline Plan PlanFor(bool on, bool split, bool have_words, Guide p1, Guide p2, HideMode mode = HideMode::differ) {
    Plan p;
    if (!on || !split || !have_words) return p;
    const auto drawn = [](Guide g) { return g == Guide::unknown ? Guide::none : g; };
    const Guide d1 = drawn(p1), d2 = drawn(p2);
    const bool differ = d1 != d2 && (d1 != Guide::none || d2 != Guide::none);
    switch (mode) {
    case HideMode::differ: p.hide_game = differ; break;
    case HideMode::unknown: p.hide_game = differ || p1 == Guide::unknown || p2 == Guide::unknown; break;
    case HideMode::always: p.hide_game = true; break;
    }
    p.p1 = p.hide_game ? d1 : Guide::none;
    p.p2 = d2;
    return p;
}

// The canvas fit that draws nothing: the whole canvas shifted off the picture at full scale (x and y in [3, 5], the
// y-flipped copy in [-5, -3]). Never a zero-scale matrix (rc2ui-hud review B3: no game code is known to divide by it,
// but none was checked either).
inline constexpr CoopLocalSplit::Fit kHidden{1.0, 1.0, 4.0, 4.0};

// (review S3) Whether the HUD site can hide the game's guide at all (its stored-matrix switches are on): player 1's
// own guide is drawn by the module only then, so it never doubles up the game's. Set by the frame site.
inline std::atomic<bool>& HideWorks() {
    static std::atomic<bool> works{false};
    return works;
}

// The calc thread's plan for the HUD site (same thread) and the draw thread. Stale after kStaleMs: nothing hidden.
class Board {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    static std::int64_t NowMs() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void Set(const Plan& p, std::int64_t now_ms = NowMs()) {
        // (rc2hud-10-a: 5 bits a guide, for the game's other guide sets)
        bits_.store((p.hide_game ? 1u : 0u) | ((static_cast<unsigned>(p.p1) & 0x1Fu) << 1) | ((static_cast<unsigned>(p.p2) & 0x1Fu) << 6),
                    std::memory_order_relaxed);
        at_.store(now_ms, std::memory_order_relaxed);
    }
    void Clear() { at_.store(0, std::memory_order_relaxed); }
    std::optional<Plan> Get(std::int64_t now_ms = NowMs()) const {
        const std::int64_t at = at_.load(std::memory_order_relaxed);
        if (at == 0 || now_ms - at > kStaleMs || now_ms < at) return std::nullopt;
        const unsigned b = bits_.load(std::memory_order_relaxed);
        Plan p;
        p.hide_game = (b & 1u) != 0;
        p.p1 = static_cast<Guide>((b >> 1) & 0x1Fu);
        p.p2 = static_cast<Guide>((b >> 6) & 0x1Fu);
        return p;
    }
    // The HUD site: the game's guide screen is to be hidden now.
    bool HidesGame(std::uint64_t vtable, std::int64_t now_ms = NowMs()) const {
        if (vtable != kCtrlGuide) return false;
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
// (whether the pack's words are there: set once by the draw side when it reads guides.json; until then the calc side
// assumes they are, so the first frames are as the pack allows)
inline std::atomic<int>& WordsState() {   // -1 not looked yet, 0 none, 1 there
    static std::atomic<int> s{-1};
    return s;
}

// ---- (review B1) A quick swap carousel over a half --------------------------------------------------------------
// While a player's carousel is up in their half (and its dark backdrop), the module draws neither its own guide nor
// player 2's minimap there: they would sit sharp on top of it (rc2-qs-nopause keeps the views split under the
// carousel, so the HUD draw runs on). LICHII_COOP_LOCAL_QS_HUD_GATE=0: drawn as before.
inline bool CarouselGateOn(const char* value = std::getenv("LICHII_COOP_LOCAL_QS_HUD_GATE")) { return !CoopLocalHud::Off(value); }

// A carousel is on screen: the session is open, closing within its fade, or just pressed with the carousel's own
// backdrop already drawn (coop_local_quickswap.h Session; a press that opens nothing hides nothing).
inline bool CarouselShown(bool open, bool closing_in_fade, bool armed, bool backdrop_drawn) {
    return open || closing_in_fade || (armed && backdrop_drawn);
}

class CarouselBoard {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    // `owner`: the seat whose carousel is up (0 player 1, 1 player 2; -1 none). `whole`: it is not fitted into its
    // owner's half (the quick swap's half switch is off): it covers every half.
    void Set(int owner, bool whole, std::int64_t now_ms = Board::NowMs()) {
        const unsigned o = owner >= 0 && owner < 15 ? static_cast<unsigned>(owner + 1) : 0u;
        bits_.store(o | (whole ? 0x10u : 0u), std::memory_order_relaxed);
        at_.store(now_ms, std::memory_order_relaxed);
    }
    void Clear() { at_.store(0, std::memory_order_relaxed); }
    // The module keeps its guide and minimap out of this seat's half now. Nothing published, or stale: no.
    bool Covers(int seat, std::int64_t now_ms = Board::NowMs()) const {
        const std::int64_t at = at_.load(std::memory_order_relaxed);
        if (at == 0 || now_ms - at > kStaleMs || now_ms < at) return false;
        const unsigned b = bits_.load(std::memory_order_relaxed);
        const unsigned o = b & 0xFu;
        if (o == 0) return false;
        return (b & 0x10u) != 0 || static_cast<int>(o) - 1 == seat;
    }

private:
    std::atomic<unsigned> bits_{0};
    std::atomic<std::int64_t> at_{0};
};
inline CarouselBoard& Carousel() {
    static CarouselBoard board;
    return board;
}

// ---- Where a guide goes -----------------------------------------------------------------------------------------
// In the game's 3840 x 2160 layout of the HUD box at the bottom middle of the view (coop_local_hud_anchor.h: the box
// the game's CtrlGuide_00 is fitted into), measured on player 1's guide in round sak12 (960 x 1080 half, box scale 1/4):
// its middle 2018 units down from the box's top (y 1044 of 1080), words 64 units high, key pictures 60, 120 units
// between two entries, the backdrop 128 units high with 48 at each end.
inline constexpr float kLayoutW = 3840.0f, kLayoutH = 2160.0f;
inline constexpr float kMidY = 2018.0f, kTextPx = 64.0f, kHoldPx = 48.0f, kKeyPx = 60.0f, kKeyGap = 14.0f;
inline constexpr float kEntryGap = 120.0f, kBackH = 128.0f, kBackPad = 48.0f, kWordGap = 10.0f;
// (rc2hud-10-a) A key drawn as the game's button glyph: its em 100 units and 28 units after its word.
inline constexpr float kGlyphEm = 100.0f, kGlyphGap = 28.0f;

struct TextAt {
    float x = 0, y = 0, px = 0;   // top left, height (window pixels)
    std::string s;
};
struct KeyAt {
    char key = 0;
    CoopLocalHud::Box at;
    // (rc2hud-10-a) A key drawn as the game's button glyph: its UTF-8 (KeyGlyph) and its em (window pixels).
    std::string glyph;
    float em = 0;
};
struct Laid {
    CoopLocalHud::Box back;       // the backdrop
    std::vector<TextAt> texts;
    std::vector<KeyAt> keys;
};

// `words`: label -> the game's word ("" or none: the entry is left out); `hold`: the game's "Hold" word;
// `width(s, px)`: how wide the font draws s at px. Nothing when no entry has a word or the view is unusable.
// (rc2hud-10-a) `glyph_width(utf8, em)`: how wide the game's button font draws that glyph at that em.
using WordFn = std::function<std::optional<std::string>(std::string_view)>;
using WidthFn = std::function<float(const std::string&, float)>;
// (rc2-auto-7 + rc2hud-10-a) `glyph_width`: button font advance; `full`: at the whole picture's size.
inline std::optional<Laid> Lay(const CoopLocalHud::Box& view, float whole_w, float whole_h, Guide g, const WordFn& words,
                               const std::string& hold, const WidthFn& width, const WidthFn& glyph_width = {},
                               bool full = false) {
    using namespace CoopLocalHudAnchor;
    if (g == Guide::none || !words || !width) return std::nullopt;
    const CoopLocalHud::Box box = BoxFor(view, whole_w, whole_h, Anchor{V::Bottom, H::Middle}, full);
    if (!(box.w > 0) || !(box.h > 0)) return std::nullopt;
    const float u = box.h / kLayoutH;
    struct Part {
        std::string word, hold;
        char key;
        float w;
        std::string glyph;   // (rc2hud-10-a) the key as the game's glyph (UTF-8), its advance
        float glyph_w = 0;
    };
    std::vector<Part> parts;
    for (const Entry& e : EntriesOf(g)) {
        const auto w = words(e.label);
        const std::string text = (w && !w->empty()) ? *w : (e.fallback && e.fallback[0] != '\0' ? std::string(e.fallback) : std::string());
        if (text.empty()) continue;
        Part p{text, e.hold && !hold.empty() ? "(" + hold + ")" : std::string(), e.key, 0.0f, std::string(), 0.0f};
        p.w = width(p.word, kTextPx * u);
        if (!p.hold.empty()) p.w += kWordGap * u + width(p.hold, kHoldPx * u);
        if (e.glyph != nullptr && glyph_width) {   // (rc2hud-10-a: the game's glyph first, else the key picture)
            const std::string g8 = KeyGlyph(e.glyph);
            const float gw = g8.empty() ? 0.0f : glyph_width(g8, kGlyphEm * u);
            if (gw > 0) p.glyph = g8, p.glyph_w = gw, p.key = 0;
        }
        if (!p.glyph.empty()) p.w += kGlyphGap * u + p.glyph_w;
        else if (p.key != 0) p.w += kKeyGap * u + kKeyPx * u;
        parts.push_back(std::move(p));
    }
    if (parts.empty()) return std::nullopt;
    const float entry_gap = (g == Guide::tandem_drive && parts.size() >= 4) ? (kEntryGap * 0.60f) : kEntryGap;
    float total = 0;
    for (const Part& p : parts) total += p.w;
    total += entry_gap * u * static_cast<float>(parts.size() - 1);
    Laid out;
    float mid_x = box.x + box.w * 0.5f;
    const float mid_y = box.y + kMidY * u;
    if (g == Guide::tandem_drive) {
        const float max_right = view.x + view.w * 0.78f;
        const float right = mid_x + total * 0.5f + kBackPad * u;
        if (right > max_right) mid_x -= (right - max_right);
        const float min_left = view.x + kBackPad * u;
        if (mid_x - total * 0.5f - kBackPad * u < min_left) mid_x = min_left + total * 0.5f + kBackPad * u;
    }
    out.back = {mid_x - total * 0.5f - kBackPad * u, mid_y - kBackH * u * 0.5f, total + 2 * kBackPad * u, kBackH * u};
    float x = mid_x - total * 0.5f;
    for (const Part& p : parts) {
        out.texts.push_back({x, mid_y - kTextPx * u * 0.5f, kTextPx * u, p.word});
        float at = x + width(p.word, kTextPx * u);
        if (!p.hold.empty()) {
            at += kWordGap * u;
            // (the smaller word sits on the same baseline as the big one)
            out.texts.push_back({at, mid_y + kTextPx * u * 0.5f - kHoldPx * u, kHoldPx * u, p.hold});
            at += width(p.hold, kHoldPx * u);
        }
        if (!p.glyph.empty()) {   // (rc2hud-10-a: its cell, its middle on the guide's middle line)
            at += kGlyphGap * u;
            out.keys.push_back({0, {at, mid_y - kGlyphEm * u * 0.5f, p.glyph_w, kGlyphEm * u}, p.glyph, kGlyphEm * u});
        } else if (p.key != 0) {
            at += kKeyGap * u;
            out.keys.push_back({p.key, {at, mid_y - kKeyPx * u * 0.5f, kKeyPx * u, kKeyPx * u}, {}, 0});
        }
        x += p.w + entry_gap * u;
    }
    return out;
}
template <class B, std::enable_if_t<std::is_same_v<B, bool>, int> = 0>
inline std::optional<Laid> Lay(const CoopLocalHud::Box& view, float whole_w, float whole_h, Guide g, const WordFn& words,
                               const std::string& hold, const WidthFn& width, B full) {
    return Lay(view, whole_w, whole_h, g, words, hold, width, WidthFn{}, full);
}

// The pack's picture of a key: key-a.png, key-b.png, key-x.png, key-y.png ("" for another letter).
inline std::string KeyFile(char key) {
    switch (key) {
    case 'A': return "key-a.png";
    case 'B': return "key-b.png";
    case 'X': return "key-x.png";
    case 'Y': return "key-y.png";
    default: return {};
    }
}

}  // namespace CoopLocalGuides
