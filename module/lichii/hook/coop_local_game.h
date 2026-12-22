// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op's game side (docs/local-coop.md, step 2): CoopLocal::Game for
// a game whose Players read their pads through the wraps of patch 0017 (pads: patch 0016).
//
// Local player k (1 to 3) is the game's own Player_<Age>, made by the puppet
// Director as it makes another player's (coop_native_player.h: made, then
// left to the game's player code), with the number LocalNumber(k). Its pad is
// taken from player 1's merged pad and is Npad No.(k+1) (Hookshot's exports,
// patch 0016), and the Player's reads ask for that controller
// (coop_local_input.h). Views (step 3) and the session (step 4) come later.
//
// Everything outside (the pads, the Director's slots, guest memory) comes in
// through Deps, so the tests run it with no game.
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "coop_local.h"
#include "coop_local_armor_sync.h"
#include "coop_local_away.h"
#include "coop_local_bind.h"
#include "coop_local_cam2_start.h"   // (rc2-auto-15, B078: player 2 made facing as player 1 faces; SpawnRows)
#include "coop_local_cullfix.h"   // (cullfix: the frozen blip held, the half by the nearer eye)
#include "coop_local_view_restore.h" // (RC3.0.2: live view + 8 yaw for PadTurn)
#include "coop_local_hearts.h"
#include "coop_local_input.h"
#include "coop_local_magic.h"
#include "coop_local_minigame.h"
#include "coop_local_moments.h"
#include "coop_local_down_guard.h"   // (rc2r1-gameover, B109: her guard kept while she waits to hide)
#include "coop_local_pad.h"
#include "coop_local_spawn.h"
#include "coop_local_transition.h"
#include "coop_local_split.h"
#include "coop_local_lockon.h"   // (rc2hud-16: player 1's lock-on marker at its target in his view)
#include "coop_local_view.h"
#include "coop_puppet.h"
#include "coop_local_menu.h"   // (the menu's join: Install and Frame hand it the controllers)
#include "coop_local_menu_merge.h"
#include "coop_local_press_end.h"
#include "coop_local_quickswap.h"   // (the quick item swap per player; the item prompts' half)
#include "coop_local_title.h"   // (rc2-titlehang: no extra player made while player 1's Player is missing)
#include "coop_local_voidout.h"   // (rc2-auto-25: an extra player's void-out is its own)

namespace CoopLocalGame {

// The Device slot of the keyboard and mouse: player 1's only (v1: they stay
// in player 1's merged pad).
inline constexpr int kKeyboardSlot = 100;
// Npad No.(k+1) for local player k.
inline constexpr int NpadFor(int player) { return player; }
// Local player k's number in the puppet Director: past every session number
// (1 to kMaxPlayers), so it never meets a remote player's, and the same
// offline and online (the session's number for it is only on the wire,
// coop_local_net.h). The Director's live mask has a bit for each (< 32).
constexpr std::uint8_t LocalNumber(int player) {
    return static_cast<std::uint8_t>(coop::protocol::kMaxPlayers + player);
}
static_assert(coop::protocol::kMaxPlayers + CoopLocalInput::kMostExtra < 32);
// How far beside the first Link an extra player is made, world units, by seat.
inline constexpr std::array<CoopPuppet::Vec3, CoopLocalInput::kMostExtra> kBeside{{
    {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};

// An extra local player in play, for the session (coop_local_net.h).
struct SeatNow {
    int player = 0;              // 1 to 3
    std::uint64_t actor = 0;     // its Player, 0 while it is being made
    std::string name;            // "Player <n>" unless the menu named it
    std::optional<std::uint32_t> color;
    bool operator==(const SeatNow&) const = default;
};

struct Pad {
    int slot = 0;
    std::uint32_t serial = 0;
    std::string name;
    int npad = 0;   // taken as Npad No.(npad+1); 0: in player 1's pad
};

struct Deps {
    // The exe's pads (hos_coop_pad_info / hos_coop_pad_take). Unset: no local co-op.
    std::function<std::vector<Pad>()> pads;
    std::function<bool(int slot, std::uint32_t serial, int npad)> take;
    // (phase 1) A pad's buttons and sticks now, taken or not (hos_coop_pad_read): player 1's pad is the first one
    // pressed (coop_local_bind.h). Unset: player 1 keeps every free pad, as before.
    std::function<bool(int slot, std::uint64_t* buttons, std::int32_t stick[4])> pad_read;
    // (phase 1) Whether a menu, a talk and a choice are up (coop_local_pad.h Moments; the flags come from phase 0's
    // E10). Unset: nothing is locked.
    std::function<CoopLocalPad::Moments()> moments;
    // Whether the Player's wraps 16, 17 and 19 are in this game build.
    std::function<bool()> wraps;
    // The Director's slots (CoopPuppet::TheDirector().Slots()), the calc thread.
    std::function<std::vector<CoopPuppet::Director::SlotView>()> slots;
    // main's guest address (CoopRuntime::MainBase), for the controller manager.
    std::function<std::uint64_t()> main_base;
    // Guest memory, any thread.
    std::function<bool(std::uint64_t address, void* out, std::size_t size)> read;
    // Guest memory writes (the calc thread): the world layer's viewport (coop_local_view.h). Unset: no views.
    std::function<bool(std::uint64_t address, const void* in, std::size_t size)> write;
    std::function<void(const std::string&)> log;
    // (split screen moments, coop_local_moments.h) The game's scene load flag, scene and player 1's Player, read while
    // local co-op is on. Unset: read from guest memory through `read` (coop::host::PlayerReader, GameFlags).
    struct GameNow {
        bool loading = false;          // Sequence_IsLoadingBanc
        std::string scene;             // "" when not known
        std::uint64_t first_actor = 0; // player 1's Player (0: not found)
        bool known = true;             // (rc2-titlehang) the game's memory was read (false: none, nothing is held)
        std::int32_t mp_max = -1;      // PlayerStatus.MPMax (0..480, -1 unread)
        std::int32_t heart_pieces = -1;// PouchData.Obj_Heart_Piece.StockNum (0..3, -1 unread)
        std::string equip_armor;       // PlayerStatus.EquipArmor (Goron/Zora/Kokiri tunic)
        std::string equip_hand;        // PlayerStatus.EquipHandArmor (Silver/Golden Gauntlets)
        bool has_bracelet = false;     // PouchData.Armor_Child_Gauntlet_Goron.StockNum > 0
        std::string equip_weapon;      // PlayerStatus.EquipWeapon
        std::string equip_shield;      // PlayerStatus.EquipShield
        CoopLocalMinigame::Kind minigame = CoopLocalMinigame::Kind::none;
        std::string equip_head, equip_boot;   // P1's own mask and boots
    };
    std::function<GameNow()> game_now;
};

// What the hook knows of the first Link this frame (calc thread).
struct Facts {
    bool game = false;                          // a game is running and its scene is known
    std::optional<CoopPuppet::Vec3> position;   // the first Link's
    bool adult = false;
    std::optional<CoopLocalCam2Start::Quat> rotation;   // (rc2-auto-15, B078: player 2 spawns facing the same way)
};

class Game final : public CoopLocal::Game {
public:
    explicit Game(Deps deps)
        : deps_(std::move(deps)), views_(CoopLocalView::Memory{deps_.main_base, deps_.read, deps_.write, deps_.log}) {}

    bool Supported() const override;
    std::vector<CoopLocal::Device> Devices() const override;
    bool InPlay() const override;
    bool StartBlocked() const override;
    bool Add(int player, const CoopLocal::Seat& seat) override;
    Made Added(int player) override;
    bool Remove(int player) override;
    void Apply(const CoopLocal::Status& status) override;

    // The calc thread, each frame before the puppets are planned.
    void See(const Facts& facts);
    // The puppet Director's targets for the local players (calc thread, from CoopPuppet::Publish).
    void AddTargets(CoopPuppet::Input& input) const;
    // A wrapped function (hos_coop_wrap): 16 and 17 open and close a Player's
    // read, 19 is getController (x0 manager, w1 index): x1 is turned to
    // controller k while an extra player's Player reads. 18 is the Player's
    // input-off check: answered "off" (1, the game's check not run) for an
    // extra player's Player whose controller the game does not have, so it
    // never reads player 1's pad. Returns hos_coop_wrap's value.
    int Wrap(std::uint32_t id, int phase, std::uint64_t* x) const;
    int NodeWrap(std::uint32_t id, int phase, std::uint64_t* x) const;   // (patch 0023's nodes, 20 and 21)
    // Patch 0024's pad reads (hos_coop_local_ctl, any game thread): the controller the read at `site` takes
    // (coop_local_pad.h); `controller` to leave it.
    std::uint64_t PadCtl(int site, std::uint64_t component, std::uint64_t manager, std::uint64_t controller) const;
    const CoopLocalPad::Router& Pads() const { return pads_; }
    CoopLocalPad::Router& Pads() { return pads_; }   // (split screen: SetTurn from player 2's camera)
    // Patch 0024's stick site (hos_coop_local_turn, any game thread): an extra player's sticks turned to its camera
    // (using the live view + 8 yaw when local players exist, so zero guest reads happen in solo or online co-op).
    void PadTurn(std::uint64_t component, float a[2], float b[2]) const {
        if (!players_.Any()) return;
        const std::uint64_t mb = deps_.main_base ? deps_.main_base() : 0;
        const auto live = CoopLocalViewRestore::The().ReadLiveYaw(deps_.read, mb);
        const auto written = CoopLocalViewRestore::The().LastWrittenYaws();
        bool p1_fixed = false, p2_diffed = false;
        pads_.TurnLive(component, a, b, players_, deps_.read, live, &p1_fixed, &p2_diffed, written.p1, written.p2);
        if (p1_fixed) CoopLocalViewRestore::The().NoteP1LiveFix();
        if (p2_diffed) CoopLocalViewRestore::The().NoteP2LiveDiff();
    }
    // Patch 0024's HUD site (hos_coop_local_hud_fit): while the views are split, the game's HUD into player 1's view
    // (coop_local_split.h HudFit). LICHII_COOP_LOCAL_HUD=0: the HUD stays on the whole picture.
    void HudFit(std::uint64_t canvas, float r0[4], float r1[4]);
    // Patch 0026 (coop_local_split.h ViewXform): the gameplay view's ratio (the game's thread that builds it), a view's
    // projection rows in the uniform-buffer fill (any game thread), and the scene view's centre for the renderer's
    // jitter read. Player 1's view only, while the views are split and no menu or cutscene is up.
    // LICHII_COOP_LOCAL_SHIFT=0: the projection is left alone (the views' rects and the cover only).
    void ViewRatio(std::uint64_t projection, float* ratio);
    void ViewRows(std::uint64_t view, float* r0, float* r1, const float* r3, int site);
    void ViewShift(float out[2]) const;
    // (phase 1, coop_local_away.h) Local player k this frame: hidden (left out of the Director's targets), showing the
    // "reconnect the controller" message, or coming back beside player 1 (the hook asks for the arrival effect,
    // CoopWarpFx Kind::arrive, at the new Player's place once it is live).
    const CoopLocalAway::Out& Away(int player) const { return away_now_[Index(player)]; }

    const CoopLocalInput::Players& Players() const { return players_; }
    // The extra players asked for (calc thread).
    std::vector<SeatNow> Seats() const;
    bool HasSeats() const;   // Seats() is not empty
    void Note(const std::string& line) const { Say(line); }
    // Guest memory through the hook's read (any thread; false with none): a reading of a local Player (local split's
    // Saria, coop_local_saria.h).
    bool Read(std::uint64_t address, void* out, std::size_t size) const { return deps_.read && deps_.read(address, out, size); }
    // Tests (LICHII_COOP_LOCAL_VIEWS=<2 to 4>): the views split for that many players with no second player.
    void ForceViews(int players) { forced_views_ = players; }
    std::optional<CoopPuppet::Vec3> FirstLink() const { return facts_.game ? facts_.position : std::nullopt; }
    bool FirstAdult() const { return facts_.adult; }
    // (split screen, player 2's own camera) Local player k's pad now (its buttons and sticks, hos_coop_pad_read):
    // false when it has none or no reads. Any thread that may call deps' pads.
    bool ReadPad(int player, std::uint64_t* buttons, std::int32_t stick[4]) const;
    // Whether the picture is split now (two or more views, no menu, pause screen or cutscene up). Any thread.
    // The one source of truth for "whole now": moments' Watch (coop_local_moments.h, MomentsNow().whole: menus, pause,
    // events, loads, a player down or held) makes the views whole, and every reader follows this: player 1's HUD fit,
    // player 2's HUD (coop_local_hud_draw.cpp), the character selector's per-view panels and the alternate frames'
    // parity (coop_hookshot.cpp AltView: player 1's camera on every build while whole).
    bool SplitNow() const { return hud_on_.load(std::memory_order_relaxed); }
    // (moments) Why the views are whole or split this frame, and whether the extra players are held back (calc thread).
    const CoopLocalMoments::Out& MomentsNow() const { return moments_now_; }
    // (moments) The game's Life step (any game thread): an extra player's last heart is held back (its respawn).
    std::int32_t LifeStep(std::uint64_t component, std::int32_t sum);
    // Split screen by alternate frames (coop_local_split.h AltFrom: LICHII_COOP_LOCAL_ALT=1/0, unset: on with the POC
    // renderer's RX_VK_SPLIT_POC=1; never with LICHII_COOP_LOCAL_SHIFT=0, which it needs; AltParity): on, and
    // player 2's eye of the view build that framed it (hos_coop_view's thread). ViewRows puts a view with that eye into
    // player 2's part (rect 1); every other view into player 1's (rect 0).
    bool Alt() const { return alt_switch_; }
    // (the view manager) The row "Screen" as last applied: side by side or top and bottom. The calc thread.
    CoopLocalLayout::Split Layout() const { return want_.split; }
    CoopLocalSplit::AltWhy AltReason() const { return alt_why_; }
    // Player 1's view is moved into its part this frame (patch 0026's shift took): alternate frames only answer then,
    // so a missed shift never shows player 2's camera over the whole picture. Any thread.
    bool ViewOn() const { return view_on_.load(std::memory_order_relaxed); }
    void AltEye(const CoopLocalSplit::Vec3& eye);
    // (cullfix) Player 1's eye on a view build hos_coop_view did not answer (its thread): for the nearer-eye half.
    void AltEyeP1(const CoopLocalSplit::Vec3& eye);
    // (coop_local_menu_merge.h) A gameplay view was built now (hos_coop_view's thread): the world is not frozen.
    void NoteViewBuild();
    // (coop_local_menu_merge.h) Player 1's Npad word and sticks with the extra players' pads merged in while a menu
    // or the pause screen is open (hos_coop_pad's thread); as given otherwise.
    std::uint64_t MenuMerge(std::uint64_t buttons, std::int32_t stick[4]) const;
    // (coop_local_quickswap.h) The quick item swap per player (the calc thread; coop_local_quickswap_game.h).
    CoopLocalQuickSwap::Live& QuickSwap() { return qs_; }
    bool MergeOn() const { return merge_on_.load(std::memory_order_relaxed); }   // (a menu or a frozen world now)
    // (p1camlock, coop_local_p1cam.h Watch) The views whole for this many frames, then split again. Any thread.
    void KickWhole(int frames) { kick_frames_.store(frames, std::memory_order_relaxed); }
    // (rc2-titlehang, coop_local_title.h) The extra local players are held out of the Director's targets this frame:
    // the game's own player 1 Player is missing (the title, a file select, a load) or settling after that. Calc thread.
    bool TitleHold() const { return title_now_.hold; }
    void LogLocal(const std::string& line) const { Say(line); }

private:
    void StepMerge(bool canvas_menu, bool frozen, int players);
    struct Extra {
        bool wanted = false;
        std::string name;
        int device = -1;            // its pad's place now (it moves when an earlier pad leaves)
        int asked = -1;             // the device the menu asked for (a change of it is a new pick)
        std::uint32_t serial = 0;   // the pad's opening when it was taken: the seat follows this
        std::string pad;            // its name, to know it again when it comes back as a new opening
        bool lost = false;          // its pad is gone: waiting for it (said once)
        bool retake_failed = false; // a take in See failed (said once until it works)
        std::vector<std::uint32_t> known;   // the openings seen while it had its pad: never taken for it
        std::optional<CoopPuppet::Vec3> spot;   // where it is made: beside the first Link when asked
        std::optional<std::uint32_t> color;
    };
    static std::size_t Index(int player) { return static_cast<std::size_t>(player - 1); }
    std::optional<Pad> FindPad(int slot) const;
    void Follow(int player, const std::vector<Pad>& pads);
    bool TakePad(int player, int slot, std::uint32_t want_serial = 0, std::uint32_t p1_serial = 0);
    void GivePad(int player);
    std::uint64_t ActorOf(int player) const;   // its Player once live, else 0
    std::uint64_t ReadingActor(std::uint64_t node) const;
    bool HasController(std::uint64_t manager, std::uint32_t index) const;
    void SayNoController(int player) const;
    void StepVoidOut(const CoopLocalView::Want& want, bool loading, std::uint64_t first_actor,
                     std::optional<std::int32_t> first_life, CoopLocalVoidOut::Kind p2_refusal);   // (rc2-auto-25)
    void VoidOutIdle();                                         // (rc2-auto-25)
    void PlanPads();
    void BindFirstPad(const std::vector<Pad>& pads);
    void StepAway();
    void StepViews(const CoopLocalView::Want& want);
    void StepMoments(const CoopLocalView::Want& want, bool menu);
    void StepLeaveLog(bool views);   // (coop_local_leave.h, B080: the bridge's changes said in the log)
    void StepTitle();   // (rc2-titlehang)
    void Say(const std::string& line) const {
        if (deps_.log) deps_.log("local co-op: " + line);
    }
    // (rc2r1-gameover, B109, coop_local_down_guard.h) after an extra player's respawn step: the component the Life step
    // guards (kept while she waits to hide), a life read of 0 lifted, the probe lines
    std::uint64_t StepDownGuard(int player, const CoopLocalMoments::Respawn::In& r, const CoopLocalMoments::Respawn::Out& out,
                                bool p1_alive);
    CoopLocalDownGuard::Switches down_sw_ = CoopLocalDownGuard::Switches::FromEnv();
    std::array<CoopLocalDownGuard::Keeper, CoopLocalInput::kMostExtra> down_guard_{};

    Deps deps_;
    CoopLocalView::Views views_;
    CoopLocalView::Want want_;   // from the last Apply
    int forced_views_ = 0;
    Facts facts_;
    std::array<Extra, CoopLocalInput::kMostExtra> extra_{};
    CoopLocalInput::Players players_;
    CoopLocalPad::Router pads_{CoopLocalPad::Switches::FromEnv()};
    CoopLocalPad::Plan pads_said_;   // (the last plan said in the log)
    CoopLocalBind::Binder bind_{[] { const char* e = std::getenv("LICHII_COOP_LOCAL_P1_BIND"); return !e || std::string(e) != "0"; }()};
    std::optional<Pad> last_primary_pad_;
    bool bound_any_ = false;   // (the Binder has parked pads to give back when the seats are gone)
    std::array<CoopLocalAway::Seat, CoopLocalInput::kMostExtra> away_{
        CoopLocalAway::Seat(CoopLocalAway::AwayOn(), CoopLocalAway::CutsceneSettleFrames()),
        CoopLocalAway::Seat(CoopLocalAway::AwayOn(), CoopLocalAway::CutsceneSettleFrames()),
        CoopLocalAway::Seat(CoopLocalAway::AwayOn(), CoopLocalAway::CutsceneSettleFrames())};
    std::array<CoopLocalAway::Out, CoopLocalInput::kMostExtra> away_now_{};
    std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();
    // (the HUD's fit, made on the calc thread, read on the canvas's thread)
    std::array<std::atomic<float>, 4> hud_fit_{};
    std::atomic<bool> hud_on_{false};
    // (patch 0026)
    bool cutscene_ = false;
    bool game_event_ = false;   // (raw game event flag, before drink_keeps clears cutscene_)
    bool talk_half_keeps_ = false;   // (CoopLocalTalkHalf::Step result from StepAway, reused in StepMoments)
    std::atomic<std::uint64_t> frame_{0};
    // (coop_local_leave.h, B080: the loading fade is no menu canvas while a split is wanted; its set-ups are counted)
    CoopLocalLeave::Menus<CoopLocalSplit::MenuWatch> menus_{CoopLocalLeave::Switches::FromEnv()};
    std::uint64_t leave_keep_seen_ = 0;
    int leave_said_ = 0, leave_keep_said_ = 0;
    std::array<std::atomic<float>, 5> view_xf_{};   // fw, fh, cx, cy, ratio scale
    std::atomic<bool> view_on_{false};
    std::atomic<std::uint64_t> world_projection_{0}, world_view_{0};
    std::atomic<float> world_ratio_{0.0f};
    bool shift_switch_ = [] { const char* e = std::getenv("LICHII_COOP_LOCAL_SHIFT"); return !e || std::string(e) != "0"; }();
    bool hud_switch_ = [] { const char* e = std::getenv("LICHII_COOP_LOCAL_HUD"); return !e || std::string(e) != "0"; }();
    // (moments, coop_local_moments.h)
    CoopLocalMoments::Switches moments_sw_ = CoopLocalMoments::Switches::FromEnv();
    CoopLocalMoments::Watch moments_{moments_sw_};
    CoopLocalMoments::Out moments_now_;
    CoopLocalMoments::Why moments_said_ = CoopLocalMoments::Why::split;
    CoopLocalMoments::Starter starter_{moments_sw_.talk};
    CoopLocalMoments::Guard life_guard_;
    std::array<CoopLocalMoments::Respawn, CoopLocalInput::kMostExtra> respawn_{};
    std::array<CoopLocalMoments::Respawn::Out, CoopLocalInput::kMostExtra> respawn_now_{};
    std::array<bool, CoopLocalInput::kMostExtra> shared_said_{};
    std::uint64_t first_entry_ = 0;   // player 1's life entry (0: not known)
    // (rc2-auto-25, coop_local_voidout.h) an extra player's void-out is its own
    CoopLocalVoidOut::Switches voidout_sw_ = CoopLocalVoidOut::Switches::FromEnv();
    std::array<CoopLocalVoidOut::Seat, CoopLocalInput::kMostExtra> voidout_{};
    std::array<CoopLocalVoidOut::Seat::Out, CoopLocalInput::kMostExtra> voidout_now_{};
    CoopLocalVoidOut::Drop voidout_p1_drop_;
    std::array<CoopLocalVoidOut::Drop, CoopLocalInput::kMostExtra> voidout_drop_{};
    CoopLocalVoidOut::Arm voidout_arm_;
    std::string voidout_last_;          // the last event the game asked for while split (the probe)
    std::int64_t voidout_last_ms_ = 0;
    bool voidout_loading_ = false;      // (the probe: a scene load's first frame)
    CoopLocalVoidOut::ProbeLog voidout_log_;   // (the probe's lanes and caps, repeats counted, a cap said once)
    bool voidout_on_said_ = false;      // ("void-out probe: on ..." said once, when the split first comes on)
    bool voidout_stepped_ = false;      // (the moments step ran this frame; else the gate idles: no stale arm)
    bool item_intro_ = false;   // one whole-screen get-item event, with both actors retained
    bool p1_down_ = false;
    // (round polish: shared hearts + heart container/piece sync, coop_local_hearts.h)
    bool hearts_allowed_ = CoopLocalHearts::AllowedFrom();
    bool heart_containers_allowed_ = CoopLocalHearts::ContainersAllowedFrom();
    CoopLocalHearts::Pool hearts_pool_;
    CoopLocalHearts::RetainedLife retained_life_;
    CoopLocalHearts::PartnerContainer partner_container_;
    std::array<CoopLocalHearts::Recovery, CoopLocalInput::kMostExtra + 1> recovery_{};
    std::array<CoopLocalHearts::OtherHeart, CoopLocalInput::kMostExtra + 1> other_heart_{};
    CoopLocalHearts::FirstHeart first_heart_;
    CoopLocalHearts::HeartPieceTracker heart_pieces_;
    bool hearts_said_ = false;
    // (shared magic pool across all local Players, coop_local_magic.h)
    bool magic_allowed_ = CoopLocalMagic::AllowedFrom();
    bool armor_sync_allowed_ = CoopLocalArmorSync::AllowedFrom();
    CoopLocalMagic::Pool magic_pool_;
    bool magic_said_ = false;
    // (Npad A-button rising edge tracking for Starter interact priority)
    std::array<bool, CoopLocalInput::kMostExtra + 1> interact_a_was_{};
    // (safe spawn: grounded P1 trail behind P1 + post-spawn ejection/wedged rescue, coop_local_spawn.h)
    CoopLocalSpawn::Trail spawn_trail_;
    CoopLocalTransition::Follow transition_{CoopLocalTransition::ConfiguredMode()};
    CoopLocalTransition::FallReturn fall_return_;
    std::array<CoopLocalSpawn::StuckGuard, CoopLocalInput::kMostExtra> spawn_guard_{};
    std::string last_scene_;
    bool last_loading_ = false;
    // (alternate frames) player 2's part's transform, its last two eyes, and the last site-0 view's choice
    const CoopLocalSplit::AltWhy alt_why_ = CoopLocalSplit::AltFrom(std::getenv("LICHII_COOP_LOCAL_ALT"), std::getenv("RX_VK_SPLIT_POC"),
                                                                    std::getenv("LICHII_COOP_LOCAL_LAYER"), std::getenv("HOS_COOP_SPLIT_VIEWS"));
    bool alt_switch_ = CoopLocalSplit::AltOn(alt_why_) && shift_switch_;
    std::array<std::atomic<float>, 5> view_xf2_{};
    mutable std::mutex alt_mu_;
    std::array<CoopLocalSplit::Vec3, 2> alt_eye_{};
    int alt_eyes_ = 0;
    std::atomic<bool> alt_p2_view_{false};
    std::array<CoopLocalSplit::Vec3, 2> alt_p1_eye_{};   // (cullfix: player 1's last two eyes, under alt_mu_)
    int alt_p1_eyes_ = 0;
    const CoopLocalCullFix::Switches cullfix_sw_ = CoopLocalCullFix::Switches::FromEnv();
    CoopLocalCullFix::FrozenHold frozen_hold_;   // (the calc thread)
    int frozen_hold_said_ = 0;
    std::atomic<std::uint64_t> half_differ_{0}, half_builds_{0};   // (cullfix, the log)
    std::atomic<int> kick_frames_{0};   // (p1camlock: frames left whole after a split the renderer did not take)
    mutable std::atomic<std::uint32_t> pad_sites_seen_{0};   // (bit per site: its first call said once)
    // (coop_local_menu_merge.h)
    const CoopLocalMenuMerge::Switches merge_sw_ = CoopLocalMenuMerge::Switches::FromEnv();
    std::atomic<std::int64_t> last_view_ms_{0};
    std::atomic<bool> merge_on_{false};
    int merge_said_ = 0;
    std::chrono::steady_clock::time_point diag_next_{};
    int diag_said_ = 0;
    std::array<std::atomic<std::uint64_t>, 4> hud_diag_{};   // (HudFit research: calls, HUD rows, keep-whole, fitted)
    std::atomic<float> hud_m11_{0.0f};
    std::atomic<std::uint64_t> hud_vt_{0};
    mutable std::array<std::atomic<bool>, CoopLocalInput::kMostExtra> no_controller_said_{};
    // (round M8) The HUD canvases noted at the HUD site, written each frame by the calc thread (coop_local_split.h
    // HudCanvases). LICHII_COOP_LOCAL_HUD_STORED=0: the old fit at the site only (a screen set up while split).
    bool hud_stored_switch_ = [] { const char* e = std::getenv("LICHII_COOP_LOCAL_HUD_STORED"); return !e || std::string(e) != "0"; }();
    CoopLocalSplit::HudCanvases hud_canvases_;
    std::atomic<int> hud_noted_said_{0};
    int hud_wrote_said_ = 0;
    // (round M8) Plus or minus on any seat while split: whole at once, before the world freezes
    // (LICHII_COOP_LOCAL_PRESS_WHOLE=0: off). press_ms_: the last such press (ms, steady clock).
    bool press_switch_ = [] { const char* e = std::getenv("LICHII_COOP_LOCAL_PRESS_WHOLE"); return !e || std::string(e) != "0"; }();
    mutable std::atomic<std::int64_t> press_ms_{0};
    CoopLocalPressEnd::Window press_end_;   // (campause: the window ends once the pause is gone; LICHII_COOP_LOCAL_PRESS_END=0 off)
    bool press_end_said_ = false;
    int press_end_count_ = 0;
    mutable std::atomic<std::uint64_t> p1_buttons_was_{0};
    std::array<std::uint64_t, CoopLocalInput::kMostExtra> extra_buttons_was_{};
    int press_said_ = 0;
    mutable std::atomic<int> p1_press_seen_{0};
    // (coop_local_quickswap.h: the quick item swap per player, the item prompts' half; its own off-switches)
    CoopLocalQuickSwap::Live qs_{CoopLocalQuickSwap::Switches::FromEnv()};
    int qs_said_ = 0;
    std::atomic<std::uint64_t> keep_other_{0};   // (frame + 1 of the last keep-whole canvas that is not the carousel's backdrop)
    std::atomic<std::uint64_t> qs_backdrop_{0};  // (frame + 1 of the carousel's backdrop canvas, kBackdropScreen, last drawn)
    // (rc2-titlehang, coop_local_title.h; LICHII_COOP_LOCAL_TITLE_GATE=0 off)
    CoopLocalTitle::Gate title_{CoopLocalTitle::TheSwitches()};
    CoopLocalTitle::Out title_now_;
    int title_said_ = 0;
};

// The one game side, made at module start (Hookshot). Install also installs
// its CoopLocal::Core. Null until then: the free functions do nothing.
void Install(Deps deps);
Game* Installed();
// The calc thread: Facts, then the Core's frame.
void Frame(const Facts& facts);
// CoopPuppet::Publish: the local players' targets.
void AddTargets(CoopPuppet::Input& input);
// The extra players asked for (calc thread); none before Install.
std::vector<SeatNow> Seats();
// The hook's local co-op step on a frame with co-op off (no session; docs/local-coop.md): split screen
// still runs then. Pure, so tests cover it; coop_hook.cpp's LocalFrameOff does the reads and calls.
class OffFrame {
public:
    // Whether the step runs: only with no session, and never while co-op is refused for a code mod
    // (issue 136: local co-op and the puppet Director then stay off too).
    static constexpr bool Runs(bool session, bool refused) { return !session && !refused; }
    // Whether this frame needs the full player read (scene, event, animation: what Publish uses): while
    // extra players are in play and on the frame after they all left (the last publish). Otherwise only
    // the first Link's position and age are read (all InPlay and Facts need), so solo play stays cheap.
    bool FullRead(bool seats) const { return seats || had_seats_; }
    // After the frame step: whether to publish the Director's targets. While there are extra players, and
    // once more on the frame they turn empty, so the Director gets no targets and deletes their Players.
    bool Publish(bool seats) {
        const bool publish = seats || had_seats_;
        had_seats_ = seats;
        return publish;
    }

private:
    bool had_seats_ = false;
};
// Whether any extra player is asked for (calc thread): Seats() without its list.
bool HasSeats();
// (coop_local_quickswap.h) What extra player `player`'s item button holds (calc thread; none: the game's own value).
std::optional<std::uint32_t> SeatItem(int player);

// hos_coop_wrap; its return value.
int Wrap(std::uint32_t id, int phase, std::uint64_t* x);
// hos_coop_local_ctl (patch 0024, hos_coop_local.h); `controller` before Install.
std::uint64_t PadCtl(int site, std::uint64_t component, std::uint64_t manager, std::uint64_t controller);
// hos_coop_local_turn (patch 0024); nothing before Install.
void PadTurn(std::uint64_t component, float a[2], float b[2]);
// hos_coop_local_hud_fit (patch 0024); nothing before Install.
void HudFit(std::uint64_t canvas, float r0[4], float r1[4]);
// hos_coop_local_view_ratio / _rows / _shift (patch 0026); nothing before Install.
void ViewRatio(std::uint64_t projection, float* ratio);
void ViewRows(std::uint64_t view, float* r0, float* r1, const float* r3, int site);
void ViewShift(float out[2]);
// (moments) The game's Life step (hos_coop_world's LIFE_STEP): `sum` unless it is an extra player's lethal hit.
std::int32_t LifeStep(std::uint64_t component, std::int32_t sum);
// Tests (LICHII_COOP_LOCAL=<slot>): at the first frame in play, local co-op
// starts with the keyboard for player 1 and pad `slot` for player 2.
void AutoStart(int slot);
// Tests: the views split for 2 to 4 players with no second player (LICHII_COOP_LOCAL_VIEWS).
void ForceViews(int players);
// The first Link's place this frame when in play (calc thread).
std::optional<CoopPuppet::Vec3> FirstLink();
// Request a calc-thread physics-body warp (kSetMatrix) for extra local player `player` (1 to 3).
void MoveSeatActor(int player, const std::array<float, 3>& at);

}  // namespace CoopLocalGame
