// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: the pause screen's character close-up shows Saria when a player who plays her opened it
// (Coop/PLAN-local-splitscreen.md "Player 2's pause menu shows player 2's character"; Coop/PLAN-saria-solo.md 3.5,
// the fallback "the Link preview is the source and the Saria preview the character").
//
// The game's close-up (the Equipment page's turning figure, also beside the Items page) is its own preview actor,
// PouchPlayer_Child or PouchPlayer_Adult (Link's model and skeleton, the pouch animation set, turned by the right stick
// through its AI's ExecuteMenuActorRotate), made when a scene loads and filmed by 3DUICamera. It is never changed.
// While the pause screen is open and its owner plays Saria:
//   - The puppet Director has one more target, number kNumber: the co-op Saria puppet (CoopSaria_Child, or
//     CoopSaria_Adult for an adult save, in her Goron or Zora outfit by the preview's tunic: Planner::DressSaria, the
//     same actors as player 2's Saria in play). Its Target::source is the preview: she is placed at the preview's own
//     place and turn each calc frame and posed from its skeleton by bone name (coop_pose.h, the same retarget as
//     player 2's Saria; an adult's skeleton gives her the adult proportions there). So she turns when the preview turns
//     (the right stick of the pad that works the menu: player 2's is merged in while the menu is open,
//     coop_local_menu_merge.h), and holds what the preview holds (its gear, PlayerReader).
//   - The preview's own Link model (and the pieces it wears and holds, not the hookshot) is hidden with the game's
//     per-model hide mask, co-op's reason bit 0x80 (coop_local_saria.h hide), only while she is live and shown. When
//     the game itself hides the preview (any other mask bit: a page without the figure), she is parked too (the
//     Director's source mirror).
//   - She is made ahead, parked out of sight, as soon as a seat plays Saria and the preview exists, so nothing is
//     created while the world is frozen.
// Only real game data is used. The game has no grown-up Saria model: the Sage of Forest (Npc_Kokiri_Saria_Adult)
// uses the same Npc_Kokiri_WC_Saria model as the child, and the adult close-up is that model, as the co-op adult
// puppet draws it (CoopSaria_Adult: her grown-up voice, the adult proportions from the adult skeleton's retarget).
//
// Off unless local split has an extra player in play who plays Saria (coop_local_saria.h PlaysSaria). Switches (read
// once):
//   LICHII_COOP_LOCAL_P2_PAUSE_SARIA        0/off: never (the game's Link close-up, as before); unset/1/on (the DEFAULT
//                                            since rounds PD5/PD6, the manager way): when the pause screen's owner plays
//                                            Saria; always: in any pause screen while a seat plays Saria (tests). Only
//                                            local split with a seat that plays Saria ever reaches it.
//   LICHII_COOP_LOCAL_P2_PAUSE_SARIA_SHOW_LINK=1   the preview's Link is not hidden (both drawn: placement checks, or
//                                            a fallback if she does not show in the close-up).
//   LICHII_COOP_LOCAL_P2_PAUSE_SARIA_ACTOR=<pack actor>   this actor instead of the default (undressed). Default:
//                                            the pouch-style pack actor CoopPouchSaria_<Age> (the game's close-up actor
//                                            PouchPlayer_<Age> with Saria's model, tools/puppet_pack; age from the save).
//                                            `puppet`: the co-op Saria puppet CoopSaria_<Age>, dressed (the first way).
//                                            When the pack has no such actor (an older pack) nothing is made and the
//                                            close-up stays the game's Link.
//   LICHII_COOP_LOCAL_P2_PAUSE_SARIA_PARK=drop   park her 500 m down while not shown (the first way). Default: she
//                                            waits ON the close-up's place, hidden with the per-model hide mask, and is
//                                            shown by clearing it (below, "Why on the place"). `show`: waits there
//                                            not hidden (a test of whether her mask holds her hidden in the pause).
//   LICHII_COOP_LOCAL_P2_PAUSE_SARIA_CREATE=menu|menu98|director   how her pouch actor is made (default menu: the
//                                            game's own close-up create form, main+0xc18510; Switches::form).
//   LICHII_COOP_DEBUG_LOCAL_PAUSE_SARIA=1   a line a second while she shows: the preview, its place, her place, the mask.
//   LICHII_COOP_LOCAL_P2_PAUSE_SARIA_TUNIC=0   (the manager way) an adult's close-up always in her green outfit. Default:
//                                            the equipped tunic's outfit, the manager's CoopPouchSaria_Adult_Goron /
//                                            _Zora; _TUNIC_LIVE=0: not changed while her menu is open
//                                            (coop_pause_tunic.h).
// Made early: she is made parked as soon as a seat plays Saria, before any pause and before the close-up actor is first
// seen (it is only in the actor list while a menu is open), so the first pause already has her.
// Age: the save's (CoopLocalGame FirstAdult). The close-up actor's own name is not used for it: on a kid save the
// figure drawn as the kid read "PouchPlayer_Adult" (round M12a).
//
// The pure parts (switches, the owner, the plan, the preview search, the hide) are here and tested
// (tests/lichii/local_pause_saria_test.cpp); the glue is in coop_local_pause_saria.cpp.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_input.h"
#include "coop_local_saria.h"
#include "coop_pause_body.h"
#include "coop_pause_tunic.h"
#include "coop_puppet.h"

namespace CoopLocalPauseSaria {

using Vec3 = CoopPuppet::Vec3;

// Her Director number: past the Saria seats' (CoopLocalSaria::NumberFor), below 32 (the live mask).
inline constexpr std::uint8_t kNumber = static_cast<std::uint8_t>(CoopLocalSaria::NumberFor(CoopLocalInput::kMostExtra) + 1);
static_assert(kNumber < 32);
static_assert(CoopLocalSaria::PlayerOf(kNumber) == 0);

// --- Switches -----------------------------------------------------------------------------------------------------

struct Switches {
    enum class Mode : std::uint8_t { off, owner, always };
    Mode mode = Mode::owner;   // LICHII_COOP_LOCAL_P2_PAUSE_SARIA (on by default since the manager way, PD5/PD6; 0/off: never)
    bool hide_link = true;     // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_SHOW_LINK=1: false
    std::string actor;         // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_ACTOR ("": CoopPouchSaria_<Age>; kPuppet: CoopSaria_<Age>)
    bool debug = false;        // LICHII_COOP_DEBUG_LOCAL_PAUSE_SARIA=1
    bool park_by_mask = true;  // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_PARK=drop: false
    bool wait_unhidden = false;   // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_PARK=show: waits on the place NOT hidden (a test)
    bool follow_matrix = true; // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_FOLLOW=0: false
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_CREATE: how her pouch actor is made (CoopPuppet::Target::Form). Default menu:
    // as the game makes its own close-up (main+0xc18510); menu98: the same with create argument +0x98 = 1;
    // director: as every puppet (rounds PS1-PS6: made so, she was never drawn in the close-up).
    CoopPuppet::Target::Form form = CoopPuppet::Target::Form::menu;
    static CoopPuppet::Target::Form FormFrom(const char* v);
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_MAKE=pause: she is first made in her player's first pause screen (the game's
    // close-up is made in the menu, not in play), then kept. Default (early): made in play, before any pause.
    bool make_in_pause = false;
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_PROBE=world-bit[:N] (a test): from her N-th show on (default 1), bit 1 of her
    // body model's word +0x128 is cleared while she shows (the close-up's model has it clear, hers and the world
    // puppets' set: PD1 dumps) and set again when she stops showing. 0: no probe.
    int probe_from = 0;
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_WAY: manager (default): the game's pouch manager makes her itself as a second
    // close-up (main+0xc18510, as the scene load makes Link's) and its close-up link is pointed at her for her
    // player's pause, at Link's for any other (the close-up draws only the manager's actor: PD1-PD3). director: the
    // Director's puppet on the close-up's place (PS1-PD3: never drawn).
    enum class Way : std::uint8_t { manager, director };
    Way way = Way::manager;
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_FACE (coop_pause_face.h; 0 / off / link: her face left to Link's pouch
    // animations, as round PD6). Its own switch: her hair's does not turn it off.
    bool keep_face = true;
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_ADULT_LOOK: 1: the adult's close-up has her head 0.82 and her eyes 0.78, as the
    // adult Saria in play (two scales written with her face); 0: her child-size head and eyes (as round PD6). Unset:
    // 1, unless this build has the close-up's whole body from her in-play puppet (coop_pause_body.h), which scales
    // them itself: then 0, one writer.
    bool adult_look = true;
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_HAIR=0: her hair is left to Link's pouch animations (which turn it over her
    // face). Default: her own bind on Hair_Root (CoopPose::KeepOwnBindOf), as the world puppets keep it.
    bool keep_hair = true;
    bool watch_minus = true;   // LICHII_COOP_PAUSE_SARIA_MINUS=0: watch Plus only (legacy)
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_BODY / _BODY_DRAW (coop_pause_body.h): her body as her in-play puppet's (the
    // adult proportions). LICHII_COOP_DEBUG_LOCAL_PAUSE_SARIA_BODY_FILE=<file> (a test): the file's words are read
    // once a second and taken as those two variables' (A/B in one launch).
    CoopPauseBody::Switches body;
    std::string body_file;
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_TUNIC / _TUNIC_LIVE (coop_pause_tunic.h): an adult's close-up wears the
    // equipped tunic's outfit (CoopPouchSaria_Adult_Goron / _Zora), also while her menu is open.
    CoopPauseTunic::Switches tunic;
    static Switches From(const char* mode, const char* show_link, const char* actor, const char* debug,
                         const char* park = nullptr);
    static Switches FromEnv();
};
const Switches& TheSwitches();

// --- The game's preview actor ----------------------------------------------------------------------------------------

inline constexpr std::string_view kChildPreview = "PouchPlayer_Child";
inline constexpr std::string_view kAdultPreview = "PouchPlayer_Adult";
// Her pack actors (tools/puppet_pack: PouchPlayer_<Age> with Saria's model), and the switch value for the puppet way.
inline constexpr std::string_view kPouchChild = "CoopPouchSaria_Child";
inline constexpr std::string_view kPouchAdult = "CoopPouchSaria_Adult";
inline constexpr std::string_view kPuppet = "puppet";
// Whether a mod folder under `title_dir` (mods/contents/<title id>) has romfs/Pack/Actor/<actor>.pack.zs.
bool PackHasActor(const std::string& title_dir, std::string_view actor);
// Whether `name` is the preview's, and then whether it is the adult one.
std::optional<bool> PreviewAdult(std::string_view name);

using Read = std::function<bool(std::uint64_t, void*, std::size_t)>;
// The actor list (coop_objects.cpp): manager [main + 0x4e91888], head [manager + 0x118] + 0x670 (a circular list, its
// length the u32 at head + 0x10), node {next +0, prev +8, owner +0x10}, an actor's own node at actor + 0x538.
namespace walk {
inline constexpr std::uint64_t kManagerPtr = 0x4e91888;
inline constexpr std::uint64_t kLists = 0x118;
inline constexpr std::uint64_t kHead = 0x670;
inline constexpr std::uint64_t kCount = 0x10;
inline constexpr std::uint64_t kOwner = 0x10;
inline constexpr std::uint64_t kNode = 0x538;
inline constexpr std::uint64_t kName = 0x260;
inline constexpr std::size_t kMost = 8192;   // nodes walked at most (a broken list never loops forever)
}  // namespace walk
// The actor's name (char* at +0x260), "" when it cannot be read.
std::string NameOf(const Read& read, std::uint64_t actor);
// Whether `actor` is a present preview (state 4 and a preview's name); its name in `name`. `asleep_ok`: state 6 too (the
// preview sleeps while no menu shows it, and is woken at the same address for the next one; 7 to 11 are deleted).
inline constexpr std::uint32_t kStateAsleep = 6;
bool IsPreview(const Read& read, std::uint64_t actor, std::string* name = nullptr, bool asleep_ok = false);
// The game's preview actor, present or asleep (0: none in this scene, or the list not readable); its name in `name`.
std::uint64_t FindPreview(const Read& read, std::uint64_t main_base, std::string* name = nullptr);

// --- Who owns the pause screen -----------------------------------------------------------------------------------------

// Plus (Switch NpadButton bit 10) opens the pause screen.
inline constexpr std::uint64_t kPlus = std::uint64_t{1} << 10;
inline constexpr std::uint64_t kMinus = std::uint64_t{1} << 11;
// A seat's plus pressed this long before the menu was seen open is the one that opened it (the pause takes a moment
// to come up, and the menu watch sees it a frame or two later).
inline constexpr std::int64_t kOpenWindowMs = 3000;

class Owner {
public:
    // Each calc frame: `open` a menu or the pause screen is up; `pads[k - 1]` local player k's buttons (unset: no pad);
    // `lock` the pad router's menu owner (CoopLocalPad MenuOwner: -1 none, 0 player 1, k), used when no seat's plus
    // was seen. Returns the owner now: -1 no menu, 0 player 1, k local player k.
    int Step(bool open, std::int64_t now_ms, const std::array<std::optional<std::uint64_t>, CoopLocalInput::kMostExtra>& pads,
             int lock);
    int Now() const { return owner_; }

private:
    std::array<std::uint64_t, CoopLocalInput::kMostExtra> was_{};
    std::array<std::int64_t, CoopLocalInput::kMostExtra> plus_ms_{};
    bool open_ = false;
    int owner_ = -1;
};

// --- The plan ----------------------------------------------------------------------------------------------------------

struct In {
    bool menu_open = false;
    int owner = -1;                                          // Owner::Now()
    std::array<bool, CoopLocalInput::kMostExtra> saria{};   // local player k in play plays Saria
    std::uint64_t preview = 0;                               // the game's preview (0: none)
    std::string preview_name;
    std::optional<Vec3> position;                            // the preview's own reading (PlayerReader)
    std::optional<CoopPuppet::Quat> rotation;
    CoopPuppet::Gear gear;
    std::optional<std::uint8_t> drawn;
    bool adult = false;                                      // the save's age (it decides, not the preview's name)
    bool actor_ok = true;                                    // her actor's pack is installed (PackHasActor)
    std::uint64_t now_ms = 0;
    // (coop_saria_outfit.h; the puppet way) Her outfit by the row "Saria outfit" (match: by the tunic, as before),
    // and the gear rules for her skeleton (none: every piece as before).
    CoopSariaOutfit::Outfit outfit = CoopSariaOutfit::Outfit::match;
    const CoopSariaOutfit::Gear* gear_rules = nullptr;
};

class Planner {
public:
    // With no Saria seat any more, she stays a parked target this long (parked at once), then is dropped.
    static constexpr std::uint64_t kKeepMs = 3000;
    static constexpr std::string_view kActor = "CoopSaria_Child";   // (the puppet way's base, before DressSaria)
    explicit Planner(Switches sw = {}) : sw_(std::move(sw)) {}
    // Her actor for this age before any dressing: the switch's, else CoopPouchSaria_<Age>; the puppet way: kActor.
    static std::string ActorFor(const Switches& sw, bool adult);
    // Her target, or none. `dress`: the puppets' planner (DressSaria: her adult actor and outfit).
    std::optional<CoopPuppet::Target> Plan(const In& in, const CoopPuppet::Planner& dress);
    // The local player she shows for now (0: parked or none).
    int Showing() const { return showing_; }

private:
    Switches sw_;
    std::optional<Vec3> last_;
    std::optional<CoopPuppet::Mat3> turn_;
    std::uint64_t saria_ms_ = 0;   // last frame a seat played Saria
    bool any_ = false;
    bool made_ = false;            // (make_in_pause: planned once in her player's pause, kept from then on)
    int showing_ = 0;
};

// --- The cave (calc thread, the Director's frame) --------------------------------------------------------------------

// A model's 3x4 world matrix (rows, translation last in each) [observation, round PS3: the close-up's held its place
// and turn there, a parked puppet's its parked place]. Why on the place: while the pause is open the world is frozen and
// her calc does not run (her actor's +0x31c had the close-up's place, her matrices still the parked one), but the
// close-up's own does. So she waits on the close-up's place from play on, hidden by her mask, and while she shows the
// close-up's model matrix is copied onto hers each frame.
inline constexpr std::uint64_t kModelMatrix = 0xd88;
// A model's flag word: bit 1 set on the world's models (hers, a world puppet's), clear on the game's close-up (PD1).
inline constexpr std::uint64_t kModelFlags = 0x128;
inline constexpr std::uint32_t kModelWorldBit = 0x2;

// The pouch manager (main+0xc184a0's): [[main + 0x4e7cfa8] + 0x4e8]; its close-up request handle at +0x28 (filled by
// main+0xc18510), the background's at +8 (main+0xc18350), the menu display type at +0x228 (QueryGetMenuActorDisplayType
// main+0x2a16c30), the 3D UI camera's state at +0x314 (ExecuteUpdate3DUICamera main+0x287f820) [checked as reads].
namespace pouch {
inline constexpr std::uint64_t kOwnerPtr = 0x4e7cfa8;
inline constexpr std::uint64_t kManager = 0x4e8;
inline constexpr std::uint64_t kCloseUp = 0x28;
}  // namespace pouch
// The pouch manager, 0 when it cannot be read.
std::uint64_t PouchManager(const Read& read, std::uint64_t main_base);

// After the Director's frame (CoopLocalSaria::CaveFrame's list, which carries her entry too): the preview's Link and
// its pieces hidden while she is live and shown on it, drawn again after (only while that actor is still a present
// preview: a deleted one is never written). `log` gets one line per change.
void CaveFrame(CoopPuppet::Guest& guest, const std::vector<CoopLocalSaria::Driven>& driven, std::uint64_t now_ms,
               const std::function<void(const std::string&)>& log, const Switches& sw = TheSwitches());
void ResetCave();   // (tests)

// --- The manager way (calc thread, the Director's cave) ---------------------------------------------------------------

// The pouch manager's menu actors: 6 entries of 0x20 from +0x28 (main+0xc15e30): +0 the create request slot, +8 an
// actor link {vtable, +0x10 the actor slot, +0x18 its id (-1 none), +0x1c a byte}; a slot holds the actor at +0x40
// and its id at +0x48. Entry 0 is the close-up (main+0xc18510 fills its request slot; LoadBancImpl's
// SeqOneShotCreatePouchPlayer gives it Work/Actor/PouchPlayer_<Age>.engine__actor__ActorParam.gyml).
namespace manager {
inline constexpr std::uint64_t kCreate = 0xc18510;      // (manager, char** ActorParam path, child flag)
inline constexpr std::uint64_t kRequest = 0x28;
inline constexpr std::uint64_t kLinkSlot = 0x38;
inline constexpr std::uint64_t kLinkId = 0x40;           // u32 id, then the byte, kept together (8 bytes)
inline constexpr std::uint64_t kSlotActor = 0x40;
inline constexpr std::uint64_t kSlotId = 0x48;
inline constexpr std::uint32_t kNoId = 0xFFFFFFFFu;
inline constexpr std::uint64_t kBlockSize = 0x100;       // her block (the game's malloc): +0 char* to +0x10, the path
inline constexpr std::int64_t kWaitMs = 8000;            // her create given up after this long
}  // namespace manager

struct Link {
    std::uint64_t slot = 0;
    std::uint64_t id = manager::kNoId;   // (the u32 id and the byte after it, as stored)
    bool Valid() const { return slot != 0 && static_cast<std::uint32_t>(id) != manager::kNoId; }
    bool operator==(const Link& o) const { return slot == o.slot && id == o.id; }
};
std::optional<Link> ReadLink(CoopPuppet::Guest& guest, std::uint64_t manager);
bool WriteLink(CoopPuppet::Guest& guest, std::uint64_t manager, const Link& link);
// The actor a link holds while it is alive (its slot still has its id and the actor is not deleted), else 0.
std::uint64_t ActorOf(CoopPuppet::Guest& guest, const Link& link);
// Her ActorParam path for the manager's create.
std::string ActorParamPath(std::string_view actor);

// What the present thread publishes for the manager way (AddTargets), read by NextCall.
struct Wish {
    bool on = false;      // the manager way, and a seat plays Saria
    bool menu = false;    // a menu or the pause screen is open
    bool hers = false;    // the next pause screen is a Saria player's (her plus seen while closed, or always)
    bool adult = false;   // the save's age
    // (coop_pause_tunic.h) The outfit her close-up wears: the equipped tunic's (PlayerStatus.EquipArmor; a kid:
    // Kokiri), or the one the row "Saria outfit" chose (coop_saria_outfit.h, a kid's too); and which outfits' actors
    // the pack has, one bit each (1 << Index(tunic)); her green one's bit is `on`'s business.
    CoopPauseTunic::Tunic tunic = CoopPauseTunic::Tunic::kokiri;
    std::uint8_t pack = 0;
};
void Publish(const Wish& wish);
// The Director's cave asks for one call a frame at most; nothing when the way is off. CallDone gets its result
// (nullopt: not made, asked again).
std::optional<CoopPuppet::Call> NextCall(CoopPuppet::Guest& guest, std::uint64_t main_base, std::uint64_t now_ms,
                                         const std::function<void(const std::string&)>& log,
                                         const Switches& sw = TheSwitches());
void CallDone(std::optional<std::uint64_t> result);
void ResetManager();   // (tests)

// --- The glue ----------------------------------------------------------------------------------------------------------

// CoopPuppet::Publish, after CoopLocalSaria::AddTargets: her target. Nothing while local co-op has no extra player who
// plays Saria (and she was never planned). `main_base` 0: nothing.
void AddTargets(CoopPuppet::Input& input, const CoopPuppet::Planner& dress, std::uint64_t main_base,
                std::uint64_t now_ms);

}  // namespace CoopLocalPauseSaria
