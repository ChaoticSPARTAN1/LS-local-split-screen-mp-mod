// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: the game side of coop_local_piece_pose.h (P1 the pairing, P3 the probe line, P4 the world fallback),
// on the calc thread after the Director's frame. Credit: ChaoticSPARTAN1.
//
// Reads only: her Player's and her puppet's EquipmentUser hand slots, each piece's actor name, state and skeleton.
// Writes only with P4 (its switch, off by default, and only while no skeleton update of the copy was seen for 1 s):
// her copy's own world matrices, entries 1 to n-1. Never her Player's piece, never a slot, link, pointer or flag.
// (P2, P5 and P6, in the game's skeleton update, write her copy's own locals and world matrices:
// coop_local_piece_pose.h's Book.) A test round's switch file (LICHII_COOP_LOCAL_PIECE_POSE_FILE) is read here.
// P6's learning (with P6 or the probe on) reads her Player's bow's world matrices and locals while she does not aim.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_aim.h"
#include "coop_local_game.h"
#include "coop_local_piece_pose.h"
#include "coop_local_saria.h"
#include "coop_pose.h"
#include "coop_puppet.h"

namespace CoopLocalPiecePose {

static_assert(kObjectLocal == CoopPose::addr::kLocalArray);
static_assert(kObjectCount == CoopPose::addr::kBoneCount);
static_assert(kLocalStride == CoopPose::addr::kLocalStride);
static_assert(kFlagMask == CoopPose::addr::kFlagMask);
static_assert(kMaxPieceBones == CoopPose::kMaxPieceBones);

// The hand slots whose pieces have skeletons of their own (CoopPose::kPieceSlots: not the sword in 0, the shield in 4).
inline constexpr std::array<std::uint32_t, 5> kSlots{1, 2, 3, 5, 6};
static_assert(kSlots == CoopPose::kPieceSlots);

namespace game {

namespace pa = CoopPuppet::addr;

template <typename T>
bool ReadAt(CoopPuppet::Guest& guest, std::uint64_t address, T& out) {
    return address != 0 && guest.Read(address, &out, sizeof(T));
}

// An actor's name (the char* at actor + 0x260), read up to each 8-byte boundary at a time; "" when unreadable.
inline std::string NameOf(CoopPuppet::Guest& guest, std::uint64_t actor) {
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

// The piece in hand slot `slot` of an actor's EquipmentUser.
struct PieceSeen {
    std::uint64_t actor = 0;
    std::uint32_t state = 0;
    std::string name;
    bool Present() const { return actor != 0 && state == pa::kStatePresent; }
};
inline PieceSeen PieceAt(CoopPuppet::Guest& guest, std::uint64_t owner, std::uint32_t slot) {
    PieceSeen p;
    std::uint64_t parts = 0, eu = 0, holder = 0, actor = 0;
    std::uint32_t id = 0xFFFFFFFFu;
    if (!ReadAt(guest, owner + pa::kActorParts, parts) || parts == 0 || !ReadAt(guest, parts + pa::kPartsEquipmentUser, eu) ||
        eu == 0)
        return p;
    const std::uint64_t at = eu + pa::kEquipSlots + pa::kEquipSlotStride * slot;   // (the slot's link)
    if (!ReadAt(guest, at + pa::kEquipSlotId, id) || id == 0xFFFFFFFFu || !ReadAt(guest, at + pa::kEquipSlotHolder, holder) ||
        holder == 0 || !ReadAt(guest, holder + pa::kHolderActor, actor) || actor == 0 || actor == owner ||
        !ReadAt(guest, actor + pa::kActorState, p.state))
        return p;
    p.actor = actor;
    p.name = NameOf(guest, actor);
    return p;
}

// An actor's model skeleton (CoopPose's FindSkeleton path): the skeleton object, its arrays, bone count and model.
struct Skel {
    std::uint64_t object = 0, local = 0, world = 0, fskl = 0;
    std::uint32_t count = 0;
    std::string model;
};
inline std::optional<Skel> SkelOf(CoopPuppet::Guest& guest, std::uint64_t actor) {
    namespace sa = CoopPose::addr;
    std::uint64_t at = actor, holder = 0;
    for (std::size_t i = 0; i < sa::kSkeletonPath.size(); ++i) {
        if (i + 1 == sa::kSkeletonPath.size()) holder = at;
        if (!ReadAt(guest, at + sa::kSkeletonPath[i], at) || at == 0) return std::nullopt;
    }
    std::uint64_t resource = 0;
    char magic[4]{};
    if (!ReadAt(guest, holder + sa::kModelResource, resource) || !guest.Read(resource, magic, sizeof magic) ||
        std::memcmp(magic, "FMDL", 4) != 0)
        return std::nullopt;
    Skel s;
    std::uint16_t count = 0;
    if (!ReadAt(guest, at + sa::kBoneCount, count) || !ReadAt(guest, at + sa::kLocalArray, s.local) || s.local == 0 ||
        count == 0 || count > kMaxPieceBones)
        return std::nullopt;
    s.object = at;
    s.count = count;
    if (!ReadAt(guest, at + kObjectWorld, s.world)) s.world = 0;
    if (!ReadAt(guest, at, s.fskl)) s.fskl = 0;   // (the skeleton object's first word: its FSKL resource)
    std::uint64_t name = 0;
    std::uint16_t length = 0;
    char text[64]{};
    if (ReadAt(guest, resource + sa::kModelName, name) && ReadAt(guest, name, length) && length > 0 && length < sizeof text &&
        guest.Read(name + 2, text, length))
        s.model.assign(text, length);
    return s;
}

// The string bones of a skeleton by name, from its FSKL (bones of 88 bytes from the pointer at +0x10, each with a
// pointer to its u16-length name at +0).
inline Strings StringsOf(CoopPuppet::Guest& guest, const Skel& s) {
    Strings out{-1, -1, -1, -1};
    char magic[4]{};
    std::uint64_t array = 0;
    if (s.fskl == 0 || !guest.Read(s.fskl, magic, sizeof magic) || std::memcmp(magic, "FSKL", 4) != 0 ||
        !ReadAt(guest, s.fskl + 0x10, array) || array == 0)
        return out;
    for (std::uint32_t i = 0; i < s.count; ++i) {
        std::uint64_t name = 0;
        std::uint16_t length = 0;
        char text[32]{};
        if (!ReadAt(guest, array + 88ull * i, name) || !ReadAt(guest, name, length) || length == 0 || length >= sizeof text ||
            !guest.Read(name + 2, text, length))
            continue;
        const std::string_view n(text, length);
        for (std::size_t k = 0; k < kStringBones.size(); ++k)
            if (out[k] < 0 && n == kStringBones[k]) out[k] = static_cast<int>(i);
    }
    return out;
}

inline bool ReadWorld(CoopPuppet::Guest& guest, const Skel& s, std::vector<M4>& out) {
    out.assign(s.count, M4{});
    return s.world != 0 && guest.Read(s.world, out.data(), out.size() * sizeof(M4)) &&
           std::all_of(out.begin(), out.end(), [](const M4& m) { return CoopLocalHeld::Finite(m); });
}

}  // namespace game

// The calc thread's own state: one watch per paired copy, the string bones per skeleton, P6's rest poses by model.
struct Frames {
    struct Watch {
        std::uint64_t paired_ms = 0, last_write_ms = 0, writes_seen = 0, probe_ms = 0;
        bool said_update = false, said_world = false, said_rest = false;
    };
    std::map<std::uint64_t, Watch> watch;   // by her copy's local array
    struct StringsKept {
        std::string model;
        std::uint32_t count = 0;
        Strings strings{-1, -1, -1, -1};
    };
    std::map<std::uint64_t, StringsKept> strings;   // by a skeleton's local array
    unsigned said = 0;                               // once-lines said in the minute from said_from_ms (capped)
    std::uint64_t said_from_ms = 0;
    // (P6) the bow's own rest pose by model and bone count ("Weapon_Range_Bow#10"): her Player's bow's locals in the
    // last moment she did not aim and it was straight; kept for the session (a bow put away and taken out again keeps
    // it), and the last learning try by the same key
    std::map<std::string, std::vector<Local>> rest;
    std::map<std::string, std::uint64_t> learn_ms;
};
inline std::string RestKey(const std::string& model, std::uint32_t count) { return model + "#" + std::to_string(count); }

// (P6) Whether player `player` (1 Link, 2 the first Saria seat) aims now, from rc2ui-aim's board (coop_local_aim.h: her
// aim item in hand and an aiming command or her ZR held, a short linger). Not known (nullopt: P6 does nothing, nothing
// is learned): rc2ui-aim off (LICHII_COOP_LOCAL_AIM=0), no local game, or split not on (the board then says "not aiming"
// for everyone, which would be a guess).
using AimingFn = std::function<std::optional<bool>(int)>;
inline std::optional<bool> AimingOnBoard(int player) {
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (game == nullptr || !game->SplitNow() || !CoopLocalAim::TheSwitches().on) return std::nullopt;
    if (player < 1 || player > CoopLocalAim::kPlayers) return std::nullopt;
    return CoopLocalAim::TheBoard().Get(player - 1).aiming;
}
// The once-lines (paired / takes her Player's pose / no skeleton update): at most this many a minute. (A whole
// session's cap would be used up before the bow cells of a one-launch round; the probe lines are not capped.)
inline constexpr unsigned kMostLines = 60;
inline constexpr std::uint64_t kLinesMs = 60000;

// One frame: P1 the pairs into `book` (with P6's rest pose when it acts), then for each pair the lines, P4 and P3.
// `players`: the live local Players. `aiming`: whether a player aims (AimingOnBoard in the game; none: not known).
inline void CaveFrameWith(const Switches& sw, Book& book, Frames& st, CoopPuppet::Guest& guest,
                          const std::vector<CoopLocalSaria::Driven>& driven, const std::vector<std::uint64_t>& players,
                          std::uint64_t now_ms, const std::function<void(const std::string&)>& log,
                          const AimingFn& aiming = {}) {
    struct Found {
        Pair pair;
        int player = 0;
        std::uint32_t slot = 0;
        std::string name;
        game::Skel src, copy;
        std::optional<bool> aim;   // (P6) she aims, from the board; nullopt: not known
        bool learned = false;      // (P6) a rest pose of this bow is known
    };
    std::vector<Found> found;
    if (sw.On()) {
        for (const CoopLocalSaria::Driven& d : driven) {
            const int k = CoopLocalSaria::PlayerOf(d.number);
            if (k == 0 || !d.is_saria || !d.live || !d.shown || d.source == 0 || d.puppet == 0 ||
                std::find(players.begin(), players.end(), d.source) == players.end())
                continue;
            for (const std::uint32_t slot : kSlots) {
                const game::PieceSeen sp = game::PieceAt(guest, d.source, slot);
                if (!sp.Present() || !InScope(sw.scope, sp.name)) continue;
                const game::PieceSeen hp = game::PieceAt(guest, d.puppet, slot);
                if (!hp.Present() || hp.actor == sp.actor || hp.name != sp.name) continue;
                const auto ss = game::SkelOf(guest, sp.actor), hs = game::SkelOf(guest, hp.actor);
                if (!ss || !hs || ss->model != hs->model || ss->count != hs->count || hs->count < 2 || ss->local == hs->local)
                    continue;
                auto& kept = st.strings[hs->local];
                if (kept.model != hs->model || kept.count != hs->count) {   // (a new skeleton at that array)
                    kept.model = hs->model;
                    kept.count = hs->count;
                    kept.strings = game::StringsOf(guest, *hs);
                }
                Found f;
                f.pair = Pair{hs->local, ss->local, hs->count, kept.strings, ss->world, sw.after, sw.write};
                f.player = k + 1;
                f.slot = slot;
                f.name = sp.name;
                f.src = *ss;
                f.copy = *hs;
                if (HasStrings(kept.strings)) {   // (P6: the bow, a piece with a string)
                    f.aim = aiming ? aiming(f.player) : std::nullopt;
                    const std::string key = RestKey(hs->model, hs->count);
                    const auto tried = st.learn_ms.find(key);
                    // (the learning, reads only: her Player's bow straight by its own build while she does not aim)
                    if (LearnDue(sw.rest, sw.probe, f.aim,
                                 tried != st.learn_ms.end() ? std::optional<std::uint64_t>(tried->second) : std::nullopt, now_ms)) {
                        if (st.learn_ms.size() > 16) st.learn_ms.clear();
                        st.learn_ms[key] = now_ms;
                        std::vector<M4> sworld;
                        if (game::ReadWorld(guest, *ss, sworld) && Straight(PullOf(sworld, kept.strings))) {
                            std::vector<Local> locals(ss->count);
                            if (guest.Read(ss->local, locals.data(), locals.size() * sizeof(Local)) && AllFinite(locals)) {
                                if (st.rest.size() > 16) st.rest.clear();
                                st.rest[key] = std::move(locals);
                            }
                        }
                    }
                    const auto it = st.rest.find(key);
                    f.learned = it != st.rest.end() && it->second.size() == hs->count;
                    if (RestNow(sw.rest, sw.write, f.aim, f.learned ? it->second.size() : 0, hs->count)) {
                        f.pair.rest_now = true;
                        f.pair.rest = it->second;
                    }
                }
                found.push_back(std::move(f));
            }
        }
    }
    std::vector<Pair> pairs;
    for (const Found& f : found) pairs.push_back(f.pair);
    book.Frame(pairs);
    if (st.strings.size() > 32) st.strings.clear();
    const auto say = [&](const std::string& line) {
        if (now_ms < st.said_from_ms || now_ms - st.said_from_ms >= kLinesMs) {   // (a new minute)
            st.said_from_ms = now_ms;
            st.said = 0;
        }
        if (log && st.said < kMostLines) {
            ++st.said;
            log("coop: puppet: piece pose: " + line);
        }
    };
    std::map<std::uint64_t, Frames::Watch> next;
    for (const Found& f : found) {
        const std::string who = "player " + std::to_string(f.player) + "'s '" + f.name + "' (slot " + std::to_string(f.slot) + ")";
        Frames::Watch w;
        if (const auto it = st.watch.find(f.pair.copy_local); it != st.watch.end()) {
            w = it->second;
        } else {
            w.paired_ms = now_ms;
            say(who + " paired with her Player's (" + std::to_string(f.pair.count) + " bones, model " + f.copy.model +
                ", scope " + Name(sw.scope) + (HasStrings(f.pair.strings) ? ", a string" : "") +
                (sw.after ? ", the shape in the update's after call too" : "") +
                (sw.rest && HasStrings(f.pair.strings) ? ", the bow's own rest pose while she does not aim (P6)" : "") +
                (sw.write ? "" : ", watch only: the update writes nothing") + ")");
        }
        const Seen seen = book.SeenOf(f.pair.copy_local).value_or(Seen{});
        if (seen.Reached() > w.writes_seen) {   // (the update reached the copy: written, P6's rest pose, or watch only)
            w.writes_seen = seen.Reached();
            w.last_write_ms = now_ms;
            if (!w.said_update) {
                w.said_update = true;
                say(who + (seen.writes != 0    ? " takes her Player's pose in the game's skeleton update"
                           : seen.rested != 0 ? " takes the bow's rest pose in the game's skeleton update (P6)"
                                              : " is reached by the game's skeleton update (watch only: nothing is written)"));
            }
        }
        if (seen.rested != 0 && !w.said_rest) {   // (P6 acted on this pair: once)
            w.said_rest = true;
            say(who + ": she does not aim, her copy takes the bow's own rest pose (P6; her Player's bow was seen straight "
                      "earlier: our write, the stills decide)");
        }
        bool world_written = false;
        std::vector<M4> src_world, copy_world;
        const bool use_world = UseWorld(sw.world, now_ms, w.paired_ms, w.last_write_ms);
        const bool probe_now = sw.probe && log && now_ms - w.probe_ms >= 250;
        // (her Player's piece's world matrices: read only in a frame that needs them)
        const bool have_src = (use_world || probe_now) && game::ReadWorld(guest, f.src, src_world);
        if (use_world && have_src && game::ReadWorld(guest, f.copy, copy_world)) {
            if (const auto shaped = ShapeLike(src_world, copy_world[0])) {
                if (guest.Write(f.copy.world + sizeof(M4), shaped->data() + 1, (shaped->size() - 1) * sizeof(M4))) {
                    world_written = true;
                    copy_world = *shaped;
                    if (!w.said_world) {
                        w.said_world = true;
                        say(who + ": no skeleton update of it seen for " + std::to_string(kUpdateWaitMs) +
                            " ms: her Player's piece's shape put on its world matrices instead (unproven: the stills decide)");
                    }
                }
            }
        }
        if (probe_now) {
            w.probe_ms = now_ms;
            ProbeIn in;
            in.player = f.player;
            in.piece = f.name;
            in.slot = f.slot;
            in.src = have_src ? PullOf(src_world, f.pair.strings) : -1.0f;   // (the same model: the same bone numbers)
            in.her = world_written ? PullOf(copy_world, f.pair.strings) : seen.pull;
            in.seen = seen;
            in.world = world_written;
            in.rest_on = sw.rest && HasStrings(f.pair.strings);
            in.learned = f.learned;
            in.aiming = f.aim ? (*f.aim ? 1 : 0) : -1;
            log(ProbeLine(in));
        }
        next[f.pair.copy_local] = w;
    }
    st.watch = std::move(next);   // (a copy no longer paired is forgotten: paired again, it waits anew)
}

inline Frames& TheFrames() {
    static Frames frames;
    return frames;
}
inline Live& TheLive() {
    static Live live;
    return live;
}

// A frame with a test round's switch file named: the file's words (LiveFrame) decide the scope, P2's write, P4, P5 and
// P6 of this frame. A change is said. Switched off, the frame pairs nothing, so the book is emptied and wrap 22 writes
// no more.
inline void CaveFrameLive(const Switches& start, Live& live, const std::function<std::optional<std::string>()>& read_file,
                          Book& book, Frames& st, CoopPuppet::Guest& guest,
                          const std::vector<CoopLocalSaria::Driven>& driven, const std::vector<std::uint64_t>& players,
                          std::uint64_t now_ms, const std::function<void(const std::string&)>& log,
                          const AimingFn& aiming = {}) {
    std::string line;
    const Switches sw = LiveFrame(live, start, now_ms, read_file, &line);
    if (!line.empty() && log) log("coop: puppet: piece pose: " + line);
    CaveFrameWith(sw, book, st, guest, driven, players, now_ms, log, aiming);
}

// The Director's frame (coop_puppet.cpp, with local split's Saria seats), calc thread.
inline void CaveFrame(CoopPuppet::Guest& guest, const std::vector<CoopLocalSaria::Driven>& driven,
                      const std::vector<std::uint64_t>& players, std::uint64_t now_ms,
                      const std::function<void(const std::string&)>& log) {
    const Switches& sw = TheSwitches();
    const std::string& file = TheFile();
    const AimingFn aiming = [](int player) { return AimingOnBoard(player); };
    if (file.empty()) {   // (the default: the start's switches for the whole session)
        if (!sw.On()) return;   // (off: the book stays empty, wrap 22 returns at its first test)
        CaveFrameWith(sw, TheBook(), TheFrames(), guest, driven, players, now_ms, log, aiming);
        return;
    }
    CaveFrameLive(sw, TheLive(), [&file] { return ReadWordsFile(file); }, TheBook(), TheFrames(), guest, driven, players,
                  now_ms, log, aiming);
}

}  // namespace CoopLocalPiecePose
