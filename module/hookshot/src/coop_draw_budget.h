// SPDX-License-Identifier: GPL-3.0-or-later
// How many pictures the module may hand Hookshot's overlay (HosCoopDraw::image).
//
// Longshot's overlay keeps every picture for the process's life in Dear ImGui's Vulkan descriptor pool, and that pool
// holds 16 (gpu/vk/vk_imgui.cpp, DescriptorPoolSize). Its own font atlas and logo take 2, and the atlas briefly takes a
// third while it grows. One picture past the pool cannot be made, and the renderer then leaves out EVERY overlay on
// every frame after it ("vk: ui: a texture could not be made ... the overlays wait for it"): the P2 HUD, the character
// selector, the divider and the chat all vanish together (rounds M6 and M6b).
//
// So the module asks this budget before each picture:
// - Needed pictures (the hearts, the selector's panel and character pictures, the P2 HUD's own pieces) take any room
//   left.
// - Optional ones (the selector's frame, cursor, arrows, key letters and badge; a second tunic's Link picture) are
//   only made while `reserve` places stay free for needed ones. Each part has a plain look without its picture.
// The cap: 13 under the kit's renderer (16 - atlas - logo - one for the atlas growing). The split-screen POC renderer
// (RX_VK_SPLIT_POC=1, rc4-POC-vk-split-keep.patch) has a pool of 96, so 60 there. LICHII_COOP_DRAW_IMAGES=<n> sets it.
//
// (rc2r1-minimap-pool, ledger B105) Hookshot kept every picture for good, so in a long split run the HUD pack's pictures
// filled the 60 places and player 2's minimap of a later area had none. Two parts, local split only: a map reserve here
// (places kept for her minimap pictures, Budget::SetMapReserve), and coop_picture_pool.h, which lets go of the split
// HUD's pictures not drawn for a while when a Hookshot with forget_image (hos_coop_draw.h) hands it.
//
// Standard C++ only, so the tests build it.
#pragma once

#include <atomic>
#include <cstdlib>
#include <cstring>

namespace CoopDrawBudget {

// (rc2r1-minimap-pool) What a picture is: needed, optional (above), or one of player 2's minimap pictures (the map
// reserve, Budget::SetMapReserve).
enum class Kind { needed, optional, map };

inline constexpr int kKitCap = 13;
inline constexpr int kPocCap = 60;
inline constexpr int kReserve = 7;   // (the P2 HUD's mp bar, rupee, item frame, key and icons: needed after the selector)

inline int CapFrom(const char* images, const char* poc) {
    if (images != nullptr && *images != 0) {
        const int n = std::atoi(images);
        if (n >= 1 && n <= 64) return n;
    }
    return poc != nullptr && std::strcmp(poc, "1") == 0 ? kPocCap : kKitCap;
}
inline int CapFromEnv() { return CapFrom(std::getenv("LICHII_COOP_DRAW_IMAGES"), std::getenv("RX_VK_SPLIT_POC")); }

class Budget {
public:
    explicit Budget(int cap, int reserve = kReserve) : cap_(cap), reserve_(reserve) {}
    // One more picture: true when it may be made (and it is counted).
    bool Take(bool optional) { return Take(optional ? Kind::optional : Kind::needed); }
    // (rc2r1-minimap-pool) The same by kind: while a map reserve is set (SetMapReserve, local split only), the places
    // kept for player 2's minimap pictures that no map holds yet are left out of every other picture's limit; a map
    // picture inside the reserve may take any room left, one past it is optional. Reserve 0: exactly Take(bool).
    bool Take(Kind kind) {
        int n = used_.load(std::memory_order_relaxed);
        for (;;) {
            if (n >= Limit(kind)) {
                refused_.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            if (used_.compare_exchange_weak(n, n + 1, std::memory_order_relaxed)) break;
        }
        if (kind == Kind::map) maps_.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    // Would Take(kind) succeed now (nothing counted)?
    bool Room(Kind kind) const { return used_.load(std::memory_order_relaxed) < Limit(kind); }
    // A picture that could not be made after all (Hookshot's image() said 0), or one let go (Hookshot's forget_image):
    // its place back.
    void Give() { used_.fetch_sub(1, std::memory_order_relaxed); }
    void Give(Kind kind) {
        if (kind == Kind::map) maps_.fetch_sub(1, std::memory_order_relaxed);
        Give();
    }
    int Used() const { return used_.load(std::memory_order_relaxed); }
    int Refused() const { return refused_.load(std::memory_order_relaxed); }
    int Cap() const { return cap_; }
    // (rc2r1-minimap-pool) The map reserve (0: none, as before) and the map pictures held now.
    void SetMapReserve(int n) { map_reserve_.store(n < 0 ? 0 : n, std::memory_order_relaxed); }
    int MapReserve() const { return map_reserve_.load(std::memory_order_relaxed); }
    int Maps() const { return maps_.load(std::memory_order_relaxed); }
    // The places of the reserve no map picture holds yet (kept out of the other pictures' limits).
    int MapHold() const {
        const int r = MapReserve() - Maps();
        return r > 0 ? r : 0;
    }
    int Limit(Kind kind) const {
        const int hold = MapHold();
        switch (kind) {
        case Kind::map: return hold > 0 ? cap_ : cap_ - reserve_;
        case Kind::optional: return cap_ - reserve_ - hold;
        default: return cap_ - hold;
        }
    }

private:
    int cap_, reserve_;
    std::atomic<int> used_{0}, refused_{0}, maps_{0}, map_reserve_{0};
};

// The module's one budget (the draw thread makes the pictures).
inline Budget& The() {
    static Budget budget(CapFromEnv());
    return budget;
}

// A picture through the overlay's table (HosCoopDraw or a test fake), within the budget: its id, or 0 (not made: no
// table, no pixels, or no room left).
template <class Draw>
int Make(const Draw& d, int w, int h, const unsigned char* rgba, Kind kind, Budget& budget = The()) {
    if (!d.image || rgba == nullptr || w <= 0 || h <= 0) return 0;
    if (!budget.Take(kind)) return 0;
    const int id = d.image(d.user, w, h, rgba);
    if (id == 0) budget.Give(kind);
    return id;
}
template <class Draw>
int Make(const Draw& d, int w, int h, const unsigned char* rgba, bool optional, Budget& budget = The()) {
    return Make(d, w, h, rgba, optional ? Kind::optional : Kind::needed, budget);
}

}  // namespace CoopDrawBudget
