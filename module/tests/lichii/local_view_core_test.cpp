// Tests for the view manager's calc frame and the module's side of the shared header
// (lichii/hook/coop_local_view_core.h): the frame order on fakes, Automatic's fall with its one note, the state the
// renderer reads, the report it sends. No game.
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_view_core.h"

using namespace CoopLocalViewCore;
using CoopLocalViewMgr::Plan;
using CoopLocalViewMgr::Route;
using CoopLocalViewMgr::Screen;
using CoopLocalViewMgr::Wants;

namespace {

struct Fake {
    std::map<std::uint64_t, std::uint8_t> bytes;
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
    CoopLocalNative::Mem AsMem() {
        CoopLocalNative::Mem m;
        m.r8 = [this](std::uint64_t a) { return Get<std::uint8_t>(a); };
        m.r16 = [this](std::uint64_t a) { return Get<std::uint16_t>(a); };
        m.r32 = [this](std::uint64_t a) { return Get<std::uint32_t>(a); };
        m.r64 = [this](std::uint64_t a) { return Get<std::uint64_t>(a); };
        m.rf32 = [this](std::uint64_t a) { return Get<float>(a); };
        m.w8 = [this](std::uint64_t a, std::uint8_t v) { return Get<std::uint8_t>(a) ? (Set(a, v), true) : false; };
        m.wf32 = [this](std::uint64_t a, float v) { return Get<float>(a) ? (Set(a, v), true) : false; };
        return m;
    }
};
inline constexpr std::uint64_t kRenderer = 0x100000, kLayer0 = 0x200000, kLayer1 = 0x300000, kProj0 = 0x400000,
                               kProj1 = 0x500000, kCamera1 = 0x600000;
Fake World() {
    using namespace CoopLocalNative;
    Fake m;
    m.Set<std::uint32_t>(kRenderer + kSlotCount, 2);
    m.Set<std::uint32_t>(kRenderer + kViewPoolCapacity, 2);
    m.Set<std::uint32_t>(kRenderer + kViewsThisFrame, 2);
    for (const std::uint64_t layer : {kLayer0, kLayer1}) {
        m.Set<std::uint64_t>(layer + kLayerRenderer, kRenderer);
        m.Set<std::uint64_t>(layer + kLayerProjection, layer == kLayer0 ? kProj0 : kProj1);
        for (unsigned i = 0; i < 4; i++) m.Set<float>(layer + kLayerRect + 4 * i, i == 2 ? 1280.0f : i == 3 ? 720.0f : 0.0f);
        for (unsigned i = 0; i < 4; i++) m.Set<float>(layer + kLayerWholeRect + 4 * i, i == 2 ? 1280.0f : i == 3 ? 720.0f : 0.0f);
        m.Set<std::uint8_t>(layer + kLayerSlot, layer == kLayer0 ? 0 : 1);
        m.Set<std::uint8_t>(layer + kLayerShown, layer == kLayer0 ? 1 : 0);
        m.Set<std::uint8_t>(layer + kLayerB91, layer == kLayer0 ? 1 : 0);
    }
    for (const std::uint64_t proj : {kProj0, kProj1}) {
        m.Set<float>(proj + kProjNear, 0.1f);
        m.Set<float>(proj + kProjFar, 12000.0f);
        m.Set<float>(proj + kProjAngle, 0.9f);
        for (unsigned i = 0; i < 3; i++) m.Set<float>(proj + kProjTrig + 4 * i, 0.0f);
        m.Set<float>(proj + kProjAspect, 16.0f / 9.0f);
        m.Set<std::uint8_t>(proj + kProjDirty, 0);
    }
    return m;
}

// The stamp code's stand-in (the FSR 4 stream's is not in this build).
struct StampLog {
    static inline bool may = false;
    static inline int cuts = 0, builds = 0, resets = 0, reports = 0;
    static void Clear() { may = false, cuts = builds = resets = reports = 0; }
    static Stamp Make() {
        Stamp s;
        s.may_stamp = [] { return may; };
        s.note_build = [](const CoopLocalCamFeed::BuildNote&) { builds++; };
        s.cut = [](int) { cuts++; };
        s.fill_state = [](HosCoopViewState* st) { st->upscaler = HOS_COOP_VIEW_UPSCALER_FSR4, st->unsqueezed = 1, st->code_q = 1.0f / 524288.0f, st->stamped[1] = 9; };
        s.report = [](const HosCoopViewReport*) { reports++; };
        s.upscaler = [] { return static_cast<int>(HOS_COOP_VIEW_UPSCALER_FSR4); };
        s.reset = [] { resets++; };
        return s;
    }
};

struct Rig {
    Fake mem = World();
    bool have_facts = true;
    CoopLocalViewMgr::ViewManager manager;
    CoopLocalCamFeed::Feed feed{{}, [this] { return manager.Latest(); }};
    CoopLocalNative::Driver driver{mem.AsMem(), CoopLocalNative::StageFile{}, {},
                                   [this](HosCoopSplitFacts* out) {
                                       if (!have_facts) return false;
                                       HosCoopSplitFacts f{};
                                       f.size = sizeof f, f.views = 2;
                                       f.runs[HOS_COOP_SPLIT_SITE_ENTRY] = 1, f.runs[HOS_COOP_SPLIT_SITE_RECORDS] = 1;
                                       f.raised_renderers = 1, f.renderer[0] = kRenderer;
                                       *out = f;
                                       return true;
                                   }};
    ReportStore reports;
    Stamp stamp;
    Core core;
    In in;
    std::vector<std::string> notices;
    explicit Rig(Switches sw = PocOn(), Stamp s = {}) : stamp(s), core(manager, feed, driver, reports, sw, &stamp) {
        in.frame.local_on = in.frame.p2_in_play = in.frame.game = in.frame.may_split = true;
        in.frame.out_w = 2048, in.frame.out_h = 1152;
        in.frame.dt = 1.0 / 60.0;
        in.layers = {kLayer0, kLayer1, kCamera1};
        CoopLocalCamFeed::Pose p;
        p.eye = {10.0, 2.0, 30.0}, p.target = {10.0, 1.0, 26.0}, p.valid = true;
        in.p2 = p;
    }
    static Switches PocOn() {
        Switches s;
        s.poc = true;
        return s;
    }
    Out Frame(double fps = 60.0) {
        in.frame.frame++;
        in.frame.dt = 1.0 / fps;
        in.now_s += in.frame.dt;
        const Out out = core.Frame(in);
        if (!out.notice.empty()) notices.push_back(out.notice);
        return out;
    }
    Out Play(double seconds, double fps = 60.0) {
        Out out;
        for (double t = 0; t < seconds; t += 1.0 / fps) out = Frame(fps);
        return out;
    }
};

}  // namespace

TEST_CASE("view core: with no stamp code and no native the split is today's squeezed picture") {
    Rig r;
    r.have_facts = false;
    const Out out = r.Play(1.0);
    CHECK(out.plan.screen == Screen::Split);
    CHECK(out.plan.route == Route::Poc);
    CHECK_FALSE(out.plan.stamped);
    CHECK(out.wants.mode == Wants::Mode::Auto);   // the default
    CHECK_FALSE(out.health.auto_full);            // nobody measured this machine
    CHECK_FALSE(r.driver.Shown());
    CHECK(r.notices.empty());                     // nothing dropped: nothing more was asked for
    // The game side's whole moment is followed at once.
    r.in.moment.whole = true, r.in.moment.why = CoopLocalMoments::Why::menu;
    CHECK(r.Frame().plan.screen == Screen::Whole);
}

TEST_CASE("view core: without the squeezed route nothing can split, and that is said once") {
    Rig r{Switches{}};
    r.have_facts = false;
    r.Play(2.0);
    CHECK(r.manager.Last().screen == Screen::Whole);
    CHECK(r.manager.Last().reason == CoopLocalViewMgr::Reason::no_route);
    REQUIRE(r.notices.size() == 1);
    CHECK(r.notices[0].find("Split screen is not possible right now") == 0);
}

TEST_CASE("view core: the research build shows native without view codes only when the route is forced") {
    Rig r;
    r.in.env.mode = Wants::Mode::Full;   // LICHII_COOP_LOCAL_ROUTE=native
    const Out out = r.Play(1.0);
    CHECK(out.health.research_native);
    CHECK(out.plan.route == Route::Native);
    CHECK(r.driver.Shown());
    CHECK(r.feed.Latest(1).valid);
    // The native camera is handed to the feed, and its view build is player 2's.
    double eye[3] = {}, target[3] = {};
    CHECK(r.feed.AnswerOther(kCamera1, eye, target).player == 1);
    CHECK(eye[0] == 10.0);
    // Saved "Full rate" alone (the player's row) does not show unstamped views.
    Rig s;
    s.in.saved.mode = Wants::Mode::Full;
    const Out o2 = s.Play(1.0);
    CHECK_FALSE(o2.health.research_native);
    CHECK(o2.plan.route == Route::Poc);
    CHECK_FALSE(s.driver.Shown());
}

TEST_CASE("view core: Automatic falls to Compatibility once, through a whole frame, with exactly one note") {
    StampLog::Clear();
    StampLog::may = true;
    Switches sw = Rig::PocOn();
    sw.auto_test_s = 15.0f;   // LICHII_COOP_LOCAL_AUTO_TEST=low,15
    Rig r{sw, StampLog::Make()};
    r.in.saved.auto_full = true;   // this machine has a stored pass
    Out out = r.Play(5.0);
    CHECK(out.wants.upscaler == CoopLocalViewMgr::Upscaler::Fsr4);
    CHECK(out.plan.route == Route::Native);
    CHECK(out.health.auto_full);
    CHECK(r.driver.Shown());
    CHECK(r.notices.empty());
    // The forced drop: under the line for the drop time.
    bool whole_seen = false, native_after_whole = false;
    for (int i = 0; i < 60 * 12; i++) {
        out = r.Frame();
        if (out.plan.screen == Screen::Whole) whole_seen = true;
        else if (whole_seen && out.plan.route == Route::Native) native_after_whole = true;
    }
    CHECK(whole_seen);                 // the change went through a whole frame
    CHECK_FALSE(native_after_whole);
    CHECK(out.plan.screen == Screen::Split);
    CHECK(out.plan.route == Route::Alt);
    CHECK_FALSE(r.driver.Shown());
    CHECK_FALSE(r.driver.Demoted());   // a performance fallback is not a safety demotion
    REQUIRE(r.notices.size() == 1);
    CHECK(r.notices[0] == "Split screen: Compatibility mode (keeping the frame rate up)");
    CHECK(r.core.NoticeBoard().Raised() == 1);
    // No return inside the hold time.
    r.Play(60.0);
    CHECK(r.manager.Last().route == Route::Alt);
    CHECK(r.notices.size() == 1);
    CHECK(r.core.Auto().Falls() == 1);
    // After the hold time and the rise time it returns, and says so.
    r.Play(100.0);
    CHECK(r.manager.Last().route == Route::Native);
    REQUIRE(r.notices.size() == 2);
    CHECK(r.notices[1] == "Split screen: Full rate again");
    CHECK(StampLog::cuts > 0);         // the returns after a route change carry the cut
}

TEST_CASE("view core: Automatic off means Compatibility, and a mode chosen by hand is never changed") {
    StampLog::Clear();
    StampLog::may = true;
    {
        Switches sw = Rig::PocOn();
        sw.auto_on = false;   // LICHII_COOP_LOCAL_AUTO=0
        Rig r{sw, StampLog::Make()};
        r.in.saved.auto_full = true;
        CHECK(r.Play(2.0).plan.route == Route::Alt);
    }
    {
        Switches sw = Rig::PocOn();
        sw.auto_test_s = 15.0f;
        Rig r{sw, StampLog::Make()};
        r.in.saved.auto_full = true;
        r.in.saved.mode = Wants::Mode::Full;
        r.Play(40.0);
        CHECK(r.manager.Last().route == Route::Native);   // Full rate by hand: the rule does not touch it
        CHECK(r.notices.empty());
    }
}

TEST_CASE("view core: Automatic's choice of Compatibility is said once, after it settled") {
    // The b1r1 case: this build of the game cannot do Full rate, nobody measured the machine, Automatic is the mode.
    Rig r;
    r.have_facts = false;
    r.Play(1.5);
    CHECK(r.notices.empty());   // not in the first frames
    r.Play(1.0);
    REQUIRE(r.notices.size() == 1);
    CHECK(r.notices[0] == "Split screen: Automatic chose Compatibility mode (this build of the game cannot do it)");
    CHECK(r.core.NoticeBoard().Raised() == 1);
    // Not again: more play, a pause and its close, a scene load.
    r.Play(30.0);
    r.in.moment.whole = true, r.in.moment.why = CoopLocalMoments::Why::menu;
    r.Play(3.0);
    r.in.moment = {};
    r.Play(30.0);
    CHECK(r.manager.Last().screen == Screen::Split);
    CHECK(r.notices.size() == 1);
    // A mode chosen by hand says nothing of it, and Automatic chosen again says it again (the live row / file).
    r.in.saved.mode = Wants::Mode::Compat;
    r.Play(10.0);
    CHECK(r.notices.size() == 1);
    r.in.saved.mode = Wants::Mode::Auto;
    r.Play(1.0);
    CHECK(r.notices.size() == 1);
    r.Play(2.0);
    REQUIRE(r.notices.size() == 2);
    CHECK(r.notices[1] == r.notices[0]);
    // Player 2 leaves and joins again: a new session, said once more.
    r.core.Stop();
    r.Play(3.0);
    CHECK(r.notices.size() == 3);
}

TEST_CASE("view core: the choice note waits out a pause, and its switch turns it off") {
    {
        Rig r;
        r.have_facts = false;
        r.Play(1.0);
        r.in.moment.whole = true, r.in.moment.why = CoopLocalMoments::Why::menu;
        r.Play(20.0);   // (a whole moment is not split play: the clock stands)
        CHECK(r.notices.empty());
        r.in.moment = {};
        r.Play(0.5);
        CHECK(r.notices.empty());
        r.Play(1.5);
        CHECK(r.notices.size() == 1);
    }
    {
        Switches sw = Rig::PocOn();
        sw.auto_note = false;   // LICHII_COOP_LOCAL_AUTO_NOTE=0
        Rig r{sw};
        r.have_facts = false;
        r.Play(20.0);
        CHECK(r.manager.Last().route == Route::Poc);
        CHECK(r.notices.empty());
    }
}

TEST_CASE("view core: a machine that runs Full rate under Automatic never gets the choice note") {
    StampLog::Clear();
    StampLog::may = true;
    Rig r{Rig::PocOn(), StampLog::Make()};
    r.in.saved.auto_full = true;
    r.Play(20.0);
    CHECK(r.manager.Last().route == Route::Native);
    CHECK(r.notices.empty());
    // Automatic switched off for this start: Compatibility, with its own reason.
    Switches sw = Rig::PocOn();
    sw.auto_on = false;
    Rig off{sw, StampLog::Make()};
    off.in.saved.auto_full = true;
    off.Play(3.0);
    CHECK(off.manager.Last().route == Route::Alt);
    REQUIRE(off.notices.size() == 1);
    CHECK(off.notices[0] == "Split screen: Automatic chose Compatibility mode (Full rate is switched off for this start)");
}

TEST_CASE("view core: a safety demotion is said once as a drop") {
    StampLog::Clear();
    StampLog::may = true;
    Rig r{Rig::PocOn(), StampLog::Make()};
    r.in.saved.mode = Wants::Mode::Full;
    r.Play(1.0);
    REQUIRE(r.driver.Shown());
    // The renderer reports, but never two views: the watchdog demotes after its grace frames.
    HosCoopViewReport rep{};
    rep.size = sizeof rep, rep.version = HOS_COOP_VIEW_STATE_VERSION, rep.views_seen = 1;
    for (int i = 0; i < CoopLocalNative::Watch::kGraceFrames + 30; i++) {
        r.reports.Put(&rep);
        r.Frame();
    }
    CHECK(r.driver.Demoted());
    CHECK(r.manager.Last().route == Route::Alt);
    REQUIRE(r.notices.size() == 1);
    CHECK(r.notices[0] == "Split screen: Compatibility mode (the second view did not arrive)");
    r.core.Forgive();
    CHECK_FALSE(r.driver.Demoted());
}

// The stamp code's choice changing INSIDE "may stamp" (the test file's word is read there, after the frame's wants).
struct ChoiceLog {
    static inline bool fsr4 = true, to_smooth = false, may = true;
    static Stamp Make() {
        Stamp s = StampLog::Make();
        s.may_stamp = [] {
            if (to_smooth) fsr4 = false, may = false;
            return may;
        };
        s.upscaler = [] { return static_cast<int>(fsr4 ? HOS_COOP_VIEW_UPSCALER_FSR4 : HOS_COOP_VIEW_UPSCALER_SMOOTH); };
        return s;
    }
};

TEST_CASE("view core: choosing Smooth while FSR 4 runs raises no 'FSR 4 is off for now', a real drop still does") {
    StampLog::Clear();
    ChoiceLog::fsr4 = true, ChoiceLog::to_smooth = false, ChoiceLog::may = true;
    Rig r{Rig::PocOn(), ChoiceLog::Make()};
    r.in.saved.mode = Wants::Mode::Compat;
    r.Play(3.0);
    r.notices.clear();
    ChoiceLog::to_smooth = true;   // (the word changes to Smooth in this frame's "may stamp")
    Out out = r.Play(3.0);
    CHECK(out.wants.upscaler == CoopLocalViewMgr::Upscaler::Smooth);
    for (const std::string& n : r.notices) CHECK(n.find("FSR 4 is off for now") == std::string::npos);
    // FSR 4 chosen again, running, then the renderer drops it: that IS said
    ChoiceLog::to_smooth = false, ChoiceLog::fsr4 = true, ChoiceLog::may = true;
    r.Play(3.0);
    r.notices.clear();
    ChoiceLog::may = false;
    r.Play(3.0);
    bool said = false;
    for (const std::string& n : r.notices) said = said || n.find("FSR 4 is off for now") != std::string::npos;
    CHECK(said);
}

TEST_CASE("view core: Stop resets the plan, hides slot 1 and tells the stamp code") {
    StampLog::Clear();
    Rig r{Rig::PocOn(), StampLog::Make()};
    r.in.env.mode = Wants::Mode::Full;
    StampLog::may = true;
    r.Play(1.0);
    REQUIRE(r.driver.Shown());
    r.core.Stop();
    CHECK_FALSE(r.driver.Shown());
    CHECK(r.manager.Latest().screen == Screen::Whole);
    CHECK_FALSE(r.manager.Latest().seated);
    CHECK_FALSE(r.feed.Latest(1).valid);
    CHECK(StampLog::resets == 1);
}

TEST_CASE("view state: the split-architecture fields, and the FSR 4 fields left to the stamp code") {
    Plan p;
    p.generation = 7, p.screen = Screen::Split, p.route = Route::Native, p.views = 2, p.stacked = false;
    p.out_w = 2048, p.out_h = 1152;
    p.rect[0] = {0, 0, 1024, 1152}, p.rect[1] = {1024, 0, 1024, 1152};
    p.seated = p.may_split = p.split_view = true;
    p.twin = true;
    HosCoopViewState s{};
    s.size = sizeof s;
    REQUIRE(FillState(p, Stamp{}, &s) == 1);
    CHECK(s.size == sizeof s);
    CHECK(s.version == 2);
    CHECK(s.generation == 7);
    CHECK(s.screen == HOS_COOP_SCREEN_SPLIT);
    CHECK(s.route == HOS_COOP_ROUTE_NATIVE);
    CHECK(s.views == 2);
    CHECK(s.stacked == 0);
    CHECK(s.seated == 1);
    CHECK(s.may_split == 1);
    CHECK(s.split_view == 1);   // One screen is deferred: always 1 for the player
    CHECK(s.twin == 1);
    CHECK(s.rect[1].x == doctest::Approx(0.5f));
    CHECK(s.rect[1].w == doctest::Approx(0.5f));
    CHECK(s.rect[0].h == doctest::Approx(1.0f));
    // With no stamp code: Smooth, squeezed, no code.
    CHECK(s.upscaler == HOS_COOP_VIEW_UPSCALER_SMOOTH);
    CHECK(s.unsqueezed == 0);
    CHECK(s.code_q == 0.0f);
    CHECK(s.stamped[0] == 0);
    // With it: its fields.
    HosCoopViewState t{};
    t.size = sizeof t;
    REQUIRE(FillState(p, StampLog::Make(), &t) == 1);
    CHECK(t.upscaler == HOS_COOP_VIEW_UPSCALER_FSR4);
    CHECK(t.unsqueezed == 1);
    CHECK(t.code_q > 0.0f);
    CHECK(t.stamped[1] == 9);
    CHECK(t.route == HOS_COOP_ROUTE_NATIVE);
}

TEST_CASE("view state: a caller with a smaller size gets only that many bytes, and no state without local co-op") {
    Plan p;
    p.seated = p.may_split = true;
    p.screen = Screen::Split, p.route = Route::Poc, p.views = 2, p.generation = 3;
    unsigned char raw[sizeof(HosCoopViewState)];
    std::memset(raw, 0xee, sizeof raw);
    HosCoopViewState* s = reinterpret_cast<HosCoopViewState*>(raw);
    s->size = 16;   // an older renderer that knows the first 16 bytes
    REQUIRE(FillState(p, Stamp{}, s) == 1);
    CHECK(s->size == 16);
    CHECK(s->version == 2);
    CHECK(s->generation == 3);
    CHECK(s->route == HOS_COOP_ROUTE_POC);
    for (std::size_t i = 16; i < sizeof raw; i++) CHECK(raw[i] == 0xee);   // untouched
    // Too small for the two leading words, null, or no local co-op: 0.
    HosCoopViewState tiny{};
    tiny.size = 4;
    CHECK(FillState(p, Stamp{}, &tiny) == 0);
    CHECK(FillState(p, Stamp{}, nullptr) == 0);
    HosCoopViewState full{};
    full.size = sizeof full;
    CHECK(FillState(Plan{}, Stamp{}, &full) == 0);
    // A larger caller gets what this module knows.
    struct Bigger {
        HosCoopViewState s;
        std::uint32_t later = 0x12345678;
    } big;
    big.s.size = sizeof big;
    REQUIRE(FillState(p, Stamp{}, &big.s) == 1);
    CHECK(big.s.size == sizeof big);
    CHECK(big.later == 0x12345678);
}

TEST_CASE("view report: stored, version checked, stale after 120 calc frames") {
    ReportStore store;
    CHECK_FALSE(store.Last());
    CHECK_FALSE(store.Ever());
    HosCoopViewReport r{};
    r.size = sizeof r, r.version = HOS_COOP_VIEW_STATE_VERSION;
    r.views_seen = 2, r.vram_used_mb = 6600, r.vram_budget_mb = 7290, r.whole_game = 1, r.rss_mb = 9000;
    r.out_w = 2048, r.out_h = 1152;
    store.Tick(10);
    store.Put(&r);
    REQUIRE(store.Last());
    CHECK(store.Ever());
    CHECK(store.Last()->views_seen == 2);
    CHECK(store.Last()->vram_used_mb == 6600);
    CHECK(store.Last()->vram_budget_mb == 7290);
    CHECK(store.Last()->whole_game == 1);
    CHECK(store.Last()->rss_mb == 9000);
    store.Tick(10 + ReportStore::kStaleFrames);
    CHECK(store.Last());
    store.Tick(11 + ReportStore::kStaleFrames);
    CHECK_FALSE(store.Last());   // the renderer went away, or is an older one
    CHECK(store.Ever());
    // Another version counts as no export; a smaller report fills what it has.
    ReportStore other;
    HosCoopViewReport v1 = r;
    v1.version = 1;
    other.Put(&v1);
    CHECK_FALSE(other.Last());
    other.Put(nullptr);
    HosCoopViewReport small = r;
    small.size = 20;   // up to out_h
    other.Put(&small);
    REQUIRE(other.Last());
    CHECK(other.Last()->views_seen == 2);
    CHECK(other.Last()->out_w == 2048);
    CHECK(other.Last()->vram_used_mb == 0);
    for (const int why : {0, 1, 2, 3, 4, 5, 6, 7, 8, 99}) CHECK(std::string(WhyText(why)).empty() == false);
}

TEST_CASE("view core: the switches from the environment") {
    const Switches s = Switches::FromEnv([](const char* n) -> const char* {
        if (std::strcmp(n, "LICHII_COOP_LOCAL_AUTO") == 0) return "0";
        if (std::strcmp(n, "LICHII_COOP_LOCAL_AUTO_TEST") == 0) return "low,20";
        if (std::strcmp(n, "RX_VK_SPLIT_POC") == 0) return "1";
        if (std::strcmp(n, "LICHII_COOP_LOCAL_AUTO_NOTE") == 0) return "0";
        return nullptr;
    });
    CHECK_FALSE(s.auto_on);
    CHECK(s.auto_test_s == doctest::Approx(20));
    CHECK(s.poc);
    CHECK_FALSE(s.auto_note);
    const Switches unset = Switches::FromEnv([](const char*) -> const char* { return nullptr; });
    CHECK(unset.auto_on);
    CHECK(unset.auto_test_s == 0);
    CHECK(unset.auto_note);
    CHECK_FALSE(unset.poc);
}

TEST_CASE("view core: the old layout export is answered only for an armed split by native") {
    Plan native;
    native.screen = Screen::Split, native.route = Route::Native, native.views = 2;
    int out[2] = {7, 7};
    // Split by native, armed, no report yet: two views, side by side or stacked.
    CHECK(LayoutAnswer(native, true, false, out));
    CHECK(out[0] == 2);
    CHECK(out[1] == 0);
    native.stacked = true;
    CHECK(LayoutAnswer(native, true, false, out));
    CHECK(out[0] == 2);
    CHECK(out[1] == 1);
    // A renderer with view slots reported: the old two-view path never runs beside them.
    CHECK(LayoutAnswer(native, true, true, out));
    CHECK(out[0] == 1);
    CHECK(out[1] == 0);
    // Everything else is NOT mine and leaves the caller's values alone (the layer research's board then answers):
    // LICHII_COOP_LOCAL_NATIVE_ARM=0, a whole screen, the squeezed and the unsqueezed alternate routes, no route.
    const auto not_mine = [](const Plan& p, bool armed, bool ever) {
        int o[2] = {7, 7};
        const bool mine = LayoutAnswer(p, armed, ever, o);
        return !mine && o[0] == 7 && o[1] == 7;
    };
    CHECK(not_mine(native, false, false));
    CHECK(not_mine(native, false, true));
    Plan whole = native;
    whole.screen = Screen::Whole;
    CHECK(not_mine(whole, true, false));
    for (const Route route : {Route::Alt, Route::Poc, Route::None}) {
        Plan other = native;
        other.route = route;
        CHECK(not_mine(other, true, false));
        CHECK(not_mine(other, true, true));
        CHECK(not_mine(other, false, false));
    }
    CHECK(not_mine(Plan{}, true, false));
    CHECK_FALSE(LayoutAnswer(native, true, false, nullptr));
}
