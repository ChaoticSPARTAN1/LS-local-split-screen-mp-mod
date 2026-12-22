// Tests for smooth-flicker (Smooth by the stamped route): the switch's words, the route pick, the stamp code's gate and
// its jitter, the view manager's plan. No game, no renderer. Credit: ChaoticSPARTAN1.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

#include <doctest/doctest.h>

#include "coop_local_smooth_route.h"
#include "coop_local_view_core.h"
#include "coop_local_viewmgr.h"
#include "coop_local_viewtag.h"

namespace {

using CoopLocalViewMgr::Health;
using CoopLocalViewMgr::PickRoute;
using CoopLocalViewMgr::Route;
using CoopLocalViewMgr::Wants;
using CoopLocalViewTag::Upscaler;
using CoopLocalViewTag::ViewStamp;

Wants With(CoopLocalViewMgr::Upscaler u, Wants::Mode m = Wants::Mode::Auto) {
    Wants w;
    w.upscaler = u, w.mode = m;
    return w;
}
Health H(bool stamping, bool smooth_alt, bool native_capable = false, bool auto_full = false) {
    Health h;
    h.poc = true, h.stamping = stamping, h.smooth_alt = smooth_alt;
    h.native_capable = native_capable, h.auto_full = auto_full;
    return h;
}
// A ready report of a renderer with the smooth-flicker half (smooth_views 1); `smooth_views` 0: an older renderer (the
// byte was reserved, 0) or RX_VK_SPLIT_SMOOTH_ALT=0.
HosCoopViewReport Ready(int phases = 0, bool smooth_views = true) {
    HosCoopViewReport r{};
    r.size = sizeof r, r.version = HOS_COOP_VIEW_STATE_VERSION;
    r.ready = 1, r.why = HOS_COOP_VIEW_WHY_READY;
    r.smooth_views = smooth_views ? 1 : 0;
    r.out_w = 1920, r.out_h = 1080;
    r.render_w[0] = r.render_w[1] = 768, r.render_h[0] = r.render_h[1] = 864;
    r.phases[0] = r.phases[1] = static_cast<std::uint8_t>(phases);
    return r;
}
ViewStamp::BuildIn In(int player) {
    ViewStamp::BuildIn in;
    in.player = player, in.wish = true, in.has_eye = true;
    in.eye[0] = 1.0, in.eye[1] = 1.0, in.eye[2] = 2.0;
    in.ratio = 960.0f / 1080.0f;
    in.out_w = 1920, in.out_h = 1080;
    return in;
}
void Configure(ViewStamp& s, bool smooth_alt) {
    ViewStamp::Config c;
    c.smooth_alt = smooth_alt;
    s.Configure(c);
}

}  // namespace

TEST_SUITE("smooth by the stamped route") {

TEST_CASE("SR1 the switch: unset, empty and alt are on, poc and 0 are off") {
    CHECK(CoopLocalSmoothRoute::From(nullptr));
    CHECK(CoopLocalSmoothRoute::From(""));
    CHECK(CoopLocalSmoothRoute::From("alt"));
    CHECK(CoopLocalSmoothRoute::From("1"));
    CHECK_FALSE(CoopLocalSmoothRoute::From("poc"));
    CHECK_FALSE(CoopLocalSmoothRoute::From("0"));
    // (the view core reads it with the others)
    const auto sw = CoopLocalViewCore::Switches::FromEnv([](const char* n) -> const char* {
        return std::string_view(n) == "LICHII_COOP_LOCAL_SMOOTH_ROUTE" ? "poc" : nullptr;
    });
    CHECK_FALSE(sw.smooth_alt);
    CHECK(CoopLocalViewCore::Switches::FromEnv([](const char*) -> const char* { return nullptr; }).smooth_alt);
}

TEST_CASE("SR2 the pick: Smooth takes the stamped route only with the switch AND the renderer's stamping") {
    using U = CoopLocalViewMgr::Upscaler;
    CHECK(PickRoute(With(U::Smooth), H(true, true)) == Route::Alt);
    CHECK(PickRoute(With(U::Smooth), H(true, false)) == Route::Poc);    // (off: as before)
    CHECK(PickRoute(With(U::Smooth), H(false, true)) == Route::Poc);    // (not ready: squeezed, the fall-back)
    CHECK(PickRoute(With(U::Smooth, Wants::Mode::Poc), H(true, true)) == Route::Poc);   // (the row's Poc mode wins)
    CHECK(PickRoute(With(U::Smooth, Wants::Mode::Compat), H(true, true)) == Route::Alt);
    // (FSR 4 unchanged either way)
    CHECK(PickRoute(With(U::Fsr4), H(true, false)) == Route::Alt);
    CHECK(PickRoute(With(U::Fsr4), H(true, true)) == Route::Alt);
    CHECK(PickRoute(With(U::Fsr4), H(false, true)) == Route::Poc);
    Health none;   // (nothing can split: None, with or without the switch)
    none.smooth_alt = true;
    CHECK(PickRoute(With(U::Smooth), none) == Route::None);
}

TEST_CASE("SR2b review B2, Smooth never takes Native, also with the native probe capable in Full and Automatic") {
    using U = CoopLocalViewMgr::Upscaler;
    using M = Wants::Mode;
    // (Smooth, switch on, stamping, native capable: the stamped alternate route, never Native)
    CHECK(PickRoute(With(U::Smooth, M::Full), H(true, true, true)) == Route::Alt);
    CHECK(PickRoute(With(U::Smooth, M::Auto), H(true, true, true, true)) == Route::Alt);    // (Automatic says "full")
    CHECK(PickRoute(With(U::Smooth, M::Auto), H(true, true, true, false)) == Route::Alt);
    CHECK(PickRoute(With(U::Smooth, M::Compat), H(true, true, true)) == Route::Alt);
    CHECK(PickRoute(With(U::Smooth, M::Poc), H(true, true, true)) == Route::Poc);
    // (Smooth, not stamping: squeezed, as before)
    CHECK(PickRoute(With(U::Smooth, M::Full), H(false, true, true)) == Route::Poc);
    // (FSR 4 still takes Native in Full and Automatic "full", with the switch on or off)
    CHECK(PickRoute(With(U::Fsr4, M::Full), H(true, true, true)) == Route::Native);
    CHECK(PickRoute(With(U::Fsr4, M::Auto), H(true, true, true, true)) == Route::Native);
    CHECK(PickRoute(With(U::Fsr4, M::Full), H(true, false, true)) == Route::Native);
    CHECK(PickRoute(With(U::Fsr4, M::Auto), H(true, true, true, false)) == Route::Alt);
    // (the switch off: exactly the old test, Native from stamping whatever the word, e.g. a row change not latched yet)
    CHECK(PickRoute(With(U::Smooth, M::Full), H(true, false, true)) == Route::Native);
    // (a phase 1 research build still shows Native without stamping)
    Health r = H(false, true, true);
    r.research_native = true;
    CHECK(PickRoute(With(U::Smooth, M::Full), r) == Route::Native);
    // (the plan: Smooth in Full mode with a capable probe is a stamped Alt split)
    CoopLocalViewMgr::ViewManager m;
    CoopLocalSignals::Frame f;
    f.local_on = true, f.p2_in_play = true, f.may_split = true, f.game = true, f.out_w = 1920, f.out_h = 1080;
    CoopLocalSignals::Moment none;
    none.whole = false, none.kind = CoopLocalSignals::Moment::Kind::none;
    CoopLocalViewMgr::Plan p{};
    for (int i = 0; i < 12; i++) p = m.Step(f, none, With(U::Smooth, M::Full), H(true, true, true));
    CHECK(p.screen == CoopLocalViewMgr::Screen::Split);
    CHECK(p.route == Route::Alt);
    CHECK(p.stamped);
}

TEST_CASE("SR3 the stamp code's gate: Smooth is stamped only with Config::smooth_alt and a ready report") {
    ViewStamp off;
    off.SetChoice(Upscaler::kSmooth);
    off.Report(Ready());
    off.Tick();
    CHECK_FALSE(off.MayStamp());               // (default Config: Smooth squeezed, as before)
    CHECK_FALSE(off.NoteBuild(In(0)));

    ViewStamp on;
    Configure(on, true);
    on.SetChoice(Upscaler::kSmooth);
    CHECK_FALSE(on.MayStamp());                // (no report yet: the session starts squeezed)
    on.Report(Ready());
    on.Tick();
    CHECK(on.MayStamp());
    CHECK(on.NoteBuild(In(0)));
    CHECK(on.NoteBuild(In(1)));
    std::uint8_t upscaler = 9, unsqueezed = 9;
    float q = 0.0f;
    std::uint32_t stamped[2] = {};
    on.FillState(&upscaler, &unsqueezed, &q, stamped);
    CHECK(upscaler == HOS_COOP_VIEW_UPSCALER_SMOOTH);   // (the renderer is told Smooth: it stretches, no FSR 4)
    CHECK(unsqueezed == 1);
    CHECK(stamped[0] == 1);
    CHECK(stamped[1] == 1);

    HosCoopViewReport not_ready = Ready();         // (the renderer says not ready: squeezed again at the next tick)
    not_ready.ready = 0, not_ready.why = HOS_COOP_VIEW_WHY_OFF;
    on.Report(not_ready);
    on.Tick();
    CHECK_FALSE(on.MayStamp());
    CHECK_FALSE(on.NoteBuild(In(0)));
}

TEST_CASE("SR4 no jitter while Smooth is stamped, the FSR 4 jitter as before when FSR 4 is picked") {
    ViewStamp s;
    Configure(s, true);
    s.SetChoice(Upscaler::kSmooth);
    s.Report(Ready(16));   // (an old renderer, or a report of the frame before, may still ask for phases)
    s.Tick();
    const double eye[3] = {1.0, 1.0, 2.0};
    for (int n = 0; n < 8; n++) {
        REQUIRE(s.NoteBuild(In(0)));
        float r0[4] = {1.35f, 0.0f, 0.0f, 0.0f}, r1[4] = {0.0f, 1.35f * (960.0f / 1080.0f), 0.0f, 0.0f};
        REQUIRE(s.Stamp(eye, r0, r1, nullptr) == ViewStamp::kStamped);
        CHECK(r0[2] == 0.0f);   // (no jitter in x)
        CHECK(std::fabs(r1[2] - CoopLocalViewTag::EncodeP12(0.0f, CoopLocalViewTag::Code(0, n == 0, n + 1))) <= 1e-9f);
    }
    s.SetChoice(Upscaler::kFsr4);
    bool any = false;
    for (int n = 0; n < 8; n++) {
        REQUIRE(s.NoteBuild(In(0)));
        float r0[4] = {1.35f, 0.0f, 0.0f, 0.0f}, r1[4] = {0.0f, 1.35f * (960.0f / 1080.0f), 0.0f, 0.0f};
        REQUIRE(s.Stamp(eye, r0, r1, nullptr) == ViewStamp::kStamped);
        any = any || r0[2] != 0.0f;
    }
    CHECK(any);   // (FSR 4: the reported phases give the jitter back)
}

TEST_CASE("SR5 the plan: a split with Smooth chosen is stamped by the stamped route, and a change of the row stays split") {
    using U = CoopLocalViewMgr::Upscaler;
    CoopLocalViewMgr::ViewManager m;
    CoopLocalSignals::Frame f;
    f.local_on = true, f.p2_in_play = true, f.may_split = true, f.game = true, f.out_w = 1920, f.out_h = 1080;
    CoopLocalSignals::Moment none;
    none.whole = false, none.kind = CoopLocalSignals::Moment::Kind::none;
    CoopLocalViewMgr::Plan p{};
    for (int i = 0; i < 12; i++) p = m.Step(f, none, With(U::Smooth), H(true, true));
    CHECK(p.screen == CoopLocalViewMgr::Screen::Split);
    CHECK(p.route == Route::Alt);
    CHECK(p.stamped);
    const std::uint32_t gen = p.generation;
    p = m.Step(f, none, With(U::Fsr4), H(true, true));   // (Smooth -> FSR 4 on the row: the same plan)
    CHECK(p.screen == CoopLocalViewMgr::Screen::Split);
    CHECK(p.route == Route::Alt);
    CHECK(p.generation == gen);
    p = m.Step(f, none, With(U::Smooth), H(true, false));   // (the switch off: Smooth is the squeezed route, inside the split)
    CHECK(p.screen == CoopLocalViewMgr::Screen::Split);
    CHECK(p.route == Route::Poc);
    CHECK_FALSE(p.stamped);
}

TEST_CASE("SR6 a change of the row from FSR 4 to Smooth keeps the stamping with the switch and ends it without") {
    ViewStamp s;
    Configure(s, true);
    s.SetChoice(Upscaler::kFsr4);
    s.Report(Ready());
    s.Tick();
    REQUIRE(s.MayStamp());
    s.SetChoice(Upscaler::kSmooth);
    CHECK(s.MayStamp());
    ViewStamp off;   // (switch off: Smooth never stamps)
    off.SetChoice(Upscaler::kFsr4);
    off.Report(Ready());
    off.Tick();
    REQUIRE(off.MayStamp());
    off.SetChoice(Upscaler::kSmooth);
    CHECK_FALSE(off.MayStamp());
}

TEST_CASE("SR7 review B1, a renderer that does not take Smooth stamped never gets Smooth stamped, also after FSR 4") {
    // (FSR 4 first: the report is ready because its view contexts exist; then Smooth. smooth_views 0: an older renderer
    //  or RX_VK_SPLIT_SMOOTH_ALT=0. The module must squeeze Smooth, as before, so the renderer's contexts are let go)
    for (const bool smooth_views : {false, true}) {
        ViewStamp s;
        Configure(s, true);
        s.SetChoice(Upscaler::kFsr4);
        s.Report(Ready(16, smooth_views));
        s.Tick();
        REQUIRE(s.MayStamp());   // (FSR 4 stamps with either renderer)
        REQUIRE(s.NoteBuild(In(0)));
        s.SetChoice(Upscaler::kSmooth);
        s.Report(Ready(16, smooth_views));   // (still "ready": an older renderer looks only at the contexts)
        s.Tick();
        CHECK(s.MayStamp() == smooth_views);
        CHECK(s.NoteBuild(In(1)) == smooth_views);
        std::uint8_t upscaler = 9, unsqueezed = 9;
        s.FillState(&upscaler, &unsqueezed, nullptr, nullptr);
        CHECK(upscaler == HOS_COOP_VIEW_UPSCALER_SMOOTH);
        CHECK(unsqueezed == (smooth_views ? 1 : 0));   // (0: the renderer sees the module squeeze, as today)
        s.SetChoice(Upscaler::kFsr4);   // (and FSR 4 again stamps at once)
        CHECK(s.MayStamp());
    }
    // (the view manager then picks the squeezed route for Smooth, in every mode, Native capable or not)
    using U = CoopLocalViewMgr::Upscaler;
    for (const auto mode : {Wants::Mode::Auto, Wants::Mode::Full, Wants::Mode::Compat})
        CHECK(PickRoute(With(U::Smooth, mode), H(false, true, true, true)) == Route::Poc);
    // (a report shorter than today's, from an older renderer, reads smooth_views 0: the module's copy zero-fills)
    HosCoopViewReport r = Ready(0, true);
    HosCoopViewReport copy{};
    r.size = static_cast<std::uint32_t>(offsetof(HosCoopViewReport, smooth_views));
    std::memcpy(static_cast<void*>(&copy), static_cast<const void*>(&r), r.size);
    CHECK(copy.smooth_views == 0);
    ViewStamp old;
    Configure(old, true);
    old.SetChoice(Upscaler::kSmooth);
    old.Report(copy);
    old.Tick();
    CHECK_FALSE(old.MayStamp());
}

}  // TEST_SUITE
