// Tests for rc2r1-fsr-qs (B103): FSR 4 per half stays on through a quick-swap carousel. lichii/hook/coop_local_viewtag.h,
// Config::drawn_only (LICHII_COOP_LOCAL_FSR4_DRAWN). No game, no renderer. Credit: ChaoticSPARTAN1.
//
// What the logs of round rc2.1r1 show (Coop-v3/rounds/rc2.1r1b and rc2.1r1c, last-run-log.txt): 33 losses "its
// acknowledgement fell behind the stamped builds", every one between a "quick swap: open for player N" and its
// "carousel is gone"; across each, "builds stamped" climbs by about 122 per 120 calc frames while "fills" (and "no
// build", "nobody's fills") stand still: the game noted and stamped a view build every calc frame and drew none (the
// host's "state play -> menu ... 143 draws a frame", 1800 in play). The cases below replay that shape.
#include <algorithm>
#include <cstdint>

#include <doctest/doctest.h>

#include "coop_local_viewtag.h"

using namespace CoopLocalViewTag;

namespace {

const double kQ0[3] = {1.0, 1.0, 2.0}, kQ1[3] = {5.0, 1.0, 2.0};

HosCoopViewReport ReadyAck(std::uint32_t a0, std::uint32_t a1) {
    HosCoopViewReport r{};
    r.size = sizeof r, r.version = HOS_COOP_VIEW_STATE_VERSION;
    r.ready = 1, r.why = HOS_COOP_VIEW_WHY_READY;
    r.out_w = 1920, r.out_h = 1080;
    r.acked[0] = a0, r.acked[1] = a1;
    r.render_w[0] = r.render_w[1] = 768, r.render_h[0] = r.render_h[1] = 864;
    return r;
}
ViewStamp::BuildIn QBuild(int player) {
    ViewStamp::BuildIn in;
    in.player = player, in.wish = true, in.has_eye = true;
    const double* e = player == 1 ? kQ1 : kQ0;
    for (int i = 0; i < 3; i++) in.eye[i] = e[i];
    in.ratio = 960.0f / 1080.0f;
    in.out_w = 1920, in.out_h = 1080;
    return in;
}
// Rows of a perspective view of the part's ratio (as local_viewtag_test.cpp's Rows).
struct PartRows {
    float r0[4] = {1.35f, 0.0f, 0.0f, 0.0f};
    float r1[4] = {0.0f, 1.35f * (960.0f / 1080.0f), 0.0f, 0.0f};
};
bool PlanSplit() { return true; }

ViewStamp::Config Drawn(bool on) {
    ViewStamp::Config c;
    c.drawn_only = on;
    return c;
}
void Begin(ViewStamp& s, bool on) {
    s.Configure(Drawn(on));
    s.SetChoice(Upscaler::kFsr4);
    s.Report(ReadyAck(0, 0));
    s.Tick();
}
// One calc frame of play. `draw[p]`: the game draws player p's build (its two stamped fills); `ack`: the renderer
// acknowledges what was drawn (else its acknowledgement stays). Returns the stamped fills.
int Step(ViewStamp& s, bool draw0, bool draw1, bool ack) {
    int fills = 0;
    const bool draw[2] = {draw0, draw1};
    const double* const eyes[2] = {kQ0, kQ1};
    for (int p = 0; p < 2; p++) {
        if (!s.NoteBuild(QBuild(p)) || !draw[p]) continue;
        for (int f = 0; f < 2; f++) {
            PartRows rows;
            if (s.Stamp(eyes[p], rows.r0, rows.r1, nullptr, PlanSplit) == ViewStamp::kStamped) fills++;
        }
    }
    s.Tick();
    const std::uint32_t a0 = ack && draw0 ? s.Stamped(0) : s.Acked(0), a1 = ack && draw1 ? s.Stamped(1) : s.Acked(1);
    s.Report(ReadyAck(a0, a1));
    return fills;
}
void Play(ViewStamp& s, int frames) {
    for (int f = 0; f < frames; f++) REQUIRE(Step(s, true, true, true) == 4);
}
// A quick-swap carousel: the game builds and stamps both views every calc frame and draws neither; the renderer keeps
// reporting ready with the acknowledgement of the last drawn builds. Returns the calc frames with stamping on.
int Carousel(ViewStamp& s, int frames) {
    int on = 0;
    for (int f = 0; f < frames; f++) {
        Step(s, false, false, true);
        on += s.MayStamp() ? 1 : 0;
    }
    return on;
}

}  // namespace

TEST_SUITE("local view tag, FSR 4 through the quick swap (rc2r1-fsr-qs)") {

TEST_CASE("Q1 B103 replayed: a carousel that draws no world costs no FSR 4, and the first drawn build after it is taken") {
    ViewStamp s;
    Begin(s, true);
    Play(s, 200);                                    // (the first split's grace is over)
    const std::uint32_t before0 = s.Stamped(0);
    CHECK(Carousel(s, 300) == 300);                  // (about 6 s: stamping never stopped)
    CHECK(s.Counts().losses == 0);
    CHECK(s.Stamped(0) - before0 == 300);            // (a build stamped every calc frame, as the logs show)
    CHECK(s.Drawn(0) == before0);                    // (none of them drawn)
    CHECK(s.Counts().undrawn_begun == 1);
    CHECK(s.UndrawnNow());
    int why = 0;
    CHECK(s.Running(&why));
    CHECK(RowValue(Upscaler::kFsr4, true, true) == "FSR 4");   // (no "(now: Smooth)", no notice)
    Play(s, 200);                                    // (the carousel is gone: the world is drawn again)
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().undrawn_ended == 1);
    CHECK(s.Counts().undrawn_floors == 2);           // (one per player)
    CHECK(s.UndrawnLast() >= 300);
    CHECK_FALSE(s.UndrawnNow());
}

TEST_CASE("Q2 with the switch off (LICHII_COOP_LOCAL_FSR4_DRAWN=0) the same carousel is RC2.1's loss within a few calc frames") {
    ViewStamp s;
    Begin(s, false);
    Play(s, 200);
    CHECK(Carousel(s, 300) < 300);
    CHECK(s.Counts().losses >= 1);
    CHECK(s.LossWhy() == kLossAck);
    CHECK(s.Counts().undrawn_begun == 0);            // (nothing of the rule runs)
    CHECK(s.Counts().undrawn_floors == 0);
}

TEST_CASE("Q3 the rule hides no real fault: the game draws, the renderer routes nothing, lost exactly as without it") {
    int lost_at[2] = {-1, -1};
    for (int on = 0; on < 2; on++) {
        CAPTURE(on);
        ViewStamp s;
        Begin(s, on == 1);
        Play(s, 200);
        for (int f = 0; f < 50 && lost_at[on] < 0; f++) {
            Step(s, true, true, false);              // (drawn, never acknowledged)
            if (!s.MayStamp()) lost_at[on] = f;
        }
        CHECK(lost_at[on] >= 0);
        CHECK(s.LossWhy() == kLossAck);
    }
    CHECK(lost_at[0] == lost_at[1]);
}

TEST_CASE("Q4 after a carousel a renderer that does not take the drawn builds back is still lost") {
    ViewStamp s;
    Begin(s, true);
    Play(s, 200);
    Carousel(s, 120);
    bool lost = false;
    for (int f = 0; f < 20 && !lost; f++) {
        Step(s, true, true, false);
        lost = !s.MayStamp();
    }
    CHECK(lost);
    CHECK(s.Counts().losses == 1);
    CHECK(s.LossWhy() == kLossAck);
}

TEST_CASE("Q5 only one half drawn: the other player's undrawn builds are not owed, the drawn player is still watched") {
    ViewStamp s;
    Begin(s, true);
    Play(s, 200);
    for (int f = 0; f < 300; f++) {                  // (the world drawn for player 1 only, both builds stamped)
        Step(s, true, false, true);
        REQUIRE(s.MayStamp());
    }
    CHECK(s.Counts().losses == 0);
    bool lost = false;                               // (now player 1's drawn builds go unacknowledged)
    for (int f = 0; f < 20 && !lost; f++) {
        Step(s, true, false, false);
        lost = !s.MayStamp();
    }
    CHECK(lost);
}

TEST_CASE("Gohma: short gaps in one view do not switch both cameras to the fallback") {
    for (int stalled : {0, 1}) {
        ViewStamp s;
        Begin(s, true);
        Play(s, 200);
        // One draw per present. In combat one acknowledgement lagged by
        // six builds and then twelve, while the other stayed within one.
        const auto draw = [&](int p, bool routed) {
            if (!s.NoteBuild(QBuild(p))) return;
            PartRows rows;
            REQUIRE(s.Stamp(p ? kQ1 : kQ0, rows.r0, rows.r1, nullptr, PlanSplit) == ViewStamp::kStamped);
            s.Tick();
            auto r = ReadyAck(s.Acked(0), s.Acked(1));
            if (routed) r.acked[p] = s.Stamped(p);
            s.Report(r);
        };
        for (int gap : {6, 12}) {
            for (int i = 0; i < gap; ++i) {
                draw(stalled, false);
                draw(1 - stalled, true);
                REQUIRE(s.MayStamp());
            }
            draw(stalled, true);
            CHECK(s.Acked(stalled) == s.Stamped(stalled));
        }
        CHECK(s.Counts().losses == 0);
        // A permanently missing half must still trip the hard limit.
        for (int i = 0; i < 20 && s.MayStamp(); ++i) {
            draw(stalled, false);
            draw(1 - stalled, true);
        }
        CHECK_FALSE(s.MayStamp());
        CHECK(s.Counts().losses == 1);
    }
}

TEST_CASE("Q6 far ahead at the build: undrawn builds never count, drawn ones as before (H11's 17)") {
    for (int on = 0; on < 2; on++) {
        CAPTURE(on);
        ViewStamp s;   // (no tick, no report after the first: only the builds can notice)
        ViewStamp::Config c = Drawn(on == 1);
        c.ack_grace = 0;
        s.Configure(c);
        s.SetChoice(Upscaler::kFsr4);
        s.Report(ReadyAck(0, 0));
        s.Tick();
        int stamped = 0;
        for (int n = 0; n < 40; n++) {
            if (!s.NoteBuild(QBuild(0))) continue;
            stamped++;
            PartRows rows;
            s.Stamp(kQ0, rows.r0, rows.r1, nullptr, PlanSplit);   // (drawn)
        }
        CHECK(stamped == 4 * kHardAhead + 1);
        CHECK(s.Counts().losses == 1);
        CHECK(s.LossWhy() == kLossFar);
    }
    ViewStamp u;
    ViewStamp::Config c = Drawn(true);
    c.ack_grace = 0;
    u.Configure(c);
    u.SetChoice(Upscaler::kFsr4);
    u.Report(ReadyAck(0, 0));
    u.Tick();
    int stamped = 0;
    for (int n = 0; n < 40; n++) stamped += u.NoteBuild(QBuild(0)) ? 1 : 0;   // (never drawn)
    CHECK(stamped == 40);
    CHECK(u.Counts().losses == 0);
}

TEST_CASE("Q7 a hitch is not an undrawn stretch: drawn builds 3 calc frames apart set no floor and begin nothing") {
    ViewStamp s;
    Begin(s, true);
    Play(s, 200);
    for (int round = 0; round < 50; round++) {
        Step(s, false, false, true), Step(s, false, false, true);
        REQUIRE(Step(s, true, true, true) == 4);
    }
    CHECK(s.Counts().undrawn_begun == 0);
    CHECK(s.Counts().undrawn_floors == 0);
    CHECK(s.Counts().losses == 0);
}

TEST_CASE("Q8 rc2.1r1b's quick-swap steps: ten carousels of 20 to 600 calc frames, either player, never a loss") {
    ViewStamp s;
    Begin(s, true);
    Play(s, 200);
    const int lengths[10] = {300, 25, 290, 50, 230, 400, 320, 600, 20, 450};
    for (int i = 0; i < 10; i++) {
        CAPTURE(i);
        CHECK(Carousel(s, lengths[i]) == lengths[i]);
        Play(s, 100 + 37 * i);
    }
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().undrawn_begun == 10);
    CHECK(s.Counts().undrawn_ended == 10);
    CHECK(s.Counts().undrawn_floors == 20);
}

TEST_CASE("Q9 what still ends the stamping inside a carousel: a renderer gone silent, not ready, Smooth picked") {
    {
        ViewStamp s;
        Begin(s, true);
        Play(s, 200);
        for (std::uint32_t f = 0; f <= kReportStale; f++) s.NoteBuild(QBuild(0)), s.NoteBuild(QBuild(1)), s.Tick();
        CHECK_FALSE(s.MayStamp());
        int why = 0;
        CHECK_FALSE(s.Running(&why));
        CHECK(why == ViewStamp::kWhyNoReport);
    }
    {
        ViewStamp s;
        Begin(s, true);
        Play(s, 200);
        Carousel(s, 50);
        HosCoopViewReport r = ReadyAck(s.Acked(0), s.Acked(1));
        r.ready = 0, r.why = HOS_COOP_VIEW_WHY_WARMING;
        s.Report(r);
        CHECK_FALSE(s.MayStamp());
    }
    {
        ViewStamp s;
        Begin(s, true);
        Play(s, 200);
        Carousel(s, 50);
        s.SetChoice(Upscaler::kSmooth);
        CHECK_FALSE(s.MayStamp());
    }
}

TEST_CASE("Q10 player 2 leaving forgets the drawn serials, the next split starts its own count") {
    ViewStamp s;
    Begin(s, true);
    Play(s, 200);
    CHECK(s.Drawn(1) != 0);
    s.Reset();
    CHECK(s.Drawn(0) == 0);
    CHECK(s.Drawn(1) == 0);
    CHECK_FALSE(s.UndrawnNow());
    Play(s, 200);
    CHECK(s.Counts().losses == 0);
    CHECK(s.Drawn(1) == s.Stamped(1));
}

TEST_CASE("Q11 the switch defaults to off in the plain config, so every older case keeps its meaning") {
    ViewStamp::Config c;
    CHECK_FALSE(c.drawn_only);
    ViewStamp s;
    CHECK_FALSE(s.DrawnOnly());
    s.Configure(Drawn(true));
    CHECK(s.DrawnOnly());
}

TEST_CASE("Q12 the floor after a carousel: a renderer that takes the drawn builds back 3 calc frames late is not lost") {
    // (v3.1 item-fsr-qs. Every stamped build is a sign of the split, so no grace runs when a carousel closes and the
    //  watch judges the first drawn builds at once. The floor NoteDrawn sets is what keeps the ~300 builds stamped
    //  during the carousel out of that count: without it an acknowledgement 3 reports late after the close is a loss.
    //  The cases above acknowledge in the same calc frame, so they pass with or without the floor)
    ViewStamp s;
    Begin(s, true);
    Play(s, 200);
    constexpr int kLag = 3;
    std::uint32_t ring[kLag + 1][2] = {};
    int n = 0;
    const double* const eyes[2] = {kQ0, kQ1};
    const auto lagged = [&](int frames) {   // (both drawn every calc frame; the report acknowledges kLag frames late)
        for (int f = 0; f < frames; f++, n++) {
            for (int p = 0; p < 2; p++) {
                if (!s.NoteBuild(QBuild(p))) continue;
                for (int k = 0; k < 2; k++) {
                    PartRows rows;
                    s.Stamp(eyes[p], rows.r0, rows.r1, nullptr, PlanSplit);
                }
            }
            s.Tick();
            for (int p = 0; p < 2; p++) ring[n % (kLag + 1)][p] = s.Drawn(p);
            const std::uint32_t* old = ring[(n + 1) % (kLag + 1)];   // (drawn kLag calc frames ago)
            s.Report(ReadyAck(std::max(old[0], s.Acked(0)), std::max(old[1], s.Acked(1))));
        }
    };
    lagged(100);                                     // (the lag alone, in play: 3 behind is inside the limit of 4)
    CHECK(s.Counts().losses == 0);
    CHECK(s.Acked(0) + kLag == s.Drawn(0));
    CHECK(Carousel(s, 300) == 300);
    lagged(100);
    CHECK(s.Counts().losses == 0);
    CHECK(s.Counts().undrawn_floors == 2);
    CHECK(s.MayStamp());
    CHECK(s.Acked(1) + kLag == s.Drawn(1));
}

}  // TEST_SUITE

TEST_CASE("Gohma native split persists across reports and leaves the user's choice intact") {
    ViewStamp s;
    Begin(s, true);
    Play(s, 10);
    s.SetNativeSplit(true);
    for (int i = 0; i < 180; ++i) {
        s.Tick();
        s.Report(ReadyAck(0, 0));
        CHECK_FALSE(s.MayStamp());
        CHECK_FALSE(s.NoteBuild(QBuild(i % 2)));
    }
    std::uint8_t choice = 255, routed = 255;
    s.FillState(&choice, &routed, nullptr, nullptr);
    CHECK(choice == static_cast<std::uint8_t>(Upscaler::kSmooth));
    CHECK(routed == 0);
    CHECK(s.ChoiceNow() == Upscaler::kFsr4);
    s.SetNativeSplit(false);
    CHECK(s.MayStamp());
    CHECK(s.EffectiveChoice() == Upscaler::kFsr4);
}
