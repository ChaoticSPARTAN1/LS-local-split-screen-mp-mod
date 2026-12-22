// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: Saria's gear, the pure parts (coop_local_gear.h). No game code. Credit: ChaoticSPARTAN1.
#include "coop_local_gear.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace CoopLocalGear {

namespace {

bool Is(const char* v, std::string_view what) { return v != nullptr && std::string_view(v) == what; }
bool IsOff(const char* v) { return Is(v, "0") || Is(v, "off"); }

std::string Who(int player) { return "player " + std::to_string(player + 1); }

std::string Hex(std::uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%llx", static_cast<unsigned long long>(v));
    return b;
}

void Add(std::vector<std::string>* lines, std::string line) {
    if (lines != nullptr) lines->push_back(std::move(line));
}

}  // namespace

// --- Switches -----------------------------------------------------------------------------------------------------

Switches Switches::From(const char* gear_sync, const char* leftoff_away, const char* hook_carry, const char* probe,
                        const char* source_slots, const char* debug) {
    Switches s;
    s.gear_sync = !IsOff(gear_sync);
    if (IsOff(leftoff_away)) s.leftoff_away = Away::off;
    else if (Is(leftoff_away, "all")) s.leftoff_away = Away::all;
    if (IsOff(hook_carry)) s.hook_carry = Carry::off;
    else if (Is(hook_carry, "full")) s.hook_carry = Carry::full;
    else if (Is(hook_carry, "actor")) s.hook_carry = Carry::actor;
    s.probe = Is(probe, "1") || Is(probe, "on");
    s.source_slots = !IsOff(source_slots);
    s.debug = Is(debug, "1") || Is(debug, "on");
    return s;
}

Switches Switches::FromEnv() {
    return From(std::getenv("LICHII_COOP_LOCAL_GEAR_SYNC"), std::getenv("LICHII_COOP_PUPPET_LEFTOFF_AWAY"),
                std::getenv("LICHII_COOP_LOCAL_HOOK_CARRY"), std::getenv("LICHII_COOP_ATTACH_PROBE"),
                std::getenv("LICHII_COOP_DEBUG_SLOTS_SOURCE"), std::getenv("LICHII_COOP_DEBUG_LOCAL_GEAR"));
}

const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// --- F1 -----------------------------------------------------------------------------------------------------------

Verdict Judge(const SlotSeen& slot, std::string_view flag, Kind kind, bool off) {
    if (!IsKind(kind, flag) || flag.size() >= CoopPuppet::block::kGearCapacity) return Verdict::none;
    if (off) return Verdict::off;
    if (!slot.readable) return Verdict::wait;
    if (slot.empty) return Verdict::equip;
    if (slot.name.empty()) return Verdict::wait;   // (a piece being made: its name comes)
    if (slot.name == flag) return Verdict::done;
    return IsKind(kind, slot.name) ? Verdict::equip : Verdict::foreign;
}

std::optional<Ask> Sync::Next(const std::vector<SeatSeen>& seats, std::uint64_t now_ms, std::vector<std::string>* lines) {
    if (pending_) return std::nullopt;   // (one at a time: Asked or NotAsked first)
    std::optional<Ask> ask;
    bool quiet = true;
    bool watching = false;
    std::array<bool, CoopLocalInput::kMostExtra> here{};
    for (const SeatSeen& seat : seats) {
        if (seat.player < 1 || seat.player > CoopLocalInput::kMostExtra || seat.actor == 0) continue;
        here[static_cast<std::size_t>(seat.player - 1)] = true;
    }
    // (a seat away for this call: forgotten, so a Player made again at the same address inherits no count, no
    // "given up" and no timed reading)
    for (int p = 1; p <= CoopLocalInput::kMostExtra; ++p)
        if (!here[static_cast<std::size_t>(p - 1)]) Forget(p);
    for (const SeatSeen& seat : seats) {
        if (seat.player < 1 || seat.player > CoopLocalInput::kMostExtra || seat.actor == 0) continue;
        for (std::size_t k = 0; k < 2; ++k) {
            const Kind kind = static_cast<Kind>(k);
            Memo& m = memo_[static_cast<std::size_t>(seat.player - 1)][k];
            Had& had = had_[static_cast<std::size_t>(seat.player - 1)][k];
            if (m.actor != seat.actor) {   // (a Player made again: the game dresses it first)
                m = Memo{};
                m.actor = seat.actor;
            }
            if (!seat.flags) {   // (what the save wears is not known this frame: nothing judged, the timing starts again)
                m.holding = false;
                quiet = false;
                continue;
            }
            if (m.name != seat.flag[k]) {   // (another sword in the save: asked anew)
                m.name = seat.flag[k];
                m.tries = 0;
                m.next_ms = 0;
                m.given_up = false;
                m.said = Verdict::wait;
                m.holding = false;
            }
            const Verdict v = Judge(seat.slot[k], seat.flag[k], kind, seat.off[k]);
            const std::string what = std::string(kKindName[k]) + " '" + seat.flag[k] + "'";
            if (v != Verdict::equip) m.holding = false;   // (any other reading: the "to equip" timing starts again)
            switch (v) {
            case Verdict::none:
                break;
            case Verdict::wait:
                quiet = false;
                break;
            case Verdict::off:
                if (m.said != v) Add(lines, Who(seat.player) + " took the " + what + " off: not put on its Link");
                m.said = v;
                break;
            case Verdict::foreign:
                if (m.said != v) {
                    Add(lines, Who(seat.player) + "'s Link holds '" + seat.slot[k].name + "' in the " + kKindName[k] +
                                   " slot: left alone");
                }
                m.said = v;
                break;
            case Verdict::done:
                if (m.said != v) {
                    const std::string who = Who(seat.player) + "'s Link " + Hex(seat.actor) + " has the " + what;
                    if (m.tries > 0) {
                        Add(lines, who + " now (after " + std::to_string(m.tries) + (m.tries == 1 ? " ask)" : " asks)"));
                    } else if (had.actor == seat.actor && had.name == seat.flag[k]) {
                        // (seen with it before, then forgotten while away or holding something else: not a new finding)
                        Add(lines, who + " (as before)");
                    } else {
                        Add(lines, who + " of its own (the game's)");
                    }
                    had.actor = seat.actor;
                    had.name = seat.flag[k];
                }
                m.said = v;
                m.given_up = false;
                // The need was answered: the next one (the piece burnt, eaten, lost) has its own kMaxTries asks.
                m.tries = 0;
                m.next_ms = 0;
                break;
            case Verdict::equip:
                if (m.given_up) break;
                quiet = false;
                watching = true;
                if (!m.holding || !(m.held == seat.slot[k])) {   // (a new reading, or another piece in the slot)
                    m.holding = true;
                    m.held_ms = now_ms;
                    m.held = seat.slot[k];
                }
                if (ask || now_ms < m.held_ms + kSettleMs || now_ms < m.next_ms) break;
                if (m.tries >= kMaxTries) {
                    m.given_up = true;
                    Add(lines, Who(seat.player) + "'s Link " + Hex(seat.actor) + " still has no " + what + " after " +
                                   std::to_string(kMaxTries) +
                                   " asks in a row: given up (the equip call is not taken on a real Player here; "
                                   "leaving and joining again makes the Player anew)");
                    break;
                }
                ++m.tries;
                m.next_ms = now_ms + kRetryMs;
                m.said = Verdict::equip;
                ask = Ask{seat.player, kind, seat.flag[k]};
                break;
            }
        }
    }
    quiet_ = quiet;
    watching_ = watching;
    pending_ = ask;
    return ask;
}

void Sync::Forget(int player) {
    if (player < 1 || player > CoopLocalInput::kMostExtra) return;
    memo_[static_cast<std::size_t>(player - 1)] = {};
}

void Sync::Asked(std::uint64_t result, std::vector<std::string>* lines) {
    if (!pending_) return;
    const Ask a = *pending_;
    pending_.reset();
    char r[24];
    std::snprintf(r, sizeof r, "0x%llx", static_cast<unsigned long long>(result & 0xff));
    Add(lines, Who(a.player) + " wears " + kKindName[static_cast<std::size_t>(a.kind)] + " '" + a.name +
                   "' (its own Link; returned " + r + ")");
}

void Sync::NotAsked() {
    if (!pending_) return;
    Memo& m = memo_[static_cast<std::size_t>(pending_->player - 1)][static_cast<std::size_t>(pending_->kind)];
    if (m.tries > 0) --m.tries;   // (the cave's own limit: not a try, asked again at once)
    m.next_ms = 0;
    pending_.reset();
}

bool Sync::GivenUp(int player, Kind kind) const {
    if (player < 1 || player > CoopLocalInput::kMostExtra) return false;
    return memo_[static_cast<std::size_t>(player - 1)][static_cast<std::size_t>(kind)].given_up;
}

int Sync::Tries(int player, Kind kind) const {
    if (player < 1 || player > CoopLocalInput::kMostExtra) return 0;
    return memo_[static_cast<std::size_t>(player - 1)][static_cast<std::size_t>(kind)].tries;
}

// --- F7 / F8 --------------------------------------------------------------------------------------------------------

float Dist(const Vec3& a, const Vec3& b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}

bool Finite(const Vec3& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

bool Finite(const M4& m) {
    for (const float v : m)
        if (!std::isfinite(v)) return false;
    return true;
}

Vec3 TruePlace(const M4& bone_world, const Vec3& owner_at, const M4& owner_root_world) {
    return {bone_world[12] + (owner_at[0] - owner_root_world[12]), bone_world[13] + (owner_at[1] - owner_root_world[13]),
            bone_world[14] + (owner_at[2] - owner_root_world[14])};
}

std::optional<M3> Turn(const M4& world) {
    M3 out{};
    for (int r = 0; r < 3; ++r) {
        const float x = world[static_cast<std::size_t>(r * 4)], y = world[static_cast<std::size_t>(r * 4 + 1)],
                    z = world[static_cast<std::size_t>(r * 4 + 2)];
        const float n = std::sqrt(x * x + y * y + z * z);
        if (!std::isfinite(n) || n < 1e-6f) return std::nullopt;
        out[static_cast<std::size_t>(r * 3)] = x / n;
        out[static_cast<std::size_t>(r * 3 + 1)] = y / n;
        out[static_cast<std::size_t>(r * 3 + 2)] = z / n;
    }
    return out;
}

M3 TurnOfActorRows(const CoopPuppet::Mat3& rows) {
    M3 out{};
    for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 3; ++c) out[r * 3 + c] = rows[c * 3 + r];
    return out;
}

float AngleDeg(const M3& a, const M3& b) {
    // trace(a * b^T) = the sum of the rows' dot products
    float trace = 0;
    for (std::size_t i = 0; i < 9; ++i) trace += a[i] * b[i];
    const float c = std::clamp((trace - 1.0f) * 0.5f, -1.0f, 1.0f);
    return std::acos(c) * 57.29577951f;
}

int Nearest(const Vec3& at, const std::vector<Vec3>& places, const std::vector<char>& have) {
    int best = -1;
    float d = 0;
    for (std::size_t i = 0; i < places.size() && i < have.size(); ++i) {
        if (!have[i]) continue;
        const float di = Dist(at, places[i]);
        if (best < 0 || di < d) {
            best = static_cast<int>(i);
            d = di;
        }
    }
    return best;
}

std::optional<CarryPlan> PlanCarry(const Vec3& piece_at, const Hands& link, const Hands& her, CarryNo* why) {
    const auto no = [why](CarryNo w) -> std::optional<CarryPlan> {
        if (why != nullptr) *why = w;
        return std::nullopt;
    };
    if (!Finite(piece_at)) return no(CarryNo::not_finite);
    int hand = -1;
    float from = 0;
    for (int h = 0; h < 2; ++h) {
        const auto i = static_cast<std::size_t>(h);
        if (!link.have[i] || !her.have[i]) continue;
        if (!Finite(link.at[i]) || !Finite(her.at[i])) return no(CarryNo::not_finite);
        const float d = Dist(piece_at, link.at[i]);
        if (hand < 0 || d < from) {
            hand = h;
            from = d;
        }
    }
    if (hand < 0) return no(CarryNo::no_hand);
    if (!(from <= kHandReach)) return no(CarryNo::not_in_hand);
    const auto i = static_cast<std::size_t>(hand);
    CarryPlan p;
    p.hand = hand;
    p.from_hand = from;
    p.move = {her.at[i][0] - link.at[i][0], her.at[i][1] - link.at[i][1], her.at[i][2] - link.at[i][2]};
    p.length = Dist(her.at[i], link.at[i]);
    if (!(p.length <= kMaxCarry)) return no(CarryNo::too_far);
    if (why != nullptr) *why = CarryNo::ok;
    return p;
}

Vec3 Moved(const Vec3& p, const Vec3& move) { return {p[0] + move[0], p[1] + move[1], p[2] + move[2]}; }

M4 Moved(const M4& m, const Vec3& move) {
    M4 out = m;
    out[12] += move[0];
    out[13] += move[1];
    out[14] += move[2];
    return out;
}

Rigid RigidBetween(const M3& a, const Vec3& at_a, const M3& b, const Vec3& at_b) {
    Rigid r;
    r.from = at_a;
    r.to = at_b;
    // a^T * b (rows: p' = p * M)
    for (std::size_t i = 0; i < 3; ++i)
        for (std::size_t j = 0; j < 3; ++j) {
            float v = 0;
            for (std::size_t k = 0; k < 3; ++k) v += a[k * 3 + i] * b[k * 3 + j];
            r.turn[i * 3 + j] = v;
        }
    return r;
}

namespace {
Vec3 Turned(const Vec3& v, const M3& t) {   // v * t
    return {v[0] * t[0] + v[1] * t[3] + v[2] * t[6], v[0] * t[1] + v[1] * t[4] + v[2] * t[7],
            v[0] * t[2] + v[1] * t[5] + v[2] * t[8]};
}
}  // namespace

Vec3 Moved(const Vec3& p, const Rigid& r) {
    const Vec3 t = Turned({p[0] - r.from[0], p[1] - r.from[1], p[2] - r.from[2]}, r.turn);
    return {t[0] + r.to[0], t[1] + r.to[1], t[2] + r.to[2]};
}

M4 Moved(const M4& m, const Rigid& r) {
    M4 out = m;
    for (std::size_t row = 0; row < 3; ++row) {
        const Vec3 t = Turned({m[row * 4], m[row * 4 + 1], m[row * 4 + 2]}, r.turn);
        out[row * 4] = t[0];
        out[row * 4 + 1] = t[1];
        out[row * 4 + 2] = t[2];
    }
    const Vec3 at = Moved(Vec3{m[12], m[13], m[14]}, r);
    out[12] = at[0];
    out[13] = at[1];
    out[14] = at[2];
    return out;
}

CoopPuppet::Mat3 MovedActorRows(const CoopPuppet::Mat3& rows, const Rigid& r) {
    // The actor's rows are the world matrix's columns: world = rows^T, world' = world * turn, rows' = world'^T.
    const M3 world = TurnOfActorRows(rows);
    M3 moved{};
    for (std::size_t row = 0; row < 3; ++row) {
        const Vec3 t = Turned({world[row * 3], world[row * 3 + 1], world[row * 3 + 2]}, r.turn);
        moved[row * 3] = t[0];
        moved[row * 3 + 1] = t[1];
        moved[row * 3 + 2] = t[2];
    }
    CoopPuppet::Mat3 out{};
    for (std::size_t a = 0; a < 3; ++a)
        for (std::size_t b = 0; b < 3; ++b) out[a * 3 + b] = moved[b * 3 + a];
    return out;
}

bool CarryMemo::Fresh(std::uint64_t piece, const Vec3& at) const {
    return piece != piece_ || Dist(at, at_) > 1e-5f;
}

void CarryMemo::Wrote(std::uint64_t piece, const Vec3& at) {
    piece_ = piece;
    at_ = at;
}

std::string ProbeLine(const ProbeSlot& p) {
    char text[512];
    const std::string_view state = HandOrAway(p.bone);
    std::snprintf(text, sizeof text,
                  "coop: attach: P%d %s slot %u '%s' %.*s bone %s d %.3f ang %.1f src d %.3f ang %.1f hands L %.3f R %.3f "
                  "anim '%s'",
                  p.player + 1, p.adult ? "adult" : "kid", p.slot, p.piece.c_str(), static_cast<int>(state.size()),
                  state.data(), p.bone.empty() ? "-" : p.bone.c_str(), static_cast<double>(p.d),
                  static_cast<double>(p.ang), static_cast<double>(p.src_d), static_cast<double>(p.src_ang),
                  static_cast<double>(p.hand_l), static_cast<double>(p.hand_r), p.anim.c_str());
    return text;
}

}  // namespace CoopLocalGear
