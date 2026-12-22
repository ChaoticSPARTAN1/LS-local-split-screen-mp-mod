// Tests for the split-architecture rows of the Local co-op page (lichii/hook/coop_local_screen_options.h): the
// words, live over environment over saved, the rows, and the notices on screen. No game.
#include <cstring>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_screen_options.h"

using namespace CoopLocalScreenOptions;
using CoopLocalNative::Why;

namespace {

const char* EnvOf(const char* name) {
    if (std::strcmp(name, "LICHII_COOP_LOCAL_VIEW") == 0) return "one";
    if (std::strcmp(name, "LICHII_COOP_LOCAL_ROUTE") == 0) return "native";
    if (std::strcmp(name, "LICHII_COOP_LOCAL_SPLIT") == 0) return "Top and bottom";
    if (std::strcmp(name, "LICHII_COOP_LOCAL_TWIN") == 0) return "1";
    return nullptr;
}
const Row* Find(const std::vector<Row>& rows, RowId id) {
    for (const Row& r : rows)
        if (r.id == id) return &r;
    return nullptr;
}

}  // namespace

TEST_CASE("screen options: the words") {
    CHECK(*ViewWord("Split screen"));
    CHECK_FALSE(*ViewWord("one"));
    CHECK_FALSE(ViewWord("two"));
    CHECK(*ModeWord("auto") == Wants::Mode::Auto);
    CHECK(*ModeWord("Automatic") == Wants::Mode::Auto);
    CHECK(*ModeWord("full") == Wants::Mode::Full);
    CHECK(*ModeWord("Full rate") == Wants::Mode::Full);
    CHECK(*ModeWord("native") == Wants::Mode::Full);
    CHECK(*ModeWord("compat") == Wants::Mode::Compat);
    CHECK(*ModeWord("alt") == Wants::Mode::Compat);
    CHECK(*ModeWord("poc") == Wants::Mode::Poc);
    CHECK_FALSE(ModeWord("fast"));
    for (const Wants::Mode m : {Wants::Mode::Auto, Wants::Mode::Full, Wants::Mode::Compat, Wants::Mode::Poc})
        CHECK(*ModeWord(Word(m)) == m);
}

TEST_CASE("screen options: the saved keys, and the default is Automatic with no stored pass") {
    const Saved none = ParseSaved("local_coop = on\nlocal_split = stacked\n");
    CHECK(none.mode == Wants::Mode::Auto);
    CHECK_FALSE(none.auto_full);
    CHECK(none.split);
    const Saved s = ParseSaved("local_split_mode = Full rate\r\nlocal_split_auto = full\nlocal_view = one\n");
    CHECK(s.mode == Wants::Mode::Full);
    CHECK(s.auto_full);
    CHECK_FALSE(s.split);
    CHECK(ParseSaved("local_split_mode = poc\n").mode == Wants::Mode::Auto);   // never from the saved file
    CHECK(ParseSaved("local_split_auto = compat\n").auto_full == false);
    CHECK(Text(Saved{}).empty());
    Saved w;
    w.mode = Wants::Mode::Compat, w.auto_full = true, w.split = false;
    CHECK(Text(w) == "local_split_mode = compat\nlocal_split_auto = full\n");   // local_view is not written (deferred)
    CHECK(ParseSaved(Text(w)).mode == Wants::Mode::Compat);
}

TEST_CASE("screen options: the environment and the live file") {
    const Env e = Env::FromEnv(EnvOf);
    CHECK_FALSE(*e.split);
    CHECK(*e.mode == Wants::Mode::Full);
    CHECK(*e.layout == CoopLocalLayout::Split::Stacked);
    CHECK(e.twin);
    const Env none = Env::FromEnv([](const char*) -> const char* { return nullptr; });
    CHECK_FALSE(none.split);
    CHECK_FALSE(none.mode);
    CHECK_FALSE(none.twin);
    const LiveValues v = ParseLive("view=split\nroute=poc\nlayout=side\ntwin=0\nshow1=1\nratio1=0.8\nroute=nonsense\n");
    CHECK(*v.split);
    CHECK(*v.mode == Wants::Mode::Poc);
    CHECK(*v.layout == CoopLocalLayout::Split::Side);
    CHECK_FALSE(*v.twin);
    const LiveValues empty = ParseLive("");
    CHECK(empty == LiveValues{});
    CHECK(ParseLive("layout=1\nview=\n") == LiveValues{});   // (the layer research's own keys and bad values: skipped)
}

TEST_CASE("screen options: live over environment over saved") {
    CoopLocalJoin::Settings join;
    join.split = CoopLocalLayout::Split::Side;
    Saved saved;
    saved.mode = Wants::Mode::Compat;
    Wants w = Resolve(join, saved, Env{}, LiveValues{}, Upscaler::Fsr4);
    CHECK(w.mode == Wants::Mode::Compat);
    CHECK(w.split);
    CHECK(w.layout == CoopLocalLayout::Split::Side);
    CHECK(w.upscaler == Upscaler::Fsr4);
    CHECK_FALSE(w.twin);
    const Env env = Env::FromEnv(EnvOf);
    w = Resolve(join, saved, env, LiveValues{}, Upscaler::Smooth);
    CHECK(w.mode == Wants::Mode::Full);
    CHECK_FALSE(w.split);
    CHECK(w.layout == CoopLocalLayout::Split::Stacked);
    CHECK(w.twin);
    w = Resolve(join, saved, env, ParseLive("view=split\nroute=auto\nlayout=side\ntwin=0\n"), Upscaler::Smooth);
    CHECK(w.mode == Wants::Mode::Auto);
    CHECK(w.split);
    CHECK(w.layout == CoopLocalLayout::Split::Side);
    CHECK_FALSE(w.twin);
    // One screen is deferred: a saved local_view never reaches the manager.
    Saved one;
    one.split = false;
    CHECK(Resolve(join, one, Env{}, LiveValues{}, Upscaler::Smooth).split);
    CHECK(ModeFixed(env, LiveValues{}));
    CHECK_FALSE(ModeFixed(Env{}, LiveValues{}));
}

TEST_CASE("screen options: only the frame generation note is shown today") {
    const std::vector<Row> rows = Rows({}, Saved{}, Env{}, Now{});
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].id == RowId::FrameGeneration);
    CHECK_FALSE(rows[0].enabled);
    CHECK(rows[0].note == "Off in split screen. Your setting comes back when player 2 leaves.");
    Now game;
    game.whole_by_game = true;
    CHECK(Rows({}, Saved{}, Env{}, game)[0].note.find("the game's own upscaling") != std::string::npos);
    CHECK_FALSE(kShowViewRow);   // ChaoticSPARTAN1: One screen is deferred
}

TEST_CASE("screen options: the Split mode row says what runs, and why Full rate is not possible") {
    Now now;
    now.route = Route::Native, now.native_why = Why::ok;
    const std::vector<Row> rows = Rows({}, Saved{}, Env{}, now, true);
    const Row* mode = Find(rows, RowId::Mode);
    REQUIRE(mode != nullptr);
    CHECK(mode->values == std::vector<std::string>{"Automatic", "Full rate", "Compatibility"});
    CHECK(mode->chosen == 0);   // Automatic is the default (ChaoticSPARTAN1)
    CHECK(mode->shown == "Automatic (now: Full rate)");
    CHECK(mode->full_possible);
    CHECK_FALSE(mode->fixed);
    now.route = Route::Poc;
    CHECK(Find(Rows({}, Saved{}, Env{}, now, true), RowId::Mode)->shown == "Automatic (now: Compatibility)");
    now.native_why = Why::no_boot_flag;
    {
        const std::vector<Row> r = Rows({}, Saved{}, Env{}, now, true);
        const Row* m = Find(r, RowId::Mode);
        CHECK_FALSE(m->full_possible);
        CHECK_FALSE(m->try_again);
        CHECK(m->note.find(CoopLocalNative::Text(Why::no_boot_flag)) != std::string::npos);
    }
    for (const Why w : {Why::strike, Why::demoted}) {
        now.native_why = w;
        const std::vector<Row> r = Rows({}, Saved{}, Env{}, now, true);
        CHECK(Find(r, RowId::Mode)->try_again);
        CHECK(Find(r, RowId::Mode)->note.find("try it again") != std::string::npos);
    }
    // Set by the environment: fixed, with a note.
    const Env env = Env::FromEnv(EnvOf);
    const std::vector<Row> fixed = Rows({}, Saved{}, env, now, true);
    CHECK(Find(fixed, RowId::Mode)->fixed);
    CHECK(Find(fixed, RowId::Mode)->chosen == 1);
    CHECK(Find(fixed, RowId::Mode)->note.find("LICHII_COOP_LOCAL_ROUTE") != std::string::npos);
    CHECK(Find(fixed, RowId::View)->fixed);
}

TEST_CASE("screen options: a press cycles the mode, and landing on Full rate after a strike asks to forgive") {
    Saved s;
    bool forgive = true;
    s = Change(s, RowId::Mode, +1, Why::ok, &forgive);
    CHECK(s.mode == Wants::Mode::Full);
    CHECK_FALSE(forgive);
    s = Change(s, RowId::Mode, +1);
    CHECK(s.mode == Wants::Mode::Compat);
    s = Change(s, RowId::Mode, +1);
    CHECK(s.mode == Wants::Mode::Auto);
    s = Change(s, RowId::Mode, -1);
    CHECK(s.mode == Wants::Mode::Compat);
    s = Change(s, RowId::Mode, -1, Why::strike, &forgive);
    CHECK(s.mode == Wants::Mode::Full);
    CHECK(forgive);
    s = Change(Saved{}, RowId::Mode, +1, Why::demoted, &forgive);
    CHECK(forgive);
    // The deferred View row and the note line change nothing.
    CHECK(Change(Saved{}, RowId::View, +1) == Saved{});
    CHECK(Change(Saved{}, RowId::FrameGeneration, +1) == Saved{});
    CHECK(Change(Saved{}, RowId::Mode, 0) == Saved{});
}

TEST_CASE("screen options: a drop is said once, and again only after it recovered") {
    Wants full;
    full.mode = Wants::Mode::Full;
    Now last;
    last.route = Route::Native, last.native_why = Why::ok;
    Now native = last;
    CHECK(DropNotice(full, native, &last).empty());
    Now compat;
    compat.route = Route::Poc, compat.native_why = Why::demoted;
    CHECK(DropNotice(full, compat, &last) == "Split screen: Compatibility mode (the second view did not arrive)");
    for (int i = 0; i < 100; i++) CHECK(DropNotice(full, compat, &last).empty());   // not once per frame
    CHECK(DropNotice(full, native, &last).empty());   // recovered
    CHECK_FALSE(DropNotice(full, compat, &last).empty());   // dropped again
    // Automatic's own fallback is not a drop here (it has its own two lines).
    Wants automatic;
    Now l2 = native;
    CHECK(DropNotice(automatic, compat, &l2).empty());
    CHECK(std::string(AutoNotice(false)) == "Split screen: Compatibility mode (keeping the frame rate up)");
    CHECK(std::string(AutoNotice(true)) == "Split screen: Full rate again");
}

TEST_CASE("screen options: Automatic's choice of Compatibility, its line and when it is due") {
    CHECK(AutoChoiceNotice(Why::no_facts, false, true) ==
          "Split screen: Automatic chose Compatibility mode (this build of the game cannot do it)");
    CHECK(AutoChoiceNotice(Why::ok, false, true) ==
          "Split screen: Automatic chose Compatibility mode (Full rate is not measured on this machine yet)");
    CHECK(AutoChoiceNotice(Why::ok, true, false) ==
          "Split screen: Automatic chose Compatibility mode (Full rate is switched off for this start)");
    CHECK(AutoChoiceNotice(Why::ok, true, true) ==
          "Split screen: Automatic chose Compatibility mode (Full rate is not running yet)");
    Wants automatic;
    Now alt;
    alt.route = Route::Alt, alt.native_why = Why::no_facts;
    AutoChoice c;
    const float dt = 1.0f / 60.0f;
    int frames = 0;
    while (c.Look(automatic, alt, false, true, dt).empty() && frames < 1000) frames++;
    CHECK(frames >= 118);   // about kSettleSeconds of split play first
    CHECK(frames <= 122);
    // Due until the caller says it raised it (another notice may have gone first), then never again.
    CHECK_FALSE(c.Look(automatic, alt, false, true, dt).empty());
    c.Said();
    CHECK(c.Done());
    for (int i = 0; i < 600; i++) CHECK(c.Look(automatic, alt, false, true, dt).empty());
    // Another mode ends the period, Automatic again starts one.
    Wants compat;
    compat.mode = Wants::Mode::Compat;
    CHECK(c.Look(compat, alt, false, true, dt).empty());
    CHECK_FALSE(c.Done());
    for (int i = 0; i < 600; i++) CHECK(c.Look(compat, alt, false, true, dt).empty());   // by hand: never
    CHECK(c.Look(automatic, alt, false, true, 1.0f).empty());
    CHECK_FALSE(c.Look(automatic, alt, false, true, 1.0f).empty());
    // Full rate seen in the period: no line, also not after a fall (AutoNotice's line says that one).
    AutoChoice d;
    Now native;
    native.route = Route::Native, native.native_why = Why::ok;
    CHECK(d.Look(automatic, alt, true, true, 1.0f).empty());
    CHECK(d.Look(automatic, native, true, true, 1.0f).empty());
    for (int i = 0; i < 10; i++) CHECK(d.Look(automatic, alt, true, true, 1.0f).empty());
    // No split at all is DropNotice's line, and it starts the settle time again, bad clocks count as nothing.
    AutoChoice e;
    Now none;
    CHECK(e.Look(automatic, alt, false, true, 1.5f).empty());   // (a step is at most 1 s)
    CHECK(e.Look(automatic, none, false, true, 1.0f).empty());
    CHECK(e.Look(automatic, alt, false, true, 1.0f).empty());
    CHECK(e.Look(automatic, alt, false, true, -1.0f).empty());
    CHECK(e.Look(automatic, alt, false, true, 0.0f / 1.0f).empty());
    CHECK_FALSE(e.Look(automatic, alt, false, true, 1.0f).empty());
}

TEST_CASE("screen options: the FSR 4 drop and the no-split drop") {
    Wants w;
    w.upscaler = Upscaler::Fsr4, w.mode = Wants::Mode::Compat;
    Now last;
    last.route = Route::Alt;
    Now dropped;
    dropped.route = Route::Poc, dropped.upscaler_dropped = true, dropped.upscaler_why = "not enough video memory";
    CHECK(DropNotice(w, dropped, &last) == "Split screen: FSR 4 is off for now (not enough video memory)");
    CHECK(DropNotice(w, dropped, &last).empty());
    Now none;
    none.route = Route::None, none.native_why = Why::no_facts;
    CHECK(DropNotice(w, none, &last).find("Split screen is not possible right now") == 0);
    CHECK(DropNotice(w, none, &last).empty());
    // With Smooth chosen nothing is said about FSR 4.
    Wants smooth;
    smooth.mode = Wants::Mode::Compat;
    Now l2;
    l2.route = Route::Poc;
    CHECK(DropNotice(smooth, dropped, &l2).empty());
}

TEST_CASE("screen options: a notice shows for five seconds") {
    Notice n;
    CHECK(n.Text(0.0).empty());
    n.Raise("Split screen: Full rate again", 10.0);
    CHECK(n.Text(10.0) == "Split screen: Full rate again");
    CHECK(n.Text(14.9) == "Split screen: Full rate again");
    CHECK(n.Text(15.0).empty());
    n.Raise("", 20.0);   // nothing to say: nothing raised
    CHECK(n.Raised() == 1);
    CHECK(Notice::kSeconds == 5.0);
}
