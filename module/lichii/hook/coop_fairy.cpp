// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_fairy.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string_view>
#include <utility>

#include "coop_pose.h"

namespace CoopFairy {

namespace {

constexpr float kTwoPi = 6.28318530718f;

float Distance(const Vec3& a, const Vec3& b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}

} // namespace

Vec3 Follower::Goal(const CoopPuppet::Target& puppet, float t, std::uint8_t number) const {
    // Each player's fairy is a little out of step with the others.
    const float phase = static_cast<float>(number) * 1.7f;
    Vec3 local = settings_.offset;
    const std::string_view actor = puppet.actor;
    // CoopPuppet_Adult, or a tunic colour of it (CoopPuppet_Adult_Red).
    if (actor.size() >= 6 && (actor.substr(actor.size() - 6) == "_Adult" ||
                              actor.find("_Adult_") != std::string_view::npos)) {
        for (float& v : local) {
            v *= settings_.adult_scale;
        }
    }
    local[0] += settings_.circle * std::cos(kTwoPi * settings_.circle_hz * t + phase);
    local[2] += settings_.circle * std::sin(kTwoPi * settings_.circle_hz * t + phase);
    local[1] += settings_.bob * std::sin(kTwoPi * settings_.bob_hz * t + phase);
    const auto& m = puppet.rotation;  // rows
    Vec3 out = puppet.position;
    for (int i = 0; i < 3; ++i) {
        out[i] += m[i * 3 + 0] * local[0] + m[i * 3 + 1] * local[1] + m[i * 3 + 2] * local[2];
    }
    return out;
}

CoopPuppet::Input Follower::Follow(const CoopPuppet::Input& puppets, std::uint64_t now_ms,
                                   std::uint32_t live, const std::optional<Vec3>& local) {
    CoopPuppet::Input out;
    out.main_base = puppets.main_base;
    out.scene = puppets.scene;
    // The puppets' wait for the drawing after a load: a fairy made during the
    // loading screen is refused or never drawn (issue 93), so she waits too.
    out.camera = puppets.camera;
    out.drawn_since_ms = puppets.drawn_since_ms;
    out.settle_ms = puppets.settle_ms;
    if (puppets.scene != scene_) {
        scene_ = puppets.scene;
        tracks_.clear();
        rooms_.Clear();
        room_parked_.clear();
    }
    // Rooms, if this scene is a dungeon the table knows (issue 145). Every
    // player is tracked each frame, so no kept room goes stale.
    const bool rooms = settings_.rooms && rooms_.table().Has(puppets.scene);
    std::optional<int> our_room;
    if (rooms && local) {
        our_room = rooms_.Update(kLocalKey, puppets.scene, *local);
    } else {
        rooms_.Forget(kLocalKey);
    }
    rooms_.ForgetUnless([&](std::uint32_t key) {
        if (key == kLocalKey) return true;
        return std::any_of(puppets.targets.begin(), puppets.targets.end(),
                           [&](const CoopPuppet::Target& t) { return t.number == key; });
    });
    const float t = static_cast<float>(now_ms % 3600000ULL) / 1000.0f;
    std::map<std::uint8_t, Track> kept;
    for (const auto& p : puppets.targets) {
        const Vec3 goal = Goal(p, t, p.number);
        Track track{goal, now_ms};
        if (const auto it = tracks_.find(p.number); it != tracks_.end()) {
            const Track& was = it->second;
            const float dt =
                now_ms > was.ms ? static_cast<float>(now_ms - was.ms) / 1000.0f : 0.0f;
            if (Distance(was.at, goal) <= settings_.snap) {
                const float k = 1.0f - std::exp(-settings_.follow_rate * std::min(dt, 0.5f));
                for (int i = 0; i < 3; ++i) {
                    track.at[i] = was.at[i] + (goal[i] - was.at[i]) * k;
                }
            }
        }
        kept[p.number] = track;
        CoopPuppet::Target f;
        f.number = p.number;
        f.actor = settings_.actor;
        f.position = track.at;
        f.rotation = p.rotation;
        f.show = p.show;  // hidden, held or shown with her puppet
        f.why = p.why;
        // Issue 145: never without her puppet. Placed from the puppet's
        // current spot either way (parked under it), so she shows there
        // when she may.
        if (p.show != CoopPuppet::Show::hide && !(p.number < 32 && (live >> p.number & 1u) != 0)) {
            f.show = CoopPuppet::Show::hide;
            f.why = "her puppet is not shown";
        }
        // Issue 145: only in our room. Testers saw a far player's Navi glow
        // alone in their room (the puppet there, live, was not seen: the game
        // seems not to draw it in a room it has not loaded, but draws her).
        std::optional<int> their_room;
        if (rooms) {
            their_room = rooms_.Update(p.number, puppets.scene, p.position);
        }
        const bool room_free = settings_.rooms_free_count != 0 && p.number >= settings_.rooms_free_first &&
                               static_cast<unsigned>(p.number) <
                                   static_cast<unsigned>(settings_.rooms_free_first) + settings_.rooms_free_count;
        const bool other_room = !room_free && our_room && their_room && *their_room != *our_room &&
                                Distance(*local, p.position) > settings_.room_near;
        const bool room_hide = other_room && f.show != CoopPuppet::Show::hide;
        if (room_hide) {
            f.show = CoopPuppet::Show::hide;
            f.why = "her player is in another room";
        }
        bool& was_parked = room_parked_[p.number];
        if (room_hide != was_parked && log_) {
            const auto name = [](const std::optional<int>& r) {
                return r ? std::to_string(*r) : std::string("?");
            };
            log_("rooms: P" + std::to_string(p.number) + " in room " + name(their_room) +
                 ", we in room " + name(our_room) + ": " +
                 (room_hide ? "Navi parked" : "no longer parked for the room"));
        }
        was_parked = room_hide;
        out.targets.push_back(std::move(f));
    }
    tracks_ = std::move(kept);
    for (auto it = room_parked_.begin(); it != room_parked_.end();) {
        it = tracks_.count(it->first) != 0 ? std::next(it) : room_parked_.erase(it);
    }
    return out;
}

namespace {

template <typename T>
bool ReadValue(CoopPuppet::Guest& guest, std::uint64_t at, T& out) {
    return at != 0 && guest.Read(at, &out, sizeof(T));
}

bool NameIs(CoopPuppet::Guest& guest, std::uint64_t actor, std::string_view name) {
    std::uint64_t text = 0;
    std::array<char, 64> buf{};
    if (name.size() >= buf.size() || !ReadValue(guest, actor + addr::kActorName, text) ||
        !guest.Read(text, buf.data(), name.size() + 1)) {
        return false;
    }
    return std::string_view(buf.data(), name.size()) == name && buf[name.size()] == '\0';
}

bool Present(CoopPuppet::Guest& guest, std::uint64_t actor) {
    std::uint32_t state = 0;
    return ReadValue(guest, actor + addr::kActorState, state) && state == addr::kStatePresent;
}

std::string Hex(std::uint64_t v) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%#llx", static_cast<unsigned long long>(v));
    return buf;
}

} // namespace

std::uint64_t FindActor(CoopPuppet::Guest& guest, std::uint64_t main_base, std::string_view name) {
    return WalkActors(guest, main_base, [&](std::uint64_t actor) {
        return Present(guest, actor) && NameIs(guest, actor, name);
    });
}

bool ActorPresent(CoopPuppet::Guest& guest, std::uint64_t actor) {
    return Present(guest, actor);
}

bool ActorNamed(CoopPuppet::Guest& guest, std::uint64_t actor, std::string_view name) {
    return NameIs(guest, actor, name);
}

std::uint64_t WalkActors(CoopPuppet::Guest& guest, std::uint64_t main_base,
                         const std::function<bool(std::uint64_t actor)>& visit) {
    std::uint64_t manager = 0, lists = 0;
    if (main_base == 0 || !ReadValue(guest, main_base + addr::kManagerPtr, manager) ||
        !ReadValue(guest, manager + addr::kLists, lists) || lists == 0) {
        return 0;
    }
    const std::uint64_t head = lists + addr::kListHead;
    std::uint64_t node = 0;
    if (!ReadValue(guest, head, node)) {
        return 0;
    }
    for (std::size_t walked = 0; node != 0 && node != head && walked < addr::kMaxWalk; ++walked) {
        std::uint64_t owner = 0;
        if (ReadValue(guest, node + addr::kNodeOwner, owner) && owner != 0 &&
            owner + addr::kActorNode == node && visit(owner)) {
            return owner;
        }
        if (!ReadValue(guest, node, node)) {
            return 0;
        }
    }
    return 0;
}

bool Wings::StillNavi(CoopPuppet::Guest& guest) {
    return navi_ != 0 && Present(guest, navi_) && NameIs(guest, navi_, source_);
}

void Wings::Frame(CoopPuppet::Guest& guest, std::uint64_t main_base,
                  const std::vector<std::uint64_t>& fairies, std::uint64_t now_ms) {
    if (main_base == 0 || fairies.empty()) {
        return;
    }
    if (navi_ != 0 && !StillNavi(guest)) {
        Say("wings: " + source_ + " " + Hex(navi_) + " gone");
        navi_ = 0;
    }
    if (navi_ == 0) {
        if (searched_ && now_ms - std::min(now_ms, search_ms_) < kSearchMs) {
            return;
        }
        searched_ = true;
        search_ms_ = now_ms;
        navi_ = FindActor(guest, main_base, source_);
        if (navi_ == 0) {
            return;
        }
        Say("wings: copying " + source_ + " " + Hex(navi_) + " onto the fairies");
    }
    if (notes_.size() > 16) {
        notes_.clear();  // fairies come and go; a fresh map logs each again once
    }
    for (const std::uint64_t fairy : fairies) {
        std::string note;
        const bool copied = fairy != 0 && CoopPose::CopySkeleton(guest, navi_, fairy, &note);
        if (copied) {
            ++copies_;
        }
        std::string& last = notes_[fairy];
        const std::string line = (copied ? "copied " : "not copied: ") + note;
        if (line != last) {
            last = line;
            Say("wings: fairy " + Hex(fairy) + " " + line);
        }
    }
}

} // namespace CoopFairy

#ifdef LICHII_COOP

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <vector>

#include <fmt/format.h>

#include "coop_colors.h"
#include "coop_pack_dir.h"
#include "coop_local_attention.h"
#include "coop_local_fairy.h"
#include "coop_local_fairy_aim.h"
#include "coop_local_fairy_drawn.h"   // (rc2r1-aimfairy)
#include "coop_local_fairy_flight.h"
#include "coop_local_fairy_sense.h"
#include "coop_local_game.h"
#include "coop_local_saria.h"
#include "coop_local_qs_padswap.h"   // (rc2r1-quickswap: controller 0 may be hers for a moment)
#include "coop_warp_fx.h"
#include "common/logging.h"
#include "coop/host/session.hpp"
#include "coop/presence/presence.hpp"
#include "coop_svc.h"

namespace CoopFairy {

namespace {

std::string Env(const char* name) {
#ifdef _MSC_VER
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) {
        return {};
    }
    std::string out(value);
    std::free(value);
    return out;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string();
#endif
}

bool EnvOn(const char* name) {
    const auto v = Env(name);
    return !v.empty() && v != "0";
}

// The dungeon room table the puppet pack made from this player's game
// (coop_rooms.txt in a mod folder under load/<title id>, as coop_puppet.json;
// issue 145). None: no room rule.
CoopRooms::Table LoadRooms() {
    std::vector<CoopRooms::Point> points;
    int bad_all = 0;
    std::error_code ec;
    const auto title = CoopPackDir::ModsDir();
    for (const auto& mod : std::filesystem::directory_iterator(title, ec)) {
        std::ifstream in(mod.path() / "coop_rooms.txt", std::ios::binary);
        if (!in) {
            continue;
        }
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        int bad = 0;
        auto more = CoopRooms::Parse(text, &bad);
        bad_all += bad;
        points.insert(points.end(), std::make_move_iterator(more.begin()),
                      std::make_move_iterator(more.end()));
    }
    CoopRooms::Table table(std::move(points));
    if (table.empty()) {
        LOG_INFO(Core, "coop: no room table, make the puppet pack again (a far player's Navi may show in your dungeon room)");
    } else {
        LOG_INFO(Core, "coop: room table: {} placements{}", table.size(),
                 bad_all ? ", " + std::to_string(bad_all) + " bad lines skipped" : std::string());
    }
    return table;
}

// (coop_local_fairy_flight.h) An actor's name as far as it is needed to tell its kind; "" unreadable.
std::string NameOf(CoopPuppet::Guest& guest, std::uint64_t actor) {
    std::uint64_t text = 0;
    std::array<char, 48> buf{};
    if (!ReadValue(guest, actor + addr::kActorName, text) || text == 0) {
        return {};
    }
    for (const std::size_t n : {buf.size() - 1, std::size_t{16}}) {   // (a name at the end of a mapped page: the short read)
        if (guest.Read(text, buf.data(), n)) {
            buf[n] = '\0';
            return std::string(buf.data());
        }
    }
    return {};
}

// (coop_local_fairy_flight.h) What a local player could Z-target from `at`: the present enemies, people and signs
// within the lock's keep distance, her own Player left out. One walk of the actor list; the place is read first, so
// an actor far away costs one read. `only` (not 0): that one actor alone, and the walk ends at it. The calc thread.
// (fix round 3, LICHII_COOP_LOCAL_FAIRY_HOLD) A whole walk keeps the kMost NEAREST and always `held` (her target
// now, 0: none), not the first kMost in the list's order (round fx2r: her soldier dropped out of a list). `found`
// (out): how many there were within the keep distance.
std::vector<CoopLocalFairyFlight::Candidate> Around(CoopPuppet::Guest& guest, std::uint64_t main_base,
                                                    std::uint64_t self, const Vec3& at, std::uint64_t only = 0,
                                                    std::uint64_t held = 0, std::size_t* found = nullptr) {
    constexpr std::uint64_t kActorPosition = 0x31c;   // as CoopNativePlayer::addr::kActorPosition
    constexpr std::size_t kMost = 64;
    constexpr std::size_t kMostWalked = 512;          // (round 3: a whole walk's own bound)
    const bool whole = CoopLocalFairyFlight::TheSwitches().hold;
    const float keep = CoopLocalFairyFlight::LockSettings{}.keep;
    std::vector<CoopLocalFairyFlight::Candidate> out;
    WalkActors(guest, main_base, [&](std::uint64_t actor) {
        Vec3 p{};
        if (only != 0 && actor != only) {
            return false;
        }
        if (actor == self || !guest.Read(actor + kActorPosition, p.data(), sizeof(p)) ||
            !(CoopLocalFairyFlight::Distance(p, at) <= keep) || !Present(guest, actor)) {
            return only != 0;
        }
        std::string name = NameOf(guest, actor);
        const CoopLocalFairyFlight::Kind kind = CoopLocalFairyFlight::KindOf(name);
        if (kind == CoopLocalFairyFlight::Kind::none) {
            return only != 0;
        }
        // (rc2r1-ztarget, coop_local_mark_point.h) the game's own lock-on point of it, for her marker (reads only)
        CoopLocalMarkPoint::Look(actor, p, [&guest](std::uint64_t at_, void* to, std::size_t n) { return guest.Read(at_, to, n); });
        out.push_back({actor, p, kind, std::move(name)});
        return only != 0 || out.size() >= (whole ? kMostWalked : kMost);
    });
    const std::size_t n = whole && only == 0 ? CoopLocalFairyFlight::KeepNearest(out, at, kMost, held) : out.size();
    if (found != nullptr) {
        *found = n;
    }
    return out;
}

// (rc2r1-aimfairy, coop_local_fairy_drawn.h) The probe for player 1's half: while he aims (the aim side's board, split
// only), Navi's place in his own frame, said 0.6 s into each aim against the game's DrawnOffset. Reads only (his Player's
// place and turn, Navi's place); nothing of Navi or of him is written. LICHII_COOP_LOCAL_FAIRY_DRAWN_LOG=0: no lines.
void NaviWhileAiming(CoopPuppet::Guest& guest, std::uint64_t main_base, std::uint64_t now_ms, std::uint64_t navi) {
    namespace D = CoopLocalFairyDrawn;
    const D::Switches& d = D::TheSwitches();
    if (!d.on || !d.log || main_base == 0) {
        return;
    }
    static D::AimClock clock;
    static D::Budget budget;
    const D::AimClock::Now now = clock.Step(D::Aims(0), now_ms);
    if (now == D::AimClock::Now::none || !budget.Take()) {
        return;
    }
    constexpr std::uint64_t kActorPosition = 0x31c;
    std::optional<Vec3> local;
    bool adult = false;
    if (now == D::AimClock::Now::settled) {
        if (CoopLocalGame::Game* game = CoopLocalGame::Installed()) {
            adult = game->FirstAdult();
        }
        if (navi == 0 || !Present(guest, navi) || !NameIs(guest, navi, "Npc_Navi")) {
            navi = FindActor(guest, main_base, "Npc_Navi");
        }
        const std::uint64_t first = CoopPose::FindPlayer(guest, main_base);
        Vec3 at{}, navi_at{};
        CoopPuppet::Mat3 rows{};
        if (navi != 0 && first != 0 && guest.Read(first + kActorPosition, at.data(), sizeof(at)) &&
            guest.Read(first + CoopLocalFairyFlight::addr::kActorRotation, rows.data(), sizeof(rows)) &&
            guest.Read(navi + kActorPosition, navi_at.data(), sizeof(navi_at)) &&
            std::isfinite(at[0] + at[1] + at[2] + navi_at[0] + navi_at[1] + navi_at[2]) && D::Usable(rows)) {
            local = D::LocalOf(at, rows, navi_at);
        }
    }
    LOG_INFO(Core, "coop: {}", D::NaviLine(now, adult, local));
}

// (coop_local_fairy_flight.h) The calc thread, at the start of the fairies' Director's frame: each local extra
// player's Z button (her OWN pad, CoopLocalGame's ReadPad) and, while it is held, the things around her Player, for
// her fairy's target; the present thread takes them from the shelf (Pilot). Player 1's pad and the game's own
// lock-on are never used for it. With LICHII_COOP_LOCAL_FAIRY_PROBE=1 also the game's lock-on cursor, to the log.
// (fix round 2) `navi`: the game's own Npc_Navi as the wings' copy found her (0: not known; looked for here then),
// for the probe's Navi watch only (coop_local_fairy_sense.h NaviWatch): read, never written.
void LookForLocalTargets(CoopPuppet::Guest& guest, std::uint64_t main_base, std::uint64_t now_ms, std::uint64_t navi) {
    namespace Flight = CoopLocalFairyFlight;
    const Flight::Switches& sw = Flight::TheSwitches();
    if (!CoopLocalFairy::TheSwitches().on || !(sw.target || sw.probe)) {
        return;
    }
    constexpr std::uint64_t kActorPosition = 0x31c;
    constexpr std::size_t kSeats = static_cast<std::size_t>(CoopLocalInput::kMostExtra);
    static std::array<Flight::ScanClock, kSeats> clocks;
    static std::array<std::uint32_t, kSeats> serials{};
    static std::array<std::vector<Flight::Candidate>, kSeats> lists;
    static std::array<Flight::LookPlan, kSeats> plans;
    static Flight::LookTimes times;
    static std::array<CoopLocalAttention::Fsm, kSeats> attn_fsms;
    static std::array<std::uint64_t, kSeats> attn_last_ms{};
    static std::array<bool, kSeats> attn_said{};
    std::array<bool, kSeats> in_play{};
    std::optional<Vec3> second;
    bool second_z = false;
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    const auto read_fn = [&guest](std::uint64_t a, void* out, std::size_t n) { return guest.Read(a, out, n); };
    if (game != nullptr && main_base != 0) {
        for (const CoopLocalGame::SeatNow& seat : CoopLocalGame::Seats()) {
            if (seat.player < 1 || seat.player > static_cast<int>(kSeats) || seat.actor == 0) {
                continue;
            }
            const std::size_t i = static_cast<std::size_t>(seat.player - 1);
            Vec3 at{};
            if (!guest.Read(seat.actor + kActorPosition, at.data(), sizeof(at)) ||
                !std::isfinite(at[0] + at[1] + at[2])) {
                continue;
            }
            std::uint64_t buttons = 0;
            std::array<std::int32_t, 4> stick{};
            const bool z = game->ReadPad(seat.player, &buttons, stick.data()) && (buttons & Flight::kButtonZ) != 0;
            in_play[i] = true;
            if (seat.player == 1) {
                second = at;
                second_z = z;
            }
            if (!sw.target) {
                continue;
            }
            // Parallel read-only duplicate of Player 1's native AttentionSystem (coop_local_attention.h).
            // Runs every calc frame (so pre-lock hover and ZL target-switch window match P1 identically)
            // without writing a single byte to AttentionSystem or touching P1's lock-on/Navi.
            bool parallel_ok = false;
            if (CoopLocalAttention::TheSwitches().on) {
                CoopLocalAttention::Receiver recv;
                std::vector<CoopLocalAttention::Target> sorted;
                if (CoopLocalAttention::ReadReceiver(read_fn, seat.actor, CoopLocalFairyAim::ViewNow(seat.player), recv) &&
                    CoopLocalAttention::EvaluateBucket0(read_fn, main_base, recv, attn_fsms[i].LockedClient(), sorted, now_ms)) {
                    parallel_ok = true;
                    const float dt = attn_last_ms[i] != 0 && now_ms > attn_last_ms[i]
                                         ? static_cast<float>(now_ms - attn_last_ms[i]) / 1000.0f
                                         : (1.0f / 30.0f);
                    attn_last_ms[i] = now_ms;
                    const CoopLocalAttention::Snapshot snap =
                        attn_fsms[i].Step(z, dt, sorted, recv.hold_timer_param, recv.switch_timer_param, now_ms);
                    CoopLocalAttention::TheBoard().Publish(seat.player, snap);
                    if (!attn_said[i]) {
                        attn_said[i] = true;
                        LOG_INFO(Core,
                                 "coop: local co-op: player {}'s parallel AttentionSystem active (read-only mirror of "
                                 "main+0x4e24b28 Bucket 0 with P2's own split-screen frustum; "
                                 "LICHII_COOP_LOCAL_ATTENTION=0: legacy scanner)",
                                 seat.player + 1);
                    }
                    clocks[i].Due(z, now_ms);
                    ++serials[i];
                    Flight::Scan scan;
                    scan.z = snap.locked.has_value();
                    scan.serial = serials[i];
                    scan.presses = clocks[i].presses();
                    scan.exact = true;
                    if (snap.locked) {
                        Flight::Kind kind = Flight::KindOf(snap.locked->name);
                        if (kind == Flight::Kind::none) kind = Flight::Kind::enemy;
                        scan.seen.push_back(Flight::Candidate{snap.locked->actor, snap.locked->feet, kind, snap.locked->name});
                    }
                    Flight::TheScans().Offer(seat.player, std::move(scan));
                } else {
                    CoopLocalAttention::TheBoard().ClearPlayer(seat.player);
                    attn_fsms[i].Reset();
                }
            }
            if (parallel_ok) {
                continue;
            }
            if (clocks[i].Due(z, now_ms)) {
                // The first looks of a press walk all actors; after them only her held target is looked for.
                const auto aim = CoopLocalFairyAim::TheBoard().Target(seat.player, CoopLocalFairyAim::NowMs());
                const Flight::LookPlan::Out look = plans[i].Next(clocks[i].presses(), aim ? aim->id : 0);
                if (look.what == Flight::LookPlan::What::none) {
                    lists[i].clear();
                } else {
                    const auto t0 = std::chrono::steady_clock::now();
                    std::size_t found = 0;
                    lists[i] = Around(guest, main_base, seat.actor, at, look.id, aim ? aim->id : 0, &found);
                    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
                    // (fix round 3) Once: a look that found more things than a list keeps (round fx2r's Market).
                    static bool said_most = false;
                    if (sw.probe && !said_most && found > lists[i].size()) {
                        said_most = true;
                        LOG_INFO(Core, "coop: local co-op: fairy probe: player {}'s look found {} things within {:.0f} m: "
                                 "the {} nearest are kept{} (LICHII_COOP_LOCAL_FAIRY_HOLD=old: the first {} in the "
                                 "actor list's order, as before)", seat.player + 1, found, Flight::LockSettings{}.keep,
                                 lists[i].size(), aim ? ", and her held target" : "", lists[i].size());
                    }
                    const std::string line = times.Add(static_cast<std::uint64_t>(us), look.what == Flight::LookPlan::What::all);
                    if (sw.probe && !line.empty()) {
                        LOG_INFO(Core, "coop: {}", line);
                    }
                }
                ++serials[i];
            }
            Flight::Scan scan;
            scan.z = z;
            scan.serial = serials[i];
            scan.presses = clocks[i].presses();
            if (z) {
                scan.seen = lists[i];
            }
            Flight::TheScans().Offer(seat.player, std::move(scan));
        }
    }
    for (std::size_t i = 0; i < kSeats; ++i) {
        if (!in_play[i]) {   // not in play (left, being made again): no Z, no list
            clocks[i].Due(false, now_ms);
            lists[i].clear();
            attn_fsms[i].Reset();
            attn_last_ms[i] = 0;
            CoopLocalAttention::TheBoard().ClearPlayer(static_cast<int>(i) + 1);
            if (sw.target) {
                Flight::TheScans().Offer(static_cast<int>(i) + 1, Flight::Scan{false, serials[i], {}, clocks[i].presses()});
            }
        }
    }
    NaviWhileAiming(guest, main_base, now_ms, navi);   // (rc2r1-aimfairy: reads only)
    if (sw.probe && main_base != 0) {
        static Flight::ProbeSaid said;
        std::uint64_t system = 0;
        std::optional<Vec3> cursor;
        // (fix round 3) Both places the game's cursor node reads (LICHII_COOP_LOCAL_FAIRY_PROBE_P1=0: the first only).
        std::optional<std::array<std::uint32_t, 6>> words;
        if (ReadValue(guest, main_base + Flight::addr::kCursorPtr, system) && system != 0) {
            std::array<std::uint32_t, 6> raw{};
            const std::size_t n = sw.probe_p1 ? sizeof(raw) : sizeof(std::uint32_t) * 3;
            if (!sw.probe_p1) {
                raw.fill(0x7fc00000u);
            }
            if (guest.Read(system + Flight::addr::kCursorAt, raw.data(), n)) {
                words = raw;
                cursor = Flight::CursorOf(raw, sw.probe_p1).at;
            }
        }
        // (the probe's lines only) Player 1's Z: bit 2 of the game's first controller's held word (+0x114), or of its
        // pressed word (+0x8) on the press frame. (rc2-linkz: round 3 read +0x8 alone, a one-frame press, as "held";
        // LICHII_COOP_LOCAL_FAIRY_PROBE_P1Z=old reads it so again.) Each hold's count is said when it ends.
        static const bool first_zl_old = Env("LICHII_COOP_LOCAL_FAIRY_PROBE_P1Z") == "old";
        static Flight::FirstZl first_zl;
        std::optional<bool> first_z;
        std::uint64_t manager = 0, first_pad = 0;
        std::uint32_t pressed_word = 0, held_word = 0;
        const bool words_read = !CoopLocalQsPadSwap::The().Swap().Active() &&
            ReadValue(guest, main_base + CoopLocalInput::addr::kControllerManager, manager) && manager != 0 &&
            ReadValue(guest, manager + CoopLocalInput::ControllerSlot(0), first_pad) && first_pad != 0 &&
            ReadValue(guest, first_pad + Flight::kPadPressed, pressed_word) &&
            ReadValue(guest, first_pad + Flight::kPadHeld, held_word);
        const Flight::FirstZl::Out zl = words_read ? first_zl.Step(pressed_word, held_word, first_zl_old)
                                                   : first_zl.Step(std::nullopt, std::nullopt, first_zl_old);
        if (words_read) {
            first_z = zl.held;
        }
        if (!zl.line.empty()) {
            LOG_INFO(Core, "coop: {}", zl.line);
        }
        if (const std::string line = said.Line(cursor, second_z, second, first_z); !line.empty()) {
            LOG_INFO(Core, "coop: {}", line);
        }
        // (fix round 3, LICHII_COOP_LOCAL_FAIRY_PROBE_P1) Rounds fx1 / fx2r: player 1's ZL never showed the game's
        // cursor (in fx2r he stood at the Market's gate, 58 m from her, with nothing in front of him). At each press of
        // his Z: the cursor's words; while it is held: the thing in front of him by the module's own pick, for the
        // Navi watch (reads only, his Player, its place at +0x31c and turn at +0x328).
        static Flight::ScanClock first_clock;
        static Flight::Lock first_lock([] {
            Flight::LockSettings s;
            s.miss_looks = 3;
            s.near_kept = true;
            s.pick_looks = Flight::LookPlan::kFull;
            return s;
        }());
        static std::uint32_t first_serial = 0;
        static std::vector<Flight::Candidate> first_list;
        static std::size_t first_around = 0;
        static std::uint64_t first_said = ~0ull;
        std::optional<Vec3> first_thing;
        const std::uint64_t first_actor = sw.probe_p1 ? CoopPose::FindPlayer(guest, main_base) : 0;
        Vec3 first_at{};
        Flight::Mat3 first_rows{};
        const bool first_known = first_actor != 0 && guest.Read(first_actor + kActorPosition, first_at.data(), sizeof(first_at)) &&
                                 std::isfinite(first_at[0] + first_at[1] + first_at[2]) &&
                                 guest.Read(first_actor + Flight::addr::kActorRotation, first_rows.data(), sizeof(first_rows));
        const bool z1 = sw.probe_p1 && first_known && first_z.value_or(false);
        // (rc2-linkz) The cursor's words at the press and again FirstZl::kLateWords frames into the hold.
        if (z1 && zl.words) {
            LOG_INFO(Core, "coop: {}", Flight::CursorWordsLine(system, words, zl.frame));
        }
        if (sw.probe_p1) {
            if (first_clock.Due(z1, now_ms)) {
                std::size_t found = 0;
                const std::uint64_t held = first_lock.held() && first_said != ~0ull ? first_said : 0;
                first_list = Around(guest, main_base, first_actor, first_at, 0, held, &found);
                first_around = found;
                ++first_serial;
            }
            Flight::Scan scan{z1, first_serial, z1 ? first_list : std::vector<Flight::Candidate>{}, first_clock.presses()};
            const std::optional<Flight::Candidate> thing =
                first_lock.Step(scan, first_at, Flight::Forward(first_rows));
            const std::uint64_t id = thing ? thing->id : 0;
            if (z1 && first_serial != 0 && id != first_said) {
                first_said = id;
                LOG_INFO(Core, "coop: {}", Flight::FirstThingLine(thing, first_at, first_around));
            } else if (!z1) {
                first_said = ~0ull;
            }
            if (thing) {
                first_thing = thing->at;
            }
        }
        // (fix round 2) The Navi watch: where the game's own Navi is this frame against both players, the game's
        // cursor and player 2's own target. A line when it changes, and once a second while a Z is held.
        static CoopLocalFairySense::NaviWatch watch(
            CoopLocalFairySense::NaviSettingsFor(Env("LICHII_COOP_LOCAL_FAIRY_PROBE")));
        static std::uint64_t found = 0, looked_ms = 0;
        if (navi != 0) {
            found = navi;
        } else if (!(found != 0 && Present(guest, found) && NameIs(guest, found, "Npc_Navi")) &&
                   now_ms - std::min(now_ms, looked_ms) >= 1000) {
            looked_ms = now_ms;
            found = FindActor(guest, main_base, "Npc_Navi");
        }
        CoopLocalFairySense::NaviFrame frame;
        const auto place = [&](std::uint64_t actor) -> std::optional<Vec3> {
            Vec3 p{};
            if (actor == 0 || !guest.Read(actor + kActorPosition, p.data(), sizeof(p)) ||
                !std::isfinite(p[0] + p[1] + p[2])) {
                return std::nullopt;
            }
            return p;
        };
        if (found != 0 && Present(guest, found) && NameIs(guest, found, "Npc_Navi")) {
            frame.navi = place(found);
        }
        frame.p1 = place(CoopPose::FindPlayer(guest, main_base));
        frame.p2 = second;
        frame.cursor = cursor;
        if (const auto aim = CoopLocalFairyAim::TheBoard().Target(1, CoopLocalFairyAim::NowMs())) {
            frame.p2_target = aim->at;
        }
        frame.p1_thing = first_thing;
        frame.z1 = first_z.value_or(false);
        frame.z2 = second_z;
        frame.now_ms = now_ms;
        for (const std::string& line : watch.Step(frame)) {
            LOG_INFO(Core, "coop: {}", line);
        }
        if (watch.frames() % 900 == 0) {
            LOG_INFO(Core, "coop: {}", watch.Summary());
        }
    }
}

// (fix round 2, coop_local_fairy_sense.h) Her colour: LICHII_COOP_LOCAL_FAIRY_COLOUR, read once.
const CoopLocalFairySense::Colour& TheColour() {
    static const CoopLocalFairySense::Colour colour = CoopLocalFairySense::Colour::Parse(
        CoopLocalFairy::TheSwitches().on, Env("LICHII_COOP_LOCAL_FAIRY_COLOUR"),
        Env("LICHII_COOP_LOCAL_FAIRY_COLOUR_STRENGTH"));
    return colour;
}

// (review 2, B2) One walk of the game's WHOLE actor list, each actor to `visit`. False when the walk did not come
// round to the list's head (a read failed, or the list is longer than a walk may be): then nothing is known of the
// actors it did not reach, and nothing may be concluded from it.
bool WalkWhole(CoopPuppet::Guest& guest, std::uint64_t main_base, const std::function<void(std::uint64_t actor)>& visit) {
    std::uint64_t manager = 0, lists = 0;
    if (main_base == 0 || !ReadValue(guest, main_base + addr::kManagerPtr, manager) ||
        !ReadValue(guest, manager + addr::kLists, lists) || lists == 0) {
        return false;
    }
    const std::uint64_t head = lists + addr::kListHead;
    std::uint64_t node = 0;
    if (!ReadValue(guest, head, node)) {
        return false;
    }
    for (std::size_t walked = 0; walked < addr::kMaxWalk; ++walked) {
        if (node == head) {
            return true;
        }
        if (node == 0) {
            return false;
        }
        std::uint64_t owner = 0;
        if (ReadValue(guest, node + addr::kNodeOwner, owner) && owner != 0 && owner + addr::kActorNode == node) {
            visit(owner);
        }
        if (!ReadValue(guest, node, node)) {
            return false;
        }
    }
    return false;
}

// (review 2, B2) CoopColors::Apply's store, on the model object that was just TESTED (Apply reads the actor's model
// again; here the object written is the very one the allow-list passed).
CoopColors::Applied ApplyToModel(CoopPuppet::Guest& guest, std::uint64_t model, const CoopColors::Rgba& tint) {
    CoopColors::Rgba now{};
    std::uint32_t dirty = 0;
    if (model == 0 || !guest.Read(model + CoopColors::addr::kModelColor, now.data(), sizeof(now))) {
        return CoopColors::Applied::no_model;
    }
    if (now == tint) {
        return CoopColors::Applied::same;
    }
    if (!guest.Read(model + CoopColors::addr::kModelDirty, &dirty, sizeof(dirty))) {
        return CoopColors::Applied::no_model;
    }
    guest.Write(model + CoopColors::addr::kModelColor, tint.data(), sizeof(tint));
    dirty |= CoopColors::addr::kDirtyColor;
    guest.Write(model + CoopColors::addr::kModelDirty, &dirty, sizeof(dirty));
    return CoopColors::Applied::written;
}

// (fix round 2; review 2, B2) The calc thread, each frame, after the fairies' Director's own step: every live LOCAL
// Saria's fairy takes the Kokiri colour as the game's own per-model colour (coop_colors.h: four floats on HER actor's
// own model object, a plain store). An allow-list (CoopLocalFairySense::MayColour), every fact of it read THIS frame:
//   - the slot is one of the local Saria seats', live, and its actor is one of the pack's own fairy actors
//     (CoopFairy_...; never the default Dm_Npc_Navi, a kind the game makes itself, never Npc_Navi);
//   - the actor is present and the name read from it is the slot's actor name (an address the game gave to another
//     actor fails here);
//   - the scene is the one she was first seen live in (`scene`: CoopLocalFairySense::SceneMark of the scene now, as
//     the present thread last published it; 0 in a load);
//   - one walk of the game's WHOLE actor list met her own actor and NO other actor with the same model object. So her
//     model object is hers alone: not Navi's, not a Kokiri's fairy's, not another player's fairy's, whether or not
//     anyone knows where Navi is (LICHII_COOP_FAIRY_WINGS=0, or before the wings' search found her). "One model
//     object per actor" is thus checked each frame, not taken on trust; were the game to share one, nothing is written.
// Navi is never written: her model is only compared. The fairies' Director's own tint cannot write here too: it
// needs Director::SetTint, which only the puppets' Director is given (CoopPuppet's glue), so `tint_` is 0 here.
void ColourLocalFairies(CoopPuppet::Guest& guest, const std::vector<CoopPuppet::Director::SlotView>& slots,
                        std::uint64_t main_base, std::uint64_t scene) {
    const CoopLocalFairySense::Colour& colour = TheColour();
    if (!colour.on) {
        return;
    }
    namespace Sense = CoopLocalFairySense;
    constexpr CoopLocalFairy::Numbers kLocal{CoopLocalSaria::NumberFor(1),
                                             static_cast<std::uint8_t>(CoopLocalInput::kMostExtra)};
    static Sense::ColourGate gate;
    struct One {
        const CoopPuppet::Director::SlotView* slot = nullptr;
        std::uint64_t model = 0;
        bool met = false;
        int others = 0;
        std::uint64_t other = 0;   // the first other actor with her model object (the refusal's line)
    };
    std::vector<One> ones;
    for (const auto& slot : slots) {
        if (!kLocal.Has(slot.number)) {
            continue;
        }
        if (slot.phase != CoopPuppet::Phase::live || slot.actor == 0) {
            gate.Gone(slot.number);
            continue;
        }
        ones.push_back(One{&slot, CoopColors::ModelOf(guest, slot.actor), false, 0, 0});
    }
    if (ones.empty()) {
        return;
    }
    const auto t0 = std::chrono::steady_clock::now();
    std::size_t actors = 0;
    const bool whole = WalkWhole(guest, main_base, [&](std::uint64_t actor) {
        ++actors;
        const std::uint64_t model = CoopColors::ModelOf(guest, actor);
        for (One& one : ones) {
            if (actor == one.slot->actor) {
                one.met = true;
            } else if (model != 0 && model == one.model) {
                if (one.others++ == 0) {
                    one.other = actor;
                }
            }
        }
    });
    if (CoopLocalFairyFlight::TheSwitches().probe) {
        static std::uint64_t n = 0, sum = 0, worst = 0;
        const auto us = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
        ++n;
        sum += us;
        worst = std::max(worst, us);
        if (n >= 600) {
            LOG_INFO(Core,
                     "coop: local co-op: fairy probe: colour: {} walks of all actors ({} now): mean {} us, worst {} us",
                     n, actors, sum / n, worst);
            n = sum = worst = 0;
        }
    }
    for (const One& one : ones) {
        const auto& slot = *one.slot;
        const std::string name = NameOf(guest, slot.actor);
        Sense::ColourFacts facts;
        facts.actor = slot.actor;
        facts.model = one.model;
        facts.present = Present(guest, slot.actor);
        facts.slot_name = slot.actor_name;
        facts.read_name = name;
        facts.scene = scene;
        facts.scene_first = gate.First(slot.number, slot.actor, scene);
        facts.walk_whole = whole;
        facts.walk_met_her = one.met;
        facts.others_with_model = one.others;
        const Sense::ColourNo no = Sense::MayColour(facts);
        const int player = static_cast<int>(slot.number) - static_cast<int>(kLocal.first) + 2;
        if (no != Sense::ColourNo::ok) {
            if (gate.Say(slot.number, no)) {
                LOG_INFO(Core,
                         "coop: local co-op: fairy: {} player {}'s fairy {} (read as '{}') {:#x}, model {:#x}: {}{}; "
                         "nothing is written",
                         Sense::Refused(no) ? "COLOUR REFUSED for" : "the colour waits for", player, slot.actor_name, name,
                         slot.actor, one.model, Sense::ColourNoText(no),
                         no == Sense::ColourNo::shared
                             ? fmt::format(" ({} other(s), the first {} {:#x})", one.others, NameOf(guest, one.other), one.other)
                             : std::string());
            }
            continue;
        }
        const auto result = ApplyToModel(guest, one.model, colour.Rgba());
        if (result != CoopColors::Applied::no_model && gate.Say(slot.number, no)) {
            // (the line only) Where Navi is now, so the log shows her model object beside the fairy's.
            const std::uint64_t navi = FindActor(guest, main_base, "Npc_Navi");
            LOG_INFO(Core,
                     "coop: local co-op: fairy: player {}'s fairy {} {:#x} takes the colour {} (strength {:.2f}) on her "
                     "own model {:#x}: none of the other {} actors of the scene has that model object; Navi {:#x}, "
                     "model {:#x}, is not written (LICHII_COOP_LOCAL_FAIRY_COLOUR=0: off)",
                     player, name, slot.actor, CoopColors::Text(colour.rgb), colour.strength, one.model,
                     actors > 0 ? actors - 1 : 0, navi, CoopColors::ModelOf(guest, navi));
        }
    }
}

struct Glue {
    bool on = false;
    std::unique_ptr<CoopPuppet::Director> director;
    std::unique_ptr<CoopPuppet::Planner> planner;  // the present thread only
    std::unique_ptr<Follower> follower;            // the present thread only
    std::unique_ptr<Wings> wings;                  // the calc thread only
    std::atomic<std::uint64_t> main_base{0};       // as last published
    // (review 2, B2) CoopLocalFairySense::SceneMark of the scene as last published; 0: none (a load).
    std::atomic<std::uint64_t> scene_mark{0};

    Glue() {
        // The cave is there only with the puppets; the fairy follows them.
        const bool puppets = EnvOn("LICHII_COOP_PUPPET") || EnvOn("LICHII_COOP_DEBUG_PUPPET");
        if (!puppets || Env("LICHII_COOP_FAIRY") == "0") {
            LOG_INFO(Core, "coop: fairies off");
            return;
        }
        Settings settings;
        if (const auto actor = Env("LICHII_COOP_FAIRY_ACTOR"); !actor.empty()) {
            settings.actor = actor;
        }
        settings.rooms = Env("LICHII_COOP_FAIRY_ROOMS") != "0";  // issue 145
        // (coop_local_fairy.h) A local Saria's fairy is never parked for the room rule: her player sees her own room.
        if (CoopLocalFairy::TheSwitches().on) {
            settings.rooms_free_first = CoopLocalSaria::NumberFor(1);
            settings.rooms_free_count = static_cast<std::uint8_t>(CoopLocalInput::kMostExtra);
            const CoopLocalFairyFlight::Switches& flight = CoopLocalFairyFlight::TheSwitches();
            LOG_INFO(Core,
                     "coop: local fairy: flight {} (LICHII_COOP_LOCAL_FAIRY_FLIGHT=shoulder: by her shoulder), her owner's "
                     "Z-target {} (LICHII_COOP_LOCAL_FAIRY_TARGET=0: off), probe {}",
                     flight.navi ? "navi" : "shoulder", flight.target ? "on" : "off", flight.probe ? "on" : "off");
            const CoopLocalFairyAim::Switches& aim = CoopLocalFairyAim::TheSwitches();
            LOG_INFO(Core,
                     "coop: local fairy: Z guard {} (LICHII_COOP_LOCAL_FAIRY_ZGUARD=0: her Player sees ZL), her camera "
                     "frames her target {} (LICHII_COOP_LOCAL_FAIRY_CAMERA=0: off), marker in her part {} "
                     "(LICHII_COOP_LOCAL_FAIRY_MARK=0: off), angle of view {} degrees",
                     aim.guard ? "on" : "off", aim.camera ? "on" : "off", aim.mark ? "on" : "off", aim.fov_deg);
            const CoopLocalFairySense::Colour& colour = TheColour();
            LOG_INFO(Core,
                     "coop: local fairy: fix 2: pick {} (LICHII_COOP_LOCAL_FAIRY_PICK=old), her owner's state and picture "
                     "{} (LICHII_COOP_LOCAL_FAIRY_SENSE=0), floor memory {} (LICHII_COOP_LOCAL_FAIRY_FLOOR=0), her camera "
                     "{} (LICHII_COOP_LOCAL_FAIRY_CAMERA=turn), marker {} (LICHII_COOP_LOCAL_FAIRY_MARK=strict), colour {} "
                     "(LICHII_COOP_LOCAL_FAIRY_COLOUR=0), swim lift {:.2f}",
                     flight.pick_strict ? "picture" : flight.pick_view ? "rules" : flight.pick ? "facing" : "old", flight.sense ? "on" : "off", flight.floor ? "on" : "off",
                     aim.frame ? "frames" : aim.camera ? "turns" : "off", aim.clamp ? "kept" : aim.mark ? "strict" : "off",
                     colour.on ? fmt::format("{} {:.2f}", CoopColors::Text(colour.rgb), colour.strength) : std::string("off"),
                     CoopLocalFairyFlight::TheFlightSettings().swim_lift);
            // (fix round 3) One line for the round's checks (tools/flight-check.sh fix3).
            LOG_INFO(Core,
                     "coop: local fairy: fix 3: arrow {} (LICHII_COOP_LOCAL_FAIRY_MARK_ANCHOR=old), hold {} "
                     "(LICHII_COOP_LOCAL_FAIRY_HOLD=old), repick {} (LICHII_COOP_LOCAL_FAIRY_REPICK=0), probe of player 1 {} "
                     "(LICHII_COOP_LOCAL_FAIRY_PROBE_P1=0)",
                     aim.anchor ? "over" : aim.clamp ? "edge" : "off", flight.hold ? "kept" : "old",
                     flight.repick ? "on" : "off", flight.probe_p1 ? "on" : "off");
        }
        // The same plan as the puppets' (CoopSvc's ConfigurePuppets); the
        // actor name is not used, the fairy has its own.
        CoopPuppet::PlannerSettings puppet_settings;
        puppet_settings.debug = EnvOn("LICHII_COOP_TEST_PUPPET");
        // The warp effects' lead: a fairy is held as its puppet is (coop_warp_fx.h).
        if (Env("LICHII_COOP_WARP_FX") != "0" && Env("LICHII_COOP_WARP_FX_LEAD") != "0") {
            puppet_settings.warp_hold_shown = [](std::uint8_t n, CoopPuppet::Vec3* at) { return CoopWarpFx::HoldShownNow(n, at); };
            puppet_settings.warp_hold_hidden = [](std::uint8_t n) { return CoopWarpFx::HoldHiddenNow(n); };
        }
        LOG_INFO(Core, "coop: fairies on, actor {}, rooms {}", settings.actor, settings.rooms ? "on" : "off");
        director = std::make_unique<CoopPuppet::Director>(
            [](const std::string& line) { LOG_INFO(Core, "fairy {}", line); },
            EnvOn("LICHII_COOP_DEBUG_PUPPET"));
        // Navi has a physics body: a plain write of her place is undone.
        director->SetMatrixCall(true);
        // Local split's Saria (her voice, her Player's hide, the pause close-up) is the puppets' Director's alone:
        // run here too, a second time each frame, it would undo that one's work (review B1). Always off here.
        director->SetLocalSaria(false);
        planner = std::make_unique<CoopPuppet::Planner>(puppet_settings);
        CoopRooms::Table rooms = settings.rooms ? LoadRooms() : CoopRooms::Table{};
        follower = std::make_unique<Follower>(
            std::move(settings), std::move(rooms),
            [](const std::string& line) { LOG_INFO(Core, "fairy coop: {}", line); });
        // LICHII_COOP_FAIRY_WINGS=0: no wing beat (the fairies hang still).
        if (Env("LICHII_COOP_FAIRY_WINGS") != "0") {
            wings = std::make_unique<Wings>(
                "Npc_Navi", [](const std::string& line) { LOG_INFO(Core, "fairy {}", line); });
        }
        CoopSvc::AddCaller(kCallerOrder, [this](CoopPuppet::Guest& guest, bool after_call,
                                                std::uint64_t result, std::uint64_t now_ms) {
            auto call = director->Step(guest, after_call, result, now_ms);
            if (!after_call) {
                // (coop_local_fairy_flight.h) A local Saria's fairy: her owner's Z button and what is around her.
                LookForLocalTargets(guest, main_base.load(), now_ms, wings ? wings->navi() : 0);
                // (coop_local_fairy_sense.h) Her colour, on her own model alone (the allow-list).
                ColourLocalFairies(guest, director->Slots(), main_base.load(), scene_mark.load());
            }
            if (!after_call && wings) {
                // The start of a frame: the director has just found its live
                // fairies, and the copy is made before any call of ours.
                std::vector<std::uint64_t> fairies;
                for (const auto& slot : director->Slots()) {
                    if (slot.phase == CoopPuppet::Phase::live && slot.actor != 0) {
                        fairies.push_back(slot.actor);
                    }
                }
                wings->Frame(guest, main_base.load(), fairies, now_ms);
            }
            return call;
        });
        on = true;
    }
};

Glue& TheGlue() {
    static Glue glue;  // kept for the whole run: the cave holds its director
    return glue;
}

} // namespace

void Publish(std::uint64_t main_base, const std::optional<std::string>& scene,
             const std::optional<Vec3>& position, bool local_event,
             coop::host::Session* session, std::uint64_t server_now_us) {
    Glue& glue = TheGlue();
    if (!glue.on) {
        return;
    }
    // The same remotes CoopPuppet::Publish plans from, so the plans agree.
    const std::vector<CoopPuppet::Remote> remotes = CoopPuppet::Collect(session, server_now_us);
    const auto now_ms = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
    glue.main_base.store(main_base);
    if (CoopLocalFairy::TheSwitches().on) {   // (her colour's scene test; nothing with the local fairy off)
        glue.scene_mark.store(CoopLocalFairySense::SceneMark(scene ? std::string_view(*scene) : std::string_view()));
    }
    auto puppets = glue.planner->Plan(main_base, scene, position, local_event, remotes, now_ms);
    // (coop_local_fairy.h) Split screen: the local Saria seats' puppets of this frame are followed too, so player 2's
    // Saria has a fairy as a remote player's puppet has. Nothing unless LICHII_COOP_LOCAL_FAIRY=1.
    const CoopLocalFairy::Switches& local = CoopLocalFairy::TheSwitches();
    constexpr CoopLocalFairy::Numbers kLocal{CoopLocalSaria::NumberFor(1),
                                             static_cast<std::uint8_t>(CoopLocalInput::kMostExtra)};
    if (local.on) {
        CoopLocalFairy::Add(puppets, CoopLocalFairy::TheShelf().Take());
    }
    CoopPuppet::StampDrawing(puppets, now_ms);
    auto fairies = glue.follower->Follow(puppets, now_ms, CoopPuppet::LivePuppets(), position);
    if (local.on) {
        CoopLocalFairy::Dress(fairies, kLocal, local.actor);
        static CoopLocalFairy::Said said;   // the present thread only
        if (const std::string line = said.Line(fairies, kLocal); !line.empty()) {
            LOG_INFO(Core, "coop: {}", line);
        }
        // (coop_local_fairy_flight.h) She flies as a partner fairy does, for her owner only: rest, lead, and to her
        // owner's own Z-target. Remote players' fairies and player 1's Navi are not touched.
        static CoopLocalFairyFlight::Pilot pilot(CoopLocalFairyFlight::TheSwitches(),
                                                 CoopLocalFairyFlight::TheFlightSettings());   // the present thread only
        // (fix round 2, coop_local_fairy_sense.h) Player 1's feet are floor her fairy may lead over too.
        static CoopLocalFairySense::Walker first_walker;
        if (position && first_walker.Step(*position, now_ms)) {
            pilot.NoteFloor(*position);
        }
        for (const std::string& line : pilot.Fly(
                 puppets, fairies, kLocal, [](int player) { return CoopLocalFairyFlight::TheScans().Take(player); },
                 now_ms, [](int player) {
                     // What her owner's own Player is doing and her owner's own camera: never player 1's.
                     CoopLocalFairyFlight::Sense sense;
                     sense.state = CoopLocalFairySense::TheStates().Of(player, CoopLocalFairyAim::NowMs());
                     sense.view = CoopLocalFairyAim::ViewNow(player);
                     sense.aiming = CoopLocalFairyDrawn::Aims(player);   // (rc2r1-aimfairy: the aim side, split only)
                     return sense;
                 })) {
            LOG_INFO(Core, "coop: {}", line);
        }
        if (CoopLocalFairyFlight::TheSwitches().probe) {
            static std::uint64_t status_ms = 0;
            if (now_ms - std::min(now_ms, status_ms) >= 1000) {
                status_ms = now_ms;
                for (const std::string& line : pilot.Status(kLocal)) {
                    LOG_INFO(Core, "coop: {}", line);
                }
            }
        }
        // (coop_local_fairy_aim.h) Which local fairies are flown now, and each one's target: for her owner's Z guard,
        // camera and marker, and for the calc thread's looks (LookPlan). Nothing of player 1's.
        {
            for (int k = 1; k <= CoopLocalInput::kMostExtra; ++k) {
                const auto it = pilot.Aims().find(k);
                if (it == pilot.Aims().end()) {
                    CoopLocalFairyAim::TheBoard().Parked(k);
                } else {
                    CoopLocalFairyAim::TheBoard().Flown(
                        k, it->second ? std::optional(CoopLocalFairyAim::AimOf(*it->second)) : std::nullopt, now_ms);
                }
            }
        }
    }
    glue.director->SetInput(std::move(fairies));
}

CoopRooms::Table RoomTable() {
    return LoadRooms();
}

} // namespace CoopFairy

#endif  // LICHII_COOP
