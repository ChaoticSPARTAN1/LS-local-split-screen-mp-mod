// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: each player's HUD in their own part of the picture (PLAN-local-splitscreen.md 3.3 "HUD").
//
// - Player 1: the game's own HUD, fitted into player 1's view by patch 0024's HUD site (coop_local_split.h ApplyFit).
//   The "keep" fit scales both ways by the same amount, so the HUD keeps its shape (not squeezed to half width side
//   by side): the game's whole 16:9 HUD is put in the view as large as it fits, centred across and at the top.
//   LICHII_COOP_LOCAL_HUD_FIT=stretch: the earlier fit (the view's width and height each, so a squeezed HUD).
// - Player 2: drawn by the co-op module over the picture in player 2's view, with the game's own art (the HUD pack,
//   tools/puppet_pack/hud.py): hearts from player 2's own Link (its Life component), the magic bar, rupees, and the
//   sword (B) and item button. Placed where the same keep fit puts player 1's, so both halves match.
//   LICHII_COOP_LOCAL_P2HUD=0: no HUD for player 2. LICHII_COOP_LOCAL_P2HUD_BUTTONS=0: no buttons.
//   (rc2hud-6) No B button by default, as the hardware's HUD (NoBOn below).
// Nothing here acts unless the views are split (the world layer's rect is a part of the picture) and player 2 is in
// play, so the normal co-op launch is as before.
//
// Standard C++ and the protocol's flag_hash only, so the tests build it.
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_mp_bar.h"   // (rc2hud-25: player 2's magic bar as the hardware's, B090)
#include "coop/protocol/codec.hpp"
#include "coop_local_layout.h"
#include "coop_local_split.h"
#include "coop_local_hearts_fx.h"   // (rc2hud-0: the game's row step for a second row of hearts)

namespace CoopLocalHud {

// ---- Switches ----------------------------------------------------------------------------------------------------

inline bool Off(const char* value) { return value != nullptr && std::strcmp(value, "0") == 0; }
inline bool P2On(const char* value = std::getenv("LICHII_COOP_LOCAL_P2HUD")) { return !Off(value); }
inline bool ButtonsOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P2HUD_BUTTONS")) { return !Off(value); }
// (round M9) Player 2's B and item buttons below Longshot's FPS counter when its HUD has the window's top right corner
// (side by side): LICHII_COOP_LOCAL_P2HUD_BUTTONS_LOW=0 keeps them at the top, under the counter, as before.
inline bool ButtonsLowOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P2HUD_BUTTONS_LOW")) { return !Off(value); }
// (round polish) Player 2's B button follows the game's rules for player 2's own Link (BOf): hidden in its event,
// dimmed while that Link cannot swing (swimming, climbing, carrying...). LICHII_COOP_LOCAL_P2HUD_B_RULES=0: always
// shown as before.
inline bool BRulesOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P2HUD_B_RULES")) { return !Off(value); }
// (rc2hud-6, HUD-INVENTORY H09, ledger B033) The game's single-player HUD has no B button: PlayerStatus_00 has no B
// pane, and ChaoticSPARTAN1's hardware photos (Coop/work-split/rc2ui-hud2/REFERENCE-HARDWARE-HUD.png, -2.jpg) show the item slot
// alone at the top right. Player 1's half (the game's own HUD) never had one, so player 2's half draws none either.
// LICHII_COOP_LOCAL_P2HUD_NO_B=0: the module's B sword button left of her item, as before. (The B rules above still
// read her Link: an event hides her item slot, and the d-pad row of rc2ui-hud2 follows them.)
inline bool NoBOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P2HUD_NO_B")) { return !Off(value); }
inline bool NoBNow() {   // (read once: the draw thread lays out every frame)
    static const bool on = NoBOn();
    return on;
}

enum class FitMode : std::uint8_t { Keep, Stretch };
inline FitMode FitFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_HUD_FIT")) {
    return value != nullptr && std::strcmp(value, "stretch") == 0 ? FitMode::Stretch : FitMode::Keep;
}

// ---- Where a HUD goes ----------------------------------------------------------------------------------------------

// A rectangle in pixels (window or layer), y down.
struct Box {
    float x = 0, y = 0, w = 0, h = 0;
    bool operator==(const Box&) const = default;
};

// The game's whole HUD (the picture's shape, whole_w x whole_h) in a view: scaled by one amount both ways, as large as
// fits, centred across, at the view's top. Empty for an unusable view.
inline Box HudBox(const Box& view, float whole_w, float whole_h) {
    if (!(view.w > 0) || !(view.h > 0) || !(whole_w > 0) || !(whole_h > 0)) return {};
    const float s = std::min(view.w / whole_w, view.h / whole_h);
    const float w = whole_w * s, h = whole_h * s;
    return {view.x + (view.w - w) * 0.5f, view.y, w, h};
}

// Player 1's fit (the HUD site's projection rows): the keep fit (HudBox as clip-space scale and centre), or the
// earlier one per axis (CoopLocalSplit::HudFit).
inline CoopLocalSplit::Fit KeepFit(const CoopLocalLayout::Rect& view, int whole_w, int whole_h) {
    CoopLocalSplit::Fit f;
    if (whole_w <= 0 || whole_h <= 0 || view.w <= 0 || view.h <= 0) return f;
    const Box b = HudBox({static_cast<float>(view.x), static_cast<float>(view.y), static_cast<float>(view.w),
                          static_cast<float>(view.h)},
                         static_cast<float>(whole_w), static_cast<float>(whole_h));
    f.sx = static_cast<double>(b.w) / whole_w;
    f.sy = static_cast<double>(b.h) / whole_h;
    f.tx = (b.x + b.w * 0.5) / whole_w * 2.0 - 1.0;
    f.ty = 1.0 - (b.y + b.h * 0.5) / whole_h * 2.0;
    return f;
}
inline CoopLocalSplit::Fit P1Fit(const CoopLocalLayout::Rect& view, int whole_w, int whole_h,
                                 FitMode mode = FitFrom()) {
    return mode == FitMode::Stretch ? CoopLocalSplit::HudFit(view, whole_w, whole_h) : KeepFit(view, whole_w, whole_h);
}

// Player 2's view in the window, from player 1's view rect in the world layer's pixels (+0x30: min x, min y, max x,
// max y of kLayerW x kLayerH, as coop_local_divider.h reads it): the rest of the picture beside it (side by side) or
// below it (stacked). Nothing when player 1's view is the whole picture, a quarter, or not a usable rect.
inline constexpr float kLayerW = 1280.0f, kLayerH = 720.0f;
inline std::optional<Box> P2View(float min_x, float min_y, float max_x, float max_y, float w, float h) {
    if (!(std::isfinite(min_x) && std::isfinite(min_y) && std::isfinite(max_x) && std::isfinite(max_y)) || !(w > 0) ||
        !(h > 0) || max_x - min_x < 4 || max_y - min_y < 4)
        return std::nullopt;
    const bool narrow = max_x < kLayerW - 1.0f, short_ = max_y < kLayerH - 1.0f;
    if (narrow == short_) return std::nullopt;   // (the whole picture, or a quarter: three or four players later)
    if (narrow) {
        const float x = max_x / kLayerW * w;
        return Box{x, 0, w - x, h};
    }
    const float y = max_y / kLayerH * h;
    return Box{0, y, w, h - y};
}

// Player 1's view rect from guest memory (any thread): the world layer [[[main+0x4e81cf0]+0x28]] +0x30, as
// coop_local_divider.h reads it.
using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
inline std::optional<std::array<float, 4>> LayerRect(std::uint64_t main_base, const ReadFn& read) {
    std::uint64_t renderer = 0, array = 0, layer = 0;
    std::array<float, 4> r{};
    if (main_base == 0 || !read || !read(main_base + 0x4e81cf0, &renderer, 8) || renderer == 0 ||
        !read(renderer + 0x28, &array, 8) || array == 0 || !read(array, &layer, 8) || layer == 0 ||
        !read(layer + 0x30, r.data(), sizeof r))
        return std::nullopt;
    return r;
}

// ---- What player 2's HUD shows -------------------------------------------------------------------------------------

// How player 2's B button shows (BOf).
enum class BLook : std::uint8_t { shown, dim, hidden };

struct Stats {
    int life = -1, max_life = -1;   // quarter hearts, from player 2's Link (-1: not read)
    int mp = -1, mp_max = -1;       // PlayerStatus.MP / MPMax (one game: the same as player 1's)
    int rupees = -1;                // PlayerStatus.CurrentRupee
    std::string sword;              // PlayerStatus.EquipWeapon: an actor name (Weapon_Sword_Kokiri), the B button
    // (polish5) what EquipWeapon itself held: none when the String64 could not be read, "" when no sword is equipped
    // (the saves of rounds M10a-M13a: EquipWeapon "" and no sword in the pouch, checked offline)
    std::optional<std::string> weapon;
    std::string item;               // the item button's icon name (ItemIcon of AssignableItem.Child / .Adult)
    BLook b = BLook::shown;         // the B button: from player 2's own Link (BOf)
    bool operator==(const Stats&) const = default;
};

namespace addr {
inline constexpr std::uint64_t kActorComponents = 0x270;   // (coop_objects.cpp)
inline constexpr std::uint64_t kComponentLife = 0x2b8;
inline constexpr std::uint64_t kLifeValue = 0x1c10;
inline constexpr std::uint64_t kLifeMax = 0x1c18;
inline constexpr std::uint64_t kLifeNumber = 8;            // the s32 in each value object
}  // namespace addr
namespace hash {
inline constexpr std::uint32_t kMP = 0x76b18200, kMPMax = 0x12d63a97, kRupees = 0xa77921d7;   // docs/items.md
inline constexpr std::uint32_t kEquipWeapon = 0xa95a3521;
inline constexpr std::uint32_t kItemChild = 0xa0029837, kItemAdult = 0xbc32ce24;
}  // namespace hash

// A Link's life and max life (quarter hearts) through its Life component, as the object walk reads ours.
inline std::optional<std::pair<int, int>> LifeOf(const ReadFn& read, std::uint64_t actor) {
    std::uint64_t table = 0, life = 0, value = 0, max = 0;
    std::int32_t v = -1, m = -1;
    if (actor == 0 || !read || !read(actor + addr::kActorComponents, &table, 8) || table == 0 ||
        !read(table + addr::kComponentLife, &life, 8) || life == 0 || !read(life + addr::kLifeValue, &value, 8) ||
        value == 0 || !read(life + addr::kLifeMax, &max, 8) || max == 0 ||
        !read(value + addr::kLifeNumber, &v, 4) || !read(max + addr::kLifeNumber, &m, 4))
        return std::nullopt;
    if (v < 0 || m <= 0 || m > 4 * 40) return std::nullopt;   // (40 hearts at most, as CoopHudHearts draws)
    return std::pair<int, int>{std::min<int>(v, m), m};
}

// The item button's enum (flag_hash of a GameDataList value name) to the icon file the HUD pack has for it
// (UI/Tex/Icon/<name>). Value names are from GameDataList's strings; Bow, Hookshot, Hammer, SlingShot, Bomb and
// DekuStick are the ones seen assigned (docs/testing.md "assign"), the rest are [guess] until seen. Unknown: "".
struct ItemIconRow {
    const char* value;
    const char* icon;
};
inline constexpr std::array<ItemIconRow, 32> kItemIcons{{
    {"Bow", "Weapon_Range_Bow"}, {"FireArrow", "Pouch_Range_BowAndArrow_Fire"},
    {"IceArrow", "Pouch_Range_BowAndArrow_Ice"}, {"LightArrow", "Pouch_Range_BowAndArrow_Light"},
    {"SlingShot", "Weapon_Range_SlingShot"}, {"Hookshot", "Item_Hookshot"}, {"Longshot", "Item_Longshot"},
    {"Hammer", "Item_Hammer"}, {"Boomerang", "Item_Boomerang"}, {"Bomb", "Item_Bomb"}, {"Bombchu", "Item_Bombchu"},
    {"DekuStick", "Item_DekuStick"}, {"DekuNut", "Item_DekuNut"}, {"MagicBean", "Item_MagicBean"},
    {"DinFire", "Item_DinFire"}, {"FaroreWind", "Item_FaroreWind"}, {"NayruLove", "Item_NayruLove"},
    {"GlassTruth", "Armor_GlassTruth"}, {"FishingRod", "Item_FishingRod"}, {"PocketEgg", "Item_PocketEgg"},
    {"PocketCucco", "Item_PocketCucco"}, {"WeirdEgg", "Item_WeirdEgg"}, {"CojiroCucco", "Item_CojiroCucco"},
    {"BunnyMask", "Armor_Child_Mask_Bunny"}, {"GerudoMask", "Armor_Child_Mask_Gerudo"},
    {"GoronMask", "Armor_Child_Mask_Goron"}, {"KeatonMask", "Armor_Child_Mask_Keaton"},
    {"SkullMask", "Armor_Child_Mask_Skull"}, {"SpookyMask", "Armor_Child_Mask_Spooky"},
    {"TruthMask", "Armor_Child_Mask_Truth"}, {"ZoraMask", "Armor_Child_Mask_Zora"}, {"Bottle", "Item_Bottle"},
}};
inline std::string ItemIcon(std::uint32_t value) {
    for (const ItemIconRow& r : kItemIcons)
        if (coop::protocol::flag_hash(r.value) == value) return r.icon;
    for (const char* b : {"BottleA", "BottleB", "BottleC", "BottleD", "BottleE"})
        if (coop::protocol::flag_hash(b) == value) return "Item_Bottle";
    return {};
}
// The sword's icon: the equipped weapon's actor name when it is a sword the pack has (coop_hud/icons/<name>.png, the
// game's own art); "" otherwise. (polish5: only these five; Weapon_Sword_DekuStick, the held stick's actor, has no B
// icon in the pack.)
inline constexpr std::array<std::string_view, 5> kSwordIcons{"Weapon_Sword_Kokiri", "Weapon_Sword_Master",
                                                             "Weapon_Sword_Giant", "Weapon_Sword_BrokenGiant",
                                                             "Weapon_Sword_Biggoron"};
inline std::string SwordIcon(std::string_view weapon) {
    for (const std::string_view w : kSwordIcons)
        if (weapon == w) return std::string(weapon);
    return std::string();
}
// (polish5) The log's words for the B button's sword: why there is none.
inline std::string SwordText(const Stats& s) {
    if (!s.sword.empty()) return s.sword;
    if (!s.weapon) return "none (EquipWeapon not read)";
    if (s.weapon->empty()) return "none (no sword equipped in this save)";
    return "none (EquipWeapon '" + *s.weapon + "' has no B icon)";
}

// Player 2's B button by the game's own data for player 2's Link: the event flag and the AS command playing in its
// main slot (PlayerReader::read_animation with set_actor: the names are the commands of AS/Player_Child and
// Player_Adult, romfs, read 2026-11-17). The rules are the original game's for its B button (whole HUD away in an
// event; B dimmed while Link swims, climbs, hangs from a ledge, carries or holds something, rides, or plays the
// Ocarina). [guess] That the remake keeps these rules and that slot 0 plays these commands in each of those states:
// seen for Wait, Walk, Run and EvtWait only (scene.hpp), not yet for these.
//  - `event`: an event plays (cutscene, talk, sign, chest). With moments' talk rule player 2's own talk keeps its view,
//    and the game's HUD has no B button in a talk: hidden. (Any other event makes the views whole anyway.)
//  - `anim`: player 2's command, nothing when not read (then shown, as before).
inline bool StartsWith(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }
inline BLook BOf(bool event, std::optional<std::string_view> anim) {
    if (event) return BLook::hidden;
    if (!anim) return BLook::shown;
    const std::string_view a = *anim;
    // The Ocarina played freely (scene.hpp activity_of): the game takes the whole HUD away for its notes.
    if (StartsWith(a, "Ocarina") || StartsWith(a, "DemoOcarina")) return BLook::hidden;
    // In the water without the Iron Boots (Heavy*: walking on the bottom, the sword swings there).
    if (StartsWith(a, "Swim") || StartsWith(a, "EvtSwim") || StartsWith(a, "Float")) return BLook::dim;
    // Climbing a wall or vines, a ladder, hanging from or pulling up onto a ledge.
    if (StartsWith(a, "Climb") || StartsWith(a, "Ladder") || StartsWith(a, "CliffHold") || StartsWith(a, "Jump_Clamber"))
        return BLook::dim;
    // Carrying (a pot, a bomb, a rock: Lift*), or holding a block to push or pull (Grab*).
    if (StartsWith(a, "Lift") || StartsWith(a, "Grab")) return BLook::dim;
    // On Epona (getting on and walking up to her are on foot: scene.hpp's riding rule).
    if (a.find("Horse") != std::string_view::npos && !StartsWith(a, "Dismoun") && a != "HorseAccess") return BLook::dim;
    if (StartsWith(a, "Rideon") || StartsWith(a, "RideOn") || StartsWith(a, "RideJump")) return BLook::dim;
    return BLook::shown;
}
// The game's own dimmed button: alpha 70 of 255 (the original's disabled C and B buttons).
inline constexpr std::uint32_t kDimAlpha = 70;
inline std::uint32_t Dimmed(std::uint32_t tint) {
    const std::uint32_t a = (tint >> 24) & 0xFFu;
    return (tint & 0x00FFFFFFu) | (((a * kDimAlpha + 127) / 255) << 24);
}

// What a sample reads, handed in (the game's flags on the calc thread; fakes in the tests).
struct Reads {
    ReadFn read;
    std::function<std::optional<std::int32_t>(std::uint32_t)> get_int;
    std::function<std::optional<std::uint32_t>(std::uint32_t)> get_enum;
    std::function<std::optional<std::string>(std::uint32_t)> get_string64;
};
inline Stats Sample(const Reads& r, std::uint64_t p2_actor, bool adult) {
    Stats s;
    if (const auto life = LifeOf(r.read, p2_actor)) s.life = life->first, s.max_life = life->second;
    const auto num = [&](std::uint32_t h) { return r.get_int ? r.get_int(h).value_or(-1) : -1; };
    s.mp_max = num(hash::kMPMax);
    s.mp = s.mp_max > 0 ? std::clamp(num(hash::kMP), 0, s.mp_max) : -1;
    s.rupees = num(hash::kRupees);
    if (s.rupees > 9999) s.rupees = 9999;
    if (r.get_string64)
        if (const auto w = r.get_string64(hash::kEquipWeapon)) s.sword = SwordIcon(*w), s.weapon = *w;
    if (r.get_enum)
        if (const auto v = r.get_enum(adult ? hash::kItemAdult : hash::kItemChild)) s.item = ItemIcon(*v);
    return s;
}

// The last sample, from the calc thread to the draw thread. Stale after kStaleMs (player 2 left, the game paused
// its frame step, a scene change): the draw then shows nothing.
class Board {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    using Clock = std::chrono::steady_clock;
    void Set(const Stats& s, Clock::time_point now = Clock::now()) {
        std::lock_guard lock(m_);
        s_ = s, at_ = now, has_ = true;
    }
    void Clear() {
        std::lock_guard lock(m_);
        has_ = false;
    }
    std::optional<Stats> Get(Clock::time_point now = Clock::now()) const {
        std::lock_guard lock(m_);
        if (!has_ || now - at_ > std::chrono::milliseconds(kStaleMs)) return std::nullopt;
        return s_;
    }

private:
    mutable std::mutex m_;
    Stats s_;
    Clock::time_point at_{};
    bool has_ = false;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

// Samples at most every kEvery-th calc frame (the flag tables are walked; ten times a second is plenty).
class Pace {
public:
    static constexpr int kEvery = 6;
    bool Due() { return n_++ % kEvery == 0; }

private:
    int n_ = 0;
};

// ---- Player 2's HUD laid out ---------------------------------------------------------------------------------------
// In the game HUD's own 1280 x 720 grid (as coop_draw.cpp's kGameHeight), measured on the game's full-screen HUD at
// 1920 x 1080: hearts centred 39 px apart from (102, 76), so 26 apart from (68, 51) here, each picture 32 (96 at 2160
// lines). The rest has no picture to measure yet ([guess], for the art review): the magic bar under the hearts as the
// original game had it, the rupees bottom left, the sword and item buttons top right.

enum class Art : std::uint8_t { Heart0, Heart1, Heart2, Heart3, Heart4, MpBase, MpFill, Rupee, ItemBase, KeyB, Icon };

struct Piece {
    Art art = Art::Heart0;
    std::string icon;             // Art::Icon: the icon's name
    Box at;                       // window pixels
    std::uint32_t tint = 0xFFFFFFFFu;
    bool operator==(const Piece&) const = default;
};
struct Text {
    float x = 0, y = 0, px = 0;
    std::string s;
};
struct Layout {
    std::vector<Piece> pieces;
    std::vector<Text> texts;
};

inline constexpr float kGridW = 1280.0f, kGridH = 720.0f;
// (round M8: beside player 1's fitted HUD the 32 px hearts drew 12 px wide where the game's drew 17, at the same
// places and steps: the picture has more margin than the game's heart. 45 matches.)
inline constexpr float kHeartX = 68.0f, kHeartY = 51.0f, kHeartPx = 45.0f, kHeartStep = 26.0f;
inline constexpr int kHeartsPerRow = 10, kMostHearts = 40;
inline constexpr float kMpH = 7.0f, kMpLevelW = 169.0f, kMpGap = 8.0f;   // 507 x 21 at 2160 lines: one level
inline constexpr float kMpFillW = 64.0f / 43.0f;                        // a fill segment's width over its height
inline constexpr float kRupeeX = 52.0f, kRupeeBottom = 44.0f, kRupeePx = 34.0f, kRupeeTextPx = 26.0f;
inline constexpr float kButtonPx = 64.0f, kButtonTop = 28.0f, kButtonRight = 44.0f, kButtonGap = 12.0f;
// (round M9: Longshot's FPS counter is drawn in the window's top right corner, about 70 px of 1080 high, which in side by
// side is player 2's HUD's top right: the buttons go just below it there, 108 grid units = 81 px at half size)
inline constexpr float kButtonTopLow = 108.0f;
// Where the buttons' top goes: low when the HUD box reaches the window's top right corner (`window_w` wide).
inline float ButtonTop(const Box& hud, float window_w, bool low_on = ButtonsLowOn()) {
    const bool corner = hud.y < 1.0f && hud.x + hud.w >= window_w - 1.0f && window_w > 0;
    return low_on && corner ? kButtonTopLow : kButtonTop;
}
inline constexpr std::uint32_t kBaseTint = 0xB4000000u;   // IM_COL32(0, 0, 0, 180): the round bases are grey masks
inline constexpr std::uint32_t kMpBaseTint = 0xC8000000u;

// The rupee icon and count, bottom left of `box` (the game HUD's grid scaled into it).
inline void PlaceRupees(const Box& box, int rupees, Layout& out) {
    if (rupees < 0 || !(box.w > 0) || !(box.h > 0)) return;
    const float u = box.h / kGridH;
    const auto at = [&](float gx, float gy, float gw, float gh) { return Box{box.x + gx * u, box.y + gy * u, gw * u, gh * u}; };
    const float y = kGridH - kRupeeBottom - kRupeePx;
    out.pieces.push_back({Art::Rupee, {}, at(kRupeeX, y, kRupeePx, kRupeePx)});
    const Box t = at(kRupeeX + kRupeePx + 6, y + (kRupeePx - kRupeeTextPx) / 2, 0, 0);
    out.texts.push_back({t.x, t.y, kRupeeTextPx * u, std::to_string(rupees)});
}

// `low`: where the bottom pieces (the rupees) go, the box at the view's bottom (hudfit, coop_local_hud_anchor.h);
// none: the same box as the rest, as before. `b_button`: the sword's B button too (rc2hud-6: not by default, NoBOn).
inline Layout Place(const Box& hud, const Stats& s, bool buttons, float button_top = kButtonTop, const Box* low = nullptr,
                    bool b_button = !NoBNow()) {
    Layout out;
    if (!(hud.w > 0) || !(hud.h > 0)) return out;
    const float u = hud.h / kGridH;
    const auto at = [&](float gx, float gy, float gw, float gh) { return Box{hud.x + gx * u, hud.y + gy * u, gw * u, gh * u}; };
    float below = kHeartY;   // (the grid y under the hearts)
    if (s.max_life > 0) {
        const int hearts = std::clamp((s.max_life + 3) / 4, 0, kMostHearts);
        for (int i = 0; i < hearts; i++) {
            const int q = std::clamp(s.life - 4 * i, 0, 4);
            const float cx = kHeartX + (i % kHeartsPerRow) * kHeartStep,
                        cy = kHeartY + (i / kHeartsPerRow) * CoopLocalHeartsFx::RowStep();   // (rc2hud-0: the game's 20)
            out.pieces.push_back({static_cast<Art>(q), {}, at(cx - kHeartPx / 2, cy - kHeartPx / 2, kHeartPx, kHeartPx)});
        }
        below = kHeartY + ((hearts + kHeartsPerRow - 1) / kHeartsPerRow - 1) * CoopLocalHeartsFx::RowStep() + kHeartPx / 2;
    }
    if (s.mp_max > 0) {
        const float levels = std::clamp(s.mp_max / 240.0f, 0.25f, 2.0f);
        // (rc2hud-25, B090) The hardware's place and size (coop_local_mp_bar.h) under the last row of hearts' middle;
        // LICHII_COOP_LOCAL_P2MP_PLACE=0: RC2's, 8 under the heart pictures and 7 thick.
        const CoopLocalMpBar::Rect bar =
            CoopLocalMpBar::Enabled()
                ? CoopLocalMpBar::Place(kHeartX, s.max_life > 0 ? below - kHeartPx / 2 : kHeartY, levels)
                : CoopLocalMpBar::Rect{kHeartX - kHeartPx / 2 + 4, below + kMpGap, kMpLevelW * levels, kMpH};
        const float x = bar.x, y = bar.y, w = bar.w, h = bar.h;
        out.pieces.push_back({Art::MpBase, {}, at(x, y, w, h), kMpBaseTint});
        // The fill: whole segments, then the last one narrowed to what is left.
        const float fill = w * std::clamp(static_cast<float>(s.mp) / s.mp_max, 0.0f, 1.0f);
        const float seg = h * kMpFillW;
        for (float fx = 0; fx < fill - 0.01f; fx += seg)
            out.pieces.push_back({Art::MpFill, {}, at(x + fx, y, std::min(seg, fill - fx), h)});
    }
    PlaceRupees(low != nullptr ? *low : hud, s.rupees, out);
    if (buttons) {
        // Right to left: the item button, then (b_button only) the sword's B button left of it. The item button keeps
        // its place either way.
        const float item_x = kGridW - kButtonRight - kButtonPx, b_x = item_x - kButtonGap - kButtonPx;
        const auto button = [&](float x, const std::string& icon, bool key_b, bool dim) {
            const auto tint = [dim](std::uint32_t t) { return dim ? Dimmed(t) : t; };
            out.pieces.push_back({Art::ItemBase, {}, at(x, button_top, kButtonPx, kButtonPx), tint(kBaseTint)});
            if (!icon.empty()) {
                const float in = kButtonPx * 0.12f;
                out.pieces.push_back({Art::Icon, icon, at(x + in, button_top + in, kButtonPx - 2 * in, kButtonPx - 2 * in),
                                      tint(0xFFFFFFFFu)});
            }
            if (key_b) {
                const float k = kButtonPx * 0.4f;
                out.pieces.push_back({Art::KeyB, {}, at(x - k * 0.15f, button_top + kButtonPx - k * 0.85f, k, k),
                                      tint(0xFFFFFFFFu)});
            }
        };
        if (b_button && !s.sword.empty() && s.b != BLook::hidden) button(b_x, s.sword, true, s.b == BLook::dim);
        // (hidden: the game's HUD has no buttons then, so the item button goes too; dimmed is B's own)
        if (!s.item.empty() && s.b != BLook::hidden) button(item_x, s.item, false, false);
    }
    return out;
}

}  // namespace CoopLocalHud
