// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, the native route's driver (Coop/plans/split-architecture/03-plan-final.md sections 4, 7.2, 12, 13).
// Credit: ChaoticSPARTAN1.
//
// Player 2's world layer on scene renderer slot 1, shown and hidden by the plan. The layer itself is made and
// attached by the research code (CoopLocalLayer::Second, coop_local_layer.h); this file adds what the research
// rounds lacked:
// 1. a capability PROBE taken for the CURRENT renderer before every show, from the host's site counters and the
//    engine's own counts;
// 2. a WATCHDOG that demotes to alternate frames when the second view does not arrive;
// 3. the STAGE file the launcher reads, so a crash cannot loop;
// 4. layer 1's field of view, near and far.
//
// All game memory access goes through `Mem`, so the logic is tested on a fake (tests/lichii/local_native_test.cpp).
// CALC thread only, except Capable() / Demoted() / Reason().
#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "coop_local_layout.h"
#include "coop_local_viewmgr.h"
#include "hos_coop_split_facts.h"

#ifndef _WIN32
#include <unistd.h>
#endif

namespace CoopLocalNative {

// Guest offsets. [proven: 01-research.md 1.2, 3.2; evidence/slot_primary_bit.md]
inline constexpr std::uint64_t kSlotCount = 304;           // u32 at renderer+304: scene renderer slots
inline constexpr std::uint64_t kSlotArray = 312;           // pointer; slots of kSlotSize bytes
inline constexpr std::uint64_t kSlotSize = 0x5548;
inline constexpr std::uint64_t kSlotFlags = 0x54dc;        // u16: bit 0 shown, bit 2 primary of the frame, 0x600
inline constexpr std::uint64_t kSlotCamera = 1520;         // pointer: the slot's camera object
inline constexpr std::uint64_t kCameraPrimaryByte = 2281;  // u8, bit 0: set for the creation data's per-view objects
inline constexpr std::uint64_t kCameraOrder = 148;         // u32: the frame function's tie-break
inline constexpr std::uint64_t kViewPoolCapacity = 0x3278; // u32 at renderer+0x3278: view pool entries
inline constexpr std::uint64_t kViewsThisFrame = 0x3208;   // u32: views the frame function took
inline constexpr std::uint64_t kLayerShown = 0x88;         // u8, bit 0 (coop_local_layer.h)
inline constexpr std::uint64_t kLayerB91 = 0x91;           // u8      (coop_local_layer.h)
inline constexpr std::uint64_t kLayerRenderer = 0x888, kLayerSlot = 0x8e8;   // (coop_local_layer.h)
inline constexpr std::uint64_t kLayerRect = 0x30;          // f32 min x, min y, max x, max y (coop_local_view.h)
inline constexpr std::uint64_t kLayerWholeRect = 0x58;     // f32 x 4: the whole picture in the layer's pixels
                                                           // (as CoopLocalLayer::Second::Follow reads it)
inline constexpr std::uint64_t kLayerProjection = 0x80;    // pointer (coop_local_view.h)
// The projection object. All offsets are PROVEN stores of the gameplay view build (image main+0x4c52d4..0x4c533c):
// camera+0x134 -> +0x98, camera+0x138 -> +0x9c, camera+0x13c -> +0xa0, three floats -> +0xa4 / +0xa8 / +0xac,
// camera+0x140 -> +0xb0, then the dirty byte +8. That +0x98 is "near" and +0x9c "far" is INFERRED from sead's
// field order; the copy below does not depend on which is which (both are copied).
// That build runs for the gameplay camera and layer 0's projection ONLY: layer 1's projection is never written by
// the game, and layer 0's ratio, near, far and angle are overwritten at every build.
inline constexpr std::uint64_t kProjNear = 0x98, kProjFar = 0x9c, kProjAngle = 0xa0;
inline constexpr std::uint64_t kProjTrig = 0xa4;           // sin, cos, tan of half the angle: 3 floats
inline constexpr std::uint64_t kProjAspect = 0xb0;
inline constexpr std::uint64_t kProjDirty = 0x8;           // u8

// Layer 1's field of view (plan 7.2). Pure.
// near and far belong to the SCENE: copied live from layer 0's projection every calc frame.
// The angle belongs to the PLAYER: view 1 must not zoom when player 1 Z-targets or aims. Order of sources:
//   1. player 2's own value when it has one (Pose::fov_y != 0: its own aim zoom, a later feature);
//   2. else the LATCHED angle: layer 0's angle as last seen while player 1 was in ordinary play. The latch is taken
//      again after every scene load;
//   3. before any latch exists: layer 0's live angle (the first frames of a session).
struct FovLatch {
    float angle = 0.0f;             // 0: none yet
    bool have = false;
    // `ordinary`: player 1 is in ordinary play this frame. Returns the angle view 1 uses this frame.
    float Step(float layer0_angle, bool ordinary, float p2_own /* 0: none */) {
        if (ordinary && layer0_angle > 0.0f) angle = layer0_angle, have = true;
        if (p2_own > 0.0f) return p2_own;
        return have ? angle : layer0_angle;
    }
    void SceneChanged() { have = false; }
};
// The three floats beside the angle: sin, cos, tan of half of it. Computed, never copied, so they agree with it.
inline void TrigOf(float angle, float out[3]) {
    const float half = angle * 0.5f;
    out[0] = std::sin(half), out[1] = std::cos(half), out[2] = std::tan(half);
}

// Switches (the contract's section 8; read once).
//   LICHII_COOP_LOCAL_NATIVE_ARM=0    never show slot 1 (also set by the launcher after a native strike)
//   LICHII_COOP_LOCAL_NATIVE_PROJ=0   layer 1's projection gets its ratio only, as before this file (default 1: near
//                                     and far copied, the angle written), so one launch can show the difference
//   LICHII_COOP_LOCAL_NATIVE_FOV=latch|live   the angle's source (default latch; live = player 1's, to compare)
//   LICHII_COOP_LOCAL_NATIVE_DIAG=1   Diag() lines in the log once a second
struct Switches {
    bool armed = true, proj = true, fov_live = false, diag = false;
    bool write_layer0 = true;       // layer 0's rect is this driver's (false while CoopLocalView::Views writes it)
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return static_cast<const char*>(std::getenv(n));
    }) {
        const auto is = [&](const char* n, const char* w) {
            const char* v = get(n);
            return v != nullptr && std::string_view(v) == w;
        };
        Switches s;
        s.armed = !is("LICHII_COOP_LOCAL_NATIVE_ARM", "0");
        s.proj = !is("LICHII_COOP_LOCAL_NATIVE_PROJ", "0");
        s.fov_live = is("LICHII_COOP_LOCAL_NATIVE_FOV", "live");
        s.diag = is("LICHII_COOP_LOCAL_NATIVE_DIAG", "1");
        return s;
    }
};

struct Mem {
    std::function<std::optional<std::uint32_t>(std::uint64_t)> r32;
    std::function<std::optional<std::uint64_t>(std::uint64_t)> r64;
    std::function<std::optional<std::uint16_t>(std::uint64_t)> r16;
    std::function<std::optional<std::uint8_t>(std::uint64_t)> r8;
    std::function<bool(std::uint64_t, std::uint8_t)> w8;
    std::function<bool(std::uint64_t, float)> wf32;
    std::function<std::optional<float>(std::uint64_t)> rf32;
};

// Why native cannot be used (for the log and the Local co-op page's greyed row).
enum class Why : std::uint8_t {
    ok,
    off_switch,        // LICHII_COOP_LOCAL_NATIVE_ARM=0
    no_boot_flag,      // HOS_COOP_SPLIT_VIEWS unset in this launch (also dropped by the launcher after a flag strike)
    no_facts,          // the host has no hos_coop_split_facts export (another game program)
    site_slots,        // the slot-count site did not run and raise
    site_pool,         // pool mode and the pool site did not run and raise
    site_records,      // the record site did not run and raise: objects have one per-view record
    slots,             // renderer+304 < 2
    view_pool,         // renderer+0x3278 < 2
    other_renderer,    // the renderer is not one the facts list as raised, or layer 1 sits in another one
    no_layer,          // the second layer is not made or not attached to slot 1, or a write failed
    strike,            // the launcher's state file says the last start with native shown did not end cleanly
    demoted            // the watchdog demoted it this start
};
inline const char* Text(Why w) {
    switch (w) {
    case Why::ok: return "possible";
    case Why::off_switch: return "switched off for this start";
    case Why::no_boot_flag: return "the game was started without it";
    case Why::no_facts: return "this build of the game cannot do it";
    case Why::site_slots: return "the game did not make a second view slot";
    case Why::site_pool: return "the game did not make room for a second view";
    case Why::site_records: return "the game's objects have no second view record";
    case Why::slots: return "the scene has one view slot";
    case Why::view_pool: return "the scene has room for one view";
    case Why::other_renderer: return "the scene was not prepared for two views";
    case Why::no_layer: return "player 2's view could not be set up";
    case Why::strike: return "the last start with it did not end cleanly";
    case Why::demoted: return "the second view did not arrive";
    }
    return "?";
}

struct Probe {
    Why why = Why::no_boot_flag;
    std::uint64_t renderer = 0;     // the renderer this probe is for
    std::uint32_t slots = 0, pool = 0;
    bool ok() const { return why == Why::ok; }
};

// Reads the host's site counters and the engine's own counts.
// Pre: renderer = layer 0's scene renderer ([layer0 + kLayerRenderer]) read THIS frame.
// Post: ok() only if ALL hold: armed; no strike; facts answered; boot flag set; the slot-count site ran and raised
// (ENTRY in entry mode; SLOTS and POOL in pool mode); the record site ran and raised; renderer is in
// facts.renderer[]; slots >= 2; pool >= 2. A failed read = not ok. There is no "skip the record check" path.
inline Probe TakeProbe(const Mem& mem, std::uint64_t renderer, const HosCoopSplitFacts* facts, bool armed_switch,
                       bool launcher_strike) {
    Probe p;
    p.renderer = renderer;
    const auto fail = [&p](Why w) { p.why = w; return p; };
    if (!armed_switch) return fail(Why::off_switch);
    if (launcher_strike) return fail(Why::strike);
    if (facts == nullptr || facts->size < sizeof(HosCoopSplitFacts)) return fail(Why::no_facts);
    if (facts->views < 2) return fail(Why::no_boot_flag);
    if (facts->site_mode == 0) {
        if (facts->runs[HOS_COOP_SPLIT_SITE_ENTRY] == 0) return fail(Why::site_slots);
    } else {
        if (facts->runs[HOS_COOP_SPLIT_SITE_SLOTS] == 0) return fail(Why::site_slots);
        if (facts->runs[HOS_COOP_SPLIT_SITE_POOL] == 0) return fail(Why::site_pool);
    }
    if (facts->runs[HOS_COOP_SPLIT_SITE_RECORDS] == 0) return fail(Why::site_records);
    bool listed = false;
    const std::uint32_t most = facts->raised_renderers < 4 ? facts->raised_renderers : 4;
    for (std::uint32_t i = 0; i < most; i++) listed = listed || (renderer != 0 && facts->renderer[i] == renderer);
    if (!listed) return fail(Why::other_renderer);
    const auto slots = mem.r32 ? mem.r32(renderer + kSlotCount) : std::nullopt;
    if (!slots) return fail(Why::slots);
    p.slots = *slots;
    if (p.slots < 2) return fail(Why::slots);
    const auto pool = mem.r32 ? mem.r32(renderer + kViewPoolCapacity) : std::nullopt;
    if (!pool) return fail(Why::view_pool);
    p.pool = *pool;
    if (p.pool < 2) return fail(Why::view_pool);
    p.why = Why::ok;
    return p;
}

// ---- the stage file -----------------------------------------------------------------------------------------------
// One small text file of `key=value` lines that the launcher reads before the next start
// (Coop/plans/split-architecture/stubs/launcher/split-launcher-additions.sh part B). The module only raises the
// stage and writes clean=1; the launcher counts strikes from it and from the game's exit status.

// `text` with `key` set to `value` (the key's line replaced, or a new last line).
inline std::string SetKey(const std::string& text, std::string_view key, std::string_view value) {
    std::string out;
    bool done = false;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string_view line(text.data() + at, end - at);
        at = end + 1;
        if (line.size() > key.size() && line.substr(0, key.size()) == key && line[key.size()] == '=') {
            if (!done) out.append(key).append("=").append(value).append("\n");
            done = true;
        } else if (!line.empty()) {
            out.append(line).append("\n");
        }
    }
    if (!done) out.append(key).append("=").append(value).append("\n");
    return out;
}
// The value of `key` ("" when it has no line).
inline std::string GetKey(const std::string& text, std::string_view key) {
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string_view line(text.data() + at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        if (line.size() > key.size() && line.substr(0, key.size()) == key && line[key.size()] == '=')
            return std::string(line.substr(key.size() + 1));
    }
    return {};
}
inline int StageRank(std::string_view stage) { return stage == "native" ? 3 : stage == "world" ? 2 : stage == "launched" ? 1 : 0; }

// One lock for every stage file of the process: the calc thread raises the stage, and the clean end is written from
// the host's exit handler (another thread, while the calc thread may still run). Read, change, write is one step.
inline std::mutex g_stage_mu;

class StageFile {
public:
    // LICHII_COOP_LOCAL_STATE_FILE; "" = no file (every call a no-op).
    explicit StageFile(std::string path = {}) : path_(std::move(path)) {
        const std::string text = ReadAll();
        strike_native_ = std::atoi(GetKey(text, "strikes_native").c_str()) >= 1;
    }
    bool On() const { return !path_.empty(); }
    bool NativeStrike() const { return strike_native_; }   // read once: strikes_native >= 1 at this start
    void World() { Raise("world"); }                // first gameplay frame
    void NativeShown() { Raise("native"); }         // right BEFORE slot 1 is first shown this start
    void Clean() { Put("clean", "1"); }             // normal shutdown (ANY thread: the file only)
    // The page's "try Full rate again": both strike counters to 0. The ONLY way a counter clears besides a clean
    // end of a start that had the thing armed. It takes effect at the next start for the flag, at once for native.
    void Forgive() {
        if (!On()) return;
        std::lock_guard lk(g_stage_mu);
        WriteAll(SetKey(SetKey(ReadAll(), "strikes_flag", "0"), "strikes_native", "0"));
        strike_native_ = false;
    }

private:
    // The stage only goes forward: launched < world < native.
    void Raise(const char* stage) {
        if (!On()) return;
        std::lock_guard lk(g_stage_mu);
        const std::string text = ReadAll();
        if (StageRank(GetKey(text, "stage")) >= StageRank(stage)) return;
        WriteAll(SetKey(text, "stage", stage));
    }
    void Put(const char* key, const char* value) {
        if (!On()) return;
        std::lock_guard lk(g_stage_mu);
        WriteAll(SetKey(ReadAll(), key, value));
    }
    std::string ReadAll() const {
        std::string text;
        if (path_.empty()) return text;
        if (std::FILE* f = std::fopen(path_.c_str(), "rb")) {
            char b[1024];
            std::size_t n = 0;
            while ((n = std::fread(b, 1, sizeof b, f)) > 0 && text.size() < 65536) text.append(b, n);
            std::fclose(f);
        }
        return text;
    }
    // The whole file again, on disk before the call returns (the next thing may be the crash it guards against).
    void WriteAll(const std::string& text) const {
        const std::string tmp = path_ + ".new";
        std::FILE* f = std::fopen(tmp.c_str(), "wb");
        if (f == nullptr) return;
        const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size() && std::fflush(f) == 0;
#ifndef _WIN32
        if (ok) fsync(fileno(f));
#endif
        std::fclose(f);
        if (ok) std::rename(tmp.c_str(), path_.c_str());
        else std::remove(tmp.c_str());
    }

    std::string path_;
    bool strike_native_ = false;
};

struct Watch {
    // Frames a native split may run without proof of two views before it is demoted.
    static constexpr int kGraceFrames = 120;
    // Proof: the renderer's report shows views_seen == 2 for the frame (two coded cameras TAKEN, i.e. two
    // pictures). With no report at all (a renderer without view slots: the phase 1 research rounds) the pool's
    // "views this frame" >= 2 stands in; once a report exists that count is only logged.
};

// The layers this frame, from the code that makes them (CoopLocalLayer::Second), read by the caller.
struct Layers {
    std::uint64_t layer0 = 0;       // the game's world layer (Main_3D_0)
    std::uint64_t layer1 = 0;       // player 2's (0: not made yet)
    std::uint64_t camera1 = 0;      // its camera object
};

// What Apply needs of the frame besides the plan.
struct ApplyIn {
    bool ordinary = false;          // a gameplay frame for player 1 (no event camera, no menu)
    float p2_fov = 0.0f;            // player 2's own angle (Pose::fov_y; 0: none)
};

class Driver {
public:
    using ApplyIn = CoopLocalNative::ApplyIn;
    using FactsFn = std::function<bool(HosCoopSplitFacts*)>;   // the host's export; false: none
    using LogFn = std::function<void(const std::string&)>;

    Driver(Mem mem, StageFile stage, Switches sw = Switches::FromEnv(), FactsFn facts = {}, LogFn log = {})
        : mem_(std::move(mem)), stage_(std::move(stage)), sw_(sw), facts_(std::move(facts)), log_(std::move(log)) {}

    // Once per calc frame, before ViewManager::Step. Never shows anything.
    // Re-reads layer 0's renderer: when it changed (a scene load made a new world renderer) the old probe is
    // dropped and slot 1 is hidden. Takes a probe for the current renderer so Capable() is this frame's answer.
    void Prepare(std::uint64_t frame, const Layers& layers) {
        (void)frame;
        layers_ = layers;
        const std::uint64_t renderer = layers.layer0 != 0 ? R64(layers.layer0 + kLayerRenderer).value_or(0) : 0;
        if (renderer != renderer_) {
            if (shown_) Hide();
            renderer_ = renderer;
            fov_.SceneChanged();
        }
        probe_ = Take();
        Publish();
    }

    // Applies the plan to the game. Once per calc frame, after ViewManager::Step.
    // Post, plan.screen == Split && plan.route == Native:
    //   - a Probe is taken for the current renderer NOW; not ok: nothing is shown (slot 1 hidden if it was shown,
    //     and demoted then), return;
    //   - layer 0: rect = plan.rect[0] (unless Switches::write_layer0 is off). Its projection RATIO is not written
    //     here: the gameplay view build overwrites it at every build, so CoopLocalCamFeed::Ratio answers it there;
    //   - layer 1: rect and projection ratio = plan.rect[1] (no game build touches layer 1's projection);
    //   - layer 1's projection: near and far copied live from layer 0's; the angle from FovLatch::Step; the three
    //     trig floats computed from that angle; then the dirty byte. Written only when a value differs. Off with
    //     LICHII_COOP_LOCAL_NATIVE_PROJ=0;
    //   - on the first such frame of a start: StageFile::NativeShown() BEFORE the shown bits are written;
    //   - layer 1's shown bits on (kLayerShown bit 0, kLayerB91 as layer 0's).
    // Post, anything else: layer 1's shown bits off; with write_layer0, layer 0's rect is the whole picture again
    // unless the screen is Split by another route (then layer 0 is the alternate-frame code's).
    // A failed write = Demote(Why::no_layer).
    void Apply(const CoopLocalViewMgr::Plan& plan, std::uint64_t frame, const ApplyIn& in = {}) {
        (void)frame;
        using CoopLocalViewMgr::Route;
        using CoopLocalViewMgr::Screen;
        const bool native = plan.screen == Screen::Split && plan.route == Route::Native;
        if (!native) {
            if (shown_) Hide();
            if (sw_.write_layer0 && wrote_layer0_ && plan.screen != Screen::Split) WholeLayer0();
            return;
        }
        probe_ = Take();
        if (!probe_.ok() || demoted_.load(std::memory_order_relaxed)) {
            if (shown_) Hide(), Demote(probe_.ok() ? Why::demoted : probe_.why);
            Publish();
            return;
        }
        const auto whole = WholeRect();
        const std::uint64_t proj0 = R64(layers_.layer0 + kLayerProjection).value_or(0);
        const std::uint64_t proj1 = R64(layers_.layer1 + kLayerProjection).value_or(0);
        if (!whole || proj0 == 0 || proj1 == 0 || plan.out_w <= 0 || plan.out_h <= 0) {
            if (shown_) Hide();
            Demote(Why::no_layer);
            return;
        }
        bool ok = true;
        if (sw_.write_layer0) ok = PutRect(layers_.layer0, plan.rect[0], plan, *whole) && ok, wrote_layer0_ = true;
        ok = PutRect(layers_.layer1, plan.rect[1], plan, *whole) && ok;
        bool dirty = false;
        ok = PutF(proj1 + kProjAspect, CoopLocalLayout::Ratio(plan.rect[1]), &dirty) && ok;
        if (sw_.proj) {
            const auto near0 = RF(proj0 + kProjNear), far0 = RF(proj0 + kProjFar), angle0 = RF(proj0 + kProjAngle);
            if (near0 && far0 && angle0) {
                ok = PutF(proj1 + kProjNear, *near0, &dirty) && ok;
                ok = PutF(proj1 + kProjFar, *far0, &dirty) && ok;
                // "Ordinary play" [guess until the game's own targeting / aiming flag is read]: a gameplay frame whose
                // angle is not narrower than the latched one. Z-target and aim narrow the angle, so inside a scene
                // the widest angle seen in play is taken for the ordinary one.
                const bool ordinary = in.ordinary && (!fov_.have || *angle0 >= fov_.angle - 1e-4f);
                const float latched = fov_.Step(*angle0, ordinary, in.p2_fov);
                const float angle = sw_.fov_live ? *angle0 : latched;
                if (angle > 0.0f) {
                    float trig[3];
                    TrigOf(angle, trig);
                    ok = PutF(proj1 + kProjAngle, angle, &dirty) && ok;
                    for (int i = 0; i < 3; i++) ok = PutF(proj1 + kProjTrig + 4u * static_cast<unsigned>(i), trig[i], &dirty) && ok;
                }
            } else {
                ok = false;
            }
        }
        if (dirty) ok = W8(proj1 + kProjDirty, 1) && ok;
        if (!ok) {
            if (shown_) Hide();
            Demote(Why::no_layer);
            return;
        }
        // The shown bits last, after the stage file says what is about to happen.
        const auto shown = R8(layers_.layer1 + kLayerShown), b91 = R8(layers_.layer1 + kLayerB91);
        const auto first_b91 = R8(layers_.layer0 + kLayerB91);
        if (!shown || !b91 || !first_b91) {
            Demote(Why::no_layer);
            return;
        }
        if (!made_read_) made_read_ = true, made_shown_ = *shown, made_b91_ = *b91;
        if (!ever_shown_) ever_shown_ = true, stage_.NativeShown(), Say("native: slot 1 shown for the first time in this start");
        const std::uint8_t want = static_cast<std::uint8_t>(*shown | 1u);
        if (*shown != want) ok = W8(layers_.layer1 + kLayerShown, want) && ok;
        if (*b91 != *first_b91) ok = W8(layers_.layer1 + kLayerB91, *first_b91) && ok;
        if (!ok) {
            Hide();
            Demote(Why::no_layer);
            return;
        }
        if (!shown_) shown_ = true, quiet_frames_ = 0, shows_++;
        Publish();
    }

    // Once per calc frame after Apply: the watchdog. While slot 1 is shown it also re-reads slots, pool and layer
    // 1's slot byte every frame; any change hides slot 1 at once and demotes.
    // `views_seen`: from the renderer's last report (-1: no report). Post: may demote; the next plan is then Whole
    // for one frame and its route falls to the alternate routes (ViewManager only changes route while Whole).
    void Check(const CoopLocalViewMgr::Plan& plan, int views_seen, std::uint64_t other_calls, std::uint64_t frame) {
        (void)plan, (void)frame;
        other_calls_ = other_calls;
        if (!shown_) return;
        const auto slots = R32(renderer_ + kSlotCount), pool = R32(renderer_ + kViewPoolCapacity);
        const auto slot = R8(layers_.layer1 + kLayerSlot);
        if (!slots || *slots < 2 || !pool || *pool < 2 || !slot || *slot != 1) {
            Hide();
            Demote(!slots || *slots < 2 ? Why::slots : !pool || *pool < 2 ? Why::view_pool : Why::no_layer);
            return;
        }
        const bool proof = views_seen >= 0 ? views_seen == 2 : R32(renderer_ + kViewsThisFrame).value_or(0) >= 2;
        quiet_frames_ = proof ? 0 : quiet_frames_ + 1;
        if (quiet_frames_ >= Watch::kGraceFrames) {
            Hide();
            Demote(Why::demoted);
        }
    }

    // Player 2 left, or the session ended: layer 1 hidden (kept attached).
    void Stop() {
        if (shown_) Hide();
        if (sw_.write_layer0 && wrote_layer0_) WholeLayer0();
    }
    // A clean end ON THE CALC THREAD (tests, a later page action): layer 1 hidden, then the stage file.
    // The module's shutdown does NOT use this: it runs on the host's exit thread and calls CleanEnd alone.
    void Shutdown() {
        Stop();
        stage_.Clean();
    }
    // ANY thread: the stage file's clean=1 and nothing else (no guest memory, no driver state).
    void CleanEnd() { stage_.Clean(); }
    // The first gameplay frame of the start.
    void World() { stage_.World(); }
    // The page's "try Full rate again".
    void Forgive() {
        stage_.Forgive();
        demoted_.store(false, std::memory_order_release);
        Publish();
    }

    // Any thread. For ViewManager's Health and the page.
    bool Capable() const { return capable_.load(std::memory_order_acquire); }   // this frame's probe ok, not demoted
    bool Demoted() const { return demoted_.load(std::memory_order_acquire); }
    Why Reason() const { return static_cast<Why>(why_.load(std::memory_order_acquire)); }
    std::uint64_t Layer1Camera() const { return camera1_.load(std::memory_order_acquire); }

    // CALC thread (tests, the log).
    bool Shown() const { return shown_; }
    const Probe& LastProbe() const { return probe_; }
    const Switches& Sw() const { return sw_; }
    std::uint64_t Shows() const { return shows_; }

    // One line for rounds N1c / N1r (LICHII_COOP_LOCAL_NATIVE_DIAG=1): both slots' flag words, each slot's camera's
    // byte +2281 and word +148, views this frame, pool capacity, the host facts, BOTH projections' near / far /
    // angle / ratio (so a frame-rate number is tied to the view it was taken on), hos_coop_view2 calls.
    // Not in it (the module cannot reach them): [entry+72], [entry+80][0..1], [x20+216..232] of the pipeline's
    // caller. Those need the host to hand out the two addresses (see BUILD-READY.md, open items).
    std::string Diag() const {
        char b[640];
        std::uint32_t flags[2] = {0, 0}, order[2] = {0, 0};
        unsigned prim[2] = {0, 0};
        const std::uint64_t slots = R64(renderer_ + kSlotArray).value_or(0);
        for (unsigned i = 0; i < 2 && slots != 0; i++) {
            const std::uint64_t slot = slots + i * kSlotSize;
            flags[i] = R16(slot + kSlotFlags).value_or(0);
            if (const std::uint64_t cam = R64(slot + kSlotCamera).value_or(0)) {
                prim[i] = R8(cam + kCameraPrimaryByte).value_or(0);
                order[i] = R32(cam + kCameraOrder).value_or(0);
            }
        }
        float p[2][4] = {};
        const std::uint64_t layer[2] = {layers_.layer0, layers_.layer1};
        for (int i = 0; i < 2; i++) {
            const std::uint64_t proj = layer[i] != 0 ? R64(layer[i] + kLayerProjection).value_or(0) : 0;
            if (proj == 0) continue;
            p[i][0] = RF(proj + kProjNear).value_or(0), p[i][1] = RF(proj + kProjFar).value_or(0);
            p[i][2] = RF(proj + kProjAngle).value_or(0), p[i][3] = RF(proj + kProjAspect).value_or(0);
        }
        HosCoopSplitFacts f{};
        f.size = sizeof f;
        const bool have = facts_ && facts_(&f);
        std::snprintf(b, sizeof b,
                      "native: %s (%s), shown %d, renderer %#llx slots %u pool %u views-this-frame %u; slot flags %#x %#x, "
                      "camera byte %#x %#x order %u %u; proj0 near %.3f far %.1f angle %.4f ratio %.4f; proj1 near %.3f far "
                      "%.1f angle %.4f ratio %.4f; view2 calls %llu; facts %s views %u mode %u runs %u %u %u %u raised %u",
                      Capable() ? "capable" : "not capable", Text(Reason()), shown_ ? 1 : 0,
                      static_cast<unsigned long long>(renderer_), R32(renderer_ + kSlotCount).value_or(0),
                      R32(renderer_ + kViewPoolCapacity).value_or(0), R32(renderer_ + kViewsThisFrame).value_or(0), flags[0],
                      flags[1], prim[0], prim[1], order[0], order[1], p[0][0], p[0][1], p[0][2], p[0][3], p[1][0], p[1][1],
                      p[1][2], p[1][3], static_cast<unsigned long long>(other_calls_), have ? "yes" : "none", f.views,
                      f.site_mode, f.runs[0], f.runs[1], f.runs[2], f.runs[3], f.raised_renderers);
        return b;
    }
    void LogDiag(std::uint64_t frame) const {
        if (sw_.diag && log_ && frame % 60 == 0) log_(Diag());
    }

private:
    Probe Take() const {
        HosCoopSplitFacts f{};
        f.size = sizeof f;
        const bool have = facts_ && facts_(&f);
        Probe p = TakeProbe(mem_, renderer_, have ? &f : nullptr, sw_.armed, stage_.NativeStrike());
        if (!p.ok()) return p;
        // Layer 1 must be made, sit in THIS renderer and hold slot 1.
        if (layers_.layer1 == 0) return p.why = Why::no_layer, p;
        const auto its = R64(layers_.layer1 + kLayerRenderer);
        if (!its || *its != renderer_) return p.why = Why::other_renderer, p;
        const auto slot = R8(layers_.layer1 + kLayerSlot);
        if (!slot || *slot != 1) return p.why = Why::no_layer, p;
        return p;
    }
    void Publish() {
        const bool demoted = demoted_.load(std::memory_order_relaxed);
        capable_.store(probe_.ok() && !demoted, std::memory_order_release);
        if (!demoted) why_.store(static_cast<std::uint8_t>(probe_.why), std::memory_order_release);
        camera1_.store(probe_.ok() ? layers_.camera1 : 0, std::memory_order_release);
    }
    void Demote(Why why) {
        if (!demoted_.exchange(true, std::memory_order_acq_rel))
            Say(std::string("native: not for this start (") + Text(why) + "): alternate frames");
        why_.store(static_cast<std::uint8_t>(why), std::memory_order_release);
        capable_.store(false, std::memory_order_release);
    }
    // Slot 1 hidden: the shown bit off, +0x91 as the layer was made.
    void Hide() {
        shown_ = false;
        if (layers_.layer1 == 0) return;
        if (const auto shown = R8(layers_.layer1 + kLayerShown)) {
            const std::uint8_t want = static_cast<std::uint8_t>((*shown & ~1u) | (made_read_ ? (made_shown_ & 1u) : 0u));
            if (*shown != want) W8(layers_.layer1 + kLayerShown, want);
        }
        if (made_read_) {
            const auto b91 = R8(layers_.layer1 + kLayerB91);
            if (b91 && *b91 != made_b91_) W8(layers_.layer1 + kLayerB91, made_b91_);
        }
    }
    struct RectF {
        float min_x = 0, min_y = 0, max_x = 0, max_y = 0;
    };
    std::optional<RectF> WholeRect() const {
        RectF r;
        const auto a = RF(layers_.layer0 + kLayerWholeRect), b = RF(layers_.layer0 + kLayerWholeRect + 4),
                   c = RF(layers_.layer0 + kLayerWholeRect + 8), d = RF(layers_.layer0 + kLayerWholeRect + 12);
        if (!a || !b || !c || !d) return std::nullopt;
        r.min_x = *a, r.min_y = *b, r.max_x = *c, r.max_y = *d;
        if (!(r.max_x - r.min_x >= 4.0f) || !(r.max_y - r.min_y >= 4.0f)) return std::nullopt;
        return r;
    }
    // A plan rect (output pixels) into a layer's rect (the layer's own pixels), written only when it differs.
    bool PutRect(std::uint64_t layer, const CoopLocalLayout::Rect& r, const CoopLocalViewMgr::Plan& plan, const RectF& whole) {
        const float w = whole.max_x - whole.min_x, h = whole.max_y - whole.min_y;
        const float ow = static_cast<float>(plan.out_w), oh = static_cast<float>(plan.out_h);
        const float want[4] = {whole.min_x + w * static_cast<float>(r.x) / ow, whole.min_y + h * static_cast<float>(r.y) / oh,
                               whole.min_x + w * static_cast<float>(r.x + r.w) / ow,
                               whole.min_y + h * static_cast<float>(r.y + r.h) / oh};
        bool ok = true, any = false;
        for (unsigned i = 0; i < 4; i++) ok = PutF(layer + kLayerRect + 4u * i, want[i], &any) && ok;
        return ok;
    }
    void WholeLayer0() {
        wrote_layer0_ = false;
        const auto whole = WholeRect();
        if (!whole) return;
        const float want[4] = {whole->min_x, whole->min_y, whole->max_x, whole->max_y};
        bool any = false;
        for (unsigned i = 0; i < 4; i++) PutF(layers_.layer0 + kLayerRect + 4u * i, want[i], &any);
    }
    bool PutF(std::uint64_t at, float v, bool* wrote) {
        const auto now = RF(at);
        if (now && std::memcmp(&*now, &v, sizeof v) == 0) return true;
        if (!mem_.wf32 || !mem_.wf32(at, v)) return false;
        if (wrote != nullptr) *wrote = true;
        return true;
    }
    std::optional<std::uint64_t> R64(std::uint64_t a) const { return mem_.r64 ? mem_.r64(a) : std::nullopt; }
    std::optional<std::uint32_t> R32(std::uint64_t a) const { return mem_.r32 ? mem_.r32(a) : std::nullopt; }
    std::optional<std::uint16_t> R16(std::uint64_t a) const { return mem_.r16 ? mem_.r16(a) : std::nullopt; }
    std::optional<std::uint8_t> R8(std::uint64_t a) const { return mem_.r8 ? mem_.r8(a) : std::nullopt; }
    std::optional<float> RF(std::uint64_t a) const { return mem_.rf32 ? mem_.rf32(a) : std::nullopt; }
    bool W8(std::uint64_t a, std::uint8_t v) { return mem_.w8 && mem_.w8(a, v); }
    void Say(const std::string& s) const {
        if (log_) log_(s);
    }

    Mem mem_;
    StageFile stage_;
    Switches sw_;
    FactsFn facts_;
    LogFn log_;
    Layers layers_{};
    std::uint64_t renderer_ = 0;
    Probe probe_{};
    FovLatch fov_{};
    bool shown_ = false, ever_shown_ = false, wrote_layer0_ = false;
    bool made_read_ = false;
    std::uint8_t made_shown_ = 0, made_b91_ = 0;
    int quiet_frames_ = 0;
    std::uint64_t shows_ = 0, other_calls_ = 0;
    std::atomic<bool> capable_{false}, demoted_{false};
    std::atomic<std::uint8_t> why_{static_cast<std::uint8_t>(Why::no_boot_flag)};
    std::atomic<std::uint64_t> camera1_{0};
};

}  // namespace CoopLocalNative
