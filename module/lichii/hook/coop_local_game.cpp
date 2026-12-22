// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op's game side (coop_local_game.h).
#include "coop_local_game.h"
#include "coop_local_hearts_fx.h"
#include "coop_local_life_copy.h"
#include "coop_local_heart_fx.h"
#include "coop_local_heart_credit.h"
#include "coop_local_voice2.h"
#include "coop_local_fairy_aim.h"
#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_pickup.h"   // (rc2hud-9: the pick-up screens in the picker's half)
#include "coop_local_spawn.h"
#include "coop_local_docommand.h"
#include "coop_local_route_game.h"   // (rc2hud-10: the game's prompt and message screens per half)
#include "coop_local_mirror_game.h"   // (rc2hud-10-b: a copy of the shared screens in the other half)
#include "coop_local_ocarina_p2.h"
#include "coop_local_prompts.h"
#include "coop_local_p1map_seen.h"   // (rc2ui-hud2: player 1's minimap screen drawn)
#include "coop_local_p1map_probe.h"   // (rc2-b022: player 1's minimap probe, her left-stick push)
#include "coop_local_p1_dpad.h"   // (rc2hud-1: player 1's hearts screen drawn)
#include "coop_local_guides.h"
#include "coop_local_pointer.h"   // (rc2hud-15: player 1's aim pointer in the middle of his half)
#include "coop_unequip_pad.h"
#include "coop_unequip.h"
#include "coop_local_hotkey_p2.h"
#include "coop_local_edge_rescue.h"
#include "coop_local_input_trace.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include "coop_local_qs_settle.h"   // (rc2-auto-6: no quick swap while the split comes back after a load)
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include "coop_local_place_card.h"   // (rc2-auto-10: player 2's copy of the place-name card)
#include <utility>
#include <vector>

#include "coop_local_ocarina_half.h"   // (rc2-auto-9: an Ocarina player 2 opened stays in her half)
#include "coop_local_drink_half.h"   // (rc2r1-drink, B098: a player's bottle drink keeps the views split)

#include "coop/host/flags.hpp"
#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_callers.h"
#include "coop_local_qs_nopause.h"   // (rc2-qs-nopause; with <array> and <cstring>)
#include "coop_local_qs_padswap.h"   // (rc2r1-quickswap: her carousel reads her pad, the capture bit)
#include "coop_local_hook_aim_game.h"// (B110: Hookshot/Longshot board & GameView)
#include "coop_local_hook_detect.h"  // (B110: module-only DetectorAimHitInfo::detect routing)
#include "coop_local_shot_aim.h"     // (RC3.0.3: module-only P2 Bow/Slingshot ShootableArrow relaunch)
#include "coop_local_minigame.h"     // (P2 single-actor minigame handoff)
#include "coop_local_streaming.h"    // (B120: multi-anchor PVS, AreaCulling guard, floor-loss rescue)
#include "coop_local_tandem.h"       // (tandem co-op horseback riding)
#include "coop_local_armor_sync.h"   // (B091 + live Tunic/Boots/Mask/Link-P2 EquipmentUser sync)
#include "coop_local_audio.h"
#include "coop_local_haptics.h"
#include "coop_local_lockon_aim.h"
#include "coop_pause_tunic.h"        // (kEquipArmorFlag)
#include "coop_character.h"
#include "coop_native_player.h"
#include "coop_player_input.h"
#include "coop_local_qs_shade.h"

namespace CoopLocalGame {

namespace {
// Tests (LICHII_COOP_LOCAL_SPLIT=side|stacked): the split of LICHII_COOP_LOCAL's start and of LICHII_COOP_LOCAL_VIEWS,
// so both layouts can be shown with no menu.
std::optional<CoopLocalLayout::Split> SplitFromEnv() {
    static const std::optional<CoopLocalLayout::Split> split = []() -> std::optional<CoopLocalLayout::Split> {
        const char* e = std::getenv("LICHII_COOP_LOCAL_SPLIT");
        if (e && std::string(e) == "stacked") return CoopLocalLayout::Split::Stacked;
        if (e && std::string(e) == "side") return CoopLocalLayout::Split::Side;
        return std::nullopt;
    }();
    return split;
}
// (rc2-qs-nopause, coop_local_qs_nopause.h; defined further down, by the guest readers)
bool QsNoPauseFlag(const Deps& d);
std::uint64_t QsNoPauseP1(const Deps& d);
void QsNoPauseFacts(const Deps& d, const std::array<bool, 4>& in_use, std::uint64_t p1);
std::optional<CoopPuppet::Call> QsNoPauseCall(CoopPuppet::Guest& guest, bool after_call);
std::string QsNoPauseNote(const CoopLocalQsNoPause::Out& o, int owner);
std::string QsPadSwapStep(const Deps& d, int want, bool live, bool pushed);
inline constexpr int kSpawnRescueCallerOrder = 52;   // just after CoopTestPlace2 (51)
inline constexpr int kLockOnAimCallerOrder = 53;     // RC3.0.3: P2 LockOnWait/Move AimCam routing
inline constexpr int kShotAimCallerOrder = 54;       // RC3.0.3: P2 Bow/Slingshot/Boomerang launch aim redirect
inline constexpr int kHookDetectCallerOrder = 55;    // B110: Adult Saria Hookshot/Longshot detect routing
inline constexpr int kArmorSyncCallerOrder = 56;     // B091 + live Tunic/Boots/Mask/Link-P2 EquipmentUser sync
inline constexpr int kStreamingCallerOrder = 58;     // B120: multi-anchor PVS + AreaCulling separation guard
inline constexpr int kQsNoPauseCallerOrder = 67;   // (any order: it only lets the shortcut's pauses go)
std::atomic<std::uint64_t> g_main_base_cached{0};

Deps::GameNow ReadFirst(const Deps& d);

// Calc-thread physics-body warp for post-spawn stuck/ejection rescue (same kSetMatrix mechanism as CoopTestPlace2).
// Thread-safe: per-seat slots (3P/4P safe) and atomic Players().Of() check on sead::MainThread (never touches extra_[]).
class SpawnRescueMover {
public:
    void Ask(int seat_player, std::uint64_t main_base, std::uint64_t actor, const std::array<float, 3>& at) {
        if (seat_player < 1 || seat_player > CoopLocalInput::kMostExtra || main_base == 0 || actor == 0) return;
        std::lock_guard<std::mutex> lk(mu_);
        wants_[static_cast<std::size_t>(seat_player - 1)] = Req{main_base, actor, at};
    }
    void Follow(std::uint64_t main, const CoopLocalTransition::Move& move) {
        if (!main) return;
        std::lock_guard lock(mu_);
        follow_ = Req{main, move.actors[1 - move.leader], move.destination, move, Now()};
    }
    void CancelFollow() {
        std::lock_guard lock(mu_);
        follow_.reset();
    }
    std::optional<CoopPuppet::Call> Step(CoopPuppet::Guest& guest, bool after_call) {
        if (after_call) return std::nullopt;
        for (int tries = 0; tries <= CoopLocalInput::kMostExtra; tries++) {
            std::optional<Req> req;
            {
                std::lock_guard<std::mutex> lk(mu_);
                if (follow_) req = std::exchange(follow_, std::nullopt);
                else for (auto& slot : wants_) {
                    if (slot.has_value()) {
                        req = std::exchange(slot, std::nullopt);
                        break;
                    }
                }
            }
            if (!req) return std::nullopt;
            Game* g = Installed();
            if (!g) continue;
            if (req->move) {
                // Both Players must still be the same live pair. Re-read the native actor on this
                // thread. Merely being absent from the extra-player list does not identify P1.
                const auto& move = *req->move;
                if (Now() - req->at_ms > 300 || g->Players().Of(move.actors[1]) != 1) continue;
                Deps d;
                d.main_base = [&] { return req->main_base; };
                d.read = [&](std::uint64_t a, void* out, std::size_t n) { return guest.Read(a, out, n); };
                const auto first = ReadFirst(d);
                if (first.loading || first.first_actor != move.actors[0]) continue;
                const auto leader = move.actors[move.leader];
                std::uint32_t live = 0;
                CoopLocalTransition::Vec3 at{};
                if (!guest.Read(leader + CoopPuppet::addr::kActorState, &live, sizeof live) ||
                    live != CoopPuppet::addr::kStatePresent ||
                    !guest.Read(leader + CoopPuppet::addr::kActorPosition, at.data(), sizeof at) ||
                    !(CoopLocalTransition::Distance(move.anchor, at) <= 1.35f)) continue;
            } else if (g->Players().Of(req->actor) == 0) continue;
            std::uint32_t state = 0;
            if (!guest.Read(req->actor + CoopPuppet::addr::kActorState, &state, sizeof state) ||
                state != CoopPuppet::addr::kStatePresent) {
                continue;
            }
            if (!guest.Write(req->actor + CoopPuppet::addr::kActorPosition, req->at.data(), sizeof req->at)) continue;
            CoopPuppet::Call c;
            c.function = req->main_base + CoopPuppet::addr::kSetMatrix;
            c.x[0] = req->actor;
            c.x[1] = 0;
            return c;
        }
        return std::nullopt;
    }

private:
    struct Req {
        std::uint64_t main_base = 0;
        std::uint64_t actor = 0;
        std::array<float, 3> at{};
        std::optional<CoopLocalTransition::Move> move{};
        std::int64_t at_ms = 0;
    };
    static std::int64_t Now() { return CoopLocalVoidOut::NowMs(); }
    std::mutex mu_;
    std::optional<Req> follow_;
    std::array<std::optional<Req>, CoopLocalInput::kMostExtra> wants_{};
};
SpawnRescueMover& TheSpawnRescue() {
    static SpawnRescueMover mover;
    return mover;
}
std::atomic<std::uint32_t> g_np_released[3]{}, g_np_unreadable{0}, g_np_badnotify{0};
CoopLocalQsNoPause::Hazards g_np_hazards;   // (calc thread)
std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}  // namespace

bool Game::Supported() const {
    return deps_.pads && deps_.take && deps_.slots && deps_.read && deps_.wraps && deps_.wraps();
}

std::vector<CoopLocal::Device> Game::Devices() const {
    std::vector<CoopLocal::Device> out;
    out.push_back({kKeyboardSlot, "Keyboard and mouse", true});
    if (deps_.pads)
        for (const Pad& pad : deps_.pads()) out.push_back({pad.slot, pad.name.empty() ? "Controller" : pad.name, false});
    return out;
}

bool Game::ReadPad(int player, std::uint64_t* buttons, std::int32_t stick[4]) const {
    if (player < 1 || player > CoopLocalInput::kMostExtra || !deps_.pad_read) return false;
    const Extra& e = extra_[Index(player)];
    if (!e.wanted || e.lost || e.device < 0 || e.device == kKeyboardSlot) return false;
    if (!deps_.pad_read(e.device, buttons, stick)) return false;
    // (coop_local_ocarina_self.h: a local Saria's Ocarina button, and L / R while her Ocarina is out, are hers alone)
    if (buttons != nullptr) *buttons = CoopLocalOcarinaSelf::The().OnModuleRead(player, *buttons);
    return true;
}

bool Game::InPlay() const { return facts_.game && facts_.position.has_value() && !title_now_.hold && !last_loading_; }

bool Game::StartBlocked() const { return title_now_.hold || last_loading_ || moments_now_.hold; }

std::optional<Pad> Game::FindPad(int slot) const {
    if (!deps_.pads) return std::nullopt;
    for (const Pad& pad : deps_.pads())
        if (pad.slot == slot) return pad;
    return std::nullopt;
}

bool Game::TakePad(int player, int slot, std::uint32_t want_serial, std::uint32_t p1_serial) {
    Extra& e = extra_[Index(player)];
    if (p1_serial != 0) bind_.Seed(p1_serial);
    std::optional<Pad> pad;
    if (want_serial != 0 && deps_.pads) {
        for (const Pad& p : deps_.pads())
            if (p.serial == want_serial) {
                pad = p;
                break;
            }
    }
    if (!pad && want_serial == 0) pad = FindPad(slot);
    if (!pad) {
        Say("player " + std::to_string(player + 1) + ": controller " + std::to_string(slot) + " could not be found");
        return false;
    }
    if ((p1_serial != 0 && pad->serial == p1_serial) || (bind_.Bound() && pad->serial == *bind_.Bound())) {
        Say("player " + std::to_string(player + 1) + ": refused taking player 1's controller (\"" + pad->name + "\")");
        return false;
    }
    if (!deps_.take(pad->slot, pad->serial, NpadFor(player))) {
        Say("player " + std::to_string(player + 1) + ": controller " + std::to_string(pad->slot) + " could not be taken");
        return false;
    }
    e.device = pad->slot;
    e.serial = pad->serial;
    e.pad = pad->name;
    e.lost = false;
    e.known.clear();
    for (const Pad& p : deps_.pads()) e.known.push_back(p.serial);
    Say("player " + std::to_string(player + 1) + " plays with \"" + pad->name + "\" (Npad No." +
        std::to_string(NpadFor(player) + 1) + ")");
    return true;
}

void Game::GivePad(int player) {
    Extra& e = extra_[Index(player)];
    if (e.device >= 0 && e.device != kKeyboardSlot) deps_.take(e.device, e.serial, 0);
    e.device = -1;
    e.serial = 0;
    e.pad.clear();
    e.lost = false;
}

}  // namespace CoopLocalGame
#include "coop_local_navi_hint.h"   // (rc2hud-3: PlayerStatus_00's screen, the Navi call)
#include "coop_local_talk_half.h"   // (rc2r1-textbox: an extra player's own text box in her half, her pad on it)
#include "coop_local_map_marks.h"   // (unified flicker-free P1/P2 minimap)
namespace CoopLocalGame {

bool Game::Add(int player, const CoopLocal::Seat& seat) {
    if (player < 1 || player > CoopLocalInput::kMostExtra || !Supported()) return false;
    if (seat.device == kKeyboardSlot) {
        Say("player " + std::to_string(player + 1) + " needs a controller: the keyboard stays player 1's");
        return false;
    }
    if (!TakePad(player, seat.device, seat.pad_serial, seat.p1_serial)) return false;
    Extra& e = extra_[Index(player)];
    e.wanted = true;
    e.asked = seat.device;
    e.name = seat.name.empty() ? "Player " + std::to_string(player + 1) : seat.name;
    e.color = seat.color;
    return true;
}

std::uint64_t Game::ActorOf(int player) const {
    const std::uint8_t number = LocalNumber(player);
    for (const auto& slot : deps_.slots())
        if (slot.number == number && slot.phase == CoopPuppet::Phase::live) return slot.actor;
    return 0;
}

CoopLocal::Game::Made Game::Added(int player) {
    if (player < 1 || player > CoopLocalInput::kMostExtra || !extra_[Index(player)].wanted) return Made::No;
    const std::uint64_t actor = ActorOf(player);
    players_.Set(player, actor);
    if (actor == 0) return Made::Pending;
    Say("player " + std::to_string(player + 1) + " is the game's own Player at " + std::to_string(actor));
    return Made::Yes;
}

bool Game::Remove(int player) {
    if (player < 1 || player > CoopLocalInput::kMostExtra) return true;
    Extra& e = extra_[Index(player)];
    if (e.wanted) {
        e.wanted = false;
        if (player == 1) retained_life_.Clear();
        GivePad(player);
        players_.Set(player, 0);
    }
    // Gone once the Director has deleted it (its target is no longer planned).
    const std::uint8_t number = LocalNumber(player);
    for (const auto& slot : deps_.slots())
        if (slot.number == number && (slot.phase == CoopPuppet::Phase::creating || slot.phase == CoopPuppet::Phase::live ||
                                      slot.phase == CoopPuppet::Phase::deleting))
            return false;
    return true;
}

void Game::Apply(const CoopLocal::Status& status) {
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        Extra& e = extra_[Index(k)];
        if (k >= status.players || !e.wanted) continue;
        const CoopLocal::Seat& seat = status.seat[static_cast<std::size_t>(k)];
        e.color = seat.color;
        // Only a new pick takes a pad: e.device follows the pad's place, which moves when an earlier pad leaves.
        if (seat.device != e.asked && seat.device != kKeyboardSlot) {
            e.asked = seat.device;
            GivePad(k);
            TakePad(k, seat.device);
        }
    }
    // The views follow the players and the split (step 3a: player 1's view; status.scale is for the views' render size).
    want_.players = status.state == CoopLocal::State::On ? status.players : 0;
    want_.split = status.split;
}

bool Game::HasSeats() const {
    for (const Extra& e : extra_) {
        if (e.wanted) return true;
    }
    return false;
}

std::vector<SeatNow> Game::Seats() const {
    std::vector<SeatNow> out;
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        const Extra& e = extra_[Index(k)];
        if (e.wanted) out.push_back({k, ActorOf(k), e.name, e.color});
    }
    return out;
}

// A seat keeps its pad by the pad's opening (serial), never by its place in SDL's list: the place moves when an
// earlier pad leaves, and a pad that comes back is a new opening at whatever place is free. So: its serial at any
// place = its pad (the place is followed, nothing taken). Its serial gone = lost; then only an opening never seen
// while it had its pad, with the same name and in nobody's Npad, is taken: its own pad back, never a pad that was
// already there (player 1's, which Hookshot keeps in its merged pad).
void Game::Follow(int k, const std::vector<Pad>& pads) {
    Extra& e = extra_[Index(k)];
    if (!e.wanted || e.device < 0 || e.device == kKeyboardSlot) return;
    const std::string who = "player " + std::to_string(k + 1) + "'s controller";
    for (const Pad& pad : pads) {
        if (pad.serial == 0 || pad.serial != e.serial) continue;
        e.device = pad.slot;
        if (!pad.name.empty()) e.pad = pad.name;
        e.lost = false;
        e.known.clear();
        for (const Pad& p : pads) e.known.push_back(p.serial);
        if (pad.npad == NpadFor(k)) {
            e.retake_failed = false;
            return;
        }
        // (Hookshot let it go: take it back, said once while it fails)
        const bool ok = deps_.take(pad.slot, pad.serial, NpadFor(k));
        if (ok) Say(who + " was given back to player 1: taken again");
        else if (!e.retake_failed) Say(who + " could not be taken again; trying each frame");
        e.retake_failed = !ok;
        return;
    }
    if (!e.lost) {
        e.lost = true;
        Say(who + " (\"" + e.pad + "\") is gone: waiting for it to come back");
    }
    for (const Pad& pad : pads) {
        const bool fresh = std::find(e.known.begin(), e.known.end(), pad.serial) == e.known.end();
        // Never steal player 1's currently bound pad on reconnect.
        // Identical pads acquire new opening serials after a double disconnect.
        // Leave the primary's previous slot available while awaiting its first
        // input. The other returning pad can rejoin immediately.
        const bool primary_slot = !bind_.Bound() && last_primary_pad_ &&
            pad.slot == last_primary_pad_->slot && pad.name == last_primary_pad_->name;
        if (pad.serial == 0 || !fresh || pad.npad != 0 || pad.name != e.pad || primary_slot ||
            (bind_.Bound() && pad.serial == *bind_.Bound())) continue;
        if (deps_.take(pad.slot, pad.serial, NpadFor(k))) {
            e.device = pad.slot;
            e.serial = pad.serial;
            e.lost = false;
            e.known.clear();
            for (const Pad& p : pads) e.known.push_back(p.serial);
            e.retake_failed = false;
            Say(who + " came back: taken again");
        } else if (!e.retake_failed) {
            e.retake_failed = true;
            Say(who + " came back but could not be taken; trying each frame");
        }
        return;
    }
}

// (split screen: the HUD fit for player 1, coop_local_hud.h; LICHII_COOP_LOCAL_HUD_FIT=stretch: the old one)
static const CoopLocalHud::FitMode kHudFitMode = CoopLocalHud::FitFrom();
// (hudfit: each HUD screen at its own side of player 1's view, coop_local_hud_anchor.h; LICHII_COOP_LOCAL_HUD_ANCHOR=0:
// the one top box for every screen, as before. Calc thread only: the screens said in the log.)
static const bool kHudAnchor = CoopLocalHudAnchor::AnchorOn();
static std::vector<std::uint64_t> g_hud_anchor_said;
// (rc2-auto-7, bug 7: player 1's side and bottom screens and PlayerStatus_00 at the whole picture's size in player 1's
// half, coop_local_hud_full.h; LICHII_COOP_LOCAL_HUD_FULL=0 / _FULL_SIDES=0 / _FULL_STATUS=0: the old size.)
static const bool kHudFullSides = CoopLocalHudAnchor::SidesOn();
static const bool kHudFullStatus = CoopLocalHudFull::StatusOn();
static CoopLocalHudFull::Show g_hud_full_last = CoopLocalHudFull::Show::old;
static int g_hud_full_said = 0;
static int g_hud_full_wait_said = 0;
static std::vector<std::uint64_t> g_hud_full_sides_said;

void Game::See(const Facts& facts) {
    facts_ = facts;
    // (rc2-qs-nopause: no split step this frame, nothing routed; a drop runs on to its end)
    if (!(deps_.write && (facts.game || moments_sw_.loads)) && CoopLocalQsNoPause::The().Busy()) {
        const int owner = CoopLocalQsNoPause::The().Owner();
        const std::string note = QsNoPauseNote(CoopLocalQsNoPause::The().Frame(CoopLocalQsNoPause::In{}), owner);
        if (!note.empty()) Say(note);
    }
    // (rc2r1-quickswap S1, S2, S3: no split step this frame: controller 0 is player 1's again at once,
    // UIShortCutBGScreen visibility restored, and the view watch free)
    if (!(deps_.write && (facts.game || moments_sw_.loads))) {
        CoopLocalQsPadSwap::The().SetWindow(false);
        CoopLocalQsPadSwap::The().SetWantBgHide(false);
        if (CoopLocalQsPadSwap::The().Swap().Active() || CoopLocalQsPadSwap::The().Bg().HidScreen()) {
            const std::string note = QsPadSwapStep(deps_, -1, false, false);
            if (!note.empty()) Say(note);
        }
    }
    const std::vector<Pad> pads = deps_.pads ? deps_.pads() : std::vector<Pad>{};
    BindFirstPad(pads);
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) Follow(k, pads);
    {
        std::string p1n, p2n;
        for (const Pad& p : pads) {
            if (p.npad == 0 && p1n.empty()) p1n = p.name;
            else if (p.npad == 1 && p2n.empty()) p2n = p.name;
        }
        CoopLocalHaptics::The().SetPadNames(std::move(p1n), std::move(p2n));
    }
    if (deps_.main_base) {
        const std::uint64_t mb = deps_.main_base();
        if (mb != 0) g_main_base_cached.store(mb, std::memory_order_relaxed);
    }
    // Track Npad A-button (bit 0) and ZR-button (bit 9, item use: Farore's Wind / Bottle Catch dialogs) rising edges
    // per seat so Starter attributes item-triggered prompts and interact prompts to the initiating player.
    {
        constexpr std::uint64_t kInteractMask = 1ull | (1ull << 9);
        const bool a0 = (p1_buttons_was_.load(std::memory_order_relaxed) & kInteractMask) != 0;
        if (a0 && !interact_a_was_[0]) pads_.NoteInteract(0);
        interact_a_was_[0] = a0;
        for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
            std::uint64_t b = 0;
            std::int32_t st[4] = {};
            const bool ak = extra_[Index(k)].wanted && ReadPad(k, &b, st) && (b & kInteractMask) != 0;
            if (ak && !interact_a_was_[static_cast<std::size_t>(k)]) pads_.NoteInteract(k);
            interact_a_was_[static_cast<std::size_t>(k)] = ak;
        }
    }
    StepAway();
    StepTitle();   // (rc2-titlehang: before the moments and AddTargets)
    {
        const double now_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
        if (title_now_.passage_began) spawn_trail_.Clear();
        if (facts_.game && facts_.position) {
            const bool grounded_ctx = !CoopLocalTandem::The().P1Mounted() && !cutscene_ && !game_event_ &&
                                      !title_now_.hold && !moments_now_.hold && !last_loading_;
            spawn_trail_.Note(now_s, *facts_.position, last_scene_, grounded_ctx);
        }
        if (CoopLocalSpawn::TheSwitches().safe && HasSeats() && facts_.game && facts_.position && deps_.read) {
            const bool allow_rescue = !cutscene_ && !game_event_ && !title_now_.hold && !moments_now_.hold &&
                                      !moments_now_.whole && !last_loading_ &&
                                      !merge_on_.load(std::memory_order_relaxed) && !CoopLocalQsNoPause::The().Busy();
            const std::uint64_t main_base = deps_.main_base ? deps_.main_base() : 0;
            for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
                const std::uint64_t actor = extra_[Index(k)].wanted ? ActorOf(k) : 0;
                CoopLocalSpawn::Vec3 pos{};
                const bool have_pos = actor != 0 &&
                                      deps_.read(actor + CoopNativePlayer::addr::kActorPosition, pos.data(), sizeof pos);
                std::uint64_t b = 0;
                std::int32_t st[4] = {};
                const bool have_pad = have_pos && ReadPad(k, &b, st);
                const bool idle_stick = have_pad && std::abs(st[0]) < 4000 && std::abs(st[1]) < 4000;
                const bool strong_stick = have_pad && (std::abs(st[0]) > 16000 || std::abs(st[1]) > 16000);
                // Don't rescue while ZL (lock-on/aim), ZR (item aim), or character selector is open.
                const bool aiming = have_pad && ((b & ((1ull << 8) | (1ull << 9))) != 0);
                const bool picking = CoopCharacter::Picking(k);
                const CoopLocalSpawn::StuckGuard::Why why =
                    spawn_guard_[Index(k)].Step(now_s, have_pos ? actor : 0, pos, idle_stick, strong_stick,
                                                allow_rescue && !aiming && !picking);
                if (why != CoopLocalSpawn::StuckGuard::Why::none && main_base != 0) {
                    CoopLocalSpawn::Vec3 dst = CoopLocalTandem::The().HorseBesidePos().value_or(*facts_.position);
                    if (!CoopLocalTandem::The().P1Mounted()) {
                        if (const auto gy = spawn_trail_.LastGroundedY(); gy && dst[1] > *gy + 0.5f) dst[1] = *gy;
                    }
                    TheSpawnRescue().Ask(k, main_base, actor, dst);
                    Say("spawn guard: player " + std::to_string(k + 1) + " rescued onto player 1 (" +
                        (why == CoopLocalSpawn::StuckGuard::Why::ejected ? "vertical ejection" : "wedged") +
                        " after spawn)");
                }
            }
        }
    }
    // (moments: with no Link in play, the title or a load, the views still step, to go whole)
    if (deps_.write && (facts.game || moments_sw_.loads)) {
        CoopLocalView::Want want = want_;
        if (CoopLocalLayout::ValidCount(forced_views_) && forced_views_ >= 2) want.players = forced_views_;
        if (SplitFromEnv()) want.split = *SplitFromEnv();   // (tests: LICHII_COOP_LOCAL_SPLIT=stacked or side)
        // (patch 0026) Menus, the pause screen and cutscenes take the whole picture: no split while one is up.
        const std::uint64_t frame = ++frame_;
        // (coop_local_menu_merge.h: a frozen world, no gameplay view built for a while, is a menu too; the canvas
        // watch alone missed the pause with alternate frames)
        const std::int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now().time_since_epoch()).count();
        const bool canvas_menu = menus_.Open(frame);
        const bool frozen_now = CoopLocalMenuMerge::Frozen(now_ms, last_view_ms_.load(std::memory_order_relaxed), facts.game);
        // (cullfix: a frozen world counts only once it stays frozen, not for the one step at the end of the game's own
        // hitch; coop_local_cullfix.h, LICHII_COOP_LOCAL_FROZEN_HOLD=0 off. Split by alternate frames only)
        const bool frozen = alt_switch_ ? frozen_hold_.Step(frozen_now, now_ms, cullfix_sw_.hold_ms) : frozen_now;
        if (alt_switch_ && frozen_hold_.HeldBlip() && frozen_hold_said_ < 60)
            frozen_hold_said_++, Say("views: the world was frozen for " + std::to_string(frozen_hold_.HeldMs()) +
                                     " ms only (the game's own hitch): kept split");
        // (round M8: plus or minus on any seat while split makes the picture whole at once, before the pause screen
        // freezes the world on player 2's half; player 1's press is noted by MenuMerge on the pad's thread)
        if (press_switch_ && hud_on_.load(std::memory_order_relaxed)) {
            for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
                std::uint64_t b = 0;
                std::int32_t st[4] = {};
                if (!ReadPad(k, &b, st)) b = 0;
                std::uint64_t& was = extra_buttons_was_[Index(k)];
                if (CoopLocalSplit::MenuPressed(b, was)) {
                    press_ms_.store(now_ms, std::memory_order_relaxed);
                    if (press_said_ < 40) press_said_++, Say("views: whole at once: player " + std::to_string(k + 1) + " pressed plus or minus");
                }
                was = b;
            }
        } else {
            for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
                std::uint64_t b = 0;
                std::int32_t st[4] = {};
                extra_buttons_was_[Index(k)] = ReadPad(k, &b, st) ? b : 0;
            }
        }
        if (const int seen = p1_press_seen_.exchange(0, std::memory_order_relaxed); seen > 0 && press_said_ < 40)
            press_said_++, Say("views: whole at once: player 1 pressed plus or minus");
        const std::int64_t press_ms = press_ms_.load(std::memory_order_relaxed);
        // (campause: the press's window ends as soon as the pause it opened is gone, coop_local_press_end.h)
        const bool pressed = press_switch_ && press_end_.Step(CoopLocalSplit::PressWhole(now_ms, press_ms), press_ms, merge_sw_.frozen && frozen);
        if (press_end_.Ended() && !press_end_said_ && press_end_count_ < 20)
            press_end_count_++, Say("views: the pause is gone: split again at once (" + std::to_string(now_ms - press_ms) + " ms after the press)");
        press_end_said_ = press_end_.Ended();
        // (coop_local_quickswap.h: the quick item swap per player. Before the moments: its own switch may keep the
        // views split under it; before the HUD's fit: its canvases go to the opener's half)
        const int qs_players = want.players;
        bool qs_keeps_split = false;
        // (rc2-qs-nopause, coop_local_qs_nopause.h N2: while a carousel of ours is up the world runs, and its own
        // backdrop canvas is not a menu; another keep-whole screen, a pause or a fade, still is)
        CoopLocalQsNoPause::Live& np = CoopLocalQsNoPause::The();
        const std::uint64_t np_other = keep_other_.load(std::memory_order_relaxed);
        const bool canvas_menu_np =
            CoopLocalQsNoPause::MenuNow(canvas_menu, np.CarouselTime(), np_other != 0 && np_other + 2 >= frame + 1);
        {
            CoopLocalQuickSwap::Live::In qi;
            qi.local = facts.game && HasSeats() && qs_players >= 2;
            qi.world_stopped = facts.game && last_view_ms_.load(std::memory_order_relaxed) > 0 &&
                               now_ms - last_view_ms_.load(std::memory_order_relaxed) >= qs_.Switch().open_gap_ms;
            // (N1: the world is not stopped under the carousel any more; the game's own pause flag says it is up)
            const bool np_flag = np.Switch().on && qi.local && QsNoPauseFlag(deps_);
            qi.world_stopped = qi.world_stopped || np_flag;
            // (the carousel's own backdrop canvas, drawn in the last 2 frames: with the gap it says "a carousel is up";
            // the gap alone is also the game's own hitch)
            const std::uint64_t backdrop = qs_backdrop_.load(std::memory_order_relaxed);
            qi.backdrop = backdrop != 0 && backdrop + 2 >= frame + 1;
            qi.menu_up = canvas_menu_np || (merge_sw_.frozen && frozen);
            // (a pause or system menu's backdrop, a fade: not the carousel's own backdrop, which may be set up as it opens)
            const std::uint64_t other = keep_other_.load(std::memory_order_relaxed);
            qi.stop = pressed || cutscene_ || (other != 0 && other + 2 >= frame + 1);
            qi.can_start = hud_on_.load(std::memory_order_relaxed) && !qi.menu_up && !qi.stop && !qi.world_stopped;
            qi.menu_by = pads_.MenuBy();
            qi.frame = frame;
            // (rc2-auto-6, coop_local_qs_settle.h: while the split comes back after a load no L / R reaches the game,
            // and a carousel with no session is player 1's alone. LICHII_COOP_LOCAL_QS_SETTLE=0: off)
            CoopLocalQsSettle::Live& qs_settle = CoopLocalQsSettle::The();
            {
                CoopLocalQsSettle::In si;
                si.local = CoopLocalQsSettle::Runs(qi.local, qs_.Switch());   // (no wait with the quick swap all off)
                si.now_ms = now_ms;
                si.load = moments_now_.whole && CoopLocalQsSettle::LoadLike(moments_now_.why);
                si.why = CoopLocalMoments::Text(moments_now_.why);
                si.other = qi.stop;
                si.screen = other != 0 && other + 2 >= frame + 1;
                si.guard = qs_.Now().guard;
                si.owner_rule = qs_.Switch().owner;
                for (const std::string& note : qs_settle.Step(si).notes) Say(note);   // (its own budget, kMostSaid)
            }
            for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
                CoopLocalQuickSwap::Pad& pad = qi.extra[Index(k)];
                pad.there = ReadPad(k, &pad.buttons, pad.stick);
                pad.buttons = qs_settle.Pad(k, pad.there, pad.buttons);   // (rc2-auto-6 S2: no L / R for her session while it waits)
                qi.in_play[Index(k)] = extra_[Index(k)].wanted && ActorOf(k) != 0;
            }
            const CoopLocalQuickSwap::Live::Out qo = qs_.Step(qi);
            CoopLocalRoute::The().ItemUser(qo.prompt_owner);   // (rc2hud-10: whose item notices they are)
            qs_keeps_split = qo.keeps_split;
            for (const std::string& note : qo.notes)
                if (qs_said_ < 400) qs_said_++, Say(note);
            // (rc2-qs-nopause: the session's window, whose pad the carousel reads, whose Link stands)
            if (np.Switch().on) {
                namespace NP = CoopLocalQsNoPause;
                NP::In ni;
                ni.local = qi.local;
                ni.active = qs_.TheSession().Active();
                ni.owner = qs_.TheSession().Owner();
                ni.shown = qs_.TheSession().Now() == CoopLocalQuickSwap::Phase::open || qs_.TheSession().Closing();
                ni.started = qo.session.started;
                ni.opened = qo.session.opened;
                ni.stop = qi.stop;
                ni.flag = np_flag;
                // (B3: plus / minus on an extra pad, also when the press-whole switch is off; the pad thread notes
                // player 1's and theirs before this)
                for (int k = 1; k <= CoopLocalInput::kMostExtra; k++)
                    if (qi.extra[Index(k)].there && (qi.extra[Index(k)].buttons & NP::kMenu) != 0) np.NotePress(now_ms);
                ni.pause_press = pressed || np.PressedRecently(now_ms);
                // (N6: the opener's Link and both Links' hearts while the session is live)
                const bool np_watch = np.Switch().drop && ni.local && ni.owner >= 0 && (np.Last().live || ni.started);
                const std::uint64_t np_p1 = np_watch || np.Busy() || ni.started ? QsNoPauseP1(deps_) : 0;
                {
                    std::uint64_t opener = 0, other = 0;
                    std::optional<std::int32_t> opener_life, other_life;
                    if (np_watch) {
                        opener = ni.owner == 0 ? np_p1 : ActorOf(ni.owner);
                        other = ni.owner == 0 ? ActorOf(1) : np_p1;
                        if (const auto l = CoopLocalMoments::LifeOf(deps_.read, opener)) opener_life = l->life;
                        if (const auto l = CoopLocalMoments::LifeOf(deps_.read, other)) other_life = l->life;
                    }
                    ni.hazard = g_np_hazards.Step(np_watch, ni.started, opener, opener_life, other_life);
                }
                static int np_said_ = 0;   // (calc thread)
                const bool was = np.WindowOn();
                const int np_owner_was = np.Owner();
                const NP::Out no = np.Frame(ni);
                qs_keeps_split = qs_keeps_split || no.keep_split;
                np.SetUp(no.window && no.drop_seat < 0 && qs_.TheSession().Now() == CoopLocalQuickSwap::Phase::open);
                np.SetMainBase(deps_.main_base ? deps_.main_base() : 0);
                const bool talk_swap =
                    ni.local && talk_half_keeps_ && CoopLocalTalkHalf::The().HoldSeat() >= 1 && !no.window && no.drop_seat < 0;
                if (no.window || no.drop_seat >= 0 || talk_swap) {
                    std::array<bool, 4> in_use{true, false, false, false};
                    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++)
                        in_use[static_cast<std::size_t>(CoopLocalInput::ControllerFor(k))] = extra_[Index(k)].wanted;
                    QsNoPauseFacts(deps_, in_use, np_p1 != 0 ? np_p1 : QsNoPauseP1(deps_));
                }
                if (no.window && !was && no.drop_seat < 0 && np_said_ < 200)
                    np_said_++, Say("quick swap: no pause: window open for player " + std::to_string(ni.owner + 1) +
                                    "'s press" + (no.route_seat >= 1 ? " (their carousel reads their own pad; player 1's pad stays player 1's)" : "") +
                                    (np.P1() == 0 ? " (player 1's Player not found: player 1's Link is not held)" : "") +
                                    (np.Idle() == 0 ? " (no idle controller: only the AI input nodes are held)" : ""));
                if (no.live && ni.opened && np_said_ < 200)
                    np_said_++, Say("quick swap: no pause: player " + std::to_string(ni.owner + 1) +
                                    "'s carousel is up, the world runs on" + (no.hold_seat >= 0 ? ", their Link stands" : ""));
                {
                    const std::string note = QsNoPauseNote(no, np_owner_was >= 0 ? np_owner_was : ni.owner);
                    if (!note.empty() && np_said_ < 200) np_said_++, Say(note);
                }
                {   // (rc2r1-quickswap, coop_local_qs_padswap.h: S1 her carousel reads her pad, S2 no blurred capture,
                    // S3 the view watch waits, S4 the probe)
                    namespace PS = CoopLocalQsPadSwap;
                    PS::Live& ps = PS::The();
                    const int qs_want = PS::Want(ps.Switch(), ni.local, no.route_seat, ni.shown, no.drop_seat >= 0);
                    const int want = qs_want >= 1 ? qs_want
                                                  : (talk_swap && ps.Switch().swap ? CoopLocalTalkHalf::The().HoldSeat() : -1);
                    bool pushed = false;
                    if (want >= 1) {
                        const std::int32_t* st = qi.extra[Index(want)].stick;
                        pushed = std::abs(st[0]) > 16384 || std::abs(st[1]) > 16384;
                    }
                    ps.SetWindow(no.window);
                    // Unified predicate shared with QsNoPauseCall (sead::MainThread): active during a live non-dropped
                    // carousel window with no +/- pause press; zero solo-play reads when !ni.local and idle.
                    const bool keep_world_vis = ni.local && no.window && no.drop_seat < 0 && no.hide_blur && !ni.pause_press;
                    ps.SetWantBgHide(keep_world_vis);
                    if (ni.local || ps.Swap().Active() || ps.Bg().HidScreen()) {
                        const std::string note = QsPadSwapStep(deps_, want, keep_world_vis, pushed);
                        if (!note.empty() && np_said_ < 200) np_said_++, Say(note);
                    }
                    if (qo.session.ended && ps.Switch().bg_off && !ps.Bg().GivenUp() &&
                        ps.Bg().SessionEnded(qo.session.was_open))
                        Say("quick swap: capture bit: two carousels in a row did not open while it was kept clear: "
                            "left to the game for the rest of the run (LICHII_COOP_LOCAL_QS_BGOFF)");
                    static int ps_said = 0;
                    if ((no.ended || no.drop_ended) && ps_said < 200) {
                        const std::string probe = ps.Probe(np_owner_was >= 0 ? np_owner_was : ni.owner);
                        if (!probe.empty()) ps_said++, Say(probe);
                    }
                }
                // (for the round: where each Link is, every 30 calc frames under a carousel (and with _TRACE=1 all
                // through split play), with the time, so a round measures the walker's speed against a walk before)
                static std::uint64_t np_f0 = 0, np_after = 0;
                static int np_pos_said = 0;
                const bool np_tick = frame >= np_f0 + 30;
                const char* tag = no.drop_seat >= 0 ? "drop" : no.window ? "window" : np.Switch().trace && ni.local ? "no window" : nullptr;
                if (no.ended || no.drop_ended) np_after = frame + 60;
                if (no.window && !was) np_after = 0;
                if (np_after != 0 && frame >= np_after && !no.window) tag = "after", np_after = 0;
                if (tag != nullptr && (np_tick || (no.window && !was) || std::strcmp(tag, "after") == 0) &&
                    np_pos_said < (np.Switch().trace ? 6000 : 600)) {
                    const auto where = [&](std::uint64_t actor) {
                        std::array<float, 3> at{};
                        char b[64];
                        if (actor == 0 || !deps_.read || !deps_.read(actor + CoopNativePlayer::addr::kActorPosition, at.data(), sizeof at))
                            return std::string("?");
                        std::snprintf(b, sizeof b, "%.2f %.2f %.2f", at[0], at[1], at[2]);
                        return std::string(b);
                    };
                    np_pos_said++;
                    Say("quick swap: no pause: positions: P1 " + where(np_p1 != 0 ? np_p1 : QsNoPauseP1(deps_)) + ", P2 " +
                        where(ActorOf(1)) + ", at " + std::to_string(now_ms) + " ms (" + tag + ")" +
                        (no.hold_seat >= 0 ? " (held: P" + std::to_string(no.hold_seat + 1) + ")" : "") +
                        (no.route_seat >= 1 ? " (carousel reads P" + std::to_string(no.route_seat + 1) + "'s pad)" : ""));
                    np_f0 = frame;
                }
            }
        }
        StepMoments(want, ((canvas_menu_np || (merge_sw_.frozen && frozen)) && !qs_keeps_split) || pressed);   // (coop_local_moments.h; off: menus and cutscenes only, as before)
        StepMerge(canvas_menu_np, frozen, want.players);
        if (want.players >= 2 && moments_now_.whole) want.players = 1;
        // (p1camlock: a split the renderer did not take back goes whole for a moment, coop_local_p1cam.h Watch)
        if (want.players >= 2 && kick_frames_.load(std::memory_order_relaxed) > 0) {
            kick_frames_.fetch_sub(1, std::memory_order_relaxed);
            want.players = 1;
        }
        views_.Step(want);
        StepViews(want);
        // (the HUD follows player 1's view: its fit for the canvas's thread)
        bool on = false;
        CoopLocalLayout::Rect p1_view{};
        int whole_w = 0, whole_h = 0;
        if (want.players >= 2 && views_.Whole()) {
            const CoopLocalView::Rect w = *views_.Whole();
            const auto v = CoopLocalLayout::Place(want.players, want.split, static_cast<int>(w.W()), static_cast<int>(w.H()));
            if (v.count >= 1) {
                p1_view = v.rect[0], whole_w = static_cast<int>(w.W()), whole_h = static_cast<int>(w.H());
                const CoopLocalSplit::Fit f = CoopLocalHud::P1Fit(v.rect[0], static_cast<int>(w.W()), static_cast<int>(w.H()), kHudFitMode);
                hud_fit_[0] = static_cast<float>(f.sx), hud_fit_[1] = static_cast<float>(f.sy);
                hud_fit_[2] = static_cast<float>(f.tx), hud_fit_[3] = static_cast<float>(f.ty);
                on = true;
            }
        }
        hud_on_ = on;
        // (rc2ui-hud review B1 / S3, coop_local_guides.h) Whose half has a quick swap carousel on screen now (the module's
        // own guide and player 2's minimap stay out of it), and whether the HUD site can hide the game's guide at all.
        {
            static const bool qs_gate = CoopLocalGuides::CarouselGateOn();
            const CoopLocalQuickSwap::Session& qs_s = qs_.TheSession();
            const std::uint64_t qs_bd = qs_backdrop_.load(std::memory_order_relaxed);
            const bool qs_shown = CoopLocalGuides::CarouselShown(qs_s.Now() == CoopLocalQuickSwap::Phase::open,
                                                                 qs_s.Closing() && qs_s.Fits(),
                                                                 qs_s.Now() == CoopLocalQuickSwap::Phase::armed,
                                                                 qs_bd != 0 && qs_bd + 2 >= frame + 1);
            CoopLocalGuides::Carousel().Set(qs_gate && qs_.Local() && qs_shown ? qs_s.Owner() : -1, !qs_.FitsNow());
            CoopLocalGuides::HideWorks().store(hud_stored_switch_ && hud_switch_, std::memory_order_relaxed);
        }
        // (coop_local_quickswap.h) Each player's view as the split places it, also under a whole-picture moment.
        CoopLocalQuickSwap::Views qs_views;
        if (views_.Whole())
            qs_views = CoopLocalQuickSwap::ViewsFor(qs_players, want.split, static_cast<int>(views_.Whole()->W()),
                                                    static_cast<int>(views_.Whole()->H()));
        const bool qs_fits = qs_.FitsNow() && qs_views.count >= 2;   // (a carousel's canvases, whole picture or not)
        // (rc2hud-10, coop_local_route.h) whose prompt and message screens they are this frame
        CoopLocalRouteGame::Step(on, cutscene_, pads_.TalkerNow(), [this](int k) { return extra_[Index(k)].wanted && ActorOf(k) != 0; },
                                 [this](const std::string& line) { Say(line); });
        CoopLocalMirrorGame::Step(on, extra_[Index(1)].wanted && ActorOf(1) != 0, now_ms);   // (rc2hud-10-b: whose half each shared screen is in)
        if (const auto note = qs_.BoxNote(qs_views))   // (F3b: the carousel's box in its opener's view, once per carousel)
            if (qs_said_ < 400) qs_said_++, Say(*note);
        // (round M8) The HUD canvases' stored matrices: fitted while split, the game's own while whole.
        if (hud_stored_switch_) {
            const CoopLocalSplit::Fit f{hud_fit_[0].load(), hud_fit_[1].load(), hud_fit_[2].load(), hud_fit_[3].load()};
            const auto fit_of = [&](std::uint64_t vtable) {
                // (rc2hud-9, coop_local_pickup.h) the game's pick-up window and count rows in the half of the player who
                // picked up, at their own side of it (before the carousel's rule: they are HUD screens, not its parts)
                if (on && whole_w > 0)
                    if (const auto p = CoopLocalPickup::FitNow(vtable, p1_view, qs_views.rect.data(), qs_views.count, whole_w,
                                                               whole_h, kHudFitMode, [this](const std::string& l) { Say(l); }))
                        return *p;
                // (rc2r1-textbox, coop_local_talk_half.h: an extra player's own text box in her half; before the item
                // prompts' rule, which moves unnamed screens after her item press for 120 frames, F6c)
                if (on)
                    if (const auto t = CoopLocalTalkHalf::The().FitFor(vtable, qs_views.rect.data(), qs_views.count, qs_views.whole_w,
                                                                       qs_views.whole_h, kHudFitMode, [this](const std::string& l) { Say(l); }))
                        return *t;
                // (the quick item swap in its opener's half; a player's item prompts in that player's half)
                const std::optional<std::uint64_t> run = CoopLocalPrompts::The().RunStart(vtable, frame);
                // (rc2hud-15, coop_local_pointer.h: the game's aim pointer is player 1's: the middle of his view, first)
                static const bool pointer_on = CoopLocalPointer::On();
                static const bool pointer_full = CoopLocalPointer::FullOn();   // (rc2r1-aim-p1p2, B114: his pointer full size)
                if (const auto pf = CoopLocalPointer::P1Fit(vtable, pointer_on, on, p1_view, whole_w, whole_h, kHudFitMode, pointer_full)) {
                    if (run ? CoopLocalPointer::TheSaid().NewRun(run) : CoopLocalPointer::TheSaid().NewGap(frame)) {
                        char line[300];
                        CoopLocalPointer::Line(line, sizeof line, run ? *run : frame, frame, *pf, whole_w, whole_h, p1_view);
                        Say(line);
                    }
                    return *pf;
                }
                if (const auto q = qs_.FitFor(vtable, qs_views, on, kHudFitMode, kHudAnchor, run)) {
                    // (round 3: which screens are really drawn with a carousel, and which unnamed ones F6b moved)
                    static std::vector<std::uint64_t> said_qs;
                    const bool carousel = qs_fits && CoopLocalQuickSwap::RoleOf(vtable) == CoopLocalQuickSwap::Role::carousel;
                    if (run && said_qs.size() < 48 && std::find(said_qs.begin(), said_qs.end(), vtable) == said_qs.end() &&
                        (carousel || qs_.Fresh(run))) {
                        said_qs.push_back(vtable);
                        char line[200];
                        std::snprintf(line, sizeof line, "%s screen vtable %#llx (drawn since frame %llu, now %llu)",
                                      carousel ? "quick swap: drawn with the carousel:" : "prompt: drawn in its item user's half:",
                                      static_cast<unsigned long long>(vtable), static_cast<unsigned long long>(*run),
                                      static_cast<unsigned long long>(frame));
                        Say(line);
                    }
                    return *q;
                }
                // (rc2hud-16, coop_local_lockon.h) The game's lock-on screen: at its target in his own view.
                if (on && vtable == CoopLocalLockOn::kScreenVtable && whole_w > 0) {
                    static CoopLocalLockOn::Board lockon;   // (calc thread only)
                    CoopLocalLockOn::In li;
                    li.vtable = vtable, li.canvas = hud_canvases_.Fitting(), li.orig = hud_canvases_.FittingOrig();
                    li.p1_view = CoopLocalHudAnchor::BoxOf(p1_view), li.whole_w = whole_w, li.whole_h = whole_h;
                    li.hud = f, li.stretch = CoopLocalSplit::HudFit(p1_view, whole_w, whole_h);
                    if (lockon.Switch().mode == CoopLocalLockOn::Mode::point) {
                        li.pane = CoopLocalLockOn::ReadPane(deps_.read, li.canvas);
                        if (alt_switch_ && li.pane && deps_.main_base)
                            if (const auto eye = CoopLocalLockOn::LayerEye(deps_.read, deps_.main_base())) {
                                std::lock_guard lk(alt_mu_);
                                li.her_camera = CoopLocalCullFix::IsP2(*eye, alt_eye_, alt_eyes_, alt_p1_eye_, alt_p1_eyes_,
                                                                       cullfix_sw_.exact_half);
                            }
                    }
                    if (const auto g = lockon.FitFor(li, [this](const std::string& line) { Say(line); })) return *g;
                }
                if (!on) return CoopLocalSplit::Fit{};   // (the whole picture: the game's own matrices)
                // (rc2ui-hud, coop_local_guides.h: the game's one guide screen while the two players' guides fight)
                if (CoopLocalGuides::TheBoard().HidesGame(vtable)) return CoopLocalGuides::kHidden;
                // (rc2hud-10, coop_local_route.h: a prompt or message screen in the half of the player it is for)
                if (const auto routed = CoopLocalRouteGame::FitFor(vtable, qs_views.rect.data(), qs_views.count, qs_views.whole_w,
                                                                   qs_views.whole_h, kHudFitMode, kHudAnchor,
                                                                   hud_canvases_.Fitting(), deps_.read))   // (rc2hud-10-d: the latch)
                    return *routed;
                if (!kHudAnchor || whole_w <= 0) return f;
                const CoopLocalSplit::Fit g = CoopLocalHudAnchor::P1FitFor(p1_view, whole_w, whole_h, kHudFitMode, vtable, true, false,
                                                                           CoopLocalHudAnchor::P1MapScaleNow());   // (RC3.0.1, B118)
                const CoopLocalHudAnchor::Screen* sc = CoopLocalHudAnchor::ScreenOf(vtable);
                if (g_hud_anchor_said.size() < 64 &&
                    std::find(g_hud_anchor_said.begin(), g_hud_anchor_said.end(), vtable) == g_hud_anchor_said.end()) {
                    g_hud_anchor_said.push_back(vtable);
                    const CoopLocalHudAnchor::Anchor a = CoopLocalHudAnchor::AnchorOf(vtable);
                    char line[220];
                    std::snprintf(line, sizeof line, "HUD: screen vtable %#llx (%s) at the %s %s of player 1's view (fit %.3f,%.3f at %.3f,%.3f)",
                                  static_cast<unsigned long long>(vtable), sc ? sc->layout : "not in the table",
                                  a.v == CoopLocalHudAnchor::V::Top ? "top" : a.v == CoopLocalHudAnchor::V::Bottom ? "bottom" : "middle",
                                  a.h == CoopLocalHudAnchor::H::Left ? "left" : a.h == CoopLocalHudAnchor::H::Right ? "right" : "middle",
                                  g.sx, g.sy, g.tx, g.ty);
                    Say(line);
                }
                return g;
            };
            // (rc2-auto-7) PlayerStatus_00 at full size (coop_local_hud_full.h): drawn from what the game's thread has done
            // (off the window while its left group is on its way or about to go, also while whole; the full-size fit once
            // it was moved), every other screen as fit_of says. What is wanted goes to that thread only AFTER the
            // canvases are written, with the hide it asked for (review 1, B4: it moves the pane only once hidden).
            std::optional<CoopLocalHudFull::Plan> full_plan;
            if (on && hud_switch_ && kHudFullStatus && kHudAnchor && kHudFitMode == CoopLocalHud::FitMode::Keep)
                full_plan = CoopLocalHudFull::StatusPlan(p1_view, whole_w, whole_h);
            const std::uint64_t status_screen =
                kHudFullStatus ? CoopLocalHudFull::ScreenOfCanvas(hud_canvases_.CanvasOf(CoopLocalHudFull::kPlayerStatus)) : 0;
            CoopLocalHudFull::Seen full_seen;
            // (review 2, B6) This present's turn, from what it sees here to what it says after the canvases are written:
            // the game's thread's Mover does not step inside it, nor this inside the Mover's step (coop_local_hud_full.h
            // Turn). The Mover's step not over in a few ms: PlayerStatus_00 off the window for this present, nothing said.
            CoopLocalHudFull::Turn full_turn;
            if (kHudFullStatus) {
                full_turn = CoopLocalHudFull::Turn::Present(CoopLocalHudFull::TheShared());
                if (full_turn.Mine()) {
                    full_seen = CoopLocalHudFull::SeeNow(CoopLocalHudFull::TheShared(), status_screen, full_plan);
                } else {
                    full_seen.show = CoopLocalHudFull::Show::away;
                    if (g_hud_full_wait_said < 8)
                        g_hud_full_wait_said++, Say("HUD full size: the game's thread's step was not over in " +
                                                    std::to_string(CoopLocalHudFull::kPresentWait.count()) +
                                                    " ms: PlayerStatus_00 off the window for this present");
                }
                if (full_seen.show != g_hud_full_last && g_hud_full_said < 40) {
                    g_hud_full_said++;
                    Say(std::string("HUD full size: PlayerStatus_00 drawn ") +
                        (full_seen.show == CoopLocalHudFull::Show::full   ? "at the whole picture's size in player 1's half"
                         : full_seen.show == CoopLocalHudFull::Show::away ? "off the window (its left group on its way)"
                                                                          : "as before"));
                }
                g_hud_full_last = full_seen.show;
            }
            const CoopLocalHudFull::Show full_show = full_seen.show;
            const bool full_away = full_show == CoopLocalHudFull::Show::away;
            std::optional<CoopLocalSplit::Fit> status_fit;   // (the fit PlayerStatus_00's canvas was given this frame)
            const auto fit_full = [&](std::uint64_t vtable) {
                CoopLocalSplit::Fit r;
                if (vtable == CoopLocalHudFull::kPlayerStatus && full_away) r = CoopLocalHudFull::kAway;
                else if (vtable == CoopLocalHudFull::kPlayerStatus && on && full_plan && full_show == CoopLocalHudFull::Show::full)
                    r = full_plan->fit;
                else if (vtable == CoopLocalHudAnchor::kMapMenuScreen && on && CoopLocalMapMarks::P1UnifiedOn()) {
                    // Hide ONLY the live HUD minimap (screen + 0x2350 == 1); Pause World Map (== 0) stays untouched.
                    const std::uint64_t canvas = hud_canvases_.Fitting();
                    std::uint8_t is_mini = 0;
                    if (canvas > CoopLocalSplit::kCanvasScreen &&
                        deps_.read(canvas - CoopLocalSplit::kCanvasScreen + 0x2350ull, &is_mini, 1) && is_mini == 1) {
                        r = CoopLocalHudFull::kAway;
                    } else {
                        r = fit_of(vtable);
                    }
                }
                else r = fit_of(vtable);
                // (player 1's side and bottom screens at the whole picture's size, coop_local_hud_anchor.h FullFor: only
                // where fit_of gave his anchored box, so every rule before it (the quick swap, prompts, guides, the
                // other streams' screens) keeps its own fit)
                if (on && kHudFullSides && kHudAnchor && whole_w > 0) {
                    const CoopLocalSplit::Fit old =
                        CoopLocalHudAnchor::P1FitFor(p1_view, whole_w, whole_h, kHudFitMode, vtable, true, false,
                                                     CoopLocalHudAnchor::P1MapScaleNow());
                    const auto same = [](const CoopLocalSplit::Fit& a, const CoopLocalSplit::Fit& b) {
                        return a.sx == b.sx && a.sy == b.sy && a.tx == b.tx && a.ty == b.ty;
                    };
                    if (same(r, old)) {
                        const CoopLocalSplit::Fit g =
                            CoopLocalHudAnchor::P1FitFor(p1_view, whole_w, whole_h, kHudFitMode, vtable, true, true,
                                                         CoopLocalHudAnchor::P1MapScaleNow());
                        if (!same(g, old)) {
                            if (g_hud_full_sides_said.size() < 32 && std::find(g_hud_full_sides_said.begin(), g_hud_full_sides_said.end(),
                                                                               vtable) == g_hud_full_sides_said.end()) {
                                g_hud_full_sides_said.push_back(vtable);
                                const CoopLocalHudAnchor::Screen* sc = CoopLocalHudAnchor::ScreenOf(vtable);
                                char line[220];
                                std::snprintf(line, sizeof line, "HUD full size: screen vtable %#llx (%s) at the whole picture's size "
                                              "in player 1's half (fit %.3f,%.3f at %.3f,%.3f)", static_cast<unsigned long long>(vtable),
                                              sc ? sc->layout : "not in the table", g.sx, g.sy, g.tx, g.ty);
                                Say(line);
                            }
                            r = g;
                        }
                    }
                }
                if (vtable == CoopLocalHudFull::kPlayerStatus) status_fit = r;
                return r;
            };
            const bool hud_step_on = (on || qs_fits || full_away) && hud_switch_;
            const int wrote = hud_canvases_.Step(hud_step_on, fit_full, frame, deps_.read, deps_.write);
            // (rc2hud-1 glue, review round 1 B2) player 1's module d-pad row on the box PlayerStatus_00 is drawn in now
            // (coop_local_p1_dpad.h TheStatusFit): full size, off the window, or the old box.
            CoopLocalP1Dpad::TheStatusFit().Set(
                full_away ? CoopLocalP1Dpad::StatusFit::away
                : on && full_plan && full_show == CoopLocalHudFull::Show::full ? CoopLocalP1Dpad::StatusFit::full
                                                                                : CoopLocalP1Dpad::StatusFit::old);
            if (kHudFullStatus) {
                // (read back: the canvas holds what it was given (no PlayerStatus_00 noted: nothing drawn). Only then is
                // the plan passed on, and only then does a hide count for a ready Mover; else the last plan stays.)
                const bool held = status_screen == 0 ||
                                  ((!hud_step_on || status_fit) &&
                                   hud_canvases_.Holds(CoopLocalHudFull::kPlayerStatus, hud_step_on ? *status_fit : CoopLocalSplit::Fit{},
                                                       deps_.read));
                // (review 2: said only in this present's own turn. A hide counts when the canvas was GIVEN kAway and
                // holds it; any other present takes the hide back, coop_local_hud_full.h Presented)
                if (full_turn.Mine()) {
                    if (held) CoopLocalHudFull::TheShared().Want(full_plan ? status_screen : 0, full_plan ? full_plan->shift : 0.0f);
                    CoopLocalHudFull::Presented(CoopLocalHudFull::TheShared(), full_seen.ready_ticket,
                                                held && status_screen != 0 && status_fit &&
                                                    CoopLocalHudFull::SameFit(*status_fit, CoopLocalHudFull::kAway));
                }
                full_turn.End();
            }
            CoopLocalP1MapProbe::TheBoard().SetCanvas(CoopLocalP1MapProbe::CanvasOf(hud_canvases_.SeenOf(CoopLocalP1MapProbe::kMapMenuScreen)),
                                                      on && hud_switch_);   // (rc2-b022 probe: his minimap's canvas)
            if (wrote > 0 && hud_wrote_said_ < 30) {
                hud_wrote_said_++;
                const auto c = hud_canvases_.Counts();
                char line[200];
                std::snprintf(line, sizeof line, "HUD: %d canvas%s %s (%zu noted now, %llu noted, %llu dropped since the start)",
                              wrote, wrote == 1 ? "" : "es",
                              on && hud_switch_ ? "fitted into player 1's view" : qs_fits && hud_switch_ ? "placed for the quick item swap" : "back to the whole picture",
                              hud_canvases_.Size(), static_cast<unsigned long long>(c[0]), static_cast<unsigned long long>(c[1]));
                Say(line);
            }
        }
        // (rc2ui-dim, coop_local_qs_shade.h: the carousel's dark backdrop on to the bottom of its opener's half, drawn by
        // the overlay while the world is stopped under it, from the carousel screen's own fit; LICHII_COOP_LOCAL_QS_SHADE=0: not)
        CoopLocalQsShade::Publish(qs_fits ? qs_.FitFor(CoopLocalQsShade::kShortCutScreen, qs_views, on, kHudFitMode, kHudAnchor)
                                          : std::nullopt,
                                  qs_.TheSession().Owner(), qs_views, now_ms,
                                  // (rc2-qs-nopause join: the world is not stopped under a no-pause carousel; its own "up"
                                  // stands in for "no gameplay view for a while", 1 = long ago)
                                  CoopLocalQsNoPause::The().Up() ? 1 : last_view_ms_.load(std::memory_order_relaxed), facts.game);
        qs_.Publish();   // (the input thread may pass the opener's L / R on: this frame's fit is in)
    }
    // A scene change deletes and makes the Players again: the wraps follow the new actor.
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++)
        players_.Set(k, extra_[Index(k)].wanted ? ActorOf(k) : 0);
    if (!std::exchange(voidout_stepped_, false)) VoidOutIdle();   // (rc2-auto-25: no stale arm)
    PlanPads();
}

// Patch 0024 (coop_local_pad.h): where each extra player's Link reads from this frame, said in the log when it changes.
void Game::PlanPads() {
    std::uint64_t manager = 0;
    if (deps_.main_base) deps_.read(deps_.main_base() + CoopLocalInput::addr::kControllerManager, &manager, 8);
    CoopLocalPad::Seats seats{};
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        const Extra& e = extra_[Index(k)];
        // (a player picking their character, coop_character.h, reads the idle controller as a lost pad's Link does)
        seats[Index(k)] = {e.wanted, e.wanted && (e.lost || e.retake_failed || CoopCharacter::Picking(k))};
    }
    // (rc2r1-quickswap S1: the slots as they were before a trade, so each Link's plan stays its own controller)
    const CoopLocalQsPadSwap::Swapper& swap = CoopLocalQsPadSwap::The().Swap();
    const CoopLocalPad::Plan plan = pads_.Step(manager, seats, swap.Active() ? swap.Unswapped(deps_.read) : deps_.read);
    // Opt-in only (default off): MenuMerge + TalkHalf + PauseSaria already route menus/talks without TalkOwner/MenuOwner lockout risk.
    static const bool derive_moments = [] {
        const char* v = std::getenv("LICHII_COOP_LOCAL_PAD_MOMENTS");
        return v != nullptr && std::strcmp(v, "1") == 0;
    }();
    CoopLocalPad::Moments pad_moments{};
    if (deps_.moments) {
        pad_moments = deps_.moments();
    } else if (derive_moments) {
        pad_moments.menu = (moments_now_.why == CoopLocalMoments::Why::menu);
        pad_moments.talk = (moments_now_.why == CoopLocalMoments::Why::event);
    }
    pads_.See(pad_moments);
    if (plan == pads_said_) return;
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        const std::size_t i = Index(k);
        if (plan.route[i] == pads_said_.route[i] && plan.follows_first[i] == pads_said_.follows_first[i]) continue;
        if (!seats[i].wanted) continue;
        char line[200];
        std::snprintf(line, sizeof line, "player %d's Link reads %s (0x%llx)%s", k + 1,
                      plan.follows_first[i] ? "player 1's controller: no controller of its own and no idle one"
                      : plan.idle[i]        ? "the idle controller (its pad is gone: it stands still)"
                                            : "its own controller",
                      static_cast<unsigned long long>(plan.route[i]),
                      pads_.Switch().own_pads ? "" : " [LICHII_COOP_LOCAL_OWN_PADS=0: not used]");
        Say(line);
    }
    pads_said_ = plan;
}

// Player 1 is the keyboard plus the first pad pressed (coop_local_bind.h), while there are extra players.
void Game::BindFirstPad(const std::vector<Pad>& pads) {
    if (!deps_.take || !bind_.On()) return;
    std::vector<CoopLocalBind::PadNow> now;
    for (const Pad& p : pads) {
        std::uint64_t buttons = 0;
        std::int32_t stick[4] = {};
        bool used = false;
        if (deps_.pad_read && deps_.pad_read(p.slot, &buttons, stick)) {
            used = buttons != 0;
            for (const std::int32_t v : stick) used = used || v > 12000 || v < -12000;   // (about a third of the way)
        }
        now.push_back({p.slot, p.serial, p.name, p.npad, used});
    }
    std::vector<CoopLocalBind::Take> takes;
    if (HasSeats()) {
        std::vector<std::uint32_t> seats;
        std::vector<std::string> waiting;
        for (const Extra& e : extra_) {
            if (!e.wanted) continue;
            if (e.lost) waiting.push_back(e.pad);
            else if (e.serial) seats.push_back(e.serial);
        }
        if (!deps_.pad_read) return;   // (no reads: player 1 keeps every free pad)
        const auto was = bind_.Bound();
        takes = bind_.Step(now, seats, waiting);
        if (bind_.LostSince()) Say("player 1's controller is gone: the next controller pressed is player 1's");
        if (bind_.Bound() && bind_.Bound() != was)
            for (const auto& p : now)
                if (p.serial == *bind_.Bound()) Say("player 1 plays with \"" + p.name + "\" and the keyboard");
        if (bind_.Bound()) {
            for (const Pad& p : pads) {
                if (p.serial == *bind_.Bound() && (!last_primary_pad_ || last_primary_pad_->serial != p.serial ||
                                                   last_primary_pad_->slot != p.slot)) last_primary_pad_ = p;
            }
        }
        bound_any_ = true;
    } else if (bound_any_) {
        last_primary_pad_.reset();
        takes = bind_.Release(now);
        bound_any_ = false;
    }
    for (const CoopLocalBind::Take& t : takes) {
        const bool ok = deps_.take(t.slot, t.serial, t.npad);
        bind_.Took(t, ok);
        if (t.npad == CoopLocalBind::kParked && !ok)
            Say("this Hookshot cannot park a controller (patch 0025): one extra controller goes to Npad No.4 instead");
        else if (ok && t.npad != 0)
            Say("controller " + std::to_string(t.slot) + " does nothing while player 1 has a controller");
    }
}

// A lost pad's Link hides after 30 s; a cutscene hides it at once; both come back beside player 1 (coop_local_away.h).
void Game::StepAway() {
    std::uint64_t events = 0, event = 0;
    bool cutscene = false;
    if (deps_.main_base && deps_.read(deps_.main_base() + 0x4e94840, &events, 8) && events)   // (Longshot oot_fov.c)
        cutscene = deps_.read(events + 104, &event, 8) && event != 0;
    // (rc2r1-drink, coop_local_drink_half.h, B098) A player's bottle drink is not an event for the split: while it keeps
    // (its ZR's wait, the drink, the AFTER frames) cutscene_ is false (the moments: no whole picture; the Ocarina and
    // text-box keepers, the routes, the quick swap: no event), and the event hides no extra player (CoopLocalAway).
    // The Starter still sees the game's own flag. LICHII_COOP_LOCAL_DRINK_HALF=0: never kept, cutscene_ as before.
    bool drink_keeps = false;
    {
        static_assert(CoopLocalDrinkHalf::kSeats == CoopLocalInput::kMostExtra + 1);
        CoopLocalDrinkHalf::In dh;
        dh.split = facts_.game && HasSeats(), dh.event = cutscene;
        const CoopLocalDrinkHalf::Commands& cmds = CoopLocalDrinkHalf::TheCommands();
        dh.in_play[0] = facts_.game;
        dh.buttons[0] = p1_buttons_was_.load(std::memory_order_relaxed);
        dh.anim[0] = cmds.anim[0];
        dh.place[0] = facts_.position;
        for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
            const std::uint64_t actor = extra_[Index(k)].wanted ? ActorOf(k) : 0;
            dh.in_play[static_cast<std::size_t>(k)] = actor != 0;
            if (actor == 0) continue;
            std::uint64_t b = 0;
            std::int32_t st[4] = {};
            if (ReadPad(k, &b, st)) dh.buttons[static_cast<std::size_t>(k)] = b;
            dh.anim[static_cast<std::size_t>(k)] = cmds.anim[static_cast<std::size_t>(k)];
            CoopLocalDrinkHalf::Place at{};
            if (deps_.read && deps_.read(actor + CoopNativePlayer::addr::kActorPosition, at.data(), sizeof at))
                dh.place[static_cast<std::size_t>(k)] = at;
        }
        static int dh_said = 0;
        const CoopLocalDrinkHalf::Out dho = CoopLocalDrinkHalf::The().Step(dh);
        for (const std::string& note : dho.notes)
            if (dh_said < 200) dh_said++, Say(note);
        drink_keeps = dho.keep;
    }
    const bool game_event = cutscene;   // (the game's own flag, for the Starter)
    game_event_ = game_event;
    if (!game_event) item_intro_ = false;
    if (drink_keeps) cutscene = false;
    cutscene_ = cutscene;
    // (moments) An event an extra player started (its talk, sign, chest) does not hide that player.
    starter_.Step(game_event, [this, cutscene] {
        const int talker = pads_.TalkerNow();
        if (!cutscene || !HasSeats()) return talker;
        auto request = CoopLocalTransition::Requests().Take(CoopLocalVoidOut::NowMs());
        if (CoopLocalTransition::Door(request.name) || CoopLocalTransition::Recovery(request.name))
            retained_life_.Transfer(true);
        // A first-ever recovery heart opens a tutorial. Recreating P2 there
        // loses both the pending pickup and the independent second life.
        item_intro_ = CoopLocalItemEvent::RetainsPlayers(request.name);
        if (item_intro_) Say("item tutorial: both players stay present for the whole-screen event");
        const bool sampled = request.name == "Dm_SY_Get" && request.heart.seat >= 0;
        const int collector = sampled ? request.heart.seat :
                              item_intro_ ? CoopLocalPickup::Tutorial().Collector(request.at) : -1;
        if (first_heart_.Active()) Say("recovery tutorial: canceled by new event");
        first_heart_ = {};
        if (request.name == "Dm_SY_Get" && collector >= 0) {
            first_heart_.Begin(collector, sampled ? request.heart.hearts :
                               CoopLocalPickup::Tutorial().Hearts(request.at, collector));
            if (first_heart_.Active())
                Say("recovery tutorial: isolated contact for player " + std::to_string(collector + 1));
        }
        if (!CoopLocalTransition::Enabled()) return talker;
        if (request.name == CoopLocalTransition::kEyeSwitch) {
            const auto shot = CoopLocalShotAim::TheRunner().RecentP2Seed(CoopLocalHookAim::NowMs());
            if (shot && shot->actor == ActorOf(1) &&
                CoopLocalTransition::HitEye(request, last_scene_, shot->at_ms, shot->eye, shot->target, shot->feet))
                request.eye_shooter = shot->actor;
        }
        const int leader = transition_.Begin(request, talker, collector);
        if (transition_.KeepCutawayPair()) Say("transition: keeping both players in place for " + request.name);
        else if (transition_.Active()) spawn_trail_.Clear(); // no landing points from the wrong side of a door
        return leader;
    });
    // (rc2r1-textbox, coop_local_talk_half.h) Step TalkHalf BEFORE CoopLocalAway so P1's sign/NPC dialog keeps
    // split-screen active and never hides/deletes P2; StepMoments reuses talk_half_keeps_.
    {
        CoopLocalTalkHalf::In th;
        th.split = facts_.game && HasSeats();
        th.event = cutscene;
        th.starter = starter_.Who();
        th.frame = frame_.load(std::memory_order_relaxed);
        for (int k = 1; k <= CoopLocalInput::kMostExtra && k < CoopLocalTalkHalf::kSeats; k++)
            th.in_play[static_cast<std::size_t>(k)] = extra_[Index(k)].wanted && !extra_[Index(k)].lost && ActorOf(k) != 0;
        const auto& drinks = CoopLocalDrinkHalf::The();
        const int seat = drink_keeps && drinks.Now() != CoopLocalDrinkHalf::Phase::wait ? drinks.Seat() : -1;
        std::string_view command;
        if (seat > 0 && seat < CoopLocalDrinkHalf::kSeats)
            command = CoopLocalDrinkHalf::TheCommands().anim[static_cast<std::size_t>(seat)];
        CoopLocalTalkHalf::The().BottleQuestion(th, seat, command);
        talk_half_keeps_ = CoopLocalTalkHalf::The().Step(th, deps_.read, [this](const std::string& l) { Say(l); });
    }
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        Extra& e = extra_[Index(k)];
        CoopLocalAway::Out& out = away_now_[Index(k)];
        if (!e.wanted) {
            away_[Index(k)].Reset();
            out = {};
            continue;
        }
        const CoopLocalAway::Out was = out;
        // (coop_local_leave.h, B080) a scene change under way: a seat its event hid stays hidden until the load is over
        // (the moments step after this: their answer of the frame before)
        const bool keep_pair = k == 1 && (transition_.KeepShutterPair() || transition_.KeepCutawayPair());
        out = away_[Index(k)].Step(now, {e.lost || e.retake_failed,
                                         CoopLocalLeave::HidesSeat(cutscene && !item_intro_ && !keep_pair &&
                                                                       !talk_half_keeps_ && starter_.Hides(k), moments_now_.leave_hide,
                                                                   was.hidden && was.why == CoopLocalAway::Why::cutscene)});
        if (out.hidden && !was.hidden) {
            // The cutscene controller itself removes this actor, including for
            // unlabelled room reveals following a conversation. A title or
            // unrelated file load still clears this same-scene reservation.
            if (k == 1 && out.why == CoopLocalAway::Why::cutscene)
                retained_life_.Transfer();
            Say("player " + std::to_string(k + 1) + " hides beside player 1 (" +
                (out.why == CoopLocalAway::Why::lost_pad ? "controller gone for 30 s" : "a cutscene") + ")");
        }
        if (out.arrive) Say("player " + std::to_string(k + 1) + " comes back beside player 1");
    }
}

std::uint64_t Game::PadCtl(int site, std::uint64_t component, std::uint64_t manager, std::uint64_t controller) const {
    if (site >= 0 && site < CoopLocalPad::kSites && !(pad_sites_seen_.fetch_or(1u << site) & (1u << site)))
        Say("patch 0024: pad read site " + std::to_string(site) + " reached");
    std::uint64_t chosen =
        pads_.Choose(static_cast<CoopLocalPad::Site>(site), component, manager, controller, players_, deps_.read);
    // (rc2hud-3, coop_local_navi_hint.h) Navi's call is player 1's: an extra player's d-pad right alone never reaches
    // the menus' read (LICHII_COOP_LOCAL_NAVI_CALL_P2=game: it does, as before).
    if (site == static_cast<int>(CoopLocalPad::Site::Menu) && chosen != controller) {
        const int by = pads_.MenuBy();
        std::uint64_t b = 0;
        std::int32_t st[4] = {};
        const auto npad = by >= 1 && ReadPad(by, &b, st) ? std::optional<std::uint64_t>(b) : std::nullopt;
        if (CoopLocalNaviHint::KeepFromMenu(CoopLocalNaviHint::TheSwitches().call, site, chosen, controller, pads_.MenuOwner(),
                                            pads_.TalkOwner(), by, npad)) {
            static std::atomic<int> said{0};
            if (said.fetch_add(1, std::memory_order_relaxed) < 8)
                Say("Navi call: player " + std::to_string(by + 1) + "'s d-pad right kept from the game's menus' read (Navi is "
                    "player 1's; her fairy has no advice; LICHII_COOP_LOCAL_NAVI_CALL_P2=game: passed)");
            chosen = controller;
        }
    }
    // (rc2r1-quickswap S1) Controller 0 and her controller are traded while her carousel is shown: resolve the final
    // controller BEFORE any bit-stripping guards touch guest memory, so every Site 0 strip matches its Site 1 restore.
    if (const CoopLocalQsPadSwap::Swapper& swap = CoopLocalQsPadSwap::The().Swap();
        swap.Active() && component != 0 && deps_.read && CoopLocalPad::IsLink(static_cast<CoopLocalPad::Site>(site))) {
        std::uint64_t actor = 0;
        if (deps_.read(component + CoopLocalPad::addr::kComponentActor, &actor, 8) && actor != 0) {
            const int k = players_.Of(actor);
            const int seat = k != 0 ? k : actor == CoopLocalQsNoPause::The().P1() ? 0 : -1;
            if (const auto c = swap.ForLinkSite(seat)) chosen = *c;
        }
    }
    // (rc2-qs-nopause N5) The opener's Link stands while its carousel is up and the world runs:
    // At Site 1 (LinkSticks), ALWAYS run the restore paths first so a transition frame between Site 0 and Site 1
    // never skips restoring stripped bits; at Site 0 (LinkButtons), return idle before stripping anything.
    const bool is_link_sticks = (site == static_cast<int>(CoopLocalPad::Site::LinkSticks));
    if (is_link_sticks && deps_.read && deps_.write) {
        // Strict LIFO restore: clear rescued edges before strippers put stripped bits back.
        CoopLocalEdgeRescue::OnLinkSite(site, component, chosen, controller, players_, deps_.read, deps_.write,
                                        [this](const std::string& line) { Say(line); });
        CoopLocalFairyAim::GuardLink(site, component, chosen, controller, players_, deps_.read, deps_.write,
                                     [this](const std::string& line) { Say(line); });
        CoopLocalHotkeyP2::OnLinkSite(site, component, chosen, controller, players_, deps_.read, deps_.write);
        CoopUnequipPad::OnLinkSite(site, component, chosen, controller, players_, deps_.read, deps_.write);
    }
    const int qs_hold = CoopLocalQsNoPause::The().HoldSeat();
    const int talk_hold = CoopLocalTalkHalf::The().HoldSeat();
    if (const int hold = qs_hold >= 0 ? qs_hold : talk_hold;
        hold >= 0 && component != 0 && deps_.read && CoopLocalPad::IsLink(static_cast<CoopLocalPad::Site>(site))) {
        std::uint64_t actor = 0;
        int seat = -1;
        if (deps_.read(component + CoopLocalPad::addr::kComponentActor, &actor, 8) && actor != 0) {
            const int k = players_.Of(actor);
            seat = k != 0 ? k : actor == CoopLocalQsNoPause::The().P1() ? 0 : -1;
        }
        if (const auto idle = CoopLocalQsNoPause::ForLinkSite(seat, hold, CoopLocalQsNoPause::The().Idle())) {
            if (!is_link_sticks) CoopLocalEdgeRescue::The().NotifySkipped(seat);
            CoopLocalQsNoPause::The().HeldReads().fetch_add(1, std::memory_order_relaxed);
            return *idle;
        }
    }
    if (!is_link_sticks && deps_.read && deps_.write) {
        CoopLocalFairyAim::GuardLink(site, component, chosen, controller, players_, deps_.read, deps_.write,
                                     [this](const std::string& line) { Say(line); });
        CoopLocalHotkeyP2::OnLinkSite(site, component, chosen, controller, players_, deps_.read, deps_.write);
        CoopUnequipPad::OnLinkSite(site, component, chosen, controller, players_, deps_.read, deps_.write);
        // After strippers: intentionally stripped bits stay 0; any dropped rising/falling edge on held bits is rescued.
        CoopLocalEdgeRescue::OnLinkSite(site, component, chosen, controller, players_, deps_.read, deps_.write,
                                        [this](const std::string& line) { Say(line); });
    }
    if (site == static_cast<int>(CoopLocalPad::Site::LinkButtons) && component != 0 && deps_.read &&
        CoopLocalInputTrace::Enabled()) {
        std::uint64_t actor = 0;
        if (deps_.read(component + CoopLocalPad::addr::kComponentActor, &actor, 8) && actor != 0) {
            const int k = players_.Of(actor);
            const int seat = k == 1 ? 1 : (k == 0 ? 0 : -1);
            if (seat >= 0)
                CoopLocalInputTrace::The().NoteSite0(seat, chosen, frame_.load(std::memory_order_relaxed), deps_.read);
        }
    }
    return chosen;
}

void Game::AddTargets(CoopPuppet::Input& input) const {
    if (!facts_.position) return;
    if (title_now_.hold) return;   // (rc2-titlehang: player 1's own Player missing or settling; coop_local_title.h)
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        const Extra& e = extra_[Index(k)];
        if (!e.wanted || away_now_[Index(k)].hidden) continue;   // (hidden: the Director deletes it; made again later)
        // (moments: down and respawning, or held until player 1 stands in a new scene)
        if (respawn_now_[Index(k)].hidden || moments_now_.hold) continue;
        if (voidout_now_[Index(k)].hidden) continue;   // a refused void-out while the old actor is removed
        CoopPuppet::Target t;
        t.number = LocalNumber(k);
        t.actor = CoopNativePlayer::ActorFor(facts_.adult);
        // Only where it is made: after that the game's player code moves it.
        // Safe spawn (default): Tier 1 proven grounded breadcrumb directly behind P1 -> Tier 2 P1's exact position.
        // Off-switch: LICHII_COOP_LOCAL_SPAWN_SAFE=0 restores legacy side offset.
        const std::int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now().time_since_epoch()).count();
        const auto fresh_yaw = CoopLocalSpawn::FreshYaw(CoopLocalSpawn::TheYaw().Get(),
                                                        last_view_ms_.load(std::memory_order_relaxed), now_ms);
        if (const auto horse_beside = CoopLocalTandem::The().HorseBesidePos()) {
            // P1 is mounted on Epona (elevated ~1.75 m on saddle): place P2 firmly on the ground beside Epona so she
            // never spawns in mid-air or leaves the Farore's Wind arrival orb floating in the sky.
            // If P1 is mid-vault (HorseRideOn before reaching full saddle height), guard against going below last ground.
            t.position = *horse_beside;
            if (const auto gp = spawn_trail_.LastGroundedPos()) {
                const float dx = t.position[0] - (*gp)[0];
                const float dz = t.position[2] - (*gp)[2];
                if (dx * dx + dz * dz <= 36.0f && t.position[1] < (*gp)[1] - 0.35f) {
                    t.position[1] = (*gp)[1] + 0.05f;
                }
            }
        } else {
            t.position = CoopLocalSpawn::PlaceSafe(k, *facts_.position, kBeside[Index(k)], spawn_trail_,
                                                   CoopLocalSpawn::BackFromQuat(facts_.rotation), fresh_yaw);
            if (const auto gy = spawn_trail_.LastGroundedY(); gy && t.position[1] > *gy + 0.5f) {
                t.position[1] = *gy;
            }
        }
        if (const auto at = fall_return_.SpawnAt(); k == 1 && at) t.position = *at;
        if (const auto rows = CoopLocalCam2Start::SpawnRows(facts_.rotation)) t.rotation = *rows;
        t.color = e.color ? e.color : coop::protocol::slot_color(t.number);
        t.why = "local player";
        input.targets.push_back(std::move(t));
    }
}

std::uint64_t Game::ReadingActor(std::uint64_t node) const {
    // An AI node's Player: [[[node+8]+8]+0x1f0] (the node in the caller's x19).
    namespace a = CoopPlayerInput::addr;
    std::uint64_t owner = 0, holder = 0, actor = 0;
    if (deps_.read(node + a::kNodeOwner, &owner, 8) && owner && deps_.read(owner + a::kOwnerHolder, &holder, 8) &&
        holder && deps_.read(holder + a::kHolderActor, &actor, 8))
        return actor;
    return 0;
}

bool Game::HasController(std::uint64_t manager, std::uint32_t index) const {
    std::uint64_t controller = 0;
    return manager != 0 && deps_.read(manager + CoopLocalInput::ControllerSlot(index), &controller, 8) &&
           controller != 0;
}

void Game::SayNoController(int player) const {
    if (!no_controller_said_[Index(player)].exchange(true))
        Say("player " + std::to_string(player + 1) + ": the game has no controller " +
            std::to_string(CoopLocalInput::ControllerFor(player)) + ", so that Link gets no input");
}

namespace {
// LICHII_COOP_DEBUG_LOCAL=1 (research): what the input wraps see, a line every 600 button reads.
struct WrapStats {
    std::atomic<std::uint64_t> reads[2]{}, gets[2]{}, redirected{}, off_asks{}, last_actor{}, last_node{};
    std::atomic<std::uint32_t> since{};
    std::atomic<std::uint64_t> node_calls[3]{}, node_extra[2]{}, rewritten[2]{}, last_node_actor{};
    std::atomic<std::uint32_t> node_since{};
};
WrapStats g_wrap_stats;
bool DebugLocal() {
    static const bool on = [] { const char* e = std::getenv("LICHII_COOP_DEBUG_LOCAL"); return e && *e == '1'; }();
    return on;
}
// (rc2-qs-nopause, coop_local_qs_nopause.h N4 / N5) After one of wraps 20 / 21 ran: a player 2 carousel's graph node
// (SeqQueryControllerGetMask) gets her controller's words, the opener's Link's input nodes get zeros. True when the
// node was taken care of here.
bool QsNoPauseNode(const Deps& d, std::uint32_t id, std::uint64_t n, std::uint32_t index, std::uint64_t actor, int player) {
    namespace NP = CoopLocalQsNoPause;
    namespace PS = CoopLocalQsPadSwap;
    namespace a = CoopLocalInput::addr;
    NP::Live& np = NP::The();
    const int route = np.RouteSeat();
    const int hold = np.HoldSeat() >= 0 ? np.HoldSeat() : CoopLocalTalkHalf::The().HoldSeat();
    if ((route < 1 && hold < 0) || !d.read || !d.write || !d.main_base) return false;
    const std::uint64_t base = d.main_base();
    const bool is_p1 = actor != 0 && actor == np.P1();
    std::uint64_t vt = 0;
    const bool seq = id == CoopLocalInput::kWrapNodeIndexed && d.read(n, &vt, 8) && vt == base + NP::addr::kSeqGetMaskVtable;
    // (rc2r1-quickswap S1) While controller 0 and hers are traded the carousel's nodes read her pad by themselves (no
    // routing); N5 still holds the opener's Link (review B-1: HER Link's nodes read controller 0, her pad now, and get
    // the zeros below); a node of player 1's Link that read controller 0 gets his own controller's words instead.
    const PS::Swapper& swap = PS::The().Swap();
    const bool traded = swap.Active();
    const PS::TradedNode t = traded ? PS::ForTradedNode(id, seq, index, player, is_p1, hold) : PS::TradedNode::leave;
    if (traded && t == PS::TradedNode::leave) return false;
    if (traded && t == PS::TradedNode::his_words) {
        const std::uint64_t mine = swap.P1Controller(), hers = swap.SeatController();
        if (mine == 0 || hers == 0) return false;
        std::uint32_t w[6] = {};
        std::uint64_t q[2] = {};
        const std::uint64_t o = n + a::kNodeOut;
        if (id == CoopLocalInput::kWrapNodeIndexed) {
            // (only when the node read her controller: its held word and +0x114 are hers)
            if (!d.read(o, &w[0], 4) || !d.read(o + 4, &w[1], 4) || !d.read(hers + a::kCtlHeld, &w[2], 4) ||
                !d.read(hers + a::kCtl114, &w[3], 4) || w[0] != w[2] || w[1] != w[3])
                return false;
            std::uint32_t held = 0, w114 = 0, wc = 0, w10 = 0;
            d.read(mine + a::kCtlHeld, &held, 4), d.read(mine + a::kCtl114, &w114, 4);
            d.read(mine + a::kCtlC, &wc, 4), d.read(mine + a::kCtl10, &w10, 4);
            const std::uint32_t both = w10 | held;
            d.write(o + 0x0, &held, 4), d.write(o + 0x4, &w114, 4), d.write(o + 0x8, &wc, 4), d.write(o + 0xc, &w10, 4);
            d.write(o + 0x10, &both, 4);
        } else {
            if (!d.read(o, &q[0], 8) || !d.read(hers + a::kCtlStickA, &q[1], 8) || q[0] != q[1] ||
                !d.read(o + 0x14, &w[0], 4) || !d.read(hers + a::kCtlHeld, &w[1], 4) || w[0] != w[1])
                return false;
            std::uint64_t sa = 0, sb = 0;
            std::uint32_t w114 = 0, held = 0;
            d.read(mine + a::kCtlStickA, &sa, 8), d.read(mine + a::kCtlStickB, &sb, 8);
            d.read(mine + a::kCtl114, &w114, 4), d.read(mine + a::kCtlHeld, &held, 4);
            d.write(o + 0x0, &sa, 8), d.write(o + 0x8, &sb, 8), d.write(o + 0x10, &w114, 4), d.write(o + 0x14, &held, 4);
        }
        return true;
    }
    // (traded: TradedNode::zero, the opener's Link, i.e. hers under her carousel; the routing stays off)
    const NP::NodeDo what = traded ? NP::NodeDo::zero : NP::ForNode(id, seq, index, player, is_p1, route, hold);
    if (what == NP::NodeDo::leave) return false;
    std::uint64_t manager = 0, ctl0 = 0;
    // (read RAW, never UnswappedRead: the controller the node read; under the trade that is hers)
    if (!d.read(base + a::kControllerManager, &manager, 8) || manager == 0 ||
        !d.read(manager + CoopLocalInput::ControllerSlot(0), &ctl0, 8) || ctl0 == 0)
        return false;
    const auto u32 = [&](std::uint64_t at) {
        std::uint32_t v = 0;
        d.read(at, &v, 4);
        return v;
    };
    const auto u64 = [&](std::uint64_t at) {
        std::uint64_t v = 0;
        d.read(at, &v, 8);
        return v;
    };
    const auto put32 = [&](std::uint64_t at, std::uint32_t v) { d.write(at, &v, 4); };
    const auto put64 = [&](std::uint64_t at, std::uint64_t v) { d.write(at, &v, 8); };
    const std::uint64_t out = n + a::kNodeOut;
    // (only when the node took its read: its fields hold controller 0's words; an input-off path leaves them)
    if (id == CoopLocalInput::kWrapNodeIndexed) {
        if (u32(out + 0x0) != u32(ctl0 + a::kCtlHeld) || u32(out + 0x4) != u32(ctl0 + a::kCtl114)) return false;
    } else if (u64(out + 0x0) != u64(ctl0 + a::kCtlStickA) || u32(out + 0x14) != u32(ctl0 + a::kCtlHeld)) {
        return false;
    }
    if (what == NP::NodeDo::zero) {   // (the opener's Link: nothing pressed, sticks at rest)
        if (id == CoopLocalInput::kWrapNodeIndexed) {
            for (const std::uint64_t f : {0x0ull, 0x4ull, 0x8ull, 0xcull, 0x10ull}) put32(out + f, 0);
        } else {
            put64(out + 0x0, 0), put64(out + 0x8, 0), put32(out + 0x10, 0), put32(out + 0x14, 0);
        }
        np.Zeroed().fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    // (the carousel's graph: player k's words, as the node itself would have read them from her controller)
    std::uint64_t ctlk = 0;
    if (!d.read(manager + CoopLocalInput::ControllerSlot(CoopLocalInput::ControllerFor(route)), &ctlk, 8) || ctlk == 0)
        return false;
    const std::uint32_t held = u32(ctlk + a::kCtlHeld), w10 = u32(ctlk + a::kCtl10);
    put32(out + 0x0, held);
    put32(out + 0x4, u32(ctlk + a::kCtl114));
    put32(out + 0x8, u32(ctlk + a::kCtlC));
    put32(out + 0xc, w10);
    put32(out + 0x10, w10 | held);
    np.Routed().fetch_add(1, std::memory_order_relaxed);
    return true;
}
}  // namespace

int Game::NodeWrap(std::uint32_t id, int phase, std::uint64_t* x) const {
    namespace a = CoopLocalInput::addr;
    thread_local std::uint64_t node = 0;
    thread_local std::uint32_t index = 0;
    if (phase == 0) {
        node = x[0];
        index = 0;
        if (id == CoopLocalInput::kWrapNodeIndexed) {
            std::uint64_t port = 0;
            if (deps_.read(node + a::kNodeIndexPort, &port, 8) && (port & ~3ull) != 0) {
                deps_.read(port & ~3ull, &index, 4);
            }
        }
        return 0;
    }
    const std::uint64_t n = std::exchange(node, 0);
    if (n == 0 || !players_.Any() || !deps_.main_base) return 0;
    if (DebugLocal()) {
        // (research) where the node keeps its actor: a search of its pointers, 3 deep, for any extra player's actor
        static std::atomic<int> searches{0};
        static std::atomic<std::uint32_t> tick{0};
        const std::uint64_t want = players_.ActorOf(1);
        if (want != 0 && searches.load() < 6 && (++tick % 97) == 0) {
            const auto ptr = [&](std::uint64_t at, std::uint64_t& v) {
                return deps_.read(at, &v, 8) && (v & ~3ull) >= 0x1000000000ull && (v & ~3ull) < 0x1400000000ull;
            };
            std::string found;
            for (std::uint64_t o1 = 0; o1 < 0x100 && found.empty(); o1 += 8) {
                std::uint64_t p1 = 0;
                if (!deps_.read(n + o1, &p1, 8)) continue;
                if ((p1 & ~3ull) == want) { found = "[n+" + std::to_string(o1) + "]"; break; }
                if (!ptr(n + o1, p1)) continue;
                p1 &= ~3ull;
                for (std::uint64_t o2 = 0; o2 < 0x200 && found.empty(); o2 += 8) {
                    std::uint64_t p2 = 0;
                    if (!deps_.read(p1 + o2, &p2, 8)) continue;
                    if ((p2 & ~3ull) == want) { found = "[[n+" + std::to_string(o1) + "]+" + std::to_string(o2) + "]"; break; }
                    if (!ptr(p1 + o2, p2)) continue;
                    p2 &= ~3ull;
                    for (std::uint64_t o3 = 0; o3 < 0x200; o3 += 8) {
                        std::uint64_t p3 = 0;
                        if (deps_.read(p2 + o3, &p3, 8) && (p3 & ~3ull) == want) {
                            found = "[[[n+" + std::to_string(o1) + "]+" + std::to_string(o2) + "]+" + std::to_string(o3) + "]";
                            break;
                        }
                    }
                }
            }
            if (!found.empty() && deps_.log) {
                searches++;
                deps_.log("local co-op: debug: node " + std::to_string(id) + " finds player 2's actor at " + found +
                          " (offsets in decimal)");
            }
        }
    }
    const std::uint64_t actor = ReadingActor(n);
    const int player = players_.Of(actor);
    if (DebugLocal()) {
        g_wrap_stats.node_calls[id == CoopPlayerInput::kWrapButtons ? 0 : (id == CoopLocalInput::kWrapNodeIndexed ? 1 : 2)]++;
        if (player != 0) g_wrap_stats.node_extra[id == CoopLocalInput::kWrapNodeIndexed ? 0 : 1]++;
        g_wrap_stats.last_node_actor = actor;
        if (++g_wrap_stats.node_since >= 1200 && deps_.log) {
            g_wrap_stats.node_since = 0;
            char line[320];
            std::snprintf(line, sizeof line,
                          "local co-op: debug: input nodes: indexed %llu (player 2's %llu, rewritten %llu), first %llu "
                          "(player 2's %llu, rewritten %llu); last actor 0x%llx, player 2's 0x%llx",
                          (unsigned long long)g_wrap_stats.node_calls[1].load(), (unsigned long long)g_wrap_stats.node_extra[0].load(),
                          (unsigned long long)g_wrap_stats.rewritten[0].load(), (unsigned long long)g_wrap_stats.node_calls[2].load(),
                          (unsigned long long)g_wrap_stats.node_extra[1].load(), (unsigned long long)g_wrap_stats.rewritten[1].load(),
                          (unsigned long long)actor, (unsigned long long)players_.ActorOf(1));
            deps_.log(line);
        }
    }
    if (QsNoPauseNode(deps_, id, n, index, actor, player)) return 0;   // (rc2-qs-nopause: a carousel that leaves the world running)
    if (player == 0 || (id == CoopLocalInput::kWrapNodeIndexed && index != 0)) return 0;
    std::uint64_t manager = 0, ctl0 = 0, ctlk = 0;
    if (!deps_.read(deps_.main_base() + a::kControllerManager, &manager, 8) || manager == 0) return 0;
    const CoopLocalQsPadSwap::Swapper& swap = CoopLocalQsPadSwap::The().Swap();   // (rc2r1-quickswap: the slots untraded)
    if (!swap.UnswappedRead(deps_.read, manager + CoopLocalInput::ControllerSlot(0), &ctl0, 8) || ctl0 == 0) return 0;
    if (!swap.UnswappedRead(deps_.read, manager + CoopLocalInput::ControllerSlot(CoopLocalInput::ControllerFor(player)), &ctlk, 8) ||
        ctlk == 0)
        return 0;
    const auto u32 = [&](std::uint64_t at) {
        std::uint32_t v = 0;
        deps_.read(at, &v, 4);
        return v;
    };
    const auto u64 = [&](std::uint64_t at) {
        std::uint64_t v = 0;
        deps_.read(at, &v, 8);
        return v;
    };
    const auto put32 = [&](std::uint64_t at, std::uint32_t v) { deps_.write(at, &v, 4); };
    const auto put64 = [&](std::uint64_t at, std::uint64_t v) { deps_.write(at, &v, 8); };
    const std::uint64_t out = n + a::kNodeOut;
    // (coop_local_fairy_aim.h, the Z guard) ZL out of her copies while her fairy is flown; all bits else.
    const std::uint32_t keep = CoopLocalFairyAim::Keep(CoopLocalFairyAim::GuardLive(player));
    if (id == CoopLocalInput::kWrapNodeIndexed) {
        // (only when the node took its read: its fields hold controller 0's words; an input-off path leaves them)
        if (u32(out + 0x0) != u32(ctl0 + a::kCtlHeld) || u32(out + 0x4) != u32(ctl0 + a::kCtl114)) return 0;
        const std::uint32_t held = u32(ctlk + a::kCtlHeld) & keep, w10 = u32(ctlk + a::kCtl10) & keep;
        put32(out + 0x0, held);
        put32(out + 0x4, u32(ctlk + a::kCtl114) & keep);
        put32(out + 0x8, u32(ctlk + a::kCtlC) & keep);
        put32(out + 0xc, w10);
        put32(out + 0x10, w10 | held);
    } else {
        if (u64(out + 0x0) != u64(ctl0 + a::kCtlStickA) || u32(out + 0x14) != u32(ctl0 + a::kCtlHeld)) return 0;
        put64(out + 0x0, u64(ctlk + a::kCtlStickA));
        put64(out + 0x8, u64(ctlk + a::kCtlStickB));
        put32(out + 0x10, u32(ctlk + a::kCtl114) & keep);
        put32(out + 0x14, u32(ctlk + a::kCtlHeld) & keep);
    }
    // (coop_unequip_pad.h) A player whose own sword or shield is off: those game bits out of the node's copies too.
    if (const std::uint32_t off = CoopUnequipPad::TheStrip().Mask(player); off != 0) {
        static constexpr std::uint64_t kIndexed[] = {0x0, 0x4, 0x8, 0xc, 0x10}, kFirst[] = {0x10, 0x14};
        if (id == CoopLocalInput::kWrapNodeIndexed) {
            for (const std::uint64_t f : kIndexed) put32(out + f, u32(out + f) & ~off);
        } else {
            for (const std::uint64_t f : kFirst) put32(out + f, u32(out + f) & ~off);
        }
    }
    // (coop_local_hotkey_p2.h) Her d-pad up / down out of the node's copies too.
    if (const std::uint32_t off = CoopLocalHotkeyP2::TheStrip().Mask(player); off != 0) {
        static constexpr std::uint64_t kIndexed[] = {0x0, 0x4, 0x8, 0xc, 0x10}, kFirst[] = {0x10, 0x14};
        if (id == CoopLocalInput::kWrapNodeIndexed) {
            for (const std::uint64_t f : kIndexed) put32(out + f, u32(out + f) & ~off);
        } else {
            for (const std::uint64_t f : kFirst) put32(out + f, u32(out + f) & ~off);
        }
    }
    // (coop_local_ocarina_self.h, coop_local_tandem.h & coop_local_minigame.h) Hold P2's real Player completely still
    // while her Ocarina is out, while riding tandem on Epona, or while her pad is driving a single-actor minigame.
    const std::uint32_t oc_off = CoopLocalOcarinaSelf::The().NodeMask(player);
    const std::uint32_t off = (CoopLocalTandem::The().HoldIdle(player) || CoopLocalMinigame::The().HoldIdle(player) ||
                               CoopLocalTalkHalf::The().HoldSeat() == player)
                                  ? CoopLocalOcarinaSelf::kAllBits
                                  : oc_off;
    if (off != 0) {
        if (id == CoopLocalInput::kWrapNodeIndexed) {
            for (const std::uint64_t f : {0x0ull, 0x4ull, 0x8ull, 0xcull, 0x10ull}) put32(out + f, u32(out + f) & ~off);
        } else {
            if (off == CoopLocalOcarinaSelf::kAllBits) put64(out + 0x0, 0), put64(out + 0x8, 0);   // (both sticks at rest)
            put32(out + 0x10, u32(out + 0x10) & ~off), put32(out + 0x14, u32(out + 0x14) & ~off);
        }
    }
    if (DebugLocal()) g_wrap_stats.rewritten[id == CoopLocalInput::kWrapNodeIndexed ? 0 : 1]++;
    return 0;
}

int Game::Wrap(std::uint32_t id, int phase, std::uint64_t* x) const {
    if (id == CoopLocalInput::kWrapNodeIndexed || id == CoopLocalInput::kWrapNodeFirst) return NodeWrap(id, phase, x);
    thread_local CoopLocalInput::Thread thread;
    thread_local bool held_off = false;   // (wrap 18: this call was answered "input off")
    if (DebugLocal() && id == CoopPlayerInput::kWrapInputOff && phase == 0) g_wrap_stats.off_asks++;
    if (id == CoopPlayerInput::kWrapInputOff) {
        // Whether the Player's input is off; both callers skip their read when it is. An extra player's Player
        // whose controller the game does not have is off: it never reads player 1's pad.
        if (phase == 1) {
            if (std::exchange(held_off, false)) x[0] = 1;
            return 0;
        }
        const int player = players_.Any() ? players_.Of(ReadingActor(x[19])) : 0;
        if (player == 0 || !deps_.main_base) return 0;
        std::uint64_t manager = 0;
        deps_.read(deps_.main_base() + CoopLocalInput::addr::kControllerManager, &manager, 8);
        if (HasController(manager, CoopLocalInput::ControllerFor(player))) return 0;
        SayNoController(player);
        held_off = true;
        return 1;   // (the game's check is not run; phase 1 answers 1)
    }
    if (id == CoopPlayerInput::kWrapButtons || id == CoopPlayerInput::kWrapSticks) {
        const std::uint64_t reader = phase == 0 && players_.Any() ? ReadingActor(x[19]) : 0;
        thread.Read(phase, phase == 0 && players_.Any() ? players_.Of(reader) : 0);
        if (DebugLocal() && phase == 0 && id == CoopPlayerInput::kWrapButtons) {
            g_wrap_stats.reads[thread.Reading() != 0 ? 1 : 0]++;
            g_wrap_stats.last_actor = reader;
            g_wrap_stats.last_node = x[19];
            if (++g_wrap_stats.since >= 600 && deps_.log) {
                g_wrap_stats.since = 0;
                char line[400];
                std::snprintf(line, sizeof line,
                              "local co-op: debug: button reads first/extra %llu/%llu, getController asks first/extra "
                              "%llu/%llu, redirected %llu, input-off asks %llu; last reader actor 0x%llx node 0x%llx; "
                              "player 2's actor 0x%llx",
                              (unsigned long long)g_wrap_stats.reads[0].load(), (unsigned long long)g_wrap_stats.reads[1].load(),
                              (unsigned long long)g_wrap_stats.gets[0].load(), (unsigned long long)g_wrap_stats.gets[1].load(),
                              (unsigned long long)g_wrap_stats.redirected.load(), (unsigned long long)g_wrap_stats.off_asks.load(),
                              (unsigned long long)reader, (unsigned long long)x[19],
                              (unsigned long long)players_.ActorOf(1));
                deps_.log(line);
            }
        }
        return 0;
    }
    if (DebugLocal() && id == CoopPlayerInput::kWrapControllerGet && phase == 0) g_wrap_stats.gets[thread.Reading() != 0 ? 1 : 0]++;
    if (id == CoopPlayerInput::kWrapControllerGet && phase == 0 && thread.Reading() == 0) {
        // (rc2-qs-nopause N4) an extra player's carousel: the UI's own reads of controller 0 take her controller
        const std::uint64_t manager = x[0];
        if (const auto k = CoopLocalQsNoPause::ForControllerGet(false, static_cast<std::uint32_t>(x[1]),
                                                                // (rc2r1-quickswap: traded, controller 0 IS hers)
                                                                CoopLocalQsPadSwap::The().Swap().Active() ? -1 : CoopLocalQsNoPause::The().RouteSeat(),
                                                                [&](std::uint32_t i) { return HasController(manager, i); })) {
            x[1] = (x[1] & ~0xffffffffull) | *k;
            // (review S9: where the redirected reads come from, for the round's log; x30 is the caller's return)
            const std::uint64_t base = deps_.main_base ? deps_.main_base() : 0;
            const std::uint64_t lr = x[30] & 0xffffffffffffull;   // (no pointer-auth bits)
            CoopLocalQsNoPause::The().Redirects().Note(base != 0 && lr >= base ? lr - base : lr);
        }
        return 0;
    }
    if (id != CoopPlayerInput::kWrapControllerGet || phase != 0 || thread.Reading() == 0) return 0;
    const std::uint64_t manager = x[0];
    const auto has = [&](std::uint32_t index) { return HasController(manager, index); };
    if (const auto index = thread.ControllerGet(static_cast<std::uint32_t>(x[1]), has)) {
        x[1] = (x[1] & ~0xffffffffull) | *index;
        if (DebugLocal()) g_wrap_stats.redirected++;
    } else if (static_cast<std::uint32_t>(x[1]) == 0) {
        SayNoController(thread.Reading());   // (wrap 18 keeps such a Player's reads from running)
    }
    return 0;
}

namespace {
struct Installation {
    explicit Installation(Deps deps) : game(std::move(deps)), core(game) {}
    Game game;
    CoopLocal::Core core;
};
std::unique_ptr<Installation> g_installation;
std::atomic<Game*> g_game{nullptr};
int g_auto_slot = -1;   // (calc thread, after Install)
}  // namespace

void Install(Deps deps) {
    if (g_installation) return;   // once, at module start
    // The menu's "press A to join" samples the controllers through the same exports (coop_local_menu.h).
    CoopLocalMenu::Live::Sample sample;
    if (deps.pads && deps.pad_read)
        sample = [pads = deps.pads, read = deps.pad_read] {
            std::vector<CoopLocalJoin::Pad> out;
            for (const Pad& p : pads()) {
                CoopLocalJoin::Pad j;
                j.slot = p.slot, j.serial = p.serial, j.name = p.name, j.npad = p.npad;
                read(p.slot, &j.buttons, j.stick);
                out.push_back(std::move(j));
            }
            return out;
        };
    CoopLocalMenu::TheLive().Install(std::move(sample), kKeyboardSlot, CoopLocalMenu::EnvNow(), CoopLocalMenu::MenuOn(),
                                     deps.log);
    g_installation = std::make_unique<Installation>(std::move(deps));
    g_game.store(&g_installation->game);
    if (CoopLocalSpawn::TheSwitches().safe || CoopLocalTransition::Enabled())
        CoopCallers::Add(kSpawnRescueCallerOrder, [](CoopPuppet::Guest& guest, bool after_call, std::uint64_t, std::uint64_t) {
            return TheSpawnRescue().Step(guest, after_call);
        });
    if (CoopLocalVoice2::Enabled())
        CoopCallers::Add(57, [](CoopPuppet::Guest&, bool after_call, std::uint64_t result,
                                std::uint64_t) -> std::optional<CoopPuppet::Call> {
            auto& voice = CoopLocalVoice2::The();
            if (after_call) {
                voice.Allocated(result);
                return std::nullopt;
            }
            const auto base = g_main_base_cached.load(std::memory_order_relaxed);
            if (!base || !voice.Request()) return std::nullopt;
            CoopPuppet::Call alloc;
            alloc.function = base + CoopPuppet::addr::kMalloc;
            alloc.x[0] = CoopLocalVoice2::Board::kBytes;
            return alloc;
        });
    if (CoopLocalLockOnAim::AllowedFrom())
        CoopCallers::Add(kLockOnAimCallerOrder, [](CoopPuppet::Guest& guest, bool after_call, std::uint64_t result, std::uint64_t) {
            const std::uint64_t mb = g_main_base_cached.load(std::memory_order_relaxed);
            if (mb == 0) return std::optional<CoopPuppet::Call>{};
            if (!after_call && !CoopLocalHookAimGame::TheBoard().AnySeat() && !CoopLocalLockOnAim::TheRunner().Active())
                return std::optional<CoopPuppet::Call>{};
            const CoopLocalLockOnAim::ReadFn r = [&guest](std::uint64_t a, void* out, std::size_t n) { return guest.Read(a, out, n); };
            const CoopLocalLockOnAim::WriteFn w = [&guest](std::uint64_t a, const void* in, std::size_t n) { return guest.Write(a, in, n); };
            std::array<bool, 3> aiming{};
            aiming[0] = CoopLocalAim::TheBoard().Get(1).aiming;
            std::string note;
            auto call = CoopLocalLockOnAim::TheRunner().Step(
                mb, CoopLocalHookAimGame::TheBoard().Seats(), aiming, CoopLocalHookAim::NowMs(),
                r, w, after_call, result, &note);
            if (const std::uint64_t pbuf = CoopLocalLockOnAim::TheRunner().ProxyBuf(); pbuf != 0) {
                CoopLocalAudio::The().SetProxyBuf(pbuf);
            }
            if (!note.empty())
                if (Game* g = Installed()) g->LogLocal(note);
            return call;
        });
    if (CoopLocalShotAim::TheSwitches().shot_aim)
        CoopCallers::Add(kShotAimCallerOrder, [](CoopPuppet::Guest& guest, bool after_call, std::uint64_t, std::uint64_t) {
            const std::uint64_t mb = g_main_base_cached.load(std::memory_order_relaxed);
            if (mb == 0) return std::optional<CoopPuppet::Call>{};
            if (!after_call && !CoopLocalHookAimGame::TheBoard().AnySeat()) return std::optional<CoopPuppet::Call>{};
            const CoopLocalShotAim::ReadFn r = [&guest](std::uint64_t a, void* out, std::size_t n) { return guest.Read(a, out, n); };
            const CoopLocalShotAim::WriteFn w = [&guest](std::uint64_t a, const void* in, std::size_t n) { return guest.Write(a, in, n); };
            std::string note;
            auto call = CoopLocalShotAim::TheRunner().Step(
                mb, CoopLocalHookAimGame::TheBoard().Seats(), CoopLocalHookAim::NowMs(), r, w, after_call, &note);
            if (!note.empty())
                if (Game* g = Installed()) g->LogLocal(note);
            return call;
        });
    if (CoopLocalHookDetect::AllowedFrom())
        CoopCallers::Add(kHookDetectCallerOrder, [](CoopPuppet::Guest& guest, bool after_call, std::uint64_t result, std::uint64_t) {
            const std::uint64_t mb = g_main_base_cached.load(std::memory_order_relaxed);
            if (mb == 0) return std::optional<CoopPuppet::Call>{};
            if (!after_call && !CoopLocalHookAimGame::TheBoard().AnySeat() && !CoopLocalHookDetect::TheRunner().Active())
                return std::optional<CoopPuppet::Call>{};
            const CoopLocalHookDetect::ReadFn r = [&guest](std::uint64_t a, void* out, std::size_t n) { return guest.Read(a, out, n); };
            const CoopLocalHookDetect::WriteFn w = [&guest](std::uint64_t a, const void* in, std::size_t n) { return guest.Write(a, in, n); };
            std::string note;
            auto call = CoopLocalHookDetect::TheRunner().Step(
                mb, CoopLocalHookAimGame::TheBoard().Seats(), CoopLocalHookAimGame::TheBoard().GameView(),
                CoopLocalHookAim::NowMs(), r, w, after_call, result, &note);
            if (!note.empty())
                if (Game* g = Installed()) g->LogLocal(note);
            return call;
        });
    if (CoopLocalArmorSync::AllowedFrom())
        CoopCallers::Add(kArmorSyncCallerOrder, [](CoopPuppet::Guest& guest, bool after_call, std::uint64_t result, std::uint64_t now_ms) {
            const std::uint64_t mb = g_main_base_cached.load(std::memory_order_relaxed);
            if (mb == 0) return std::optional<CoopPuppet::Call>{};
            const CoopLocalArmorSync::ReadFn r = [&guest](std::uint64_t a, void* out, std::size_t n) { return guest.Read(a, out, n); };
            const CoopLocalArmorSync::WriteFn w = [&guest](std::uint64_t a, const void* in, std::size_t n) { return guest.Write(a, in, n); };
            std::string note;
            auto call = CoopLocalArmorSync::TheRunner().Step(
                mb, now_ms, CoopLocalArmorSync::TheBoard().Snapshot(), r, w, after_call, result, &note);
            if (!note.empty())
                if (Game* g = Installed()) g->LogLocal(note);
            return call;
        });
    if (CoopLocalStreaming::TheSwitches().AnyCallerWork())
        CoopCallers::Add(kStreamingCallerOrder, [](CoopPuppet::Guest& guest, bool after_call, std::uint64_t result, std::uint64_t) {
            const std::uint64_t mb = g_main_base_cached.load(std::memory_order_relaxed);
            if (mb == 0) return std::optional<CoopPuppet::Call>{};
            const CoopLocalStreaming::Want w = CoopLocalStreaming::TheBoard().Snapshot();
            if (!after_call && !w.active && !CoopLocalStreaming::TheRunner().Active() &&
                !CoopLocalStreaming::TheRunner().AreaGuarded()) {
                return std::optional<CoopPuppet::Call>{};
            }
            const CoopLocalStreaming::ReadFn r = [&guest](std::uint64_t a, void* out, std::size_t n) { return guest.Read(a, out, n); };
            const CoopLocalStreaming::WriteFn wr = [&guest](std::uint64_t a, const void* in, std::size_t n) { return guest.Write(a, in, n); };
            std::string note;
            auto call = CoopLocalStreaming::TheRunner().Step(mb, w, r, wr, after_call, result, &note);
            if (!note.empty())
                if (Game* g = Installed()) g->LogLocal(note);
            return call;
        });
    // (rc2-qs-nopause, coop_local_qs_nopause.h N1: the quick swap's pauses let go at the frame site; nothing outside
    // a split carousel session. LICHII_COOP_LOCAL_QS_NOPAUSE=0: not added)
    if (CoopLocalQsNoPause::The().Switch().on)
        CoopCallers::Add(kQsNoPauseCallerOrder, [](CoopPuppet::Guest& guest, bool after_call, std::uint64_t, std::uint64_t) {
            return QsNoPauseCall(guest, after_call);
        });
    CoopLocal::Install(&g_installation->core);
}

Game* Installed() { return g_game.load(); }

void Frame(const Facts& facts) {
    if (!g_installation) return;
    g_installation->game.See(facts);
    if (g_auto_slot >= 0 && g_installation->game.InPlay()) {
        CoopLocal::Config config;
        config.seats = {{kKeyboardSlot, "", std::nullopt}, {g_auto_slot, "", std::nullopt}};
        if (SplitFromEnv()) config.split = *SplitFromEnv();
        const CoopLocal::Why why = g_installation->core.Start(config);
        g_installation->game.Note("LICHII_COOP_LOCAL: start with controller " + std::to_string(g_auto_slot) + ": " +
                                  std::string(CoopLocal::Text(why)));
        g_auto_slot = -1;
    }
    CoopLocalMenu::TheLive().Frame(g_installation->game.InPlay());   // (the menu's join, before the switchboard)
    g_installation->core.Frame();
}

void AddTargets(CoopPuppet::Input& input) {
    if (Game* game = Installed()) game->AddTargets(input);
}

int Wrap(std::uint32_t id, int phase, std::uint64_t* x) {
    Game* game = Installed();
    return game ? game->Wrap(id, phase, x) : 0;
}

std::uint64_t PadCtl(int site, std::uint64_t component, std::uint64_t manager, std::uint64_t controller) {
    Game* game = Installed();
    return game ? game->PadCtl(site, component, manager, controller) : controller;
}

void PadTurn(std::uint64_t component, float a[2], float b[2]) {
    if (Game* game = Installed()) game->PadTurn(component, a, b);
}

// (patch 0026) Player 1's view in its part of the picture: its transform for the game's threads, and the world
// layer's projection, which the ratio site compares with.
void Game::StepViews(const CoopLocalView::Want& want) {
    CoopLocalSplit::ViewXform x, x2;
    std::uint64_t projection = 0;
    if (shift_switch_ && want.players >= 2 && views_.Whole()) {
        const CoopLocalView::Rect w = *views_.Whole();
        const auto v = CoopLocalLayout::Place(want.players, want.split, static_cast<int>(w.W()), static_cast<int>(w.H()));
        if (v.count >= 1) x = CoopLocalSplit::XformFor(v.rect[0], static_cast<int>(w.W()), static_cast<int>(w.H()));
        if (alt_switch_ && v.count >= 2) x2 = CoopLocalSplit::XformFor(v.rect[1], static_cast<int>(w.W()), static_cast<int>(w.H()));
        std::uint64_t renderer = 0, array = 0, layer = 0;
        if (x.on && deps_.main_base && deps_.read(deps_.main_base() + CoopLocalView::kRenderer, &renderer, 8) && renderer &&
            deps_.read(renderer + CoopLocalView::kLayerArray, &array, 8) && array && deps_.read(array, &layer, 8) && layer)
            deps_.read(layer + CoopLocalView::kLayerProjection, &projection, 8);
    }
    view_xf_[0] = x.fw, view_xf_[1] = x.fh, view_xf_[2] = x.cx, view_xf_[3] = x.cy, view_xf_[4] = x.ratio_scale;
    view_xf2_[0] = x2.fw, view_xf2_[1] = x2.fh, view_xf2_[2] = x2.cx, view_xf2_[3] = x2.cy, view_xf2_[4] = x2.ratio_scale;
    world_projection_ = projection;
    view_on_ = x.on && projection != 0;
}

// (moments, coop_local_moments.h) Guest memory as coop::host's readers want it.
namespace {
class DepsMemory final : public coop::host::GameMemory {
public:
    explicit DepsMemory(const Deps& d) : d_(d) {}
    std::uint64_t main_base() const override { return d_.main_base ? d_.main_base() : 0; }
    bool read(std::uint64_t address, std::span<std::uint8_t> out) override {
        return d_.read && d_.read(address, out.data(), out.size());
    }

private:
    const Deps& d_;
};
Deps::GameNow ReadGameNow(const Deps& d) {
    Deps::GameNow g;
    if (!d.read || !d.main_base || d.main_base() == 0) return g;
    DepsMemory memory(d);
    coop::host::PlayerReader reader(memory);
    g.scene = reader.read_scene().value_or(std::string{});
    g.first_actor = reader.find_player_actor().value_or(0);
    static const std::uint32_t kLoading = coop::host::flag_hash("Sequence_IsLoadingBanc");
    static const std::uint32_t kHeartPiece = coop::host::flag_hash("PouchData.Obj_Heart_Piece.StockNum");
    static const std::uint32_t kEquipHand = coop::host::flag_hash("PlayerStatus.EquipHandArmor");
    static const std::uint32_t kBracelet = coop::host::flag_hash("PouchData.Armor_Child_Gauntlet_Goron.StockNum");
    static const std::uint32_t kEquipShield = coop::host::flag_hash("PlayerStatus.EquipShield");
    coop::host::GameFlags flags(memory);
    g.loading = flags.get_bool(kLoading).value_or(false);
    g.mp_max = flags.get_int(CoopLocalHud::hash::kMPMax).value_or(-1);
    g.heart_pieces = flags.get_int(kHeartPiece).value_or(-1);
    g.equip_armor = flags.get_string64(CoopPauseTunic::kEquipArmorFlag).value_or(std::string{});
    g.equip_hand = flags.get_string64(kEquipHand).value_or(std::string{});
    g.has_bracelet = flags.get_int(kBracelet).value_or(0) > 0;
    g.equip_weapon = flags.get_string64(CoopLocalHud::hash::kEquipWeapon).value_or(std::string{});
    g.equip_shield = flags.get_string64(kEquipShield).value_or(std::string{});
    g.equip_head = flags.get_string64(CoopLocalHotkeyP2::kEquipHeadArmor).value_or(std::string{});
    g.equip_boot = flags.get_string64(CoopLocalHotkeyP2::kEquipBoot).value_or(std::string{});
    g.minigame = CoopLocalMinigame::Detect([&flags](std::uint32_t h) { return flags.get_enum(h); });
    return g;
}
// (rc2-titlehang) Only what the title gate needs: whether the game's memory reads, player 1's own Player and the
// load flag.
Deps::GameNow ReadFirst(const Deps& d) {
    Deps::GameNow g;
    g.known = false;
    if (!d.read || !d.main_base || d.main_base() == 0) return g;
    std::uint64_t scene = 0;
    g.known = d.read(d.main_base() + CoopNativePlayer::addr::kSceneModulePtr, &scene, sizeof scene);
    if (!g.known) return g;
    DepsMemory memory(d);
    g.first_actor = coop::host::PlayerReader(memory).find_player_actor().value_or(0);
    static const std::uint32_t kLoading = coop::host::flag_hash("Sequence_IsLoadingBanc");
    g.loading = coop::host::GameFlags(memory).get_bool(kLoading).value_or(false);
    return g;
}

// (rc2-qs-nopause, coop_local_qs_nopause.h N1) The game's own "a pause is asked for" flags, which its pause graphs set
// also while the pause itself is let go: the carousel is up.
bool QsNoPauseFlag(const Deps& d) {
    if (!d.read || !d.main_base || d.main_base() == 0) return false;
    DepsMemory memory(d);
    coop::host::GameFlags flags(memory);
    return flags.get_bool(CoopLocalQsNoPause::kFlagIsPause).value_or(false) ||
           flags.get_bool(CoopLocalQsNoPause::kFlagIsPrePause).value_or(false);
}
// (N5) Player 1's own Player: the game's first Player actor.
std::uint64_t QsNoPauseP1(const Deps& d) { return (d.game_now ? d.game_now() : ReadFirst(d)).first_actor; }
// (N5) Player 1's own Player and the idle controller, while a no-pause window or drop is on (calc thread).
void QsNoPauseFacts(const Deps& d, const std::array<bool, 4>& in_use, std::uint64_t p1) {
    CoopLocalQsNoPause::Live& np = CoopLocalQsNoPause::The();
    np.SetP1(p1);
    std::uint64_t manager = 0;
    if (!d.read || !d.main_base || d.main_base() == 0 ||
        !d.read(d.main_base() + CoopLocalInput::addr::kControllerManager, &manager, 8) || manager == 0) {
        np.SetIdle(0);
        return;
    }
    np.SetIdle(CoopLocalQsNoPause::IdleController(
        in_use,
        [&](std::uint32_t i) {
            std::uint64_t c = 0;
            return d.read(manager + CoopLocalInput::ControllerSlot(i), &c, 8) ? c : 0;
        },
        [&](std::uint64_t c) -> std::optional<std::uint8_t> {
            std::uint8_t b = 0;
            if (!d.read(c + CoopLocalPad::addr::kConnected, &b, 1)) return std::nullopt;
            return b;
        }));
}
// (the log) What a window step said: its close, a drop and the drop's end. Empty: nothing.
std::string QsNoPauseNote(const CoopLocalQsNoPause::Out& o, int owner) {
    namespace NP = CoopLocalQsNoPause;
    NP::Live& np = NP::The();
    const std::string who = "player " + std::to_string(owner + 1) + "'s";
    if (o.dropped != nullptr)
        return "quick swap: no pause: dropped (" + std::string(o.dropped) + "): " + who +
               " carousel closes the game's own way (their L / R withheld until they let go; nothing more let go" +
               (o.window ? " but the close's PostGamePause" : "") + ")";
    std::string line;
    if (o.drop_ended) {
        line = "quick swap: no pause: drop over: " +
               (o.drop_closed ? "the carousel closed after " + std::to_string(o.drop_frames) + " frames"
                              : "the carousel did NOT close in " + std::to_string(o.drop_frames) +
                                    " frames (its pause flag still up, or no game)") +
               (o.drop_new ? " (a new press of theirs)" : "");
    }
    if (o.ended || o.drop_ended) {
        if (!line.empty()) line += "; ";
        line += "quick swap: no pause: window closed; pauses let go so far:";
        for (std::size_t i = 0; i < NP::kTypes.size(); i++)
            line += std::string(" ") + NP::TypeName(NP::kTypes[i]) + " " +
                    std::to_string(g_np_released[i].load(std::memory_order_relaxed));
        line += ", held back for a plus / minus press " + std::to_string(np.TheReleaser().HeldBack());
        if (const std::uint32_t u = g_np_unreadable.load(std::memory_order_relaxed)) line += ", pause manager unreadable " + std::to_string(u) + "x";
        if (const std::uint32_t b = g_np_badnotify.load(std::memory_order_relaxed)) line += ", notify not in main " + std::to_string(b) + "x";
        const std::string callers = np.Redirects().Text();
        line += "; routed so far: getController to the opener " + (callers.empty() ? std::string("none") : callers) +
                "; carousel nodes " + std::to_string(np.Routed().load(std::memory_order_relaxed)) + ", Link nodes zeroed " +
                std::to_string(np.Zeroed().load(std::memory_order_relaxed)) + ", Link reads held " +
                std::to_string(np.HeldReads().load(std::memory_order_relaxed));
    }
    return line;
}
// (rc2r1-quickswap, coop_local_qs_padswap.h) The calc thread, each split frame: the pad swap (S1) and the capture bit
// (S2). The log line for a trade that began or was given up ("" nothing).
std::string QsPadSwapStep(const Deps& d, int want, bool live, bool pushed) {
    namespace PS = CoopLocalQsPadSwap;
    PS::Live& ps = PS::The();
    const PS::Read read = d.read ? PS::Read(d.read) : PS::Read{};
    const PS::Write write = d.write ? PS::Write(d.write) : PS::Write{};
    const std::uint64_t base = d.main_base ? d.main_base() : 0;
    std::uint64_t manager = 0;
    if (base != 0 && read) read(base + CoopLocalInput::addr::kControllerManager, &manager, 8);
    const PS::Swapper::Out so = ps.Swap().Step(want, manager, read, write);
    ps.NoteStick(pushed);
    if (ps.Switch().bg_off) ps.Bg().Step(live, base, read, write);   // (either player's carousel)
    static int said = 0;
    if (said >= 80) return {};
    if (so.began)
        return said++, "quick swap: pad swap: controller 0 is player " + std::to_string(ps.Swap().Seat() + 1) +
                           "'s while their carousel is shown (player 1's Link reads his own controller)";
    if (so.gave_up)
        return said++, "quick swap: pad swap given up for the rest of the run: " + std::string(so.why ? so.why : "?") +
                           " (her carousel reads controller 0 as before)";
    return {};
}
// (N1) The game-call caller, at the frame site: each shortcut pause the game asked for in the window is let go as
// SeqOneShotReleasePause lets it go (its counter one lower, never below 0, then (P+0x48)->vtable[0](P+0x48, id, 0)),
// when the gates allow (coop_local_qs_nopause.h N1). While the window is shut (local split only) it keeps the counts.
std::optional<CoopPuppet::Call> QsNoPauseCall(CoopPuppet::Guest& guest, bool after_call) {
    namespace NP = CoopLocalQsNoPause;
    static std::vector<NP::Release> todo;   // (the frame site only)
    static std::size_t next = 0;
    static std::uint64_t manager = 0;
    NP::Live& np = NP::The();
    if (!np.Switch().on) return std::nullopt;
    if (!after_call) {
        todo.clear(), next = 0;
        const NP::Gate gate = np.GateNow(NowMs());
        if (!gate.window && !np.Local()) return std::nullopt;   // (no local split: nothing read)
        const NP::Read read = [&guest](std::uint64_t a, void* out, std::size_t n) { return guest.Read(a, out, n); };
        const CoopLocalQsPadSwap::Write write = [&guest](std::uint64_t a, const void* in, std::size_t n) {
            return guest.Write(a, in, n);
        };
        // Keep 3D world layers visible (+0x88 bit 0) and UIShortCutBGScreen hidden (+0x1a8 = 0) right on sead::MainThread
        // using the exact same unified WantBgHide() predicate as Game::See (no thread ping-pong or mask poisoning).
        if (CoopLocalQsPadSwap::The().Switch().bg_off && !np.Switch().blur) {
            const bool keep_world = CoopLocalQsPadSwap::The().WantBgHide() && !gate.menu_held;
            CoopLocalQsPadSwap::The().Bg().Step(keep_world, np.MainBase(), read, write);
        }
        const auto entries = NP::ReadEntries(np.MainBase(), read, &manager);
        if (!entries) {
            if (gate.window) g_np_unreadable.fetch_add(1, std::memory_order_relaxed);
            return std::nullopt;
        }
        todo = np.Plan(gate, *entries);
    }
    while (next < todo.size()) {
        const NP::Release r = todo[next++];
        std::uint32_t now = 0;
        std::uint64_t vt = 0, fn = 0;
        // (the counter changed meanwhile: the next frame looks again; review S4: read right before the write, every
        // requester the round showed runs on this thread)
        if (!guest.Read(r.at + NP::addr::kEntryCounter, &now, 4) || now != r.was) continue;
        if (!guest.Read(manager + NP::addr::kNotify, &vt, 8) || !guest.Read(vt, &fn, 8) || !NP::NotifyOk(np.MainBase(), vt, fn)) {
            g_np_badnotify.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        const std::uint32_t after = NP::AfterRelease(now);
        if (!guest.Write(r.at + NP::addr::kEntryCounter, &after, 4)) continue;
        const int t = NP::Releaser::TypeIndex(r.id);
        if (t >= 0) g_np_released[t].fetch_add(1, std::memory_order_relaxed);
        CoopPuppet::Call c;
        c.function = fn;
        c.x[0] = manager + NP::addr::kNotify, c.x[1] = r.id, c.x[2] = 0;
        return c;
    }
    return std::nullopt;
}
}  // namespace

// (rc2-titlehang, coop_local_title.h) The calc thread, each frame: the extra local players are held while the game's
// own player 1 Player is missing (the title, a file select, a load), and after such a passage until player 1 stands in
// play; then they are made again beside player 1 (the clean rejoin), with their respawn state started afresh.
void Game::StepTitle() {
    if (!CoopLocalTitle::TheSwitches().on) return;   // (switched off: no reads, nothing held, as RC1)
    const Deps::GameNow g = deps_.game_now ? deps_.game_now() : ReadFirst(deps_);
    CoopLocalTitle::In in;
    in.known = g.known;
    in.first = g.first_actor;
    in.loading = g.loading;
    if (g.first_actor != 0 && deps_.read) {
        std::array<float, 3> at{};
        if (deps_.read(g.first_actor + CoopNativePlayer::addr::kActorPosition, at.data(), sizeof at)) in.place = at;
        else if (facts_.position) in.place = *facts_.position;
    } else if (g.first_actor != 0 && facts_.position) {
        in.place = *facts_.position;
    }
    const bool held = title_now_.hold;
    title_now_ = title_.Step(in);
    if (!HasSeats()) return;
    // A short file load may finish before the title gate's 30-frame absence
    // threshold. Only an explicitly accepted cross-scene transfer can carry
    // the previous seat's life past a confirmed load.
    if (title_now_.passage_began || (g.known && g.loading))
        retained_life_.PassageBegan();
    if (title_now_.passage_began) {
        for (auto& r : respawn_) r = CoopLocalMoments::Respawn{};   // (a down player is not carried over the title)
        for (auto& r : respawn_now_) r = {};
        if (title_said_ < 100) title_said_++, Say("title gate: player 1's own Player is gone (the title, a file select or a load): "
                                                  "the extra players are held, nothing of theirs is made until player 1 stands in play");
    } else if (title_now_.hold && !held && title_said_ < 100) {
        title_said_++, Say("title gate: player 1's own Player is not found: the extra players are held");
    }
    if (title_now_.released && title_said_ < 100)
        title_said_++, Say("title gate: player 1 stands in play again: the extra players are made beside player 1");
    else if (!title_now_.hold && held && title_said_ < 100)
        title_said_++, Say("title gate: player 1's own Player is back: the extra players are no longer held");
}

// (coop_local_leave.h, B080) The calc thread, after the moments' step: the bridge's changes and the keep-whole screens
// set up while the split is wanted, said in the log (the next round reads them: tools/flips.py in rc2-auto-19).
void Game::StepLeaveLog(bool views) {
    using Edge = CoopLocalLeave::Bridge::Edge;
    const CoopLocalLeave::Bridge::Out& l = moments_.Leave();
    const std::uint64_t keeps = menus_.Keeps();
    if (keeps != leave_keep_seen_) {
        const std::uint64_t vt = menus_.KeepLast();
        // (the fades always, the menus' backdrops only inside an event: a pause or a quick swap in play is not news)
        const bool fade = vt == CoopLocalLeave::kLoadingFadeScreen || vt == CoopLocalLeave::kEventFadeScreen;
        if (views && moments_sw_.leave.probe && (fade || cutscene_) && leave_keep_said_ < 200) {
            leave_keep_said_++;
            char line[240];
            std::snprintf(line, sizeof line, "scene change probe: keep-whole screen set up: %s (vtable %#llx), event %d, %s%s",
                          CoopLocalLeave::KeepName(vt), static_cast<unsigned long long>(vt), cutscene_ ? 1 : 0,
                          CoopLocalMoments::Text(moments_now_.why),
                          CoopLocalLeave::CountsAsMenu(moments_sw_.leave, true, vt) ? "; counts as a menu canvas" : "; not a menu canvas");
            Say(line);
        }
        leave_keep_seen_ = keeps;
    }
    if (l.edge == Edge::none || l.edge == Edge::arrived || leave_said_ >= 400) return;
    leave_said_++;
    switch (l.edge) {
    case Edge::began:
        Say(std::string("scene change: the loading fade is up") +
            (cutscene_ ? ", its event still plays" : ", no event plays") + ": one whole picture until the load");
        break;
    case Edge::load:
        Say("scene change: the load began: " + std::to_string(l.armed) + " frames since the loading fade, " +
            std::to_string(l.gap) + " of them with no event (kept whole)");
        break;
    case Edge::timeout:
        Say("scene change: no load within " + std::to_string(moments_sw_.leave.frames) +
            " frames of the event's end: the usual rules again (LICHII_COOP_LOCAL_LEAVE_FRAMES)");
        break;
    case Edge::expired:
        Say("scene change: the event went on " + std::to_string(l.armed) + " frames after the loading fade with no load: the fade is forgotten");
        break;
    case Edge::off:
        Say("scene change: the split is no longer wanted: the bridge to the load is dropped");
        break;
    default: break;
    }
}

// (moments) The calc thread, each frame the views step: whether they are whole, who is held back, and each extra
// player's hearts (down: hidden, made again beside player 1, given its hearts).
void Game::StepMoments(const CoopLocalView::Want& want, bool menu) {
    namespace M = CoopLocalMoments;
    const bool local = want.players >= 2 || HasSeats();
    M::In in;
    in.views = want.players >= 2;
    in.game = facts_.game;
    in.menu = menu;
    // (rc2-auto-9, coop_local_ocarina_half.h: an Ocarina player 2's d-pad opened keeps the views split, in her half;
    // LICHII_COOP_LOCAL_OCARINA_P2_HALF=0: every event whole as before. Its screens' fit is asked by qs_.FitFor)
    {
        CoopLocalOcarinaHalf::In oh;
        oh.split = want.players >= 2 && facts_.game, oh.event = cutscene_;
        oh.frame = frame_.load(std::memory_order_relaxed);
        for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
            std::uint64_t b = 0;
            std::int32_t st[4] = {};
            oh.in_play[Index(k)] = extra_[Index(k)].wanted && ActorOf(k) != 0;
            oh.dpad[Index(k)] = oh.in_play[Index(k)] && ReadPad(k, &b, st) && (b & CoopLocalOcarinaP2::kDpad) != 0;
        }
        static int oh_said = 0;
        for (const std::string& note : CoopLocalOcarinaHalf::StepGame(oh).notes)
            if (oh_said < 200) oh_said++, Say(note);
    }
    in.event = cutscene_ && !CoopLocalOcarinaHalf::The().Keeps();   // (rc2-auto-9: her Ocarina is not a whole moment)
    if (facts_.game) in.first = facts_.position;
    // (rc2r1-textbox, coop_local_talk_half.h: already stepped in StepAway so CoopLocalAway respects it too)
    if (talk_half_keeps_) in.event = false;
    // (round polish) shared hearts: the Hearts row (or LICHII_COOP_LOCAL_HEARTS) says shared, with the split on
    const bool shared_hearts = hearts_allowed_ && want.players >= 2 &&
                               CoopLocalMenu::TheLive().Effective().hearts == CoopLocalJoin::Hearts::Shared;
    Deps::GameNow g;
    static const bool heal_pickups = CoopLocalPickup::P2HealPickupsOn();
    if (local && (moments_sw_.on || shared_hearts || heart_containers_allowed_ || magic_allowed_ || armor_sync_allowed_ || heal_pickups || CoopLocalTransition::Enabled()))
        g = deps_.game_now ? deps_.game_now() : ReadGameNow(deps_);
    in.loading = g.loading;
    in.scene = g.scene;
    const bool new_scene = !g.scene.empty() && !last_scene_.empty() && g.scene != last_scene_;
    if (g.loading || new_scene) {
        spawn_trail_.Clear();
        fall_return_.Reset();
    }
    last_loading_ = g.loading;
    if (!g.scene.empty()) last_scene_ = g.scene;
    // (coop_local_minigame.h) P2 single-actor minigame handoff: when P2 initiates Shooting Gallery, Bombchu Bowling,
    // Fishing Pond, Horseback Archery, Lon Lon Ranch Races, or Skull Kid Ocarina, hand P2 full controller + whole camera.
    {
        CoopLocalMinigame::In mi;
        mi.in_play = want.players >= 2 && facts_.game && !g.loading;
        mi.event = cutscene_;
        mi.starter = starter_.Who();
        mi.ocarina_owner = CoopLocalOcarinaP2::The().Now().owner;
        mi.p2_live = extra_[Index(1)].wanted && !extra_[Index(1)].lost && ActorOf(1) != 0;
        mi.scene = g.scene;
        mi.active = g.minigame;
        const CoopLocalMinigame::Out mo = CoopLocalMinigame::The().Step(mi);
        if (!mo.note.empty()) Say(mo.note);
        if (mo.whole) in.event = true;
    }
    // (coop_local_streaming.h, B120) Publish live P1+P2 positions for multi-anchor PreComputedCulling PVS,
    // AreaCulling separation guard, and pre-voidout floor-loss rescue.
    {
        static CoopLocalStreaming::FloorRescue floor_rescue;
        const std::uint64_t p2_actor = (want.players >= 2 && extra_[Index(1)].wanted && !extra_[Index(1)].lost) ? ActorOf(1) : 0;
        CoopLocalStreaming::Vec3 p2_pos{};
        const bool have_p2 = p2_actor != 0 && deps_.read &&
                             deps_.read(p2_actor + CoopPuppet::addr::kActorPosition, p2_pos.data(), sizeof p2_pos) &&
                             CoopLocalStreaming::Finite3(p2_pos);
        const bool stream_active = want.players >= 2 && facts_.game && !g.loading && facts_.position.has_value() &&
                                   have_p2 && SplitNow();
        if (stream_active) {
            CoopLocalStreaming::Want sw;
            sw.active = true;
            sw.p1 = *facts_.position;
            sw.p2 = p2_pos;
            CoopLocalStreaming::TheBoard().Set(sw);
            static const bool record_positions = [] {
                const char* value = std::getenv("LICHII_COOP_QA_POSITIONS");
                return value && std::strcmp(value, "1") == 0;
            }();
            if (record_positions && frame_.load(std::memory_order_relaxed) % 30 == 0) {
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                char sample[256];
                std::snprintf(sample, sizeof sample,
                              "QA positions at %lld ms in %s: P1 %.2f %.2f %.2f, P2 %.2f %.2f %.2f",
                              static_cast<long long>(ms), g.scene.c_str(), sw.p1[0], sw.p1[1], sw.p1[2],
                              sw.p2[0], sw.p2[1], sw.p2[2]);
                Say(sample);
                const auto& anim = CoopLocalDrinkHalf::TheCommands().anim;
                std::snprintf(sample, sizeof sample, "QA animations at %lld ms: P1 %s, P2 %s",
                              static_cast<long long>(ms), anim[0].c_str(), anim[1].c_str());
                Say(sample);
            }
            CoopLocalStreaming::FloorRescue::In fi;
            fi.active = true;
            fi.tandem = CoopLocalTandem::The().Riding(1);
            fi.scene = g.scene;
            fi.p1 = *facts_.position;
            fi.p2 = p2_pos;
            fi.approaching_lava = CoopLocalTransition::Enabled() && voidout_sw_.on &&
                                  CoopLocalVoidOut::NearLava(g.scene, p2_pos[1], 18.f);
            if (const auto hb = CoopLocalTandem::The().HorseBesidePos()) {
                fi.safe_p1 = *hb;
            } else if (const auto gy = spawn_trail_.LastGroundedY(); gy && fi.p1[1] > *gy + 0.5f) {
                fi.safe_p1 = CoopLocalStreaming::Vec3{fi.p1[0], *gy, fi.p1[2]};
            }
            const auto fo = floor_rescue.Step(fi);
            if (!fo.note.empty()) Say(fo.note);
            if (fo.warp_p2 && deps_.main_base && deps_.main_base() != 0) {
                TheSpawnRescue().Ask(1, deps_.main_base(), p2_actor, *fo.warp_p2);
            }
        } else {
            CoopLocalStreaming::TheBoard().Clear();
            floor_rescue.Reset();
        }
    }
    std::optional<M::Life> first =
        local && (moments_sw_.on || shared_hearts || heart_containers_allowed_ || heal_pickups)
            ? M::LifeOf(deps_.read, g.first_actor)
            : std::nullopt;
    first_entry_ = first ? first->entry : 0;
    in.p1_down = first && first->life <= 0;
    if (in.p1_down && !p1_down_) Say("player 1 is down: the whole picture for the game's own game over");
    p1_down_ = in.p1_down;
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
    if (CoopLocalTransition::Enabled()) {
        namespace T = CoopLocalTransition;
        const T::Actors actors{g.first_actor, in.views && extra_[0].wanted && deps_.slots ? ActorOf(1) : 0};
        T::Pair pos{};
        const bool both = in.views && facts_.game && !new_scene && !g.loading && !title_now_.hold &&
                          !moments_now_.hold && !p1_down_ && !respawn_now_[0].hidden && !voidout_now_[0].hidden &&
                          extra_[0].wanted && !extra_[0].lost && !CoopLocalTandem::The().P1Mounted() &&
                          g.minigame == CoopLocalMinigame::Kind::none && actors[0] && actors[1] &&
                          actors[0] != actors[1] && deps_.read &&
                          deps_.read(actors[0] + CoopPuppet::addr::kActorPosition, pos[0].data(), sizeof pos[0]) &&
                          deps_.read(actors[1] + CoopPuppet::addr::kActorPosition, pos[1].data(), sizeof pos[1]) &&
                          CoopLocalStreaming::Finite3(pos[0]) && CoopLocalStreaming::Finite3(pos[1]);
        if (!both) {
            if (transition_.Active() || g.loading || new_scene) TheSpawnRescue().CancelFollow();
            transition_.Reset();
        } else {
            const auto& commands = CoopLocalDrinkHalf::TheCommands().anim;
            const T::Animations anim{commands[0], commands[1]};
            if (const auto move = transition_.Step(actors, pos, game_event_, anim)) {
                TheSpawnRescue().Follow(deps_.main_base ? deps_.main_base() : 0, *move);
                Say("transition: moving player " + std::to_string(2 - move->leader) + " to player " +
                    std::to_string(1 + move->leader) + (game_event_ ? " at event start" : " at the exit"));
                spawn_trail_.Clear();
            }
            if (!game_event_ && !transition_.Active() && !menu && !moments_now_.leave_hide) {
                std::array<bool, 2> doors{};
                for (int k = 0; k < 2; ++k) {
                    const auto cmd = CoopLocalDoCommand::ReadCommand(actors[k], deps_.read);
                    // OpenDoor, OpenShutter, OpenTreasureBox, OpenForEvent, OpenChainLock
                    doors[k] = cmd == 4 || cmd == 5 || cmd == 6 || cmd == 20 || cmd == 24;
                }
                transition_.Observe(actors, pos, doors, now, anim);
            }
        }
    }
    const bool heart_piece_gained = heart_pieces_.Step(heart_containers_allowed_ && want.players >= 2 && !g.loading,
                                                       g.heart_pieces);
    const bool playing = facts_.game && want.players >= 2 && !g.loading && !new_scene && g.first_actor &&
                         g.first_actor != ActorOf(1) && !p1_down_;
    CoopLocalLifeCopy::owner.store(playing && first && !shared_hearts ? g.first_actor : 0, std::memory_order_release);
    // The ordinary heart glow fires before the removal reaches the pickup
    // queue. Keep tutorial, shared, menu, respawn and other event heals native.
    if (CoopLocalVoice2::Enabled()) {
        const auto pick = CoopCharacter::Of(1);
        const bool links = playing && in.views && extra_[0].wanted && !extra_[0].lost &&
                           pick && pick->character == CoopCharacter::Character::link;
        CoopLocalVoice2::The().Observe(g.first_actor, links ? ActorOf(1) : 0, deps_.read);
    }
    CoopLocalHeartFx::Players glow_players{}, credit_players{};
    if (playing && first && first->life > 0 && !shared_hearts && heal_pickups && want.players == 2 &&
        in.views && !menu && !game_event_ && !cutscene_ && !item_intro_ && !first_heart_.Active() &&
        !heart_piece_gained && !title_now_.hold && !moments_now_.hold && !transition_.Active() &&
        !respawn_now_[0].hidden && !voidout_now_[0].hidden && respawn_[0].Now() == M::Respawn::Phase::up &&
        extra_[0].wanted && !extra_[0].lost && ActorOf(1) && g.minigame == CoopLocalMinigame::Kind::none) {
        const auto extra = M::LifeOf(deps_.read, ActorOf(1));
        if (extra && extra->entry != first->entry && extra->life > 0) {
            // A full collector can still consume a ground heart. Let the
            // collector's own cap handle it, without healing their partner.
            credit_players = {g.first_actor, ActorOf(1)};
            if (extra->life < extra->most) glow_players = credit_players;
        }
    }
    // A first acquisition stops ordinary split play until the tutorial ends.
    // Retain its verified collector, regardless of which player the camera shows.
    if (playing && !shared_hearts && heal_pickups && want.players == 2 && !heart_piece_gained &&
        first_heart_.Active() && item_intro_ && extra_[0].wanted && !extra_[0].lost &&
        respawn_[0].Now() == M::Respawn::Phase::up)
        credit_players = {g.first_actor, ActorOf(1)};
    CoopLocalHeartCredit::Native().Allow(credit_players, first_heart_.Collector(), CoopLocalPickup::NowMs());
    const auto& glow_anim = CoopLocalDrinkHalf::TheCommands().anim;
    CoopLocalHeartFx::Glow().Allow(glow_players, deps_.main_base ? deps_.main_base() : 0, glow_anim[0], glow_anim[1]);
    auto batch = CoopLocalPickup::TheHealQueue().Drain();
    CoopLocalHearts::FirstHeart::Match tutorial;
    if (first_heart_.Active()) {
        const auto actor = ActorOf(1);
        const auto extra = M::LifeOf(deps_.read, actor);
        if (!playing || !heal_pickups || !first || !extra || heart_piece_gained ||
            respawn_[0].Now() != M::Respawn::Phase::up || (game_event_ && !item_intro_)) {
            const char* reason = !playing ? "play interrupted" : !heal_pickups ? "recovery disabled" :
                !first || !extra ? "missing life" : heart_piece_gained ? "heart piece" :
                game_event_ && !item_intro_ ? "different event" : "respawn";
            Say(std::string("recovery tutorial: canceled, ") + reason);
            first_heart_ = {};
        } else {
            tutorial = first_heart_.Step({{{g.first_actor, first->entry, first->life, first->most},
                                            {actor, extra->entry, extra->life, extra->most}}},
                                          item_intro_, CoopLocalPickup::NowMs(), batch.total, batch.actor);
            if (tutorial.canceled)
                Say(std::string("recovery tutorial: canceled, ") + tutorial.canceled);
            if (tutorial.collector >= 0) {
                batch.isolated = tutorial.collector;
                batch.quarters = {};
                // A native award before the dismissal can be older than the
                // ordinary recovery window. The shared pool already includes it.
                if (!tutorial.received && !(shared_hearts && tutorial.partner_before))
                    batch.quarters[static_cast<std::size_t>(tutorial.collector)] = batch.total;
                Say("recovery tutorial: confirmed matching heart for player " + std::to_string(tutorial.collector + 1) +
                    (tutorial.received ? ", already credited" : ", no native collector gain"));
            }
        }
    }
    const auto& pickups = batch.quarters;
    const int total = batch.total;
    const int isolated = batch.isolated;
    const bool single = total == 4 && (isolated == 0 || isolated == 1);
    int shared_pickups = 0;
    const auto recover = [&](int seat, M::Life* life, bool up) {
        const int pickup = pickups[static_cast<std::size_t>(seat)];
        auto& other = other_heart_[static_cast<std::size_t>(seat)];
        auto& recovery = recovery_[static_cast<std::size_t>(seat)];
        if (!playing || !first || !life || !up || !deps_.write || life->life <= 0 || (seat && life->entry == first->entry)) {
            recovery = {};
            other = {};
            return;
        }
        if (shared_hearts) {
            recovery = {};
            other = {};
            if (heal_pickups) shared_pickups += pickup;
            if (seat != 0) return;
        }
        if (!shared_hearts && heal_pickups && seat < 2) {
            const auto recipient = 1 - seat;
            const bool matched = !menu && !game_event_ && isolated < 0 &&
                other.MatchesContact(batch.actor, total, pickups[static_cast<std::size_t>(recipient)]);
            const bool partner_pickup = (single && isolated == recipient) || matched;
            bool cancel = heart_piece_gained || (game_event_ && !item_intro_) || !ActorOf(1) ||
                          (total && !partner_pickup);
            if (!cancel && (partner_pickup || other.Pending())) {
                const auto peer = seat ? first : M::LifeOf(deps_.read, ActorOf(1));
                cancel = !peer || peer->entry == life->entry || peer->life <= 0 || peer->most != life->most ||
                         respawn_[0].Now() != M::Respawn::Phase::up;
            }
            const auto contact = other.Gained(life->life) && !game_event_ && !menu && !cancel ?
                CoopLocalPickup::Tutorial().SoleHeart(CoopLocalPickup::NowMs(), recipient) : 0;
            if (contact && std::getenv("LICHII_COOP_QA_POSITIONS"))
                Say("QA native gain during player " + std::to_string(recipient + 1) +
                    "'s isolated heart contact " + std::to_string(contact));
            const auto fixed = other.Step(life->entry, life->life, life->most, partner_pickup, cancel,
                                          tutorial.collector == recipient ? tutorial.partner_before : 0,
                                          contact, batch.actor);
            if (fixed < life->life) {
                const auto address = life->entry + M::addr::kEntryValue;
                std::int32_t current = 0;
                if (deps_.read(address, &current, sizeof current) && current == life->life &&
                    deps_.write(address, &fixed, sizeof fixed)) {
                    Say("recovery heart: removed duplicate " + std::to_string(current - fixed) +
                        " quarters from player " + std::to_string(seat + 1));
                    life->life = fixed;
                    recovery = {};
                }
            }
        }
        const std::int32_t healed = heart_piece_gained ? life->most :
            recovery.Step(life->entry, life->life, life->most, heal_pickups ? pickup : 0);
        if (heart_piece_gained) recovery = {};
        if (healed <= life->life) return;
        // A hit may have landed since LifeOf. Do not undo it or revive a dying actor.
        std::int32_t current = 0;
        const auto address = life->entry + M::addr::kEntryValue;
        if (deps_.read(address, &current, sizeof current) && current == life->life &&
            deps_.write(address, &healed, sizeof healed)) {
            Say("player " + std::to_string(seat + 1) + " healed " + std::to_string(healed - current) +
                (heart_piece_gained ? " quarters (heart piece)" : " quarters (pickup)"));
            life->life = healed;
            other.Step(life->entry, healed, life->most, false, true);
        }
    };
    recover(0, first ? &*first : nullptr, true);
    const std::optional<M::Life> pool_first = shared_hearts ? first : std::nullopt;
    std::vector<CoopLocalHearts::Seat> pool_seats;
    std::array<std::uint64_t, CoopLocalInput::kMostExtra + 1> pool_entry{};
    if (pool_first) {
        pool_seats.push_back({0, pool_first->life, pool_first->most, false});
        pool_entry[0] = pool_first->entry;
    }
    // Shared magic pool across P1 and all active extra Players (fixes Magic unlock, Double Magic, Magic Jars, spells, Lens).
    const bool pool_magic = magic_allowed_ && want.players >= 2 && !g.loading && g.mp_max >= 0;
    const std::optional<CoopLocalMagic::Mp> mp_first =
        pool_magic ? CoopLocalMagic::MpOf(deps_.read, g.first_actor) : std::nullopt;
    std::vector<CoopLocalMagic::Seat> mp_seats;
    std::array<std::uint64_t, CoopLocalInput::kMostExtra + 1> mp_addr{};
    if (mp_first) {
        mp_seats.push_back({0, mp_first->mp});
        mp_addr[0] = mp_first->mp_addr;
    }
    // The save's selection is shared. A vendor or pickup can update only one live EquipmentUser.
    // Check both players, leaving the P2 mask and boots under the independent hotkeys.
    if (armor_sync_allowed_) {
        CoopUnequip::Seats off{};
        if (CoopUnequip::TheBook().Active()) off = CoopUnequip::TheBook().Now();
        for (int k = 0; k <= CoopLocalInput::kMostExtra; ++k) {
            const auto actor = k == 0 ? g.first_actor : (extra_[Index(k)].wanted ? ActorOf(k) : 0);
            if (!playing || !actor || (k && actor == g.first_actor)) {
                CoopLocalArmorSync::TheBoard().Clear(k);
                continue;
            }
            CoopLocalArmorSync::Want aw;
            aw.actor = actor;
            aw.adult = facts_.adult;
            aw.is_saria = k != 0 && CoopCharacter::IsSaria(k);
            aw.tunic = g.equip_armor;
            aw.hand = g.equip_hand;
            aw.has_bracelet = g.has_bracelet;
            const auto& mine = off[static_cast<std::size_t>(k)];
            if (!mine.sword_off) aw.sword = g.equip_weapon;
            if (!mine.shield_off) aw.shield = g.equip_shield;
            if (k == 0) {
                aw.boots = g.equip_boot;
                aw.mask = g.equip_head;
            } else if (const auto own = CoopLocalHotkeyP2::TheBoard().Get(k)) {
                aw.boots = own->boots;
                aw.mask = own->head;
            }
            CoopLocalArmorSync::TheBoard().Set(k, aw);
        }
    }
    // Consume once for both the health step and the actor's return.
    const auto p2_refusal = CoopLocalVoidOut::TheGate().TakeRefusal(1);
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        const Extra& e = extra_[Index(k)];
        const std::uint64_t actor = e.wanted ? ActorOf(k) : 0;
        if (mp_first && e.wanted && actor != 0) {
            if (const auto mp = CoopLocalMagic::MpOf(deps_.read, actor); mp && mp->mp_addr != mp_first->mp_addr) {
                mp_seats.push_back({k, mp->mp});
                mp_addr[static_cast<std::size_t>(k)] = mp->mp_addr;
            }
        }
        M::Respawn::In r;
        // (shared hearts: no respawn of its own; its lethal hit empties the pool instead, CoopLocalHearts)
        r.on = moments_sw_.respawn && e.wanted && want.players >= 2 && !shared_hearts;
        r.actor = actor;
        std::optional<M::Life> extra_life =
            (e.wanted && actor != 0 && (r.on || shared_hearts || (first && (heart_containers_allowed_ || heal_pickups))))
                ? M::LifeOf(deps_.read, actor)
                : std::nullopt;
        // Poll lethal hit BEFORE SyncContainer / Own-Hearts heals so a same-frame lethal hit does not heal a dying P2.
        r.lethal = life_guard_.TakeLethal(k);
        const bool extra_up = respawn_[Index(k)].Now() == M::Respawn::Phase::up && !r.lethal && extra_life && extra_life->life > 0;
        // Never carry a dead seat, a pooled life, or a reward into the next actor.
        const bool independent = k == 1 && e.wanted && !e.lost && want.players == 2 && !shared_hearts &&
                                 !heart_piece_gained && !p1_down_ && !r.lethal &&
                                 respawn_[Index(k)].Now() == M::Respawn::Phase::up &&
                                 (!extra_life || (extra_life->life > 0 && extra_life->entry != first_entry_));
        const bool live_pair = playing && first && extra_up && first->most == extra_life->most;
        if (k == 1) {
            if (!independent) retained_life_.Clear();
            else if (!actor) retained_life_.Absent();
            else if (live_pair) {
                const auto value = retained_life_.Replacement(actor, extra_life->entry, first->life,
                                                               extra_life->life, extra_life->most);
                if (value && deps_.write) {
                    const auto check = M::LifeOf(deps_.read, actor);
                    if (check && check->entry == extra_life->entry && check->life == extra_life->life &&
                        check->most == extra_life->most &&
                        deps_.write(check->entry + M::addr::kEntryValue, &*value, sizeof *value)) {
                        extra_life->life = *value;
                        Say("own hearts: player 2 kept " + std::to_string(*value) + " quarters after transfer (spawned with " +
                            std::to_string(check->life) + ")");
                    }
                }
            }
        }
        // A P2-initiated pickup can leave the whole-screen reward waiting
        // forever on P1's old maximum. Mirror the witnessed increase before
        // the next gauge update, without changing ownership of normal hearts.
        if (k == 1 && partner_container_.Step(
                playing && first && first->life > 0 && extra_up && !e.lost && heart_containers_allowed_ &&
                    first->entry != extra_life->entry && deps_.write,
                item_intro_ && game_event_, first ? first->most_entry : 0, first ? first->most : 0,
                extra_life ? extra_life->most_entry : 0, extra_life ? extra_life->most : 0)) {
            const auto check = M::LifeOf(deps_.read, g.first_actor);
            const auto other = M::LifeOf(deps_.read, actor);
            const std::int32_t value = extra_life->most;
            if (check && other && check->entry == first->entry && check->most_entry == first->most_entry &&
                check->most == first->most && check->life == first->life &&
                other->most_entry == extra_life->most_entry && other->most == value && other->life > 0 &&
                deps_.write(first->most_entry + M::addr::kEntryValue, &value, sizeof value)) {
                first->most = value;
                if (deps_.write(first->entry + M::addr::kEntryValue, &value, sizeof value)) first->life = value;
                if (!pool_seats.empty()) pool_seats.front() = {0, first->life, first->most, false};
                retained_life_.Clear();
                Say("heart container from player 2: player 1 now " + std::to_string(first->life) +
                    "/" + std::to_string(value) + " quarters");
            }
        }
        // Heart container / 4th heart piece sync (P1 -> extra): runs before Respawn and Shared Hearts pooling so
        // both Own Hearts and Shared Hearts see the new max_life (and full heal in Own Hearts) on the exact same frame.
        if (playing && first && extra_life && heart_containers_allowed_ && deps_.write) {
            const CoopLocalHearts::ContainerOut co = CoopLocalHearts::SyncContainer(
                true, shared_hearts, extra_up,
                first->entry, first->most_entry, first->most,
                extra_life->entry, extra_life->most_entry, extra_life->life, extra_life->most);
            if (co.write_most) {
                const std::int32_t old_most = extra_life->most;
                const std::int32_t new_most = *co.write_most;
                if (deps_.write(extra_life->most_entry + M::addr::kEntryValue, &new_most, sizeof new_most)) {
                    extra_life->most = new_most;
                    bool healed = false;
                    if (co.write_life) {
                        const std::int32_t new_life = *co.write_life;
                        if (deps_.write(extra_life->entry + M::addr::kEntryValue, &new_life, sizeof new_life)) {
                            extra_life->life = new_life;
                            healed = true;
                        }
                    }
                    Say("player " + std::to_string(k + 1) + "'s max hearts: " + std::to_string(old_most) + " -> " +
                        std::to_string(new_most) + " quarters (heart container" + (healed ? ", healed to full" : "") + ")");
                }
            }
        }
        recover(k, extra_life ? &*extra_life : nullptr, extra_up);
        if (k == 1 && live_pair && p2_refusal == CoopLocalVoidOut::Kind::fall &&
            extra_life->entry != first->entry && voidout_[0].Now() == CoopLocalVoidOut::Seat::Phase::up) {
            CoopLocalTransition::Vec3 pos{};
            if (deps_.read && deps_.read(actor + CoopNativePlayer::addr::kActorPosition, pos.data(), sizeof pos)) {
                const auto cost = CoopLocalVoidOut::LavaCost(p2_refusal, g.scene, pos[1],
                                                             CoopLocalHeartsFx::TheBoard().Get().defense_up);
                if (cost > 0) {
                    // The old actor can stay live for two seconds. Store a nonlethal loss once so
                    // neither the shared pool nor actor retention sees the old value as a later heal.
                    const auto check = M::LifeOf(deps_.read, actor);
                    if (check && check->entry == extra_life->entry && check->life > 0) {
                        const std::int32_t left = std::max(0, check->life - cost);
                        if (!left || (deps_.write && deps_.write(check->entry + M::addr::kEntryValue, &left, sizeof left))) {
                            extra_life->life = left;
                            r.lethal = left == 0;
                            Say("transition: player 2 lava return costs " + std::to_string(cost) + " quarters");
                        }
                    }
                }
            }
        }
        if (r.on) r.life = extra_life;
        r.first_entry = first_entry_;
        r.now_s = now;
        const M::Respawn::Out out = respawn_[Index(k)].Step(r);
        if (independent && live_pair) {
            if (out.down || r.lethal) retained_life_.Clear();
            else retained_life_.Remember(actor, extra_life->entry, extra_life->life, extra_life->most,
                                         !game_event_ && !away_now_[0].hidden && !voidout_now_[0].hidden);
        }
        life_guard_.Set(k, StepDownGuard(k, r, out, first && first->life > 0));   // (rc2r1-gameover, B109)
        if (pool_first && e.wanted && actor != 0) {
            // its last quarter heart held back as with its own hearts (moments' guard), its life in the pool
            if (extra_life && extra_life->entry != pool_first->entry) {
                life_guard_.Set(k, extra_life->component);
                pool_seats.push_back({k, extra_life->life, extra_life->most, r.lethal});
                pool_entry[static_cast<std::size_t>(k)] = extra_life->entry;
            }
        }
        const std::string who = "player " + std::to_string(k + 1);
        if (out.shared && !shared_said_[Index(k)])
            Say(who + "'s hearts are player 1's (one life entry): its death is the game's own");
        shared_said_[Index(k)] = shared_said_[Index(k)] || out.shared;
        if (out.down) Say(who + " ran out of hearts: hides, then comes back beside player 1");
        if (out.write && r.life && deps_.write) {
            const std::int32_t full = *out.write;
            const bool ok = deps_.write(r.life->entry + M::addr::kEntryValue, &full, sizeof full);
            Say(who + "'s hearts: " + std::to_string(r.life->life) + " -> " + std::to_string(full) + " quarters" +
                (ok ? "" : " (not written)"));
        }
        if (out.arrive) Say(who + " is back beside player 1");
        respawn_now_[Index(k)] = out;
        if (e.wanted && (actor == 0 || out.hidden)) in.players_live = false;
    }
    // (rc2-auto-25) an extra player's void-out is its own: the gate, each seat's hide and come back, the probe. After
    // the hearts respawn's step (fix round 3), so the gate sees this frame's hides: hearts gone this frame already mean
    // "not in play" (before, one frame still refused a request of hers as a void-out). Her own hide counts at once.
    StepVoidOut(want, g.loading, g.first_actor, first ? std::optional<std::int32_t>(first->life) : std::nullopt, p2_refusal);
    if (CoopLocalInputTrace::Enabled() && facts_.game && HasSeats() && g.first_actor != 0 && deps_.read && deps_.main_base) {
        const std::uint64_t p2_actor = ActorOf(1);
        if (p2_actor != 0) {
            std::uint64_t b2 = 0;
            std::int32_t st2[4] = {};
            ReadPad(1, &b2, st2);
            const auto& cmds = CoopLocalDrinkHalf::TheCommands();
            const std::string trace = CoopLocalInputTrace::The().Step(
                frame_.load(std::memory_order_relaxed), CoopLocalInputTrace::NowMs(), deps_.main_base(), g.first_actor,
                p2_actor, p1_buttons_was_.load(std::memory_order_relaxed), b2, cmds.anim[0], cmds.anim[1], deps_.read);
            if (!trace.empty()) Say(trace);
        }
    }
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++)
        if (extra_[Index(k)].wanted && voidout_now_[Index(k)].hidden) in.players_live = false;
    const CoopLocalHearts::Out pool = hearts_pool_.Step(shared_hearts && !g.loading && !new_scene, pool_seats, shared_pickups);
    if (pool.pool && !hearts_said_) Say("shared hearts: every Link's hearts are one pool (the Hearts row)");
    hearts_said_ = hearts_said_ || pool.pool.has_value();
    static int pool_said = 0;   // (a pool starts again at each scene change: said 40 times at most)
    if (pool.started && pool_said++ < 40) Say("shared hearts: the pool starts from player 1's " + std::to_string(*pool.pool) + " quarters");
    if (pool.emptied) Say("shared hearts: the pool is empty: the game over is player 1's (the game's own)");
    for (const CoopLocalHearts::Write& w : pool.writes) {
        const std::uint64_t entry = pool_entry[static_cast<std::size_t>(std::clamp(w.player, 0, CoopLocalInput::kMostExtra))];
        if (entry == 0 || !deps_.write) continue;
        const std::int32_t v = w.life;
        deps_.write(entry + M::addr::kEntryValue, &v, sizeof v);
    }
    static const bool record_health = [] {
        const char* value = std::getenv("LICHII_COOP_QA_POSITIONS");
        return value && std::strcmp(value, "1") == 0;
    }();
    if (record_health && local && facts_.game && g.first_actor && ActorOf(1)) {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        static std::int64_t next = 0;
        if (ms >= next || total > 0) {
            next = ms + 1000;
            const auto hp = [&](std::uint64_t actor) {
                const auto l = M::LifeOf(deps_.read, actor);
                return l ? std::to_string(l->life) + "/" + std::to_string(l->most) : std::string("?");
            };
            Say("QA life at " + std::to_string(ms) + " ms in " + g.scene + ": P1 " + hp(g.first_actor) +
                ", P2 " + hp(ActorOf(1)) + " quarters");
        }
    }
    const CoopLocalMagic::Out mp_out =
        magic_pool_.Step(pool_magic, g.mp_max, mp_seats, CoopLocalMagic::TheLensDrain().Take());
    if (mp_out.pool && !magic_said_) {
        magic_said_ = true;
        Say("shared magic: every local Player's MpController shares one MP pool (LICHII_COOP_LOCAL_SHARED_MAGIC=0: off)");
    }
    for (const CoopLocalMagic::Write& w : mp_out.writes) {
        const std::uint64_t addr = mp_addr[static_cast<std::size_t>(std::clamp(w.player, 0, CoopLocalInput::kMostExtra))];
        if (addr == 0 || !deps_.write) continue;
        const std::int32_t v = w.mp;
        deps_.write(addr, &v, sizeof v);
    }
    {   // (cullfix: every 10 s while split by alternate frames, when the two half rules differed; 60 lines at most)
        static auto next = std::chrono::steady_clock::now();
        static int lines = 0;
        const auto t = std::chrono::steady_clock::now();
        if (alt_switch_ && t >= next && lines < 60) {
            next = t + std::chrono::seconds(10);
            const std::uint64_t differ = half_differ_.exchange(0, std::memory_order_relaxed);
            const std::uint64_t builds = half_builds_.exchange(0, std::memory_order_relaxed);
            if (differ > 0) {
                lines++;
                Say("views: " + std::to_string(differ) + " of " + std::to_string(builds) + " view builds in 10 s were player 1's by the " +
                    "nearer eye but within 0.5 m of player 2's (the cameras close): " +
                    (cullfix_sw_.exact_half ? "put in player 1's half" : "put in player 2's half (LICHII_COOP_LOCAL_EXACT_HALF=0)"));
            }
        }
    }
    // (coop_local_leave.h, B080) the loading fade's set-ups so far: whole from a scene change's event to its load
    menus_.Live(in.views);
    in.fades = menus_.Fades();
    moments_now_ = moments_.Step(in);
    StepLeaveLog(in.views);
    if (moments_now_.scene_changed && local)
        Say("a new scene (" + moments_.Scene() + "): every player goes" +
            (moments_now_.hold ? "; extra players are made beside player 1 once it stands there" : ""));
    if (moments_now_.why != moments_said_) {
        static int said = 0;
        if (in.views && moments_sw_.on && said < 400) {
            said++;
            Say(std::string("views: ") + (moments_now_.whole ? "whole: " : "") + M::Text(moments_now_.why));
        }
        moments_said_ = moments_now_.why;
    }
}

// (rc2-auto-25, coop_local_voidout.h) The calc thread, each frame the moments step: arm the event-request gate (an
// extra player's void-out request is refused while player 1 is alive and not falling), hide a refused player until
// its Player is gone, recreate it at its own foothold when proven or beside player 1, and log the probe's lines (every event the game asks for while
// split, the last one before each scene load; repeats counted, a cap or a lost request said: ProbeLog).
void Game::StepVoidOut(const CoopLocalView::Want& want, bool loading, std::uint64_t first_actor,
                       std::optional<std::int32_t> first_life, CoopLocalVoidOut::Kind p2_refusal) {
    namespace V = CoopLocalVoidOut;
    V::Gate& gate = V::TheGate();
    voidout_stepped_ = true;
    const bool split = want.players >= 2;
    const std::int64_t now = V::NowMs();
    voidout_p1_drop_.Step(facts_.game && facts_.position && first_actor != 0 ? std::optional<float>((*facts_.position)[1])
                                                                            : std::nullopt, now);
    V::ArmIn a;
    a.on = voidout_sw_.on && split;
    a.heights = voidout_sw_.heights;
    a.game = facts_.game && first_actor != 0;
    a.event = cutscene_;
    a.loading = loading;
    a.p1_life = first_life;
    a.p1_drop = voidout_p1_drop_.Of();
    std::array<std::uint64_t, V::kMostExtra> actors{};
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        const std::size_t i = Index(k);
        const Extra& e = extra_[i];
        const std::uint64_t actor = e.wanted ? ActorOf(k) : 0;
        actors[i] = actor;
        std::optional<float> y;
        std::array<float, 3> at{};
        if (actor != 0 && deps_.read && deps_.read(actor + CoopNativePlayer::addr::kActorPosition, at.data(), sizeof at))
            y = at[1];
        voidout_drop_[i].Step(y, now);
        V::Seat::In s;
        s.on = voidout_sw_.on && split && e.wanted;
        const auto refused = k == 1 ? p2_refusal : gate.TakeRefusal(k);
        s.refused = refused != V::Kind::none;
        s.actor = actor;
        s.now_ms = now;
        const V::Seat::Out out = voidout_[i].Step(s);
        voidout_now_[i] = out;
        if (k == 1 && out.began) retained_life_.Transfer();
        gate.SetGone(k, out.gone_since_ms);
        if (out.ended) gate.EndEpisode(k);
        bool returned = false;
        if (k == 1) {
            const CoopLocalTransition::Actors pair{first_actor, actor};
            const auto& anim = CoopLocalDrinkHalf::TheCommands().anim;
            if (!CoopLocalTransition::Enabled() || !s.on || !a.game || a.event || loading ||
                !first_life || *first_life <= 0 || a.p1_drop >= V::kP1FallingM || e.lost ||
                respawn_now_[i].hidden || away_now_[i].hidden || out.gave_up || CoopLocalTandem::The().P1Mounted() ||
                (fall_return_.SpawnAt() && !fall_return_.SpawnAt(first_actor))) {
                fall_return_.Reset();
            } else if (out.began) {
                if (y && !CoopLocalTransition::Suspended(anim[0])) fall_return_.Begin(refused, pair, at, now);
                else fall_return_.Reset();
                if (fall_return_.SpawnAt()) Say("transition: player 2 fell, using her last foothold");
            } else if (out.arrive || fall_return_.Settling()) {
                if (const auto move = fall_return_.Arrive(pair, at, anim[1], now); move && y && deps_.main_base) {
                    TheSpawnRescue().Follow(deps_.main_base(), *move);
                    spawn_trail_.Clear();
                    Say("transition: player 1 follows player 2 to her own return point");
                    returned = true;
                }
            } else if (voidout_[i].Now() == V::Seat::Phase::up) {
                if (y) fall_return_.Observe(pair, at, anim[1], now);
                else fall_return_.Reset();
            }
        }
        if (out.began && (k != 1 || !fall_return_.SpawnAt())) Say(V::FellText(k));
        if (out.arrive && !returned && (k != 1 || !fall_return_.Settling())) Say(V::BackText(k));
        if (out.gave_up) Say(V::GaveUpText(k, out.stale));
        a.live[i] = actor != 0 && !out.hidden && !respawn_now_[i].hidden && !away_now_[i].hidden &&
                    respawn_[i].Now() == CoopLocalMoments::Respawn::Phase::up;
        a.drop[i] = voidout_drop_[i].Of();
    }
    voidout_arm_ = V::Arming(a);
    gate.SetActors(a.on && a.game ? first_actor : 0, actors);
    gate.Publish(voidout_arm_);
    gate.SetSplit(split);
    if (gate.TakeLetThrough()) Say(V::LetThroughText());
    // (review round 2: the log is complete or says that it is not; said once, so a missing line shows the probe off)
    if (split && voidout_sw_.probe && !std::exchange(voidout_on_said_, true)) Say(V::OnText(voidout_sw_, moments_sw_.on));
    V::Seen seen;
    while (gate.PopSeen(seen)) {   // (read every frame; only the split's are kept and said)
        if (!split) continue;
        if (seen.at_ms >= voidout_last_ms_) voidout_last_ = seen.name, voidout_last_ms_ = seen.at_ms;
        if (!voidout_sw_.probe) continue;
        const V::ProbeLog::Out o = voidout_log_.Add(seen);   // (a repeat is counted, a cap says so once)
        for (const std::string& line : o.before) Say(line);
        if (o.say)
            Say(V::SeenText(seen, voidout_p1_drop_.Now(), voidout_p1_drop_.Of(), first_life, voidout_drop_[0].Now(),
                            voidout_drop_[0].Of(), voidout_arm_) +
                (o.id != 0 ? "; line " + std::to_string(o.id) : std::string()));
        for (const std::string& line : o.after) Say(line);
    }
    const std::uint32_t lost = gate.TakeKeyLost();
    if (voidout_sw_.probe)
        for (const std::string& line : voidout_log_.Step(now, split ? gate.EpisodeNo() : 0, lost, !split)) Say(line);
    const bool load_now = loading || !facts_.game;
    if (split && voidout_sw_.probe && load_now && !voidout_loading_) {
        const V::ProbeLog::Out o = voidout_log_.Load();
        if (o.say)
            Say(std::string("void-out probe: a scene load began; the last event the game asked for while split: ") +
                (voidout_last_.empty() ? std::string("none")
                                       : "'" + voidout_last_ + "' " + std::to_string(now - voidout_last_ms_) + " ms before"));
        for (const std::string& line : o.after) Say(line);
    }
    voidout_loading_ = load_now;
}

// (rc2-auto-25) The moments step did not run this frame (the title, a load with its views off): the gate idles (no
// stale arm, no open episode) and the probe's pending repeat counts are said now, never dropped.
void Game::VoidOutIdle() {
    fall_return_.Reset();
    namespace V = CoopLocalVoidOut;
    V::Gate& gate = V::TheGate();
    gate.Idle();
    const std::uint32_t lost = gate.TakeKeyLost();
    if (!voidout_sw_.probe || (lost == 0 && !voidout_log_.Pending())) return;
    for (const std::string& line : voidout_log_.Step(V::NowMs(), 0, lost, true)) Say(line);
}

std::int32_t Game::LifeStep(std::uint64_t component, std::int32_t sum) {
    if (life_guard_.Whose(component) == 0) return sum;
    std::uint64_t entry = 0;
    std::int32_t life = 0;
    if (!deps_.read(component + CoopLocalMoments::addr::kLifeValue, &entry, 8) || entry == 0 ||
        !deps_.read(entry + CoopLocalMoments::addr::kEntryValue, &life, 4))
        return sum;
    return life_guard_.Step(component, life, sum);
}

std::int32_t LifeStep(std::uint64_t component, std::int32_t sum) {
    Game* game = Installed();
    return game ? game->LifeStep(component, sum) : sum;
}

// (rc2r1-gameover, B109, coop_local_down_guard.h) The calc thread, right after extra player `player`'s respawn step: her
// guard stays on her Player while she waits to hide (down, then back until she is live), so a second hit before the
// Director deletes her can never take her last quarter heart and start the game's own death and Game Over. A life read
// of 0 while she waits is lifted to 1 quarter. Returns the component for the Life step to guard (0: none).
std::uint64_t Game::StepDownGuard(int player, const CoopLocalMoments::Respawn::In& r,
                                  const CoopLocalMoments::Respawn::Out& out, bool p1_alive) {
    CoopLocalDownGuard::In d;
    d.on = r.on, d.actor = r.actor, d.life = r.life, d.shared = out.shared, d.guard = out.guard;
    d.went_down = out.down, d.lethal = r.lethal;
    d.waiting = respawn_[Index(player)].Now() != CoopLocalMoments::Respawn::Phase::up;
    d.event = cutscene_, d.p1_alive = p1_alive, d.now_s = r.now_s;
    const CoopLocalDownGuard::Out o = down_guard_[Index(player)].Step(down_sw_, d, "player " + std::to_string(player + 1));
    if (o.lift && r.life && deps_.write) {
        const std::int32_t v = *o.lift;
        deps_.write(r.life->entry + CoopLocalMoments::addr::kEntryValue, &v, sizeof v);
    }
    if (down_sw_.probe)
        for (const std::string& n : o.notes) Say(n);
    return o.guard;
}

void Game::ViewRatio(std::uint64_t projection, float* ratio) {
    if (!view_on_.load(std::memory_order_relaxed) || projection == 0 || projection != world_projection_.load() || !ratio ||
        !(*ratio > 0.0f))
        return;
    *ratio *= view_xf_[4].load(std::memory_order_relaxed);
    world_ratio_ = *ratio;
}

void Game::ViewRows(std::uint64_t view, float* r0, float* r1, const float* r3, int site) {
    if (!view_on_.load(std::memory_order_relaxed)) return;
    bool p2 = false;
    if (site == 0) {
        if (!r0 || !r1 || !r3 || !CoopLocalSplit::PerspectiveW(r3) ||
            !CoopLocalSplit::HasRatio(r0, r1, world_ratio_.load(std::memory_order_relaxed)))
            return;
        world_view_ = view;
        if (alt_switch_ && view_xf2_[0].load() > 0.0f) {   // (alternate frames: player 2's view by its eye, view+0's rows)
            float m[12];
            if (deps_.read && deps_.read(view, m, sizeof m)) {
                const CoopLocalSplit::Vec3 e = CoopLocalSplit::ViewEye(m);
                std::lock_guard lk(alt_mu_);
                // (cullfix: and nearer player 2's eyes than player 1's, coop_local_cullfix.h; LICHII_COOP_LOCAL_EXACT_HALF=0: 0.5 m alone)
                p2 = CoopLocalCullFix::IsP2(e, alt_eye_, alt_eyes_, alt_p1_eye_, alt_p1_eyes_, cullfix_sw_.exact_half);
                // (cullfix, the log: builds the 0.5 m rule alone and the nearer-eye rule put in different halves)
                const bool loose = CoopLocalCullFix::IsP2(e, alt_eye_, alt_eyes_, alt_p1_eye_, alt_p1_eyes_, false);
                const bool exact = CoopLocalCullFix::IsP2(e, alt_eye_, alt_eyes_, alt_p1_eye_, alt_p1_eyes_, true);
                if (loose != exact) half_differ_.fetch_add(1, std::memory_order_relaxed);
                half_builds_.fetch_add(1, std::memory_order_relaxed);
            }
        }
        alt_p2_view_ = p2;
    } else if (view == 0 || view != world_view_.load(std::memory_order_relaxed)) {
        return;
    } else {
        p2 = alt_switch_ && alt_p2_view_.load(std::memory_order_relaxed);
    }
    const auto& xf = p2 ? view_xf2_ : view_xf_;
    if (r0) CoopLocalSplit::ApplyRow(r0, xf[0].load(), xf[2].load());
    if (r1) CoopLocalSplit::ApplyRow(r1, xf[1].load(), xf[3].load());
}

void Game::NoteViewBuild() {
    last_view_ms_.store(std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch()).count(),
                        std::memory_order_relaxed);
}

// (coop_local_menu_merge.h) The calc thread: whether player 2's pad goes into player 1's now; the change said.
void Game::StepMerge(bool canvas_menu, bool frozen, int players) {
    const bool on = CoopLocalMenuMerge::MergeNow(merge_sw_, HasSeats(), canvas_menu, frozen, cutscene_);
    if (on != merge_on_.load(std::memory_order_relaxed) && merge_said_ < 200) {
        merge_said_++;
        Say(on ? std::string("menus: either player's pad works the menu now (") +
                     (canvas_menu ? "a menu canvas" : "the world is frozen: pause, a menu or a load") + ")"
               : std::string("menus: each player's pad is their own again"));
    }
    merge_on_.store(on, std::memory_order_relaxed);
    // (research, round M7: why the moments did or did not see the pause with alternate frames; every 10 s, 12 times)
    const auto now = std::chrono::steady_clock::now();
    if (HasSeats() && diag_said_ < 12 && now >= diag_next_) {
        diag_next_ = now + std::chrono::seconds(10);
        diag_said_++;
        const std::int64_t last = last_view_ms_.load(std::memory_order_relaxed);
        const std::int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
        char line[480];
        std::snprintf(line, sizeof line,
                      "moments check: players %d, canvas menu %d, frozen %d (last view build %lld ms ago), event %d, "
                      "views %s (%s), split %d, merge %d; HUD site: calls %llu, HUD rows %llu, keep-whole %llu, "
                      "fitted %llu, last m11*2160 %.3f, last vtable %#llx",
                      players, canvas_menu ? 1 : 0, frozen ? 1 : 0, static_cast<long long>(last ? now_ms - last : -1),
                      cutscene_ ? 1 : 0, moments_now_.whole ? "whole" : "split", CoopLocalMoments::Text(moments_now_.why),
                      hud_on_.load() ? 1 : 0, on ? 1 : 0,
                      static_cast<unsigned long long>(hud_diag_[0].exchange(0)), static_cast<unsigned long long>(hud_diag_[1].exchange(0)),
                      static_cast<unsigned long long>(hud_diag_[2].exchange(0)), static_cast<unsigned long long>(hud_diag_[3].exchange(0)),
                      static_cast<double>(hud_m11_.load() * 2160.0f), static_cast<unsigned long long>(hud_vt_.load()));
        Say(line);
    }
}

std::uint64_t Game::MenuMerge(std::uint64_t buttons, std::int32_t stick[4]) const {
    // (rc2-auto-6, coop_local_qs_settle.h: player 1's L / R waits while the split comes back after a load)
    const CoopLocalQsSettle::Live& settle = CoopLocalQsSettle::The();
    const CoopLocalQuickSwap::Snapshot settle_qs = qs_.Now();
    buttons = settle.P1(buttons, settle_qs.guard);
    // (rc2-b022, coop_local_p1map_probe.h) Left-stick pushes per seat, for the minimap probe; her own push flips HER
    // module minimap (fix B) while split, with no menu merging the pads and no carousel of hers up
    static const bool p2_map_toggle = CoopLocalP1MapProbe::P2ToggleFrom();
    CoopLocalP1MapProbe::TheBoard().Pads(buttons, NowMs(),
                                         hud_on_.load(std::memory_order_relaxed) && !merge_on_.load(std::memory_order_relaxed) &&
                                             !CoopLocalGuides::Carousel().Covers(1),
                                         p2_map_toggle, [this](int k, std::uint64_t* b) {
                                             std::int32_t s[4] = {};
                                             return HasSeats() && ReadPad(k, b, s);   // (alone: no extra pad read)
                                         });
    // (round M8: player 1's plus or minus while split: whole at once, Game::See)
    const std::uint64_t was = p1_buttons_was_.exchange(buttons, std::memory_order_relaxed);
    if (press_switch_ && hud_on_.load(std::memory_order_relaxed) && CoopLocalSplit::MenuPressed(buttons, was)) {
        press_ms_.store(std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch()).count(),
                        std::memory_order_relaxed);
        p1_press_seen_.fetch_add(1, std::memory_order_relaxed);
    }
    // Capture player 1's own buttons BEFORE player 2's minus is ORed in, so QuickSwap / QsNoPause see true ownership.
    const std::uint64_t own_buttons = buttons;   // (rc2-qs-nopause N4)
    // (round M8b: player 2's minus reaches no menu read of its own; while split it is player 1's too, so either
    // player opens the map, whole at once like the pause)
    if (press_switch_ && hud_on_.load(std::memory_order_relaxed))
        for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
            std::uint64_t b = 0;
            std::int32_t s[4] = {};
            if (ReadPad(k, &b, s)) buttons |= b & (1ull << 11);
        }
    // (coop_local_quickswap.h: a carousel's opener alone works it, and an extra player's L / R opens their own)
    bool qs_alone = false;
    std::int32_t own_stick[4] = {};
    if (stick != nullptr) std::memcpy(own_stick, stick, sizeof own_stick);
    buttons = qs_.OnPad(buttons, stick,
                        [this](int k, std::uint64_t* b, std::int32_t* s) { return ReadPad(k, b, s); }, &qs_alone);
    // (rc2-qs-nopause) Only in local split play (Live::Local, set by the split step), or while a drop's latch is on
    // (it outlasts a load).
    if (CoopLocalQsNoPause::Live& np = CoopLocalQsNoPause::The(); np.Switch().on && (np.Local() || np.DropSeat() >= 0)) {
        // (B3: plus / minus on any seat, latched here before the game's calc step can ask for the pause screen's pause)
        bool menu = (own_buttons & CoopLocalQsNoPause::kMenu) != 0;
        for (int k = 1; k <= CoopLocalInput::kMostExtra && !menu; k++) {
            std::uint64_t b = 0;
            std::int32_t s[4] = {};
            menu = ReadPad(k, &b, s) && (b & CoopLocalQsNoPause::kMenu) != 0;
        }
        np.NoteMenu(menu, NowMs());
        // (N4) An extra player's carousel reads her own controller while the world runs: controller 0 is player 1's
        // own pad, so player 1's Link moves, with her L / R only while it is armed (the game's open trigger, review
        // B1). (N6) A drop withholds the opener's L / R until she lets go. Still no merge of her pad (qs_alone).
        const CoopLocalQsNoPause::PadOut po = np.Pad(own_buttons, buttons, [&](int seat) {
            if (seat == 0) return (own_buttons & CoopLocalQsNoPause::kOpen) != 0;
            std::uint64_t b = 0;
            std::int32_t s[4] = {};
            return ReadPad(seat, &b, s) && (b & CoopLocalQsNoPause::kOpen) != 0;
        });
        buttons = po.word;
        if (po.own_stick && stick != nullptr) std::memcpy(stick, own_stick, sizeof own_stick);
    }
    // (coop_local_ocarina_p2.h: an Ocarina player 2's d-pad opened is played and put away with her pad)
    bool oc_alone = false;
    buttons = CoopLocalOcarinaP2::The().OnPad(buttons, stick,
                                              [this](int k, std::uint64_t* b, std::int32_t* s) { return ReadPad(k, b, s); }, &oc_alone);
    qs_alone = qs_alone || oc_alone;
    // (rc2r1-textbox, coop_local_talk_half.h: in an extra player's own event her pad works the game's text box;
    // when QsPadSwap already traded controller 0 and hers, leave P1's Npad 0 untouched so P1 keeps moving freely)
    const bool talk_swapped = CoopLocalQsPadSwap::The().Swap().Active() && CoopLocalTalkHalf::The().HoldSeat() >= 1;
    if (!qs_alone && !talk_swapped)
        buttons = CoopLocalTalkHalf::The().OnPad(buttons, stick, [this](int k, std::uint64_t* b, std::int32_t* s) { return ReadPad(k, b, s); });
    if (stick == nullptr || qs_alone || !merge_on_.load(std::memory_order_relaxed) ||
        settle.NoMerge(buttons, settle_qs.owner, true))   // (rc2-auto-6 S3: a carousel with no session is player 1's)
        return settle.Word(buttons, settle_qs.guard);
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        std::uint64_t b = 0;
        std::int32_t s[4] = {};
        static const bool merge_ls = CoopLocalP1MapProbe::MergeLsFrom();   // (rc2-b022 fix A: never her left-stick push)
        if (ReadPad(k, &b, s)) buttons = CoopLocalMenuMerge::Merge(buttons, stick, CoopLocalP1MapProbe::TheBoard().Merged(k, b, merge_ls), s);
    }
    return settle.Word(buttons, settle_qs.guard);   // (rc2-auto-6 S1: no L / R from any pad while it waits)
}

void Game::AltEye(const CoopLocalSplit::Vec3& eye) {
    std::lock_guard lk(alt_mu_);
    alt_eye_[1] = alt_eye_[0];
    alt_eye_[0] = eye;
    alt_eyes_ = alt_eyes_ < 2 ? alt_eyes_ + 1 : 2;
}

void Game::AltEyeP1(const CoopLocalSplit::Vec3& eye) {
    if (!std::isfinite(eye[0] + eye[1] + eye[2])) return;
    std::lock_guard lk(alt_mu_);
    alt_p1_eye_[1] = alt_p1_eye_[0];
    alt_p1_eye_[0] = eye;
    alt_p1_eyes_ = alt_p1_eyes_ < 2 ? alt_p1_eyes_ + 1 : 2;
}

void Game::ViewShift(float out[2]) const {
    const bool on = view_on_.load(std::memory_order_relaxed);
    out[0] = on ? view_xf_[2].load() : 0.0f;
    out[1] = on ? view_xf_[3].load() : 0.0f;
}

void Game::HudFit(std::uint64_t canvas, float r0[4], float r1[4]) {
    hud_diag_[0].fetch_add(1, std::memory_order_relaxed);   // (research, round M7b: calls, HUD rows, keep-whole, fitted)
    CoopLocalPlaceCard::TheWatch().Note(canvas, deps_.read);   // (rc2-auto-10: the place-name card's screen, for player 2's copy)
    CoopLocalMirrorGame::Note(canvas, deps_.read);   // (rc2hud-10-b: the shared screens, for the other half's copy)
    {   // (patch 0026: a keep-whole canvas means a menu is open; noted before the HUD's own checks)
        std::uint64_t v = 0;
        if (canvas >= 0x1b8 && deps_.read(canvas - 0x1b8, &v, 8)) {
            menus_.Canvas(v, frame_.load(std::memory_order_relaxed));
            CoopLocalPrompts::The().Note(v, frame_.load(std::memory_order_relaxed));   // (F6b: when each screen came up)
            CoopLocalTalkHalf::The().NoteScreen(v, canvas - 0x1b8);   // (rc2r1-textbox: the text boxes' screens)
            if (v == CoopLocalP1MapSeen::kMapMenuScreen) CoopLocalP1MapSeen::The().Screen();   // (rc2ui-hud2 review B1)
            if (v == CoopLocalP1Dpad::kPlayerStatusScreen) {   // (rc2hud-1: his hearts' screen drawn; the probe of its d-pad row)
                CoopLocalP1Dpad::Status().Screen();
                CoopLocalP1DpadProbe::TheCanvasProbe().OnCanvas(canvas - 0x1b8, SplitNow(), deps_.read,
                                                                [this](const std::string& line) { Say(line); });
            }
            if (v == CoopLocalQuickSwap::kBackdropScreen)   // (rc2r1-quickswap S4: counted for the probe)
                qs_backdrop_.store(frame_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed),
                    CoopLocalQsPadSwap::The().NoteBackdropCanvas();
            else if (CoopLocalSplit::KeepsWhole(v))
                keep_other_.store(frame_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
            hud_vt_.store(v, std::memory_order_relaxed);
            if (CoopLocalSplit::KeepsWhole(v)) hud_diag_[2].fetch_add(1, std::memory_order_relaxed);
            // (rc2-qs-nopause N3) The carousel's still blurred capture of the whole window is not drawn while the world
            // runs under it: it would lay a frozen picture over the other half. Its projection's two rows to zero: every
            // corner at one point, nothing drawn. (LICHII_COOP_LOCAL_QS_NOPAUSE_BLUR=1: drawn as before)
            if (v == CoopLocalQuickSwap::kBackdropScreen && r0 != nullptr && r1 != nullptr &&
                CoopLocalQsNoPause::The().HideBlur()) {
                for (int i = 0; i < 4; i++) r0[i] = 0.0f, r1[i] = 0.0f;
                return;
            }
        }
    }
    if (r1 != nullptr) hud_m11_.store(r1[1], std::memory_order_relaxed);
    if (std::uint64_t v = 0; canvas >= 0x1b8 && deps_.read(canvas - 0x1b8, &v, 8) && v == CoopLocalNaviHint::kPlayerStatusScreen)
        CoopLocalNaviHint::TheScreen().Note(canvas - 0x1b8);   // (rc2hud-3: PlayerStatus_00's screen, for the Navi hint watch)
    if (hud_stored_switch_) {   // (round M8: noted here, written by the calc thread each frame; HudCanvases)
        if (!hud_switch_ || r1 == nullptr || !CoopLocalSplit::IsHudProjection(r1)) return;
        hud_diag_[1].fetch_add(1, std::memory_order_relaxed);
        std::uint64_t vt = 0;
        if (canvas < CoopLocalSplit::kCanvasScreen || !deps_.read(canvas - CoopLocalSplit::kCanvasScreen, &vt, 8) ||
            CoopLocalSplit::KeepsWhole(vt))
            return;
        const bool fresh = hud_canvases_.Note(canvas, vt, frame_.load(std::memory_order_relaxed));
        CoopLocalRoute::The().NoteCanvas(vt);   // (rc2hud-10: the log says once which routed screens have a canvas)
        if (hud_noted_said_.fetch_add(1, std::memory_order_relaxed) < 60) {
            char line[200];
            std::snprintf(line, sizeof line, "HUD: canvas %#llx (screen vtable %#llx) %s; m00*3840 %.3f",
                          static_cast<unsigned long long>(canvas), static_cast<unsigned long long>(vt),
                          fresh ? "noted" : "set up again", r0 ? static_cast<double>(r0[0] * 3840.0f) : 0.0);
            Say(line);
        }
        return;
    }
    if (!hud_switch_ || !hud_on_.load(std::memory_order_relaxed) || !CoopLocalSplit::IsHudProjection(r1)) return;
    hud_diag_[1].fetch_add(1, std::memory_order_relaxed);
    std::uint64_t vt = 0;
    if (canvas < 0x1b8 || !deps_.read(canvas - 0x1b8, &vt, 8) || CoopLocalSplit::KeepsWhole(vt)) return;
    const CoopLocalSplit::Fit f{hud_fit_[0].load(), hud_fit_[1].load(), hud_fit_[2].load(), hud_fit_[3].load()};
    CoopLocalSplit::ApplyFit(r0, r1, f);
    hud_diag_[3].fetch_add(1, std::memory_order_relaxed);
}

void HudFit(std::uint64_t canvas, float r0[4], float r1[4]) {
    if (Game* game = Installed()) game->HudFit(canvas, r0, r1);
}

void ViewRatio(std::uint64_t projection, float* ratio) {
    if (Game* game = Installed()) game->ViewRatio(projection, ratio);
}
void ViewRows(std::uint64_t view, float* r0, float* r1, const float* r3, int site) {
    if (Game* game = Installed()) game->ViewRows(view, r0, r1, r3, site);
}
void ViewShift(float out[2]) {
    out[0] = out[1] = 0.0f;
    if (Game* game = Installed()) game->ViewShift(out);
}

void AutoStart(int slot) { g_auto_slot = slot; }

std::optional<CoopPuppet::Vec3> FirstLink() {
    Game* game = Installed();
    return game ? game->FirstLink() : std::nullopt;
}

void ForceViews(int players) {
    if (Game* game = Installed()) game->ForceViews(players);
}

std::vector<SeatNow> Seats() {
    Game* game = Installed();
    return game ? game->Seats() : std::vector<SeatNow>{};
}

bool HasSeats() {
    Game* game = Installed();
    return game != nullptr && game->HasSeats();
}

std::optional<std::uint32_t> SeatItem(int player) {
    Game* game = Installed();
    return game != nullptr ? game->QuickSwap().ItemOf(player) : std::nullopt;
}

void MoveSeatActor(int player, const std::array<float, 3>& at) {
    Game* game = Installed();
    if (game == nullptr || player < 1 || player > CoopLocalInput::kMostExtra) return;
    const std::uint64_t main_base = g_main_base_cached.load(std::memory_order_relaxed);
    if (main_base == 0) return;
    std::uint64_t actor = 0;
    for (const SeatNow& s : game->Seats()) {
        if (s.player == player) {
            actor = s.actor;
            break;
        }
    }
    if (actor != 0) TheSpawnRescue().Ask(player, main_base, actor, at);
}

}  // namespace CoopLocalGame
