// Tests for the Z-target darkening over the targeting player's whole half (lichii/hook/coop_local_zvig.h, stream
// rc2ui-zvig): where each half is, that the darkening reaches the half's bottom edge as dark as its top and sides with no
// step, that it stays in the targeting player's half, the switches, and the fade. Credit: ChaoticSPARTAN1.
#include <ostream>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_zvig.h"

namespace {

using namespace CoopLocalZVig;

Switches Env(const std::map<std::string, std::string>& env) {
    return Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

// Player 1's view rect in the world layer's 1280 x 720 pixels, as the split leaves it.
constexpr std::array<float, 4> kSide{0, 0, 640, 720};      // side by side: player 1 left
constexpr std::array<float, 4> kStacked{0, 0, 1280, 360};  // stacked: player 1 on top
constexpr std::array<float, 4> kWhole{0, 0, 1280, 720};

bool Inside(const Band& b, const Box& v) {
    return b.x0 >= v.x - 0.01f && b.y0 >= v.y - 0.01f && b.x1 <= v.x + v.w + 0.01f && b.y1 <= v.y + v.h + 0.01f;
}
bool Overlap(const Band& a, const Band& b) {
    return std::min(a.x1, b.x1) - std::max(a.x0, b.x0) > 0.01f && std::min(a.y1, b.y1) - std::max(a.y0, b.y0) > 0.01f;
}
// The black over one pixel's middle from a set of bands (Dear ImGui's "over" blend of black layers).
float Dark(const std::vector<Band>& bands, float x, float y) {
    float clear = 1.0f;
    for (const Band& b : bands)
        if (x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1) clear *= 1.0f - b.alpha;
    return 1.0f - clear;
}
// The picture's alpha (0..1) where a window pixel lands when it is stretched over view v (bilinear, edge-clamped, as
// the GPU samples it).
float Sampled(const std::vector<std::uint8_t>& rgba, int n, const Box& v, float x, float y) {
    const float s = std::clamp((x - v.x) / v.w, 0.0f, 1.0f) * static_cast<float>(n) - 0.5f;
    const float t = std::clamp((y - v.y) / v.h, 0.0f, 1.0f) * static_cast<float>(n) - 0.5f;
    const auto at = [&](int i, int j) {
        i = std::clamp(i, 0, n - 1), j = std::clamp(j, 0, n - 1);
        return static_cast<float>(rgba[(static_cast<std::size_t>(j) * static_cast<std::size_t>(n) + static_cast<std::size_t>(i)) * 4u + 3u]) / 255.0f;
    };
    const int i = static_cast<int>(std::floor(s)), j = static_cast<int>(std::floor(t));
    const float fs = s - static_cast<float>(i), ft = t - static_cast<float>(j);
    return (at(i, j) * (1 - fs) + at(i + 1, j) * fs) * (1 - ft) + (at(i, j + 1) * (1 - fs) + at(i + 1, j + 1) * fs) * ft;
}

}  // namespace

TEST_CASE("zvig: switches, defaults and the environment") {
    const Switches d = Env({});
    CHECK(d.on);
    CHECK(d.p1);
    CHECK(d.p2);
    CHECK(d.alpha == 102);
    CHECK(d.base == 0);
    CHECK(d.inner_pct == 40);
    CHECK(d.fade_ms == 120);
    CHECK_FALSE(d.rings);
    CHECK(d.Draws());
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_ZVIG", "0"}}).Draws());   // the off-switch: today's picture
    CHECK(Env({{"LICHII_COOP_LOCAL_ZVIG", "1"}}).on);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_ZVIG_P1", "0"}}).p1);
    CHECK(Env({{"LICHII_COOP_LOCAL_ZVIG_P1", "0"}}).p2);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_ZVIG_P1", "0"}, {"LICHII_COOP_LOCAL_ZVIG_P2", "0"}}).Draws());
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_ZVIG_ALPHA", "0"}}).Draws());
    CHECK(Env({{"LICHII_COOP_LOCAL_ZVIG_ALPHA", "0"}, {"LICHII_COOP_LOCAL_ZVIG_BASE", "30"}}).Draws());
    CHECK(Env({{"LICHII_COOP_LOCAL_ZVIG_ALPHA", "999"}}).alpha == 255);
    CHECK(Env({{"LICHII_COOP_LOCAL_ZVIG_ALPHA", "x"}}).alpha == 102);
    CHECK(Env({{"LICHII_COOP_LOCAL_ZVIG_INNER", "100"}}).inner_pct == 95);
    CHECK(Env({{"LICHII_COOP_LOCAL_ZVIG_FADE_MS", "0"}}).fade_ms == 0);
    CHECK(Env({{"LICHII_COOP_LOCAL_ZVIG_RINGS", "1"}}).rings);
}

TEST_CASE("zvig: each player's half in the window, only while split in two") {
    SUBCASE("side by side, 1920 x 1080: the left and right halves, full height") {
        const auto v = ViewsOf(kSide, 1920, 1080);
        REQUIRE(v);
        CHECK(v->of[0] == Box{0, 0, 960, 1080});
        CHECK(v->of[1] == Box{960, 0, 960, 1080});
    }
    SUBCASE("stacked: the top and bottom halves, full width") {
        const auto v = ViewsOf(kStacked, 1920, 1080);
        REQUIRE(v);
        CHECK(v->of[0] == Box{0, 0, 1920, 540});
        CHECK(v->of[1] == Box{0, 540, 1920, 540});
    }
    SUBCASE("another window size (the stills are 1920 x 1080 of a 2048 x 1152 window)") {
        const auto v = ViewsOf(kSide, 2048, 1152);
        REQUIRE(v);
        CHECK(v->of[0].y + v->of[0].h == 1152.0f);
        CHECK(v->of[1].y + v->of[1].h == 1152.0f);
        CHECK(v->of[0].x + v->of[0].w == doctest::Approx(1024.0f));
    }
    SUBCASE("a rect a hair short of the layer's bottom still reaches the window's bottom row") {
        const auto v = ViewsOf({0, 0, 640, 719.6f}, 1920, 1080);
        REQUIRE(v);
        CHECK(v->of[0].y + v->of[0].h == 1080.0f);
    }
    SUBCASE("whole picture, a quarter, junk: none (nothing drawn)") {
        CHECK_FALSE(ViewsOf(kWhole, 1920, 1080));
        CHECK_FALSE(ViewsOf({0, 0, 640, 360}, 1920, 1080));
        CHECK_FALSE(ViewsOf({0, 0, NAN, 720}, 1920, 1080));
        CHECK_FALSE(ViewsOf(kSide, 0, 1080));
    }
}

TEST_CASE("zvig: the shape: clear in the middle, the full value at every edge, the bottom one too") {
    const Switches sw;
    const float full = 102.0f / 255.0f;
    CHECK(AlphaAt(0, 0, sw) == 0.0f);
    CHECK(AlphaAt(0.3f, 0.2f, sw) == 0.0f);   // inside the ramp's start
    CHECK(AlphaAt(0, 1, sw) == doctest::Approx(full));    // the bottom edge's middle
    CHECK(AlphaAt(0, -1, sw) == doctest::Approx(full));   // the top's
    CHECK(AlphaAt(1, 0, sw) == doctest::Approx(full));
    CHECK(AlphaAt(-1, 0, sw) == doctest::Approx(full));
    CHECK(AlphaAt(1, 1, sw) == doctest::Approx(full));    // the corners: flat beyond the edge
    CHECK(AlphaAt(-0.7f, 1, sw) == doctest::Approx(full));
    float last = -1.0f;
    for (int k = 0; k <= 100; k++) {   // never lighter going out, down the middle to the bottom edge
        const float a = AlphaAt(0, static_cast<float>(k) / 100.0f, sw);
        CHECK(a >= last - 1e-6f);
        last = a;
    }
    Switches b;
    b.base = 40;
    CHECK(AlphaAt(0, 0, b) == doctest::Approx(40.0f / 255.0f));
    CHECK(AlphaAt(0, 1, b) == doctest::Approx(full));
}

TEST_CASE("zvig: the picture: its bottom row is the bottom edge, as dark as the top, no step on the way down") {
    const Switches sw;
    const int n = kPictureSize;
    const std::vector<std::uint8_t> p = Picture(sw);
    REQUIRE(p.size() == static_cast<std::size_t>(n * n * 4));
    const auto a = [&](int x, int y) { return static_cast<int>(p[(static_cast<std::size_t>(y) * n + x) * 4 + 3]); };
    for (std::size_t i = 0; i < p.size(); i += 4) CHECK((p[i] | p[i + 1] | p[i + 2]) == 0);   // black
    CHECK(a(n / 2, n - 1) == 102);   // the bottom edge's middle
    CHECK(a(n / 2, 0) == 102);
    CHECK(a(0, n / 2) == 102);
    CHECK(a(n - 1, n / 2) == 102);
    CHECK(a(0, n - 1) == 102);
    CHECK(a(n / 2, n / 2) == 0);
    for (int x = 0; x < n; x++) CHECK(a(x, n - 1) == a(x, 0));   // the bottom row = the top row
    for (int y = n / 2; y + 1 < n; y++) {   // down the middle: never lighter, and no step bigger than a smooth ramp's
        CHECK(a(n / 2, y + 1) >= a(n / 2, y));
        CHECK(a(n / 2, y + 1) - a(n / 2, y) <= 6);
    }
    CHECK(Picture(sw, 1).empty());
}

TEST_CASE("zvig: stretched over a half, the bottom quarter is as dark as the rest of the edge and has no line") {
    const Switches sw;
    const std::vector<std::uint8_t> p = Picture(sw);
    for (const auto& r : {kSide, kStacked}) {
        const auto v = ViewsOf(r, 1920, 1080);
        REQUIRE(v);
        for (const Box& h : v->of) {
            const float cx = h.x + h.w * 0.5f, bottom = h.y + h.h - 0.5f, top = h.y + 0.5f;
            CHECK(Sampled(p, kPictureSize, h, cx, bottom) == doctest::Approx(Sampled(p, kPictureSize, h, cx, top)).epsilon(0.01));
            CHECK(Sampled(p, kPictureSize, h, cx, bottom) > 0.38f);
            // (the quick swap's line: a jump between two rows. Here every row of the bottom quarter is within a step of
            // the next, and the last rows are the darkest)
            for (float y = h.y + h.h * 0.75f; y + 1.0f < h.y + h.h; y += 1.0f)
                CHECK(std::fabs(Sampled(p, kPictureSize, h, cx, y + 1.0f) - Sampled(p, kPictureSize, h, cx, y)) < 0.01f);
            CHECK(Sampled(p, kPictureSize, h, cx, bottom) >= Sampled(p, kPictureSize, h, cx, h.y + h.h * 0.75f));
        }
    }
}

TEST_CASE("zvig: the rings (a Hookshot without pictures): inside the half, to its bottom edge, no overlaps") {
    const Switches sw;
    const auto v = ViewsOf(kSide, 1920, 1080);
    REQUIRE(v);
    for (const Box& h : v->of) {
        const std::vector<Band> bands = Rings(h, sw, 1.0f);
        REQUIRE(!bands.empty());
        float lowest = 0.0f;
        for (std::size_t i = 0; i < bands.size(); i++) {
            CHECK(Inside(bands[i], h));
            lowest = std::max(lowest, bands[i].y1);
            for (std::size_t j = i + 1; j < bands.size(); j++) CHECK_FALSE(Overlap(bands[i], bands[j]));
        }
        CHECK(lowest == h.y + h.h);   // the bottom edge itself
        const float cx = h.x + h.w * 0.5f;
        CHECK(Dark(bands, cx, h.y + h.h - 0.5f) == doctest::Approx(Dark(bands, cx, h.y + 0.5f)));
        CHECK(Dark(bands, cx, h.y + h.h - 0.5f) > 0.36f);
        CHECK(Dark(bands, cx, h.y + h.h * 0.5f) == 0.0f);   // the middle clear
        // every pixel of the outer ring is covered (no gap down the sides and along the bottom)
        for (float y = h.y + 0.5f; y < h.y + h.h; y += 7.0f) {
            CHECK(Dark(bands, h.x + 0.5f, y) > 0.3f);
            CHECK(Dark(bands, h.x + h.w - 0.5f, y) > 0.3f);
        }
        for (float x = h.x + 0.5f; x < h.x + h.w; x += 7.0f) CHECK(Dark(bands, x, h.y + h.h - 0.5f) > 0.3f);
    }
    CHECK(Rings(v->of[0], sw, 0.0f).empty());
    CHECK(Rings({0, 0, 0, 0}, sw, 1.0f).empty());
    Switches b;
    b.base = 40;
    CHECK(Dark(Rings(v->of[0], b, 1.0f), 480, 540) == doctest::Approx(40.0f / 255.0f).epsilon(0.02));
}

TEST_CASE("zvig: the fade") {
    Fade f;
    CHECK(f.Step(true, 1000, 120) == 0.0f);   // the first step notes the time
    CHECK(f.Step(true, 1060, 120) == doctest::Approx(0.5f));
    CHECK(f.Step(true, 1200, 120) == 1.0f);
    CHECK(f.Step(true, 5000, 120) == 1.0f);
    CHECK(f.Step(false, 5060, 120) == doctest::Approx(0.5f));
    CHECK(f.Step(false, 5200, 120) == 0.0f);
    Fade g;
    CHECK(g.Step(true, 0, 0) == 1.0f);   // LICHII_COOP_LOCAL_ZVIG_FADE_MS=0: at once
    CHECK(g.Step(false, 1, 0) == 0.0f);
}

TEST_CASE("zvig: only the half of the player who holds Z, either player, while split") {
    const Switches sw;
    const auto views = ViewsOf(kSide, 1920, 1080);
    REQUIRE(views);
    SUBCASE("player 1 alone: his half only") {
        std::array<Fade, 2> f;
        Step(f, views, true, false, sw, 0);
        const Now n = Step(f, views, true, false, sw, 500);
        CHECK(n.fade[0] == 1.0f);
        CHECK(n.fade[1] == 0.0f);
        for (const Band& b : Rings(n.views->of[0], sw, n.fade[0])) CHECK(b.x1 <= 960.0f);   // never over her half
    }
    SUBCASE("player 2 alone: her half only") {
        std::array<Fade, 2> f;
        Step(f, views, false, true, sw, 0);
        const Now n = Step(f, views, false, true, sw, 500);
        CHECK(n.fade[0] == 0.0f);
        CHECK(n.fade[1] == 1.0f);
        for (const Band& b : Rings(n.views->of[1], sw, n.fade[1])) CHECK(b.x0 >= 960.0f);
    }
    SUBCASE("both") {
        std::array<Fade, 2> f;
        Step(f, views, true, true, sw, 0);
        const Now n = Step(f, views, true, true, sw, 500);
        CHECK(n.fade[0] == 1.0f);
        CHECK(n.fade[1] == 1.0f);
    }
    SUBCASE("switched off per player, or all") {
        std::array<Fade, 2> f;
        Switches p1off = sw;
        p1off.p1 = false;
        Step(f, views, true, true, p1off, 0);
        const Now n = Step(f, views, true, true, p1off, 500);
        CHECK(n.fade[0] == 0.0f);
        CHECK(n.fade[1] == 1.0f);
        std::array<Fade, 2> g;
        Switches off = sw;
        off.on = false;
        Step(g, views, true, true, off, 0);
        const Now m = Step(g, views, true, true, off, 500);
        CHECK(m.fade == std::array<float, 2>{0.0f, 0.0f});
    }
    SUBCASE("the picture whole (menu, pause, cutscene, title): nothing, and no fade left over after") {
        std::array<Fade, 2> f;
        Step(f, views, true, false, sw, 0);
        CHECK(Step(f, views, true, false, sw, 500).fade[0] == 1.0f);
        const Now whole = Step(f, std::nullopt, true, false, sw, 510);
        CHECK_FALSE(whole.views);
        CHECK(whole.fade[0] == 0.0f);
        CHECK(Step(f, views, false, false, sw, 2000).fade[0] == 0.0f);
    }
}

TEST_CASE("zvig: player 1's Z from the game's first controller's held word") {
    constexpr std::uint64_t kMain = 0x80020000, kManagerAt = 0x4e92f10, kSlot = 0xb0, kManager = 0x10000, kPad = 0x20000;
    std::uint32_t held = 0;
    const ReadFn read = [&](std::uint64_t a, void* out, std::size_t n) {
        if (a == kMain + kManagerAt && n == 8) return std::memcpy(out, &kManager, 8), true;
        if (a == kManager + kSlot && n == 8) return std::memcpy(out, &kPad, 8), true;
        if (a == kPad + kPadHeld && n == 4) return std::memcpy(out, &held, 4), true;
        return false;
    };
    CHECK_FALSE(P1ZHeld(kMain, kManagerAt, kSlot, read));
    held = kPadZl;
    CHECK(P1ZHeld(kMain, kManagerAt, kSlot, read));
    held = 1u << 5;   // ZR: not Z
    CHECK_FALSE(P1ZHeld(kMain, kManagerAt, kSlot, read));
    held = kPadZl;
    CHECK_FALSE(P1ZHeld(0, kManagerAt, kSlot, read));
    CHECK_FALSE(P1ZHeld(kMain, kManagerAt, kSlot, ReadFn{}));
}

TEST_CASE("zvig: colours as Dear ImGui takes them") {
    CHECK(White(1.0f) == 0xFFFFFFFFu);
    CHECK(White(0.0f) == 0x00FFFFFFu);
    CHECK(Black(1.0f) == 0xFF000000u);
    CHECK(Black(0.4f) == 0x66000000u);
}
