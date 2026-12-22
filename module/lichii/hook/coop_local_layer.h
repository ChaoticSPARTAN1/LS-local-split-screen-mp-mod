// SPDX-License-Identifier: GPL-3.0-or-later
//
// Split screen, step 3b research (LICHII_COOP_LOCAL_LAYER=1, docs/local-coop.md
// "The other players' views"): a second world layer, made the way the game
// makes its own at its set-up (main+0xe35a50), once, at a frame in play.
//
// - The maker main+0x1174620 (layer owner, descriptor; it runs
//   main+0x1174640 and clears the new layer's +0x92): what the creator
//   main+0x1174420 calls, with a 0x28-byte descriptor (heap, a 0x100-byte part
//   that starts with the scene name, 1, the layer name, the id). The creator
//   itself cannot be used: it finds layers by name and its table only names
//   Main_3D_0. The new layer is named "3D_0" (the tail of the game's own
//   "Main_3D_0" string, so the name lives as long as the game) with id 1.
// - Then main+0x11745c0 (layer, 0) as the creator does, and main+0x336f5a0,
//   which ties the layer to the render pipeline "GameScene" with the setup
//   "Master_Field", with the same 0x180-byte descriptor the set-up builds.
// - Each frame after: the layer's rect is the right half and its camera
//   (+0x78, a sead::LookAtCamera) looks at the first Link from in front of
//   it, so the two views differ (this run has no second player). The camera
//   gets its matrix at +0x8 (rows: right, up, back; as Hookshot's free view
//   writes it) and its eye and target as doubles at +96 and +120.
//
// It logs every step and every pointer. Research only: nothing here runs
// unless the switch is set.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "coop_local_live.h"
#include "coop_local_view.h"

namespace CoopLocalLayer {

// main+ offsets (static reading of main, build e0f3ccfa).
inline constexpr std::uint64_t kMaker = 0x1174620;
inline constexpr std::uint64_t kSetShown = 0x11745c0;
inline constexpr std::uint64_t kBind = 0x336f5a0;
inline constexpr std::uint64_t kOwnerSlot = 0x4c7e880;   // [[[main+slot]] + 0x38]: the layers' owner
inline constexpr std::uint64_t kHeapSlot = 0x4c7e740;    // [[[main+slot]] + 0x200]: the heap
inline constexpr std::uint64_t kSceneMain = 0x3dc7946;   // "Main"
inline constexpr std::uint64_t kGameScene = 0x3d00948;   // "GameScene"
inline constexpr std::uint64_t kMasterField = 0x3caa19d; // "Master_Field"
inline constexpr std::uint64_t kName = 0x3f085b5;        // "3D_0" (inside "Main_3D_0" at main+0x3f085b0)
inline constexpr std::uint8_t kId = 1;
inline constexpr std::uint64_t kCamera = 0x78;
// (split screen, piece 1; PLAN-local-splitscreen.md "E13 result") A world layer draws through the scene renderer at
// layer+0x888, at its slot layer+0x8e8 (signed byte, -1: none). main+0xdb8a60 attaches(layer, renderer): the renderer
// gives the layer a free slot (main+0xdb8ad0, -1 when it has none) and both are stored. The world's renderer has one
// slot unless the game was started with HOS_COOP_SPLIT_VIEWS=2 (Hookshot patch 0038).
inline constexpr std::uint64_t kAttach = 0xdb8a60;
inline constexpr std::uint64_t kLayerRenderer = 0x888;
inline constexpr std::uint64_t kLayerSlot = 0x8e8;
inline bool AttachOn(const char* value = std::getenv("LICHII_COOP_LOCAL_ATTACH")) {
    return value == nullptr || std::strcmp(value, "0") != 0;
}
// (E15, 2026-11-16) The scene renderer fills a slot's view (its per-slot entries, f_803637c0 / f_800998a0) only for a
// layer marked shown: layer+0x88 bit 0 (what main+0x11745c0 sets on the game's own layer) and the byte layer+0x91 (1 on
// the game's layer, 0 on ours as made). Without them slot 1's view stays identity and the right half shows the world
// from its origin. Set on our layer each frame (copied from the first layer) only with LICHII_COOP_LOCAL_SHOW1=1:
// OFF by default. Round R2 (2026-11-16 21:53): with it on, the picture froze within ~7 s, the game grew ~1.5 GB and
// then crashed on the module workers in the per-slot path (guest lr 0x8009ac4c / 0x80081268 / 0x8007fe40, x4 = the
// scene renderer): slot 1 lacks more than these two bytes. Research only until that is found.
inline constexpr std::uint64_t kLayerShown = 0x88;   // u8, bit 0
inline constexpr std::uint64_t kLayerB91 = 0x91;     // u8
inline bool Show1On(const char* value = std::getenv("LICHII_COOP_LOCAL_SHOW1")) {
    return value != nullptr && std::strcmp(value, "1") == 0;
}
// The two bytes our layer should hold: shown bit set, +0x91 as the first layer's (`made`: what they were when made, to
// put back when the switch is turned off live).
struct ShowBytes {
    std::uint8_t shown = 0, b91 = 0;
};
inline ShowBytes Shown(ShowBytes ours, std::uint8_t first_b91) { return {static_cast<std::uint8_t>(ours.shown | 1u), first_b91}; }
inline constexpr std::uint64_t kCameraMatrix = 0x8;
inline constexpr std::uint64_t kCameraEye = 96;
inline constexpr std::uint64_t kCameraTarget = 120;

inline constexpr std::size_t kMakerSize = 0x28 + 0x100;
inline constexpr std::size_t kBindSize = 0x180;

template <class T> void Put(std::vector<std::uint8_t>& b, std::size_t at, T v) { std::memcpy(b.data() + at, &v, sizeof v); }

// The maker's descriptor at guest address `at` (its 0x100-byte part right after it), as main+0x11744a8.. builds it.
inline std::vector<std::uint8_t> MakerDescriptor(std::uint64_t at, std::uint64_t main, std::uint64_t heap) {
    std::vector<std::uint8_t> b(kMakerSize, 0);
    Put<std::uint64_t>(b, 0x00, heap);
    Put<std::uint64_t>(b, 0x08, at + 0x28);
    Put<std::uint32_t>(b, 0x10, 1);
    Put<std::uint64_t>(b, 0x18, main + kName);
    Put<std::uint8_t>(b, 0x20, kId);
    Put<std::uint64_t>(b, 0x28, main + kSceneMain);   // (the part: the scene name, then zeros)
    return b;
}

// The binder's descriptor at guest address `at`, as main+0xe35aa0..0xe35b14 builds it: four small strings (each a
// pointer to its own buffer, room 0x20, empty) and zeros.
inline std::vector<std::uint8_t> BindDescriptor(std::uint64_t at) {
    std::vector<std::uint8_t> b(kBindSize, 0);
    Put<std::uint64_t>(b, 0x08, 1);
    Put<std::uint8_t>(b, 0x10, 1);
    for (const std::size_t s : {0x18u, 0x48u, 0x78u, 0xa8u}) {
        Put<std::uint64_t>(b, s, at + s + 0xc);   // (its buffer)
        Put<std::uint32_t>(b, s + 8, 0x20);
    }
    return b;
}

struct Vec3 {
    double x = 0, y = 0, z = 0;
};

// A view matrix (3 rows of 4 floats: right, up, back; translation -axis.eye) for a camera at `eye` looking at
// `target`, as Hookshot's free view builds it.
inline std::array<float, 12> LookAt(const Vec3& eye, const Vec3& target) {
    const double dx = eye.x - target.x, dy = eye.y - target.y, dz = eye.z - target.z;
    const double yaw = std::atan2(dx, dz), pitch = std::atan2(dy, std::hypot(dx, dz));
    const double sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
    const double axes[3][3] = {{cy, 0, -sy}, {-sp * sy, cp, -sp * cy}, {cp * sy, sp, cp * cy}};
    std::array<float, 12> m{};
    for (int r = 0; r < 3; r++) {
        const double* a = axes[r];
        m[r * 4 + 0] = static_cast<float>(a[0]);
        m[r * 4 + 1] = static_cast<float>(a[1]);
        m[r * 4 + 2] = static_cast<float>(a[2]);
        m[r * 4 + 3] = static_cast<float>(-(a[0] * eye.x + a[1] * eye.y + a[2] * eye.z));
    }
    return m;
}

struct Game {
    std::function<std::uint64_t()> main_base;
    std::function<bool(std::uint64_t, void*, std::size_t)> read;
    std::function<bool(std::uint64_t, const void*, std::size_t)> write;
    // Bytes in the game's stack for the next calls of this frame hook (patch 0004's scratch, at most 256 bytes):
    // their guest address, 0 when there is none.
    std::function<std::uint64_t(const std::vector<std::uint8_t>&)> scratch;
    // A game function (guest address) with x0-x7; its x0, nothing when it could not be called.
    std::function<std::optional<std::uint64_t>(std::uint64_t, const std::array<std::uint64_t, 8>&)> call;
    std::function<void(const std::string&)> log;
};

class Second {
public:
    explicit Second(Game game) : g_(std::move(game)) {}

    // The calc thread, a frame hook that may call (ctx); `first` = the first Link's place when in play. `own`: the
    // layer camera's eye and target from player 2's own camera (coop_local_cam2.h); none: the research camera, in
    // front of the first Link.
    void Step(const std::optional<std::array<float, 3>>& first, const std::optional<std::pair<Vec3, Vec3>>& own = {}) {
        if (failed_ || !first || !g_.scratch || !g_.call) return;
        if (layer_ == 0) {
            if (++frames_in_play_ < 300) return;   // (5 s in play first)
            Make();
            return;
        }
        Follow(*first, own);
    }
    std::uint64_t Layer() const { return layer_; }
    // The layer's slot in the world's scene renderer (Attach's answer; -2 before it ran).
    int AttachedSlot() const { return slot_; }
    // The layer's camera (a sead::LookAtCamera, guest address), 0 before the layer is made.
    std::uint64_t Camera() const { return layer_ ? R64(layer_ + kCamera) : 0; }
    // (piece 1) The layer into the world's scene renderer (layer 0's): its slot, or -1 when the renderer had none free
    // (then the attach is undone, so the layer never draws with player 1's slot), or -2 when it was not tried (no
    // renderer, the call failed, or LICHII_COOP_LOCAL_ATTACH=0). Needs the frame hook's call.
    int Attach(std::uint64_t layer) {
        if (!attach_on_ || layer == 0 || !g_.call) return -2;
        const std::uint64_t first = LayerAt(0);
        const std::uint64_t renderer = first ? R64(first + kLayerRenderer) : 0;
        if (renderer == 0) return Say("not attached: the first layer has no scene renderer"), -2;
        if (R64(layer + kLayerRenderer) == renderer) return Slot(layer);   // (already)
        if (!g_.call(g_.main_base() + kAttach, {layer, renderer, 0, 0, 0, 0, 0, 0})) return Say("not attached: not called"), -2;
        const int slot = Slot(layer);
        if (slot < 0) {   // (no free slot: undone, the layer stays out of the renderer)
            const std::uint64_t none = 0;
            const std::int8_t no_slot = -1;
            g_.write(layer + kLayerRenderer, &none, 8);
            g_.write(layer + kLayerSlot, &no_slot, 1);
            Say("not attached: the world's scene renderer has no free slot (start the game with HOS_COOP_SPLIT_VIEWS=2)");
            return -1;
        }
        Say("attached to the world's scene renderer " + Hex(renderer) + ", slot " + std::to_string(slot));
        return slot;
    }
    void SetAttach(bool on) { attach_on_ = on; }
    // (the view manager's native driver, coop_local_native.h) The layer's shown bytes, rect and projection ratio are
    // someone else's: Follow then writes the camera only.
    void SetExternal(bool on) { external_ = on; }
    // The calls that need the frame hook's context (set once; they read the current one).
    void Set(std::function<std::uint64_t(const std::vector<std::uint8_t>&)> scratch,
             std::function<std::optional<std::uint64_t>(std::uint64_t, const std::array<std::uint64_t, 8>&)> call) {
        g_.scratch = std::move(scratch);
        g_.call = std::move(call);
    }

private:
    int Slot(std::uint64_t layer) const {
        std::int8_t s = -1;
        return g_.read(layer + kLayerSlot, &s, 1) ? s : -1;
    }
    std::uint64_t R64(std::uint64_t a) const {
        std::uint64_t v = 0;
        return g_.read(a, &v, 8) ? v : 0;
    }
    void Say(const std::string& s) const {
        if (g_.log) g_.log("local co-op: layer research: " + s);
    }
    static std::string Hex(std::uint64_t v) {
        char b[24];
        std::snprintf(b, sizeof b, "%#llx", static_cast<unsigned long long>(v));
        return b;
    }
    // [[[slot]] + field]: a global's object's field (slot: the global's pointer, as main's code loads it).
    std::uint64_t Field(std::uint64_t slot, std::uint64_t field) const {
        const std::uint64_t global = R64(slot);
        const std::uint64_t object = global ? R64(global) : 0;
        return object ? R64(object + field) : 0;
    }
    std::uint32_t Count() const {
        const std::uint64_t r = R64(g_.main_base() + CoopLocalView::kRenderer);
        std::uint32_t n = 0;
        if (r) g_.read(r + CoopLocalView::kLayerCount, &n, 4);
        return n;
    }
    std::uint64_t LayerAt(std::uint32_t id) const {
        const std::uint64_t r = R64(g_.main_base() + CoopLocalView::kRenderer);
        const std::uint64_t array = r ? R64(r + CoopLocalView::kLayerArray) : 0;
        return array ? R64(array + 8ull * id) : 0;
    }

    void Make() {
        failed_ = true;   // (one try only, whatever happens)
        const std::uint64_t main = g_.main_base();
        const std::uint64_t owner = Field(main + kOwnerSlot, 0x38), heap = Field(main + kHeapSlot, 0x200);
        Say("owner " + Hex(owner) + ", heap " + Hex(heap) + ", layers " + std::to_string(Count()) + ", id 1 holds " +
            Hex(LayerAt(kId)));
        if (owner == 0 || heap == 0 || LayerAt(kId) != 0) return Say("not made: no owner/heap, or id 1 is taken");
        const std::uint64_t at = g_.scratch(std::vector<std::uint8_t>(kMakerSize > 256 ? 256 : kMakerSize, 0));
        if (at == 0) return Say("not made: no scratch");
        // (the part runs past scratch's 256 bytes: the rest of the free stack above it, patch 0004's note)
        const std::vector<std::uint8_t> desc = MakerDescriptor(at, main, heap);
        if (!g_.write(at, desc.data(), desc.size())) return Say("not made: the descriptor was not written");
        const std::optional<std::uint64_t> layer = g_.call(main + kMaker, {owner, at, 0, 0, 0, 0, 0, 0});
        Say("maker: " + (layer ? Hex(*layer) : std::string("not called")) + ", layers " + std::to_string(Count()) +
            ", id 1 holds " + Hex(LayerAt(kId)));
        if (!layer || *layer == 0) return;
        g_.call(main + kSetShown, {*layer, 0, 0, 0, 0, 0, 0, 0});
        const std::uint64_t bind_at = g_.scratch(std::vector<std::uint8_t>(256, 0));
        const std::vector<std::uint8_t> bind = BindDescriptor(bind_at);
        if (bind_at == 0 || !g_.write(bind_at, bind.data(), bind.size())) return Say("not bound: no room");
        const std::uint64_t ptr_at = bind_at + kBindSize;   // (x3: a word holding "Main")
        const std::uint64_t main_name = main + kSceneMain;
        if (!g_.write(ptr_at, &main_name, 8)) return Say("not bound: no room for x3");
        const std::optional<std::uint64_t> bound =
            g_.call(main + kBind, {bind_at, main_name, main + kGameScene, ptr_at, main + kMasterField, 0, *layer, 0});
        layer_ = *layer;
        failed_ = false;
        slot_ = Attach(layer_);   // (piece 1: its own slot in the world's scene renderer, so it is drawn)
        const std::uint64_t camera = R64(layer_ + kCamera);
        // (research: the two layers' first words and the cameras', to compare what each layer draws from)
        const std::uint64_t first_layer = LayerAt(0);
        for (const auto& [name, at] : {std::pair<const char*, std::uint64_t>{"layer 0", first_layer}, {"layer 1", layer_},
                                       {"camera 0", first_layer ? R64(first_layer + kCamera) : 0}, {"camera 1", camera}}) {
            if (at == 0) continue;
            std::string line = std::string("dump ") + name + " " + Hex(at) + ":";
            for (std::uint64_t o = 0; o < 0x100; o += 8) line += " " + Hex(R64(at + o));
            Say(line);
        }
        Say(std::string("bound: ") + (bound ? "called" : "not called") + "; the layer's camera " + Hex(camera) +
            " (vtable " + Hex(camera ? R64(camera) - main : 0) + "), projection " +
            Hex(R64(layer_ + CoopLocalView::kLayerProjection)));
    }

    // (research) Where the world's scene renderer keeps each slot's view: slot 0 and 1 of both per-slot arrays
    // (0x5548-byte entries at [renderer+0x138], 0x53d8-byte entries at [renderer+0x1b70]) searched for the cameras'
    // and layers' pointers and for each camera's first matrix row.
    void Scan(std::uint64_t camera1) {
        const std::uint64_t first = LayerAt(0);
        const std::uint64_t renderer = first ? R64(first + kLayerRenderer) : 0;
        const std::uint64_t camera0 = first ? R64(first + kCamera) : 0;
        if (!renderer || !camera0) return;
        float row0[2][3] = {};
        g_.read(camera0 + kCameraMatrix, row0[0], sizeof row0[0]);
        g_.read(camera1 + kCameraMatrix, row0[1], sizeof row0[1]);
        const std::uint64_t ptrs[4] = {camera0, camera1, first, layer_};
        const char* names[4] = {"camera0", "camera1", "layer0", "layer1"};
        const struct {
            const char* name;
            std::uint64_t array, size;
        } arrays[2] = {{"A", R64(renderer + 0x138), 0x5548}, {"B", R64(renderer + 0x1b70), 0x53d8}};
        for (const auto& a : arrays) {
            if (!a.array) continue;
            for (int slot = 0; slot < 2; slot++) {
                std::vector<std::uint8_t> e(a.size);
                if (!g_.read(a.array + a.size * slot, e.data(), e.size())) continue;
                std::string line = std::string("scan ") + a.name + " slot " + std::to_string(slot) + ":";
                int hits = 0;
                for (std::size_t o = 0; o + 8 <= e.size() && hits < 24; o += 4) {
                    std::uint64_t q = 0;
                    std::memcpy(&q, e.data() + o, 8);
                    for (int k = 0; k < 4; k++)
                        if (o % 8 == 0 && q == ptrs[k]) line += std::string(" ") + names[k] + "@" + Hex(o), hits++;
                    for (int c = 0; c < 2; c++) {
                        if (o + 12 > e.size()) break;
                        float f[3];
                        std::memcpy(f, e.data() + o, 12);
                        if (row0[c][0] != 0.0f && f[0] == row0[c][0] && f[1] == row0[c][1] && f[2] == row0[c][2])
                            line += std::string(" row0-of-camera") + std::to_string(c) + "@" + Hex(o), hits++;
                    }
                }
                Say(line);
            }
        }
    }

    // (E15) Our layer marked shown like the first one, so the scene renderer fills slot 1's view from our camera; put
    // back as made when the switch is off (live).
    void Show(std::uint64_t first) {
        ShowBytes now{};
        if (!g_.read(layer_ + kLayerShown, &now.shown, 1) || !g_.read(layer_ + kLayerB91, &now.b91, 1)) return;
        if (!made_read_) made_read_ = true, made_ = now;
        const bool on = CoopLocalLive::Live().Show1(show1_on_);
        std::uint8_t first_b91 = 1;
        g_.read(first + kLayerB91, &first_b91, 1);
        const ShowBytes want = on ? Shown(now, first_b91) : ShowBytes{static_cast<std::uint8_t>((now.shown & ~1u) | (made_.shown & 1u)), made_.b91};
        if ((on ? 1 : 0) != show_said_) {
            show_said_ = on ? 1 : 0;
            char b[160];
            std::snprintf(b, sizeof b, "layer 1 marked shown: %s (+0x88 %#x -> %#x, +0x91 %#x -> %#x, the first layer's +0x91 %#x)",
                          on ? "on" : "off (as made)", now.shown, want.shown, now.b91, want.b91, first_b91);
            Say(b);
        }
        if (now.shown == want.shown && now.b91 == want.b91) return;
        if (on && shows_++ > 0 && (shows_ < 5 || shows_ % 600 == 0))
            Say("layer 1's shown bytes were changed by the game (" + std::to_string(shows_ - 1) + " times): set again");
        g_.write(layer_ + kLayerShown, &want.shown, 1);
        g_.write(layer_ + kLayerB91, &want.b91, 1);
    }

    void Follow(const std::array<float, 3>& p, const std::optional<std::pair<Vec3, Vec3>>& own) {
        CoopLocalView::Rect whole{};
        const std::uint64_t first = LayerAt(0);
        if (!first || !g_.read(first + 0x58, &whole, sizeof whole) || !CoopLocalView::Usable(whole)) return;
        if (CoopLocalLive::Live().Poll()) Say("live switches: " + CoopLocalLive::Live().Describe());
        if (!external_) Show(first);
        const float half = whole.min_x + whole.W() / 2.0f;
        const CoopLocalView::Rect right{half, whole.min_y, whole.max_x, whole.max_y};
        if (!external_) g_.write(layer_ + CoopLocalView::kLayerRect, &right, sizeof right);
        const std::uint64_t projection = R64(layer_ + CoopLocalView::kLayerProjection);
        const std::optional<float> ratio = CoopLocalLive::Live().Ratio1(right.W() / right.H());
        if (!external_ && projection && ratio) {
            const std::uint8_t again = 1;
            g_.write(projection + CoopLocalView::kProjectionRatio, &*ratio, 4);
            g_.write(projection + CoopLocalView::kProjectionDirty, &again, 1);
        }
        const std::uint64_t camera = R64(layer_ + kCamera);
        if (!camera) return;
        // (research: what the camera held before this frame's write, against what we wrote last frame: does the game
        // change it in between?)
        Vec3 had_eye{}, had_target{};
        float had_m[12] = {};
        const bool had = g_.read(camera + kCameraEye, &had_eye, sizeof had_eye) &&
                         g_.read(camera + kCameraTarget, &had_target, sizeof had_target) &&
                         g_.read(camera + kCameraMatrix, had_m, sizeof had_m);
        if (had && wrote_ && (had_eye.x != last_eye_.x || had_eye.y != last_eye_.y || had_eye.z != last_eye_.z ||
                              std::memcmp(had_m, last_m_.data(), sizeof had_m) != 0))
            changed_++;
        if (had && (follows_ == 0 || follows_ % 300 == 299)) {
            char b[400];
            std::snprintf(b, sizeof b,
                          "camera %#llx before our write: eye %.2f %.2f %.2f target %.2f %.2f %.2f, matrix row0 %.3f %.3f "
                          "%.3f %.2f; changed by someone else in %llu of the last frames",
                          static_cast<unsigned long long>(camera), had_eye.x, had_eye.y, had_eye.z, had_target.x,
                          had_target.y, had_target.z, had_m[0], had_m[1], had_m[2], had_m[3],
                          static_cast<unsigned long long>(changed_));
            Say(b);
            changed_ = 0;
            Scan(camera);
        }
        // (the research camera: in front of the first Link, a little above; or player 2's own)
        const Vec3 target = own ? own->second : Vec3{p[0], p[1] + 1.0, p[2]};
        const Vec3 eye = own ? own->first : Vec3{p[0], p[1] + 3.0, p[2] + 6.0};
        if (own.has_value() != own_said_) {
            own_said_ = own.has_value();
            Say(own_said_ ? "the layer's camera follows player 2's Link (its own camera)"
                          : "the layer's camera is the research one (in front of the first Link)");
        }
        const std::array<float, 12> m = LookAt(eye, target);
        g_.write(camera + kCameraMatrix, m.data(), sizeof m);
        g_.write(camera + kCameraEye, &eye, sizeof eye);
        g_.write(camera + kCameraTarget, &target, sizeof target);
        wrote_ = true, last_eye_ = eye, last_m_ = m;
        if (++follows_ == 1 || follows_ % 1200 == 0)
            Say("frame " + std::to_string(follows_) + ": layers " + std::to_string(Count()) + ", rect right half");
    }

    Game g_;
    std::uint64_t layer_ = 0;
    bool failed_ = false;
    int frames_in_play_ = 0;
    std::uint64_t follows_ = 0;
    bool attach_on_ = AttachOn();
    bool external_ = false;
    int slot_ = -2;
    bool own_said_ = false;
    bool wrote_ = false;
    Vec3 last_eye_{};
    std::array<float, 12> last_m_{};
    std::uint64_t changed_ = 0;
    bool show1_on_ = Show1On();
    int show_said_ = -1;
    bool made_read_ = false;
    ShowBytes made_{};
    std::uint64_t shows_ = 0;
};

}  // namespace CoopLocalLayer
