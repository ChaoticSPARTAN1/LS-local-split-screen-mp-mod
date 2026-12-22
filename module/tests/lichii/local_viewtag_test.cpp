// Tests for the module's stamping half of "an upscaler per view" (lichii/hook/coop_local_viewtag.h): the choice,
// the view code, the jitter, the build latch, the handshake with the renderer. No game, no renderer.
// (That the renderer's decode reads these codes is checked where both trees are at hand:
//  Coop/work-split/fsr4p1/tests/test_viewtag_cross.cpp.)
#include <cmath>
#include <cstdint>

#include <doctest/doctest.h>
#include <string>

#include "coop_local_camfeed.h"
#include "coop_local_view_core.h"
#include "coop_local_viewmgr.h"
#include "coop_local_viewtag.h"
#include "coop_local_viewtag_feed.h"

using namespace CoopLocalViewTag;

namespace {

HosCoopViewReport Ready(std::uint32_t a0 = 0, std::uint32_t a1 = 0) {
    HosCoopViewReport r{};
    r.size = sizeof r, r.version = HOS_COOP_VIEW_STATE_VERSION;
    r.ready = 1, r.why = HOS_COOP_VIEW_WHY_READY;
    r.out_w = 1920, r.out_h = 1080;
    r.acked[0] = a0, r.acked[1] = a1;
    r.render_w[0] = r.render_w[1] = 768, r.render_h[0] = r.render_h[1] = 864;
    return r;
}
HosCoopViewReport NotReady(int why) {
    HosCoopViewReport r = Ready();
    r.ready = 0, r.why = static_cast<std::uint8_t>(why);
    return r;
}
ViewStamp::BuildIn In(int player, double x, bool wish = true) {
    ViewStamp::BuildIn in;
    in.player = player, in.wish = wish, in.has_eye = true;
    in.eye[0] = x, in.eye[1] = 1.0, in.eye[2] = 2.0;
    in.ratio = 960.0f / 1080.0f;
    in.out_w = 1920, in.out_h = 1080;
    return in;
}
// Rows of a perspective view of the part's ratio (P[0][0] = 1.35, P[1][1] = 1.35 * ratio), third column 0.
struct Rows {
    float r0[4] = {1.35f, 0.0f, 0.0f, 0.0f};
    float r1[4] = {0.0f, 1.35f * (960.0f / 1080.0f), 0.0f, 0.0f};
};
// Rows of a perspective view of the WHOLE picture (1920 x 1080): what a fill has on the squeezed route (the squeeze
// comes after it) and in a whole-picture moment (a talk, a chest, a cutscene, a door).
struct WholeRows {
    float r0[4] = {1.35f, 0.0f, 0.0f, 0.0f};
    float r1[4] = {0.0f, 1.35f * (1920.0f / 1080.0f), 0.0f, 0.0f};
};
// The view code as the renderer reads it (view_slots.h decode, written out: n = round(p12 / q), code = n mod 64).
int CodeOf(float p12) {
    const long long n = std::llround(static_cast<double>(p12) / static_cast<double>(kCodeQ));
    return static_cast<int>(((n % kCodeSpan) + kCodeSpan) % kCodeSpan);
}
// A stamp with FSR 4 chosen and one ready report.
void Start(ViewStamp& s) {
    s.SetChoice(Upscaler::kFsr4);
    s.Report(Ready());
    s.Tick();
}
// The same with the acknowledgement judged from the first build (LICHII_COOP_LOCAL_ACK_GRACE=0), for the cases that
// check the watch itself in a session's first frames. By default the first split of a session is a return to the
// split and has the grace; that has its own cases (D13 - D16).
void StartJudged(ViewStamp& s) {
    ViewStamp::Config c;
    c.ack_grace = 0;
    s.Configure(c);
    Start(s);
}

}  // namespace

TEST_SUITE("local view tag") {

TEST_CASE("V1 words: fsr4, game and smooth are read in any case, with blanks around, nothing else") {
    CHECK(ParseWord("fsr4") == Upscaler::kFsr4);
    CHECK(ParseWord("FSR4\n") == Upscaler::kFsr4);
    CHECK(ParseWord("  game ") == Upscaler::kFsr4);
    CHECK(ParseWord("Smooth\r\n") == Upscaler::kSmooth);
    CHECK_FALSE(ParseWord("").has_value());
    CHECK_FALSE(ParseWord("fsr3").has_value());
    CHECK_FALSE(ParseWord("fsr4x").has_value());
    CHECK(FromWord(nullptr) == kDefault);
    CHECK(FromWord("what") == kDefault);
    CHECK(std::string_view(Word(Upscaler::kFsr4)) == "fsr4");
    CHECK(std::string_view(Word(Upscaler::kSmooth)) == "smooth");
    CHECK(static_cast<int>(Upscaler::kFsr4) == HOS_COOP_VIEW_UPSCALER_FSR4);
    CHECK(static_cast<int>(Upscaler::kSmooth) == HOS_COOP_VIEW_UPSCALER_SMOOTH);
}

TEST_CASE("V2 the internal builds start on Smooth, the one constant") {
    CHECK(kDefault == Upscaler::kSmooth);
    CHECK(Resolve(nullptr, nullptr, nullptr) == Choice{kDefault, false});
}

TEST_CASE("V3 the test file counts over the environment, the environment over the saved key") {
    CHECK(Resolve("fsr4", nullptr, "smooth") == Choice{Upscaler::kFsr4, true});
    CHECK(Resolve("fsr4", "smooth\n", nullptr) == Choice{Upscaler::kSmooth, true});
    CHECK(Resolve("smooth", "fsr4", nullptr) == Choice{Upscaler::kFsr4, true});
    CHECK(Resolve(nullptr, nullptr, "fsr4") == Choice{Upscaler::kFsr4, false});
    CHECK(Resolve("nonsense", "", "fsr4") == Choice{Upscaler::kFsr4, false});   // (unknown words are skipped)
    CHECK(Resolve("fsr4", "half a word", nullptr) == Choice{Upscaler::kFsr4, true});
}

TEST_CASE("V4 a start that can never stamp leaves the seam alone") {
    CHECK_FALSE(CouldStamp(nullptr, false, nullptr));     // (nothing said: kDefault is Smooth)
    CHECK_FALSE(CouldStamp("smooth", false, "fsr4"));     // (the environment counts over the saved key)
    CHECK(CouldStamp("fsr4", false, nullptr));
    CHECK(CouldStamp("smooth", true, nullptr));           // (a test file may say FSR 4 later)
    CHECK(CouldStamp(nullptr, false, "fsr4"));
}

TEST_CASE("V5 the default's switch makes FSR 4 the value while nothing else says one, and never fixes the row") {
    CHECK(DefaultFrom(nullptr) == kDefault);                 // (not set: Smooth, as batch 1)
    CHECK(DefaultFrom("") == kDefault);
    CHECK(DefaultFrom("smooth") == kDefault);
    CHECK(DefaultFrom("1") == kDefault);                     // (only the word)
    CHECK(DefaultFrom("fsr4") == Upscaler::kFsr4);
    CHECK(DefaultFrom(" FSR4\n") == Upscaler::kFsr4);
    const Upscaler on = Upscaler::kFsr4;
    CHECK(Resolve(nullptr, nullptr, nullptr, on) == Choice{Upscaler::kFsr4, false});   // (the default, not fixed)
    CHECK(Resolve(nullptr, nullptr, "smooth", on) == Choice{Upscaler::kSmooth, false});   // (the row's pick stays)
    CHECK(Resolve(nullptr, nullptr, "fsr4", on) == Choice{Upscaler::kFsr4, false});
    CHECK(Resolve("smooth", nullptr, nullptr, on) == Choice{Upscaler::kSmooth, true});    // (the environment over it)
    CHECK(Resolve(nullptr, "smooth", "fsr4", on) == Choice{Upscaler::kSmooth, true});     // (and the test file)
    CHECK(Resolve("nonsense", "", "what", on) == Choice{Upscaler::kFsr4, false});
    // (without the switch nothing changed: the four-argument form with kDefault is the three-argument one)
    CHECK(Resolve(nullptr, nullptr, nullptr, kDefault) == Resolve(nullptr, nullptr, nullptr));
    CHECK(Resolve("fsr4", nullptr, "smooth", kDefault) == Resolve("fsr4", nullptr, "smooth"));
    // (with the switch the code is in from the start, also when Smooth is chosen now: the row can pick FSR 4 later)
    CHECK(CouldStamp(nullptr, false, nullptr, on));
    CHECK(CouldStamp(nullptr, false, "smooth", on));
    CHECK(CouldStamp("smooth", false, nullptr, on));
    CHECK_FALSE(CouldStamp(nullptr, false, nullptr, kDefault));
    CHECK_FALSE(CouldStamp("smooth", false, "fsr4", kDefault));
}

TEST_CASE("W1 the row says the choice, and what runs now when FSR 4 is chosen and the views are squeezed") {
    CHECK(RowValue(Upscaler::kSmooth, true, false) == "Smooth");
    CHECK(RowValue(Upscaler::kSmooth, false, false) == "Smooth");
    CHECK(RowValue(Upscaler::kFsr4, true, true) == "FSR 4");
    CHECK(RowValue(Upscaler::kFsr4, true, false) == "FSR 4 (now: Smooth)");
    CHECK(RowValue(Upscaler::kFsr4, false, false) == "FSR 4");   // (one player: nothing is split, nothing "runs now")
}

TEST_CASE("W2 every reason for Smooth has its own sentence on the row, none while FSR 4 runs or Smooth is chosen") {
    const int whys[] = {HOS_COOP_VIEW_WHY_OFF,    HOS_COOP_VIEW_WHY_NO_FSR4, HOS_COOP_VIEW_WHY_WARMING,
                        HOS_COOP_VIEW_WHY_STACKED, HOS_COOP_VIEW_WHY_VRAM,    HOS_COOP_VIEW_WHY_OUTPUT,
                        HOS_COOP_VIEW_WHY_FAILED,  HOS_COOP_VIEW_WHY_UNKNOWN_OUTPUT, ViewStamp::kWhyLost,
                        ViewStamp::kWhyNoReport};
    std::string seen[10];
    int n = 0;
    for (const int why : whys) {
        const std::string w = RowWhy(Upscaler::kFsr4, true, false, why);
        CHECK(w.rfind("Smooth runs now: ", 0) == 0);
        for (int i = 0; i < n; i++) CHECK(seen[i] != w);
        seen[n++] = w;
        CHECK(RowWhy(Upscaler::kFsr4, true, true, why).empty());      // (it runs)
        CHECK(RowWhy(Upscaler::kSmooth, true, false, why).empty());   // (Smooth was picked: nothing to explain)
        CHECK(RowWhy(Upscaler::kFsr4, false, false, why).empty());    // (one player)
    }
    CHECK(RowWhy(Upscaler::kFsr4, true, false, HOS_COOP_VIEW_WHY_VRAM).find("video memory") != std::string::npos);
    CHECK(RowWhy(Upscaler::kFsr4, true, false, HOS_COOP_VIEW_WHY_STACKED).find("Side by side") != std::string::npos);
    CHECK(RowWhy(Upscaler::kFsr4, true, false, 99) == "Smooth runs now.");
    // (the help line: the reason first, then what the values are, a fixed row says who fixed it)
    const std::string h = RowHelp(Upscaler::kFsr4, false, true, false, HOS_COOP_VIEW_WHY_VRAM);
    CHECK(h.rfind("Smooth runs now: not enough video memory", 0) == 0);
    CHECK(h.find("the way to turn FSR 4 off") != std::string::npos);
    CHECK(h.find("game's own upscaler") != std::string::npos);
    CHECK(RowHelp(Upscaler::kFsr4, true, true, true, 0).find("LICHII_COOP_LOCAL_UPSCALER") != std::string::npos);
    CHECK(RowHelp(Upscaler::kSmooth, false, true, false, 0).rfind("FSR 4: each player's half", 0) == 0);
}

TEST_CASE("W3 the row follows the handshake, ready runs, a not-ready report says why, picking FSR 4 again retries") {
    ViewStamp s;
    s.SetChoice(DefaultFrom("fsr4"));   // (the default's switch, nothing saved)
    int why = 0;
    CHECK_FALSE(s.Running(&why));
    CHECK(RowValue(s.ChoiceNow(), true, false) == "FSR 4 (now: Smooth)");
    CHECK(RowWhy(s.ChoiceNow(), true, false, why).find("no FSR 4 per player") != std::string::npos);   // (no report yet)
    s.Report(NotReady(HOS_COOP_VIEW_WHY_WARMING));
    s.Tick();
    CHECK_FALSE(s.Running(&why));
    CHECK(RowWhy(s.ChoiceNow(), true, false, why).find("getting ready") != std::string::npos);
    s.Report(Ready());
    s.Tick();
    CHECK(s.NoteBuild(In(0, 1.0)));
    CHECK(s.Running(&why));
    CHECK(RowValue(s.ChoiceNow(), true, true) == "FSR 4");
    s.Report(NotReady(HOS_COOP_VIEW_WHY_VRAM));   // (a quiet moment's budget said no: the next build is squeezed)
    s.Tick();
    CHECK_FALSE(s.NoteBuild(In(0, 1.1)));
    CHECK_FALSE(s.Running(&why));
    CHECK(RowValue(s.ChoiceNow(), true, false) == "FSR 4 (now: Smooth)");
    CHECK(RowWhy(s.ChoiceNow(), true, false, why).find("video memory") != std::string::npos);
    s.SetChoice(Upscaler::kSmooth);               // (the row: Smooth, the way to turn FSR 4 off)
    s.Report(Ready());
    s.Tick();
    CHECK_FALSE(s.NoteBuild(In(0, 1.2)));
    CHECK(RowValue(s.ChoiceNow(), true, false) == "Smooth");
    s.SetChoice(Upscaler::kFsr4);                 // (and back)
    CHECK(s.NoteBuild(In(0, 1.3)));
}

TEST_CASE("C1 the code is 1 to 32 and names the player, the cut and the serial's low bits") {
    for (int player = 0; player < 2; player++)
        for (int cut = 0; cut < 2; cut++)
            for (std::uint32_t serial = 0; serial < 40; serial++) {
                const int c = Code(player, cut != 0, serial);
                REQUIRE(c >= 1);
                REQUIRE(c <= 32);
                CHECK(((c - 1) & 1) == player);
                CHECK((((c - 1) >> 1) & 1) == cut);
                CHECK(static_cast<std::uint32_t>((c - 1) >> 2) == (serial & 7u));
            }
}

TEST_CASE("C2 the element carries the code exactly and stays within 64 q of the jitter") {
    const float step = static_cast<float>(kCodeSpan) * kCodeQ;
    for (int k = -40; k <= 40; k++) {
        const float jitter = static_cast<float>(k) * 0.0000577f;   // (up to about 1 px at 864 lines)
        for (int code = 1; code <= 32; code++) {
            const float e = EncodeP12(jitter, code);
            REQUIRE(CodeOf(e) == code);
            // (a whole multiple of q, exactly: the renderer's test is "within 0.25 q")
            const double t = static_cast<double>(e) / static_cast<double>(kCodeQ);
            REQUIRE(t == std::nearbyint(t));
            REQUIRE(std::fabs(e - jitter) <= step * 1.001f);
        }
    }
    CHECK(EncodeP12(0.0f, 5) == 5.0f * kCodeQ);
    CHECK(kCodeQ == 1.0f / 524288.0f);
    CHECK(kCodeSpan == 64);
}

TEST_CASE("J1 the jitter is the Halton 2 and 3 sequence from index 1, each in the pixel") {
    CHECK(Halton(1, 2) == doctest::Approx(0.5f));
    CHECK(Halton(2, 2) == doctest::Approx(0.25f));
    CHECK(Halton(3, 2) == doctest::Approx(0.75f));
    CHECK(Halton(1, 3) == doctest::Approx(1.0f / 3.0f));
    CHECK(Halton(2, 3) == doctest::Approx(2.0f / 3.0f));
    for (std::uint32_t i = 0; i < 200; i++) {
        float px[2];
        JitterPixels(i, 32, px);
        REQUIRE(px[0] >= -0.5f);
        REQUIRE(px[0] < 0.5f);
        REQUIRE(px[1] >= -0.5f);
        REQUIRE(px[1] < 0.5f);
    }
    float a[2], b[2];
    JitterPixels(3, 8, a), JitterPixels(11, 8, b);   // (the sequence repeats after `phases` builds)
    CHECK(a[0] == b[0]);
    CHECK(a[1] == b[1]);
    JitterPixels(5, 0, a), JitterPixels(0, 1, b);    // (phases 0 reads as 1)
    CHECK(a[0] == b[0]);
}

TEST_CASE("J2 no jitter without phases, without a size, or switched off, the code alone travels") {
    float j[2] = {9.0f, 9.0f};
    JitterClip(4, 0, 768, 864, true, j);
    CHECK(j[0] == 0.0f);
    CHECK(j[1] == 0.0f);
    JitterClip(4, 16, 0, 864, true, j);
    CHECK(j[0] == 0.0f);
    JitterClip(4, 16, 768, 864, false, j);
    CHECK(j[1] == 0.0f);
    JitterClip(4, 16, 768, 864, true, j);
    float px[2];
    JitterPixels(4, 16, px);
    CHECK(j[0] == doctest::Approx(2.0f * px[0] / 768.0f));
    CHECK(j[1] == doctest::Approx(2.0f * px[1] / 864.0f));
}

TEST_CASE("L1 a fill finds its build by the eye within 1 cm, not a similar camera") {
    BuildLatch latch;
    Build a;
    a.player = 0, a.has_eye = true, a.eye[0] = 10.0, a.stamped = true, a.p12 = 1.0f;
    Build b = a;
    b.player = 1, b.eye[0] = 10.3, b.p12 = 2.0f;   // (30 cm apart: the old 0.5 m rule would have mixed them up)
    latch.Push(a), latch.Push(b);
    Build out;
    const double at_a[3] = {10.004, 0.0, 0.0}, at_b[3] = {10.3, 0.0, 0.0}, far[3] = {10.15, 0.0, 0.0};
    REQUIRE(latch.Match(at_a, 0.0f, &out));
    CHECK(out.player == 0);
    REQUIRE(latch.Match(at_b, 0.0f, &out));
    CHECK(out.player == 1);
    CHECK_FALSE(latch.Match(far, 0.0f, &out));
    CHECK_FALSE(latch.Match(nullptr, 0.0f, &out));
}

TEST_CASE("L2 both cameras on one spot, the fill is the newest build's, and both fills of a build get the same") {
    BuildLatch latch;
    const double spot[3] = {5.0, 5.0, 5.0};
    for (int n = 0; n < 6; n++) {
        Build b;
        b.player = n & 1, b.has_eye = true, b.stamped = true, b.serial = static_cast<std::uint32_t>(n + 1);
        for (int i = 0; i < 3; i++) b.eye[i] = spot[i];
        latch.Push(b);
        Build first, second;
        bool late = true;
        REQUIRE(latch.Match(spot, 0.0f, &first, &late));
        REQUIRE(latch.Match(spot, 0.0f, &second));
        CHECK(first.player == (n & 1));
        CHECK(first.serial == static_cast<std::uint32_t>(n + 1));
        CHECK(second.serial == first.serial);
        CHECK_FALSE(late);
    }
}

TEST_CASE("L3 a build whose fill never came does not shift the later fills") {
    BuildLatch latch;
    const double spot[3] = {1.0, 0.0, 0.0};
    Build b;
    b.has_eye = true, b.eye[0] = 1.0, b.stamped = true;
    b.serial = 1, latch.Push(b);   // (never filled)
    b.serial = 2, latch.Push(b);
    Build out;
    REQUIRE(latch.Match(spot, 0.0f, &out));
    CHECK(out.serial == 2);
}

TEST_CASE("L4 a build without an eye is found by build order, only while it is the newest") {
    BuildLatch latch;
    Build blind;
    blind.player = 1, blind.stamped = true;
    latch.Push(blind);
    Build out;
    const double any[3] = {7.0, 7.0, 7.0};
    REQUIRE(latch.Match(any, 0.0f, &out));
    CHECK(out.player == 1);
    REQUIRE(latch.Match(nullptr, 0.0f, &out));
    Build seen;
    seen.player = 0, seen.has_eye = true, seen.eye[0] = 100.0;
    latch.Push(seen);
    CHECK_FALSE(latch.Match(any, 0.0f, &out));   // (the blind build is not the newest any more)
}

TEST_CASE("L5 a view of another ratio is not the build's, an older matching build is reported late") {
    BuildLatch latch;
    Build b;
    b.has_eye = true, b.eye[0] = 3.0, b.ratio = 0.8889f, b.stamped = true;
    latch.Push(b);
    Build out;
    const double eye[3] = {3.0, 0.0, 0.0};
    CHECK(latch.Match(eye, 0.8889f, &out));
    CHECK(latch.Match(eye, 0.8893f, &out));          // (within 0.1 %)
    CHECK_FALSE(latch.Match(eye, 1.7778f, &out));    // (a 16:9 view from the same eye: not a part)
    CHECK(latch.Match(eye, 0.0f, &out));             // (no ratio to compare: the eye alone)
    Build other;
    other.has_eye = true, other.eye[0] = 50.0;
    latch.Push(other);
    bool late = false;
    REQUIRE(latch.Match(eye, 0.8889f, &out, &late));
    CHECK(late);
}

TEST_CASE("L6 the latch looks at the newest 8 builds, the ring check at 64, an emptied latch finds nothing") {
    BuildLatch latch;
    for (int n = 0; n < 20; n++) {
        Build b;
        b.player = n & 1, b.has_eye = true, b.eye[0] = static_cast<double>(n), b.stamped = true;
        b.p02 = 0.0f, b.p12 = static_cast<float>(n + 1) * kCodeQ;
        latch.Push(b);
    }
    Build out;
    const double old_eye[3] = {5.0, 0.0, 0.0}, new_eye[3] = {15.0, 0.0, 0.0};
    CHECK_FALSE(latch.Match(old_eye, 0.0f, &out));
    CHECK(latch.Match(new_eye, 0.0f, &out));
    CHECK(latch.Ring(0.0f, 6.0f * kCodeQ) == 1);      // (build 5: player 1, still among the 64)
    CHECK(latch.Ring(0.0f, 7.0f * kCodeQ) == 0);
    CHECK(latch.Ring(0.0f, 99.0f * kCodeQ) == -1);
    CHECK(latch.LastStamped());
    latch.Clear();
    CHECK_FALSE(latch.Match(new_eye, 0.0f, &out));
    CHECK(latch.Ring(0.0f, 6.0f * kCodeQ) == -1);
    CHECK_FALSE(latch.LastStamped());
}

TEST_CASE("H1 every session starts squeezed, no report means no stamp, and the rows are today's") {
    ViewStamp s;
    s.SetChoice(Upscaler::kFsr4);
    s.Tick();
    CHECK_FALSE(s.MayStamp());
    CHECK_FALSE(s.NoteBuild(In(0, 1.0)));
    Rows rows;
    int player = -1;
    const double eye[3] = {1.0, 1.0, 2.0};
    CHECK(s.Stamp(eye, rows.r0, rows.r1, &player) == ViewStamp::kToday);
    CHECK(rows.r0[2] == 0.0f);
    CHECK(rows.r1[2] == 0.0f);
    CHECK(s.Again(rows.r0, nullptr, &player) == ViewStamp::kToday);
    int why = 0;
    CHECK_FALSE(s.Running(&why));
    CHECK(why == ViewStamp::kWhyNoReport);
    std::uint8_t up = 9, unsq = 9;
    float q = 0.0f;
    std::uint32_t stamped[2] = {9, 9};
    s.FillState(&up, &unsq, &q, stamped);
    CHECK(up == HOS_COOP_VIEW_UPSCALER_FSR4);
    CHECK(unsq == 0);
    CHECK(q == kCodeQ);   // (published all the time, also while squeezed)
    CHECK(stamped[0] == 0);
    CHECK(stamped[1] == 0);
}

TEST_CASE("H2 with Smooth chosen nothing is ever stamped, whatever the renderer reports") {
    ViewStamp s;
    s.Report(Ready());
    s.Tick();
    CHECK_FALSE(s.MayStamp());
    for (int n = 0; n < 10; n++) {
        CHECK_FALSE(s.NoteBuild(In(n & 1, 1.0 + n)));
        Rows rows;
        const double eye[3] = {1.0 + n, 1.0, 2.0};
        CHECK(s.Stamp(eye, rows.r0, rows.r1, nullptr) == ViewStamp::kToday);
        CHECK(rows.r1[2] == 0.0f);
    }
    std::uint8_t up = 9, unsq = 9;
    s.FillState(&up, &unsq, nullptr, nullptr);
    CHECK(up == HOS_COOP_VIEW_UPSCALER_SMOOTH);
    CHECK(unsq == 0);
    CHECK(s.Counts().builds_stamped == 0);
    CHECK(s.Counts().builds_squeezed == 10);
}

TEST_CASE("H3 a ready report and FSR 4 chosen, builds are stamped, only the two elements change") {
    ViewStamp s;
    Start(s);
    REQUIRE(s.MayStamp());
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    Rows rows;
    const Rows before = rows;
    int player = -1;
    const double eye[3] = {1.0, 1.0, 2.0};
    REQUIRE(s.Stamp(eye, rows.r0, rows.r1, &player) == ViewStamp::kStamped);
    CHECK(player == 0);
    CHECK(rows.r0[0] == before.r0[0]);
    CHECK(rows.r0[1] == before.r0[1]);
    CHECK(rows.r0[3] == before.r0[3]);
    CHECK(rows.r1[0] == before.r1[0]);
    CHECK(rows.r1[1] == before.r1[1]);
    CHECK(rows.r1[3] == before.r1[3]);
    CHECK(rows.r0[2] == 0.0f);                           // (the report asked for no jitter: phases 0)
    CHECK(CodeOf(rows.r1[2]) == Code(0, true, 1));       // (a player's first stamped build carries the cut bit)
    // the second fill of the same build, and sites 1 and 2: the same bits
    Rows again;
    again.r0[2] = 0.123f, again.r1[2] = -0.5f;           // (a jitter the host put there is replaced, not added to)
    REQUIRE(s.Stamp(eye, again.r0, again.r1, &player) == ViewStamp::kStamped);
    CHECK(again.r0[2] == rows.r0[2]);
    CHECK(again.r1[2] == rows.r1[2]);
    float one[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    CHECK(s.Again(nullptr, one, &player) == ViewStamp::kStamped);
    CHECK(one[2] == rows.r1[2]);
    CHECK(one[0] == 1.0f);
    // player 2's build, then player 1's next: own serials, no cut on a continuing camera
    REQUIRE(s.NoteBuild(In(1, 9.0)));
    const double eye2[3] = {9.0, 1.0, 2.0};
    Rows r2;
    REQUIRE(s.Stamp(eye2, r2.r0, r2.r1, &player) == ViewStamp::kStamped);
    CHECK(player == 1);
    CHECK(CodeOf(r2.r1[2]) == Code(1, true, 1));
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    Rows r3;
    REQUIRE(s.Stamp(eye, r3.r0, r3.r1, &player) == ViewStamp::kStamped);
    CHECK(CodeOf(r3.r1[2]) == Code(0, false, 2));
    std::uint8_t unsq = 0;
    std::uint32_t stamped[2] = {};
    s.FillState(nullptr, &unsq, nullptr, stamped);
    CHECK(unsq == 1);
    CHECK(stamped[0] == 2);
    CHECK(stamped[1] == 1);
    CHECK(s.Ring(r2.r0[2], r2.r1[2]) == 1);
    CHECK(s.Ring(r3.r0[2], r3.r1[2]) == 0);
    int why = 5;
    CHECK(s.Running(&why));
    CHECK(why == HOS_COOP_VIEW_WHY_READY);
}

TEST_CASE("H4 the plan's wish decides too, a squeezed or native build is never stamped") {
    ViewStamp s;
    Start(s);
    CHECK_FALSE(s.NoteBuild(In(0, 1.0, false)));
    Rows rows;
    const double eye[3] = {1.0, 1.0, 2.0};
    CHECK(s.Stamp(eye, rows.r0, rows.r1, nullptr) == ViewStamp::kToday);
    CHECK(rows.r1[2] == 0.0f);
    ViewStamp::BuildIn bad = In(2, 1.0);
    CHECK_FALSE(s.NoteBuild(bad));   // (not a player)
}

TEST_CASE("H5 top and bottom, or a report for another picture size, is never stamped") {
    ViewStamp s;
    Start(s);
    ViewStamp::BuildIn in = In(0, 1.0);
    in.stacked = true;
    CHECK_FALSE(s.NoteBuild(in));
    in = In(0, 1.0);
    in.out_w = 2560, in.out_h = 1440;
    CHECK_FALSE(s.NoteBuild(in));
    in.out_w = 0, in.out_h = 0;         // (the plan does not know the size: not compared)
    CHECK(s.NoteBuild(in));
    HosCoopViewReport r = Ready();
    r.stacked = 1;
    s.Report(r);
    CHECK_FALSE(s.MayStamp());
}

TEST_CASE("H6 a not-ready report squeezes the next build at no cost, ready brings stamping back with a cut") {
    ViewStamp s;
    Start(s);
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    s.Report(NotReady(HOS_COOP_VIEW_WHY_OUTPUT));
    CHECK_FALSE(s.MayStamp());
    CHECK_FALSE(s.NoteBuild(In(0, 1.0)));
    int why = 0;
    CHECK_FALSE(s.Running(&why));
    CHECK(why == HOS_COOP_VIEW_WHY_OUTPUT);
    CHECK(s.Counts().losses == 0);
    s.Report(Ready(2, 0));
    CHECK(s.MayStamp());
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    Rows rows;
    const double eye[3] = {1.0, 1.0, 2.0};
    REQUIRE(s.Stamp(eye, rows.r0, rows.r1, nullptr) == ViewStamp::kStamped);
    CHECK(CodeOf(rows.r1[2]) == Code(0, true, 3));   // (the slot's picture does not continue: cut)
}

TEST_CASE("H7 on the squeezed route no build is noted, the calc tick ends the unsqueezed state") {
    ViewStamp s;
    Start(s);
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    std::uint8_t unsq = 0;
    s.FillState(nullptr, &unsq, nullptr, nullptr);
    REQUIRE(unsq == 1);
    s.Report(NotReady(HOS_COOP_VIEW_WHY_VRAM));
    s.Tick();   // (the view manager now picks the squeezed route: no NoteBuild comes any more)
    s.FillState(nullptr, &unsq, nullptr, nullptr);
    CHECK(unsq == 0);
}

TEST_CASE("H7b after stamped builds the squeezed route gets today's lines again, whatever ended the stamping") {
    ViewStamp s;
    StartJudged(s);
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    REQUIRE(s.NoteBuild(In(1, 5.0)));
    const double eye0[3] = {1.0, 1.0, 2.0}, eye1[3] = {5.0, 1.0, 2.0}, moved[3] = {1.5, 1.0, 2.0};
    int losses = 0;
    SUBCASE("a not-ready report") {
        s.Report(NotReady(HOS_COOP_VIEW_WHY_VRAM));
    }
    SUBCASE("Smooth picked in the middle of a run") {
        s.SetChoice(Upscaler::kSmooth);
    }
    SUBCASE("a renderer that went silent") {
        for (std::uint32_t i = 0; i < kReportStale; i++) s.Tick();
    }
    SUBCASE("a loss") {
        for (int n = 0; n < 4; n++) REQUIRE(s.NoteBuild(In(0, 1.0)));   // (5 ahead of the acknowledgement)
        s.Report(Ready()), s.Report(Ready()), s.Report(Ready());
        REQUIRE(s.Counts().losses == 1);
        losses = 1;
    }
    s.Tick();   // (the view manager now picks the squeezed route: no NoteBuild comes any more)
    REQUIRE_FALSE(s.MayStamp());
    std::uint8_t unsq = 9;
    s.FillState(nullptr, &unsq, nullptr, nullptr);
    REQUIRE(unsq == 0);
    for (int i = 0; i < 7; i++) {
        // (each player's view in turn, the camera standing where the stamped builds were made, then moving)
        WholeRows whole;
        const double* eye = i % 3 == 0 ? eye0 : i % 3 == 1 ? eye1 : moved;
        CHECK(s.Stamp(eye, whole.r0, whole.r1, nullptr) == ViewStamp::kToday);
        CHECK(whole.r0[2] == 0.0f);
        CHECK(whole.r1[2] == 0.0f);
        CHECK(s.Again(whole.r0, whole.r1, nullptr) == ViewStamp::kToday);
        s.Tick();
    }
    // (a view of the part's ratio that is nobody's build is today's too while nothing is stamped)
    Rows part;
    for (int i = 0; i < 4; i++) CHECK(s.Stamp(moved, part.r0, part.r1, nullptr) == ViewStamp::kToday);
    CHECK(s.Counts().losses == losses);
    CHECK(s.Counts().unmatched == 0);
}

TEST_CASE("H7c a stamped build still on its way when the stamping ends keeps its two elements") {
    ViewStamp s;
    Start(s);
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    s.Report(NotReady(HOS_COOP_VIEW_WHY_OUTPUT));
    s.Tick();
    const double eye[3] = {1.0, 1.0, 2.0};
    Rows rows;
    CHECK(s.Stamp(eye, rows.r0, rows.r1, nullptr) == ViewStamp::kStamped);   // (the renderer decodes and routes it)
    CHECK(CodeOf(rows.r1[2]) == Code(0, true, 1));
    WholeRows whole;
    CHECK(s.Stamp(eye, whole.r0, whole.r1, nullptr) == ViewStamp::kToday);   // (the same camera, squeezed from now on)
    CHECK(s.Counts().losses == 0);
}

TEST_CASE("H8 acknowledgements that stop are a loss within three reports, squeezed at once") {
    ViewStamp s;
    StartJudged(s);
    for (int n = 0; n < 4; n++) REQUIRE(s.NoteBuild(In(0, 1.0)));
    s.Report(Ready(0, 0)), s.Report(Ready(0, 0)), s.Report(Ready(0, 0)), s.Report(Ready(0, 0));
    CHECK(s.MayStamp());                       // (4 ahead is within the limit of 4)
    REQUIRE(s.NoteBuild(In(0, 1.0)));          // (5 ahead)
    s.Report(Ready(0, 0)), s.Report(Ready(0, 0));
    CHECK(s.MayStamp());
    s.Report(Ready(0, 0));                     // (the third report in a row over the limit)
    CHECK_FALSE(s.MayStamp());
    CHECK_FALSE(s.NoteBuild(In(0, 1.0)));
    CHECK(s.Counts().losses == 1);
    int why = 0;
    CHECK_FALSE(s.Running(&why));
    CHECK(why == ViewStamp::kWhyLost);
}

TEST_CASE("H9 an acknowledgement in between starts the count again") {
    ViewStamp s;
    Start(s);
    for (int n = 0; n < 6; n++) REQUIRE(s.NoteBuild(In(1, 1.0)));
    s.Report(Ready(0, 0)), s.Report(Ready(0, 0));
    s.Report(Ready(0, 3));                     // (3 behind: fine)
    s.Report(Ready(0, 3)), s.Report(Ready(0, 3)), s.Report(Ready(0, 3));
    CHECK(s.MayStamp());
    CHECK(s.Counts().losses == 0);
}

TEST_CASE("H10 with the re-arm off, after a loss stamping is tried again after 600 frames, three losses end it, FSR 4 picked again retries") {
    ViewStamp s;
    ViewStamp::Config legacy;
    legacy.rearm = false;   // (LICHII_COOP_LOCAL_FSR4_REARM=0: the rule before fsr4-drop, kept as the off-switch)
    legacy.ack_grace = 0;   // (LICHII_COOP_LOCAL_ACK_GRACE=0: judged at once after every return, as before)
    s.Configure(legacy);
    Start(s);
    for (int loss = 1; loss <= kMaxLosses; loss++) {
        CAPTURE(loss);
        REQUIRE(s.MayStamp());
        for (int n = 0; n < 5; n++) REQUIRE(s.NoteBuild(In(0, 1.0)));
        const std::uint32_t acked = s.Acked(0);
        for (int n = 0; n < 3; n++) s.Report(Ready(acked, 0));
        REQUIRE_FALSE(s.MayStamp());
        CHECK(s.Counts().losses == loss);
        for (std::uint32_t f = 0; f < kRetryAfter - 1; f++) s.Tick(), s.Report(Ready(acked, 0));
        CHECK_FALSE(s.MayStamp());
        s.Tick(), s.Report(Ready(acked, 0));
        if (loss < kMaxLosses) {
            // tried again: builds stamped before the loss are not waited for, the first new one is acknowledged
            REQUIRE(s.MayStamp());
            REQUIRE(s.NoteBuild(In(0, 1.0)));
            for (int n = 0; n < 5; n++) s.Report(Ready(acked, 0));
            REQUIRE(s.MayStamp());
            s.Report(Ready(s.Stamped(0), 0));
        }
    }
    CHECK_FALSE(s.MayStamp());
    for (std::uint32_t f = 0; f < 3 * kRetryAfter; f++) s.Tick(), s.Report(Ready(s.Stamped(0), 0));
    CHECK_FALSE(s.MayStamp());            // (never again in this session)
    s.SetChoice(Upscaler::kSmooth);
    s.SetChoice(Upscaler::kFsr4);         // (the player picks FSR 4 on the row again)
    CHECK(s.MayStamp());
    CHECK(s.Counts().losses == 0);
}

TEST_CASE("H11 a renderer that stops reporting is silent after 120 frames, and far ahead is a loss at the build") {
    ViewStamp s;
    StartJudged(s);
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    for (std::uint32_t f = 0; f < kReportStale - 1; f++) s.Tick();   // (Start ticked once)
    CHECK(s.MayStamp());
    s.Tick();
    CHECK_FALSE(s.MayStamp());
    int why = 0;
    CHECK_FALSE(s.Running(&why));
    CHECK(why == ViewStamp::kWhyNoReport);

    ViewStamp t;   // (no tick, no report after the first: only the builds can notice)
    StartJudged(t);
    int stamped = 0;
    for (int n = 0; n < 40; n++) stamped += t.NoteBuild(In(0, 1.0)) ? 1 : 0;
    CHECK(stamped == 4 * kHardAhead + 1);
    CHECK(t.Counts().losses == 1);
}

TEST_CASE("H12 the acknowledgement limit is the switch's") {
    ViewStamp s;
    ViewStamp::Config c;
    c.ack_limit = 1;
    c.ack_grace = 0;   // (judged from the first build: the limit is what this case checks)
    s.Configure(c);
    Start(s);
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    s.Report(Ready()), s.Report(Ready()), s.Report(Ready());
    CHECK_FALSE(s.MayStamp());
}

TEST_CASE("H13 fills that find no build in a stamped session are left alone, three in a row are a loss") {
    ViewStamp s;
    Start(s);
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    const double mine[3] = {1.0, 1.0, 2.0}, mirror[3] = {1.0, -1.0, 2.0};
    Rows rows;
    CHECK(s.Stamp(mirror, rows.r0, rows.r1, nullptr) == ViewStamp::kUntouched);   // (a reflection's view)
    CHECK(rows.r1[2] == 0.0f);
    CHECK(s.Again(rows.r0, nullptr, nullptr) == ViewStamp::kUntouched);
    CHECK(s.Stamp(mirror, rows.r0, rows.r1, nullptr) == ViewStamp::kUntouched);
    CHECK(s.Stamp(mine, rows.r0, rows.r1, nullptr) == ViewStamp::kStamped);       // (its own fill came: the count restarts)
    CHECK(s.Stamp(mirror, rows.r0, rows.r1, nullptr) == ViewStamp::kUntouched);
    CHECK(s.Stamp(mirror, rows.r0, rows.r1, nullptr) == ViewStamp::kUntouched);
    CHECK(s.MayStamp());
    CHECK(s.Stamp(mirror, rows.r0, rows.r1, nullptr) == ViewStamp::kUntouched);
    CHECK_FALSE(s.MayStamp());
    CHECK(s.Counts().losses == 1);
    CHECK(s.Counts().unmatched == 5);
}

TEST_CASE("H13b a whole picture inside a stamped session is today's and counts nothing, however long it lasts") {
    ViewStamp s;
    Start(s);
    const double eye0[3] = {1.0, 1.0, 2.0}, eye1[3] = {5.0, 1.0, 2.0};
    std::uint32_t n = 0;
    for (; n < 10; n++) {   // (20 builds, each filled and acknowledged)
        Rows a, b;
        REQUIRE(s.NoteBuild(In(0, 1.0)));
        REQUIRE(s.Stamp(eye0, a.r0, a.r1, nullptr) == ViewStamp::kStamped);
        REQUIRE(s.NoteBuild(In(1, 5.0)));
        REQUIRE(s.Stamp(eye1, b.r0, b.r1, nullptr) == ViewStamp::kStamped);
        s.Report(Ready(n + 1, n + 1));
        s.Tick();
    }
    for (int moment = 0; moment < 5; moment++) {   // (five doors, more than kMaxLosses)
        for (int frame = 0; frame < 40; frame++) {
            // (no view build is noted, the report stays ready, the whole frame's fill comes with the whole ratio)
            WholeRows whole;
            CHECK(s.Stamp(eye0, whole.r0, whole.r1, nullptr) == ViewStamp::kToday);
            CHECK(whole.r0[2] == 0.0f);
            CHECK(whole.r1[2] == 0.0f);
            CHECK(s.Again(whole.r0, whole.r1, nullptr) == ViewStamp::kToday);
            s.Report(Ready(n, n));
            s.Tick();
        }
        CHECK(s.MayStamp());
        Rows a;
        n++;
        CHECK(s.NoteBuild(In(0, 1.0)));   // (the split is back: stamped at once, no wait)
        CHECK(s.Stamp(eye0, a.r0, a.r1, nullptr) == ViewStamp::kStamped);
        CHECK(s.NoteBuild(In(1, 5.0)));
        s.Report(Ready(n, n));
        s.Tick();
    }
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().unmatched == 0);
    int why = 0;
    CHECK(s.Running(&why));
}

TEST_CASE("H13c whole pictures neither count as unmatched nor hide part-shaped fills that are") {
    ViewStamp s;
    Start(s);
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    const double mirror[3] = {1.0, -1.0, 2.0};
    Rows part;
    WholeRows whole;
    CHECK(s.Stamp(mirror, part.r0, part.r1, nullptr) == ViewStamp::kUntouched);
    CHECK(s.Stamp(mirror, whole.r0, whole.r1, nullptr) == ViewStamp::kToday);
    CHECK(s.Stamp(mirror, part.r0, part.r1, nullptr) == ViewStamp::kUntouched);
    CHECK(s.Stamp(mirror, whole.r0, whole.r1, nullptr) == ViewStamp::kToday);
    CHECK(s.MayStamp());
    CHECK(s.Stamp(mirror, part.r0, part.r1, nullptr) == ViewStamp::kUntouched);   // (the third part-shaped one)
    CHECK_FALSE(s.MayStamp());
    CHECK(s.Counts().losses == 1);
    CHECK(s.Counts().unmatched == 3);
}

TEST_CASE("L7 the shape of a stamped build, the part's ratio and not the whole picture's") {
    BuildLatch latch;
    CHECK_FALSE(latch.StampedShape(960.0f / 1080.0f));   // (an empty latch)
    Build b;
    b.ratio = 960.0f / 1080.0f;
    latch.Push(b);
    CHECK_FALSE(latch.StampedShape(960.0f / 1080.0f));   // (a squeezed build is no stamped shape)
    b.stamped = true;
    latch.Push(b);
    CHECK(latch.StampedShape(960.0f / 1080.0f));
    CHECK(latch.StampedShape(960.0f / 1080.0f * 1.0005f));
    CHECK_FALSE(latch.StampedShape(1920.0f / 1080.0f));
    CHECK(latch.StampedShape(0.0f));                     // (a ratio that is not known cannot say no)
    Build unknown;
    unknown.stamped = true;
    latch.Push(unknown);
    CHECK(latch.StampedShape(1920.0f / 1080.0f));        // (nor can a stamped build whose ratio is not known)
}

TEST_CASE("H14 a cut is carried once by the player's next stamped build, minus one means both") {
    ViewStamp s;
    Start(s);
    const double e0[3] = {1.0, 1.0, 2.0}, e1[3] = {9.0, 1.0, 2.0};
    const auto code = [&](int player) {
        REQUIRE(s.NoteBuild(In(player, player ? 9.0 : 1.0)));
        Rows rows;
        REQUIRE(s.Stamp(player ? e1 : e0, rows.r0, rows.r1, nullptr) == ViewStamp::kStamped);
        return CodeOf(rows.r1[2]);
    };
    CHECK(code(0) == Code(0, true, 1));
    CHECK(code(1) == Code(1, true, 1));
    CHECK(code(0) == Code(0, false, 2));
    s.Cut(1);
    CHECK(code(0) == Code(0, false, 3));
    CHECK(code(1) == Code(1, true, 2));
    CHECK(code(1) == Code(1, false, 3));
    s.Cut(-1);
    CHECK(code(1) == Code(1, true, 4));
    CHECK(code(0) == Code(0, true, 4));
    CHECK(code(0) == Code(0, false, 5));
    ViewStamp::BuildIn in = In(1, 9.0);
    in.cut = true;                        // (the plan's own cut of this build)
    REQUIRE(s.NoteBuild(in));
    Rows rows;
    REQUIRE(s.Stamp(e1, rows.r0, rows.r1, nullptr) == ViewStamp::kStamped);
    CHECK(CodeOf(rows.r1[2]) == Code(1, true, 5));
}

TEST_CASE("H15 player 2 leaving empties the latch, the serials go on and the next builds cut") {
    ViewStamp s;
    Start(s);
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    s.Reset();
    const double eye[3] = {1.0, 1.0, 2.0};
    Rows rows;
    CHECK(s.Stamp(eye, rows.r0, rows.r1, nullptr) == ViewStamp::kToday);   // (nothing of the old session is found)
    std::uint8_t unsq = 9;
    std::uint32_t stamped[2] = {};
    s.FillState(nullptr, &unsq, nullptr, stamped);
    CHECK(unsq == 0);
    CHECK(stamped[0] == 2);               // (never back to 0: the renderer's acknowledgement cannot run ahead)
    s.Report(Ready(2, 0));
    REQUIRE(s.NoteBuild(In(0, 1.0)));
    REQUIRE(s.Stamp(eye, rows.r0, rows.r1, nullptr) == ViewStamp::kStamped);
    CHECK(CodeOf(rows.r1[2]) == Code(0, true, 3));
}

TEST_CASE("H16 with phases reported the build's jitter is in both elements and the code still reads") {
    ViewStamp s;
    s.SetChoice(Upscaler::kFsr4);
    HosCoopViewReport r = Ready();
    r.phases[0] = r.phases[1] = 16;
    s.Report(r);
    s.Tick();
    const double eye[3] = {1.0, 1.0, 2.0};
    for (std::uint32_t n = 0; n < 20; n++) {
        REQUIRE(s.NoteBuild(In(0, 1.0)));
        Rows rows;
        REQUIRE(s.Stamp(eye, rows.r0, rows.r1, nullptr) == ViewStamp::kStamped);
        float j[2];
        JitterClip(n, 16, 768, 864, true, j);
        CHECK(rows.r0[2] == j[0]);
        CHECK(std::fabs(rows.r1[2] - j[1]) <= static_cast<float>(kCodeSpan) * kCodeQ);
        CHECK(CodeOf(rows.r1[2]) == Code(0, n == 0, n + 1));
        s.Report([&] {
            HosCoopViewReport a = r;
            a.acked[0] = n + 1;
            return a;
        }());
    }
    ViewStamp off;
    ViewStamp::Config c;
    c.jitter = false;                     // (LICHII_COOP_LOCAL_JITTER=0)
    off.Configure(c);
    off.SetChoice(Upscaler::kFsr4);
    off.Report(r);
    off.Tick();
    REQUIRE(off.NoteBuild(In(0, 1.0)));
    Rows rows;
    REQUIRE(off.Stamp(eye, rows.r0, rows.r1, nullptr) == ViewStamp::kStamped);
    CHECK(rows.r0[2] == 0.0f);
    CHECK(rows.r1[2] == static_cast<float>(Code(0, true, 1)) * kCodeQ);
}

TEST_CASE("H17 serials are compared by their difference, the floor counts like an acknowledgement") {
    CHECK(Later(5u, 3u));
    CHECK_FALSE(Later(3u, 5u));
    CHECK(Later(2u, 0xfffffffeu));        // (after the wrap)
    AckWatch w;
    const std::uint32_t stamped[2] = {9u, 0u}, acked[2] = {5u, 0u}, none[2] = {0u, 0u}, floor[2] = {4u, 0u};
    CHECK_FALSE(w.Over(stamped, acked, none));
    CHECK(w.over == 0);                    // (4 ahead: within the limit)
    CHECK_FALSE(w.Over(stamped, none, none));
    CHECK(w.over == 1);                    // (9 ahead)
    CHECK_FALSE(w.Over(stamped, none, floor));
    CHECK(w.over == 2);                    // (5 ahead of the floor)
    CHECK(w.Over(stamped, none, floor));
}

TEST_CASE("H18 the reason is said in words for the log") {
    CHECK(std::string_view(WhyText(HOS_COOP_VIEW_WHY_WARMING)) == "the renderer is getting ready");
    CHECK(std::string_view(WhyText(ViewStamp::kWhyLost)) == "the renderer stopped acknowledging");
    CHECK(std::string_view(WhyText(ViewStamp::kWhyNoReport)) == "no report from the renderer");
    CHECK(std::string_view(WhyText(77)) == "not ready");
}

}   // TEST_SUITE

// ---- with the view manager's own parts: the route ladder, the camera feed's note, the state it publishes ----------

namespace {
CoopLocalViewMgr::Plan SplitPlan(CoopLocalViewMgr::Route route) {
    CoopLocalViewMgr::Plan p;
    p.generation = 7;
    p.screen = CoopLocalViewMgr::Screen::Split;
    p.route = route;
    p.stamped = route == CoopLocalViewMgr::Route::Alt || route == CoopLocalViewMgr::Route::Native;
    p.views = 2;
    p.out_w = 1920, p.out_h = 1080;
    p.rect[0] = {0, 0, 960, 1080};
    p.rect[1] = {960, 0, 960, 1080};
    p.seated = true, p.may_split = true;
    return p;
}
CoopLocalCamFeed::Pose P2Pose() {
    CoopLocalCamFeed::Pose p;
    p.eye = {10.0, 20.0, 30.0}, p.target = {11.0, 20.0, 30.0};
    p.valid = true;
    return p;
}
// The rows the game would make for a build of this note (the ratio hook's number), third column 0.
Rows RowsOf(const CoopLocalCamFeed::BuildNote& n) {
    Rows r;
    r.r1[1] = r.r0[0] * CoopLocalLayout::Ratio(n.rect);
    return r;
}
}  // namespace

TEST_SUITE("local view tag in the view manager's seam") {

TEST_CASE("S1 the stamped alternate route is picked from the handshake alone") {
    using namespace CoopLocalViewMgr;
    ViewStamp s;
    Wants wants;
    wants.mode = Wants::Mode::Compat;
    Health health;
    health.poc = true;
    wants.upscaler = static_cast<CoopLocalViewMgr::Upscaler>(static_cast<int>(s.ChoiceNow()));
    health.stamping = s.MayStamp();
    CHECK(PickRoute(wants, health) == Route::Poc);        // (Smooth: today's squeezed picture)
    s.SetChoice(CoopLocalViewTag::Upscaler::kFsr4);
    wants.upscaler = CoopLocalViewMgr::Upscaler::Fsr4;
    health.stamping = s.MayStamp();
    CHECK(PickRoute(wants, health) == Route::Poc);        // (FSR 4 chosen, no report yet: starts squeezed)
    s.Report(Ready());
    s.Tick();
    health.stamping = s.MayStamp();
    CHECK(PickRoute(wants, health) == Route::Alt);
    s.Report(NotReady(HOS_COOP_VIEW_WHY_WARMING));
    health.stamping = s.MayStamp();
    CHECK(PickRoute(wants, health) == Route::Poc);
}

TEST_CASE("S2 the feed's notes of an alternate split are stamped for the player the feed named") {
    ViewStamp s;
    Start(s);
    CoopLocalViewMgr::Plan plan = SplitPlan(CoopLocalViewMgr::Route::Alt);
    CoopLocalCamFeed::Feed feed(CoopLocalCamFeed::Switches{}, [&] { return plan; });
    feed.Publish(1, P2Pose());
    std::uint32_t acked[2] = {0, 0};
    for (int n = 0; n < 12; n++) {
        double eye[3] = {1.0, 2.0, 3.0}, target[3] = {4.0, 5.0, 6.0};   // (the game's own camera: player 1's)
        const CoopLocalCamFeed::BuildNote note = feed.AnswerGameplay(0, eye, target);
        REQUIRE(note.player >= 0);
        REQUIRE(note.stamp);
        REQUIRE(s.NoteBuild(FromNote(note)));
        float ratio = 1.7778f;
        REQUIRE(CoopLocalCamFeed::Ratio(feed.Current(), 0, &ratio));
        Rows rows = RowsOf(note);
        int who = -1;
        // (the fill reads the view's eye: the eye the build was answered with)
        REQUIRE(s.Stamp(eye, rows.r0, rows.r1, &who) == ViewStamp::kStamped);
        CHECK(who == note.player);
        CHECK(((CodeOf(rows.r1[2]) - 1) & 1) == note.player);
        acked[note.player] = s.Stamped(note.player);
        s.Report(Ready(acked[0], acked[1]));
    }
    CHECK(s.Stamped(0) == 6);
    CHECK(s.Stamped(1) == 6);
    CHECK(s.Counts().late == 0);
    CHECK(s.Counts().unmatched == 0);
}

TEST_CASE("S3 a squeezed plan's builds and a native plan's builds are never stamped") {
    ViewStamp s;
    Start(s);
    for (const CoopLocalViewMgr::Route route : {CoopLocalViewMgr::Route::Poc, CoopLocalViewMgr::Route::Native}) {
        CoopLocalViewMgr::Plan plan = SplitPlan(route);
        CoopLocalCamFeed::Feed feed(CoopLocalCamFeed::Switches{}, [&] { return plan; });
        feed.Publish(1, P2Pose());
        for (int n = 0; n < 4; n++) {
            double eye[3] = {1.0, 2.0, 3.0}, target[3] = {4.0, 5.0, 6.0};
            const CoopLocalCamFeed::BuildNote note = feed.AnswerGameplay(0, eye, target);
            REQUIRE(note.player >= 0);
            CHECK_FALSE(s.NoteBuild(FromNote(note)));
            Rows rows = RowsOf(note);
            CHECK(s.Stamp(eye, rows.r0, rows.r1, nullptr) == ViewStamp::kToday);
            CHECK(rows.r1[2] == 0.0f);
        }
    }
    CHECK(s.Counts().builds_stamped == 0);
}

TEST_CASE("S4 top and bottom is told from the note's part and runs squeezed") {
    ViewStamp s;
    Start(s);
    CoopLocalViewMgr::Plan plan = SplitPlan(CoopLocalViewMgr::Route::Alt);
    plan.stacked = true;
    plan.rect[0] = {0, 0, 1920, 540};
    plan.rect[1] = {0, 540, 1920, 540};
    CoopLocalCamFeed::Feed feed(CoopLocalCamFeed::Switches{}, [&] { return plan; });
    double eye[3] = {1.0, 2.0, 3.0}, target[3] = {4.0, 5.0, 6.0};
    const CoopLocalCamFeed::BuildNote note = feed.AnswerGameplay(0, eye, target);
    REQUIRE(note.player >= 0);
    CHECK(FromNote(note).stacked);
    CHECK_FALSE(s.NoteBuild(FromNote(note)));
    plan = SplitPlan(CoopLocalViewMgr::Route::Alt);
    CHECK_FALSE(FromNote(feed.AnswerGameplay(0, eye, target)).stacked);
}

TEST_CASE("S5 the state the renderer polls carries the four fields and leaves the view manager's alone") {
    static ViewStamp s;   // (the seam takes plain functions)
    Start(s);
    CoopLocalViewCore::Stamp seam;
    seam.fill_state = [](HosCoopViewState* st) { s.FillState(&st->upscaler, &st->unsqueezed, &st->code_q, st->stamped); };
    const CoopLocalViewMgr::Plan plan = SplitPlan(CoopLocalViewMgr::Route::Alt);
    HosCoopViewState out{};
    out.size = sizeof out;
    REQUIRE(CoopLocalViewCore::FillState(plan, seam, &out) == 1);
    CHECK(out.upscaler == HOS_COOP_VIEW_UPSCALER_FSR4);
    CHECK(out.unsqueezed == 0);                    // (no build stamped yet: the session starts squeezed)
    CHECK(out.code_q == kCodeQ);
    CHECK(out.seated == 1);
    CHECK(out.route == HOS_COOP_ROUTE_ALT);
    CHECK(out.views == 2);
    REQUIRE(s.NoteBuild(In(1, 1.0)));
    REQUIRE(CoopLocalViewCore::FillState(plan, seam, &out) == 1);
    CHECK(out.unsqueezed == 1);
    CHECK(out.stamped[0] == 0);
    CHECK(out.stamped[1] == 1);
    CHECK(out.generation == 7);
    const CoopLocalViewCore::Stamp none;           // (the view manager alone: Smooth, no code)
    HosCoopViewState plain{};
    plain.size = sizeof plain;
    REQUIRE(CoopLocalViewCore::FillState(plan, none, &plain) == 1);
    CHECK(plain.upscaler == HOS_COOP_VIEW_UPSCALER_SMOOTH);
    CHECK(plain.code_q == 0.0f);
}

}   // TEST_SUITE

// ---- Smooth after FSR 4 is Smooth (batch 2's defect 1): an old stamped build never decides a fill again -------------
TEST_SUITE("local view tag, Smooth after FSR 4") {

namespace {
// One frame of the alternate route with both cameras standing still: each player's build, then its two fills.
// Returns how many of the four fills were stamped.
int StampedFrame(ViewStamp& s, const double e0[3], const double e1[3]) {
    int stamped = 0;
    const double* const eyes[2] = {e0, e1};
    for (int p = 0; p < 2; p++) {
        ViewStamp::BuildIn in = In(p, eyes[p][0]);
        REQUIRE(s.NoteBuild(in));
        for (int fill = 0; fill < 2; fill++) {
            Rows rows;
            int player = -1;
            if (s.Stamp(eyes[p], rows.r0, rows.r1, &player) == ViewStamp::kStamped) {
                stamped++;
                CHECK(player == p);
            }
        }
    }
    s.Tick();
    s.Report(Ready(s.Stamped(0), s.Stamped(1)));
    return stamped;
}
// One frame of the squeezed route (Smooth): NO build is noted (the view manager's own route), the rows are filled
// for the same standing cameras. Returns how many of the four fills were stamped (the fault: more than 0).
int SqueezedFrame(ViewStamp& s, const double e0[3], const double e1[3], bool* rows_touched = nullptr) {
    int stamped = 0;
    const double* const eyes[2] = {e0, e1};
    for (int p = 0; p < 2; p++)
        for (int fill = 0; fill < 2; fill++) {
            Rows rows;
            const int got = s.Stamp(eyes[p], rows.r0, rows.r1, nullptr);
            if (got == ViewStamp::kStamped) stamped++;
            CHECK(s.Again(rows.r0, rows.r1, nullptr) == got);   // (sites 1 and 2 follow site 0)
            if (rows_touched != nullptr && (rows.r0[2] != 0.0f || rows.r1[2] != 0.0f)) *rows_touched = true;
        }
    s.Tick();
    s.Report(Ready(s.Stamped(0), s.Stamped(1)));
    return stamped;
}
const double kEye0[3] = {1.0, 1.0, 2.0}, kEye1[3] = {5.0, 1.0, 2.0};
}  // namespace

TEST_CASE("T1 FSR 4 to Smooth with both cameras standing: after the last builds' own fills every fill is today's") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 300; f++) REQUIRE(StampedFrame(s, kEye0, kEye1) == 4);
    const std::uint64_t fills = s.Counts().fills;
    CHECK(fills == 1200);
    s.SetChoice(Upscaler::kSmooth);
    s.Tick();   // (the calc frame that sees the choice ends the stamping)
    int why = 0;
    CHECK_FALSE(s.Running(&why));
    // the frames right after: the last stamped builds may still be owed fills (the pipeline): they may be stamped
    int early = 0;
    for (std::uint32_t f = 0; f < kStaleTicks; f++) early += SqueezedFrame(s, kEye0, kEye1);
    CHECK(early <= static_cast<int>(4 * kStaleTicks));
    // from here on, for as long as the split lasts: never again (batch 2: 2 fills a frame for good)
    bool touched = false;
    const std::uint64_t before = s.Counts().fills, stale_before = s.Counts().stale;
    for (int f = 0; f < 3000; f++) REQUIRE(SqueezedFrame(s, kEye0, kEye1, &touched) == 0);
    CHECK_FALSE(touched);
    CHECK(s.Counts().fills == before);
    CHECK(s.Counts().stale == stale_before + 4u * 3000u);
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().unmatched == 0);
    // and the state the renderer polls says so
    std::uint8_t upscaler = 9, unsqueezed = 9;
    s.FillState(&upscaler, &unsqueezed, nullptr, nullptr);
    CHECK(upscaler == HOS_COOP_VIEW_UPSCALER_SMOOTH);
    CHECK(unsqueezed == 0);
}

TEST_CASE("T2 a build stamped just before the stop still gets its own fills") {
    ViewStamp s;
    Start(s);
    REQUIRE(StampedFrame(s, kEye0, kEye1) == 4);
    REQUIRE(s.NoteBuild(In(0, kEye0[0])));     // (stamped, its fills not come yet)
    s.SetChoice(Upscaler::kSmooth);
    s.Tick();                                  // (the stamping ends before the fills)
    Rows a, b;
    CHECK(s.Stamp(kEye0, a.r0, a.r1, nullptr) == ViewStamp::kStamped);
    CHECK(s.Stamp(kEye0, b.r0, b.r1, nullptr) == ViewStamp::kStamped);
    CHECK(a.r1[2] == b.r1[2]);
    CHECK(CodeOf(a.r1[2]) >= 1);
    for (std::uint32_t f = 0; f < kStaleTicks; f++) s.Tick();
    Rows c;
    CHECK(s.Stamp(kEye0, c.r0, c.r1, nullptr) == ViewStamp::kToday);
    CHECK(c.r1[2] == 0.0f);
    CHECK(c.r0[2] == 0.0f);
}

TEST_CASE("T3 both directions in one session: Smooth, FSR 4, Smooth, FSR 4, each truly what it says") {
    ViewStamp s;
    Start(s);
    s.SetChoice(Upscaler::kSmooth);
    s.Tick();
    for (int f = 0; f < 100; f++) REQUIRE(SqueezedFrame(s, kEye0, kEye1) == 0);   // (Smooth before FSR 4 ever ran)
    CHECK(s.Counts().stale == 0);
    for (int round = 0; round < 3; round++) {
        CAPTURE(round);
        s.SetChoice(Upscaler::kFsr4);
        s.Tick();
        REQUIRE(s.MayStamp());
        const std::uint32_t serial0 = s.Stamped(0);
        for (int f = 0; f < 200; f++) REQUIRE(StampedFrame(s, kEye0, kEye1) == 4);
        CHECK(s.Stamped(0) == serial0 + 200);
        int why = 0;
        CHECK(s.Running(&why));
        s.SetChoice(Upscaler::kSmooth);
        s.Tick();
        CHECK_FALSE(s.Running(&why));
        for (std::uint32_t f = 0; f < kStaleTicks; f++) SqueezedFrame(s, kEye0, kEye1);
        const std::uint32_t stamped0 = s.Stamped(0), stamped1 = s.Stamped(1);
        for (int f = 0; f < 500; f++) REQUIRE(SqueezedFrame(s, kEye0, kEye1) == 0);
        CHECK(s.Stamped(0) == stamped0);   // (no build is stamped while Smooth is chosen)
        CHECK(s.Stamped(1) == stamped1);
    }
    CHECK(s.Counts().losses == 0);
}

TEST_CASE("T4 the first stamped build of each player after Smooth carries the cut bit, as after any squeezed stretch") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 10; f++) REQUIRE(StampedFrame(s, kEye0, kEye1) == 4);
    s.SetChoice(Upscaler::kSmooth);
    s.Tick();
    for (int f = 0; f < 50; f++) SqueezedFrame(s, kEye0, kEye1);
    s.SetChoice(Upscaler::kFsr4);
    s.Tick();
    REQUIRE(s.NoteBuild(In(1, kEye1[0])));
    Rows rows;
    REQUIRE(s.Stamp(kEye1, rows.r0, rows.r1, nullptr) == ViewStamp::kStamped);
    CHECK(((CodeOf(rows.r1[2]) - 1) & 1) == 1);          // (player 2)
    CHECK((((CodeOf(rows.r1[2]) - 1) >> 1) & 1) == 1);   // (the cut bit: its slot's history starts anew)
    REQUIRE(s.NoteBuild(In(1, kEye1[0])));
    Rows next;
    REQUIRE(s.Stamp(kEye1, next.r0, next.r1, nullptr) == ViewStamp::kStamped);
    CHECK((((CodeOf(next.r1[2]) - 1) >> 1) & 1) == 0);
}

TEST_CASE("T5 FSR 4 chosen and lost: the standing cameras' fills are today's too, not the old builds'") {
    ViewStamp s;
    StartJudged(s);
    for (int f = 0; f < 50; f++) REQUIRE(StampedFrame(s, kEye0, kEye1) == 4);
    // the renderer stops acknowledging: three reports over the limit are a loss
    const std::uint32_t acked = s.Acked(0);
    for (int n = 0; n < 6; n++) REQUIRE(s.NoteBuild(In(0, kEye0[0])));
    for (int n = 0; n < 3; n++) s.Report(Ready(acked, s.Stamped(1)));
    REQUIRE_FALSE(s.MayStamp());
    s.Tick();
    for (std::uint32_t f = 0; f < kStaleTicks; f++) s.Tick();
    for (int f = 0; f < 200; f++) {
        Rows rows;
        REQUIRE(s.Stamp(kEye0, rows.r0, rows.r1, nullptr) == ViewStamp::kToday);
        REQUIRE(rows.r1[2] == 0.0f);
        s.Tick();
    }
    CHECK(s.Counts().stale == 200);
}

TEST_CASE("T6 with the guard off (LICHII_COOP_LOCAL_STALE_GUARD=0) the old fault is back: Smooth stays stamped") {
    ViewStamp s;
    ViewStamp::Config c;
    c.stale_guard = false;
    s.Configure(c);
    Start(s);
    for (int f = 0; f < 50; f++) REQUIRE(StampedFrame(s, kEye0, kEye1) == 4);
    s.SetChoice(Upscaler::kSmooth);
    s.Tick();
    for (int f = 0; f < 100; f++) REQUIRE(SqueezedFrame(s, kEye0, kEye1) == 4);
    CHECK(s.Counts().stale == 0);
}

TEST_CASE("T7 a camera that moved is today's with or without the guard, and nothing is counted for it") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 50; f++) REQUIRE(StampedFrame(s, kEye0, kEye1) == 4);
    s.SetChoice(Upscaler::kSmooth);
    s.Tick();
    for (std::uint32_t f = 0; f < kStaleTicks + 1; f++) s.Tick();
    const double moved[3] = {1.5, 1.0, 2.0};
    Rows rows;
    CHECK(s.Stamp(moved, rows.r0, rows.r1, nullptr) == ViewStamp::kToday);
    CHECK(s.Counts().stale == 0);
    CHECK(s.Counts().unmatched == 0);
}

}  // TEST_SUITE

// ---- fsr4-drop: batch 4's defect "after a scene change the renderer stopped acknowledging" ---------------------------
// The numbers in these cases are the logs' (Coop-v3/rounds/am1r2/tlog.txt 10:02:05 - 10:04:18, am0r4 10:29:04,
// f3r3 05:48:32): a load is about 4 s of whole pictures; the squeezed route's own build comes once on the frame the
// plan lags behind, when the split is left and when it is entered again; each such build has two fills.

TEST_SUITE("local view tag, FSR 4 after a scene change (fsr4-drop)") {

namespace {
const double kD0[3] = {1.0, 1.0, 2.0}, kD1[3] = {5.0, 1.0, 2.0};
const double kNobody[3] = {40.0, 3.0, -7.0};   // (the squeezed route's own build: an eye no build was noted with)
bool PlanWhole() { return false; }
bool PlanSplit() { return true; }

// One stamped frame: each player's build, its two fills, the calc tick, a report that acknowledges both.
int Frame(ViewStamp& s) {
    int stamped = 0;
    const double* const eyes[2] = {kD0, kD1};
    for (int p = 0; p < 2; p++) {
        if (!s.NoteBuild(In(p, eyes[p][0]))) continue;
        for (int fill = 0; fill < 2; fill++) {
            Rows rows;
            if (s.Stamp(eyes[p], rows.r0, rows.r1, nullptr, PlanSplit) == ViewStamp::kStamped) stamped++;
        }
    }
    s.Tick();
    s.Report(Ready(s.Stamped(0), s.Stamped(1)));
    return stamped;
}
// The squeezed route's own build of one frame: two part-shaped fills that no build was noted for. Returns the answers.
struct Stray {
    int a = 0, b = 0;
};
Stray StrayBuild(ViewStamp& s, bool (*plan)()) {
    Stray r;
    Rows x, y;
    r.a = s.Stamp(kNobody, x.r0, x.r1, nullptr, plan);
    r.b = s.Stamp(kNobody, y.r0, y.r1, nullptr, plan);
    CHECK(x.r1[2] == 0.0f);
    CHECK(y.r1[2] == 0.0f);
    return r;
}
// Calc frames of a whole picture (a load, a pause): no build, whole-shaped fills, the report stays ready.
void Whole(ViewStamp& s, int frames) {
    for (int f = 0; f < frames; f++) {
        WholeRows whole;
        CHECK(s.Stamp(kD0, whole.r0, whole.r1, nullptr, PlanWhole) == ViewStamp::kToday);
        s.Tick();
        s.Report(Ready(s.Stamped(0), s.Stamped(1)));
    }
}
// Calc frames of the squeezed split (the route while lost): no build is noted, part-shaped fills of moving cameras.
void Squeezed(ViewStamp& s, int frames) {
    for (int f = 0; f < frames; f++) {
        Rows a, b;
        const double e0[3] = {100.0 + f, 0.0, 0.0}, e1[3] = {200.0 + f, 0.0, 0.0};
        CHECK(s.Stamp(e0, a.r0, a.r1, nullptr, PlanWhole) == ViewStamp::kToday);
        CHECK(s.Stamp(e1, b.r0, b.r1, nullptr, PlanWhole) == ViewStamp::kToday);
        s.Tick();
        s.Report(Ready(s.Acked(0), s.Acked(1)));
    }
}
// The renderer routes nothing: `builds` builds of each player go unacknowledged. Returns whether stamping was lost.
bool Unacknowledged(ViewStamp& s, int builds) {
    const std::uint32_t a0 = s.Acked(0), a1 = s.Acked(1);
    for (int n = 0; n < builds; n++) {
        s.NoteBuild(In(0, kD0[0])), s.NoteBuild(In(1, kD1[0]));
        s.Tick();
        s.Report(Ready(a0, a1));
    }
    if (s.MayStamp()) return false;
    s.Tick();   // (the calc frame after the loss ends the unsqueezed state: H7)
    return true;
}
// One scene change as the logs show it. Returns the calc frames from the first split frame until builds are stamped
// again (0: the first split frame was stamped), or -1 when they were not within `most` frames.
int SceneChange(ViewStamp& s, int most = 2000) {
    StrayBuild(s, PlanWhole);            // (the frame that left the split: the plan is whole already)
    s.Tick();
    Whole(s, 200);                       // (the load)
    StrayBuild(s, PlanSplit);            // (the first split frame: the old code is split, the plan a frame behind)
    s.Tick();
    for (int f = 0; f <= most; f++) {
        if (s.MayStamp() && Frame(s) == 4) return f;
        if (!s.MayStamp()) Squeezed(s, 1);
    }
    return -1;
}
}  // namespace

TEST_CASE("D1 a scene change costs nothing: the squeezed route's own builds at both ends are today's, FSR 4 from the first split frame") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 50; f++) REQUIRE(Frame(s) == 4);
    // leaving: the plan is whole, the old code still builds one part-shaped view
    const Stray leave = StrayBuild(s, PlanWhole);
    CHECK(leave.a == ViewStamp::kToday);
    CHECK(leave.b == ViewStamp::kToday);
    s.Tick();
    Whole(s, 200);
    CHECK(s.MayStamp());                 // (the handshake never broke: stamping is still "on" over the load)
    // entering: the plan is a frame behind the old code; the stray build's fills come when the plan is split already
    const Stray enter = StrayBuild(s, PlanSplit);
    CHECK(enter.a == ViewStamp::kToday);
    CHECK(enter.b == ViewStamp::kToday);
    CHECK(s.MayStamp());
    s.Tick();
    for (int f = 0; f < 50; f++) REQUIRE(Frame(s) == 4);
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().unmatched == 0);
    CHECK(s.Counts().idle == 4);
    int why = 0;
    CHECK(s.Running(&why));
}

TEST_CASE("D2 am1r2 replayed: eleven scene changes, no loss, FSR 4 at the first split frame each time") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 50; f++) REQUIRE(Frame(s) == 4);
    for (int change = 0; change < 11; change++) {
        CAPTURE(change);
        CHECK(SceneChange(s) == 0);
        for (int f = 0; f < 100; f++) REQUIRE(Frame(s) == 4);
    }
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().idle == 44);
}

TEST_CASE("D3 THE STUCK CASE as built (the switches off): the third scene change ends FSR 4 for the session") {
    ViewStamp s;
    ViewStamp::Config before;
    before.idle_guard = false, before.rearm = false, before.ack_grace = 0;
    s.Configure(before);
    Start(s);
    for (int f = 0; f < 50; f++) REQUIRE(Frame(s) == 4);
    for (int change = 1; change <= 3; change++) {
        CAPTURE(change);
        const Stray leave = StrayBuild(s, PlanWhole);
        CHECK(leave.a == ViewStamp::kUntouched);   // (held by the renderer: "a half-shaped camera without a view code")
        CHECK(leave.b == ViewStamp::kUntouched);
        s.Tick();
        Whole(s, 200);
        CHECK(s.MayStamp());                       // (2 counted, nothing cleared them over the load)
        StrayBuild(s, PlanSplit);
        CHECK_FALSE(s.MayStamp());                 // (the third: "the renderer stopped acknowledging")
        s.Tick();                                  // (the calc frame after it: squeezed from here)
        CHECK(s.Counts().losses == change);
        CHECK(s.Counts().unmatched == 4u * static_cast<unsigned>(change));   // (the log's "no build" +2 and +2)
        CHECK(s.LossWhy() == kLossNoBuild);
        int why = 0;
        CHECK_FALSE(s.Running(&why));
        CHECK(why == ViewStamp::kWhyLost);
        Squeezed(s, static_cast<int>(kRetryAfter) - 3);
        CHECK_FALSE(s.MayStamp());                 // (Smooth for 600 calc frames: the 11-16 s of the logs)
        Squeezed(s, 2);
        if (change < 3) {
            REQUIRE(s.MayStamp());
            for (int f = 0; f < 50; f++) REQUIRE(Frame(s) == 4);
        }
    }
    Squeezed(s, 5000);
    CHECK_FALSE(s.MayStamp());                     // (am1r2 from 10:04:18: Smooth to the end of the launch)
    CHECK_FALSE(s.WillRetry());
}

TEST_CASE("D4 the wait after a loss is 45 calc frames, doubled for each loss in a row, never more than 600") {
    CHECK(RetryWait(0) == 45);
    CHECK(RetryWait(1) == 45);
    CHECK(RetryWait(2) == 90);
    CHECK(RetryWait(3) == 180);
    CHECK(RetryWait(4) == 360);
    CHECK(RetryWait(5) == 600);
    CHECK(RetryWait(6) == 600);
    CHECK(RetryWait(1000) == 600);
    static_assert(kWatchdogTicks > kRetryMost);
    static_assert(kRetryFirst + kRearmSettle < 100);   // (2 s at 50 calc frames a second)
    static_assert(kAckGrace >= 100 && kAckGrace <= kReportStale);   // (the old watch's kick at 1.5 s fits; a silent renderer still ends it)
    static_assert(kIdleMost == 4);
}

TEST_CASE("D5 with the grace off, a renderer that does not take the split back after a pause: lost in a few frames, stamped again 45 calc frames later") {
    ViewStamp s;
    StartJudged(s);
    for (int f = 0; f < 400; f++) REQUIRE(Frame(s) == 4);
    Whole(s, 250);                                 // (the pause)
    REQUIRE(Unacknowledged(s, 8));                 // (am0r4 10:29:04: stamped 8999 9002, acknowledged 8993)
    CHECK(s.Counts().losses == 1);
    CHECK(s.LossWhy() == kLossAck);
    CHECK(s.Row() == 1);
    CHECK(s.WillRetry());
    const std::uint32_t left = s.RetryIn();
    CHECK(left <= kRetryFirst);
    CHECK(left > 0);
    Squeezed(s, static_cast<int>(left) - 1);
    CHECK_FALSE(s.MayStamp());
    Squeezed(s, 1);
    REQUIRE(s.MayStamp());
    CHECK(s.RetryIn() == 0);
    for (int f = 0; f < 50; f++) REQUIRE(Frame(s) == 4);
    int why = 0;
    CHECK(s.Running(&why));
    CHECK(s.Counts().rearms == 0);
}

TEST_CASE("D6 losses never end FSR 4: forty in a row, each tried again within 600 calc frames") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);   // (past the grace of the session's first split)
    for (int loss = 1; loss <= 40; loss++) {
        CAPTURE(loss);
        REQUIRE(Unacknowledged(s, 8));
        CHECK(s.Counts().losses == loss);
        CHECK(s.Row() == loss);
        const std::uint32_t wait = s.RetryIn();
        CHECK(wait <= RetryWait(loss));
        // (the frames of the try itself are part of the wait; the fourth of a row is cut so that the row's waits add
        //  up to 600 from its first loss: D12)
        if (loss != 4) CHECK(wait + 8 >= RetryWait(loss));
        CHECK(wait <= kRetryMost);
        Squeezed(s, static_cast<int>(wait));
        REQUIRE(s.MayStamp());                     // (never "never")
        REQUIRE(Frame(s) == 4);                    // (the try: stamped at once, the cut bit as after any squeezed stretch)
    }
    // and one that holds: the row ends, the next loss costs the short wait again
    for (int f = 0; f < static_cast<int>(kSteadyTicks) + 5; f++) REQUIRE(Frame(s) == 4);
    REQUIRE(Unacknowledged(s, 8));
    CHECK(s.Row() == 1);
    CHECK(s.RetryIn() <= kRetryFirst);
}

TEST_CASE("D7 a whole-picture moment while lost cuts the wait: stamped 10 calc frames after the split is back") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);   // (past the grace of the session's first split)
    REQUIRE(Unacknowledged(s, 8));
    Squeezed(s, static_cast<int>(s.RetryIn()));
    REQUIRE(s.MayStamp());
    REQUIRE(Frame(s) == 4);
    REQUIRE(Unacknowledged(s, 8));                 // (the second in a row: 90 calc frames)
    CHECK(s.Row() == 2);
    Squeezed(s, 6);
    const std::uint32_t before = s.RetryIn();
    CHECK(before > 60);
    Whole(s, 15);                                  // (the kick "whole for 15 frames, then split again", or a pause)
    CHECK(s.Counts().rearms == 0);
    Squeezed(s, 1);                                // (the first split frame after it)
    CHECK(s.Counts().rearms == 1);
    CHECK(s.RearmWhy() == kRearmMoment);
    CHECK(s.RetryIn() <= kRearmSettle);
    CHECK_FALSE(s.MayStamp());                     // (the split is given its first frames)
    Squeezed(s, static_cast<int>(kRearmSettle));
    REQUIRE(s.MayStamp());
    for (int f = 0; f < 50; f++) REQUIRE(Frame(s) == 4);
}

TEST_CASE("D7b a hitch is not a moment, and from the third loss in a row a moment no longer cuts the wait") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);   // (past the grace of the session's first split)
    REQUIRE(Unacknowledged(s, 8));
    Squeezed(s, 5);
    const std::uint32_t before = s.RetryIn();
    for (std::uint32_t f = 0; f + 1 < kMomentTicks; f++) s.Tick();   // (fills 8 calc frames apart: the game's own hitch)
    Squeezed(s, 1);
    CHECK(s.Counts().rearms == 0);
    CHECK(s.RetryIn() == before - kMomentTicks);
    Squeezed(s, static_cast<int>(s.RetryIn()));
    for (int loss = 2; loss <= kRearmRow; loss++) {
        REQUIRE(s.MayStamp());
        REQUIRE(Frame(s) == 4);
        REQUIRE(Unacknowledged(s, 8));
        if (loss < kRearmRow) Squeezed(s, static_cast<int>(s.RetryIn()));
    }
    CHECK(s.Row() == kRearmRow);
    Squeezed(s, 3);
    const std::uint32_t left = s.RetryIn();
    Whole(s, 30);
    Squeezed(s, 1);
    CHECK(s.Counts().rearms == 0);                 // (left to the timer)
    CHECK(s.RetryIn() == left - 31);
}

TEST_CASE("D8 the watchdog: a loss nothing ended is cleared after its longest wait, with its reason") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);   // (past the grace of the session's first split)
    REQUIRE(Unacknowledged(s, 8));
    int why = 0;
    CHECK_FALSE(s.Running(&why));
    CHECK(why == ViewStamp::kWhyLost);
    // a long menu: no split frame, no build, only whole pictures and reports
    for (std::uint32_t f = 0; f < kWatchdogTicks - 20; f++) s.Tick(), s.Report(Ready(s.Acked(0), s.Acked(1)));
    CHECK_FALSE(s.Running(&why));
    CHECK(why == ViewStamp::kWhyLost);
    CHECK(s.Counts().rearms == 0);
    for (int f = 0; f < 20; f++) s.Tick(), s.Report(Ready(s.Acked(0), s.Acked(1)));
    CHECK(s.Counts().rearms == 1);
    CHECK(s.RearmWhy() == kRearmWatchdog);
    CHECK(s.Row() == 0);
    CHECK_FALSE(s.Running(&why));
    CHECK(why == HOS_COOP_VIEW_WHY_READY);         // (no longer "lost": only the renderer's own word is left)
    CHECK(s.MayStamp());
    CHECK(s.RetryIn() == 0);
    REQUIRE(Frame(s) == 4);
}

TEST_CASE("D9 no state holds FSR 4 back for good: whatever the losses, a ready renderer is stamped again within the longest wait") {
    ViewStamp s;
    Start(s);
    std::uint32_t seed = 12345;
    const auto rnd = [&](std::uint32_t n) {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) % n;
    };
    int worst = 0;
    for (int round = 0; round < 300; round++) {
        CAPTURE(round);
        for (std::uint32_t f = rnd(400); f > 0; f--) Frame(s);
        switch (rnd(4)) {
        case 0: Unacknowledged(s, 8); break;
        case 1: {
            Rows x;
            for (int n = 0; n < 4; n++) s.NoteBuild(In(0, kD0[0])), s.Stamp(kNobody, x.r0, x.r1, nullptr, PlanSplit);
            break;
        }
        case 2: Whole(s, static_cast<int>(rnd(900))); break;
        default: StrayBuild(s, rnd(2) ? PlanSplit : PlanWhole); break;
        }
        int waited = 0;
        while (!s.MayStamp() && waited <= 2000) rnd(8) == 0 ? Whole(s, 1) : Squeezed(s, 1), waited++;
        REQUIRE(waited <= static_cast<int>(kRetryMost));
        if (waited > worst) worst = waited;
        REQUIRE(Frame(s) == 4);
    }
    CHECK(worst <= static_cast<int>(kRetryMost));
    CHECK(s.WillRetry());
}

TEST_CASE("D10 an acknowledgement that ran ahead of the serials and stands still: counted by default, a loss only with the switch on") {
    ViewStamp s;
    ViewStamp::Config on;
    on.ack_still = true;                           // (LICHII_COOP_LOCAL_ACK_STILL=1)
    s.Configure(on);
    Start(s);
    // the renderer's count ran ahead (a frame with the code of the one before reads as 8 builds later): am0r4 9002 / 9076
    const std::uint32_t ahead = 74;
    for (int f = 0; f < 200; f++) {
        REQUIRE(s.NoteBuild(In(0, kD0[0])));
        REQUIRE(s.NoteBuild(In(1, kD1[0])));
        s.Tick();
        s.Report(Ready(s.Stamped(0) + ahead, s.Stamped(1) + ahead));
    }
    CHECK(s.Counts().losses == 0);                 // (ahead and moving: the renderer routes)
    const std::uint32_t a0 = s.Stamped(0) + ahead, a1 = s.Stamped(1) + ahead;
    int builds = 0;
    while (s.MayStamp() && builds < 200) {
        s.NoteBuild(In(0, kD0[0])), s.NoteBuild(In(1, kD1[0]));
        s.Tick();
        s.Report(Ready(a0, a1));                   // (it routes nothing any more; the old watch reads "74 ahead": fine)
        builds++;
    }
    CHECK(builds <= 4 * kHardAhead + 4);           // (16 builds without a change, then three reports)
    CHECK(s.Counts().losses == 1);
    CHECK(s.LossWhy() == kLossStill);

    CHECK(s.Counts().still == 0);

    // the default: the same renderer is not lost (the review: as a loss the rule made drops of two returns that healed,
    // am1 08:39:44 and am1r3 10:55:13); every time the rule would have said "lost" is counted for the log
    CHECK_FALSE(ViewStamp::Config().ack_still);
    ViewStamp off;
    Start(off);
    for (int f = 0; f < 400; f++) {
        REQUIRE(off.NoteBuild(In(0, kD0[0])));
        off.Tick();
        off.Report(Ready(500, 500));
    }
    CHECK(off.Counts().losses == 0);
    CHECK(off.Counts().still >= 10);
    int why = 0;
    CHECK(off.Running(&why));
}

TEST_CASE("D11 the guard does not hide a real miss: fills without a build right after stamped builds still count and lose") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 50; f++) REQUIRE(Frame(s) == 4);
    REQUIRE(s.NoteBuild(In(0, kD0[0])));
    Rows x;
    CHECK(s.Stamp(kNobody, x.r0, x.r1, nullptr, PlanSplit) == ViewStamp::kUntouched);
    CHECK(s.Stamp(kNobody, x.r0, x.r1, nullptr, PlanSplit) == ViewStamp::kUntouched);
    CHECK(s.MayStamp());
    CHECK(s.Stamp(kNobody, x.r0, x.r1, nullptr, PlanSplit) == ViewStamp::kUntouched);
    CHECK_FALSE(s.MayStamp());
    CHECK(s.LossWhy() == kLossNoBuild);
    CHECK(s.Counts().idle == 0);
    CHECK(std::string(LossText(kLossNoBuild)).find("no stamped build") != std::string::npos);
    CHECK(std::string(RearmText(kRearmWatchdog)).find("watchdog") != std::string::npos);
}

// ---- the review round (Coop/work-split/fsr4-drop/REVIEW.md): the guard's bound, the grace, the waits of a row -------

namespace {
// Calc frames of a renderer that routes nothing while the module stamps: both players' builds and their fills, the
// calc tick, a report whose acknowledgement stands where it stood. Stops at a loss; returns the frames it stamped.
int Deaf(ViewStamp& s, int frames) {
    const std::uint32_t a0 = s.Acked(0), a1 = s.Acked(1);
    const double* const eyes[2] = {kD0, kD1};
    int n = 0;
    for (; n < frames && s.MayStamp(); n++) {
        for (int p = 0; p < 2; p++) {
            if (!s.NoteBuild(In(p, eyes[p][0]))) continue;
            Rows a, b;
            s.Stamp(eyes[p], a.r0, a.r1, nullptr, PlanSplit), s.Stamp(eyes[p], b.r0, b.r1, nullptr, PlanSplit);
        }
        s.Tick();
        s.Report(Ready(a0, a1));
    }
    return n;
}
// One calc frame of a split that goes on with no build noted (the old code is split, the feed is not asked): two
// part-shaped fills of moving cameras, the plan says a stamped split. Returns how many were left to today's lines.
int NobodysFrame(ViewStamp& s, int f) {
    Rows a, b;
    const double e0[3] = {300.0 + f, 0.0, 0.0}, e1[3] = {400.0 + f, 0.0, 0.0};
    const int today = (s.Stamp(e0, a.r0, a.r1, nullptr, PlanSplit) == ViewStamp::kToday ? 1 : 0) +
                      (s.Stamp(e1, b.r0, b.r1, nullptr, PlanSplit) == ViewStamp::kToday ? 1 : 0);
    s.Tick();
    s.Report(Ready(s.Stamped(0), s.Stamped(1)));
    return today;
}
}  // namespace

TEST_CASE("D12 the guard is bounded: a split that goes on with no build noted is a loss after four calc frames, never Smooth under a row that says FSR 4") {
    // (the review's masked-smooth.cpp: stamped play, 10 calc frames with no part-shaped fill, then part-shaped fills
    //  that no build is noted for while the plan says a stamped split, 3000 calc frames, about 65 s)
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);
    for (int f = 0; f < 10; f++) s.Tick(), s.Report(Ready(s.Stamped(0), s.Stamped(1)));
    int why = 0;
    // frames 1 and 2: four fills left alone, as at a change of the picture
    CHECK(NobodysFrame(s, 0) == 2);
    CHECK(NobodysFrame(s, 1) == 2);
    CHECK(s.Counts().idle == 4);
    CHECK(s.Counts().idle_over == 0);
    CHECK(s.Running(&why));
    // frame 3: past the bound, counted as before the guard (left to the renderer, which holds them)
    CHECK(NobodysFrame(s, 2) == 0);
    CHECK(s.Counts().idle == 4);
    CHECK(s.Counts().idle_over == 2);
    CHECK(s.Counts().unmatched == 2);
    CHECK(s.Counts().losses == 0);
    // frame 4: the third counted fill is the loss; the calc tick after it ends the unsqueezed state
    NobodysFrame(s, 3);
    CHECK(s.Counts().losses == 1);
    CHECK(s.LossWhy() == kLossNoBuild);
    CHECK_FALSE(s.Running(&why));
    CHECK(why == ViewStamp::kWhyLost);
    CHECK(RowValue(Upscaler::kFsr4, true, s.Running(nullptr)) == "FSR 4 (now: Smooth)");
    std::uint8_t upscaler = 9, unsqueezed = 9;
    float q = 0.0f;
    std::uint32_t stamped[2] = {};
    s.FillState(&upscaler, &unsqueezed, &q, stamped);
    CHECK(unsqueezed == 0);
    // and for the rest of the 65 s: today's squeeze under a row that says so, never "FSR 4" alone
    int today = 0;
    for (int f = 4; f < 3000; f++) {
        today += NobodysFrame(s, f);
        REQUIRE_FALSE(s.Running(&why));
    }
    CHECK(today == 2 * 2996);
    CHECK(s.Counts().idle == 4);                   // (the guard left four alone in all)
    s.FillState(&upscaler, &unsqueezed, &q, stamped);
    CHECK(unsqueezed == 0);
    CHECK(RowValue(Upscaler::kFsr4, true, s.Running(nullptr)) == "FSR 4 (now: Smooth)");
}

TEST_CASE("D12b the bound is per change of the picture: stray builds with a whole-picture moment or a stamped fill between them never add up") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);
    // twenty changes with no stamped frame between them (a load into a cutscene into a load ...): 2 fills each
    for (int change = 0; change < 20; change++) {
        CAPTURE(change);
        const Stray a = StrayBuild(s, change % 2 ? PlanSplit : PlanWhole);
        CHECK(a.a == ViewStamp::kToday);
        CHECK(a.b == ViewStamp::kToday);
        s.Tick();
        Whole(s, 30);
    }
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().idle == 40);
    CHECK(s.Counts().idle_over == 0);
    // two stray builds in a row (4 fills) are still left alone; a stamped fill starts the row again
    // (the plan is whole in these two frames: with the plan a stamped split and a stamped build a frame old it is a
    //  real miss, D11)
    for (int round = 0; round < 5; round++) {
        StrayBuild(s, PlanWhole), s.Tick();
        const Stray b = StrayBuild(s, PlanWhole);
        CHECK(b.b == ViewStamp::kToday);
        s.Tick();
        for (int f = 0; f < 20; f++) REQUIRE(Frame(s) == 4);
    }
    CHECK(s.Counts().idle == 60);
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().idle_over == 0);
    // with the guard off nothing of this exists (D3)
    ViewStamp off;
    ViewStamp::Config c;
    c.idle_guard = false;
    off.Configure(c);
    Start(off);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(off) == 4);
    for (int f = 0; f < 10; f++) off.Tick(), off.Report(Ready(off.Stamped(0), off.Stamped(1)));
    NobodysFrame(off, 0), NobodysFrame(off, 1);
    CHECK(off.Counts().losses == 1);               // (today: a loss at the third fill)
    CHECK(off.Counts().idle == 0);
    CHECK(off.Counts().idle_over == 0);
}

TEST_CASE("D13 the grace: a renderer that takes the split back late after a pause is not lost (the watch waits 120 calc frames)") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);
    CHECK(s.Counts().returns == 1);                // (the session's first split)
    CHECK(s.GraceLeft() == 0);
    Whole(s, 250);                                 // (the pause)
    // am0r4 10:29:04, am2 08:49:57, fy3 09:30:25: no build routed from the first split frame; the old watch's kick at
    // 1.5 s (75 calc frames) heals it. Until then the builds stay stamped and nothing is lost.
    CHECK(Deaf(s, 90) == 90);
    CHECK(s.Counts().returns == 2);
    CHECK(s.Counts().losses == 0);
    CHECK(s.GraceLeft() == kAckGrace - 90);
    int why = 0;
    CHECK(s.Running(&why));
    for (int f = 0; f < 200; f++) REQUIRE(Frame(s) == 4);
    CHECK(s.Counts().losses == 0);
    CHECK(s.GraceLeft() == 0);
    // am1 08:41:29, fy1 09:07:00, am2 08:54:40: routed at first, then nothing from about 1 s on, until the kick
    Whole(s, 250);
    for (int f = 0; f < 50; f++) REQUIRE(Frame(s) == 4);
    CHECK(Deaf(s, 45) == 45);
    for (int f = 0; f < 200; f++) REQUIRE(Frame(s) == 4);
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().returns == 3);
    // once the grace is over the watch is what it was: lost within 8 builds
    REQUIRE(Unacknowledged(s, 8));
    CHECK(s.Counts().losses == 1);
    CHECK(s.LossWhy() == kLossAck);
}

TEST_CASE("D13b the grace is bounded: a renderer that never takes the split back is lost when the 120 calc frames are over") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);
    Whole(s, 250);
    const int stamped = Deaf(s, 1000);
    CHECK(stamped >= static_cast<int>(kAckGrace));
    CHECK(stamped <= static_cast<int>(kAckGrace) + 4);
    CHECK(s.Counts().losses == 1);
    CHECK(s.LossWhy() == kLossAck);                // (three reports after the grace: "its acknowledgement fell behind")
    // the longer grace of the switch (LICHII_COOP_LOCAL_ACK_GRACE=240: both of the old watch's kicks fit)
    ViewStamp wide;
    ViewStamp::Config c;
    c.ack_grace = 240;
    wide.Configure(c);
    Start(wide);
    for (int f = 0; f < 300; f++) REQUIRE(Frame(wide) == 4);
    Whole(wide, 250);
    CHECK(Deaf(wide, 230) == 230);
    for (int f = 0; f < 100; f++) REQUIRE(Frame(wide) == 4);
    CHECK(wide.Counts().losses == 0);
    c.ack_grace = 100000;
    wide.Configure(c);
    CHECK(wide.GraceTicks() == kAckGraceMost);
    c.ack_grace = -5;
    wide.Configure(c);
    CHECK(wide.GraceTicks() == 0);
}

TEST_CASE("D13d graces do not chain for good: after three returns with nothing acknowledged the fourth is judged at once") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);
    Whole(s, 250);
    // (whole frames in which the renderer acknowledges nothing either: Whole() above reports every build acknowledged)
    const auto whole_deaf = [&](int frames) {
        for (int f = 0; f < frames; f++) {
            WholeRows whole;
            CHECK(s.Stamp(kD0, whole.r0, whole.r1, nullptr, PlanWhole) == ViewStamp::kToday);
            s.Tick();
            s.Report(Ready(s.Acked(0), s.Acked(1)));
        }
    };
    for (int back = 1; back <= kGraceRow; back++) {    // (the return, the old watch's first kick, its second)
        CAPTURE(back);
        CHECK(Deaf(s, 60) == 60);
        whole_deaf(70);                                // (its grace is over when the next return comes)
    }
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().returns == 1u + kGraceRow);
    CHECK(Deaf(s, 60) <= 8);                           // (the fourth: no grace)
    CHECK(s.Counts().losses == 1);
    CHECK(s.Counts().returns_judged == 1);
    // a renderer that acknowledges between the returns never meets this: forty pauses, each taken back late
    ViewStamp t;
    Start(t);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(t) == 4);
    for (int pause = 0; pause < 40; pause++) {
        CAPTURE(pause);
        Whole(t, 30);
        CHECK(Deaf(t, 90) == 90);
        for (int f = 0; f < 5; f++) REQUIRE(Frame(t) == 4);
    }
    CHECK(t.Counts().losses == 0);
    CHECK(t.Counts().returns_judged == 0);
}

TEST_CASE("D13c with the grace off the same return is the loss of the logs (trigger B as built)") {
    ViewStamp s;
    StartJudged(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);
    Whole(s, 250);
    const int stamped = Deaf(s, 90);
    CHECK(stamped <= 8);                           // (am0r4 10:29:04: lost 0.26 s after the split, player 1 six builds ahead)
    CHECK(s.Counts().losses == 1);
    CHECK(s.LossWhy() == kLossAck);
    CHECK(s.Counts().returns == 0);
    CHECK(s.GraceLeft() == 0);
}

TEST_CASE("D14 the first split of a session and the first after player 2 came back are returns too, a retry after a plain wait is not") {
    ViewStamp s;
    Start(s);
    CHECK(Deaf(s, 100) == 100);                    // (sak0r2 11:14:27: lost 0.5 s after the join, player 2 six builds ahead)
    CHECK(s.Counts().losses == 0);
    for (int f = 0; f < 200; f++) REQUIRE(Frame(s) == 4);
    s.Reset();                                     // (player 2 left)
    Whole(s, 3);
    CHECK(Deaf(s, 100) == 100);                    // (and joined again)
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().returns == 2);
    for (int f = 0; f < 200; f++) REQUIRE(Frame(s) == 4);
    // a loss, the plain wait on the squeezed split (part-shaped fills every calc frame: the split never went away),
    // the retry: judged at once
    REQUIRE(Unacknowledged(s, 8));
    Squeezed(s, static_cast<int>(s.RetryIn()));
    REQUIRE(s.MayStamp());
    CHECK(s.GraceLeft() == 0);
    CHECK(Deaf(s, 100) <= 8);
    CHECK(s.Counts().losses == 2);
    CHECK(s.Counts().returns == 2);
}

TEST_CASE("D15 while lost, the split that comes back from the old watch's kick is a return: the retry 10 calc frames later has the grace") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);
    REQUIRE(Unacknowledged(s, 8));
    Squeezed(s, 6);
    Whole(s, 15);                                  // (the kick on the squeezed route: whole for 15 frames)
    Squeezed(s, 1 + static_cast<int>(kRearmSettle));
    REQUIRE(s.MayStamp());
    CHECK(s.Counts().rearms == 1);
    CHECK(s.GraceLeft() > 100);
    CHECK(Deaf(s, 60) == 60);                      // (the renderer takes this split back late as well)
    for (int f = 0; f < 200; f++) REQUIRE(Frame(s) == 4);
    CHECK(s.Counts().losses == 1);
}

TEST_CASE("D16 the grace hides nothing else: not ready, Smooth and a silent renderer end the stamping inside it as always") {
    {
        ViewStamp s;
        Start(s);
        for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);
        Whole(s, 250);
        for (int f = 0; f < 5; f++) REQUIRE(Frame(s) == 4);
        REQUIRE(s.GraceLeft() > 0);
        s.Report(NotReady(HOS_COOP_VIEW_WHY_VRAM));
        CHECK_FALSE(s.MayStamp());
        CHECK_FALSE(s.NoteBuild(In(0, kD0[0])));
        int why = 0;
        CHECK_FALSE(s.Running(&why));
        CHECK(why == HOS_COOP_VIEW_WHY_VRAM);
        CHECK(s.Counts().losses == 0);
    }
    {
        ViewStamp s;
        Start(s);
        for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);
        Whole(s, 250);
        for (int f = 0; f < 5; f++) REQUIRE(Frame(s) == 4);
        s.SetChoice(Upscaler::kSmooth);
        CHECK_FALSE(s.MayStamp());
        CHECK_FALSE(s.NoteBuild(In(0, kD0[0])));
        Rows rows;
        s.Tick();
        for (std::uint32_t f = 0; f <= kStaleTicks; f++) s.Tick();
        CHECK(s.Stamp(kD0, rows.r0, rows.r1, nullptr, PlanSplit) == ViewStamp::kToday);
        CHECK(rows.r1[2] == 0.0f);
    }
    {
        ViewStamp s;
        Start(s);
        for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);
        Whole(s, 250);
        int stamped = 0;                           // (no report at all from the return on)
        for (int f = 0; f < 400 && s.MayStamp(); f++) stamped += s.NoteBuild(In(0, kD0[0])) ? 1 : 0, s.Tick();
        CHECK(stamped == static_cast<int>(kReportStale) + 1);   // (silent after 120 calc frames without a report: H11)
        CHECK(s.Counts().losses == 0);
        CHECK(s.LossWhy() == kLossNone);
        int why = 0;
        CHECK_FALSE(s.Running(&why));
        CHECK(why == ViewStamp::kWhyNoReport);
    }
}

TEST_CASE("D17 a row of retries is never slower than the one wait it replaces: a renderer deaf for up to 600 calc frames is stamped by then") {
    for (const int deaf : {30, 60, 100, 200, 300, 400, 500, 590}) {
        CAPTURE(deaf);
        ViewStamp s;
        StartJudged(s);                            // (no grace: the waits alone)
        for (int f = 0; f < 400; f++) REQUIRE(Frame(s) == 4);
        int back = -1, held = 0;
        for (int f = 0; f < 3000 && back < 0; f++) {
            if (!s.MayStamp()) {
                Squeezed(s, 1), held = 0;
            } else if (f < deaf) {
                Deaf(s, 1), held = 0;
            } else if (Frame(s) == 4 && ++held == 50) {
                back = f - 49;
            }
        }
        CHECK(back >= deaf);
        CHECK(back <= static_cast<int>(kRetryAfter) + 12);   // (the old rule: one loss, the retry 600 frames after it)
        CHECK(s.Counts().losses <= 4);
        if (deaf <= 30) CHECK(back <= 60);
        if (deaf <= 100) CHECK(back <= 160);
    }
}

TEST_CASE("D18 the watchdog re-arms only while FSR 4 is the choice") {
    ViewStamp s;
    Start(s);
    for (int f = 0; f < 150; f++) REQUIRE(Frame(s) == 4);
    REQUIRE(Unacknowledged(s, 8));
    s.SetChoice(Upscaler::kSmooth);
    for (std::uint32_t f = 0; f < 3 * kWatchdogTicks; f++) s.Tick(), s.Report(Ready(s.Acked(0), s.Acked(1)));
    CHECK(s.Counts().rearms == 0);
    CHECK_FALSE(s.MayStamp());
    s.SetChoice(Upscaler::kFsr4);                  // (picked again: tried at once, as always)
    CHECK(s.MayStamp());
    CHECK(s.Counts().rearms == 0);
}

}  // TEST_SUITE
