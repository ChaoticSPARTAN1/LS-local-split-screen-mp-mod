// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: a local extra player who chose Saria plays as Saria (Coop/PLAN-local-splitscreen.md "Character
// selector"; the design of Coop/PLAN-saria-solo.md section 3.2 and its phase-0 findings F1 and F4).
//
// Player k (1 to 3) stays the game's own second Player_<Age> (coop_local_game.h): it reads its own pad, moves, fights,
// collides and is what the camera and the game follow. When it plays Saria:
//   - The puppet Director makes the co-op Saria puppet (CoopSaria_<Age>[_Goron|_Zora], the pack the network puppets
//     use: her model, her face, her voice) as one more target, number NumberFor(k). Its Target::source is player k's
//     Player: the Director places her at that Player's own place and turn each calc frame, and the pose copy
//     (coop_pose.h OnCalcFrame, sources) retargets that Player's own skeleton onto hers by bone name, face
//     included, exactly as for a remote player's pose. Her gear is the Player's, read with
//     PlayerReader::set_actor and worn by the Director as for any puppet.
//   - That Player's own model, and its worn and held pieces, are hidden with the game's per-model hide mask
//     (CoopModelHide: the byte at model + 0xe4, drawn while 0; co-op's own reason bit 0x80, never one of the game's)
//     while her puppet is live. If her puppet is not live (no pack, a failed create), the Link is drawn as before.
//   - Her voice: each of Link's voice keys (IsVoiceKey, from the game's own SLink data) the game emits on that Player
//     is not played there (the emit wrap's asset cell is pointed at a zero cell: the game's own "no such asset" path)
//     and is played on her puppet instead, with her SLink user (her voice clips; the key's other sounds come with
//     it). Footsteps, the sword and items stay on the Player.
//   - While the game itself hides that Player (any of the mask's other bits: a cutscene, an event), her puppet is
//     parked out of sight too. While the Player is not in play (hidden by CoopLocalAway, being made again), she is
//     parked; then shown again where it is made, with the warp effect's lead (coop_warp_fx.h) as a remote player's.
//
// Off unless local co-op has an extra player in play who plays Saria. Switches (all read once):
//   LICHII_COOP_LOCAL_P2_SARIA        0/off: never (player 2 is Link, as before); 1: player 2 plays Saria whatever
//                                     the selector says (tests); unset: whoever chose Saria in the selector
//                                     (CoopCharacter::IsSaria(k)).
//   LICHII_COOP_LOCAL_P2_SARIA_SHOW_LINK=1  the Player's Link is not hidden (her placement and lag checks).
//   LICHII_COOP_LOCAL_P2_SARIA_GEAR=source  the Player's own pieces stay drawn and she wears none.
//   LICHII_COOP_LOCAL_P2_SARIA_VOICE=link   Link's voice stays on the Player; nothing is played on her.
//   LICHII_COOP_DEBUG_LOCAL_SARIA=1         a line a second per Saria seat: places, masks, voice counts.
//
// The pure parts (switches, the plan, the mask) are here and tested (tests/lichii/local_saria_test.cpp); the game
// side is in coop_local_saria.cpp.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_character.h"
#include "coop_link_sound.h"
#include "coop_local_input.h"
#include "coop_puppet.h"

namespace CoopLocalSaria {

using Vec3 = CoopPuppet::Vec3;

// The Director number of local player k's Saria: past the session's players and local co-op's own Players
// (CoopLocalGame::LocalNumber), so it meets neither. The live mask and the warp watcher take numbers below 32.
constexpr std::uint8_t NumberFor(int player) {
    return static_cast<std::uint8_t>(coop::protocol::kMaxPlayers + CoopLocalInput::kMostExtra + player);
}
static_assert(coop::protocol::kMaxPlayers + 2 * CoopLocalInput::kMostExtra < 32);
// The local player whose Saria a Director number is; 0 for any other number.
constexpr int PlayerOf(std::uint8_t number) {
    const int k = static_cast<int>(number) - static_cast<int>(NumberFor(0));
    return k >= 1 && k <= CoopLocalInput::kMostExtra ? k : 0;
}

// --- Switches -----------------------------------------------------------------------------------------------------

struct Switches {
    enum class Mode : std::uint8_t { off, pick, force };
    Mode mode = Mode::pick;   // LICHII_COOP_LOCAL_P2_SARIA
    bool hide_link = true;    // LICHII_COOP_LOCAL_P2_SARIA_SHOW_LINK=1: false
    bool gear_on_her = true;  // LICHII_COOP_LOCAL_P2_SARIA_GEAR=source: false
    bool voice = true;        // LICHII_COOP_LOCAL_P2_SARIA_VOICE=link: false
    bool debug = false;       // LICHII_COOP_DEBUG_LOCAL_SARIA=1
    // From the variables' values (null: unset).
    static Switches From(const char* mode, const char* show_link, const char* gear, const char* voice,
                         const char* debug);
    static Switches FromEnv();
};
// The process's switches (read once).
const Switches& TheSwitches();

// Whether local player k (1 to 3) plays Saria: `pick` is the selector's choice for that seat (CoopCharacter::Of).
bool PlaysSaria(const Switches& sw, int player, const std::optional<CoopCharacter::Pick>& pick);

// --- The per-model hide (Coop/PLAN-saria-solo.md F1) ----------------------------------------------------------------
// The game's own setter f_80993ee0 (main+0x973ee0: model, show, reason) keeps one bit per reason in the byte at
// model + 0xe4 and draws the model only while the byte is 0; when it goes between zero and non-zero it sets bit 0x1 of
// the word at model + 0x120. Model = [[actor + 0x270] + 0x260] (CoopColors::ModelOf). Bits 0, 1, 2 and 6 have game
// writers; co-op takes bit 7, which none was found to use.
namespace hide {
inline constexpr std::uint64_t kMask = 0xe4;    // u8
inline constexpr std::uint64_t kDirty = 0x120;  // u32
inline constexpr std::uint32_t kDirtyDrawn = 0x1;
inline constexpr std::uint8_t kOurs = 0x80;

struct Next {
    std::uint8_t mask = 0;
    bool mark_dirty = false;
};
// The new mask with our reason on (`hide`) or off, as the game's setter computes it.
constexpr Next Apply(std::uint8_t mask, bool hide) {
    const std::uint8_t now = hide ? static_cast<std::uint8_t>(mask | kOurs) : static_cast<std::uint8_t>(mask & ~kOurs);
    return Next{now, (mask == 0) != (now == 0)};
}
// The game itself hides this model (one of its own reasons).
constexpr bool GameHides(std::uint8_t mask) { return (mask & ~kOurs) != 0; }
}  // namespace hide

// --- The voice --------------------------------------------------------------------------------------------------------

// Whether `key` (an SLink call-table key the game emits, CoopLinkSound::NameAt) is one of Link's voice keys:
// coop_local_saria_voice.inc, made from the game's SLink data (Player_Child and Player_Adult entries of the groups
// PlayerVoice and DemoActor with a Vo_Pl* clip, the ones tools/puppet_pack/saria_voice.py gives her voice).
bool IsVoiceKey(std::string_view key);
std::size_t VoiceKeyCount();

// The emit side, any game thread (the emit wrap's phase 0; quick: two atomics per call that is not hers).
class Voice {
public:
    // The calc thread: player k's Player's SLink user while her puppet shows (0: none), and the guest address of an
    // 8-byte zero cell (0: no mute, catch only).
    void Set(int player, std::uint64_t user, std::uint64_t zero_cell);
    // A call of searchAndEmit (user, &asset cell): when `user` is a Saria seat's Player and the name is a voice key,
    // the name is kept for her puppet and the asset cell to give the game instead is returned (the zero cell); 0
    // otherwise (the game's call as it is).
    std::uint64_t OnEmit(std::uint64_t user, std::uint64_t asset_cell, const CoopLinkSound::Read& read);
    // The present thread: the names kept for player k since the last call, oldest first, with `now_ms`.
    std::vector<CoopLinkSound::Sound> Take(int player, std::uint64_t now_ms);
    std::uint32_t Muted(int player) const;   // counts, for the debug line
    static constexpr std::size_t kKeptMax = CoopLinkSound::kHeardMax;   // what the puppet can accept

private:
    struct Seat {
        std::atomic<std::uint64_t> user{0};
        std::atomic<std::uint64_t> zero{0};
        std::atomic<std::uint32_t> muted{0};
    };
    std::array<Seat, CoopLocalInput::kMostExtra> seats_{};
    std::mutex mutex_;
    std::array<std::vector<std::string>, CoopLocalInput::kMostExtra> kept_{};
};
Voice& TheVoice();

// --- The plan (present thread) ----------------------------------------------------------------------------------------

// One local extra player in play this frame (CoopLocalGame::Seats()) and what its Player is doing.
struct SeatIn {
    int player = 0;             // 1 to 3
    bool saria = false;         // PlaysSaria
    std::uint64_t actor = 0;    // its Player while live; 0 while it is being made or hidden
    // Its Player's own reading (PlayerReader::set_actor); unset while it cannot be read.
    std::optional<Vec3> position;
    std::optional<CoopPuppet::Quat> rotation;
    CoopPuppet::Gear gear;                 // CoopPuppet::GearOf of its equipment
    std::optional<std::uint8_t> drawn;     // its drawn bits
    std::optional<std::string> anim;       // its AS command
    // (coop_local_ocarina_p2_show.h) Player 1's Link plays the Ocarina her d-pad opened: his Ocarina command for her and
    // his skeleton for her pose (unset / 0: her own Player's, as before).
    std::optional<std::string> ocarina_anim;
    std::uint64_t pose_from = 0;
    // (coop_local_tandem.h) Riding tandem behind player 1 on Epona (`pose_from` is player 1's actor).
    bool tandem_ride = false;
    // (coop_local_tandem.h) Link-P2 riding tandem (uses CoopPuppet_<Age>[_<Tunic>] instead of CoopSaria_*).
    bool tandem_link = false;
    std::optional<std::uint32_t> link_color;
    std::vector<CoopLinkSound::Sound> sounds;   // its voice keys caught since the last frame (Voice::Take)
    // (coop_saria_outfit.h) Her outfit by the row "Saria outfit" (match: by the worn tunic, as before), and the gear
    // rules for her skeleton (none: every piece as before).
    CoopSariaOutfit::Outfit outfit = CoopSariaOutfit::Outfit::match;
    const CoopSariaOutfit::Gear* gear_rules = nullptr;
};

// The warp effects' lead (as PlannerSettings::warp_hold_*): unset, none.
struct Holds {
    std::function<bool(std::uint8_t, Vec3*)> shown;
    std::function<bool(std::uint8_t)> hidden;
};

// What the warp watcher sees of one Saria seat (coop_warp_fx.cpp, as the test puppet's TestPuppetNow).
struct SeenNow {
    std::uint8_t number = 0;
    bool adult = false;
    Vec3 position{};
    bool shown = false;
};

class Planner {
public:
    // A seat that stops playing Saria, or leaves, stays a parked target this long, so the Director parks her at once
    // (no frozen copy left standing through its delete grace); then it is dropped and the Director deletes her.
    static constexpr std::uint64_t kKeepMs = 3000;
    static constexpr std::uint64_t kWarpGraceMs = CoopPuppet::Planner::kWarpGraceMs;

    explicit Planner(Switches sw = {}) : sw_(sw) {}
    // The Director's targets for the Saria seats. `dress`: the puppets' planner (its DressSaria picks her outfit and
    // her grown-up voice from the pack's actors). `adult`: the game's age (every local Player is player 1's age).
    std::vector<CoopPuppet::Target> Plan(const std::vector<SeatIn>& seats, bool adult, const CoopPuppet::Planner& dress,
                                         std::uint64_t now_ms, const Holds& holds = {});
    const std::vector<SeenNow>& Seen() const { return seen_; }
    // The actor a Saria seat's puppet is: CoopSaria_Child (DressSaria makes it the adult or outfit one).
    static constexpr std::string_view kActor = "CoopSaria_Child";

private:
    struct Memo {
        bool saria = false;
        std::uint64_t last_ms = 0;         // last frame it played Saria in play
        std::optional<Vec3> last;          // where she was last placed
        std::optional<CoopPuppet::Mat3> turn;
        bool meant = false;                // shown by its own state last frame (the lead)
        std::uint64_t arrive_until = 0;
        std::uint64_t depart_until = 0;
        std::string anim_last;
        std::uint32_t anim_serial = 0;
    };
    Switches sw_;
    std::array<Memo, CoopLocalInput::kMostExtra> memo_{};
    std::vector<SeenNow> seen_;
};

// --- The cave (calc thread, the Director's frame) --------------------------------------------------------------------

// One Saria puppet the Director has this frame.
struct Driven {
    std::uint8_t number = 0;
    std::uint64_t source = 0;   // its Player
    std::uint64_t puppet = 0;   // her actor (0: not live)
    std::uint64_t block = 0;    // her block (the zero cell)
    bool live = false;          // her actor is live and present: the Player's Link may be hidden
    bool shown = false;         // and drawn (not parked): her voice plays
    bool is_saria = true;       // false for Link-P2 tandem CoopPuppet_<Age>
};

// After the Director's frame: hides each live Saria's Player (and its pieces), shows a Player again whose Saria is
// gone (only while that Player is still one of `players`, the live local Players: a deleted one is never written),
// and hands the voice its users and zero cells. `log` gets one line per change.
void CaveFrame(CoopPuppet::Guest& guest, const std::vector<Driven>& driven, const std::vector<std::uint64_t>& players,
               std::uint64_t now_ms, const std::function<void(const std::string&)>& log);
// Whether the game itself hides this Player's model now (hide::GameHides of its mask); false when it cannot be read.
bool GameHidesSource(CoopPuppet::Guest& guest, std::uint64_t source);
// Its place and turn (+0x31c, +0x328), for her Pose.
bool SourcePlace(CoopPuppet::Guest& guest, std::uint64_t source, Vec3& at, CoopPuppet::Mat3& rows);
// (the pause close-up, coop_local_pause_saria.h) The same hide on any model: our reason on or off with the game's
// dirty bit; the mask before, nothing when unreadable. And the pieces an actor wears and holds (never the hookshot).
std::optional<std::uint8_t> SetModelHidden(CoopPuppet::Guest& guest, std::uint64_t model, bool on);
std::vector<std::uint64_t> PiecesOfActor(CoopPuppet::Guest& guest, std::uint64_t actor);
// The 8 bytes of her block kept 0 (CoopPuppet::block::kSize's last 8, after coop_link_sound.h's handles).
inline constexpr std::uint64_t kZeroCell = 0x738;
static_assert(kZeroCell >= CoopLinkSound::block::kHandle + 8 * CoopLinkSound::block::kHandleSlots &&
              kZeroCell + 8 <= CoopPuppet::block::kSize);

// --- The glue ----------------------------------------------------------------------------------------------------------

// CoopPuppet::Publish (present thread), after CoopLocalGame::AddTargets: the Saria seats' targets. Nothing while
// local co-op has no extra player, or none plays Saria. `main_base` 0: nothing.
void AddTargets(CoopPuppet::Input& input, const CoopPuppet::Planner& dress, std::uint64_t main_base,
                std::uint64_t now_ms);
// Where the Saria seats were planned last (the warp watcher; present thread).
std::vector<SeenNow> SeenSeats();

}  // namespace CoopLocalSaria
