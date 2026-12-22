// SPDX-License-Identifier: GPL-3.0-or-later
//
// The game's own warp effects where another player's puppet appears or goes
// (PLAN-teleport-fx.md). A puppet that is shown again after a cutscene, a
// load, a void-out or a "next to" move, or that is made again (a tunic
// change), used to pop in or out in one frame. Now a small actor of ours, a
// carrier, is made at that place and plays one effect of the game's own
// effect (ELink) user there, with the spawn director's own search and emit
// (coop_spawn.h, Copy::effect: the same two calls as a landed seed's spark).
//
// The carriers (tools/puppet_pack/warp_fx.py) are built like the game's own
// FaroreWindWarpPoint, the actor Link's Farore's Wind leaves behind: no
// model, AI, physics, sensor, attack or sound; an ELink param naming the
// user, the shared defaults. So a carrier can hit, trip or play nothing but
// the key it is asked for.
//   CoopWarpFx_Point     ELink user FaroreWindWarpPoint (its own effect file):
//                        Farore_WarpMarker_Arrive (Link landing at his
//                        Farore's Wind point), Farore_WarpMarker_Set (the
//                        point being set). Its one always-trigger,
//                        Farore_WarpMarker (the green marker), plays by itself
//                        while it lives.
//   CoopWarpFx_Link      ELink user Player (the resident `static` effects):
//   CoopWarpFx_LinkAdult ... Player_Adult. FaroreWind_Warp (Link leaving in
//                        Farore's Wind: Spine_1 and Root), FaroreWind_Marking.
//                        A carrier has no skeleton: whether the bone ones play
//                        at its root is not known until a run.
//   CoopWarpFx_Flash     ELink user ExpandLightField (the Deku Nut's flash):
//                        Flash_00, Flash_01 (low-res).
//
// No emulator code above the LICHII_COOP part of the .cpp: the Watcher is
// tested in tests/lichii/warp_fx_test.cpp.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CoopWarpFx {

using Vec3 = std::array<float, 3>;

// The pack's carriers (coop_puppet.json "warp_fx"). The spawn director asks
// for one only when the installed pack lists it.
inline constexpr std::array<std::string_view, 4> kCarriers = {
    "CoopWarpFx_Point", "CoopWarpFx_Link", "CoopWarpFx_LinkAdult", "CoopWarpFx_Flash"};
inline bool IsCarrier(std::string_view actor) {
    return actor.substr(0, 11) == "CoopWarpFx_";
}
// The game's own actor the Point carrier is copied from (the test route,
// Look::real: no pack needed, but it brings its marker hum and event member).
inline constexpr std::string_view kGamePoint = "FaroreWindWarpPoint";

enum class Kind : std::uint8_t {
    arrive,  // shown again, or made where nobody stood a moment ago
    depart,  // gone by their doing (left our place, a warp)
    pop,     // made again where it stood (tunic change), or lost for a moment
};
inline constexpr std::size_t kKinds = 3;
const char* KindText(Kind kind);

// Whose body a player's puppet is (for the center of mass below). A puppet is Saria unless told otherwise; split's
// seats are all Saria (CoopLocalSaria::SeenSeats lists only the seats that play her).
enum class Body : std::uint8_t { saria, link };

// Each body's center of mass above its feet, in metres (rc2-teleportfx-com, ChaoticSPARTAN1 2026-11-21: "the teleport FX should
// be centred on each character's center of mass, roughly the torso/waist, not above their head"). Each value is the
// drawn height of the body's Spine_1, which sits on Skl_Root, the pelvis, above its Root (its feet). Spine_1 is the
// bone the game itself plays Link's own Farore's Wind departure on (ELink Player FaroreWind_Warp_00). The values are
// read from the module's skeleton dumps in play (Coop/ocarina-sim/dumps, world matrices, standing):
//   Link   child 0.575 / 0.567 (child-link.txt, round2/child-link.txt)   adult 0.885 (adult-link.txt)
//   Saria  child 0.590 (child-saria.txt)   adult 0.832 / 0.830 (adult-saria.txt, round2/bindname-adult: her drawn
//          size 1.175 = 1.25 x 0.94, the approved adult look, included; nothing here changes it)
// For comparison, the top of each head (hat or hair): Link 1.17 / 1.69, Saria 1.10 / 1.52; the game's warp point
// (point_lift_*) is 1.5 / 2.0, above all of them.
struct ComHeights {
    float saria_child = 0.59f;
    float saria_adult = 0.83f;
    float link_child = 0.57f;
    float link_adult = 0.885f;
    bool operator==(const ComHeights&) const = default;
};
float ComHeight(const ComHeights& heights, Body body, bool adult);

// One effect: the carrier to make and the key of its ELink user to play once.
struct Look {
    std::string actor;
    std::string key;
    std::uint64_t life_ms = 2500;  // then the carrier is deleted (its effect with it)
    bool real = false;             // the game's own actor of that name (Copy::real)
    bool operator==(const Look&) const = default;
};
// Whether a look plays on the FaroreWindWarpPoint ELink user (our Point
// carrier, or the game's own point): its effects belong at the warp point,
// which the game puts above the ground (Settings::point_lift_*).
inline bool IsPointLook(const Look& look) {
    return look.actor == "CoopWarpFx_Point" || look.actor == kGamePoint;
}
// "Actor:Key" or "Actor:Key:life_ms" (LICHII_COOP_WARP_FX_ARRIVE and the
// others). An actor that is no carrier and not kGamePoint is refused.
std::optional<Look> ParseLook(std::string_view text);

struct Settings {
    bool on = true;
    // By Kind, for a child's and an adult's puppet.
    std::array<Look, kKinds> child;
    std::array<Look, kKinds> adult;
    // The lead (Planner hold, HoldShown / HoldHidden; 2026-11-16, ChaoticSPARTAN1: "Saria appeared before the fx started
    // playing"). On (LICHII_COOP_WARP_FX_LEAD=0 off): an arrival is asked as soon as the puppet may show, and the
    // puppet stays parked until its effect has started (the director's emit, Started) and reveal_ms more (the flash
    // up); a departure keeps it drawn where it was until its effect has started and vanish_ms more. Either hold ends
    // after lead_ms if the effect never starts (a carrier not made), so a puppet is never kept hidden.
    bool lead = true;
    std::uint64_t lead_ms = 500;     // LICHII_COOP_WARP_FX_LEAD_MS: the most a hold waits for the effect
    std::uint64_t reveal_ms = 250;   // LICHII_COOP_WARP_FX_REVEAL_MS (round 1: the glow is up ~250 ms in)
    // LICHII_COOP_WARP_FX_VANISH_MS. 2026-11-16, ChaoticSPARTAN1: "she disappears fast before fx play out". In the round-3 clip
    // the departure orb shows ~0 ms after Started, grows until ~300 ms, and the big green flash covers her at
    // ~1000-1200 ms; at 150 she was gone ~1 s before the flash. 1100: she goes under the flash.
    // Round 4 (frame-stepped): at 1100 she left on the flash's first frame, 2-3 frames before its peak; ChaoticSPARTAN1 chose 1200.
    std::uint64_t vanish_ms = 1200;
    // How far above their feet a Point look's carrier is made (2026-11-16, ChaoticSPARTAN1: "the effect appears in the
    // ground at her feet"). The game's own placement, read from main (1.1.1): Farore's Wind's set saves a point on
    // the ground (a ray down from 1 m above to 4 m below a spot beside Link, main+0x2933a6c..0x2933b60), and the
    // FaroreWindWarpPoint actor is made at that point plus 1.5 m up for a child, 2.0 m for an adult
    // (Sequence_IsChildhood, main+0x58072c..0x5807a8, then the create at main+0x580118). Its Arrive and Set keys
    // play on that actor with no bone and no offset (ELink: no Bone/Position params; the emits at main+0x58017c
    // and 0x5801e4 pass only the actor). Other looks (Link's own effects on Root, the Deku Nut flash) play at the
    // actor's root, as in the game: no lift. LICHII_COOP_WARP_FX_LIFT: unset the game's; 0 none (the ground, as
    // before); a number of metres for both ages.
    float point_lift_child = 1.5f;
    float point_lift_adult = 2.0f;
    // Split's center of mass (rc2-teleportfx-com). For a local seat only (Seen::local), on a Point look, for each
    // kind (arrival, departure, pop): the carrier is made at her center of mass (com, ComHeights) plus com_add, not
    // point_lift_* above her feet. The effect, its key, its size and its timing are the game's (and the gentle
    // arrival's) as before; only its height changes. LICHII_COOP_LOCAL_WARP_FX_COM: unset or 1 on; 0 the game's lift
    // as before (RC2.1). LICHII_COOP_LOCAL_WARP_FX_COM_ADD: metres (-0.5 to 0.5) added to every body's height, for a
    // look A/B with no rebuild. LICHII_COOP_WARP_FX_LIFT still sets point_lift_*, used by remote players and with
    // the switch off. Remote players and single player are never changed.
    bool local_com = true;
    ComHeights com;
    float com_add = 0.0f;
    // Split screen's gentle arrival (bug #16, 2026-11-21: "the warp arrival FX floods P2's whole half with green,
    // then leaves a large green glow orb over Saria's head for seconds"). For a local seat only (Seen::local), and
    // only for an arrival:
    // - Farore_WarpMarker_Arrive is the burst the game plays for Link landing at his Farore's Wind point, framed by
    //   that cutscene's own camera. P2's follow camera is about 2.5 m from Saria, and the point 1.5 m above her feet
    //   is about 2.3 m from its eye, so the burst's glow fills her whole half. On a Point look the arrival plays
    //   local_key instead (the point being set: a small orb that grows for ~300 ms; its big flash comes only
    //   ~1000-1200 ms after it starts, which the trim below never reaches).
    // - The carrier (the game's FaroreWindWarpPoint) plays its own green marker by itself for as long as it lives,
    //   and it lived the look's whole 2500 ms: the orb over her head. It now goes local_keep_ms after its effect
    //   started (Started), and at most lead_ms + local_keep_ms after it was asked.
    // LICHII_COOP_LOCAL_WARP_FX_GENTLE=0: as before (the game's arrival burst, the whole life). Remote players,
    // departures and pops are never changed.
    bool local_gentle = true;
    std::uint64_t local_keep_ms = 700;                 // LICHII_COOP_LOCAL_WARP_FX_KEEP_MS (300 to 2000)
    std::string local_key = "Farore_WarpMarker_Set";  // LICHII_COOP_LOCAL_WARP_FX_KEY ("game": the look's own key)
};
// LICHII_COOP_LOCAL_WARP_FX_GENTLE: unset, empty or anything but "0" on.
bool GentleOn(const char* value);
// LICHII_COOP_LOCAL_WARP_FX_COM: unset, empty or anything but "0" on.
bool ComOn(const char* value);
// LICHII_COOP_LOCAL_WARP_FX_COM_ADD: metres from -0.5 to 0.5, else nullopt (0 kept).
std::optional<float> ParseComAdd(std::string_view text);
// How far above a player's feet a Point look's carrier is made: their center of mass (plus com_add, never below
// 0.05 m) for a local seat with local_com on, else the game's point lift for their age.
float PointLiftFor(const Settings& settings, bool local, Body body, bool adult);
// LICHII_COOP_LOCAL_WARP_FX_KEEP_MS: a whole number of ms from 300 to 2000, else nullopt (the default kept).
std::optional<std::uint64_t> ParseKeepMs(std::string_view text);
// The looks this plan starts with (PLAN-teleport-fx.md "Recommendation"),
// all on CoopWarpFx_Point: arrive Farore_WarpMarker_Arrive (2.5 s),
// depart and pop Farore_WarpMarker_Set (2 s, 1.5 s).
Settings DefaultSettings();
// The test route with no pack: the same keys on the game's own
// FaroreWindWarpPoint (Look::real).
Settings RealSettings();
// The settings for LICHII_COOP_WARP_FX's value (2026-11-16): unset or "real" the game's own FaroreWindWarpPoint
// (RealSettings: the shipping default until the pack's carrier is proven made in game), "pack" or "1" the pack's
// carriers (DefaultSettings), "0" off.
Settings SettingsFor(std::string_view mode);

// One remote player this frame.
struct Seen {
    std::uint8_t number = 0;
    bool adult = false;
    Vec3 position{};      // their place (CoopPuppet::Remote::position)
    bool visible = false; // coop::host::visibility(...) is not hide
    bool held = false;    // ... is hold (their cutscene runs)
    bool live = false;    // CoopPuppet::LivePuppets() has their bit: drawn, not parked
    // (local split, 2026-11-21: a Saria seat, SeenOfLocalSeat; all false for a remote player, whose rules stay as
    // before) She plays on this screen, so no distance limit; she comes with us through a load and is shown again
    // with an arrival; an arrival waits until her puppet is made (HoldHidden keeps her parked meanwhile).
    bool local = false;
    bool made = false;         // CoopPuppet::MadePuppets() has her bit: her actor is there, drawn or parked
    bool quiet_hide = false;   // hidden by our load (our Link not read): no departure, an arrival on return
    bool game_hidden = false;  // parked because the game hides her Player (CoopPuppet::GameHiddenPuppets(): any
                               // reason of the game's own, e.g. an event): not "made again", so no pop, and no arrival after it
    Body body = Body::saria;   // (rc2-teleportfx-com) whose center of mass a local seat's Point look is made at
};

// --- Local split (2026-11-21, ChaoticSPARTAN1: "add back the teleport fx too") ---------------------------------------------
// Split screen runs with co-op off (no session), so Frame never ran there (RC1 logs: no "warp fx" line). The hook's
// LocalFrameOff now calls LocalFrame. A Saria seat (coop_local_saria.h SeenNow) is one more player with the local
// rules (Seen::local). LICHII_COOP_LOCAL_WARP_FX: unset or 1 on; 0 as RC1 (nothing with no session, the seats seen
// plainly online). LICHII_COOP_WARP_FX=0 still turns every effect off.
bool LocalOn(const char* value);
struct LocalSeat {
    std::uint8_t number = 0;
    bool adult = false;
    Vec3 position{};
    bool shown = false;  // her Player is in play and read (SeenNow::shown)
};
struct Masks {
    std::uint32_t live = 0;         // CoopPuppet::LivePuppets()
    std::uint32_t made = 0;         // CoopPuppet::MadePuppets()
    std::uint32_t game_hidden = 0;  // CoopPuppet::GameHiddenPuppets()
};
// `scene_known`: our Link was read this frame (not loading). `rules` false: the plain RC1 mapping (shown, live).
Seen SeenOfLocalSeat(const LocalSeat& seat, bool scene_known, const Masks& masks, bool rules);
// Which watcher frame runs: online (a session and its time; the seats too), local (no session, split screen has a
// seat, the local route on) or none (the watcher is reset and the carriers go).
enum class Route : std::uint8_t { none, online, local };
Route RouteFor(bool on, std::uint64_t main_base, bool session, std::uint64_t server_now_us, bool local_on,
               bool local_seats);

// One effect to show now.
struct Fx {
    std::uint64_t key = 0;  // unique for this run, kKeyBit set
    std::uint8_t number = 0;
    Kind kind = Kind::arrive;
    Look look;
    Vec3 position{};  // their place (their feet)
    Vec3 place{};     // where the carrier is made: position, lifted for a Point look
    std::uint64_t until_ms = 0;
    std::uint64_t keep_ms = 0;  // (split's gentle arrival) gone this long after its effect started; 0: its whole life
};

// --- Link's own warp effect (rc2-linkwarpfx, ChaoticSPARTAN1 2026-11-22) ------------------------------------------------------
// ChaoticSPARTAN1: "if link gets teleported due to split screen he can get the effect like Saria". Before this, only a Saria
// seat got an effect: player 1's Link and a seat that plays Link are the game's own Players. Now a local Link that
// split screen moves gets the same arrival as Saria (the gentle Set look on the game's FaroreWindWarpPoint, its
// 700 ms keep, at HIS center of mass: Spine_1, kid 0.57 m, adult 0.885 m), seen from both halves (a world actor):
//  - player 1, when ANOTHER player's scene change took him (a loading zone or a door player 2 took): the game moves
//    player 1 to the new scene's start. Who took it is read from player 1 himself: in a scene change's event the
//    player who took it is walked on by the game (the exit walk, the door), the others stand still [guess, the round
//    checks it]. So: a short event (at most kExitEventMostMs) right before the load (at most kBridgeMs from its end),
//    in which player 1 moved less than kStillM, after another player moved at least kTakerM in the kBeforeMs before
//    it began. The arrival plays once player 1 has stood kSettleMs in the new scene with no event (at most kWaitMs).
//    The game's own warps (a song, Farore's Wind, a door or zone player 1 took, a void-out, a load from the menu) give
//    none: long events, player 1 walked, no event before the load, or the same scene.
//  - a seat that plays Link (its pick is Link), each time the co-op module makes its Player beside player 1: its
//    join, its return after a cutscene or a lost controller, its respawn, after every scene change (the module's
//    Director makes it; a new actor). Its place is read the frame it is made.
// No departure for a Link (as Saria's quiet hide at a load: an arrival only). LICHII_COOP_LOCAL_WARP_FX_LINK: unset or
// 1 on (local split only, with the local warp effects on), 0 = RC2.2 (no effect for any Link).
bool LinkOn(const char* value);
// LocalFrame's rule for the Links while the route is none (player 1 not read: a load, main_base 0): keep LinkWarp
// through it (fed one unread frame, LinkIn{}: its scene, event times and seat marks are kept, so the new scene still
// gets its decision) while it is LocalFrame with seats and both switches on; else reset it (seats gone, settings off).
bool LinkKeepThroughNone(bool local_frame, bool seats, bool link_on, bool local_rules);
struct LinkSeatIn {
    std::uint8_t number = 0;            // CoopLocalGame::LocalNumber(k)
    bool link = false;                  // its pick is Link (not Saria, not unpicked)
    std::uint64_t actor = 0;            // its Player (0: not made, hidden, deleted)
    std::optional<Vec3> position;       // its Player's place (feet) this frame, when read
};
struct LinkIn {
    std::optional<std::string> scene;   // ours; nullopt while player 1 is not read (a load)
    bool event = false;                 // the game's event flag
    std::optional<Vec3> first;          // player 1's feet (nullopt: not read)
    bool adult = false;                 // player 1's age (every local Player is made at it)
    std::vector<LinkSeatIn> seats;      // every extra seat, Saria or Link
};
struct LinkArrival {
    std::uint8_t number = 0;
    bool adult = false;
    Vec3 position{};
    const char* why = "";
};
class LinkWarp {
public:
    static constexpr std::uint8_t kFirstNumber = 30;     // player 1 in the watcher (no puppet has it; the tests' 31)
    static constexpr std::uint64_t kBeforeMs = 700;      // another player's walk into the zone, before the event
    static constexpr float kTakerM = 0.5f;
    static constexpr float kStillM = 0.3f;               // player 1's own move in the event: he did not take it
    static constexpr std::uint64_t kExitEventMostMs = 3000;  // a song, Farore's Wind or a talk is longer [guess]
    static constexpr std::uint64_t kBridgeMs = 1500;     // event end to the load (logged: 2 to 4 frames)
    static constexpr std::uint64_t kSettleMs = 400;      // player 1 stands in the new scene, no event
    static constexpr std::uint64_t kWaitMs = 6000;       // no arrival later than this after the load
    static constexpr std::uint64_t kHistoryMs = 2000;

    std::vector<LinkArrival> Step(std::uint64_t now_ms, const LinkIn& in);
    std::vector<std::string> Lines() { return std::exchange(lines_, {}); }
    void Reset() { *this = LinkWarp{}; }

private:
    struct Mark {
        std::uint64_t ms = 0;
        Vec3 at{};
    };
    float Moved(const std::vector<Mark>& marks, std::uint64_t from_ms) const;
    std::map<std::uint8_t, std::vector<Mark>> seat_marks_;
    std::map<std::uint8_t, std::uint64_t> actors_;       // each seat's actor last frame
    std::map<std::uint8_t, std::uint64_t> made_;         // a Link seat made (its new actor), waiting for its place
    std::optional<std::string> scene_;                   // the last scene player 1 was read in
    std::optional<Vec3> last_first_;
    bool event_on_ = false;
    std::uint64_t event_start_ = 0, event_end_ = 0;
    float first_moved_ = 0.0f;                           // player 1 in the last event
    float other_moved_ = 0.0f;                           // the most another player moved before it began
    bool event_seen_ = false;
    std::uint64_t unread_ms_ = 0;                        // player 1 not read since (0: read)
    std::uint64_t pending_ = 0;                          // player 1 brought: read in the new scene since (0: none)
    std::uint64_t pending_from_ = 0;
    std::vector<std::string> lines_;
};

class Watcher {
public:
    // Director keys: bit 60 (the shots use small keys, enemies bit 63, drops
    // 62, rides 61).
    static constexpr std::uint64_t kKeyBit = std::uint64_t{1} << 60;
    // At most this many carriers at once (the director has 16 slots for every
    // copy); the oldest goes first.
    static constexpr std::size_t kMaxLive = 4;
    // One effect of a kind per player at most this often (a player standing
    // in a loading zone's edge, a stall).
    static constexpr std::uint64_t kGapMs = 1200;
    // An arrival not drawn this long after their place became ours is not
    // shown any more (it would come long after the pop).
    static constexpr std::uint64_t kArriveWaitMs = 20000;
    // A step of their place this long in one frame while drawn is a warp
    // (CoopSnap::kWarpM: the puppet is drawn there at once)...
    static constexpr float kWarpM = 20.0f;
    // ...and while their cutscene runs any step this long (a void-out's
    // respawn, a Wallmaster's drop; an event's start mark is a metre or two).
    static constexpr float kHeldJumpM = 4.0f;
    // No effect further than this from our Link (when our place is known).
    static constexpr float kFarM = 60.0f;
    // For this long after our own scene changed (a load, a reload after a
    // void-out) no departure or pop is shown: what went, went with our old
    // scene, and the game refuses creates while it loads. Arrivals still are
    // (they wait until the puppet is drawn).
    static constexpr std::uint64_t kSceneSettleMs = 1500;
    // (local) The most an arrival waits for her puppet to be made (the puppet Director's create timeout 3000 ms, a
    // remake 1000 ms, a margin); she is parked meanwhile (HoldHidden). After it the arrival plays when she is drawn.
    static constexpr std::uint64_t kMadeWaitMs = 6000;

    void Configure(Settings settings) { settings_ = std::move(settings); }
    const Settings& Config() const { return settings_; }

    // Present thread, once a frame. `scene`: ours. `local_hides`: our own
    // cutscene hides every puppet (coop::host::local_event_hides); a puppet
    // hidden for it goes with no effect and comes back with one. `own`: our
    // Link.
    void Step(std::uint64_t now_ms, const std::optional<std::string>& scene, bool local_hides,
              const std::vector<Seen>& seen, const std::optional<Vec3>& own);

    // The effects to show now (made by the director while listed).
    const std::vector<Fx>& Live() const { return live_; }

    // Optional (the Planner, coop_puppet.cpp; PLAN-teleport-fx.md "Lead"):
    // keep player `number`'s puppet drawn at `*at` this frame, though their
    // verdict now hides it, while its departure effect starts...
    bool HoldShown(std::uint8_t number, std::uint64_t now_ms, Vec3* at = nullptr) const;
    // ...and keep it parked this frame while its arrival effect starts, when
    // it comes back after our own cutscene (it was parked, so it would show
    // before the carrier is made).
    bool HoldHidden(std::uint8_t number, std::uint64_t now_ms) const;
    // (rc2-linkwarpfx) A local Link's arrival (LinkWarp): the local rules (gentle, center of mass with Body::link),
    // kept apart from the puppets' players (no hold: a Link is the game's own Player, always drawn). True when asked.
    bool LinkArrive(const LinkArrival& arrival, std::uint64_t now_ms, const std::optional<Vec3>& own);

    // The director played effect `key` at `ms` (CoopSpawn::EmittedMs): the holds use it, and a gentle arrival's
    // carrier goes Fx::keep_ms later. Returns a log line the first time it is told of a key that a hold waits on
    // ("" otherwise).
    std::string Started(std::uint64_t key, std::uint64_t ms);

    // For the log: one line per effect asked for since the last call.
    std::vector<std::string> Changes();
    std::uint64_t Asked() const { return asked_; }
    void Reset();

private:
    struct Player {
        bool visible = false;
        bool live = false;
        Vec3 last{};                 // their place last frame
        std::optional<Vec3> shown;   // their place the last frame they were drawn
        bool hidden_by_us = false;   // hidden for our own cutscene
        std::optional<std::uint64_t> arrive_since;  // waiting to be drawn, to show an arrival
        std::array<std::uint64_t, kKinds> last_fx{};  // when each kind was last asked (0 never)
        std::uint64_t depart_ms = 0;  // HoldShown
        Vec3 depart_at{};
        std::uint64_t return_ms = 0;  // HoldHidden
        std::uint64_t depart_key = 0, return_key = 0;          // their effects' keys (the lead)
        std::uint64_t depart_started = 0, return_started = 0;  // when the director played them (0 not yet)
        bool local = false;               // Seen::local
        Body body = Body::saria;          // Seen::body
        std::uint64_t wait_made_ms = 0;   // (local) an arrival waits for her puppet to be made (0: none)
        const char* wait_why = "";
    };
    // True when the effect was asked for (not dropped by the rules).
    bool Ask(Player& p, std::uint8_t number, bool adult, Kind kind, const Vec3& at,
             std::uint64_t now_ms, const std::optional<Vec3>& own, const char* why);
    // (local) She is shown again: the arrival now with the lead when her puppet is there, or once it is made.
    void LocalArrive(Player& p, const Seen& s, std::uint64_t now_ms, const char* why);

    Settings settings_ = DefaultSettings();
    std::map<std::uint8_t, Player> players_;
    std::map<std::uint8_t, Player> links_;   // (rc2-linkwarpfx) the local Links, apart from players_ (Step never sees them)
    std::vector<Fx> live_;
    std::vector<std::string> changes_;
    std::uint64_t next_ = 1;
    std::uint64_t asked_ = 0;
    std::optional<std::string> scene_;
    std::uint64_t scene_since_ = 0;
    bool settling_ = false;  // within kSceneSettleMs of our scene change
};

// The hook (emulator only): CoopHook's frame, after CoopPuppet::Publish.
// LICHII_COOP_WARP_FX: unset or 1 the pack's carriers (DefaultSettings); 0
// off; `real` the game's own FaroreWindWarpPoint (RealSettings, no pack).
// LICHII_COOP_WARP_FX_ARRIVE / _DEPART / _POP = "Actor:Key[:life_ms]" put
// another look on that kind for both ages (the art review's A/B).
}  // namespace CoopWarpFx

#ifdef LICHII_COOP
namespace coop::host {
class Session;
}
namespace CoopWarpFx {
void Frame(std::uint64_t main_base, coop::host::Session* session, const std::optional<std::string>& scene,
           bool local_event, const std::optional<Vec3>& own_position, std::uint64_t server_now_us);
// (local split with no session: the hook's LocalFrameOff, after CoopPuppet::Publish) `seats`:
// CoopLocalGame::HasSeats(). Called each frame LocalFrameOff publishes, so the carriers go when the seats do.
void LocalFrame(std::uint64_t main_base, const std::optional<std::string>& scene, bool local_event,
                const std::optional<Vec3>& own_position, bool seats);
// The glue's watcher, for the Planner's optional hold (any thread reads it
// under its own lock).
bool HoldShownNow(std::uint8_t number, Vec3* at);
bool HoldHiddenNow(std::uint8_t number);
}  // namespace CoopWarpFx
#endif
