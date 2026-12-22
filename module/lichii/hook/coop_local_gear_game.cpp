// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: Saria's gear, the game side (coop_local_gear.h). Credit: ChaoticSPARTAN1.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

#include "coop_local_piece_shape.h"   // (ledger #2: the hammer's held pose)
#include "coop_colors.h"
#include "coop_fairy.h"
#include "coop_local_gear.h"
#include "coop_local_held.h"
#include "coop_local_stick.h"
#include "coop_local_hook_draw.h"
#include "coop_local_boomerang.h"   // (rc2r1-boomerang)
#include "coop_local_game.h"        // (rc2r1-boomerang: the split is on)
#include "coop_local_saria.h"
#include "coop_native_player.h"
#include "coop_pose.h"
#include "coop_unequip.h"
#include "coop_local_hand_lock.h"
#include "coop_local_bodyframe.h"   // (rc2r1-shield, B108: measure only)
#include "coop_local_hook_aim_game.h"
#include "coop_local_audio.h"
#include "coop_local_shot_aim.h"
#include "coop_puppet_sound.h"

namespace CoopLocalGear {

namespace {

namespace a = CoopPuppet::addr;

constexpr std::array<const char*, 4> kBones{"Weapon_L", "Weapon_R", "Pod_A", "Ph_ArmStrap"};
constexpr std::uint32_t kMaxPieceBones = 64;   // a held piece's skeleton (CoopPose::kMaxPieceBones); bigger: its actor only
constexpr std::uint64_t kProbeMs = 250;

template <typename T>
bool ReadAt(CoopPuppet::Guest& guest, std::uint64_t address, T& out) {
    return address != 0 && guest.Read(address, &out, sizeof(T));
}

std::string Hex(std::uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%llx", static_cast<unsigned long long>(v));
    return b;
}

// An actor's name (the char* at actor + 0x260), read up to each 8-byte boundary at a time; "" when unreadable.
std::string NameOf(CoopPuppet::Guest& guest, std::uint64_t actor) {
    std::uint64_t text = 0;
    if (!ReadAt(guest, actor + 0x260, text) || text == 0) return {};
    std::string name;
    std::uint64_t at = text;
    while (name.size() < 64) {
        char step[8] = {};
        const std::size_t count = 8 - static_cast<std::size_t>(at % 8);
        if (!guest.Read(at, step, count)) return {};
        for (std::size_t i = 0; i < count; ++i) {
            if (step[i] == 0) return name;
            name += step[i];
        }
        at += count;
    }
    return {};
}

std::uint64_t EquipmentUserOf(CoopPuppet::Guest& guest, std::uint64_t actor) {
    std::uint64_t parts = 0, eu = 0;
    if (!ReadAt(guest, actor + a::kActorParts, parts) || parts == 0 || !ReadAt(guest, parts + a::kPartsEquipmentUser, eu)) return 0;
    return eu;
}

// The piece in hand slot `slot` of an EquipmentUser.
struct Piece {
    bool readable = false;       // the link was read
    std::uint64_t actor = 0;     // 0: the slot is empty
    std::uint32_t state = 0;
    std::string name;
    Vec3 at{};
    CoopPuppet::Mat3 rows{};
    bool Present() const { return actor != 0 && state == a::kStatePresent; }
};
Piece PieceIn(CoopPuppet::Guest& guest, std::uint64_t eu, std::uint32_t slot, bool place) {
    Piece p;
    const std::uint64_t link = eu + a::kEquipSlots + a::kEquipSlotStride * slot;
    std::uint32_t id = 0xFFFFFFFFu, holder_id = 0;
    if (eu == 0 || !ReadAt(guest, link + a::kEquipSlotId, id)) return p;
    p.readable = true;
    std::uint64_t holder = 0, actor = 0;
    if (id == 0xFFFFFFFFu) return p;
    if (!ReadAt(guest, link + a::kEquipSlotHolder, holder) || holder == 0 ||
        !ReadAt(guest, holder + a::kHolderId, holder_id) || holder_id != id ||
        !ReadAt(guest, holder + a::kHolderActor, actor) || actor == 0 || !ReadAt(guest, actor + a::kActorState, p.state)) {
        p.readable = false;
        return p;
    }
    p.actor = actor;
    p.name = NameOf(guest, actor);
    if (place && (!ReadAt(guest, actor + a::kActorPosition, p.at) || !ReadAt(guest, actor + a::kActorRotation, p.rows))) {
        p.actor = 0;
        p.readable = false;
    }
    return p;
}

struct Seat {
    int player = 0;
    std::uint64_t source = 0, puppet = 0, block = 0;
    bool shown = false;
};

struct Wanted {
    std::optional<std::string> weapon, shield;
    std::string anim;
};

struct Carried {
    std::uint64_t piece = 0;
    Vec3 before{}, after{};
};

struct SeatState {
    CarryMemo memo;
    std::uint64_t said_piece = 0;
    CarryNo said_no = CarryNo::ok;
    std::uint64_t carried = 0, kept = 0, skipped = 0, log_ms = 0, probe_ms = 0;
    // (round 3, coop_local_held.h H1 / H3)
    std::uint64_t regrip_said = 0, regrips = 0, shown = 0;
    std::string regrip_no_said;
    std::vector<std::string> held_said;   // her Player's pieces named once in the log (the probe)
    // (RC2, coop_local_held.h H1b / H3c)
    CoopLocalHeld::GripMemo grips;
    std::uint64_t memo_grips = 0, learned = 0;
    CarryMemo thrown_memo;
    CoopLocalHeld::ThrownGate thrown_gate;   // (review B2: carried only while held, never again once let go)
    std::uint64_t thrown_said = 0, thrown_carried = 0, walk_said = 0, thrown_piece = 0;
    std::string anim_said;
    int grip_adult = -1;
    // (rc2-hookhand, coop_local_hook_draw.h: her Player's own held pieces, are they DRAWN)
    CoopLocalHookDraw::Watch hook_watch, boom_watch, thrown_watch;
    std::string hook_name, boom_name, thrown_name;   // (the let-go line's name)
    std::uint64_t boom_actor = 0, boom_walk_ms = 0;  // the kid's boomerang pinned at her Player's hand (the walk's find)
    std::uint64_t seen_ms = 0, seen_piece = 0;       // the draw check of this frame, for the attach probe's lines
    CoopLocalHookDraw::Gate seen_before = CoopLocalHookDraw::Gate::unreadable, seen_after = CoopLocalHookDraw::Gate::unreadable;
    bool adult = false;
    // (rc2r1-boomerang, coop_local_boomerang.h: the pinned boomerang carried to her hand and shown; its hold's tally)
    CarryMemo boom_memo;
    CoopLocalBoomerang::Tally boom_tally;
    // (RC3.0.3: Bow/Slingshot aim redirect, prepared NormalArrow/DekuNut carry, Hookshot Sight_Line & chain shift)
    CarryMemo arrow_memo, nut_memo;
    CoopLocalHookDraw::Watch arrow_watch;
    std::string arrow_name;
    std::array<std::uint64_t, 8> redirected_projs{};
    std::size_t redirected_next = 0;
    CoopLocalShotAim::SightShiftMemo sight_memo;
    CoopLocalShotAim::ChainShiftMemo chain_memo;
    Vec3 last_hook_move{};
    bool has_hook_xform = false;
    std::uint64_t arrow_aim_said = 0, seed_aim_said = 0, arrow_carry_said = 0, sight_shift_said = 0;
    std::uint64_t nut_carry_said = 0, chain_shift_said = 0;
};

struct State {
    std::vector<Seat> seats;
    Sync sync;
    std::uint64_t next_read_ms = 0;
    std::array<SeatState, CoopLocalInput::kMostExtra> seat{};
    std::map<std::uint64_t, std::array<int, kBones.size()>> bones;   // by a skeleton's local array
};
State& S() {
    static State s;
    return s;
}
std::mutex g_wanted_mutex;
std::array<Wanted, CoopLocalInput::kMostExtra> g_wanted;

void Say(const Log& log, const std::string& line) {
    if (log) log("coop: puppet: local gear: " + line);
}

// One body's bones, true places.
struct Body {
    bool ok = false;
    bool adult = false;
    Vec3 at{};
    M4 root{};
    std::array<M4, kBones.size()> world{};
    std::array<Vec3, kBones.size()> place{};
    std::array<bool, kBones.size()> have{};
};
Body BodyOf(CoopPuppet::Guest& guest, std::uint64_t actor) {
    Body b;
    State& st = S();
    const auto view = CoopPose::SkeletonViewOf(guest, actor);
    if (!view || view->world == 0 || !ReadAt(guest, actor + a::kActorPosition, b.at) || !Finite(b.at) ||
        !guest.Read(view->world, b.root.data(), sizeof b.root) || !Finite(b.root)) {
        return b;
    }
    auto it = st.bones.find(view->local);
    if (it == st.bones.end()) {
        if (st.bones.size() >= 32) st.bones.clear();   // (skeletons come and go with their actors)
        std::vector<std::string> names(kBones.begin(), kBones.end());
        const std::vector<int> found = CoopPose::BoneIndicesOf(guest, actor, names);
        std::array<int, kBones.size()> index{};
        index.fill(-1);
        for (std::size_t i = 0; i < index.size() && i < found.size(); ++i) index[i] = found[i];
        it = st.bones.emplace(view->local, index).first;
    }
    b.adult = view->model.find("Adult") != std::string::npos;
    for (std::size_t i = 0; i < kBones.size(); ++i) {
        const int bone = it->second[i];
        if (bone < 0 || static_cast<std::uint32_t>(bone) >= view->count) continue;
        if (!guest.Read(view->world + 0x40ull * static_cast<std::uint64_t>(bone), b.world[i].data(), sizeof(M4)) ||
            !Finite(b.world[i])) {
            continue;
        }
        b.place[i] = TruePlace(b.world[i], b.at, b.root);
        b.have[i] = true;
    }
    b.ok = true;
    return b;
}

Hands HandsOf(const Body& b) {
    Hands h;
    for (std::size_t i = 0; i < 2; ++i) {
        h.at[i] = b.place[i];
        h.have[i] = b.have[i];
    }
    return h;
}

const char* Text(CarryNo no) {
    switch (no) {
    case CarryNo::ok: return "ok";
    case CarryNo::not_finite: return "a place is not a number";
    case CarryNo::no_hand: return "no hand bone found on both bodies";
    case CarryNo::not_in_hand: return "it is not at her Player's hand";
    case CarryNo::too_far: return "her hand is too far from her Player's";
    }
    return "";
}

// F7: her Player's own hookshot / longshot carried to her hand. Only floats of the piece are written: its actor's
// place (and rows in `full`), the pending ones, and its own skeleton's world matrices. Returns what was moved.
std::optional<Carried> Carry(CoopPuppet::Guest& guest, std::uint64_t main_base, const Seat& seat, SeatState& ss,
                             const Body& link, const Body& her, std::uint64_t link_eu, std::uint64_t now_ms,
                             const Log& log) {
    const Switches& sw = TheSwitches();
    std::optional<Carried> out;
    bool any = false;
    for (std::uint32_t slot = 0; slot < 8 && !out; ++slot) {
        const Piece p = PieceIn(guest, link_eu, slot, true);
        // (round 3 H3: bombs and nuts too, coop_local_held.h; the hookshot by gear's own switch)
        if (!p.Present() || !CoopLocalHeld::CarriedToHer(CoopLocalHeld::TheSwitches(), p.name, sw.hook_carry != Switches::Carry::off) ||
            !Finite(p.at))
            continue;
        any = true;
        const auto shift_sight = [&](std::uint64_t actor, const std::string& name, const Vec3& m_xf) {
            if (!CoopLocalShotAim::TheSwitches().sight_shift || !CoopLocalHookDraw::IsHookName(name) || main_base == 0) return;
            const CoopLocalShotAim::ReadFn r = [&guest](std::uint64_t addr, void* out_buf, std::size_t n) {
                return guest.Read(addr, out_buf, n);
            };
            const CoopLocalShotAim::WriteFn w = [&guest](std::uint64_t addr, const void* in_buf, std::size_t n) {
                return guest.Write(addr, in_buf, n);
            };
            // Pure translation (her hand - hidden Link hand): avoids wild wrist-roll swing from rigid rotation.
            const auto xform = [&](const Vec3& old_p0) -> Vec3 { return Moved(old_p0, m_xf); };
            CoopLocalShotAim::SightShiftReport rep{};
            if (CoopLocalShotAim::ShiftHookSightLine(main_base, r, w, actor, xform, &ss.sight_memo, &rep) &&
                ss.sight_shift_said < 6) {
                ++ss.sight_shift_said;
                char text[280];
                std::snprintf(text, sizeof text,
                              "player %d: shifted %s Sight_Line (h1=%d h2=%d) origin (%.2f,%.2f,%.2f)->(%.2f,%.2f,%.2f) len %.2f",
                              seat.player + 1, name.c_str(), rep.h1_shifted ? 1 : 0, rep.h2_shifted ? 1 : 0,
                              static_cast<double>(rep.old_p0[0]), static_cast<double>(rep.old_p0[1]),
                              static_cast<double>(rep.old_p0[2]), static_cast<double>(rep.new_p0[0]),
                              static_cast<double>(rep.new_p0[1]), static_cast<double>(rep.new_p0[2]),
                              static_cast<double>(rep.beam_len));
                Say(log, text);
            }
        };
        if (!ss.memo.Fresh(p.actor, p.at)) {   // (the game did not place it anew: it is where the last carry left it)
            ++ss.kept;
            if (ss.has_hook_xform && CoopLocalHookDraw::IsHookName(p.name)) {
                shift_sight(p.actor, p.name, ss.last_hook_move);
            }
            continue;
        }
        CarryNo why = CarryNo::ok;
        const auto plan = PlanCarry(p.at, HandsOf(link), HandsOf(her), &why);
        if (!plan) {
            ++ss.skipped;
            if (ss.said_no != why || ss.said_piece != p.actor) {
                ss.said_no = why;
                ss.said_piece = p.actor;
                Say(log, "player " + std::to_string(seat.player + 1) + "'s '" + p.name + "' " + Hex(p.actor) +
                             " is not carried to her hand: " + Text(why));
            }
            continue;
        }
        const auto h = static_cast<std::size_t>(plan->hand);
        std::optional<Rigid> rigid, rigid_array;
        // (RC2 H3b: a hook goes with her hand's turn as well, coop_local_held.h CarryTurns)
        const CoopLocalHeld::CarryMode gear_mode = sw.hook_carry == Switches::Carry::full    ? CoopLocalHeld::CarryMode::full
                                                   : sw.hook_carry == Switches::Carry::actor ? CoopLocalHeld::CarryMode::actor
                                                   : sw.hook_carry == Switches::Carry::move  ? CoopLocalHeld::CarryMode::move
                                                                                             : CoopLocalHeld::CarryMode::off;
        const bool turns = CoopLocalHeld::CarryTurns(CoopLocalHeld::TheSwitches(), gear_mode, p.name);
        if (turns) {
            const auto ta = Turn(link.world[h]), tb = Turn(her.world[h]);
            if (ta && tb) {
                rigid = RigidBetween(*ta, link.place[h], *tb, her.place[h]);
                // (the piece's world array is kept in its owner's frame: her Player's)
                const Vec3 origin{link.at[0] - link.root[12], link.at[1] - link.root[13], link.at[2] - link.root[14]};
                rigid_array = RigidBetween(*ta, Vec3{link.world[h][12], link.world[h][13], link.world[h][14]}, *tb,
                                           Vec3{her.place[h][0] - origin[0], her.place[h][1] - origin[1],
                                                her.place[h][2] - origin[2]});
            }
        }
        const Vec3 at = rigid ? Moved(p.at, *rigid) : Moved(p.at, plan->move);
        if (!Finite(at)) continue;
        guest.Write(p.actor + a::kActorPosition, at.data(), sizeof at);
        guest.Write(p.actor + a::kActorPositionRequest, at.data(), sizeof at);
        if (rigid) {
            const CoopPuppet::Mat3 rows = MovedActorRows(p.rows, *rigid);
            guest.Write(p.actor + a::kActorRotation, rows.data(), sizeof rows);
            guest.Write(p.actor + a::kActorRotationRequest, rows.data(), sizeof rows);
        }
        std::uint32_t bones_moved = 0;
        if (sw.hook_carry != Switches::Carry::actor || CoopLocalHeld::IsStick(p.name)) {
            const auto view = CoopPose::SkeletonViewOf(guest, p.actor);
            if (view && view->world != 0 && view->count > 0 && view->count <= kMaxPieceBones) {
                std::vector<M4> world(view->count);
                if (guest.Read(view->world, world.data(), world.size() * sizeof(M4)) &&
                    std::all_of(world.begin(), world.end(), [](const M4& m) { return Finite(m); })) {
                    for (M4& m : world) m = rigid_array ? Moved(m, *rigid_array) : Moved(m, plan->move);
                    guest.Write(view->world, world.data(), world.size() * sizeof(M4));
                    bones_moved = view->count;
                }
            }
        }
        ss.memo.Wrote(p.actor, at);
        ++ss.carried;
        // (RC3.0.3) Shift Hookshot/Longshot ELink2 Sight_Line emitter origins (Handle 1 + Handle 2) from hidden Link's
        // taller hand to Saria's carried muzzle using pure hand translation (avoids wrist-roll swing).
        if (CoopLocalHookDraw::IsHookName(p.name)) {
            ss.last_hook_move = plan->move;
            ss.has_hook_xform = true;
            shift_sight(p.actor, p.name, plan->move);
        }
        // (round 3 H3) The carried piece is what is seen of it: our hide bit off (the carry line of round saa2 said
        // `model mask 0x80`: carried to her hand, never drawn). Never her Player's own model.
        std::uint8_t was_mask = 0xff;
        if (CoopLocalHeld::TheSwitches().show && !CoopLocalHeld::IsStick(p.name)) {
            const std::uint64_t pm = CoopColors::ModelOf(guest, p.actor);
            if (pm != 0 && pm != CoopColors::ModelOf(guest, seat.source) &&
                ReadAt(guest, pm + CoopLocalSaria::hide::kMask, was_mask) && (was_mask & CoopLocalSaria::hide::kOurs) != 0) {
                CoopLocalSaria::SetModelHidden(guest, pm, false);
                ++ss.shown;
            }
        }
        if (ss.said_piece != p.actor || ss.said_no != CarryNo::ok) {
            ss.said_piece = p.actor;
            ss.said_no = CarryNo::ok;
            std::uint8_t mask = 0;
            const std::uint64_t model = CoopColors::ModelOf(guest, p.actor);
            const bool have_mask = ReadAt(guest, model + CoopLocalSaria::hide::kMask, mask);
            char text[320];
            std::snprintf(text, sizeof text,
                          "player %d's '%s' %s (slot %u, her Player's own piece) is carried to her hand: %s, %.3f m; it "
                          "sat %.3f m from her Player's hand; %u bone matrices; mode %s; model mask %s%s",
                          seat.player + 1, p.name.c_str(), Hex(p.actor).c_str(), slot, kBones[h],
                          static_cast<double>(plan->length), static_cast<double>(plan->from_hand), bones_moved,
                          turns ? (rigid ? "full" : "full (no turn: move)")
                          : sw.hook_carry == Switches::Carry::actor ? "actor" : "move",
                          have_mask ? Hex(mask).c_str() : "?",
                          was_mask != 0xff && (was_mask & CoopLocalSaria::hide::kOurs) != 0 ? " (our hide bit taken off: drawn)" : "");
            Say(log, text);
        }
        out = Carried{p.actor, p.at, at};
    }
    if (!any) {
        ss.memo.Forget();
        ss.sight_memo.Forget();
        ss.has_hook_xform = false;
    }
    if (sw.debug && any && now_ms - ss.log_ms >= 1000) {
        ss.log_ms = now_ms;
        Say(log, "player " + std::to_string(seat.player + 1) + ": hookshot carry: " + std::to_string(ss.carried) +
                     " frames carried, " + std::to_string(ss.kept) + " found as left (the game did not place it anew), " +
                     std::to_string(ss.skipped) + " not carried");
    }
    return out;
}

// rc2-hookhand: the attach probe's tail on a piece the draw check saw this frame (review B2: named, never proof).
std::string GatesText(const SeatState& ss) {
    return std::string(" gates-open ") + CoopLocalHookDraw::OpenText(ss.seen_after) + " (game: " +
           CoopLocalHookDraw::Text(ss.seen_before) + "; not proof)";
}

// F8 / F9: the lines of one seat.
void Probe(CoopPuppet::Guest& guest, const Seat& seat, const SeatState& ss, const Body& link, const Body& her,
           std::uint64_t link_eu, const std::optional<Carried>& carried, std::uint64_t now_ms, const Log& log) {
    if (!log) return;
    std::string anim;
    {
        std::lock_guard lock(g_wanted_mutex);
        anim = g_wanted[static_cast<std::size_t>(seat.player - 1)].anim;
    }
    const std::uint64_t her_eu = EquipmentUserOf(guest, seat.puppet);
    const float hand_l = link.have[0] && her.have[0] ? Dist(link.place[0], her.place[0]) : -1.0f;
    const float hand_r = link.have[1] && her.have[1] ? Dist(link.place[1], her.place[1]) : -1.0f;
    const std::vector<Vec3> link_places(link.place.begin(), link.place.end()), her_places(her.place.begin(), her.place.end());
    const std::vector<char> link_have(link.have.begin(), link.have.end()), her_have(her.have.begin(), her.have.end());
    const std::string who = "coop: attach: P" + std::to_string(seat.player + 1) + (link.adult ? " adult" : " kid");
    for (std::uint32_t slot = 0; slot < 7; ++slot) {
        Piece lp = PieceIn(guest, link_eu, slot, true);
        Piece hp = PieceIn(guest, her_eu, slot, true);
        bool is_carried = false, hidden = false;
        if (lp.Present() && !hp.Present() &&
            (CoopPuppet::GearIsUnsafe(lp.name) || CoopLocalHeld::ShownByPlayer(CoopLocalHeld::TheSwitches(), lp.name))) {
            // (her Player's own piece is the one she holds: where the game had it, and where the carry put it; with
            // no carry this frame both are where it is now)
            is_carried = true;
            hp = lp;
            if (carried && lp.actor == carried->piece) {
                hp.at = carried->after;
                lp.at = carried->before;
            }
            // (round 3 H3: the metric says whether it is drawn at all; attach-report.py's `free` form)
            std::uint8_t mask = 0;
            const std::uint64_t pm = CoopColors::ModelOf(guest, lp.actor);
            hidden = pm == 0 || !ReadAt(guest, pm + CoopLocalSaria::hide::kMask, mask) || mask != 0;
            float to_hand = -1.0f;
            for (std::size_t h = 0; h < 2; ++h)
                if (her.have[h] && (to_hand < 0 || Dist(hp.at, her.place[h]) < to_hand)) to_hand = Dist(hp.at, her.place[h]);
            // (rc2-hookhand: `to hand` is the carry's own computed place and stays so (review B1: reading the
            // skeleton back gives our own write again). With the draw lines on, `hidden` also counts a draw gate we
            // model as shut after our writes, and the gates are named; none of it proves the piece is drawn.)
            std::string gates;
            if (CoopLocalHookDraw::TheSwitches().log && ss.seen_ms == now_ms && ss.seen_piece == lp.actor) {
                hidden = hidden || CoopLocalHookDraw::Shut(ss.seen_after);
                gates = GatesText(ss);
            }
            char text[320];
            std::snprintf(text, sizeof text, " free '%s' to hand %.3f hidden %d anim '%s'%s", lp.name.c_str(),
                          static_cast<double>(to_hand), hidden ? 1 : 0, anim.c_str(), gates.c_str());
            log(who + text);
        }
        if (!lp.Present() && !hp.Present()) continue;
        if (lp.Present() != hp.Present()) {
            const Piece& one = lp.Present() ? lp : hp;
            const int bone = Nearest(one.at, lp.Present() ? link_places : her_places, lp.Present() ? link_have : her_have);
            char text[320];
            std::snprintf(text, sizeof text, " mismatch slot %u '%s': %s has it (%.3f m from %s), %s not (state %u)", slot,
                          one.name.c_str(), lp.Present() ? "her Player" : "she",
                          bone >= 0 ? static_cast<double>(Dist(one.at, (lp.Present() ? link_places : her_places)[static_cast<std::size_t>(bone)])) : -1.0,
                          bone >= 0 ? kBones[static_cast<std::size_t>(bone)] : "-", lp.Present() ? "she has" : "her Player has",
                          lp.Present() ? hp.state : lp.state);
            log(who + text);
            continue;
        }
        const int bone = Nearest(lp.at, link_places, link_have);
        if (bone < 0 || !her.have[static_cast<std::size_t>(bone)]) continue;
        const auto b = static_cast<std::size_t>(bone);
        ProbeSlot line;
        line.player = seat.player;
        line.adult = link.adult;
        line.slot = slot;
        line.piece = lp.name + (is_carried ? (hidden ? "(carried, hidden)" : "(carried)") : "");
        line.bone = kBones[b];
        line.anim = anim;
        line.hand_l = hand_l;
        line.hand_r = hand_r;
        line.src_d = Dist(lp.at, link.place[b]);
        line.d = Dist(hp.at, her.place[b]);
        const auto lt = Turn(link.world[b]), ht = Turn(her.world[b]);
        line.src_ang = lt ? AngleDeg(TurnOfActorRows(lp.rows), *lt) : -1.0f;
        line.ang = ht ? AngleDeg(TurnOfActorRows(hp.rows), *ht) : -1.0f;
        log(ProbeLine(line));
    }
    // F9: what a shot, a thrown or a carried thing of her Player's starts off by (its hands against hers).
    char text[240];
    std::snprintf(text, sizeof text, " hands L %.3f R %.3f up L %.3f R %.3f root %.3f anim '%s'", static_cast<double>(hand_l),
                  static_cast<double>(hand_r), link.have[0] && her.have[0] ? static_cast<double>(link.place[0][1] - her.place[0][1]) : -1.0,
                  link.have[1] && her.have[1] ? static_cast<double>(link.place[1][1] - her.place[1][1]) : -1.0,
                  static_cast<double>(Dist(link.at, her.at)), anim.c_str());
    log(who + text);
}

// Ledger B062 (coop_local_hand_lock.h), both parts OFF unless asked for. The trace (LICHII_COOP_LOCAL_HAND_TRACE=1)
// measures where her copy is against her hand on each frame the regrip reaches it, and never writes. The lock
// (LICHII_COOP_LOCAL_HAND_LOCK=1) puts her copy on the hand (or belt bone) her Player's piece is at on a frame the
// regrip leaves it, and learns what is seen (her copy's own grip on her hand, the hand of the last frames). `mode`:
// learn (the regrip put it), learn_in_hand (the regrip found it in her right hand), write (the regrip left it).
// `regrip`: the regrip's answer in short, for the trace. With both off: nothing at all (RC2).
enum class LockMode : std::uint8_t { learn, learn_in_hand, write };
const char* RegripCode(CoopLocalHeld::Grip2No w) {
    switch (w) {
    case CoopLocalHeld::Grip2No::ok: return "ok";
    case CoopLocalHeld::Grip2No::not_in_hand: return "not-in-hand";
    case CoopLocalHeld::Grip2No::right_hand: return "in-hand";
    case CoopLocalHeld::Grip2No::no_her_hand: return "no-her-hand";
    case CoopLocalHeld::Grip2No::copy_too_far: return "far";
    case CoopLocalHeld::Grip2No::not_at_other_hand: return "not-at-other-hand";
    }
    return "?";
}
void HandLock(CoopPuppet::Guest& guest, const Seat& seat, const SeatState& ss, const Body& link, const Body& her,
              const Piece& lp, const Piece& hp, std::uint64_t copy_world, const M4& lroot, const std::vector<M4>& copy,
              LockMode mode, bool regrip_bad_read, const char* regrip, const char* regrip_why, std::uint64_t now_ms,
              const Log& log) {
    namespace L = CoopLocalHandLock;
    const L::Switches& lw = L::TheSwitches();
    if ((!lw.on && !lw.trace) || copy.empty() || copy_world == 0) return;
    static L::Memory memory;
    struct Said {
        std::uint64_t said = 0, traced = 0;
        std::string said_key;
    };
    static std::array<L::Counts, CoopLocalInput::kMostExtra> counts{};
    static std::array<Said, CoopLocalInput::kMostExtra> saids{};
    const auto si = static_cast<std::size_t>(seat.player - 1) % counts.size();
    L::Counts& c = counts[si];
    Said& sd = saids[si];
    L::Kept& kept = memory.Of(seat.player, lp.name + (link.adult ? "@adult" : "@kid"));
    L::In in;
    for (std::size_t b = 0; b < L::kBoneCount; ++b) {
        in.player_bone[b] = link.world[b], in.player_true[b] = {link.place[b][0], link.place[b][1], link.place[b][2]};
        in.player_have[b] = link.have[b];
        in.her_bone[b] = her.world[b], in.her_true[b] = {her.place[b][0], her.place[b][1], her.place[b][2]};
        in.her_have[b] = her.have[b];
    }
    in.player_root = lroot, in.player_root_ok = Finite(lroot);
    in.player_actor = {lp.at[0], lp.at[1], lp.at[2]}, in.player_actor_ok = CoopLocalHeld::TheSwitches().grip_memo && Finite(lp.at);
    in.copy_root = copy[0];
    in.now_ms = now_ms, in.regrip_bad_read = regrip_bad_read;
    for (int h = 0; h < 2; ++h) kept.player[static_cast<std::size_t>(h)] = ss.grips.Get(lp.name, h);
    const L::Measure measure = L::MeasureOf(in);   // (before any write of ours)
    const int live = L::LiveHand(in);
    L::AfterFrame(kept, in, live, mode == LockMode::learn_in_hand);
    std::optional<L::Plan> plan;
    std::optional<std::vector<M4>> moved;
    std::optional<L::V3> at;
    L::No why = L::No::ok;
    bool can = false;
    if (mode == LockMode::learn) {
        c.Add(L::Event::regrip_put);
    } else if (mode == LockMode::learn_in_hand) {
        c.Add(L::Event::in_hand);
    } else {
        plan = L::PlanLock(in, kept, lw, &why);
        if (plan) {
            moved = L::Place(copy, plan->root);
            at = L::ActorPlace(in, *plan);
            if (!moved || !at) why = L::No::bad_grip;
        }
        can = plan && moved && at;
        if (can && lw.on) {
            guest.Write(copy_world, moved->data(), moved->size() * sizeof(M4));
            const Vec3 v{(*at)[0], (*at)[1], (*at)[2]};
            guest.Write(hp.actor + a::kActorPosition, v.data(), sizeof v);
            guest.Write(hp.actor + a::kActorPositionRequest, v.data(), sizeof v);
            c.Add(L::Event::put);
        } else if (can) {
            c.Add(L::Event::would_put);
        } else if (why == L::No::at_target) {
            c.Add(L::Event::there);
        } else {
            c.Add(L::Event::left);
        }
    }
    if (!log) return;
    // (review 1 B3: one line per frame, with the clocks, while her Player plays a traced animation)
    if (lw.trace && sd.traced < static_cast<std::uint64_t>(lw.trace_most)) {
        std::string anim;
        {
            std::lock_guard lock(g_wanted_mutex);
            anim = g_wanted[static_cast<std::size_t>(seat.player - 1)].anim;
        }
        if (L::TracedAnim(lw.trace_anims, anim)) {
            char what[200];
            if (mode == LockMode::learn)
                std::snprintf(what, sizeof what, "- (the regrip put it)");
            else if (mode == LockMode::learn_in_hand)
                std::snprintf(what, sizeof what, "- (in her hand)");
            else if (can)
                std::snprintf(what, sizeof what, "%s on %s from %.3f m (%s)", lw.on ? "put" : "off, would put",
                              kBones[static_cast<std::size_t>(plan->bone)], static_cast<double>(plan->off), L::Text(plan->from));
            else
                std::snprintf(what, sizeof what, "%s %s", lw.on ? "left:" : "off, would leave:", L::Text(why));
            L::TraceIn t;
            t.player = seat.player + 1, t.seq = ++sd.traced, t.now_ms = now_ms;
            t.wall_ms = L::WallMs();
            t.piece = hp.name, t.anim = anim, t.regrip = regrip, t.lock = what, t.m = measure;
            Say(log, L::TraceLine(t));
            if (sd.traced == static_cast<std::uint64_t>(lw.trace_most))
                Say(log, "player " + std::to_string(seat.player + 1) + ": hand trace: " + std::to_string(sd.traced) +
                             " lines, the most (LICHII_COOP_LOCAL_HAND_TRACE_MOST): no more");
        }
    }
    if (lw.on && lw.log && mode == LockMode::write) {
        const std::string key = hp.name + (can ? std::string(kBones[static_cast<std::size_t>(plan->bone)]) + L::Text(plan->anchor) + L::Text(plan->from)
                                               : std::string(L::Text(why)));
        if (key != sd.said_key && sd.said < 60) {
            ++sd.said;
            sd.said_key = key;
            char text[420];
            if (can)
                std::snprintf(text, sizeof text,
                              "player %d's copy of '%s' held on her %s by the hand lock (%s; grip: %s): it sat %.3f m off; %zu "
                              "bone matrices (the regrip: %s)",
                              seat.player + 1, hp.name.c_str(), kBones[static_cast<std::size_t>(plan->bone)], L::Text(plan->anchor),
                              L::Text(plan->from), static_cast<double>(plan->off), moved->size(), regrip_why);
            else
                std::snprintf(text, sizeof text, "player %d's copy of '%s' not moved by the hand lock: %s (the regrip: %s)",
                              seat.player + 1, hp.name.c_str(), L::Text(why), regrip_why);
            Say(log, text);
        }
    }
    if ((lw.on && lw.log) || lw.trace) {
        const std::string line = c.Line(seat.player + 1, now_ms);
        if (!line.empty()) Say(log, line);
    }
}

// Round 3 H1 (coop_local_held.h): her copy of a piece her Player holds in one hand, drawn in her other hand (the
// hammer: her copy bound to her Weapon_L, her Player's to its Weapon_R, 0.556 m apart). Every world entry of the copy
// is put on her same hand bone with her Player's grip; its actor's place follows its root. Only floats of the copy.
void Regrip(CoopPuppet::Guest& guest, const Seat& seat, SeatState& ss, const Body& link, const Body& her,
            std::uint64_t link_eu, std::uint64_t now_ms, const Log& log) {
    const std::uint64_t her_eu = EquipmentUserOf(guest, seat.puppet);
    if (her_eu == 0 || !link.have[0] || !link.have[1] || !her.have[0] || !her.have[1]) return;
    const CoopLocalHeld::Switches& hs = CoopLocalHeld::TheSwitches();   // (RC2 H1b)
    if (ss.grip_adult != (link.adult ? 1 : 0)) ss.grips.Forget(), ss.grip_adult = link.adult ? 1 : 0;   // (another body)
    for (std::uint32_t slot = 0; slot < 8; ++slot) {
        if (slot == kHandSlot[0] || slot == kHandSlot[1]) continue;   // (sword and shield: right on her, round saa2)
        // (review B1: with the memo off, round 3's read: its place is not needed, so a failed place read skips nothing)
        const Piece lp = PieceIn(guest, link_eu, slot, hs.grip_memo);
        const Piece hp = PieceIn(guest, her_eu, slot, true);
        if (!lp.Present() || !hp.Present() || lp.name != hp.name || CoopLocalHeld::IsHook(lp.name)) continue;
        const auto lv = CoopPose::SkeletonViewOf(guest, lp.actor);
        const auto hv = CoopPose::SkeletonViewOf(guest, hp.actor);
        if (!lv || !hv || lv->world == 0 || hv->world == 0 || hv->count == 0 || hv->count > kMaxPieceBones) continue;
        M4 lroot{};
        std::vector<M4> copy(hv->count);
        if (!guest.Read(lv->world, lroot.data(), sizeof lroot) || !Finite(lroot) ||
            !guest.Read(hv->world, copy.data(), copy.size() * sizeof(M4)) ||
            !std::all_of(copy.begin(), copy.end(), [](const M4& m) { return Finite(m); }))
            continue;
        // (ledger #2, coop_local_piece_shape.h) her copy of the hammer kept the model's bind (Skl_Root, its mesh, 0.555 m
        // out: flat at her hip, its head at her legs); it is given the held pose, Pose_Common, before the regrip moves it
        if (const CoopLocalPieceShape::Switches& ps = CoopLocalPieceShape::TheSwitches();
            ps.mode != CoopLocalPieceShape::Mode::off && CoopLocalPieceShape::Applies(hp.name) && copy.size() >= 2) {
            std::vector<M4> theirs;
            if (lv->count == hv->count) {
                theirs.resize(lv->count);
                if (!guest.Read(lv->world, theirs.data(), theirs.size() * sizeof(M4))) theirs.clear();
            }
            const CoopLocalPieceShape::Result shaped = CoopLocalPieceShape::Shape(ps, hp.name, copy, theirs);
            if (shaped.changed) {
                copy = shaped.entries;
                guest.Write(hv->world, copy.data(), copy.size() * sizeof(M4));
            }
            // (review B1) said once per piece and source, at most 40 lines per seat like the regrip: whether this frame
            // wrote is left out of the key, and a source that flips frame to frame stops at the cap
            static std::array<std::string, CoopLocalInput::kMostExtra> said{};
            static std::array<std::uint32_t, CoopLocalInput::kMostExtra> said_count{};
            const std::size_t at = static_cast<std::size_t>(seat.player - 1) % said.size();
            std::string& last = said[at];
            const std::string key = hp.name + CoopLocalPieceShape::Text(shaped.from) + CoopLocalPieceShape::Text(shaped.player);
            if (ps.log && key != last && shaped.before && said_count[at] < 40) {
                last = key;
                ++said_count[at];
                const auto b = CoopLocalPieceShape::LookOf(*shaped.before);
                const auto f = shaped.after ? CoopLocalPieceShape::LookOf(*shaped.after) : b;
                char text[360];
                std::snprintf(text, sizeof text,
                              "player %d's copy of '%s': hammer shape (%s) %s %s: its mesh bone sat %.3f m from the grip, "
                              "turned %.0f deg, size %.2f; now %.3f m, %.0f deg, %.2f (her Player's piece: %s)",
                              seat.player + 1, hp.name.c_str(), CoopLocalPieceShape::Text(ps.mode),
                              shaped.changed ? "put on from" : "unchanged, from", CoopLocalPieceShape::Text(shaped.from),
                              static_cast<double>(b.place), static_cast<double>(b.turn), static_cast<double>(b.scale),
                              static_cast<double>(f.place), static_cast<double>(f.turn), static_cast<double>(f.scale),
                              CoopLocalPieceShape::Text(shaped.player));
                Say(log, text);
            }
        }
        CoopLocalHeld::GripIn in;
        in.player_piece = {lroot[12], lroot[13], lroot[14]};
        in.copy = {copy[0][12], copy[0][13], copy[0][14]};
        std::array<CoopLocalHeld::V3, 2> link_true{};
        for (std::size_t h = 0; h < 2; ++h) {
            in.player_hand[h] = {link.world[h][12], link.world[h][13], link.world[h][14]};
            in.her_hand[h] = {her.world[h][12], her.world[h][13], her.world[h][14]};
            in.player_have[h] = link.have[h], in.her_have[h] = her.have[h];
            link_true[h] = {link.place[h][0], link.place[h][1], link.place[h][2]};
        }
        // (RC2 H1b: the hand from the piece's actor, which sits on its bone even while the skeleton trails)
        const int actor_hand =
            hs.grip_memo && Finite(lp.at) ? CoopLocalHeld::ActorHand({lp.at[0], lp.at[1], lp.at[2]}, link_true, in.player_have) : -1;
        const std::array<bool, 2> memo{ss.grips.Has(lp.name, 0), ss.grips.Has(lp.name, 1)};
        CoopLocalHeld::Grip2No why = CoopLocalHeld::Grip2No::ok;
        const auto plan = CoopLocalHeld::PlanGrip2(in, actor_hand, memo, hs.grip_memo, &why);
        // (a true grip is learned even when her copy is already right: it is there for the trailing frames)
        if (hs.grip_memo && why != CoopLocalHeld::Grip2No::not_in_hand) {
            int bone_hand = -1;
            float best = CoopLocalHeld::kLearn;
            for (int h = 0; h < 2; ++h)
                if (in.player_have[static_cast<std::size_t>(h)]) {
                    const float d = CoopLocalHeld::Dist(in.player_piece, in.player_hand[static_cast<std::size_t>(h)]);
                    if (d <= best) best = d, bone_hand = h;
                }
            if (bone_hand >= 0)
                if (const auto g = CoopLocalHeld::GripOf(lroot, link.world[static_cast<std::size_t>(bone_hand)])) {
                    if (!ss.grips.Has(lp.name, bone_hand)) {
                        ++ss.learned;
                        if (ss.regrip_said < 40) {
                            ++ss.regrip_said;
                            Say(log, "player " + std::to_string(seat.player + 1) + "'s grip of '" + lp.name + "' learned on " +
                                         kBones[static_cast<std::size_t>(bone_hand)] + " (its root on the bone)");
                        }
                    }
                    ss.grips.Learn(lp.name, bone_hand, *g);
                }
        }
        if (!plan) {
            const char* why_text = CoopLocalHeld::Text(why, hs.grip_memo);
            if (why != CoopLocalHeld::Grip2No::right_hand && ss.regrip_no_said != hp.name + why_text && ss.regrip_said < 40) {
                ++ss.regrip_said;
                ss.regrip_no_said = hp.name + why_text;
                Say(log, "player " + std::to_string(seat.player + 1) + "'s copy of '" + hp.name + "' (slot " +
                             std::to_string(slot) + ") not put in her hand: " + why_text);
            }
            // (ledger B062: the trace, and the opt-in lock)
            HandLock(guest, seat, ss, link, her, lp, hp, hv->world, lroot, copy,
                     why == CoopLocalHeld::Grip2No::right_hand ? LockMode::learn_in_hand : LockMode::write,
                     why == CoopLocalHeld::Grip2No::copy_too_far, RegripCode(why), why_text, now_ms, log);
            continue;
        }
        const auto h = static_cast<std::size_t>(plan->hand);
        std::optional<M4> root;
        if (plan->from == CoopLocalHeld::GripFrom::memo) {
            if (const auto g = ss.grips.Get(lp.name, plan->hand)) root = CoopLocalHeld::OnHand(*g, her.world[h]);
            if (root) ++ss.memo_grips;
        } else {
            root = CoopLocalHeld::GripRoot(lroot, link.world[h], her.world[h]);
        }
        const auto moved = root ? CoopLocalHeld::Regrip(copy, *root) : std::nullopt;
        Vec3 at = hp.at;
        if (moved)
            for (int c = 0; c < 3; ++c) at[static_cast<std::size_t>(c)] += (*moved)[0][12 + c] - copy[0][12 + c];
        if (!moved || !Finite(at) || Dist(at, hp.at) > kMaxCarry * 2) {   // (a step that big is a bad read)
            HandLock(guest, seat, ss, link, her, lp, hp, hv->world, lroot, copy, LockMode::write, false, "write-skipped",
                     "its write skipped", now_ms, log);
            continue;
        }
        HandLock(guest, seat, ss, link, her, lp, hp, hv->world, lroot, copy, LockMode::learn, false, "put", "put", now_ms, log);
        guest.Write(hv->world, moved->data(), moved->size() * sizeof(M4));
        guest.Write(hp.actor + a::kActorPosition, at.data(), sizeof at);
        guest.Write(hp.actor + a::kActorPositionRequest, at.data(), sizeof at);
        ++ss.regrips;
        const std::string said = hp.name + (plan->from == CoopLocalHeld::GripFrom::memo ? "memo" : "ok");
        if (ss.regrip_no_said != said && ss.regrip_said < 40) {
            ++ss.regrip_said;
            ss.regrip_no_said = said;
            char text[300];
            if (hs.grip_memo)
                std::snprintf(text, sizeof text,
                              "player %d's copy of '%s' (slot %u) put in her %s with her Player's grip%s: it sat %.3f m off "
                              "that hand; %zu bone matrices (%llu regrips, %llu by the kept grip)",
                              seat.player + 1, hp.name.c_str(), slot, kBones[h],
                              plan->from == CoopLocalHeld::GripFrom::memo ? " (kept)" : "", static_cast<double>(plan->off),
                              moved->size(), static_cast<unsigned long long>(ss.regrips),
                              static_cast<unsigned long long>(ss.memo_grips));
            else   // (the memo off: round 3's own line)
                std::snprintf(text, sizeof text,
                              "player %d's copy of '%s' (slot %u) put in her %s with her Player's grip: it sat %.3f m off that "
                              "hand; %zu bone matrices",
                              seat.player + 1, hp.name.c_str(), slot, kBones[h], static_cast<double>(plan->off), moved->size());
            Say(log, text);
        }
        (void)now_ms;
    }
}

// Round 3 H3 (the probe): every piece her Player has in its 8 hand slots and 13 armor links, once per name, with its
// model's hide mask, so a round sees where bombs and nuts are kept and whether anything of hers is hidden.
void HeldList(CoopPuppet::Guest& guest, const Seat& seat, SeatState& ss, std::uint64_t link_eu, const Log& log) {
    if (!log || ss.held_said.size() >= 48) return;
    const auto one = [&](std::uint64_t link, const char* what, std::uint32_t index) {
        std::uint32_t id = 0xFFFFFFFFu, state = 0;
        std::uint64_t holder = 0, piece = 0;
        if (!ReadAt(guest, link + a::kEquipSlotId, id) || id == 0xFFFFFFFFu || !ReadAt(guest, link + a::kEquipSlotHolder, holder) ||
            holder == 0 || !ReadAt(guest, holder + a::kHolderActor, piece) || piece == 0 || !ReadAt(guest, piece + a::kActorState, state))
            return;
        const std::string name = NameOf(guest, piece);
        const std::string key = name + "@" + what + std::to_string(index);
        if (name.empty() || std::find(ss.held_said.begin(), ss.held_said.end(), key) != ss.held_said.end()) return;
        ss.held_said.push_back(key);
        std::uint8_t mask = 0;
        const std::uint64_t pm = CoopColors::ModelOf(guest, piece);
        const bool have = pm != 0 && ReadAt(guest, pm + CoopLocalSaria::hide::kMask, mask);
        char text[260];
        std::snprintf(text, sizeof text, "player %d's Player holds '%s' (%s %u, state %u, model mask %s)%s", seat.player + 1,
                      name.c_str(), what, index, state, have ? Hex(mask).c_str() : "?",
                      CoopLocalHeld::ShownByPlayer(CoopLocalHeld::TheSwitches(), name) ? ": shown as hers" : "");
        Say(log, text);
    };
    for (std::uint32_t i = 0; i < 8; ++i) one(link_eu + a::kEquipSlots + a::kEquipSlotStride * i, "slot", i);
    for (std::uint32_t i = 0; i < a::kArmorLinkCount; ++i) one(link_eu + a::kArmorLinks + a::kEquipSlotStride * i, "armor", i);
}


// rc2-hookhand: a true place to HER (the puppet's) nearest hand bone; -1 when she has none.
float ToHerHand(const Vec3& at, const Body& her) {
    float best = -1.0f;
    for (std::size_t h = 0; h < 2; ++h)
        if (her.have[h] && (best < 0 || Dist(at, her.place[h]) < best)) best = Dist(at, her.place[h]);
    return best;
}

// rc2-hookhand (coop_local_hook_draw.h): her Player's own held piece's STORED skeleton root, as a true place (a held
// piece's world array is kept in its owner's frame: her Player's), to her nearest hand bone. -1: not read. `scale`:
// that entry's row length. Review B1: on a carried piece this array is the one Carry / Thrown wrote earlier in this
// AfterPose (on a kept frame: the last carry's write), so it says where the CARRY put it, never where it is drawn.
// The line prints it as `root(carry)`.
float RootToHand(CoopPuppet::Guest& guest, std::uint64_t piece, const Body& link, const Body& her, float* scale) {
    *scale = -1.0f;
    const auto view = CoopPose::SkeletonViewOf(guest, piece);
    M4 root{};
    if (!view || view->world == 0 || view->count == 0 || !guest.Read(view->world, root.data(), sizeof root) || !Finite(root))
        return -1.0f;
    *scale = CoopLocalHookDraw::RowScale(root);
    return ToHerHand(TruePlace(root, link.at, link.root), her);
}

// rc2-hookhand: one held piece of her Player's own, this frame. Its draw gates are read as the game left them (against
// her puppet, drawn, and her Player, hidden); with LICHII_COOP_LOCAL_HOOK_SHOW at its default, her Player hidden and
// the piece at HER hand (hd::MayShow, review B3 / B4), its hidden draw units are shown and a "redo" is asked when the
// model never took its byte's change. A `coop: draw:` line on a change and once a second. Only the piece's own words
// are ever written.
void DrawOne(CoopPuppet::Guest& guest, std::uint64_t main_base, const Seat& seat, SeatState& ss, CoopLocalHookDraw::Watch& watch,
             std::string& said_name, const Body& link, const Body& her, std::uint64_t piece, const std::string& name,
             const char* what, const CoopLocalHookDraw::ShowGate& at_hand, std::uint64_t now_ms, const Log& log) {
    namespace hd = CoopLocalHookDraw;
    const hd::Switches& ds = hd::TheSwitches();
    // (her Player shown, LICHII_COOP_LOCAL_P2_SARIA_SHOW_LINK=1: nothing of its is ours to show; a piece not at HER hand
    // (at her Player's hand: floating beside her; stowed on her Player's body: on her back) is never shown either.
    // The line still says it.)
    const bool may_show = hd::MayShow(at_hand);
    const bool writes = ds.Writes() && CoopLocalSaria::TheSwitches().hide_link && may_show;
    // (her puppet and her Player: their words every frame, their units only for a line)
    const hd::State ref = hd::ReadState(guest, main_base, seat.puppet, false, false);
    const hd::State st = hd::ReadState(guest, main_base, piece, writes);
    const hd::Gate before = hd::Judge(st, &ref);
    const hd::Gate mid = hd::After(before, st, &ref, false);
    const hd::Watch::Step step = watch.Frame(piece, before, mid, writes && hd::WantsRedo(mid), now_ms);
    bool redo = false;
    if (step.redo && st.model != 0) {
        std::uint32_t dirty = 0;
        if (ReadAt(guest, st.model + hd::addr::kModelDirty, dirty)) {
            dirty |= hd::addr::kDirtyVisible;
            redo = guest.Write(st.model + hd::addr::kModelDirty, &dirty, sizeof dirty);
        }
    }
    const hd::Gate after = hd::After(before, st, &ref, redo);
    float scale = -1.0f;
    const float root = RootToHand(guest, piece, link, her, &scale);
    ss.seen_ms = now_ms, ss.seen_piece = piece, ss.seen_before = before, ss.seen_after = after;
    said_name = name;
    if (!ds.log || !log || !step.say) return;
    hd::Line l;
    l.player = seat.player;
    l.adult = link.adult;
    l.name = name;
    l.what = what;
    l.show = writes ? ds.show : (ds.show == hd::Switches::Show::off ? ds.show : hd::Switches::Show::log);
    l.before = before;
    l.after = after;
    l.piece = st;
    l.owner = hd::ReadState(guest, main_base, seat.source, false);
    l.ref = hd::ReadState(guest, main_base, seat.puppet, false);
    l.root_to_hand = root;
    l.scale = scale;
    l.redo = redo;
    l.may_show = may_show;
    const auto now = watch.Now();
    l.frames = now.frames, l.open = now.open, l.shut_by_game = now.shut, l.unknown = now.unknown, l.redos = now.redos;
    log(hd::DrawLine(l));
}
// The watch's piece left her Player's hand: the let-go line (once).
void DrawLetGo(const Seat& seat, const SeatState& ss, CoopLocalHookDraw::Watch& watch, const std::string& name, const Log& log) {
    const auto s = watch.LetGo();
    if (s.piece == 0 || !log || !CoopLocalHookDraw::TheSwitches().log) return;
    log(CoopLocalHookDraw::LetGoLine(seat.player, ss.adult, name, s.frames, s.open, s.unknown, s.shut));
}

// rc2-hookhand: the kid's boomerang before the throw is her Player's own actor bound to its hand (no hand slot, no copy
// on her puppet: sak12 HeldList never named it; drawn the moment it flies free). Four times a second the actor list is
// walked for one PINNED at her Player's hands (CoopLocalHeld::PickThrown with the round-3 pin, other Players' hands
// excluded, review B3); between walks the found actor is kept while it stays pinned.
void FindBoomerang(CoopPuppet::Guest& guest, std::uint64_t main_base, const Seat& seat, SeatState& ss, const Body& link,
                   std::uint64_t now_ms) {
    const CoopLocalHeld::Switches& hs = CoopLocalHeld::TheSwitches();
    std::array<CoopLocalHeld::V3, 2> hands{};
    std::array<bool, 2> have{};
    for (std::size_t h = 0; h < 2; ++h) hands[h] = {link.place[h][0], link.place[h][1], link.place[h][2]}, have[h] = link.have[h];
    if (ss.boom_actor != 0) {   // (kept while present and pinned; a thrown one flies free: drawn by the game itself)
        std::uint32_t state = 0;
        Vec3 p{};
        // (rc2r1-boomerang: or it is where our carry left it, at HER hand: the game did not place it anew)
        const bool keep = ReadAt(guest, ss.boom_actor + a::kActorState, state) && state == a::kStatePresent &&
                          ReadAt(guest, ss.boom_actor + a::kActorPosition, p) && Finite(p) &&
                          ((ss.boom_memo.Piece() == ss.boom_actor && !ss.boom_memo.Fresh(ss.boom_actor, p)) ||
                           CoopLocalHeld::PickThrown(std::vector<CoopLocalHeld::V3>{CoopLocalHeld::V3{p[0], p[1], p[2]}}, hands, have, {},
                                                    hs.thrown_pin + CoopLocalHeld::kThrownGrow)
                               .has_value());
        if (keep) return;
        ss.boom_actor = 0;
    }
    if (now_ms < ss.boom_walk_ms) return;
    ss.boom_walk_ms = now_ms + 250;
    std::vector<std::uint64_t> actors, players;
    std::vector<std::string> names;
    std::vector<CoopLocalHeld::V3> at;
    CoopFairy::WalkActors(guest, main_base, [&](std::uint64_t actor) {
        std::uint32_t state = 0;
        if (!ReadAt(guest, actor + a::kActorState, state) || state != a::kStatePresent) return false;
        const std::string name = NameOf(guest, actor);
        if (CoopNativePlayer::IsPlayerActor(name)) {
            if (actor != seat.source && players.size() < 8) players.push_back(actor);
            return false;
        }
        if (!CoopLocalHookDraw::IsBoomerangName(name) || actors.size() >= 8) return false;
        Vec3 p{};
        if (!ReadAt(guest, actor + a::kActorPosition, p) || !Finite(p)) return false;
        actors.push_back(actor), names.push_back(name), at.push_back({p[0], p[1], p[2]});
        return false;
    });
    if (actors.empty()) return;
    std::vector<CoopLocalHeld::OtherHands> others;
    for (const std::uint64_t other : players) {
        const Body o = BodyOf(guest, other);
        if (!o.ok) continue;
        CoopLocalHeld::OtherHands oh;
        for (std::size_t h = 0; h < 2; ++h) oh.hand[h] = {o.place[h][0], o.place[h][1], o.place[h][2]}, oh.have[h] = o.have[h];
        others.push_back(oh);
    }
    if (const auto pick = CoopLocalHeld::PickThrown(at, hands, have, others, hs.thrown_pin)) {
        ss.boom_actor = actors[pick->index];
        ss.boom_name = names[pick->index];
    }
}

// rc2r1-boomerang (coop_local_boomerang.h): the pinned boomerang's hold ended (thrown, put away, the seat gone): its
// line (once) and the aim board told.
void BoomLetGo(const Seat& seat, SeatState& ss, const Log& log) {
    CoopLocalBoomerang::TheBoard().Forget(seat.player);
    ss.boom_memo.Forget();
    if (ss.boom_tally.Piece() == 0) return;
    const std::string line = ss.boom_tally.LetGoLine(seat.player, ss.adult);
    if (log && CoopLocalBoomerang::TheSwitches().log && !line.empty()) log(line);
    ss.boom_tally.Start(0, {});
}

// rc2r1-boomerang (B095): the boomerang FindBoomerang has pinned at her Player's hand, this frame. Carried to HER hand
// (the hook's carry: its actor place and rows with their requests, and its own skeleton matrices, her Player's hand bone
// to hers) on a frame the game placed it anew; our hide bit taken off its model while it is at her hand. Only the
// boomerang's own words are written, never her Player's model. Returns whether it was carried this frame; `kept`: it is
// where our last carry left it.
bool BoomHand(CoopPuppet::Guest& guest, const Seat& seat, SeatState& ss, const Body& link, const Body& her, bool* kept,
              const Log& log) {
    namespace bm = CoopLocalBoomerang;
    const bm::Switches& bs = bm::TheSwitches();
    *kept = false;
    const std::uint64_t actor = ss.boom_actor;
    const CoopLocalGame::Game* game = CoopLocalGame::Installed();   // (only while the split is on, as the aim side)
    if (!bs.Acts() || actor == 0 || game == nullptr || !game->SplitNow()) return false;
    if (ss.boom_tally.Piece() != actor) {
        BoomLetGo(seat, ss, log);
        ss.boom_tally.Start(actor, ss.boom_name);
    }
    bm::TheBoard().Saw(seat.player, bm::SteadyMs());
    const bool link_hidden = CoopLocalSaria::TheSwitches().hide_link;
    Vec3 at{};
    CoopPuppet::Mat3 rows{};
    const bool place_read = ReadAt(guest, actor + a::kActorPosition, at) && Finite(at) &&
                            ReadAt(guest, actor + a::kActorRotation, rows);
    const bool fresh = place_read && ss.boom_memo.Fresh(actor, at);
    CarryNo why = CarryNo::ok;
    std::optional<CarryPlan> plan;
    if (bs.carry && link_hidden && fresh) plan = PlanCarry(at, HandsOf(link), HandsOf(her), &why);
    bm::Carry c = bm::CarryCase(bs, link_hidden, place_read, fresh, plan.has_value());
    if (c == bm::Carry::carried) {
        const auto h = static_cast<std::size_t>(plan->hand);
        std::optional<Rigid> rigid, rigid_array;
        if (bs.turn) {
            const auto ta = Turn(link.world[h]), tb = Turn(her.world[h]);
            if (ta && tb) {
                rigid = RigidBetween(*ta, link.place[h], *tb, her.place[h]);
                // (its world array is kept in its owner's frame: her Player's; as Carry does for the hook)
                const Vec3 origin{link.at[0] - link.root[12], link.at[1] - link.root[13], link.at[2] - link.root[14]};
                rigid_array = RigidBetween(*ta, Vec3{link.world[h][12], link.world[h][13], link.world[h][14]}, *tb,
                                           Vec3{her.place[h][0] - origin[0], her.place[h][1] - origin[1],
                                                her.place[h][2] - origin[2]});
            }
        }
        const Vec3 now = rigid ? Moved(at, *rigid) : Moved(at, plan->move);
        if (!Finite(now)) {
            c = bm::Carry::unread;
        } else {
            guest.Write(actor + a::kActorPosition, now.data(), sizeof now);
            guest.Write(actor + a::kActorPositionRequest, now.data(), sizeof now);
            if (rigid) {
                const CoopPuppet::Mat3 turned = MovedActorRows(rows, *rigid);
                guest.Write(actor + a::kActorRotation, turned.data(), sizeof turned);
                guest.Write(actor + a::kActorRotationRequest, turned.data(), sizeof turned);
            }
            const auto view = CoopPose::SkeletonViewOf(guest, actor);
            if (view && view->world != 0 && view->count > 0 && view->count <= kMaxPieceBones) {
                std::vector<M4> world(view->count);
                if (guest.Read(view->world, world.data(), world.size() * sizeof(M4)) &&
                    std::all_of(world.begin(), world.end(), [](const M4& m) { return Finite(m); })) {
                    for (M4& m : world) m = rigid_array ? Moved(m, *rigid_array) : Moved(m, plan->move);
                    guest.Write(view->world, world.data(), world.size() * sizeof(M4));
                }
            }
            ss.boom_memo.Wrote(actor, now);
            at = now;
        }
    }
    *kept = c == bm::Carry::kept;
    // (at HER hand: carried there now, kept where the carry left it, or within kNearHand of her hand bone; review B3 of
    // rc2-hookhand: never shown while it sits at her Player's hand, beside her)
    CoopLocalHookDraw::ShowGate gate;
    gate.carried_now = c == bm::Carry::carried;
    gate.kept = *kept;
    gate.needs_carry = false;
    gate.to_her_hand = place_read ? ToHerHand(at, her) : -1.0f;
    const bool at_hand = link_hidden && CoopLocalHookDraw::MayShow(gate);
    bm::ShowStep sh;
    const std::uint64_t pm = CoopColors::ModelOf(guest, actor);
    std::uint8_t mask = 0;
    if (pm != 0 && ReadAt(guest, pm + CoopLocalSaria::hide::kMask, mask)) {
        sh = bm::Show(mask, at_hand, pm == CoopColors::ModelOf(guest, seat.source), bs);
        if (sh.clear) CoopLocalSaria::SetModelHidden(guest, pm, false);
    }
    ss.boom_tally.Frame(c, sh, at_hand, c == bm::Carry::refused ? Text(why) : nullptr);
    return c == bm::Carry::carried;
}

// RC2 H3c (coop_local_held.h): a bomb, bombchu or nut her Player has in its hand is an actor of its own, never in its
// EquipmentUser. While her Player's animation may hold one, the actor list is walked for one PINNED at its hands
// (review B2: within hs.thrown_pin of a hand bone or of both hands' middle) and not nearer to another Player's hands
// (review B3: player 1's Link, another seat's Player). It is shown (our hide bit kept off) and named; it is carried
// to her hand (place, and its skeleton when small) only while the animation HOLDS it, only on a frame the game
// moved it, and never again once it is let go (CoopLocalHeld::ThrownGate).
void Thrown(CoopPuppet::Guest& guest, std::uint64_t main_base, const Seat& seat, SeatState& ss, const Body& link,
            const Body& her, const std::string& anim, bool probe, std::uint64_t now_ms, const Log& log) {
    const CoopLocalHeld::Switches& hs = CoopLocalHeld::TheSwitches();
    std::vector<std::uint64_t> actors, players;
    std::vector<std::string> names;
    std::vector<CoopLocalHeld::V3> at;
    // (the whole list: another Player may come after the 16th bomb / nut)
    CoopFairy::WalkActors(guest, main_base, [&](std::uint64_t actor) {
        std::uint32_t state = 0;
        if (!ReadAt(guest, actor + a::kActorState, state) || state != a::kStatePresent) return false;
        const std::string name = NameOf(guest, actor);
        if (CoopNativePlayer::IsPlayerActor(name)) {
            if (actor != seat.source && players.size() < 8) players.push_back(actor);
            return false;
        }
        if (!CoopLocalHeld::IsThrownActor(name) || actors.size() >= 16) return false;
        Vec3 p{};
        if (!ReadAt(guest, actor + a::kActorPosition, p) || !Finite(p)) return false;
        actors.push_back(actor), names.push_back(name), at.push_back({p[0], p[1], p[2]});
        return false;
    });
    if (ss.walk_said < 6 && log && anim != ss.anim_said) {
        ++ss.walk_said;
        ss.anim_said = anim;
        Say(log, "player " + std::to_string(seat.player + 1) + "'s Player plays '" + anim + "': " +
                     std::to_string(actors.size()) + " bomb / nut actor(s) on the actor list, " +
                     std::to_string(players.size()) + " other Player(s)");
    }
    std::array<CoopLocalHeld::V3, 2> hands{};
    std::array<bool, 2> have{};
    for (std::size_t h = 0; h < 2; ++h) {
        hands[h] = {link.place[h][0], link.place[h][1], link.place[h][2]};
        have[h] = link.have[h] && her.have[h];
    }
    std::vector<CoopLocalHeld::OtherHands> others;
    if (!actors.empty())
        for (const std::uint64_t other : players) {
            const Body o = BodyOf(guest, other);
            if (!o.ok) continue;
            CoopLocalHeld::OtherHands oh;
            for (std::size_t h = 0; h < 2; ++h) oh.hand[h] = {o.place[h][0], o.place[h][1], o.place[h][2]}, oh.have[h] = o.have[h];
            others.push_back(oh);
        }
    const auto pick = CoopLocalHeld::PickThrown(at, hands, have, others, hs.thrown_pin);
    if (!pick) {
        ss.thrown_memo.Forget();
        ss.thrown_gate.Forget();
        DrawLetGo(seat, ss, ss.thrown_watch, ss.thrown_name, log);   // (rc2-hookhand)
        return;
    }
    const std::uint64_t actor = actors[pick->index];
    const std::string& name = names[pick->index];
    const Vec3 was{at[pick->index][0], at[pick->index][1], at[pick->index][2]};
    // (her grip point: a hand bone, or the middle of both)
    const auto grip_of = [](const Body& b, int k) -> Vec3 {
        if (k == 0 || k == 1) return b.place[static_cast<std::size_t>(k)];
        return {(b.place[0][0] + b.place[1][0]) * 0.5f, (b.place[0][1] + b.place[1][1]) * 0.5f,
                (b.place[0][2] + b.place[1][2]) * 0.5f};
    };
    const Vec3 her_grip = grip_of(her, pick->hand), link_grip = grip_of(link, pick->hand);
    const char* grip_name = pick->hand == 2 ? "both hands" : kBones[static_cast<std::size_t>(pick->hand)];
    Vec3 now = was;
    bool moved = false;   // (rc2-hookhand: carried to her grip this frame)
    const bool fresh = ss.thrown_memo.Fresh(actor, was);
    const bool carry_now = ss.thrown_gate.Step(actor, pick->d, fresh, CoopLocalHeld::AnimHolds(anim));
    if (hs.carry && carry_now && Dist(her_grip, link_grip) <= kMaxCarry) {
        const Vec3 move{her_grip[0] - link_grip[0], her_grip[1] - link_grip[1], her_grip[2] - link_grip[2]};
        now = Moved(was, move);
        guest.Write(actor + a::kActorPosition, now.data(), sizeof now);
        guest.Write(actor + a::kActorPositionRequest, now.data(), sizeof now);
        const auto view = CoopPose::SkeletonViewOf(guest, actor);
        if (view && view->world != 0 && view->count > 0 && view->count <= kMaxPieceBones) {
            std::vector<M4> world(view->count);
            if (guest.Read(view->world, world.data(), world.size() * sizeof(M4)) &&
                std::all_of(world.begin(), world.end(), [](const M4& m) { return Finite(m); })) {
                for (M4& m : world) m = Moved(m, move);
                guest.Write(view->world, world.data(), world.size() * sizeof(M4));
            }
        }
        ss.thrown_memo.Wrote(actor, now);
        ++ss.thrown_carried;
        moved = true;
    }
    std::uint8_t mask = 0;
    const std::uint64_t pm = CoopColors::ModelOf(guest, actor);
    const bool have_mask = pm != 0 && ReadAt(guest, pm + CoopLocalSaria::hide::kMask, mask);
    if (have_mask && (mask & CoopLocalSaria::hide::kOurs) != 0 && hs.show && pm != CoopColors::ModelOf(guest, seat.source)) {
        CoopLocalSaria::SetModelHidden(guest, pm, false);
        mask = static_cast<std::uint8_t>(mask & ~CoopLocalSaria::hide::kOurs);
    }
    // (where it is now against HER hand bones / grip: the probe's `to hand`, and the rc2-hookhand write gate)
    float to_hand = -1.0f;
    for (std::size_t k = 0; k < 2; ++k)
        if (her.have[k] && (to_hand < 0 || Dist(now, her.place[k]) < to_hand)) to_hand = Dist(now, her.place[k]);
    if (pick->hand == 2 && (to_hand < 0 || Dist(now, her_grip) < to_hand)) to_hand = Dist(now, her_grip);
    // (rc2-hookhand: its draw gates; its hidden units shown only while it is at HER hand (review B3: carried there this
    // frame, or within kNearHand of her hand bone / grip); never while it sits at her Player's hand)
    if (CoopLocalHookDraw::TheSwitches().Acts()) {
        CoopLocalHookDraw::ShowGate at_hand;
        at_hand.carried_now = moved;
        at_hand.kept = !fresh;
        at_hand.needs_carry = false;
        at_hand.to_her_hand = to_hand;
        DrawOne(guest, main_base, seat, ss, ss.thrown_watch, ss.thrown_name, link, her, actor, name, "thrown", at_hand, now_ms,
                log);
    }
    const bool drew = ss.seen_ms == now_ms && ss.seen_piece == actor;
    if (ss.thrown_said < 24 && log && ss.thrown_piece != actor) {
        ++ss.thrown_said;
        ss.thrown_piece = actor;
        char text[340];
        std::snprintf(text, sizeof text,
                      "player %d's Player holds '%s' (actor list %s, %.3f m from its %s, model mask %s)%s", seat.player + 1,
                      name.c_str(), Hex(actor).c_str(), static_cast<double>(pick->d), grip_name,
                      have_mask ? Hex(mask).c_str() : "?",
                      hs.carry ? ": shown as hers, carried to her hand while held" : ": shown as hers");
        Say(log, text);
    }
    if (probe && log) {
        // (rc2-hookhand: `to hand` stays the RC2 place (review B1); with the draw lines on, `hidden` also counts a draw
        // gate we model as shut after our writes, and the gates are named; none of it proves the piece is drawn)
        const bool draw_log = CoopLocalHookDraw::TheSwitches().log && drew;
        const bool hidden = !have_mask || mask != 0 || (draw_log && CoopLocalHookDraw::Shut(ss.seen_after));
        const std::string gates = draw_log ? GatesText(ss) : std::string();
        char text[380];
        std::snprintf(text, sizeof text, "coop: attach: P%d%s free '%s' to hand %.3f hidden %d anim '%s'%s%s", seat.player + 1,
                      link.adult ? " adult" : " kid", name.c_str(), static_cast<double>(to_hand),
                      hidden ? 1 : 0, anim.c_str(), ss.thrown_gate.Released() ? " (let go)" : "", gates.c_str());
        log(text);
    }
}

}  // namespace

void SetWanted(int player, const std::optional<std::string>& weapon, const std::optional<std::string>& shield,
               const std::optional<std::string>& anim) {
    if (player < 1 || player > CoopLocalInput::kMostExtra || !TheSwitches().Acts()) return;
    std::lock_guard lock(g_wanted_mutex);
    Wanted& w = g_wanted[static_cast<std::size_t>(player - 1)];
    w.weapon = weapon;
    w.shield = shield;
    w.anim = anim.value_or("");
}

void CaveFrame(const std::vector<CoopLocalSaria::Driven>& driven, const std::vector<std::uint64_t>& players) {
    State& st = S();
    st.seats.clear();
    if (!TheSwitches().Acts()) return;
    for (const CoopLocalSaria::Driven& d : driven) {
        const int k = CoopLocalSaria::PlayerOf(d.number);
        if (k == 0 || !d.is_saria || d.source == 0 || d.puppet == 0 || !d.live ||
            std::find(players.begin(), players.end(), d.source) == players.end()) {
            continue;
        }
        st.seats.push_back(Seat{k, d.source, d.puppet, d.block, d.shown});
    }
    // (a seat not in play, or parked, this frame: the sync forgets it; Sync::Next is not called every frame)
    for (int k = 1; k <= CoopLocalInput::kMostExtra; ++k) {
        const bool here = std::any_of(st.seats.begin(), st.seats.end(),
                                      [k](const Seat& s) { return s.player == k && s.shown && s.block != 0; });
        if (!here) st.sync.Forget(k);
        if (k == 1 && !here) CoopLocalAudio::The().Clear();   // a freed emitter may be reused by another actor
    }
}

std::optional<CoopPuppet::Call> NextCall(CoopPuppet::Guest& guest, std::uint64_t main_base, std::uint64_t now_ms,
                                         const Log& log) {
    State& st = S();
    if (st.seats.empty() || main_base == 0 || !TheSwitches().gear_sync || st.sync.Pending() || now_ms < st.next_read_ms) {
        return std::nullopt;
    }
    std::vector<SeatSeen> seen;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> where;   // (EquipmentUser, block) per `seen`
    CoopUnequip::Seats off{};
    if (CoopUnequip::TheBook().Active()) off = CoopUnequip::TheBook().Now();
    for (const Seat& seat : st.seats) {
        if (!seat.shown || seat.block == 0) continue;   // (parked: a cutscene, a warp; nothing is asked then)
        Wanted w;
        {
            std::lock_guard lock(g_wanted_mutex);
            w = g_wanted[static_cast<std::size_t>(seat.player - 1)];
        }
        SeatSeen s;
        s.player = seat.player;
        s.actor = seat.source;
        s.flags = w.weapon && w.shield;   // (the flags were not read: not known, nothing judged this frame)
        if (s.flags) s.flag = {*w.weapon, *w.shield};
        const auto& mine = off[static_cast<std::size_t>(seat.player)];
        s.off = {mine.sword_off, mine.shield_off};
        const std::uint64_t eu = EquipmentUserOf(guest, seat.source);
        for (std::size_t k = 0; k < 2; ++k) {
            const Piece p = PieceIn(guest, eu, kHandSlot[k], false);
            s.slot[k].readable = p.readable;
            s.slot[k].empty = p.actor == 0;
            s.slot[k].name = p.name;
        }
        seen.push_back(std::move(s));
        where.emplace_back(eu, seat.block);
    }
    std::vector<std::string> lines;
    const auto ask = st.sync.Next(seen, now_ms, &lines);
    for (const auto& line : lines) Say(log, line);
    // (every frame while a "to equip" reading is timed, so a break in it is seen; else 100 ms, 500 ms once settled)
    st.next_read_ms = st.sync.Watching() ? now_ms : now_ms + (st.sync.Quiet() ? 500 : 100);
    if (!ask) return std::nullopt;
    std::uint64_t eu = 0, block = 0;
    for (std::size_t i = 0; i < seen.size(); ++i) {
        if (seen[i].player == ask->player) {
            eu = where[i].first;
            block = where[i].second;
        }
    }
    const auto kind = static_cast<std::size_t>(ask->kind);
    // The name goes in her puppet's own cell of that kind (CoopPuppet::block): the cell the Director writes the same
    // flag's name to when it dresses her puppet, kept for the whole run.
    const std::uint64_t text = block + CoopPuppet::block::kGearText + CoopPuppet::block::kGearCapacity * kGearIndex[kind];
    const std::uint64_t cell = block + CoopPuppet::block::kGearPtr + 8 * kGearIndex[kind];
    std::array<char, CoopPuppet::block::kGearCapacity> name{};
    if (eu == 0 || block == 0 || ask->name.size() >= name.size()) {
        st.sync.NotAsked();
        return std::nullopt;
    }
    std::memcpy(name.data(), ask->name.data(), ask->name.size());
    if (!guest.Write(text, name.data(), name.size()) || !guest.Write(cell, &text, sizeof text)) {
        st.sync.NotAsked();
        return std::nullopt;
    }
    CoopPuppet::Call c;
    c.function = main_base + a::kEquip;
    c.x[0] = eu;
    c.x[1] = kEquipKind[kind];
    c.x[2] = cell;
    c.x[3] = 2;            // worn put away, as the game's GameData path and the Director's Equip ask it
    c.x[4] = 0xFFFFFFFF;
    c.x[5] = 1;
    c.x[6] = 0;
    return c;
}

void CallDone(std::optional<std::uint64_t> result, const Log& log) {
    State& st = S();
    if (!result) {
        st.sync.NotAsked();
        return;
    }
    std::vector<std::string> lines;
    st.sync.Asked(*result, &lines);
    for (const auto& line : lines) Say(log, line);
    st.next_read_ms = 0;
}

// (rc2r1-shield, ledger B108; coop_local_bodyframe.h, LICHII_COOP_LOCAL_BODYFRAME=1 on, measure only) Each hand bone of
// her Player and of her, in its own body's frame (its Skl_Root's world), compared on the frames of the listed
// animations; the gap on 'Wait' frames (twice a second at most) is the reference. Reads two skeletons, never writes.
void BodyFrameProbe(CoopPuppet::Guest& guest, const Seat& seat, const std::string& anim, std::uint64_t now_ms,
                    const Log& log) {
    namespace B = CoopLocalBodyFrame;
    const B::Switches& bw = B::TheSwitches();
    if (!bw.on || !log || seat.player < 1 || seat.player > 3) return;
    const bool wanted = B::Wanted(bw.anims, anim), rest = B::Rest(anim);
    static std::array<B::Memory, 3> memory;
    static std::array<std::uint64_t, 3> rest_ms{};
    const auto at = static_cast<std::size_t>(seat.player - 1);
    if (!wanted && !(rest && now_ms - rest_ms[at] >= 500)) return;
    struct Read {
        bool ok = false, adult = false;
        B::M4 root{};
        std::array<std::optional<B::M4>, 2> hand{};
    };
    static std::map<std::uint64_t, std::array<int, 3>> index;   // (by a skeleton's local array: Skl_Root, Weapon_L, _R)
    const auto read = [&](std::uint64_t actor) {
        Read r;
        const auto view = CoopPose::SkeletonViewOf(guest, actor);
        if (!view || view->world == 0) return r;
        auto it = index.find(view->local);
        if (it == index.end()) {
            if (index.size() >= 32) index.clear();
            const std::vector<int> found = CoopPose::BoneIndicesOf(guest, actor, {"Skl_Root", "Weapon_L", "Weapon_R"});
            std::array<int, 3> i{-1, -1, -1};
            for (std::size_t k = 0; k < 3 && k < found.size(); ++k) i[k] = found[k];
            it = index.emplace(view->local, i).first;
        }
        const auto bone = [&](int i) -> std::optional<B::M4> {
            B::M4 m{};
            if (i < 0 || static_cast<std::uint32_t>(i) >= view->count ||
                !guest.Read(view->world + 0x40ull * static_cast<std::uint64_t>(i), m.data(), sizeof m) || !Finite(m))
                return std::nullopt;
            return m;
        };
        const auto root = bone(it->second[0]);
        if (!root) return r;
        r.root = *root;
        r.hand = {bone(it->second[1]), bone(it->second[2])};
        r.adult = view->model.find("Adult") != std::string::npos;
        r.ok = true;
        return r;
    };
    const Read his = read(seat.source), hers = read(seat.puppet);
    if (!his.ok || !hers.ok) return;
    std::array<std::optional<B::Gap>, 2> now{};
    for (std::size_t h = 0; h < 2; ++h)
        if (his.hand[h] && hers.hand[h]) now[h] = B::GapOf(his.root, *his.hand[h], hers.root, *hers.hand[h]);
    B::Memory& mem = memory[at];
    if (rest && !wanted) {
        rest_ms[at] = now_ms;
        for (int h = 0; h < 2; ++h)
            if (now[static_cast<std::size_t>(h)]) mem.Rest(h, *now[static_cast<std::size_t>(h)]);
        return;
    }
    if (!mem.Take()) return;
    log(B::Line(seat.player, his.adult, anim, now, {mem.RestOf(0), mem.RestOf(1)}));
}

void AfterPose(CoopPuppet::Guest& guest, std::uint64_t main_base, std::uint64_t now_ms, const Log& log) {
    const Switches& sw = TheSwitches();
    const CoopLocalHeld::Switches& hs = CoopLocalHeld::TheSwitches();
    State& st = S();
    const bool carry_on = sw.hook_carry != Switches::Carry::off || hs.carry;
    const CoopLocalHookDraw::Switches& ds = CoopLocalHookDraw::TheSwitches();   // (rc2-hookhand)
    const bool body_frame = CoopLocalBodyFrame::TheSwitches().on;   // (rc2r1-shield, B108: measure only)
    if (st.seats.empty() || main_base == 0 || (!carry_on && !sw.probe && !hs.regrip && !ds.Acts() && !body_frame)) return;
    const CoopLocalSaria::Switches& saria = CoopLocalSaria::TheSwitches();
    for (const Seat& seat : st.seats) {
        SeatState& ss = st.seat[static_cast<std::size_t>(seat.player - 1)];
        const bool probe = sw.probe && now_ms - ss.probe_ms >= kProbeMs;
        // (her Player's Link shown, LICHII_COOP_LOCAL_P2_SARIA_SHOW_LINK=1: its pieces stay at its own hands)
        const bool carry = carry_on && saria.hide_link;
        if (!seat.shown || (!carry && !probe && !hs.regrip && !ds.Acts() && !body_frame)) {
            if (!seat.shown) {
                ss.memo.Forget();
                // (rc2-hookhand: parked / gone: what was held is let go)
                DrawLetGo(seat, ss, ss.hook_watch, ss.hook_name, log);
                DrawLetGo(seat, ss, ss.boom_watch, ss.boom_name, log);
                DrawLetGo(seat, ss, ss.thrown_watch, ss.thrown_name, log);
                ss.boom_actor = 0;
                BoomLetGo(seat, ss, log);   // (rc2r1-boomerang)
            }
            continue;
        }
        const std::uint64_t link_eu = EquipmentUserOf(guest, seat.source);
        if (link_eu == 0) continue;
        // (RC2 H3c: a bomb / nut may be in her Player's hand: its animation says so)
        std::string anim;
        {
            std::lock_guard lock(g_wanted_mutex);
            anim = g_wanted[static_cast<std::size_t>(seat.player - 1)].anim;
        }
        if (body_frame) BodyFrameProbe(guest, seat, anim, now_ms, log);   // (rc2r1-shield, B108)
        const bool thrown = carry && hs.thrown_find && CoopLocalHeld::AnimMayHold(anim);
        if (!thrown) {
            ss.thrown_memo.Forget();
            DrawLetGo(seat, ss, ss.thrown_watch, ss.thrown_name, log);   // (rc2-hookhand)
        }
        // (rc2-hookhand: the kid's boomerang is looked for four times a second, kept between)
        const bool boom_due = ds.Acts() && ds.boomerang && !ss.adult && (ss.boom_actor != 0 || now_ms >= ss.boom_walk_ms);
        const auto& shot_sw = CoopLocalShotAim::TheSwitches();
        const bool want_shooter = shot_sw.shot_aim || shot_sw.arrow_carry || shot_sw.sight_shift;
        const CoopLocalShotAim::ReadFn shot_r = [&guest](std::uint64_t addr, void* out_buf, std::size_t n) {
            return guest.Read(addr, out_buf, n);
        };
        const CoopLocalShotAim::WriteFn shot_w = [&guest](std::uint64_t addr, const void* in_buf, std::size_t n) {
            return guest.Write(addr, in_buf, n);
        };
        const std::vector<CoopLocalShotAim::EntryInfo> shot_entries =
            want_shooter ? CoopLocalShotAim::ScanShooter(shot_r, seat.source) : std::vector<CoopLocalShotAim::EntryInfo>{};
        const bool has_shot = !shot_entries.empty();
        // (RC3.0.3) Direct LifterComponent read for carried Item_Bomb / Item_Bombchu (works across Wait/Move/LockOn/
        // WeaponEquipOnBomb* and stops cleanly on the exact LiftThrow/LiftPut release frame with zero animation guessing!).
        std::uint64_t lifted_actor = 0;
        if (carry) {
            std::uint64_t lparts = 0, lifter = 0, lholder = 0, lpiece = 0;
            std::uint32_t lstate = 0, lid = 0xFFFFFFFFu;
            if (ReadAt(guest, seat.source + a::kActorParts, lparts) && lparts > 0x1000000ull &&
                ReadAt(guest, lparts + 0x2c8ull, lifter) && lifter > 0x1000000ull &&
                ReadAt(guest, lifter + 0x2b0ull, lstate) && (lstate & ~1u) == 2u &&
                ReadAt(guest, lifter + 0x1b8ull, lid) && lid != 0xFFFFFFFFu &&
                ReadAt(guest, lifter + 0x1b0ull, lholder) && lholder > 0x1000000ull &&
                ReadAt(guest, lholder + a::kHolderActor, lpiece) && lpiece > 0x1000000ull) {
                std::uint32_t pstate = 0;
                if (ReadAt(guest, lpiece + a::kActorState, pstate) && pstate == a::kStatePresent) {
                    lifted_actor = lpiece;
                }
            }
        }
        const bool has_lifted = (lifted_actor != 0);
        // Refresh P2 SLink2 sound-user table for CoopLocalAudio (distance-clamped proxy) & CoopLocalHaptics (SDL rumble).
        if (seat.player == 1) {
            std::array<std::uint64_t, CoopLocalAudio::Board::kMaxUsers> su{};
            std::size_t scnt = 0;
            const auto add_su = [&](std::uint64_t actor) {
                if (actor == 0 || scnt >= su.size()) return;
                const std::uint64_t u = CoopPuppetSound::SoundUser(guest, actor);
                if (u < 0x1000000ull) return;
                for (std::size_t k = 0; k < scnt; ++k)
                    if (su[k] == u) return;
                su[scnt++] = u;
            };
            add_su(seat.source);
            add_su(seat.puppet);
            for (std::uint32_t slot = 0; slot < 8; ++slot) {
                const Piece p = PieceIn(guest, link_eu, slot, false);
                if (p.Present()) add_su(p.actor);
                if (slot == 1 && seat.shown && p.Present() && CoopLocalHeld::IsStick(p.name)) {
                    const auto copy = PieceIn(guest, EquipmentUserOf(guest, seat.puppet), slot, false);
                    if (copy.Present() && copy.actor != p.actor && CoopLocalHeld::IsStick(copy.name))
                        CoopLocalStick::last_pair_ms.store(CoopLocalStick::Now(), std::memory_order_relaxed);
                }
            }
            for (const CoopLocalShotAim::EntryInfo& e : shot_entries) add_su(e.proj_actor);
            if (lifted_actor != 0) add_su(lifted_actor);
            CoopLocalAudio::The().UpdateUsers(su, scnt);
            if (scnt > 0 && CoopLocalAudio::The().RootOffset() < 0) {
                CoopLocalAudio::The().ProbeRootOffset(su[0], seat.source + a::kActorPosition, shot_r);
            }
            const CoopLocalHookAim::Look gv = CoopLocalHookAimGame::TheBoard().GameView();
            Vec3 p2p{};
            if (gv.valid && ReadAt(guest, seat.source + a::kActorPosition, p2p) && Finite(p2p)) {
                CoopLocalAudio::The().UpdatePositions(gv.eye, gv.target, p2p);
            }
        }
        if (!probe) {
            // (most frames: no skeleton is read unless her Player holds a carried piece, or a piece out of its
            // place that her copy may hold in the wrong hand: round 3 H1, never the sword or shield slots)
            bool holds = false, grip = false, hooks = false, bows = false;
            const std::uint64_t her_eu = hs.regrip ? EquipmentUserOf(guest, seat.puppet) : 0;
            for (std::uint32_t slot = 0; slot < 8; ++slot) {
                const Piece p = PieceIn(guest, link_eu, slot, false);
                if (!p.Present()) continue;
                if (carry && CoopLocalHeld::CarriedToHer(hs, p.name, sw.hook_carry != Switches::Carry::off)) holds = true;
                if (ds.Acts() && CoopLocalHookDraw::IsHookName(p.name)) hooks = true;
                if (p.name == "Weapon_Range_Bow" || p.name == "Weapon_Range_SlingShot") bows = true;
                if (her_eu != 0 && slot != kHandSlot[0] && slot != kHandSlot[1] && PieceIn(guest, her_eu, slot, false).Present())
                    grip = true;
            }
            if (!holds) ss.memo.Forget();
            if (!hooks) DrawLetGo(seat, ss, ss.hook_watch, ss.hook_name, log);   // (rc2-hookhand)
            if (!bows) {
                ss.arrow_memo.Forget();
                DrawLetGo(seat, ss, ss.arrow_watch, ss.arrow_name, log);
            }
            if (!has_shot) {
                ss.nut_memo.Forget();
                ss.chain_memo.Forget();
            }
            if (!holds && !grip && !thrown && !hooks && !boom_due && !bows && !has_shot && !has_lifted) continue;
        }
        const Body link = BodyOf(guest, seat.source);
        const Body her = BodyOf(guest, seat.puppet);
        if (!link.ok || !her.ok) continue;
        std::optional<Carried> carried;
        if (carry) carried = Carry(guest, main_base, seat, ss, link, her, link_eu, now_ms, log);
        // Carry any directly-lifted actor (Item_Bomb, Item_Bombchu, etc.) using Weapon_R hand delta on every bound frame!
        if (has_lifted && her.have[1] && link.have[1] && Finite(her.place[1]) && Finite(link.place[1])) {
            Vec3 lat{};
            if (ReadAt(guest, lifted_actor + a::kActorPosition, lat) && Finite(lat)) {
                if (ss.thrown_memo.Fresh(lifted_actor, lat)) {
                    const Vec3 move{her.place[1][0] - link.place[1][0],
                                    her.place[1][1] - link.place[1][1],
                                    her.place[1][2] - link.place[1][2]};
                    const Vec3 at = Moved(lat, move);
                    if (Finite(at)) {
                        guest.Write(lifted_actor + a::kActorPosition, at.data(), sizeof at);
                        guest.Write(lifted_actor + a::kActorPositionRequest, at.data(), sizeof at);
                        const auto view = CoopPose::SkeletonViewOf(guest, lifted_actor);
                        if (view && view->world != 0 && view->count > 0 && view->count <= kMaxPieceBones) {
                            std::vector<M4> world(view->count);
                            if (guest.Read(view->world, world.data(), world.size() * sizeof(M4)) &&
                                std::all_of(world.begin(), world.end(), [](const M4& m) { return Finite(m); })) {
                                for (M4& m : world) m = Moved(m, move);
                                guest.Write(view->world, world.data(), world.size() * sizeof(M4));
                            }
                        }
                        ss.thrown_memo.Wrote(lifted_actor, at);
                    }
                }
                const std::uint64_t lm = CoopColors::ModelOf(guest, lifted_actor);
                std::uint8_t lmask = 0;
                if (lm != 0 && ReadAt(guest, lm + CoopLocalSaria::hide::kMask, lmask) &&
                    (lmask & CoopLocalSaria::hide::kOurs) != 0) {
                    CoopLocalSaria::SetModelHidden(guest, lm, false);
                }
            }
        }
        // (RC3.0.3) Prepared NormalArrow / Item_DekuNut carry & unhide, Shootable_DekuSeed muzzle, Hookshot chain base,
        // and instant prepared Boomerang discovery (eliminating 250 ms FindBoomerang polling blink).
        std::uint64_t prep_boom_actor = 0;
        std::string prep_boom_name;
        if (want_shooter) {
            bool any_prep_arrow = false, any_prep_nut = false, any_hook_chain = false;
            for (const CoopLocalShotAim::EntryInfo& e : shot_entries) {
                const std::string pname = NameOf(guest, e.proj_actor);
                const bool is_hook_tip = (pname == "Shootable_Hook" || pname == "Shootable_HookLong");
                const bool is_boom = (e.bucket_hash == CoopLocalShotAim::addr::kBoomerangKeyHash) ||
                                     (pname == "Weapon_Boomerang");
                if (is_boom && e.prepared) {
                    prep_boom_actor = e.proj_actor;
                    prep_boom_name = pname.empty() ? "Weapon_Boomerang" : pname;
                }
                if (pname != "NormalArrow" && pname != "Shootable_DekuSeed" && pname != "Item_DekuNut" &&
                    !is_hook_tip && !is_boom) {
                    continue;
                }
                // 1. Carry & unhide prepared NormalArrow onto Saria's bowstring (shows shaft + Fire/Ice/Light tip glow).
                if (e.prepared && pname == "NormalArrow" && carry && shot_sw.arrow_carry) {
                    any_prep_arrow = true;
                    Vec3 pat{};
                    if (ReadAt(guest, e.proj_actor + a::kActorPosition, pat) && Finite(pat)) {
                        const bool fresh = ss.arrow_memo.Fresh(e.proj_actor, pat);
                        bool carried_ok = !fresh;
                        if (fresh) {
                            if (const auto plan = PlanCarry(pat, HandsOf(link), HandsOf(her), nullptr)) {
                                const Vec3 at = Moved(pat, plan->move);
                                if (Finite(at)) {
                                    guest.Write(e.proj_actor + a::kActorPosition, at.data(), sizeof at);
                                    guest.Write(e.proj_actor + a::kActorPositionRequest, at.data(), sizeof at);
                                    const auto view = CoopPose::SkeletonViewOf(guest, e.proj_actor);
                                    if (view && view->world != 0 && view->count > 0 && view->count <= kMaxPieceBones) {
                                        std::vector<M4> world(view->count);
                                        if (guest.Read(view->world, world.data(), world.size() * sizeof(M4)) &&
                                            std::all_of(world.begin(), world.end(), [](const M4& m) { return Finite(m); })) {
                                            for (M4& m : world) m = Moved(m, plan->move);
                                            guest.Write(view->world, world.data(), world.size() * sizeof(M4));
                                        }
                                    }
                                    ss.arrow_memo.Wrote(e.proj_actor, at);
                                    pat = at;
                                    carried_ok = true;
                                    if (ss.arrow_carry_said < 4) {
                                        ++ss.arrow_carry_said;
                                        Say(log, "player " + std::to_string(seat.player + 1) +
                                                     ": carried nocked NormalArrow to Saria's bowstring & unhid");
                                    }
                                }
                            }
                        }
                        if (carried_ok) {
                            CoopLocalShotAim::TheRunner().NoteMuzzle(seat.player, pat, static_cast<std::int64_t>(now_ms));
                            const std::uint64_t pm = CoopColors::ModelOf(guest, e.proj_actor);
                            std::uint8_t mask = 0;
                            if (pm != 0 && ReadAt(guest, pm + CoopLocalSaria::hide::kMask, mask) &&
                                (mask & CoopLocalSaria::hide::kOurs) != 0) {
                                CoopLocalSaria::SetModelHidden(guest, pm, false);
                            }
                            if (ds.Acts()) {
                                CoopLocalHookDraw::ShowGate at_hand;
                                at_hand.carried_now = true;
                                at_hand.needs_carry = false;
                                at_hand.to_her_hand = ToHerHand(pat, her);
                                DrawOne(guest, main_base, seat, ss, ss.arrow_watch, ss.arrow_name, link, her,
                                        e.proj_actor, pname, "arrow", at_hand, now_ms, log);
                            }
                        }
                    }
                }
                // 1a. Carry & unhide prepared Item_DekuNut onto Saria's hand (clear BOTH 0x80 mask AND draw-unit 0x400!).
                if (e.prepared && pname == "Item_DekuNut" && carry) {
                    any_prep_nut = true;
                    Vec3 pat{};
                    if (ReadAt(guest, e.proj_actor + a::kActorPosition, pat) && Finite(pat)) {
                        if (shot_sw.arrow_carry && ss.nut_memo.Fresh(e.proj_actor, pat)) {
                            if (const auto plan = PlanCarry(pat, HandsOf(link), HandsOf(her), nullptr)) {
                                const Vec3 at = Moved(pat, plan->move);
                                if (Finite(at)) {
                                    guest.Write(e.proj_actor + a::kActorPosition, at.data(), sizeof at);
                                    guest.Write(e.proj_actor + a::kActorPositionRequest, at.data(), sizeof at);
                                    const auto view = CoopPose::SkeletonViewOf(guest, e.proj_actor);
                                    if (view && view->world != 0 && view->count > 0 && view->count <= kMaxPieceBones) {
                                        std::vector<M4> world(view->count);
                                        if (guest.Read(view->world, world.data(), world.size() * sizeof(M4)) &&
                                            std::all_of(world.begin(), world.end(), [](const M4& m) { return Finite(m); })) {
                                            for (M4& m : world) m = Moved(m, plan->move);
                                            guest.Write(view->world, world.data(), world.size() * sizeof(M4));
                                        }
                                    }
                                    ss.nut_memo.Wrote(e.proj_actor, at);
                                    if (ss.nut_carry_said < 4) {
                                        ++ss.nut_carry_said;
                                        Say(log, "player " + std::to_string(seat.player + 1) +
                                                     ": carried prepared Item_DekuNut to Saria's hand & unhid");
                                    }
                                }
                            }
                        }
                        const std::uint64_t pm = CoopColors::ModelOf(guest, e.proj_actor);
                        std::uint8_t mask = 0;
                        if (pm != 0 && ReadAt(guest, pm + CoopLocalSaria::hide::kMask, mask) &&
                            (mask & CoopLocalSaria::hide::kOurs) != 0) {
                            CoopLocalSaria::SetModelHidden(guest, pm, false);
                        }
                        CoopLocalHookDraw::WalkUnits(guest, main_base, e.proj_actor, true);
                    }
                }
                // 1b. Ensure prepared Shootable_DekuSeed never inherits hidden-Link 0x80 mask and record Kid Saria's
                //     actual slingshot hand (Weapon_R = her.place[1], fallback Weapon_L) for trail convergence on launch!
                if (e.prepared && pname == "Shootable_DekuSeed") {
                    if (her.have[1] && Finite(her.place[1])) {
                        CoopLocalShotAim::TheRunner().NoteMuzzle(seat.player, her.place[1], static_cast<std::int64_t>(now_ms));
                    } else if (her.have[0] && Finite(her.place[0])) {
                        CoopLocalShotAim::TheRunner().NoteMuzzle(seat.player, her.place[0], static_cast<std::int64_t>(now_ms));
                    }
                    const std::uint64_t pm = CoopColors::ModelOf(guest, e.proj_actor);
                    std::uint8_t mask = 0;
                    if (pm != 0 && ReadAt(guest, pm + CoopLocalSaria::hide::kMask, mask) &&
                        (mask & CoopLocalSaria::hide::kOurs) != 0) {
                        CoopLocalSaria::SetModelHidden(guest, pm, false);
                    }
                }
                // 1c. Shift live Hookshot/Longshot chain base from hidden Link's Weapon_L to Saria's carried muzzle.
                if (is_hook_tip && shot_sw.sight_shift) {
                    any_hook_chain = true;
                    std::optional<Vec3> hdelta;
                    if (ss.has_hook_xform && Finite(ss.last_hook_move)) {
                        hdelta = ss.last_hook_move;
                    } else if (her.have[0] && link.have[0] && Finite(her.place[0]) && Finite(link.place[0])) {
                        hdelta = Vec3{her.place[0][0] - link.place[0][0], her.place[0][1] - link.place[0][1],
                                      her.place[0][2] - link.place[0][2]};
                    }
                    if (hdelta && CoopLocalShotAim::ShiftHookChainBase(shot_r, shot_w, e, *hdelta, &ss.chain_memo) &&
                        ss.chain_shift_said < 6) {
                        ++ss.chain_shift_said;
                        Say(log, "player " + std::to_string(seat.player + 1) + ": shifted " + pname +
                                     " chain base to Saria's carried muzzle");
                    }
                }
                // 2. Ensure launching projectiles (Arrows, Seeds, Deku Nuts, Boomerang, Hookshot tips) are NEVER hidden
                //    by either 0x80 model mask or 0x400 draw-unit hidden flag.
                if (e.launching || is_hook_tip) {
                    const std::uint64_t pm = CoopColors::ModelOf(guest, e.proj_actor);
                    std::uint8_t mask = 0;
                    if (pm != 0 && ReadAt(guest, pm + CoopLocalSaria::hide::kMask, mask) &&
                        (mask & CoopLocalSaria::hide::kOurs) != 0) {
                        CoopLocalSaria::SetModelHidden(guest, pm, false);
                    }
                    if (pname == "Item_DekuNut" || pname == "NormalArrow" || pname == "Shootable_DekuSeed" || is_boom) {
                        CoopLocalHookDraw::WalkUnits(guest, main_base, e.proj_actor, true);
                    }
                }
            }
            if (!any_prep_arrow) {
                ss.arrow_memo.Forget();
                DrawLetGo(seat, ss, ss.arrow_watch, ss.arrow_name, log);
            }
            if (!any_prep_nut) ss.nut_memo.Forget();
            if (!any_hook_chain) ss.chain_memo.Forget();
        }
        if (hs.regrip) Regrip(guest, seat, ss, link, her, link_eu, now_ms, log);
        if (thrown && !has_lifted) Thrown(guest, main_base, seat, ss, link, her, anim, probe, now_ms, log);
        // (rc2-hookhand, coop_local_hook_draw.h: her Player's own hook in its hand, the kid's boomerang pinned at it)
        if (ds.Acts()) {
            ss.adult = link.adult;
            bool hook_seen = false;
            for (std::uint32_t slot = 0; slot < 8 && !hook_seen; ++slot) {
                const Piece p = PieceIn(guest, link_eu, slot, true);
                if (!p.Present() || !CoopLocalHookDraw::IsHookName(p.name)) continue;
                hook_seen = true;
                // (review B4: at HER hand only: carried there this frame, or kept where the carry left it (the game
                // did not place it anew) and within kNearHand of her hand bone. A hook the carry refused, settling or
                // holstered at her Player's body is never shown: it would be drawn on her back or off her hand.)
                CoopLocalHookDraw::ShowGate at_hand;
                at_hand.carried_now = carried && carried->piece == p.actor;
                at_hand.kept = carry && ss.memo.Piece() == p.actor && !ss.memo.Fresh(p.actor, p.at);
                at_hand.needs_carry = true;
                at_hand.to_her_hand = Finite(p.at) ? ToHerHand(p.at, her) : -1.0f;
                DrawOne(guest, main_base, seat, ss, ss.hook_watch, ss.hook_name, link, her, p.actor, p.name, "hook", at_hand,
                        now_ms, log);
            }
            if (!hook_seen) DrawLetGo(seat, ss, ss.hook_watch, ss.hook_name, log);
            if (ds.boomerang && !link.adult) {
                if (prep_boom_actor != 0) {
                    ss.boom_actor = prep_boom_actor;
                    ss.boom_name = prep_boom_name;
                    CoopLocalBoomerang::TheBoard().Saw(seat.player, now_ms);
                } else {
                    FindBoomerang(guest, main_base, seat, ss, link, now_ms);
                }
            } else {
                ss.boom_actor = 0;
            }
            if (ss.boom_actor != 0) {
                const std::string boom = ss.boom_name;
                // (review B3: it is not carried, so it sits at her Player's hand (0.03-0.3 m from hers in sak12):
                // shown only on a frame its own place, read back, is within kNearHand of HER hand bone)
                CoopLocalHookDraw::ShowGate at_hand;
                at_hand.needs_carry = false;
                // (rc2r1-boomerang: carried to HER hand first, our hide bit off there; the line then reads it there)
                at_hand.carried_now = BoomHand(guest, seat, ss, link, her, &at_hand.kept, log);
                Vec3 bp{};
                if (ReadAt(guest, ss.boom_actor + a::kActorPosition, bp) && Finite(bp)) at_hand.to_her_hand = ToHerHand(bp, her);
                DrawOne(guest, main_base, seat, ss, ss.boom_watch, ss.boom_name, link, her, ss.boom_actor, boom, "boomerang",
                        at_hand, now_ms, log);
            } else {
                DrawLetGo(seat, ss, ss.boom_watch, ss.boom_name, log);
                BoomLetGo(seat, ss, log);   // (rc2r1-boomerang)
            }
        }
        if (probe) {
            ss.probe_ms = now_ms;
            Probe(guest, seat, ss, link, her, link_eu, carried, now_ms, log);
            HeldList(guest, seat, ss, link_eu, log);
        }
    }
}

void Reset() {
    S() = State{};
    std::lock_guard lock(g_wanted_mutex);
    g_wanted = {};
}

}  // namespace CoopLocalGear
