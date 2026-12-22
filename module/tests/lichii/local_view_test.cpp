// Tests for split screen's views (lichii/hook/coop_local_view.h, coop_local_layer.h, coop_local_cam2.h, coop_local_live.h).
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_cam2.h"
#include "coop_local_layer.h"
#include "coop_local_live.h"
#include "coop_local_view.h"

using CoopLocalView::Rect;
using CoopLocalView::Views;
using CoopLocalView::Want;
using CoopLocalLayout::Split;

namespace {

constexpr std::uint64_t kBase = 0x80020000;
constexpr std::uint64_t kRendererAt = 0x9000000;
constexpr std::uint64_t kArray = 0x9100000;
constexpr std::uint64_t kLayer = 0x9200000;
constexpr std::uint64_t kProjection = 0x9300000;

// Guest memory, byte by byte; anything never set is unmapped.
struct Game {
    std::map<std::uint64_t, std::uint8_t> bytes;
    std::vector<std::string> log;
    int writes = 0;

    void Put(std::uint64_t a, const void* in, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) bytes[a + i] = static_cast<const std::uint8_t*>(in)[i];
    }
    template <class T> void Set(std::uint64_t a, T v) { Put(a, &v, sizeof v); }
    template <class T> T Get(std::uint64_t a) const {
        T v{};
        for (std::size_t i = 0; i < sizeof v; i++) reinterpret_cast<std::uint8_t*>(&v)[i] = bytes.at(a + i);
        return v;
    }
    bool Read(std::uint64_t a, void* out, std::size_t n) const {
        for (std::size_t i = 0; i < n; i++) {
            const auto it = bytes.find(a + i);
            if (it == bytes.end()) return false;
            static_cast<std::uint8_t*>(out)[i] = it->second;
        }
        return true;
    }
    Game() {
        Set<std::uint64_t>(kBase + CoopLocalView::kRenderer, kRendererAt);
        Set<std::uint32_t>(kRendererAt + CoopLocalView::kLayerCount, 32);
        Set<std::uint64_t>(kRendererAt + CoopLocalView::kLayerArray, kArray);
        Set<std::uint64_t>(kArray, kLayer);
        Set(kLayer + CoopLocalView::kLayerRect, Rect{0, 0, 1280, 720});
        Set<std::uint64_t>(kLayer + CoopLocalView::kLayerProjection, kProjection);
        Set<std::uint8_t>(kProjection + CoopLocalView::kProjectionDirty, 0);
        Set<float>(kProjection + CoopLocalView::kProjectionRatio, 1280.0f / 720.0f);
    }
    CoopLocalView::Memory Memory() {
        CoopLocalView::Memory m;
        m.main_base = [] { return kBase; };
        m.read = [this](std::uint64_t a, void* out, std::size_t n) { return Read(a, out, n); };
        m.write = [this](std::uint64_t a, const void* in, std::size_t n) {
            if (!Read(a, std::vector<std::uint8_t>(n).data(), n)) return false;
            Put(a, in, n);
            writes++;
            return true;
        };
        m.log = [this](const std::string& line) { log.push_back(line); };
        return m;
    }
    Rect LayerRect() const { return Get<Rect>(kLayer + CoopLocalView::kLayerRect); }
    float Ratio() const { return Get<float>(kProjection + CoopLocalView::kProjectionRatio); }
};

}  // namespace

TEST_CASE("local views: one player writes nothing, two side by side put player 1 in the left half, as the game's node does") {
    Game g;
    Views views(g.Memory());
    views.Step(Want{1, Split::Side});
    views.Step(Want{0, Split::Side});
    CHECK(g.writes == 0);
    views.Step(Want{2, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 640, 720});
    CHECK(g.Ratio() == doctest::Approx(640.0 / 720.0));
    CHECK(g.Get<std::uint8_t>(kProjection + CoopLocalView::kProjectionDirty) == 1);
    const int writes = g.writes;
    views.Step(Want{2, Split::Side});   // (already right: nothing written)
    CHECK(g.writes == writes);
}

TEST_CASE("local views: stacked, quarters, the game setting it back, and the whole picture given back once") {
    Game g;
    Views views(g.Memory());
    views.Step(Want{2, Split::Stacked});
    CHECK(g.LayerRect() == Rect{0, 0, 1280, 360});
    CHECK(g.Ratio() == doctest::Approx(1280.0 / 360.0));
    views.Step(Want{4, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 640, 360});
    // A scene sets its own viewport back: put back the next frame.
    g.Set(kLayer + CoopLocalView::kLayerRect, Rect{0, 0, 1280, 720});
    views.Step(Want{4, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 640, 360});
    // Local co-op off: the whole picture again, then nothing more is written.
    views.Step(Want{0, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 1280, 720});
    CHECK(g.Ratio() == doctest::Approx(1280.0 / 720.0));
    const int writes = g.writes;
    views.Step(Want{0, Split::Side});
    views.Step(Want{1, Split::Side});
    CHECK(g.writes == writes);
}

TEST_CASE("local views: the whole picture follows the game while nobody splits, a new layer, no layer, a broken rect") {
    Game g;
    Views views(g.Memory());
    g.Set(kLayer + CoopLocalView::kLayerRect, Rect{0, 0, 1920, 1080});   // (the game's own picture size)
    views.Step(Want{1, Split::Side});
    views.Step(Want{2, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 960, 1080});
    REQUIRE(views.Whole().has_value());
    CHECK(*views.Whole() == Rect{0, 0, 1920, 1080});
    // A new world layer (a reload): its own rect is its whole picture.
    constexpr std::uint64_t kOther = 0x9400000;
    g.Set(kOther + CoopLocalView::kLayerRect, Rect{0, 0, 1280, 720});
    g.Set<std::uint64_t>(kOther + CoopLocalView::kLayerProjection, 0);   // (no projection yet: the rect alone)
    g.Set<std::uint64_t>(kArray, kOther);
    views.Step(Want{2, Split::Side});
    CHECK(g.Get<Rect>(kOther + CoopLocalView::kLayerRect) == Rect{0, 0, 640, 720});
    // No layer, or a rect that is not a rect: nothing written.
    g.Set<std::uint64_t>(kArray, 0);
    const int writes = g.writes;
    views.Step(Want{2, Split::Side});
    g.Set<std::uint64_t>(kArray, kOther);
    g.Set(kOther + CoopLocalView::kLayerRect, Rect{0, 0, 0, 0});
    views.Step(Want{2, Split::Side});
    CHECK(g.writes == writes);
}

// ---- coop_local_layer.h (step 3b research) ----

namespace {
template <class T> T At(const std::vector<std::uint8_t>& b, std::size_t at) {
    T v{};
    std::memcpy(&v, b.data() + at, sizeof v);
    return v;
}
}  // namespace

TEST_CASE("local layer: the maker's and the binder's descriptors are the game's own") {
    constexpr std::uint64_t at = 0x5000, main = kBase;
    const auto m = CoopLocalLayer::MakerDescriptor(at, main, 0x7777);
    REQUIRE(m.size() == 0x128);
    CHECK(At<std::uint64_t>(m, 0x00) == 0x7777);
    CHECK(At<std::uint64_t>(m, 0x08) == at + 0x28);
    CHECK(At<std::uint32_t>(m, 0x10) == 1);
    CHECK(At<std::uint64_t>(m, 0x18) == main + 0x3f085b5);
    CHECK(At<std::uint8_t>(m, 0x20) == 1);
    CHECK(At<std::uint64_t>(m, 0x28) == main + 0x3dc7946);
    for (std::size_t i = 0x30; i < m.size(); i++) CHECK(m[i] == 0);
    const auto b = CoopLocalLayer::BindDescriptor(at);
    REQUIRE(b.size() == 0x180);
    CHECK(At<std::uint64_t>(b, 0x00) == 0);
    CHECK(At<std::uint64_t>(b, 0x08) == 1);
    CHECK(At<std::uint8_t>(b, 0x10) == 1);
    for (const std::size_t s : {0x18u, 0x48u, 0x78u, 0xa8u}) {
        CHECK(At<std::uint64_t>(b, s) == at + s + 0xc);
        CHECK(At<std::uint32_t>(b, s + 8) == 0x20);
        CHECK(b[s + 0xc] == 0);
    }
    for (std::size_t i = 0xd8; i < b.size(); i++) CHECK(b[i] == 0);
}

TEST_CASE("local layer: the camera matrix maps the eye to the origin and the target straight ahead") {
    const CoopLocalLayer::Vec3 eye{1, 3, 6}, target{1, 1, 0};
    const auto m = CoopLocalLayer::LookAt(eye, target);
    const auto apply = [&](const CoopLocalLayer::Vec3& p, int r) {
        return m[r * 4] * p.x + m[r * 4 + 1] * p.y + m[r * 4 + 2] * p.z + m[r * 4 + 3];
    };
    for (int r = 0; r < 3; r++) CHECK(apply(eye, r) == doctest::Approx(0.0).epsilon(1e-5));
    // The target is in front: x 0, y 0, z = -distance (the back row points from the target to the eye).
    CHECK(apply(target, 0) == doctest::Approx(0.0).epsilon(1e-5));
    CHECK(apply(target, 1) == doctest::Approx(0.0).epsilon(1e-5));
    CHECK(apply(target, 2) == doctest::Approx(-std::sqrt(40.0)).epsilon(1e-5));
}

TEST_CASE("local layer: one try, after 5 s in play, and nothing without the calls") {
    Game g;
    int calls = 0;
    CoopLocalLayer::Game game;
    game.main_base = [] { return kBase; };
    game.read = [&g](std::uint64_t a, void* out, std::size_t n) { return g.Read(a, out, n); };
    game.write = [&g](std::uint64_t a, const void* in, std::size_t n) { g.Put(a, in, n); return true; };
    std::vector<std::string> log;
    game.log = [&log](const std::string& s) { log.push_back(s); };
    CoopLocalLayer::Second second(game);
    const std::array<float, 3> here{0, 0, 0};
    for (int i = 0; i < 400; i++) second.Step(here);   // (no calls set: nothing)
    CHECK(log.empty());
    second.Set([](const std::vector<std::uint8_t>&) { return std::uint64_t{0x6000}; },
               [&calls](std::uint64_t, const std::array<std::uint64_t, 8>&) -> std::optional<std::uint64_t> {
                   calls++;
                   return std::nullopt;
               });
    for (int i = 0; i < 299; i++) second.Step(here);
    CHECK(log.empty());
    second.Step(std::nullopt);   // (out of play: no count)
    CHECK(log.empty());
    second.Step(here);
    REQUIRE_FALSE(log.empty());   // (no owner in this memory: said, and not made)
    CHECK(log.back().find("not made") != std::string::npos);
    const std::size_t said = log.size();
    for (int i = 0; i < 400; i++) second.Step(here);
    CHECK(log.size() == said);
    CHECK(calls == 0);
    CHECK(second.Layer() == 0);
}

TEST_CASE("local layer: a second layer is attached to the world's scene renderer, or left out when it has no free slot") {
    // The world layer (id 0) at kLayer with its renderer at 0x9500000; a second layer at 0x9600000. The fake attach
    // (main+0xdb8a60) gives slot 1 when the renderer has two slots, else -1, and stores both as the game's does.
    for (const int slots : {2, 1}) {
        Game g;
        constexpr std::uint64_t kRenderer2 = 0x9500000, kSecond = 0x9600000;
        g.Set<std::uint64_t>(kLayer + CoopLocalLayer::kLayerRenderer, kRenderer2);
        g.Set<std::int8_t>(kLayer + CoopLocalLayer::kLayerSlot, 0);
        g.Set<std::uint64_t>(kSecond + CoopLocalLayer::kLayerRenderer, 0);
        g.Set<std::int8_t>(kSecond + CoopLocalLayer::kLayerSlot, -1);
        CoopLocalLayer::Game game;
        game.main_base = [] { return kBase; };
        game.read = [&g](std::uint64_t a, void* out, std::size_t n) { return g.Read(a, out, n); };
        game.write = [&g](std::uint64_t a, const void* in, std::size_t n) { g.Put(a, in, n); return true; };
        std::vector<std::string> log;
        game.log = [&log](const std::string& s) { log.push_back(s); };
        std::vector<std::array<std::uint64_t, 8>> calls;
        CoopLocalLayer::Second second(game);
        second.SetAttach(true);
        second.Set([](const std::vector<std::uint8_t>&) { return std::uint64_t{0}; },
                   [&](std::uint64_t fn, const std::array<std::uint64_t, 8>& x) -> std::optional<std::uint64_t> {
                       CHECK(fn == kBase + CoopLocalLayer::kAttach);
                       calls.push_back(x);
                       const std::int8_t slot = slots >= 2 ? 1 : -1;
                       g.Set<std::int8_t>(x[0] + CoopLocalLayer::kLayerSlot, slot);
                       g.Set<std::uint64_t>(x[0] + CoopLocalLayer::kLayerRenderer, x[1]);
                       return std::uint64_t{0};
                   });
        const int got = second.Attach(kSecond);
        REQUIRE(calls.size() == 1);
        CHECK(calls[0][0] == kSecond);
        CHECK(calls[0][1] == kRenderer2);
        if (slots >= 2) {
            CHECK(got == 1);
            CHECK(g.Get<std::uint64_t>(kSecond + CoopLocalLayer::kLayerRenderer) == kRenderer2);
            CHECK(second.Attach(kSecond) == 1);   // (already: not called again)
            CHECK(calls.size() == 1);
        } else {
            CHECK(got == -1);   // (undone: never drawn with the first layer's slot)
            CHECK(g.Get<std::uint64_t>(kSecond + CoopLocalLayer::kLayerRenderer) == 0);
            CHECK(g.Get<std::int8_t>(kSecond + CoopLocalLayer::kLayerSlot) == -1);
            CHECK(log.back().find("HOS_COOP_SPLIT_VIEWS") != std::string::npos);
        }
        // Switched off: not tried.
        second.SetAttach(false);
        CHECK(second.Attach(kSecond + 0x1000) == -2);
    }
    CHECK(CoopLocalLayer::AttachOn(nullptr));
    CHECK_FALSE(CoopLocalLayer::AttachOn("0"));
}

// ---- Player 2's own camera (coop_local_cam2.h) ---------------------------------------------------------------------

namespace {
CoopLocalCam2::Switches SwitchesWith(std::map<std::string, std::string> env) {
    return CoopLocalCam2::Switches::FromEnv([env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}
double YawOfLook(const CoopLocalCam2::Look& l) { return std::atan2(l.eye[0] - l.target[0], l.eye[2] - l.target[2]); }
double Flat(const CoopLocalCam2::Look& l) { return std::hypot(l.eye[0] - l.target[0], l.eye[2] - l.target[2]); }
}  // namespace

TEST_CASE("player 2 camera: every part has its own off-switch, all on by default") {
    const auto d = SwitchesWith({});
    CHECK(d.cam);
    CHECK(d.view2);
    CHECK(d.layout);
    CHECK(d.stick);
    CHECK(d.turn);
    CHECK(d.turn_sign == 1);
    CHECK(d.full_rom);
    CHECK(d.distance == doctest::Approx(3.5));
    CHECK(d.distance_adult == doctest::Approx(4.0));
    CHECK(d.pitch_deg == doctest::Approx(10.0));
    CHECK(d.clear == doctest::Approx(0.0));
    const auto legacy = SwitchesWith({{"LICHII_COOP_LOCAL_CAM2_FULL_ROM", "0"}});
    CHECK_FALSE(legacy.full_rom);
    CHECK(legacy.distance == doctest::Approx(2.5));
    CHECK(legacy.pitch_deg == doctest::Approx(18.0));
    CHECK(legacy.clear == doctest::Approx(2.5));
    CHECK_FALSE(SwitchesWith({{"LICHII_COOP_LOCAL_CAM2", "0"}}).cam);
    CHECK_FALSE(SwitchesWith({{"LICHII_COOP_LOCAL_VIEW2", "0"}}).view2);
    CHECK_FALSE(SwitchesWith({{"LICHII_COOP_LOCAL_LAYOUT", "0"}}).layout);
    CHECK_FALSE(SwitchesWith({{"LICHII_COOP_LOCAL_CAM2_STICK", "0"}}).stick);
    CHECK_FALSE(SwitchesWith({{"LICHII_COOP_LOCAL_CAM2_TURN", "0"}}).turn);
    CHECK(SwitchesWith({{"LICHII_COOP_LOCAL_CAM2", "1"}}).cam);
    CHECK(SwitchesWith({{"LICHII_COOP_LOCAL_TURN_SIGN", "-1"}}).turn_sign == -1);
    CHECK(SwitchesWith({{"LICHII_COOP_LOCAL_TURN_SIGN", "2"}}).turn_sign == 1);
    CHECK(SwitchesWith({{"LICHII_COOP_LOCAL_CAM2_DIST", "6"}}).distance == doctest::Approx(6.0));
    CHECK(SwitchesWith({{"LICHII_COOP_LOCAL_CAM2_DIST", "0.2"}}).distance == doctest::Approx(3.5));
    CHECK(SwitchesWith({{"LICHII_COOP_LOCAL_CAM2_DIST", "40"}}).distance == doctest::Approx(3.5));
    CHECK(SwitchesWith({{"LICHII_COOP_LOCAL_CAM2_PITCH", "25"}}).pitch_deg == doctest::Approx(25.0));
    CHECK(SwitchesWith({{"LICHII_COOP_LOCAL_CAM2_PITCH", "80"}}).pitch_deg == doctest::Approx(10.0));
}

TEST_CASE("player 2 camera: it frames player 2's Link from behind, as player 1's camera looks at first") {
    CoopLocalCam2::Driver d(SwitchesWith({}));
    CoopLocalCam2::In in;
    CHECK_FALSE(d.Step(in).look);   // (player 2 not in play: no camera)
    in.feet = CoopLocalCam2::Vec3{10, 0, -5};
    in.game_yaw = 0.7;
    const auto o = d.Step(in);
    REQUIRE(o.look);
    CHECK(o.look->target[0] == doctest::Approx(10.0));
    CHECK(o.look->target[1] == doctest::Approx(1.1));   // (a child's height)
    CHECK(o.look->target[2] == doctest::Approx(-5.0));
    CHECK(YawOfLook(*o.look) == doctest::Approx(0.7));
    // (RC3.0.2 P1-parity defaults: child 3.5 m, 10 deg above level, clear=0)
    const double p10 = 10.0 * CoopLocalSplit::kPi / 180.0;
    CHECK(Flat(*o.look) == doctest::Approx(3.5 * std::cos(p10)));
    CHECK(o.look->eye[1] == doctest::Approx(1.1 + 3.5 * std::sin(p10)));
    CHECK(o.look->eye[1] > o.look->target[1]);   // (above it)
    CHECK(o.turn == doctest::Approx(0.0).epsilon(1e-6));   // (same yaw as the game camera: no turn)
    // An adult's target is higher; the camera follows a Link that moves away.
    in.adult = true;
    in.feet = CoopLocalCam2::Vec3{10, 0, -5};
    for (int i = 0; i < 60; i++) d.Step(in);
    CHECK(d.Step(in).look->target[1] == doctest::Approx(1.5).epsilon(1e-3));
    in.feet = CoopLocalCam2::Vec3{30, 0, -5};
    CoopLocalCam2::Out late;
    for (int i = 0; i < 60; i++) late = d.Step(in);   // (2 s: the spring has caught up)
    CHECK(late.look->target[0] == doctest::Approx(30.0).epsilon(1e-3));
    // Out of play: none, and the next start is fresh.
    in.feet.reset();
    CHECK_FALSE(d.Step(in).look);
    CHECK(d.Step(in).turn == 0.0f);
}

TEST_CASE("player 2 camera: it swings behind a walking Link, and its turn makes the stick its own") {
    CHECK(CoopLocalCam2::HeadingYaw(0, -1) == doctest::Approx(0.0));   // (walking down -z: behind is +z, yaw 0)
    CHECK(CoopLocalCam2::HeadingYaw(1, 0) == doctest::Approx(-CoopLocalSplit::kPi / 2));
    CoopLocalCam2::Driver d(SwitchesWith({}));
    CoopLocalCam2::In in;
    in.game_yaw = 0.0;
    in.feet = CoopLocalCam2::Vec3{0, 0, 0};
    d.Step(in);
    // Walk +x for 4 s at 3 m/s (sticks at rest): after the 1 s rest the camera turns behind (yaw -pi/2).
    CoopLocalCam2::Out o;
    for (int i = 1; i <= 120; i++) {
        in.feet = CoopLocalCam2::Vec3{0.1 * i, 0, 0};
        o = d.Step(in);
    }
    REQUIRE(o.look);
    CHECK(YawOfLook(*o.look) == doctest::Approx(-CoopLocalSplit::kPi / 2).epsilon(1e-3));
    // The walk turn: its camera's yaw minus the game camera's.
    CHECK(o.turn == doctest::Approx(-CoopLocalSplit::kPi / 2).epsilon(1e-3));
    CoopLocalCam2::Driver neg(SwitchesWith({{"LICHII_COOP_LOCAL_TURN_SIGN", "-1"}}));
    CoopLocalCam2::Driver none(SwitchesWith({{"LICHII_COOP_LOCAL_CAM2_TURN", "0"}}));
    in.feet = CoopLocalCam2::Vec3{0, 0, 0};
    in.game_yaw = 0.5;
    CoopLocalCam2::In first = in;
    first.game_yaw = 0.0;   // (they start at yaw 0, then the game camera turns to 0.5)
    neg.Step(first), none.Step(first);
    CHECK(neg.Step(in).turn == doctest::Approx(0.5).epsilon(1e-6));
    CHECK(none.Step(in).turn == 0.0f);
    in.game_yaw.reset();   // (the game camera not seen yet: no turn)
    CHECK(neg.Step(in).turn == 0.0f);
}

TEST_CASE("player 2 camera: its right stick turns it, ZL puts it behind the way it walked, each with an off-switch") {
    for (const bool stick_on : {true, false}) {
        CoopLocalCam2::Driver d(stick_on ? SwitchesWith({}) : SwitchesWith({{"LICHII_COOP_LOCAL_CAM2_STICK", "0"}}));
        CoopLocalCam2::In in;
        in.game_yaw = 0.0;
        in.feet = CoopLocalCam2::Vec3{0, 0, 0};
        in.sticks = std::array<std::int32_t, 4>{0, 0, 32767, 0};   // (right stick full right)
        CoopLocalCam2::Out o;
        for (int i = 0; i < 10; i++) o = d.Step(in);   // (1/3 s at 2.8 rad/s: about -0.93 rad)
        if (stick_on) CHECK(YawOfLook(*o.look) == doctest::Approx(-2.8 / 3.0).epsilon(0.05));
        else CHECK(YawOfLook(*o.look) == doctest::Approx(0.0));
        // Walk -x a moment (heading yaw +pi/2), then stand and press ZL: the camera goes behind that walk.
        in.sticks = std::array<std::int32_t, 4>{0, 0, 0, 0};
        in.feet = CoopLocalCam2::Vec3{-0.1, 0, 0};
        d.Step(in);
        in.buttons = CoopLocalCam2::kButtonZl;
        o = d.Step(in);
        in.buttons = 0;
        for (int i = 0; i < 10; i++) o = d.Step(in);
        if (stick_on) CHECK(YawOfLook(*o.look) == doctest::Approx(CoopLocalSplit::kPi / 2).epsilon(1e-3));
        else CHECK(YawOfLook(*o.look) == doctest::Approx(0.0));
    }
}

TEST_CASE("player 2 camera: switched off, no camera, so the layer keeps the research one") {
    CoopLocalCam2::Driver d(SwitchesWith({{"LICHII_COOP_LOCAL_CAM2", "0"}}));
    CoopLocalCam2::In in;
    in.feet = CoopLocalCam2::Vec3{1, 2, 3};
    in.game_yaw = 0.3;
    const auto o = d.Step(in);
    CHECK_FALSE(o.look);
    CHECK(o.turn == 0.0f);
}

TEST_CASE("player 2 camera: hos_coop_view2 frames only the second layer's camera, the layout says 2 views only while it is live") {
    constexpr std::uint64_t kCam = 0x115ea054b8;
    CoopLocalCam2::Board b(SwitchesWith({}));
    double eye[3] = {9, 9, 9}, target[3] = {8, 8, 8};
    int out[2] = {0, 7};
    b.Layout(out);
    CHECK(out[0] == 1);
    CHECK(out[1] == 0);
    CHECK(b.Answer(kCam, eye, target) == 0);   // (nothing published)
    const CoopLocalCam2::Look look{{1, 2, 3}, {4, 5, 6}};
    b.Publish(kCam, look, true);
    CHECK(b.Answer(kCam + 8, eye, target) == 0);   // (another view: the game's own)
    CHECK(eye[0] == 9.0);
    CHECK(b.Answer(kCam, eye, target) == 1);
    CHECK(eye[0] == 1.0);
    CHECK(eye[2] == 3.0);
    CHECK(target[1] == 5.0);
    CHECK(b.Answer(kCam, nullptr, target) == 0);
    b.Layout(out);
    CHECK(out[0] == 2);
    CHECK(out[1] == 0);
    const auto calls = b.Take();
    CHECK(calls[0] == 1);
    CHECK(calls[1] == 2);
    CHECK(b.Take()[0] == 0);
    b.Publish(kCam, look, false);   // (a menu or cutscene: one view)
    b.Layout(out);
    CHECK(out[0] == 1);
    CHECK(b.Answer(kCam, eye, target) == 1);   // (its camera is still its own)
    b.Publish(kCam, std::nullopt, true);   // (player 2 gone)
    b.Layout(out);
    CHECK(out[0] == 1);
    CHECK(b.Answer(kCam, eye, target) == 0);
    b.Layout(nullptr);   // (no out: nothing written, no crash)
    // Off-switches.
    CoopLocalCam2::Board no_view2(SwitchesWith({{"LICHII_COOP_LOCAL_VIEW2", "0"}}));
    no_view2.Publish(kCam, look, true);
    CHECK(no_view2.Answer(kCam, eye, target) == 0);
    no_view2.Layout(out);
    CHECK(out[0] == 2);
    CoopLocalCam2::Board no_layout(SwitchesWith({{"LICHII_COOP_LOCAL_LAYOUT", "0"}}));
    no_layout.Publish(kCam, look, true);
    no_layout.Layout(out);
    CHECK(out[0] == 1);
    CHECK(no_layout.Answer(kCam, eye, target) == 1);
}

TEST_CASE("local layer: the second layer's camera follows player 2's own look, or the research one without it") {
    // A made layer: owner and heap globals, a maker that returns the new layer, its camera at +0x78.
    Game g;
    constexpr std::uint64_t kOwnerGlobal = 0x9a00000, kOwnerObj = 0x9a10000, kHeapGlobal = 0x9b00000,
                            kHeapObj = 0x9b10000, kNew = 0x9c00000, kCamera = 0x9d00000;
    g.Set<std::uint64_t>(kBase + CoopLocalLayer::kOwnerSlot, kOwnerGlobal);
    g.Set<std::uint64_t>(kOwnerGlobal, kOwnerObj);
    g.Set<std::uint64_t>(kOwnerObj + 0x38, 0x1234);
    g.Set<std::uint64_t>(kBase + CoopLocalLayer::kHeapSlot, kHeapGlobal);
    g.Set<std::uint64_t>(kHeapGlobal, kHeapObj);
    g.Set<std::uint64_t>(kHeapObj + 0x200, 0x5678);
    g.Set<std::uint64_t>(kArray + 8, 0);   // (id 1 free)
    g.Set(kLayer + 0x58, Rect{0, 0, 1280, 720});
    g.Set<std::uint64_t>(kNew + CoopLocalLayer::kCamera, kCamera);
    g.Set<std::uint64_t>(kNew + CoopLocalView::kLayerProjection, 0);
    CoopLocalLayer::Game game;
    game.main_base = [] { return kBase; };
    game.read = [&g](std::uint64_t a, void* out, std::size_t n) { return g.Read(a, out, n); };
    game.write = [&g](std::uint64_t a, const void* in, std::size_t n) { g.Put(a, in, n); return true; };
    std::vector<std::string> log;
    game.log = [&log](const std::string& s) { log.push_back(s); };
    CoopLocalLayer::Second second(game);
    second.SetAttach(false);
    second.Set([](const std::vector<std::uint8_t>&) { return std::uint64_t{0x7000}; },
               [=](std::uint64_t fn, const std::array<std::uint64_t, 8>&) -> std::optional<std::uint64_t> {
                   return fn == kBase + CoopLocalLayer::kMaker ? std::optional<std::uint64_t>{kNew}
                                                              : std::optional<std::uint64_t>{0};
               });
    const std::array<float, 3> here{2, 0, 2};
    for (int i = 0; i < 300; i++) second.Step(here);
    REQUIRE(second.Layer() == kNew);
    CHECK(second.Camera() == kCamera);
    CHECK(second.AttachedSlot() == -2);   // (attach switched off here)
    // Without player 2's look: the research camera, in front of the first Link.
    second.Step(here);
    CHECK(g.Get<double>(kCamera + CoopLocalLayer::kCameraEye) == doctest::Approx(2.0));
    CHECK(g.Get<double>(kCamera + CoopLocalLayer::kCameraEye + 16) == doctest::Approx(8.0));
    // With it: player 2's eye and target, and the log says so once.
    const std::pair<CoopLocalLayer::Vec3, CoopLocalLayer::Vec3> own{{20, 3, 24}, {20, 1, 20}};
    second.Step(here, own);
    second.Step(here, own);
    CHECK(g.Get<double>(kCamera + CoopLocalLayer::kCameraEye) == doctest::Approx(20.0));
    CHECK(g.Get<double>(kCamera + CoopLocalLayer::kCameraEye + 16) == doctest::Approx(24.0));
    CHECK(g.Get<double>(kCamera + CoopLocalLayer::kCameraTarget + 8) == doctest::Approx(1.0));
    int said = 0;
    for (const auto& l : log) said += l.find("follows player 2") != std::string::npos;
    CHECK(said == 1);
    // The matrix's translation puts player 2's eye at the origin.
    const float m0[4] = {g.Get<float>(kCamera + 8), g.Get<float>(kCamera + 12), g.Get<float>(kCamera + 16),
                         g.Get<float>(kCamera + 20)};
    CHECK(m0[0] * 20.0 + m0[1] * 3.0 + m0[2] * 24.0 + m0[3] == doctest::Approx(0.0).epsilon(1e-4));
}

// ---- (E15) the second layer marked shown, and the live switches (coop_local_live.h) ----

TEST_CASE("local live: the file's lines, unknown keys and bad values skipped") {
    const auto v = CoopLocalLive::Parse("show1=0\nlayout=1\r\nratio1=1.7778\nnope=3\nshow1x=1\n");
    CHECK(v.show1 == std::optional<bool>{false});
    CHECK(v.layout == std::optional<bool>{true});
    REQUIRE(v.ratio1.has_value());
    CHECK(*v.ratio1 == doctest::Approx(1.7778f));
    const auto bad = CoopLocalLive::Parse("show1=2\nlayout=\nratio1=abc\nratio1=-1");
    CHECK(bad == CoopLocalLive::Values{});
    CHECK(CoopLocalLive::Parse("") == CoopLocalLive::Values{});
}

TEST_CASE("local live: unset keeps the launch's switches, set overrides them, ratio 0 leaves the game's") {
    CoopLocalLive::Board b;
    CHECK(b.Show1(true));
    CHECK_FALSE(b.Show1(false));
    CHECK(b.Layout(true));
    CHECK(b.Ratio1(0.9f) == std::optional<float>{0.9f});
    CHECK(b.Poll(nullptr) == false);   // (no file named: nothing read)
    CHECK(b.Set(CoopLocalLive::Parse("show1=0\nlayout=0\nratio1=0")));
    CHECK_FALSE(b.Set(CoopLocalLive::Parse("show1=0\nlayout=0\nratio1=0")));   // (same values: no change to log)
    CHECK_FALSE(b.Show1(true));
    CHECK_FALSE(b.Layout(true));
    CHECK_FALSE(b.Ratio1(0.9f).has_value());
    b.Set(CoopLocalLive::Parse("ratio1=1.5"));
    CHECK(b.Ratio1(0.9f) == std::optional<float>{1.5f});
    CHECK(b.Show1(true));   // (show1 no longer named: the launch's again)
}

TEST_CASE("local layer: the second layer is marked shown like the first, set again when the game clears it, put back when off") {
    CHECK_FALSE(CoopLocalLayer::Show1On(nullptr));   // (off by default: it froze and crashed the game in R2)
    CHECK(CoopLocalLayer::Show1On("1"));
    CHECK_FALSE(CoopLocalLayer::Show1On("0"));
    const auto s = CoopLocalLayer::Shown({0xc2, 0}, 1);
    CHECK(s.shown == 0xc3);
    CHECK(s.b91 == 1);
    // A made layer (as the follow test), with its bytes as the game leaves them (+0x88 0xc2, +0x91 0) and the first
    // layer's +0x91 = 1.
    Game g;
    constexpr std::uint64_t kOwnerGlobal = 0x9a00000, kOwnerObj = 0x9a10000, kHeapGlobal = 0x9b00000,
                            kHeapObj = 0x9b10000, kNew = 0x9c00000, kCamera = 0x9d00000;
    g.Set<std::uint64_t>(kBase + CoopLocalLayer::kOwnerSlot, kOwnerGlobal);
    g.Set<std::uint64_t>(kOwnerGlobal, kOwnerObj);
    g.Set<std::uint64_t>(kOwnerObj + 0x38, 0x1234);
    g.Set<std::uint64_t>(kBase + CoopLocalLayer::kHeapSlot, kHeapGlobal);
    g.Set<std::uint64_t>(kHeapGlobal, kHeapObj);
    g.Set<std::uint64_t>(kHeapObj + 0x200, 0x5678);
    g.Set<std::uint64_t>(kArray + 8, 0);
    g.Set(kLayer + 0x58, Rect{0, 0, 1280, 720});
    g.Set<std::uint8_t>(kLayer + CoopLocalLayer::kLayerB91, 1);
    g.Set<std::uint64_t>(kNew + CoopLocalLayer::kCamera, kCamera);
    g.Set<std::uint64_t>(kNew + CoopLocalView::kLayerProjection, 0);
    g.Set<std::uint8_t>(kNew + CoopLocalLayer::kLayerShown, 0xc2);
    g.Set<std::uint8_t>(kNew + CoopLocalLayer::kLayerB91, 0);
    CoopLocalLayer::Game game;
    game.main_base = [] { return kBase; };
    game.read = [&g](std::uint64_t a, void* out, std::size_t n) { return g.Read(a, out, n); };
    game.write = [&g](std::uint64_t a, const void* in, std::size_t n) { g.Put(a, in, n); return true; };
    std::vector<std::string> log;
    game.log = [&log](const std::string& line) { log.push_back(line); };
    CoopLocalLayer::Second second(game);
    second.SetAttach(false);
    second.Set([](const std::vector<std::uint8_t>&) { return std::uint64_t{0x7000}; },
               [=](std::uint64_t fn, const std::array<std::uint64_t, 8>&) -> std::optional<std::uint64_t> {
                   return fn == kBase + CoopLocalLayer::kMaker ? std::optional<std::uint64_t>{kNew}
                                                              : std::optional<std::uint64_t>{0};
               });
    const std::array<float, 3> here{2, 0, 2};
    for (int i = 0; i < 300; i++) second.Step(here);
    REQUIRE(second.Layer() == kNew);
    CHECK(g.Get<std::uint8_t>(kNew + CoopLocalLayer::kLayerShown) == 0xc2);   // (not before its first follow)
    second.Step(here);
    CHECK(g.Get<std::uint8_t>(kNew + CoopLocalLayer::kLayerShown) == 0xc2);   // (off by default: left as made)
    CoopLocalLive::Live().Set(CoopLocalLive::Parse("show1=1"));
    second.Step(here);
    CHECK(g.Get<std::uint8_t>(kNew + CoopLocalLayer::kLayerShown) == 0xc3);
    CHECK(g.Get<std::uint8_t>(kNew + CoopLocalLayer::kLayerB91) == 1);
    g.Set<std::uint8_t>(kNew + CoopLocalLayer::kLayerShown, 0xc2);   // (the game clears it)
    second.Step(here);
    CHECK(g.Get<std::uint8_t>(kNew + CoopLocalLayer::kLayerShown) == 0xc3);
    // Switched off live: the bytes as made again; on again: shown.
    CoopLocalLive::Live().Set(CoopLocalLive::Parse("show1=0"));
    second.Step(here);
    CHECK(g.Get<std::uint8_t>(kNew + CoopLocalLayer::kLayerShown) == 0xc2);
    CHECK(g.Get<std::uint8_t>(kNew + CoopLocalLayer::kLayerB91) == 0);
    CoopLocalLive::Live().Set(CoopLocalLive::Parse("show1=1"));
    second.Step(here);
    CHECK(g.Get<std::uint8_t>(kNew + CoopLocalLayer::kLayerShown) == 0xc3);
    CoopLocalLive::Live().Set({});   // (the file emptied: the launch's own, off)
    second.Step(here);
    CHECK(g.Get<std::uint8_t>(kNew + CoopLocalLayer::kLayerShown) == 0xc2);
    int said = 0;
    for (const auto& l : log) said += l.find("marked shown") != std::string::npos;
    CHECK(said == 5);   // (off, on, off, on, off)
}

TEST_CASE("alternate frames: a view's eye from its rows, the near-eye match, every other build player 2's while split") {
    // (a camera at (1, 2, 3) looking down -z, no turn: R = identity, t = -eye)
    const float m[12] = {1, 0, 0, -1, 0, 1, 0, -2, 0, 0, 1, -3};
    const CoopLocalSplit::Vec3 e = CoopLocalSplit::ViewEye(m);
    CHECK(e[0] == doctest::Approx(1.0));
    CHECK(e[1] == doctest::Approx(2.0));
    CHECK(e[2] == doctest::Approx(3.0));
    // (turned 90 degrees about y: rows (0 0 -1), (0 1 0), (1 0 0); t = -R eye)
    const float turned[12] = {0, 0, -1, 3, 0, 1, 0, -2, 1, 0, 0, -1};
    const CoopLocalSplit::Vec3 t = CoopLocalSplit::ViewEye(turned);
    CHECK(t[0] == doctest::Approx(1.0));
    CHECK(t[1] == doctest::Approx(2.0));
    CHECK(t[2] == doctest::Approx(3.0));
    CHECK(CoopLocalSplit::NearEye(e, {1.2, 2.0, 3.2}));
    CHECK_FALSE(CoopLocalSplit::NearEye(e, {1.0, 2.0, 3.6}));
    CHECK_FALSE(CoopLocalSplit::NearEye(e, {std::nan(""), 2.0, 3.0}));
    CoopLocalSplit::AltParity p;
    CHECK(p.Next(true));
    CHECK_FALSE(p.Next(true));
    CHECK(p.Next(true));
    CHECK_FALSE(p.Next(false));   // (a menu: player 1's camera, and the count starts again)
    CHECK_FALSE(p.Next(false));
    CHECK(p.Next(true));
}

TEST_CASE("alternate frames: on by its switch, or unset with the POC renderer's keep, off with the research views") {
    using CoopLocalSplit::AltFrom;
    using W = CoopLocalSplit::AltWhy;
    CHECK(AltFrom(nullptr, nullptr, nullptr, nullptr) == W::off_unset);          // (a plain launch: as before)
    CHECK(AltFrom(nullptr, "1", nullptr, nullptr) == W::on_renderer);            // (the menu's local co-op, POC renderer)
    CHECK(AltFrom("1", nullptr, nullptr, nullptr) == W::on_switch);
    CHECK(AltFrom("on", nullptr, nullptr, nullptr) == W::on_switch);
    CHECK(AltFrom("0", "1", nullptr, nullptr) == W::off_switch);                 // (the switch wins over the renderer)
    CHECK(AltFrom("off", "1", nullptr, nullptr) == W::off_switch);
    CHECK(AltFrom(nullptr, "0", nullptr, nullptr) == W::off_unset);
    CHECK(AltFrom(nullptr, "1", "1", nullptr) == W::off_research);               // (LICHII_COOP_LOCAL_LAYER=1)
    CHECK(AltFrom(nullptr, "1", nullptr, "4") == W::off_research);               // (HOS_COOP_SPLIT_VIEWS=4)
    CHECK(AltFrom(nullptr, "1", "0", "0") == W::on_renderer);
    CHECK(AltFrom(nullptr, "1", nullptr, "") == W::on_renderer);
    CHECK(AltFrom("1", "1", "1", "4") == W::on_switch);                          // (asked outright: on)
    CHECK(CoopLocalSplit::AltOn(W::on_switch));
    CHECK(CoopLocalSplit::AltOn(W::on_renderer));
    CHECK_FALSE(CoopLocalSplit::AltOn(W::off_unset));
    CHECK_FALSE(CoopLocalSplit::AltOn(W::off_switch));
    CHECK_FALSE(CoopLocalSplit::AltOn(W::off_research));
    for (W w : {W::off_unset, W::on_switch, W::off_switch, W::on_renderer, W::off_research})
        CHECK(std::string(CoopLocalSplit::AltText(w)).size() > 4);
}

// ---- Either player works the menus (coop_local_menu_merge.h) ----
#include "coop_local_menu_merge.h"

TEST_CASE("menu merge: switches, both on unless set to 0") {
    const auto with = [](std::map<std::string, std::string> env) {
        return CoopLocalMenuMerge::Switches::FromEnv([env](const char* n) -> const char* {
            const auto it = env.find(n);
            return it == env.end() ? nullptr : it->second.c_str();
        });
    };
    CHECK(with({}).merge);
    CHECK(with({}).frozen);
    CHECK_FALSE(with({{"LICHII_COOP_LOCAL_PAUSE_MERGE", "0"}}).merge);
    CHECK_FALSE(with({{"LICHII_COOP_LOCAL_FROZEN", "0"}}).frozen);
    CHECK(with({{"LICHII_COOP_LOCAL_PAUSE_MERGE", "1"}}).merge);
}

TEST_CASE("menu merge: a frozen world is no gameplay view for a while, with a Link in play") {
    using CoopLocalMenuMerge::Frozen;
    CHECK_FALSE(Frozen(1000, 0, true));      // (no view built yet: not known)
    CHECK_FALSE(Frozen(1000, 900, true));    // (100 ms: still playing)
    CHECK(Frozen(1000, 1000 - CoopLocalMenuMerge::kFrozenMs, true));
    CHECK_FALSE(Frozen(5000, 1000, false));  // (no Link: the title)
}

TEST_CASE("menu merge: when player 2's pad goes into player 1's") {
    using CoopLocalMenuMerge::MergeNow;
    const CoopLocalMenuMerge::Switches on{};
    CHECK(MergeNow(on, true, true, false, false));     // (a menu canvas)
    CHECK(MergeNow(on, true, false, true, false));     // (the pause: frozen)
    CHECK_FALSE(MergeNow(on, true, false, true, true));   // (a frozen cutscene or talk: its talker's own)
    CHECK_FALSE(MergeNow(on, false, true, true, false));  // (no extra player)
    CHECK_FALSE(MergeNow(on, true, false, false, false)); // (plain play)
    CoopLocalMenuMerge::Switches off_merge{};
    off_merge.merge = false;
    CHECK_FALSE(MergeNow(off_merge, true, true, true, false));
    CoopLocalMenuMerge::Switches off_frozen{};
    off_frozen.frozen = false;
    CHECK_FALSE(MergeNow(off_frozen, true, false, true, false));
    CHECK(MergeNow(off_frozen, true, true, false, false));
}

TEST_CASE("menu merge: buttons ORed, each stick from player 2 only where player 1's rests") {
    std::int32_t p1[4] = {0, 100, 20000, 0};
    const std::int32_t p2[4] = {-30000, 0, 5000, 5000};
    const std::uint64_t b = CoopLocalMenuMerge::Merge(0x1, p1, 0x400, p2);
    CHECK(b == 0x401);
    CHECK(p1[0] == -30000);   // (player 1's left stick rested: player 2's)
    CHECK(p1[1] == 0);
    CHECK(p1[2] == 20000);    // (player 1's right stick is used: kept)
    CHECK(p1[3] == 0);
    std::int32_t still[4] = {0, 0, 0, 0};
    const std::int32_t rest[4] = {100, -100, 0, 0};
    CHECK(CoopLocalMenuMerge::Merge(0, still, 0, rest) == 0);
    CHECK(still[0] == 0);     // (both rest: player 1's)
}
