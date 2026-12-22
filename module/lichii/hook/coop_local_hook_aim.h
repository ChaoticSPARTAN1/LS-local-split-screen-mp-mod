// SPDX-License-Identifier: GPL-3.0-or-later
// Local split (stream rc2r1-hookshot, ledger B110): player 2's hookshot / longshot aims with HER camera.
// Credit: ChaoticSPARTAN1.
//
// B110 (round rc2.1r1c): Saria's aim view and reticle are in her half, yet her red sight line leaves her hand far off
// her reticle and her hook flies elsewhere (Hyrule Field: to the left, out of her picture; Kokiri Forest: at Link).
//
// THE CAUSE (read from the game, main of build e0f3ccfaf50065ae, rc2r1-hookshot 2026-11-22; proven by disassembly):
//  - Each frame the AI node ExecuteEquipmentUserUpdateHookshotAimInfo runs EquipmentUser::UpdateHookshotAimInfo
//    (main+0x2dff7e0). It takes the piece in hand slot 3 (EquipmentUser+0x68), its hookshot component C (parts+0x180),
//    and calls the aim compute main+0x2dcff10 with x0 = C. C+0x18 is the piece, C+0x28 / +0x30 the holder and id of the
//    Player that holds it.
//  - The aim compute's ray (main+0x2b8fa80; the Z-target paths main+0x2b910b0 / +0x2b92440 and main+0x2dd0524) gets
//    its DIRECTION from the camera in slot 0 of the game's camera slots: [[main+0x4c7e888]] + 0x230 (32 slots of 0x20:
//    holder +0x8, id +0x10) -> actor [holder+0x40] -> parts+0x360 -> eye at +0xaa8, look-at at +0xab4; the ray runs
//    along normalize(look-at - eye) from the holder's own depth on that line. The slot index is the constant 0 at all
//    eleven aim call sites. Nothing of the aiming Player picks the camera.
//  - The result goes into the Player's aim holder (parts+0x3d8, +0x30): the sight line (effect Wpn_Hookshot_Sight_Line_00
//    of Effect/Weapon_Range_Hookshot) ends on it and the shot (main+0x2e00990, from the hookshot's muzzle bone) flies
//    to it.
//  - The game has ONE PlayerCamera and it follows player 1 (rc2ui-aim). So player 2's Player aims along player 1's
//    camera ray: the sight line and the hook go where player 1's picture centre is, not where her reticle is.
//    Player 1 is right by construction (his camera is slot 0): matrix cells A adult Hookshot / Longshot P1 PASS.
//  [guess, the probe below decides it] slot 0's actor is the PlayerCamera; its eye / look-at are the ones player 1's
//    gameplay view is built from.
//
//  [guess, HK0 decides] the ray reads eye / look-at from the RETURN of the cast main+0x2d0d420(&part) (a virtual call,
//    vtable slot 0, that may adjust the pointer); this module reads and writes at part + kCamEye. A wrong offset fails
//    safe: garbage never passes the match check below, so nothing is written.
//
// THE FIX (needs Hookshot runtime patch 0119: wrap 26 on main+0x2dcff10, i.e. the game executable rebuilt):
//  WHICH THREAD [unknown, the first-call line decides]: the aim compute is called from an AI node, and the round log has
//  AI-node wraps on ModuleSystemWorker2-4 / BaseProcExecutor1-2, so it may run IN PARALLEL with other actors' jobs.
//  The swap therefore never runs unguarded (review blocker 1, option b):
//   - The Gate: every wrap-26 call (Link's aim compute too) goes through one atomic. Her window holds it alone; another
//     aim compute that arrives while it is open waits (at most kSpinUs) until her camera is back in slot 0. So Link's
//     laser and shot can never be computed from her camera. A wait that times out is an OVERLAP: logged and the swap
//     latched off for the session.
//   - The Guard (qualify, then arm): with LICHII_COOP_LOCAL_HOOK_AIM=on the swap starts READ-ONLY. For each of her aim
//     computes it only watches slot 0 from phase 0 to phase 1 (a "watch window"). After kQualify clean windows (nobody
//     wrote slot 0's pair inside one, i.e. the PlayerCamera's calc never ran in parallel with her aim compute) it arms
//     and writes. Any write by the game inside a window (watched, or a real one: `restore skipped`) latches the swap off
//     for the session (`hook aim: swap OFF for this session: ...`), back to RC2.3's behaviour.
//   - Not covered [labelled]: a job that only READS slot 0 at the same time (no write) cannot be seen without wrapping
//     it; the slot getter's other callers (0x82678f80, 0x82bab0f0, 0x8300c340, 0x80f42610) were not listed.
//  Seats (review blocker 2): her camera carries the steady-clock time it was set; one older than kFreshMs is `stale`
//  and never written. The frame site clears a seat whose player left (Board::Frame), so a later Link at her old Player
//  address can never take her frozen camera.
//  phase 0 of wrap 26 (the game's thread, before the aim compute): when C's holder is an extra local player's
//  Player and her camera of this frame is known, slot 0's eye and look-at are replaced by HER camera's (the one her half
//  is drawn from: her aim view while she aims, her follow camera otherwise); phase 1 (right after it) puts player 1's
//  back, unless the game wrote them meanwhile. The window is exactly that one call. Before the first write the slot's
//  pair is checked against player 1's gameplay view (the view thread's hos_coop_view): same direction within kMatchDeg
//  and a near eye, else nothing is written (`hook aim: ... not player 1's view: left alone`).
//  Player 1's own aim compute is never touched (its holder is his Link).
//
// SWITCHES (each acts only in local split with player 2 seated; a normal launch never gets here):
//   LICHII_COOP_LOCAL_HOOK_AIM   unset / on: the fix (only with wrap 26 in the exe);  probe / log: the checks and lines,
//                                nothing written;  0 / off: nothing at all, not even a read in the wrap (= RC2.1).
//   LICHII_COOP_LOCAL_HOOK_AIM_PROBE  0: no probe lines (the read-only walk of the hook tips and the slot-0 check on
//                                the frame thread). Default on.
//   LICHII_COOP_LOCAL_HOOK_AIM_MATCH  degrees, 2..45 (default 12): how close slot 0 must be to player 1's view.
//   LICHII_COOP_LOCAL_HOOK_AIM_QUALIFY  0..100000 (default 120): clean watch windows before the swap arms (0: at once).
//
// THE PROBE (read-only, every kProbeMs while player 2's Player holds a hookshot / longshot or a hook tip flies):
//   hook aim: slot 0 camera <actor> eye (..) look (..): player 1's view: yes|NO (dir off D deg, eye off E m)
//   hook aim: player 2 holds the <name>: her camera is D deg off slot 0's (wrap 26 in this exe: yes|no; swaps N,
//             skipped M, restore skipped K)
//   hook aim: tip Shootable_Hook #xxxxxx of P2 made at (..) (P2's Player 0.6 m, P1's Link 3.1 m)
//   hook aim: tip Shootable_Hook #xxxxxx of P2 flew 6.2 m: ALONG HER AIM (3 deg; slot 0 61 deg) | ALONG PLAYER 1'S
//             CAMERA (..) | NEITHER (..); model mask 0x00 (our bit off)
// The tips are her Player's own Shootable_Hook / Shootable_HookLong actors (docs/spawns.md: the tip's model is the
// whole chain). Their hide byte is only read: the arrows and seeds her Player shoots are drawn, so the tip is not assumed
// hidden; the mask in the line says it.
//
// Pure (no game, no threads): everything here is tested in tests/lichii/local_hook_aim_test.cpp with a fake memory.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CoopLocalHookAim {

inline constexpr std::uint32_t kWrapAimInfo = 68;   // Hookshot patch 0119 (v4 wrap 68)
inline constexpr std::uint64_t kFreshMs = 200;      // her camera older than this is stale: never written (blocker 2)
inline constexpr int kSpinUs = 500;                 // the longest another aim compute waits for her window to close
inline constexpr int kQualify = 120;                // clean watch windows before the swap arms (default)

namespace addr {
inline constexpr std::uint64_t kAimCompute = 0x2dcff10;    // main + this: the hookshot component's aim compute (x0 = C)
inline constexpr std::uint64_t kAimPiece = 0x18;           // C -> the piece (the hookshot / longshot actor)
inline constexpr std::uint64_t kAimOwnerHolder = 0x28;     // C -> the holder of its Player (a handle's +8)
inline constexpr std::uint64_t kAimOwnerId = 0x30;         // C -> u32 id of that handle (-1: none)
inline constexpr std::uint64_t kSlotManagerCell = 0x4c7e888;   // main + this: the cell of the camera slots' manager
inline constexpr std::uint64_t kSlotTable = 0x230;         // manager -> slot 0 (32 slots of kSlotStride)
inline constexpr std::uint64_t kSlotStride = 0x20;
inline constexpr std::uint64_t kSlotHolder = 0x8;          // a handle: holder pointer, then its u32 id
inline constexpr std::uint64_t kSlotId = 0x10;
inline constexpr std::uint64_t kHolderActor = 0x40;        // holder -> actor (CoopPuppet::addr::kHolderActor)
inline constexpr std::uint64_t kHolderId = 0x48;           // holder -> u32 id; the handle is live while they agree
inline constexpr std::uint64_t kActorState = 0x2c;         // u32; the game takes no actor in states 7..11
inline constexpr std::uint64_t kActorPosition = 0x31c;
inline constexpr std::uint64_t kActorParts = 0x270;
inline constexpr std::uint64_t kPartsAimCamera = 0x360;    // parts -> the camera part the aim reads
inline constexpr std::uint64_t kCamEye = 0xaa8;            // 3 floats
inline constexpr std::uint64_t kCamLook = 0xab4;           // 3 floats
inline constexpr std::uint64_t kPartsModel = 0x260;        // parts -> model (CoopColors::ModelOf)
inline constexpr std::uint64_t kModelMask = 0xe4;          // u8 hide byte (coop_local_saria.h hide::)
inline constexpr std::uint8_t kOurs = 0x80;
}  // namespace addr

inline constexpr std::uint64_t kProbeMs = 100;
inline constexpr std::uint64_t kSayMs = 2000;      // slot / holds lines at most this often (and on a change)
inline constexpr float kNearEye = 3.0f;            // the slot's eye and player 1's view eye: at most this far apart
inline constexpr float kNear = 2.5f;               // a tip made this near a Player is that Player's
inline constexpr float kTie = 0.3f;
inline constexpr float kFlewM = 1.0f;              // a tip that went this far flew
inline constexpr float kAlongDeg = 15.0f;          // a flight this close to a direction went "along" it
inline constexpr int kGoneMisses = 3;
inline constexpr std::size_t kMostTips = 8;
inline constexpr int kMostLines = 300;

using V3 = std::array<float, 3>;
using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;
using WriteFn = std::function<bool(std::uint64_t, const void*, std::size_t)>;

// --- Switches -------------------------------------------------------------------------------------------------------

struct Switches {
    enum class Mode : std::uint8_t { off, probe, on };
    Mode mode = Mode::on;
    bool probe_lines = true;
    float match_deg = 12.0f;
    int qualify = kQualify;
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) { return std::getenv(n); }) {
        Switches s;
        const auto val = [&](const char* n) -> std::string_view {
            const char* v = get(n);
            return v == nullptr ? std::string_view() : std::string_view(v);
        };
        const std::string_view m = val("LICHII_COOP_LOCAL_HOOK_AIM");
        if (m == "0" || m == "off" || m == "OFF" || m == "false") s.mode = Mode::off;
        else if (m == "probe" || m == "log") s.mode = Mode::probe;
        const std::string_view p = val("LICHII_COOP_LOCAL_HOOK_AIM_PROBE");
        if (p == "0" || p == "off" || p == "false") s.probe_lines = false;
        if (s.mode == Mode::off) s.probe_lines = false;   // (off: RC2.1 exactly, not even the probe's reads)
        const std::string match(val("LICHII_COOP_LOCAL_HOOK_AIM_MATCH"));
        if (!match.empty()) {
            char* end = nullptr;
            const double d = std::strtod(match.c_str(), &end);
            if (end != match.c_str() && *end == '\0' && std::isfinite(d)) s.match_deg = static_cast<float>(std::clamp(d, 2.0, 45.0));
        }
        const std::string q(val("LICHII_COOP_LOCAL_HOOK_AIM_QUALIFY"));
        if (!q.empty()) {
            char* end = nullptr;
            const long n = std::strtol(q.c_str(), &end, 10);
            if (end != q.c_str() && *end == '\0') s.qualify = static_cast<int>(std::clamp(n, 0L, 100000L));
        }
        return s;
    }
    bool Reads() const { return mode != Mode::off; }
    bool Writes() const { return mode == Mode::on; }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}
inline const char* Text(Switches::Mode m) { return m == Switches::Mode::off ? "off" : m == Switches::Mode::probe ? "probe" : "on"; }

// --- Small maths ----------------------------------------------------------------------------------------------------

inline bool Finite(const V3& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }
inline V3 Sub(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline float Len(const V3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
inline float Dist(const V3& a, const V3& b) { return Len(Sub(a, b)); }
// The unit direction from `from` to `to`; none when they (nearly) agree or a value is not a number.
inline std::optional<V3> Dir(const V3& from, const V3& to) {
    const V3 d = Sub(to, from);
    const float l = Len(d);
    if (!Finite(d) || !(l > 1e-4f)) return std::nullopt;
    return V3{d[0] / l, d[1] / l, d[2] / l};
}
// The angle between two directions in degrees (180 when one is missing).
inline float AngleDeg(const std::optional<V3>& a, const std::optional<V3>& b) {
    if (!a || !b) return 180.0f;
    const float c = std::clamp((*a)[0] * (*b)[0] + (*a)[1] * (*b)[1] + (*a)[2] * (*b)[2], -1.0f, 1.0f);
    return static_cast<float>(std::acos(c) * 180.0 / 3.14159265358979323846);
}

inline std::string Fixed(double v, int places = 2) {
    char b[48];
    std::snprintf(b, sizeof b, "%.*f", places, v);
    return b;
}
inline std::string VText(const V3& v) { return "(" + Fixed(v[0]) + ", " + Fixed(v[1]) + ", " + Fixed(v[2]) + ")"; }
inline std::string Hex(std::uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%llx", static_cast<unsigned long long>(v));
    return b;
}
inline std::string Tag(std::uint64_t actor) {
    char b[24];
    std::snprintf(b, sizeof b, "#%06llx", static_cast<unsigned long long>(actor & 0xffffffULL));
    return b;
}

// --- The game's memory, as the aim compute reads it -----------------------------------------------------------------

template <typename T>
bool ReadAt(const ReadFn& read, std::uint64_t address, T& out) {
    return address != 0 && read(address, &out, sizeof(T));
}

// A handle {holder at +h, u32 id at +i}: its actor, as the game's resolve takes it (the holder's id agrees and the
// actor is not in states 7..11); 0 when not live.
inline std::uint64_t HandleActor(const ReadFn& read, std::uint64_t holder_at, std::uint64_t id_at) {
    std::uint64_t holder = 0, actor = 0;
    std::uint32_t id = 0xffffffffu, holder_id = 0, state = 0;
    if (!ReadAt(read, id_at, id) || id == 0xffffffffu || !ReadAt(read, holder_at, holder) || holder == 0 ||
        !ReadAt(read, holder + addr::kHolderId, holder_id) || holder_id != id || !ReadAt(read, holder + addr::kHolderActor, actor) ||
        actor == 0 || !ReadAt(read, actor + addr::kActorState, state) || (state >= 7 && state <= 11)) {
        return 0;
    }
    return actor;
}

// The camera the aim compute reads (slot 0): where its eye and look-at live, and what they hold now.
struct SlotCam {
    std::uint64_t actor = 0;   // the slot's actor
    std::uint64_t part = 0;    // its parts+0x360: eye at part+kCamEye, look-at at part+kCamLook
    V3 eye{}, look{};
    bool ok = false;           // read, finite, and the look-at is off the eye
    std::optional<V3> Forward() const { return ok ? Dir(eye, look) : std::nullopt; }
};
inline SlotCam ReadSlotCam(const ReadFn& read, std::uint64_t main_base, int slot = 0) {
    SlotCam c;
    std::uint64_t cell = 0, manager = 0, parts = 0;
    if (main_base == 0 || slot < 0 || slot >= 32 || !ReadAt(read, main_base + addr::kSlotManagerCell, cell) || cell == 0 ||
        !ReadAt(read, cell, manager) || manager == 0) {
        return c;
    }
    const std::uint64_t entry = manager + addr::kSlotTable + addr::kSlotStride * static_cast<std::uint64_t>(slot);
    c.actor = HandleActor(read, entry + addr::kSlotHolder, entry + addr::kSlotId);
    if (c.actor == 0 || !ReadAt(read, c.actor + addr::kActorParts, parts) || parts == 0 ||
        !ReadAt(read, parts + addr::kPartsAimCamera, c.part) || c.part == 0) {
        c.part = 0;
        return c;
    }
    c.ok = ReadAt(read, c.part + addr::kCamEye, c.eye) && ReadAt(read, c.part + addr::kCamLook, c.look) && Finite(c.eye) &&
           Finite(c.look) && Dist(c.eye, c.look) > 1e-3f;
    return c;
}

// The aim compute's x0 (the hookshot component C): its piece and the Player holding it (0 when not live).
struct AimOwner {
    std::uint64_t piece = 0, player = 0;
};
inline AimOwner ReadAimOwner(const ReadFn& read, std::uint64_t component) {
    AimOwner o;
    if (component == 0) return o;
    ReadAt(read, component + addr::kAimPiece, o.piece);
    o.player = HandleActor(read, component + addr::kAimOwnerHolder, component + addr::kAimOwnerId);
    return o;
}

// --- Is slot 0 player 1's view? -------------------------------------------------------------------------------------

struct Look {
    V3 eye{}, target{};
    bool valid = false;
    std::uint64_t at_ms = 0;   // steady-clock ms when it was set (Board::SetHer); stale after kFreshMs
    std::optional<V3> Forward() const { return valid ? Dir(eye, target) : std::nullopt; }
    bool Fresh(std::uint64_t now_ms) const { return valid && now_ms >= at_ms && now_ms - at_ms <= kFreshMs; }
};
inline std::uint64_t NowMs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

struct Match {
    bool yes = false;
    float dir_deg = 180.0f;   // slot 0's direction against player 1's view
    float eye_m = -1.0f;      // their eyes apart (-1: not read)
};
inline Match SlotMatchesView(const SlotCam& slot, const Look& p1_view, float match_deg) {
    Match m;
    if (!slot.ok || !p1_view.valid) return m;
    m.dir_deg = AngleDeg(slot.Forward(), p1_view.Forward());
    m.eye_m = Dist(slot.eye, p1_view.eye);
    m.yes = m.dir_deg <= match_deg && m.eye_m <= kNearEye;
    return m;
}

// --- The window: her camera in slot 0 for one aim compute of hers ---------------------------------------------------

// What the wrap decided this call (for the counters and the lines).
enum class Act : std::uint8_t { none, not_hers, no_look, stale, no_slot, not_p1_view, probe_only, watching, busy, swapped };
inline const char* Text(Act a) {
    switch (a) {
    case Act::none: return "none";
    case Act::not_hers: return "not an extra player's piece";
    case Act::no_look: return "her camera not known this frame";
    case Act::stale: return "her camera is stale (not set for 200 ms): left alone";
    case Act::no_slot: return "slot 0 not read";
    case Act::not_p1_view: return "slot 0 is not player 1's view: left alone";
    case Act::probe_only: return "probe only (LICHII_COOP_LOCAL_HOOK_AIM=probe): watching slot 0, nothing written";
    case Act::watching: return "qualifying: watching slot 0 through her aim compute, nothing written yet";
    case Act::busy: return "another aim compute still running: left alone this call";
    case Act::swapped: return "her camera in slot 0 for her aim";
    }
    return "";
}

// How a window ended (phase 1).
enum class Closed : std::uint8_t { nothing, watch_clean, watch_written, restored, restore_skipped };

struct Counters {
    std::uint64_t calls = 0, swapped = 0, skipped = 0, restored = 0, restore_skipped = 0;
    std::uint64_t watched = 0, watch_clean = 0, watch_written = 0;   // watch windows (read-only) and how they ended
    std::uint64_t waits = 0, overlaps = 0, busy = 0;   // another aim compute met her window: waited / timed out; hers met another
};

// Which seat holds this aim compute's piece: her camera (nullopt + why when not one to act on). `seats`: the extra local
// players' Players with their camera (index = player 1..3 minus 1).
template <std::size_t N>
inline std::optional<Look> PickHer(const ReadFn& read, std::uint64_t component, const std::array<std::pair<std::uint64_t, Look>, N>& seats,
                                   std::uint64_t now_ms, AimOwner& owner, Act& why) {
    owner = ReadAimOwner(read, component);
    const Look* her = nullptr;
    for (const auto& [actor, look] : seats)
        if (actor != 0 && actor == owner.player) her = &look;
    if (her == nullptr) return why = Act::not_hers, std::nullopt;
    if (!her->valid || !her->Forward()) return why = Act::no_look, std::nullopt;
    if (!her->Fresh(now_ms)) return why = Act::stale, std::nullopt;
    return *her;
}

// One thread's open window (phase 0 -> phase 1 of one call of hers). `write_ok`: the swap is armed (else it only
// watches slot 0). Restores only what it wrote, and only if the game did not write the pair meanwhile.
class Window {
public:
    Act Open(const Switches& sw, const ReadFn& read, const WriteFn& write, std::uint64_t main_base, const Look& her,
             const AimOwner& owner, const Look& p1_view, bool write_ok, Counters& n) {
        last_owner_ = owner;
        const SlotCam slot = ReadSlotCam(read, main_base);
        if (!slot.ok) return Skip(n, Act::no_slot);
        last_match_ = SlotMatchesView(slot, p1_view, sw.match_deg);
        if (!last_match_.yes) return Skip(n, Act::not_p1_view);
        saved_eye_ = slot.eye, saved_look_ = slot.look;
        if (!write_ok || !sw.Writes()) {   // (a watch window: slot 0's pair now, compared at phase 1)
            part_ = slot.part, watch_ = true;
            wrote_eye_ = slot.eye, wrote_look_ = slot.look;
            ++n.watched;
            return sw.Writes() ? Act::watching : Act::probe_only;
        }
        wrote_eye_ = her.eye, wrote_look_ = her.target;
        if (!write(slot.part + addr::kCamEye, wrote_eye_.data(), sizeof wrote_eye_)) return Skip(n, Act::no_slot);
        if (!write(slot.part + addr::kCamLook, wrote_look_.data(), sizeof wrote_look_)) {
            write(slot.part + addr::kCamEye, saved_eye_.data(), sizeof saved_eye_);
            return Skip(n, Act::no_slot);
        }
        part_ = slot.part, watch_ = false;
        ++n.swapped;
        return Act::swapped;
    }
    // Phase 1 (and any phase 0 that finds a window still open).
    Closed Close(const ReadFn& read, const WriteFn& write, Counters& n) {
        if (part_ == 0) return Closed::nothing;
        const std::uint64_t part = std::exchange(part_, 0);
        V3 eye{}, look{};
        const bool same = ReadAt(read, part + addr::kCamEye, eye) && ReadAt(read, part + addr::kCamLook, look) &&
                          std::memcmp(eye.data(), wrote_eye_.data(), sizeof eye) == 0 &&
                          std::memcmp(look.data(), wrote_look_.data(), sizeof look) == 0;
        if (watch_) {
            ++(same ? n.watch_clean : n.watch_written);
            return same ? Closed::watch_clean : Closed::watch_written;
        }
        if (!same) {
            ++n.restore_skipped;   // (the game wrote the pair inside the call: its own value stays)
            return Closed::restore_skipped;
        }
        write(part + addr::kCamEye, saved_eye_.data(), sizeof saved_eye_);
        write(part + addr::kCamLook, saved_look_.data(), sizeof saved_look_);
        ++n.restored;
        return Closed::restored;
    }
    bool Open() const { return part_ != 0; }
    const Match& LastMatch() const { return last_match_; }
    const AimOwner& LastOwner() const { return last_owner_; }
    static Act Skip(Counters& n, Act a) {
        ++n.skipped;
        return a;
    }

private:
    std::uint64_t part_ = 0;
    bool watch_ = false;
    V3 saved_eye_{}, saved_look_{}, wrote_eye_{}, wrote_look_{};
    Match last_match_;
    AimOwner last_owner_;
};

// --- Blocker 1: the Gate (no aim compute runs while her camera is in slot 0) ----------------------------------------

// state 0: free; > 0: that many other aim computes running; -1: her window open (held alone).
class Gate {
public:
    // Her window: waits at most spin_us for the others to end, then holds the gate alone. false: not taken (busy).
    bool OpenHers(int spin_us) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(spin_us);
        for (;;) {
            int free = 0;
            if (state_.compare_exchange_weak(free, -1, std::memory_order_acq_rel, std::memory_order_relaxed)) return true;
            if (spin_us <= 0 || std::chrono::steady_clock::now() >= until) return false;
            std::this_thread::yield();
        }
    }
    void CloseHers() {
        int held = -1;
        state_.compare_exchange_strong(held, 0, std::memory_order_acq_rel, std::memory_order_relaxed);
    }
    // Any other aim compute: counts itself in, waiting at most spin_us while her window is open. `waited`: her window
    // was open when it came. false: it timed out and was NOT counted in (the caller must not Leave).
    bool EnterOther(int spin_us, bool& waited) {
        waited = false;
        const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(spin_us);
        for (;;) {
            int s = state_.load(std::memory_order_acquire);
            if (s >= 0) {
                if (state_.compare_exchange_weak(s, s + 1, std::memory_order_acq_rel, std::memory_order_relaxed)) return true;
                continue;
            }
            waited = true;
            if (spin_us <= 0 || std::chrono::steady_clock::now() >= until) return false;
            std::this_thread::yield();
        }
    }
    void LeaveOther() {
        int s = state_.load(std::memory_order_acquire);
        while (s > 0 && !state_.compare_exchange_weak(s, s - 1, std::memory_order_acq_rel, std::memory_order_relaxed)) {
        }
    }
    int State() const { return state_.load(std::memory_order_acquire); }

private:
    std::atomic<int> state_{0};
};

// --- Blocker 1: the Guard (watch first, arm after clean windows, latch off on any write seen) -----------------------

class Guard {
public:
    explicit Guard(int qualify = kQualify) : qualify_(qualify < 0 ? 0 : static_cast<std::uint64_t>(qualify)) {}
    bool Armed() const { return !latched_.load(std::memory_order_acquire) && clean_.load(std::memory_order_acquire) >= qualify_; }
    bool Latched() const { return latched_.load(std::memory_order_acquire); }
    // A clean watch window; true when this one armed the swap.
    bool Clean() { return clean_.fetch_add(1, std::memory_order_acq_rel) + 1 == qualify_ && !Latched(); }
    // true the first time (the caller logs why).
    bool Latch() { return !latched_.exchange(true, std::memory_order_acq_rel); }
    std::uint64_t CleanWindows() const { return clean_.load(std::memory_order_acquire); }
    std::uint64_t Qualify() const { return qualify_; }

private:
    std::uint64_t qualify_;
    std::atomic<std::uint64_t> clean_{0};
    std::atomic<bool> latched_{false};
};

// --- One thread's part in wrap 26: PickHer, the Gate, the Window and the Guard together -----------------------------

struct Shared {
    Gate gate;
    Guard guard;
    explicit Shared(int qualify = kQualify) : guard(qualify) {}
};
using Seats = std::array<std::pair<std::uint64_t, Look>, 3>;

// What one phase did, for the lines.
struct Event {
    Act act = Act::none;
    Closed closed = Closed::nothing;
    bool armed_now = false;       // this window armed the swap
    bool latched_now = false;     // this call latched it off (why: latch_why)
    const char* latch_why = "";
    bool waited = false;          // another aim compute met her window open
    bool overlap = false;         // ... and timed out while the swap was armed
};

class Caller {   // (thread_local in the game: one per game thread that runs the aim compute)
public:
    enum class Role : std::uint8_t { none, hers, other };
    Event Phase0(const Switches& sw, const ReadFn& read, const WriteFn& write, std::uint64_t main_base, std::uint64_t component,
                 const Seats& seats, const Look& p1_view, std::uint64_t now_ms, Shared& sh, Counters& n, int spin_us = kSpinUs) {
        Event e;
        if (role_ != Role::none) e = Phase1(read, write, sh, n);   // (a phase 1 that never came: close first)
        e.act = Act::none;
        ++n.calls;
        if (!sw.Reads()) return e;
        AimOwner owner;
        Act why = Act::none;
        const std::optional<Look> her = PickHer(read, component, seats, now_ms, owner, why);
        const bool armed = sw.Writes() && sh.guard.Armed();
        if (!her) {
            e.act = why;
            if (why != Act::not_hers) {
                Window::Skip(n, why);
                return e;
            }
            // Not hers (Link's): never inside her window. Waits only while the swap is armed (else it only counts).
            bool waited = false;
            if (sh.gate.EnterOther(armed ? spin_us : 0, waited)) role_ = Role::other;
            else if (armed) {
                ++n.overlaps, e.overlap = true;
                if (sh.guard.Latch())
                    e.latched_now = true, e.latch_why = "another aim compute could not wait for her window to close (overlap)";
            }
            if (waited) ++n.waits, e.waited = true;
            return e;
        }
        if (!sh.gate.OpenHers(armed ? spin_us : 0)) {
            ++n.busy;
            e.act = Window::Skip(n, Act::busy);
            return e;
        }
        role_ = Role::hers;
        e.act = win_.Open(sw, read, write, main_base, *her, owner, p1_view, armed, n);
        if (!win_.Open()) {
            sh.gate.CloseHers();
            role_ = Role::none;
        }
        return e;
    }
    Event Phase1(const ReadFn& read, const WriteFn& write, Shared& sh, Counters& n) {
        Event e;
        const Role r = std::exchange(role_, Role::none);
        if (r == Role::other) sh.gate.LeaveOther();
        if (r != Role::hers) return e;
        e.closed = win_.Close(read, write, n);
        sh.gate.CloseHers();
        if (e.closed == Closed::watch_clean) e.armed_now = sh.guard.Clean();
        else if ((e.closed == Closed::watch_written || e.closed == Closed::restore_skipped) && sh.guard.Latch()) {
            e.latched_now = true;
            e.latch_why = e.closed == Closed::watch_written
                              ? "the game wrote slot 0's camera during her aim compute (its camera calc runs in parallel)"
                              : "the game wrote slot 0's camera inside her window (restore skipped)";
        }
        return e;
    }
    Role Holds() const { return role_; }
    const Window& Win() const { return win_; }

private:
    Role role_ = Role::none;
    Window win_;
};

// --- The probe: where did each hook tip fly? ------------------------------------------------------------------------

enum class Along : std::uint8_t { hers, p1, neither };
inline Along Judge(float to_her_deg, float to_p1_deg) {
    if (to_her_deg <= kAlongDeg && to_her_deg <= to_p1_deg) return Along::hers;
    if (to_p1_deg <= kAlongDeg && to_p1_deg < to_her_deg) return Along::p1;
    return Along::neither;
}
inline const char* Text(Along a) {
    return a == Along::hers ? "ALONG HER AIM" : a == Along::p1 ? "ALONG PLAYER 1'S CAMERA" : "NEITHER";
}

// Who made a tip at `at`: 1 or 2 (the nearer within kNear), 0 unclear.
inline int Owner(const V3& at, const std::optional<V3>& p1, const std::optional<V3>& p2, float* d1, float* d2) {
    const float a = p1 ? Dist(at, *p1) : -1.0f, b = p2 ? Dist(at, *p2) : -1.0f;
    *d1 = a, *d2 = b;
    const bool n1 = a >= 0.0f && a <= kNear, n2 = b >= 0.0f && b <= kNear;
    if (n1 && n2) return std::fabs(a - b) < kTie ? 0 : (a < b ? 1 : 2);
    return n1 ? 1 : n2 ? 2 : 0;
}

struct TipSeen {
    std::uint64_t actor = 0;
    std::string name;   // Shootable_Hook / Shootable_HookLong
    V3 at{};
    std::optional<std::uint8_t> mask;   // its model's hide byte (nullopt: not read)
};

struct Sample {
    std::optional<V3> p1, p2;               // player 1's Link, player 2's Player (feet)
    std::optional<V3> her_dir, slot_dir;    // her camera's forward, slot 0's forward (this sample)
    std::vector<TipSeen> tips;
};

class TipTracker {
public:
    std::vector<std::string> Step(std::uint64_t now_ms, const Sample& s) {
        std::vector<std::string> out;
        for (Track& t : tracks_) t.seen = false;
        for (const TipSeen& tip : s.tips) {
            if (!Finite(tip.at)) continue;
            auto it = std::find_if(tracks_.begin(), tracks_.end(), [&](const Track& t) { return t.actor == tip.actor; });
            if (it == tracks_.end()) {
                if (tracks_.size() >= kMostTips) continue;
                Track t;
                t.actor = tip.actor, t.name = tip.name, t.born = tip.at, t.born_ms = now_ms;
                float d1 = -1.0f, d2 = -1.0f;
                t.owner = Owner(tip.at, s.p1, s.p2, &d1, &d2);
                t.her_dir = s.her_dir, t.slot_dir = s.slot_dir, t.mask = tip.mask, t.seen = true;
                tracks_.push_back(t);
                Say(out, "tip " + t.name + " " + Tag(t.actor) + " of " + OwnerText(t.owner) + " made at " + VText(tip.at) +
                             " (P2's Player " + (d2 >= 0.0f ? Fixed(d2) + " m" : std::string("not read")) + ", P1's Link " +
                             (d1 >= 0.0f ? Fixed(d1) + " m" : std::string("not read")) + ")");
                continue;
            }
            Track& t = *it;
            t.seen = true, t.misses = 0;
            if (tip.mask) t.mask = tip.mask;
            const float d = Dist(t.born, tip.at);
            if (d > t.most) t.most = d, t.far = tip.at;
        }
        for (auto it = tracks_.begin(); it != tracks_.end();) {
            if (it->seen || ++it->misses < kGoneMisses) {
                ++it;
                continue;
            }
            Verdict(*it, now_ms, out);
            it = tracks_.erase(it);
        }
        return out;
    }
    std::size_t Tracks() const { return tracks_.size(); }
    void Forget() { tracks_.clear(); }

private:
    struct Track {
        std::uint64_t actor = 0;
        std::string name;
        V3 born{}, far{};
        float most = 0.0f;
        std::uint64_t born_ms = 0;
        int owner = 0, misses = 0;
        bool seen = false;
        std::optional<V3> her_dir, slot_dir;
        std::optional<std::uint8_t> mask;
    };
    static std::string OwnerText(int o) { return o == 1 ? "P1" : o == 2 ? "P2" : "nobody"; }
    void Say(std::vector<std::string>& out, const std::string& line) {
        if (lines_ >= kMostLines) return;
        ++lines_;
        out.push_back(line);
    }
    void Verdict(const Track& t, std::uint64_t now_ms, std::vector<std::string>& out) {
        std::string mask = "model mask not read";
        if (t.mask) {
            char b[64];
            std::snprintf(b, sizeof b, "model mask 0x%02x (our bit %s)", static_cast<unsigned>(*t.mask),
                          (*t.mask & addr::kOurs) != 0 ? "ON: hidden by us" : "off");
            mask = b;
        }
        if (t.most < kFlewM) {
            Say(out, "tip " + t.name + " " + Tag(t.actor) + " of " + OwnerText(t.owner) + " gone after " +
                         std::to_string(now_ms - t.born_ms) + " ms: went only " + Fixed(t.most) + " m; " + mask);
            return;
        }
        const auto flight = Dir(t.born, t.far);
        const float to_her = AngleDeg(flight, t.her_dir), to_p1 = AngleDeg(flight, t.slot_dir);
        Say(out, "tip " + t.name + " " + Tag(t.actor) + " of " + OwnerText(t.owner) + " flew " + Fixed(t.most) + " m in " +
                     std::to_string(now_ms - t.born_ms) + " ms: " + Text(Judge(to_her, to_p1)) + " (her camera " +
                     Fixed(to_her, 0) + " deg, slot 0 / player 1's camera " + Fixed(to_p1, 0) + " deg); " + mask);
    }
    std::vector<Track> tracks_;
    int lines_ = 0;
};

inline bool IsTipName(std::string_view n) { return n == "Shootable_Hook" || n == "Shootable_HookLong"; }

}  // namespace CoopLocalHookAim
