// Tests for the native route's driver (lichii/hook/coop_local_native.h): the probe, the stage file, layer 1's field
// of view, the watchdog. Guest memory is a fake. No game.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_native.h"

using namespace CoopLocalNative;
using CoopLocalViewMgr::Plan;
using CoopLocalViewMgr::Route;
using CoopLocalViewMgr::Screen;

namespace {

// Guest memory, byte by byte; anything never set is unmapped.
struct Fake {
    std::map<std::uint64_t, std::uint8_t> bytes;
    std::vector<std::pair<std::uint64_t, int>> writes;   // (address, size)
    bool fail_writes = false;
    template <class T> void Set(std::uint64_t a, T v) {
        std::uint8_t b[sizeof(T)];
        std::memcpy(b, &v, sizeof v);
        for (std::size_t i = 0; i < sizeof(T); i++) bytes[a + i] = b[i];
    }
    template <class T> std::optional<T> Get(std::uint64_t a) const {
        std::uint8_t b[sizeof(T)];
        for (std::size_t i = 0; i < sizeof(T); i++) {
            const auto it = bytes.find(a + i);
            if (it == bytes.end()) return std::nullopt;
            b[i] = it->second;
        }
        T v;
        std::memcpy(&v, b, sizeof v);
        return v;
    }
    Mem AsMem() {
        Mem m;
        m.r8 = [this](std::uint64_t a) { return Get<std::uint8_t>(a); };
        m.r16 = [this](std::uint64_t a) { return Get<std::uint16_t>(a); };
        m.r32 = [this](std::uint64_t a) { return Get<std::uint32_t>(a); };
        m.r64 = [this](std::uint64_t a) { return Get<std::uint64_t>(a); };
        m.rf32 = [this](std::uint64_t a) { return Get<float>(a); };
        m.w8 = [this](std::uint64_t a, std::uint8_t v) {
            if (fail_writes || !Get<std::uint8_t>(a)) return false;
            Set(a, v), writes.push_back({a, 1});
            return true;
        };
        m.wf32 = [this](std::uint64_t a, float v) {
            if (fail_writes || !Get<float>(a)) return false;
            Set(a, v), writes.push_back({a, 4});
            return true;
        };
        return m;
    }
    bool Wrote(std::uint64_t a) const {
        for (const auto& w : writes)
            if (w.first == a) return true;
        return false;
    }
};

inline constexpr std::uint64_t kRenderer = 0x100000, kLayer0 = 0x200000, kLayer1 = 0x300000, kProj0 = 0x400000,
                               kProj1 = 0x500000, kCamera1 = 0x600000, kSlots = 0x700000;

HosCoopSplitFacts GoodFacts() {
    HosCoopSplitFacts f{};
    f.size = sizeof f;
    f.views = 2;
    f.site_mode = 0;
    f.runs[HOS_COOP_SPLIT_SITE_ENTRY] = 1;
    f.runs[HOS_COOP_SPLIT_SITE_RECORDS] = 40;
    f.raised_renderers = 1;
    f.renderer[0] = kRenderer;
    return f;
}

// A world with two slots, both layers made, layer 1 attached to slot 1 and hidden.
Fake World() {
    Fake m;
    m.Set<std::uint32_t>(kRenderer + kSlotCount, 2);
    m.Set<std::uint32_t>(kRenderer + kViewPoolCapacity, 2);
    m.Set<std::uint32_t>(kRenderer + kViewsThisFrame, 1);
    m.Set<std::uint64_t>(kRenderer + kSlotArray, kSlots);
    for (const std::uint64_t layer : {kLayer0, kLayer1}) {
        m.Set<std::uint64_t>(layer + kLayerRenderer, kRenderer);
        m.Set<std::uint64_t>(layer + kLayerProjection, layer == kLayer0 ? kProj0 : kProj1);
        for (unsigned i = 0; i < 4; i++) m.Set<float>(layer + kLayerRect + 4 * i, i == 2 ? 1280.0f : i == 3 ? 720.0f : 0.0f);
        for (unsigned i = 0; i < 4; i++) m.Set<float>(layer + kLayerWholeRect + 4 * i, i == 2 ? 1280.0f : i == 3 ? 720.0f : 0.0f);
    }
    m.Set<std::uint8_t>(kLayer0 + kLayerSlot, 0);
    m.Set<std::uint8_t>(kLayer1 + kLayerSlot, 1);
    m.Set<std::uint8_t>(kLayer0 + kLayerShown, 1);
    m.Set<std::uint8_t>(kLayer0 + kLayerB91, 1);
    m.Set<std::uint8_t>(kLayer1 + kLayerShown, 0);
    m.Set<std::uint8_t>(kLayer1 + kLayerB91, 0);
    for (const std::uint64_t proj : {kProj0, kProj1}) {
        const bool first = proj == kProj0;
        m.Set<float>(proj + kProjNear, first ? 0.1f : 1.0f);
        m.Set<float>(proj + kProjFar, first ? 12000.0f : 1000.0f);
        m.Set<float>(proj + kProjAngle, first ? 0.9f : 0.5f);
        for (unsigned i = 0; i < 3; i++) m.Set<float>(proj + kProjTrig + 4 * i, 0.0f);
        m.Set<float>(proj + kProjAspect, 16.0f / 9.0f);
        m.Set<std::uint8_t>(proj + kProjDirty, 0);
    }
    return m;
}

Plan NativeSplit() {
    Plan p;
    p.screen = Screen::Split, p.route = Route::Native, p.views = 2, p.stamped = true;
    p.out_w = 2048, p.out_h = 1152;
    p.rect[0] = {0, 0, 1024, 1152};
    p.rect[1] = {1024, 0, 1024, 1152};
    return p;
}
Layers Both() { return {kLayer0, kLayer1, kCamera1}; }

struct Rig {
    Fake mem = World();
    HosCoopSplitFacts facts = GoodFacts();
    bool have_facts = true;
    std::vector<std::string> log;
    Driver driver;
    explicit Rig(Switches sw = {}, std::string stage = {})
        : driver(mem.AsMem(), StageFile(std::move(stage)), sw,
                 [this](HosCoopSplitFacts* out) {
                     if (!have_facts) return false;
                     *out = facts;
                     return true;
                 },
                 [this](const std::string& s) { log.push_back(s); }) {}
    void Frame(const Plan& plan, int views_seen = 2, bool ordinary = true, float p2_fov = 0.0f) {
        driver.Prepare(++frame, Both());
        Driver::ApplyIn in;
        in.ordinary = ordinary, in.p2_fov = p2_fov;
        driver.Apply(plan, frame, in);
        driver.Check(plan, views_seen, 0, frame);
    }
    std::uint64_t frame = 0;
};

std::string TempFile(const char* name) {
    const std::string path = std::string("arch-p1-") + name + ".state";
    std::remove(path.c_str());
    return path;
}
std::string Slurp(const std::string& path) {
    std::string text;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
        char b[512];
        std::size_t n = 0;
        while ((n = std::fread(b, 1, sizeof b, f)) > 0) text.append(b, n);
        std::fclose(f);
    }
    return text;
}

}  // namespace

TEST_CASE("native: the probe is ok only when everything holds") {
    Fake m = World();
    const Mem mem = m.AsMem();
    HosCoopSplitFacts f = GoodFacts();
    CHECK(TakeProbe(mem, kRenderer, &f, true, false).ok());
    CHECK(TakeProbe(mem, kRenderer, &f, false, false).why == Why::off_switch);
    CHECK(TakeProbe(mem, kRenderer, &f, true, true).why == Why::strike);
    CHECK(TakeProbe(mem, kRenderer, nullptr, true, false).why == Why::no_facts);
    {
        HosCoopSplitFacts g = f;
        g.size = 8;   // an older host's smaller answer
        CHECK(TakeProbe(mem, kRenderer, &g, true, false).why == Why::no_facts);
    }
    {
        HosCoopSplitFacts g = f;
        g.views = 0;
        CHECK(TakeProbe(mem, kRenderer, &g, true, false).why == Why::no_boot_flag);
    }
    {
        HosCoopSplitFacts g = f;
        g.runs[HOS_COOP_SPLIT_SITE_ENTRY] = 0;
        CHECK(TakeProbe(mem, kRenderer, &g, true, false).why == Why::site_slots);
    }
    {   // pool mode needs the slot site AND the pool site
        HosCoopSplitFacts g = f;
        g.site_mode = 1;
        g.runs[HOS_COOP_SPLIT_SITE_ENTRY] = 0;
        CHECK(TakeProbe(mem, kRenderer, &g, true, false).why == Why::site_slots);
        g.runs[HOS_COOP_SPLIT_SITE_SLOTS] = 1;
        CHECK(TakeProbe(mem, kRenderer, &g, true, false).why == Why::site_pool);
        g.runs[HOS_COOP_SPLIT_SITE_POOL] = 1;
        CHECK(TakeProbe(mem, kRenderer, &g, true, false).ok());
    }
    {
        HosCoopSplitFacts g = f;
        g.renderer[0] = 0x999;
        CHECK(TakeProbe(mem, kRenderer, &g, true, false).why == Why::other_renderer);
        CHECK(TakeProbe(mem, 0, &f, true, false).why == Why::other_renderer);
    }
    {
        Fake one = World();
        one.Set<std::uint32_t>(kRenderer + kSlotCount, 1);
        CHECK(TakeProbe(one.AsMem(), kRenderer, &f, true, false).why == Why::slots);
        Fake pool = World();
        pool.Set<std::uint32_t>(kRenderer + kViewPoolCapacity, 1);
        CHECK(TakeProbe(pool.AsMem(), kRenderer, &f, true, false).why == Why::view_pool);
        Fake unread = World();
        unread.bytes.erase(kRenderer + kSlotCount);   // a failed read
        CHECK_FALSE(TakeProbe(unread.AsMem(), kRenderer, &f, true, false).ok());
        CHECK_FALSE(TakeProbe(Mem{}, kRenderer, &f, true, false).ok());
    }
}

TEST_CASE("native: there is no input that passes without the records site") {
    Fake m = World();
    const Mem mem = m.AsMem();
    for (std::uint32_t mode = 0; mode < 2; mode++)
        for (std::uint32_t bits = 0; bits < 8; bits++) {
            HosCoopSplitFacts f = GoodFacts();
            f.site_mode = mode;
            f.runs[HOS_COOP_SPLIT_SITE_ENTRY] = bits & 1u ? 5 : 0;
            f.runs[HOS_COOP_SPLIT_SITE_POOL] = bits & 2u ? 5 : 0;
            f.runs[HOS_COOP_SPLIT_SITE_SLOTS] = bits & 4u ? 5 : 0;
            f.runs[HOS_COOP_SPLIT_SITE_RECORDS] = 0;
            CHECK_FALSE(TakeProbe(mem, kRenderer, &f, true, false).ok());
        }
}

TEST_CASE("native: the fov latch") {
    FovLatch l;
    CHECK(l.Step(0.9f, false, 0.0f) == 0.9f);   // before any latch: layer 0's live angle
    CHECK(l.Step(0.9f, true, 0.0f) == 0.9f);    // latched in ordinary play
    CHECK(l.Step(0.6f, false, 0.0f) == 0.9f);   // player 1 targets or aims: view 1 does not zoom
    CHECK(l.Step(0.6f, false, 0.7f) == 0.7f);   // player 2's own value wins
    CHECK(l.Step(1.0f, true, 0.0f) == 1.0f);    // ordinary play again: the latch follows
    l.SceneChanged();
    CHECK(l.Step(0.5f, false, 0.0f) == 0.5f);   // dropped: live until the next ordinary frame
    float trig[3];
    TrigOf(0.9f, trig);
    CHECK(trig[0] == doctest::Approx(std::sin(0.45f)));
    CHECK(trig[1] == doctest::Approx(std::cos(0.45f)));
    CHECK(trig[2] == doctest::Approx(std::tan(0.45f)));
}

TEST_CASE("native: Apply shows slot 1 only with a fresh ok probe, and writes layer 1's rect and projection") {
    Rig r;
    r.Frame(Plan{});   // whole: nothing shown, nothing written
    CHECK_FALSE(r.driver.Shown());
    CHECK(r.driver.Capable());
    CHECK(r.mem.writes.empty());
    r.Frame(NativeSplit());
    CHECK(r.driver.Shown());
    CHECK(*r.mem.Get<std::uint8_t>(kLayer1 + kLayerShown) == 1);
    CHECK(*r.mem.Get<std::uint8_t>(kLayer1 + kLayerB91) == 1);   // as layer 0's
    // layer 1's rect is the right half in the layer's own pixels
    CHECK(*r.mem.Get<float>(kLayer1 + kLayerRect) == 640.0f);
    CHECK(*r.mem.Get<float>(kLayer1 + kLayerRect + 8) == 1280.0f);
    CHECK(*r.mem.Get<float>(kLayer0 + kLayerRect + 8) == 640.0f);
    CHECK(*r.mem.Get<float>(kProj1 + kProjAspect) == doctest::Approx(1024.0f / 1152.0f));
    // near and far follow layer 0 live; the angle is the one latched in ordinary play; the trig floats agree with it
    CHECK(*r.mem.Get<float>(kProj1 + kProjNear) == 0.1f);
    CHECK(*r.mem.Get<float>(kProj1 + kProjFar) == 12000.0f);
    CHECK(*r.mem.Get<float>(kProj1 + kProjAngle) == 0.9f);
    CHECK(*r.mem.Get<float>(kProj1 + kProjTrig) == doctest::Approx(std::sin(0.45f)));
    CHECK(*r.mem.Get<float>(kProj1 + kProjTrig + 8) == doctest::Approx(std::tan(0.45f)));
    CHECK(*r.mem.Get<std::uint8_t>(kProj1 + kProjDirty) == 1);
    // Apply never writes layer 0's ratio (the gameplay view build overwrites it: the ratio hook answers it)
    CHECK_FALSE(r.mem.Wrote(kProj0 + kProjAspect));
    CHECK_FALSE(r.mem.Wrote(kProj0 + kProjDirty));
    CHECK(r.driver.Layer1Camera() == kCamera1);
    // Nothing is written again while nothing changed.
    r.mem.writes.clear();
    r.Frame(NativeSplit());
    CHECK(r.mem.writes.empty());
    // Back to whole: hidden, as the layer was made.
    r.Frame(Plan{});
    CHECK_FALSE(r.driver.Shown());
    CHECK(*r.mem.Get<std::uint8_t>(kLayer1 + kLayerShown) == 0);
    CHECK(*r.mem.Get<std::uint8_t>(kLayer1 + kLayerB91) == 0);
    CHECK_FALSE(r.driver.Demoted());
}

TEST_CASE("native: the angle does not follow player 1's zoom, near and far do follow the scene") {
    Rig r;
    r.Frame(NativeSplit());
    r.mem.Set<float>(kProj0 + kProjAngle, 0.6f);     // player 1 Z-targets: a narrower angle
    r.mem.Set<float>(kProj0 + kProjFar, 8000.0f);    // (and the scene's far changed)
    r.Frame(NativeSplit());
    CHECK(*r.mem.Get<float>(kProj1 + kProjAngle) == 0.9f);
    CHECK(*r.mem.Get<float>(kProj1 + kProjFar) == 8000.0f);
    // Player 2's own angle, when it has one.
    r.Frame(NativeSplit(), 2, true, 0.75f);
    CHECK(*r.mem.Get<float>(kProj1 + kProjAngle) == 0.75f);
    CHECK(*r.mem.Get<float>(kProj1 + kProjTrig + 4) == doctest::Approx(std::cos(0.375f)));
    // The research switch: player 1's live angle.
    Switches live;
    live.fov_live = true;
    Rig l{live};
    l.Frame(NativeSplit());
    l.mem.Set<float>(kProj0 + kProjAngle, 0.6f);
    l.Frame(NativeSplit());
    CHECK(*l.mem.Get<float>(kProj1 + kProjAngle) == 0.6f);
}

TEST_CASE("native: with the projection copy off only the ratio is written") {
    Switches s;
    s.proj = false;
    Rig r{s};
    r.Frame(NativeSplit());
    CHECK(r.driver.Shown());
    CHECK(*r.mem.Get<float>(kProj1 + kProjNear) == 1.0f);
    CHECK(*r.mem.Get<float>(kProj1 + kProjFar) == 1000.0f);
    CHECK(*r.mem.Get<float>(kProj1 + kProjAngle) == 0.5f);
    CHECK(*r.mem.Get<float>(kProj1 + kProjAspect) == doctest::Approx(1024.0f / 1152.0f));
    const Switches env = Switches::FromEnv([](const char* n) -> const char* {
        if (std::strcmp(n, "LICHII_COOP_LOCAL_NATIVE_PROJ") == 0) return "0";
        if (std::strcmp(n, "LICHII_COOP_LOCAL_NATIVE_ARM") == 0) return "0";
        if (std::strcmp(n, "LICHII_COOP_LOCAL_NATIVE_FOV") == 0) return "live";
        if (std::strcmp(n, "LICHII_COOP_LOCAL_NATIVE_DIAG") == 0) return "1";
        return nullptr;
    });
    CHECK_FALSE(env.proj);
    CHECK_FALSE(env.armed);
    CHECK(env.fov_live);
    CHECK(env.diag);
    const Switches unset = Switches::FromEnv([](const char*) -> const char* { return nullptr; });
    CHECK(unset.proj);
    CHECK(unset.armed);
    CHECK_FALSE(unset.fov_live);
    CHECK_FALSE(unset.diag);
}

TEST_CASE("native: nothing is ever shown without an ok probe") {
    {   // off-switch
        Switches s;
        s.armed = false;
        Rig r{s};
        r.Frame(NativeSplit());
        CHECK_FALSE(r.driver.Shown());
        CHECK_FALSE(r.driver.Capable());
        CHECK(r.driver.Reason() == Why::off_switch);
        CHECK_FALSE(r.mem.Wrote(kLayer1 + kLayerShown));
    }
    {   // no host facts (another game program)
        Rig r;
        r.have_facts = false;
        r.Frame(NativeSplit());
        CHECK_FALSE(r.driver.Shown());
        CHECK(r.driver.Reason() == Why::no_facts);
        CHECK(r.mem.writes.empty());
    }
    {   // layer 1 not made, or not in slot 1, or in another renderer
        Rig r;
        r.driver.Prepare(1, {kLayer0, 0, 0});
        CHECK(r.driver.Reason() == Why::no_layer);
        r.mem.Set<std::uint8_t>(kLayer1 + kLayerSlot, 0xff);
        r.Frame(NativeSplit());
        CHECK_FALSE(r.driver.Shown());
        CHECK(r.driver.Reason() == Why::no_layer);
        r.mem.Set<std::uint8_t>(kLayer1 + kLayerSlot, 1);
        r.mem.Set<std::uint64_t>(kLayer1 + kLayerRenderer, 0x999000);
        r.Frame(NativeSplit());
        CHECK_FALSE(r.driver.Shown());
        CHECK(r.driver.Reason() == Why::other_renderer);
        CHECK_FALSE(r.mem.Wrote(kLayer1 + kLayerShown));
    }
}

TEST_CASE("native: a changed renderer address drops the probe and hides slot 1") {
    Rig r;
    r.Frame(NativeSplit());
    REQUIRE(r.driver.Shown());
    // A scene load made a new world renderer the host never raised.
    r.mem.Set<std::uint64_t>(kLayer0 + kLayerRenderer, 0x110000);
    r.driver.Prepare(++r.frame, Both());
    CHECK_FALSE(r.driver.Shown());
    CHECK_FALSE(r.driver.Capable());
    CHECK(r.driver.Reason() == Why::other_renderer);
    CHECK(*r.mem.Get<std::uint8_t>(kLayer1 + kLayerShown) == 0);
    r.driver.Apply(NativeSplit(), r.frame);
    CHECK_FALSE(r.driver.Shown());
}

TEST_CASE("native: the watchdog demotes after the grace frames without two views") {
    Rig r;
    r.Frame(NativeSplit(), 2);
    for (int i = 0; i < Watch::kGraceFrames - 1; i++) r.Frame(NativeSplit(), 1);
    CHECK(r.driver.Shown());
    CHECK_FALSE(r.driver.Demoted());
    r.Frame(NativeSplit(), 2);   // proof again: the count starts over
    for (int i = 0; i < Watch::kGraceFrames - 1; i++) r.Frame(NativeSplit(), 0);
    CHECK(r.driver.Shown());
    r.Frame(NativeSplit(), 0);
    CHECK_FALSE(r.driver.Shown());
    CHECK(r.driver.Demoted());
    CHECK_FALSE(r.driver.Capable());
    CHECK(r.driver.Reason() == Why::demoted);
    CHECK(*r.mem.Get<std::uint8_t>(kLayer1 + kLayerShown) == 0);
    // Not shown again in this start ...
    r.Frame(NativeSplit(), 2);
    CHECK_FALSE(r.driver.Shown());
    // ... until the player's "try again".
    r.driver.Forgive();
    CHECK_FALSE(r.driver.Demoted());
    r.Frame(NativeSplit(), 2);
    CHECK(r.driver.Shown());
}

TEST_CASE("native: with no report at all the pool's views of the frame stand in as proof") {
    Rig r;
    r.mem.Set<std::uint32_t>(kRenderer + kViewsThisFrame, 2);
    for (int i = 0; i < Watch::kGraceFrames * 2; i++) r.Frame(NativeSplit(), -1);
    CHECK(r.driver.Shown());
    r.mem.Set<std::uint32_t>(kRenderer + kViewsThisFrame, 1);
    for (int i = 0; i < Watch::kGraceFrames; i++) r.Frame(NativeSplit(), -1);
    CHECK(r.driver.Demoted());
}

TEST_CASE("native: a pool or slot count that changes while shown hides slot 1 the same frame") {
    for (const std::uint64_t at : {kSlotCount, kViewPoolCapacity}) {
        Rig r;
        r.Frame(NativeSplit());
        REQUIRE(r.driver.Shown());
        r.driver.Prepare(++r.frame, Both());
        r.driver.Apply(NativeSplit(), r.frame);
        r.mem.Set<std::uint32_t>(kRenderer + at, 1);   // (changed after this frame's probe)
        r.driver.Check(NativeSplit(), 2, 0, r.frame);
        CHECK_FALSE(r.driver.Shown());
        CHECK(r.driver.Demoted());
        CHECK(*r.mem.Get<std::uint8_t>(kLayer1 + kLayerShown) == 0);
    }
}

TEST_CASE("native: a failed write demotes") {
    Rig r;
    r.mem.fail_writes = true;
    r.Frame(NativeSplit());
    CHECK_FALSE(r.driver.Shown());
    CHECK(r.driver.Demoted());
    CHECK(r.driver.Reason() == Why::no_layer);
}

TEST_CASE("native: the stage file's text") {
    CHECK(SetKey("", "stage", "world") == "stage=world\n");
    CHECK(SetKey("stage=launched\nflag=1\n", "stage", "world") == "stage=world\nflag=1\n");
    CHECK(SetKey("flag=1", "clean", "1") == "flag=1\nclean=1\n");
    CHECK(GetKey("stage=native\nflag=1\r\n", "flag") == "1");
    CHECK(GetKey("stage=native\n", "strikes_native").empty());
    CHECK(GetKey("stages=3\n", "stage").empty());
    CHECK(StageRank("native") > StageRank("world"));
    CHECK(StageRank("world") > StageRank("launched"));
}

TEST_CASE("native: the stage is written before the first show, only goes forward, and clean only on shutdown") {
    const std::string path = TempFile("stage");
    {
        std::FILE* f = std::fopen(path.c_str(), "wb");
        REQUIRE(f != nullptr);
        std::fputs("stage=launched\nflag=1\nclean=0\nstrikes_flag=0\nstrikes_native=0\n", f);
        std::fclose(f);
    }
    Rig r{{}, path};
    r.driver.World();
    CHECK(GetKey(Slurp(path), "stage") == "world");
    r.Frame(Plan{});
    CHECK(GetKey(Slurp(path), "stage") == "world");   // nothing shown yet
    // The stage says "native" by the time the shown byte is written.
    std::string stage_at_show;
    Mem mem = r.mem.AsMem();
    const auto w8 = mem.w8;
    mem.w8 = [&](std::uint64_t a, std::uint8_t v) {
        if (a == kLayer1 + kLayerShown && (v & 1u) != 0 && stage_at_show.empty()) stage_at_show = GetKey(Slurp(path), "stage");
        return w8(a, v);
    };
    Driver d(mem, StageFile(path), {}, [&](HosCoopSplitFacts* out) { return *out = r.facts, true; });
    d.Prepare(1, Both());
    d.Apply(NativeSplit(), 1);
    CHECK(d.Shown());
    CHECK(stage_at_show == "native");
    d.World();   // never back
    CHECK(GetKey(Slurp(path), "stage") == "native");
    CHECK(GetKey(Slurp(path), "clean") == "0");
    d.Stop();
    CHECK(GetKey(Slurp(path), "clean") == "0");
    d.Shutdown();
    CHECK(GetKey(Slurp(path), "clean") == "1");
    CHECK(GetKey(Slurp(path), "flag") == "1");   // the launcher's keys are kept
    std::remove(path.c_str());
}

TEST_CASE("native: the clean end from the exit thread writes the file only") {
    const std::string path = TempFile("cleanend");
    {
        std::FILE* f = std::fopen(path.c_str(), "wb");
        REQUIRE(f != nullptr);
        std::fputs("stage=launched\nflag=1\nclean=0\nstrikes_flag=0\nstrikes_native=0\n", f);
        std::fclose(f);
    }
    Rig r{{}, path};
    r.Frame(NativeSplit());
    REQUIRE(r.driver.Shown());
    const std::size_t writes = r.mem.writes.size();
    const std::uint64_t shows = r.driver.Shows();
    // What the module's shutdown does: a StageFile of its own for the same path, Clean, nothing else.
    std::thread other([&] { StageFile(path).Clean(); });
    other.join();
    CHECK(GetKey(Slurp(path), "clean") == "1");
    CHECK(GetKey(Slurp(path), "stage") == "native");
    CHECK(r.mem.writes.size() == writes);   // no guest write
    CHECK(r.driver.Shown());                // the driver's state is untouched (layer 1 stays as it is)
    CHECK(r.driver.Shows() == shows);
    // The driver's own any-thread form: the same, the file only.
    {
        std::FILE* f = std::fopen(path.c_str(), "wb");
        REQUIRE(f != nullptr);
        std::fputs("stage=native\nflag=1\nclean=0\n", f);
        std::fclose(f);
    }
    r.driver.CleanEnd();
    CHECK(GetKey(Slurp(path), "clean") == "1");
    CHECK(r.mem.writes.size() == writes);
    CHECK(r.driver.Shown());
    std::remove(path.c_str());
}

TEST_CASE("native: the stage file keeps both keys when two threads write it") {
    // The calc thread raises the stage while the exit thread writes the clean end: read, change, write is one step
    // under one lock, so neither key is lost whatever the order.
    for (int round = 0; round < 40; round++) {
        const std::string path = TempFile("twothreads");
        {
            std::FILE* f = std::fopen(path.c_str(), "wb");
            REQUIRE(f != nullptr);
            std::fputs("stage=launched\nflag=1\nclean=0\n", f);
            std::fclose(f);
        }
        StageFile calc(path);
        std::thread a([&] { calc.World(), calc.NativeShown(); });
        std::thread b([&] { StageFile(path).Clean(); });
        a.join(), b.join();
        const std::string text = Slurp(path);
        CHECK(GetKey(text, "stage") == "native");
        CHECK(GetKey(text, "clean") == "1");
        CHECK(GetKey(text, "flag") == "1");
        std::remove(path.c_str());
    }
}

TEST_CASE("native: a launcher strike keeps native off until it is forgiven") {
    const std::string path = TempFile("strike");
    {
        std::FILE* f = std::fopen(path.c_str(), "wb");
        REQUIRE(f != nullptr);
        std::fputs("stage=launched\nflag=1\nclean=0\nstrikes_flag=1\nstrikes_native=1\n", f);
        std::fclose(f);
    }
    Rig r{{}, path};
    r.Frame(NativeSplit());
    CHECK_FALSE(r.driver.Shown());
    CHECK(r.driver.Reason() == Why::strike);
    r.driver.Forgive();
    CHECK(GetKey(Slurp(path), "strikes_native") == "0");
    CHECK(GetKey(Slurp(path), "strikes_flag") == "0");
    r.Frame(NativeSplit());
    CHECK(r.driver.Shown());
    std::remove(path.c_str());
    // No file: every call is a no-op.
    StageFile none;
    none.World(), none.NativeShown(), none.Clean(), none.Forgive();
    CHECK_FALSE(none.NativeStrike());
    CHECK_FALSE(none.On());
}

TEST_CASE("native: the diag line names both projections and the host's counters") {
    Rig r;
    r.Frame(NativeSplit());
    const std::string line = r.driver.Diag();
    CHECK(line.find("capable") != std::string::npos);
    CHECK(line.find("shown 1") != std::string::npos);
    CHECK(line.find("slots 2 pool 2") != std::string::npos);
    CHECK(line.find("proj1 near 0.100 far 12000.0 angle 0.9000") != std::string::npos);
    CHECK(line.find("facts yes views 2") != std::string::npos);
    for (const Why w : {Why::ok, Why::off_switch, Why::no_boot_flag, Why::no_facts, Why::site_slots, Why::site_pool,
                        Why::site_records, Why::slots, Why::view_pool, Why::other_renderer, Why::no_layer, Why::strike,
                        Why::demoted})
        CHECK(std::string(Text(w)) != "?");
}
