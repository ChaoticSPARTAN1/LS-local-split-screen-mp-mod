// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the game's pick-up window and its count rows in the half of the player who picked the thing up
// (stream rc2hud-9, HUD-INVENTORY H16, ledger B039). Credit: ChaoticSPARTAN1.
//
// The game's two screens (layouts read from romfs UI/Layout2Archive/Common...blarc, 2026-11-21; vtables from
// game_names.tsv, "checked"):
//  - NumDisplay_00, UINumDisplayScreen 0x84c0a140: the counters that slide in at the top right when a count changes.
//    N_NumDisplayFirst_00 (the rupees), N_NumDisplaySecond_00 188 below it (another count: a PaNumDisplay_00 part,
//    icon + number + "/ total", IsTotalVisible), and under that N_Bottle_00 (five PaNumDisplayBottle_00 slots, anims
//    BottleIn / BottleOut). Pane sums: x +1290..+1580, y +926 / +738 of the +-1920 x +-1080 layout: top right.
//  - PickUpWin_00, UIPickUpScreen 0x84c0ac28: a window with the thing's icon (Pa_ReplaceIcon_00), a light behind it
//    and "n / total" (T_Num_00, T_NumTotal_00, IsNumVisible, IsExpansionActor), at N_Pos_00 y +140: just above the
//    middle of the picture.
// The game has ONE of each. In split both were "not in the table" (coop_local_hud_anchor.h): fitted into player 1's
// TOP 16:9 box, so the window sat at y ~235 of his 1080 half instead of just above its middle, and a thing player 2
// picked up showed its window in HIS half, never in hers (ledger B039) [inference: no round has picked anything up].
//
// What this does (LICHII_COOP_LOCAL_PICKUP_HALF, on unless "0"; only while the views are split):
//  - Each screen gets its own place in a view: NumDisplay_00 at the view's top right, PickUpWin_00 in its middle
//    (the same anchor box math as hudfit: CoopLocalHudAnchor::AnchoredBox).
//  - It goes into the view of the player who picked up last: whoever's Link a pickup actor (a rupee, ammo, a Gold
//    Skulltula token, a silver rupee, a heart piece, a fairy or bug) left the actor list next to (kTakeM, as the online
//    drops' own pickup rule, coop_drops.h), or whose Link plays a bottle command (BottleSwing, ...). Held kShowMs after
//    that pickup, then back to player 1's view (where the game keeps it at rest). Nobody known: player 1's (as before).
//    Each screen prefers its own kinds (the count rows: rupees, ammo, bottles, catches; the window: tokens, silver rupees,
//    heart pieces), so two pickups at once by two players each keep their own screen.
//  - "=p1": only the places in player 1's view (never moved to player 2's).
//  - Size (with stream rc2-auto-7's full-size HUD, coop_local_hud_anchor.h FullBox / BoxFor): NumDisplay_00 keeps to
//    the top right, a side, so it takes auto-7's side-screen box: the whole picture's scale with its right edge on the
//    view's right edge, the same box as player 1's full-size PlayerStatus_00 (coop_local_hud_full.h StatusPlan) and
//    player 2's item buttons (P2HudRight). So the count rows sit next to the item slot exactly as in the whole picture
//    (review 1, B1: the half-scale top box put them on the full-size item slot). Which switch decides: player 1's view
//    LICHII_COOP_LOCAL_HUD_FULL / _FULL_SIDES (SidesOn, as his other side screens), player 2's _FULL / _FULL_P2
//    (P2FullOn, as her item buttons). PickUpWin_00 is a middle screen: the old box, as auto-7's rule (FullFor).
// Same mechanism as the F6 prompts (coop_local_quickswap.h FitFor: a game screen fitted into its owner's view) and
// hudfit's anchors; only the owner rule is new. Composes with rc2ui-hud2's rupee pop-up (coop_local_rupee_pop.h):
// while the game's NumDisplay_00 is in player 2's half, the module's pop-up is drawn in player 1's instead (it would
// sit on the game's own in hers): LICHII_COOP_LOCAL_PICKUP_RUPEE_SWAP=0 keeps the pop-up where it was.
//
// Standard C++ only, so the tests build it (tests/lichii/local_pickup_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_layout.h"
#include "coop_local_split.h"

namespace CoopLocalPickup {

// ---- The game's screens ---------------------------------------------------------------------------------------------
inline constexpr std::uint64_t kNumDisplayScreen = 0x84c0a140;   // UINumDisplayScreen (NumDisplay_00)
inline constexpr std::uint64_t kPickUpScreen = 0x84c0ac28;       // UIPickUpScreen (PickUpWin_00)
enum class Screen : std::uint8_t { num_display, pick_up };
inline std::optional<Screen> ScreenOf(std::uint64_t vtable) {
    if (vtable == kNumDisplayScreen) return Screen::num_display;
    if (vtable == kPickUpScreen) return Screen::pick_up;
    return std::nullopt;
}
inline const char* LayoutOf(Screen s) { return s == Screen::num_display ? "NumDisplay_00" : "PickUpWin_00"; }
// Where its pieces are in the game's layout (above): the side of a view the screen keeps to.
inline CoopLocalHudAnchor::Anchor AnchorOf(Screen s) {
    using namespace CoopLocalHudAnchor;
    return s == Screen::num_display ? Anchor{V::Top, H::Right} : Anchor{V::Middle, H::Middle};
}

// ---- Switches (read once by the callers) ----------------------------------------------------------------------------
enum class Mode : std::uint8_t { off, p1, on };
inline Mode ModeFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_PICKUP_HALF")) {
    if (value == nullptr) return Mode::on;
    if (std::strcmp(value, "0") == 0 || std::strcmp(value, "off") == 0) return Mode::off;
    if (std::strcmp(value, "p1") == 0) return Mode::p1;
    return Mode::on;
}
inline const char* NameOf(Mode m) { return m == Mode::off ? "off" : m == Mode::p1 ? "p1" : "on"; }
// How long a pickup keeps its screen in the picker's view [guess: the game's own window time is not measured].
inline constexpr std::int64_t kShowMs = 4000;
inline std::int64_t ShowMsFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_PICKUP_SHOW_MS")) {
    if (value == nullptr || *value == '\0') return kShowMs;
    char* end = nullptr;
    const long v = std::strtol(value, &end, 10);
    if (end == value || *end != '\0') return kShowMs;
    return std::clamp<std::int64_t>(v, 1000, 15000);
}
inline bool RupeeSwapOn(const char* value = std::getenv("LICHII_COOP_LOCAL_PICKUP_RUPEE_SWAP")) {
    return !CoopLocalHud::Off(value);
}

// ---- What was picked up ---------------------------------------------------------------------------------------------
enum class Kind : std::uint8_t { none, rupee, silver, ammo, token, heart_piece, catchable, bottle, heal };
inline const char* NameOf(Kind k) {
    switch (k) {
    case Kind::rupee: return "rupee";
    case Kind::silver: return "silver rupee";
    case Kind::ammo: return "ammo";
    case Kind::token: return "Gold Skulltula token";
    case Kind::heart_piece: return "heart piece";
    case Kind::catchable: return "fairy or bug";
    case Kind::bottle: return "bottle";
    case Kind::heal: return "recovery heart";
    default: return "none";
    }
}
// Quarter-hearts restored when a player touches a world heart or loose fairy. 0 = not a world heal pickup.
inline int HealQuartersFor(std::string_view name) {
    if (name == "Obj_Heart" || name == "Obj_Heart_InWater" || name == "Obj_Heart_Shootable") return 4;
    if (name == "Obj_Fairy" || name == "Obj_Fairy_FromButterfly") return 32;
    return 0;
}
inline bool P2HealPickupsOn(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_HEAL_PICKUPS")) {
    return !CoopLocalHud::Off(value);
}
// Thread-safe per-seat heal queue filled by CoopLocalPickupGame::Walker and drained by Game::StepMoments. Seat 0 is P1.
struct HealBatch {
    std::array<int, 4> quarters{};
    int total = 0;
    int isolated = -1;
    std::uint64_t actor = 0;   // single recovery heart only
};

class HealQueue {
public:
    void Add(int seat, int quarters, bool isolated = false, std::uint64_t actor = 0) {
        if (seat < 0 || seat > 3 || quarters <= 0) return;
        std::lock_guard lock(mutex_);
        batch_.isolated = isolated && batch_.total == 0 ? seat : -1;
        batch_.actor = batch_.total == 0 && quarters == 4 ? actor : 0;
        batch_.quarters[static_cast<std::size_t>(seat)] += quarters;
        batch_.total += quarters;
    }

    // Consume the quantities and collector identity together across the two threads.
    HealBatch Drain() {
        std::lock_guard lock(mutex_);
        const auto result = batch_;
        batch_ = {};
        return result;
    }

    void Clear() { Drain(); }

private:
    std::mutex mutex_;
    HealBatch batch_;
};
inline HealQueue& TheHealQueue() {
    static HealQueue q;
    return q;
}
// The pickup actors (romfs Pack/Actor names; the drops are coop_drops.cpp kDrops).
inline Kind KindOf(std::string_view name) {
    static constexpr std::array<std::string_view, 5> rupees{
        {"Obj_Rupee_Green", "Obj_Rupee_Blue", "Obj_Rupee_Red", "Obj_Rupee_Purple", "Obj_Rupee_Gold"}};
    static constexpr std::array<std::string_view, 10> ammo{
        {"Obj_ArrowBundle_Small", "Obj_ArrowBundle_Medium", "Obj_ArrowBundle_Large", "Obj_Bomb", "Obj_Bombchu",
         "Obj_DekuNut", "Obj_DekuSeed", "Obj_DekuStick", "Obj_Arrow_Fire", "Obj_ScrubBusinessSeed"}};
    static constexpr std::array<std::string_view, 5> pieces{
        {"Obj_Heart_Piece", "Obj_GerudoValley_Heart_Piece", "Obj_Heart_Piece_Digging_Hole", "Obj_Heart_Piece_MiniGame",
         "Obj_Heart_Container"}};
    for (std::string_view n : rupees)
        if (name == n) return Kind::rupee;
    for (std::string_view n : ammo)
        if (name == n) return Kind::ammo;
    for (std::string_view n : pieces)
        if (name == n) return Kind::heart_piece;
    if (name == "Obj_Rupee_Silver" || name == "Obj_RupeeToken_Silver") return Kind::silver;
    if (name == "Obj_Token_Gold" || name == "Obj_Dungeon_SmallKey" || name == "Obj_MiniGame_SmallKey" ||
        name.starts_with("Obj_Dungeon_SmallKey_"))
        return Kind::token;
    if (name == "Obj_Fairy" || name == "Obj_Fairy_FromButterfly" || name == "Animal_Insect" ||
        name.starts_with("Animal_Kokiri_Insect_") || name.starts_with("Animal_Fish_"))
        return Kind::catchable;
    if (name == "Obj_Heart" || name == "Obj_Heart_InWater" || name == "Obj_Heart_Shootable") return Kind::heal;
    return Kind::none;
}
// A Player's AS command that fills or empties a bottle (Player_Child/Adult.root.asb: BottleSwing, BottleCatchSquat,
// DemoGetBottleContent, DemoDrinkBottle, DemoOutBottle..., DemoInsertBottle) [inference: the names are the AS file's;
// which one plays at a catch is not seen yet]. Not the poses that only carry one (Pose_Bottle*, Wait_Bottle*).
inline bool BottleCommand(std::string_view command) {
    if (command.find("Bottle") == std::string_view::npos) return false;
    return !(command.starts_with("Pose_") || command.starts_with("Wait_") || command.starts_with("Equip_") ||
             command.starts_with("Rolling_") || command.starts_with("Stair_") || command.starts_with("Damage_") ||
             command.starts_with("Hover_") || command.starts_with("Cliff_") || command.starts_with("LockOn_"));
}
// The kinds each screen is first for (the other kinds still count when nothing of its own is there).
inline bool Prefers(Screen s, Kind k) {
    if (s == Screen::num_display) return k == Kind::rupee || k == Kind::ammo || k == Kind::bottle || k == Kind::catchable;
    return k == Kind::token || k == Kind::silver || k == Kind::heart_piece;
}

struct Take {
    int seat = -1;             // 0: player 1, 1: player 2 (3 and 4 later)
    Kind kind = Kind::none;
    std::int64_t at_ms = 0;    // when it was seen last (a bottle command: each walk while it plays)
    float metres = 0;          // its Link's distance (0 for a bottle command)
    std::string what;          // the actor's name, or the command
    std::int64_t since_ms = -1;   // when it began (a bottle command that plays on); -1: at_ms
    bool isolated = false;  // one recovery heart, only one of two players in contact
    std::uint64_t actor = 0;
    bool operator==(const Take&) const = default;
};
// When a take began: what orders two takes (review 1, S2). A bottle command seen on every walk while it plays (a
// potion is drunk for ~3 s) keeps its start, so a real pickup made after it began is newer and keeps its screen.
inline std::int64_t SinceOf(const Take& t) { return t.since_ms >= 0 ? t.since_ms : t.at_ms; }
// A bottle command seen again within this time is the same one going on; after a longer gap it is a new one.
inline constexpr std::int64_t kBottleGapMs = 500;

// ---- Who took a pickup (one walk of the actor list at a time) ------------------------------------------------------
using V3 = std::array<float, 3>;
struct Thing {
    std::uint64_t address = 0;
    Kind kind = Kind::none;
    V3 pos{};
    std::string name;
};
struct Link {
    int seat = 0;
    V3 pos{};
    std::uint64_t actor = 0;
};
inline float Distance(const V3& a, const V3& b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}
inline bool Finite(const V3& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

inline constexpr float kContact = 1.25f, kPartnerClear = 1.5f;
inline bool Isolated(const V3& heart, const V3& collector, const V3& partner) {
    return Finite(heart) && Finite(collector) && Finite(partner) &&
           Distance(heart, collector) < kContact && Distance(heart, partner) > kPartnerClear;
}

// A cosmetic effect can precede the next actor walk. Unlike a disappearance,
// proximity can identify its recipient only if no other pickup is in reach.
inline const Thing* OnlyHeart(const std::vector<Thing>& things, const V3& collector, const V3& partner) {
    const Thing* result = nullptr;
    for (const auto& t : things) {
        if (t.kind == Kind::none) continue;
        if (!Finite(t.pos)) return nullptr;
        if (Distance(t.pos, partner) < kContact) return nullptr;
        if (Distance(t.pos, collector) >= kContact) continue;
        if (result || !t.address || t.name != "Obj_Heart" || t.kind != Kind::heal ||
            !Isolated(t.pos, collector, partner)) return nullptr;
        result = &t;
    }
    return result;
}

// A first-acquisition cinematic can start before the corresponding item disappears.
// Save isolated contacts on the calc thread. Proximity alone never grants a pickup.
// A first recovery heart also has to disappear from the list at the end of the event.
class TutorialContact {
public:
    void Observe(const std::vector<Thing>& things, const std::vector<Link>& links, std::int64_t now) {
        if (links.size() != 2 || links[0].seat == links[1].seat) {
            *this = {};
            return;
        }
        auto& scan = scans_[next_++ % scans_.size()];
        scan.at = now;
        scan.near = {};
        scan.hearts.clear();
        scan.seat = -1;
        scan.sole = 0;
        int nearby = 0;
        for (const auto& link : links) {
            if (link.seat < 0 || link.seat > 1 || !Finite(link.pos)) {
                *this = {};
                return;
            }
            for (const auto& thing : things) {
                if (thing.kind != Kind::none && Distance(thing.pos, link.pos) < kContact) {
                    ++nearby;
                    scan.near[static_cast<std::size_t>(link.seat)] = true;
                    const auto& partner = links[0].seat == link.seat ? links[1] : links[0];
                    if (thing.kind == Kind::heal && thing.address && Isolated(thing.pos, link.pos, partner.pos)) {
                        scan.seat = link.seat;
                        scan.hearts.push_back(thing.address);
                        if (thing.name == "Obj_Heart") scan.sole = thing.address;
                    }
                }
            }
        }
        if (nearby != 1) scan.sole = 0;
    }
    // Query at the native life increase. The next actor walk may already
    // have lost the heart. Only an uncontested, recent contact can identify it.
    std::uint64_t SoleHeart(std::int64_t now, int collector) const {
        if (collector < 0 || collector > 1) return 0;
        std::uint64_t sole = 0;
        for (const auto& scan : scans_) {
            if (!scan.at || scan.at > now || now - scan.at > 200 || (!scan.near[0] && !scan.near[1])) continue;
            if (!scan.sole || scan.seat != collector || (sole && sole != scan.sole)) return 0;
            sole = scan.sole;
        }
        return sole;
    }
    int Collector(std::int64_t request_ms) const {
        const auto fresh = [request_ms](std::int64_t at) {
            return at > 0 && at <= request_ms && request_ms - at <= 200;
        };
        bool first = false, second = false;
        for (const auto& scan : scans_) {
            if (!fresh(scan.at)) continue;
            first |= scan.near[0];
            second |= scan.near[1];
        }
        return first == second ? -1 : (second ? 1 : 0);
    }
    // Several hearts can lie close together in a hut. Match the actor removed,
    // without guessing which of these the player will receive. Keep prior walks
    // because a walk can occur between accepting and processing an event.
    std::vector<std::uint64_t> Hearts(std::int64_t request_ms, int collector) const {
        if (collector < 0 || collector != Collector(request_ms)) return {};
        const Scan* recent = nullptr;
        for (const auto& scan : scans_) {
            if (scan.seat == collector && scan.at <= request_ms && request_ms - scan.at <= 200 &&
                (!recent || recent->at < scan.at)) recent = &scan;
        }
        return recent ? recent->hearts : std::vector<std::uint64_t>{};
    }
private:
    struct Scan {
        std::int64_t at = 0;
        std::uint64_t sole = 0;
        std::array<bool, 2> near{};
        int seat = -1;
        std::vector<std::uint64_t> hearts;
    };
    std::array<Scan, 4> scans_{};
    std::size_t next_ = 0;
};
inline TutorialContact& Tutorial() {
    static TutorialContact contact;
    return contact;
}

class Tracker {
public:
    static constexpr float kTakeM = 2.5f;            // as CoopDrops::Sync::kTakeM: a Link this near took it
    static constexpr std::size_t kUnloadCount = 3;   // this many gone in one walk: unloaded, nobody took them
    static constexpr std::size_t kMost = 256;        // pickups kept per walk

    // One complete walk of the list: the pickups on it and every Link. The takes it found: a pickup on the last walk
    // that is gone now, with a Link within kTakeM of where it last was (that walk's place of the Link or this one's;
    // the nearest Link wins). None on a scene's first walk, after a scene change, for a walk with no Link, or when
    // kUnloadCount or more went at once.
    std::vector<Take> Walk(const std::string& scene, const std::vector<Thing>& things, const std::vector<Link>& links,
                           std::int64_t now_ms) {
        std::vector<Take> out;
        if (scene != scene_ || !had_) {
            Keep(scene, things, links);
            return out;
        }
        std::map<std::uint64_t, const Thing*> now;
        for (const Thing& n : things) now[n.address] = &n;
        std::vector<const Thing*> gone;
        for (const auto& [address, t] : last_) {
            const auto it = now.find(address);
            if (it == now.end() || it->second->kind != t.kind || it->second->name != t.name) gone.push_back(&t);
        }
        if (!gone.empty() && gone.size() < kUnloadCount && (!links.empty() || !links_.empty())) {
            for (const Thing* g : gone) {
                if (!Finite(g->pos)) continue;
                int seat = -1;
                float best = kTakeM;
                for (const std::vector<Link>* ls : std::array<const std::vector<Link>*, 2>{&links_, &links})
                    for (const Link& l : *ls) {
                        if (!Finite(l.pos)) continue;
                        const float d = Distance(l.pos, g->pos);
                        if (d < best) best = d, seat = l.seat;
                    }
                if (seat < 0) continue;
                Take take{seat, g->kind, now_ms, best, g->name};
                if (g->kind == Kind::heal) take.actor = g->address;
                // An estimated picker is enough to supply missing health. Moving
                // a native credit needs stronger evidence on both actor walks.
                const auto apart = [&](const std::vector<Link>& players) {
                    if (players.size() != 2) return false;
                    const auto& a = players[0];
                    const auto& b = players[1];
                    if (a.seat == b.seat || a.seat + b.seat != 1) return false;
                    return Distance((a.seat == seat ? b : a).pos, g->pos) > kPartnerClear;
                };
                take.isolated = g->kind == Kind::heal && gone.size() == 1 && best < kContact &&
                                apart(links_) && apart(links);
                out.push_back(std::move(take));
            }
        }
        Keep(scene, things, links);
        return out;
    }
    void Reset() { last_.clear(), links_.clear(), scene_.clear(), had_ = false; }
    std::size_t Tracked() const { return last_.size(); }

private:
    void Keep(const std::string& scene, const std::vector<Thing>& things, const std::vector<Link>& links) {
        scene_ = scene, had_ = true, links_ = links;
        last_.clear();
        for (const Thing& t : things) {
            if (t.kind == Kind::none) continue;
            if (last_.size() >= kMost) break;
            last_[t.address] = t;
        }
    }
    std::string scene_;
    bool had_ = false;
    std::map<std::uint64_t, Thing> last_;
    std::vector<Link> links_;
};

// The actor walk's name cache (coop_local_pickup_game.h, review 1, S3). An address known as some other actor (not a
// pickup, not a Player) is not read by name on every walk. It still counts as that actor only while its name pointer
// (the actor's kActorName field) reads the same, and its name is read again every kRecheckWalks walks anyway (a
// grass or bush actor freed and its drop placed at the same address between two walks would else never be tracked).
// Addresses are staggered so only ~1/kRecheckWalks of them are read again on a walk.
inline constexpr unsigned kRecheckWalks = 16;
inline bool RecheckDue(std::uint64_t address, unsigned walk) {
    return ((address >> 4) + walk) % kRecheckWalks == 0;
}
inline bool OtherStillHolds(std::uint64_t address, unsigned walk, std::uint64_t name_ptr_then,
                            std::optional<std::uint64_t> name_ptr_now) {
    return name_ptr_now && *name_ptr_now == name_ptr_then && !RecheckDue(address, walk);
}

// ---- Whose view each screen goes into -------------------------------------------------------------------------------
// The newest take for `s` seen within show_ms of now: its own kinds first, then any. None: player 1's view. "Newest"
// is by when a take began (SinceOf), so a bottle command that plays on does not take the screen from a pickup made
// after it began (review 1, S2).
inline std::optional<Take> OwnerTake(Screen s, const std::vector<Take>& recent, std::int64_t now_ms, std::int64_t show_ms) {
    const Take* own = nullptr;
    const Take* any = nullptr;
    for (const Take& t : recent) {
        if (t.seat < 0 || t.kind == Kind::none || t.at_ms > now_ms || now_ms - t.at_ms > show_ms) continue;
        if (any == nullptr || SinceOf(t) >= SinceOf(*any)) any = &t;
        if (Prefers(s, t.kind) && (own == nullptr || SinceOf(t) >= SinceOf(*own))) own = &t;
    }
    if (own != nullptr) return *own;
    if (any != nullptr) return *any;
    return std::nullopt;
}
inline int OwnerSeat(Mode mode, Screen s, const std::vector<Take>& recent, std::int64_t now_ms, std::int64_t show_ms) {
    if (mode != Mode::on) return 0;
    const auto t = OwnerTake(s, recent, now_ms, show_ms);
    return t ? t->seat : 0;
}

// The screen's fit in `view`: at its side of the view, or the stretch fit. `full` (rc2-auto-7): a screen at a side
// (NumDisplay_00) at the whole picture's scale (BoxFor / FullBox); not `full`, or a middle screen: the keep fit's
// scale (AnchoredBox), as before.
inline CoopLocalSplit::Fit FitIn(Screen s, const CoopLocalLayout::Rect& view, int whole_w, int whole_h,
                                 CoopLocalHud::FitMode mode, bool full = false) {
    if (mode == CoopLocalHud::FitMode::Stretch) return CoopLocalHud::P1Fit(view, whole_w, whole_h, mode);
    using namespace CoopLocalHudAnchor;
    return FitOf(BoxFor(BoxOf(view), static_cast<float>(whole_w), static_cast<float>(whole_h), AnchorOf(s), full),
                 whole_w, whole_h);
}
// (rc2-auto-7) Whether the screens in a seat's view take the full size: player 1's view as his side screens
// (`sides`, SidesOn), player 2's as her item buttons (`p2_full`, P2FullOn). Seats 3 and 4 use player 1's view.
inline bool FullIn(int seat, bool sides, bool p2_full) { return seat == 1 ? p2_full : sides; }
// The view for `seat`: views[seat] while there is one, else player 1's.
inline const CoopLocalLayout::Rect& ViewFor(int seat, const CoopLocalLayout::Rect& p1_view, const CoopLocalLayout::Rect* views,
                                            int count) {
    if (seat >= 1 && views != nullptr && seat < count && views[seat].w > 0 && views[seat].h > 0) return views[seat];
    return p1_view;
}

// ---- Shared between the threads -------------------------------------------------------------------------------------
// The takes (the HUD sample writes, the HUD site reads) and where the game's NumDisplay_00 is now (the HUD site
// writes, the draw thread reads for the rupee pop-up).
class Board {
public:
    static constexpr std::size_t kKeep = 16;
    void Add(const Take& t) {
        std::lock_guard lk(mu_);
        // (a bottle command plays for many samples: one take per seat and command while it goes on, seen-time moved on,
        // its start kept (review 1, S2); seen again after kBottleGapMs: a new command, a new take)
        for (Take& o : takes_)
            if (o.seat == t.seat && o.kind == Kind::bottle && t.kind == Kind::bottle && o.what == t.what &&
                t.at_ms >= o.at_ms && t.at_ms - o.at_ms <= kBottleGapMs) {
                if (o.since_ms < 0) o.since_ms = o.at_ms;
                o.at_ms = t.at_ms;
                return;
            }
        takes_.push_back(t);
        while (takes_.size() > kKeep) takes_.pop_front();
    }
    std::vector<Take> Recent() const {
        std::lock_guard lk(mu_);
        return {takes_.begin(), takes_.end()};
    }
    void Clear() {
        std::lock_guard lk(mu_);
        takes_.clear();
    }
    // NumDisplay_00's seat as the HUD site fitted it at `now_ms` (-1: not fitted by this file).
    void SetNumDisplay(int seat, std::int64_t now_ms) {
        num_seat_.store(seat, std::memory_order_relaxed);
        num_at_.store(now_ms, std::memory_order_relaxed);
    }
    // Its seat now: -1 when it was not fitted in the last kStaleMs (the picture is whole, the switch is off).
    static constexpr std::int64_t kStaleMs = 250;
    int NumDisplaySeat(std::int64_t now_ms) const {
        const std::int64_t at = num_at_.load(std::memory_order_relaxed);
        if (at == 0 || now_ms - at > kStaleMs || now_ms < at - kStaleMs) return -1;
        return num_seat_.load(std::memory_order_relaxed);
    }

private:
    mutable std::mutex mu_;
    std::deque<Take> takes_;
    std::atomic<int> num_seat_{-1};
    std::atomic<std::int64_t> num_at_{0};
};
inline Board& TheBoard() {
    static Board b;
    return b;
}

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The draw thread (rc2ui-hud2's rupee pop-up): the game's NumDisplay_00 is in player 2's half now.
inline bool GameCountsInP2(std::int64_t now_ms = NowMs()) { return TheBoard().NumDisplaySeat(now_ms) == 1; }

// ---- The HUD site (calc thread) -------------------------------------------------------------------------------------
// The fit for a canvas of screen `vtable` while the views are split, or none for any other screen (or the switch
// off). `views`: each player's view as the split places them (count of them); `p1_view` player 1's. Says each change
// of a screen's owner (`say`, 60 lines at most).
inline std::optional<CoopLocalSplit::Fit> FitNow(std::uint64_t vtable, const CoopLocalLayout::Rect& p1_view,
                                                 const CoopLocalLayout::Rect* views, int count, int whole_w, int whole_h,
                                                 CoopLocalHud::FitMode fit_mode,
                                                 const std::function<void(const std::string&)>& say = {}) {
    static const Mode mode = ModeFrom();
    static const std::int64_t show_ms = ShowMsFrom();
    static const bool sides = CoopLocalHudAnchor::SidesOn(), p2_full = CoopLocalHudAnchor::P2FullOn();   // (rc2-auto-7)
    if (mode == Mode::off || whole_w <= 0 || whole_h <= 0 || p1_view.w <= 0 || p1_view.h <= 0) return std::nullopt;
    const auto s = ScreenOf(vtable);
    if (!s) return std::nullopt;
    const std::int64_t now = NowMs();
    const std::vector<Take> recent = mode == Mode::on ? TheBoard().Recent() : std::vector<Take>{};
    const auto by = mode == Mode::on ? OwnerTake(*s, recent, now, show_ms) : std::nullopt;
    int seat = by ? by->seat : 0;
    const CoopLocalLayout::Rect& view = ViewFor(seat, p1_view, views, count);
    if (&view == &p1_view) seat = 0;
    if (*s == Screen::num_display) TheBoard().SetNumDisplay(seat, now);
    static std::array<int, 2> said{-1, -1};
    static int lines = 0;
    int& was = said[*s == Screen::num_display ? 0 : 1];
    if (say && seat != was && lines < 60) {
        lines++;
        std::string line = std::string("pickups: the game's ") + LayoutOf(*s) + " in player " + std::to_string(seat + 1) +
                           "'s half (" + (*s == Screen::num_display ? (FullIn(seat, sides, p2_full) ? "top right, full size" : "top right") : "middle") + "): ";
        if (by)
            line += "player " + std::to_string(by->seat + 1) + " took " + by->what + " (" + NameOf(by->kind) + ", " +
                    std::to_string(static_cast<int>(by->metres * 10.0f + 0.5f) / 10) + "." +
                    std::to_string(static_cast<int>(by->metres * 10.0f + 0.5f) % 10) + " m) " +
                    std::to_string(now - by->at_ms) + " ms ago";
        else
            line += std::string("nobody's pickup now (") + (mode == Mode::p1 ? "LICHII_COOP_LOCAL_PICKUP_HALF=p1" : "player 1's, as at rest") + ")";
        if (by && by->seat != seat) line += "; her view is not known: player 1's";
        say(line);
    }
    was = seat;
    return FitIn(*s, view, whole_w, whole_h, fit_mode, FullIn(seat, sides, p2_full));
}

}  // namespace CoopLocalPickup
