// Tests for split screen's Navi icon, hint glow and Navi call per player (stream rc2hud-3,
// lichii/hook/coop_local_navi_hint.h). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_dpad_row.h"
#include "coop_local_navi_hint.h"

namespace {

namespace N = CoopLocalNaviHint;

// A pane matrix (3 x 4 by column) turned by `turn` radians and sized `size`, at (tx, ty).
N::Matrix M(float turn, float size, float tx = 100.0f, float ty = -50.0f) {
    N::Matrix m{};
    m[0] = size * std::cos(turn), m[1] = size * std::sin(turn);
    m[3] = -size * std::sin(turn), m[4] = size * std::cos(turn);
    m[8] = 1.0f;
    m[9] = tx, m[10] = ty;
    return m;
}

// ---- Switches ------------------------------------------------------------------------------------------------------

TEST_CASE("navi hint: switches, defaults") {
    const N::Switches s = N::SwitchesFrom(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    CHECK(s.icon);
    CHECK(s.hint == N::Hint::own);
    CHECK(s.call == N::Call::keep);
    CHECK(s.watch);
    CHECK(s.p1 == N::P1Look::game);   // (his module Navi: the game's looks, the hint as seen)
    CHECK(s.probe);
}

TEST_CASE("navi hint: player 1's icon and the probe switches") {
    CHECK(N::SwitchesFrom(nullptr, nullptr, nullptr, nullptr, "0", nullptr).p1 == N::P1Look::off);
    CHECK(N::SwitchesFrom(nullptr, nullptr, nullptr, nullptr, "rest", nullptr).p1 == N::P1Look::rest);
    CHECK(N::SwitchesFrom(nullptr, nullptr, nullptr, nullptr, "1", nullptr).p1 == N::P1Look::game);
    CHECK_FALSE(N::SwitchesFrom(nullptr, nullptr, nullptr, nullptr, nullptr, "0").probe);
    CHECK_FALSE(N::SwitchesFrom(nullptr, nullptr, nullptr, "0", nullptr, nullptr).probe);   // (no watch: no probe)
    // his switch leaves hers alone and the other way round
    const N::Switches a = N::SwitchesFrom("0", nullptr, nullptr, nullptr, nullptr, nullptr);
    CHECK_FALSE(N::IconOn(1, a));
    CHECK(N::IconOn(0, a));
    const N::Switches b = N::SwitchesFrom(nullptr, nullptr, nullptr, nullptr, "0", nullptr);
    CHECK(N::IconOn(1, b));
    CHECK_FALSE(N::IconOn(0, b));
}

TEST_CASE("navi hint: switches, each off and the others") {
    CHECK_FALSE(N::SwitchesFrom("0", nullptr, nullptr, nullptr).icon);
    CHECK(N::SwitchesFrom("1", nullptr, nullptr, nullptr).icon);
    CHECK(N::SwitchesFrom(nullptr, "0", nullptr, nullptr).hint == N::Hint::off);
    CHECK(N::SwitchesFrom(nullptr, "mirror", nullptr, nullptr).hint == N::Hint::mirror);
    CHECK(N::SwitchesFrom(nullptr, "anything", nullptr, nullptr).hint == N::Hint::own);
    CHECK_FALSE(N::SwitchesFrom(nullptr, nullptr, nullptr, "0").watch);
}

TEST_CASE("navi hint: the call follows the hint rule unless set") {
    CHECK(N::SwitchesFrom(nullptr, "mirror", nullptr, nullptr).call == N::Call::game);
    CHECK(N::SwitchesFrom(nullptr, "0", nullptr, nullptr).call == N::Call::keep);
    CHECK(N::SwitchesFrom(nullptr, "mirror", "keep", nullptr).call == N::Call::keep);
    CHECK(N::SwitchesFrom(nullptr, nullptr, "game", nullptr).call == N::Call::game);
    CHECK(N::SwitchesFrom(nullptr, nullptr, "bogus", nullptr).call == N::Call::keep);
}

// ---- The Navi call -------------------------------------------------------------------------------------------------

TEST_CASE("navi call: d-pad right alone, sticks allowed") {
    CHECK(N::NaviCallOnly(N::kDpadRight));
    CHECK(N::NaviCallOnly(N::kDpadRight | (1ull << 16) | (1ull << 23)));   // (a stick moved)
    CHECK_FALSE(N::NaviCallOnly(0));
    CHECK_FALSE(N::NaviCallOnly(1ull << 12));                             // d-pad left (the Ocarina)
    CHECK_FALSE(N::NaviCallOnly(N::kDpadRight | (1ull << 10)));          // with plus
    CHECK_FALSE(N::NaviCallOnly(N::kDpadRight | 1ull));                  // with A
}

TEST_CASE("navi call: kept only at the menus' read, for an extra player, with no owner") {
    const std::uint64_t p1 = 0x1000, p2 = 0x2000;
    const auto right = std::optional<std::uint64_t>(N::kDpadRight);
    CHECK(N::KeepFromMenu(N::Call::keep, 2, p2, p1, -1, -1, 1, right));
    CHECK_FALSE(N::KeepFromMenu(N::Call::game, 2, p2, p1, -1, -1, 1, right));       // switched off
    CHECK_FALSE(N::KeepFromMenu(N::Call::keep, 0, p2, p1, -1, -1, 1, right));       // a Link's read: hers
    CHECK_FALSE(N::KeepFromMenu(N::Call::keep, 3, p2, p1, -1, -1, 1, right));       // other reads
    CHECK_FALSE(N::KeepFromMenu(N::Call::keep, 2, p1, p1, -1, -1, 1, right));       // player 1's own
    CHECK_FALSE(N::KeepFromMenu(N::Call::keep, 2, p2, p1, 1, -1, 1, right));        // her open menu takes it all
    CHECK_FALSE(N::KeepFromMenu(N::Call::keep, 2, p2, p1, -1, 1, 1, right));        // her talk takes it all
    CHECK_FALSE(N::KeepFromMenu(N::Call::keep, 2, p2, p1, -1, -1, 0, right));       // not an extra player's
    CHECK_FALSE(N::KeepFromMenu(N::Call::keep, 2, p2, p1, -1, -1, 1, std::nullopt));  // her pad not read
    CHECK_FALSE(N::KeepFromMenu(N::Call::keep, 2, p2, p1, -1, -1, 1, std::optional<std::uint64_t>(1ull << 10)));  // plus
}

// ---- The game's hint from the panes --------------------------------------------------------------------------------

TEST_CASE("navi hint watch: still panes are no hint, the loop's turn is") {
    N::Watch w;
    const N::Matrix parent = M(0.0f, 2.0f);
    std::int64_t t = 0;
    for (int i = 0; i < 30; i++, t += 16) CHECK_FALSE(w.Step(M(0.0f, 1.8f), parent, t).up);   // (the layout's 0.9)
    CHECK(w.Last().scale == doctest::Approx(0.9f));
    // NaviLoopHint: a quarter turn in 60 frames, both ways tried
    N::Seen s;
    for (int f = 0; f < 30; f++, t += 16) s = w.Step(M(-N::kQuarter * f / 60.0f, 1.8f + 0.2f * f / 30.0f), parent, t);
    CHECK(s.up);
    CHECK(s.phase == doctest::Approx(29.0f / 60.0f).epsilon(0.01));
    // it stops (no hint, or the game paused): down once kMovingMs passed
    for (int i = 0; i < 10; i++, t += 16) s = w.Step(M(-N::kQuarter * 29 / 60.0f, 1.8f + 0.2f * 29 / 30.0f), parent, t);
    CHECK(s.up);   // (160 ms: still within kMovingMs)
    for (int i = 0; i < 10; i++, t += 16) s = w.Step(M(-N::kQuarter * 29 / 60.0f, 1.8f + 0.2f * 29 / 30.0f), parent, t);
    CHECK_FALSE(s.up);
    CHECK(s.phase == 0.0f);
}

TEST_CASE("navi hint watch: the HUD moved as a whole is not a hint") {
    N::Watch w;
    std::int64_t t = 0;
    bool any = false;
    for (int i = 0; i < 60; i++, t += 16) {
        // (both panes turned and moved together, as a fitted or sliding HUD would: the turn against the parent stays)
        const float k = 0.01f * i;
        any = any || w.Step(M(k, 1.8f, 100.0f + i, -50.0f + i), M(k, 2.0f, 100.0f + i, -50.0f + i), t).up;
    }
    CHECK_FALSE(any);
}

TEST_CASE("navi hint watch: missing or broken panes are no hint and reset") {
    N::Watch w;
    CHECK_FALSE(w.Step(std::nullopt, M(0, 2), 0).up);
    CHECK_FALSE(w.Step(M(0, 2), std::nullopt, 16).up);
    N::Matrix bad = M(0, 2);
    bad[1] = std::nanf("");
    CHECK_FALSE(w.Step(bad, M(0, 2), 32).up);
    CHECK_FALSE(w.Step(M(0, 0.0f), M(0, 2), 48).up);   // (size 0: not a pane shown)
    // after a reset the first sample alone never counts as moving
    CHECK_FALSE(w.Step(M(-0.5f, 1.8f), M(0, 2), 64).up);
}

TEST_CASE("navi hint: the loop's phase from the turn") {
    CHECK(N::PhaseOf(0.0f) == doctest::Approx(0.0f));
    CHECK(N::PhaseOf(-N::kQuarter * 0.25f) == doctest::Approx(0.25f));
    CHECK(N::PhaseOf(N::kQuarter * 0.5f) == doctest::Approx(0.5f));
    CHECK(N::PhaseOf(-N::kQuarter * 1.25f) == doctest::Approx(0.25f).epsilon(0.001));
    CHECK(N::PhaseOf(-N::kQuarter) < 1.0f);
    CHECK(N::RelTurn(M(3.0f, 1), M(-3.0f, 1)) == doctest::Approx(6.0f - 2.0f * N::kPi).epsilon(0.001));
}

TEST_CASE("navi hint board: stale news is not known") {
    N::Board b;
    const auto t0 = N::Board::Clock::time_point{} + std::chrono::seconds(100);
    CHECK_FALSE(b.Get(t0).has_value());
    N::Seen s;
    s.up = true, s.phase = 0.3f;
    b.Set(s, t0);
    REQUIRE(b.Get(t0 + std::chrono::milliseconds(100)).has_value());
    CHECK(b.Get(t0 + std::chrono::milliseconds(100))->up);
    CHECK_FALSE(b.Get(t0 + std::chrono::milliseconds(N::Board::kStaleMs + 1)).has_value());
}

// ---- Whose hint: the rule per half ---------------------------------------------------------------------------------

TEST_CASE("navi hint rule: own (default) never shows Navi's advice in her half") {
    N::Seen up;
    up.up = true, up.phase = 0.4f;
    CHECK_FALSE(N::Decide(N::Hint::own, up).up);
    CHECK_FALSE(N::Decide(N::Hint::own, std::nullopt).up);
    CHECK(N::Decide(N::Hint::own, std::nullopt, true).up);    // (her own fairy's advice, once it has any)
    CHECK_FALSE(N::HerFairyHasAdvice());                      // (none today: coop_fairy.h)
}

TEST_CASE("navi hint rule: mirror follows the game's, in step, off never") {
    N::Seen up;
    up.up = true, up.phase = 0.4f;
    N::Seen down;
    const N::Glow g = N::Decide(N::Hint::mirror, up);
    CHECK(g.up);
    CHECK(g.phase == doctest::Approx(0.4f));
    CHECK_FALSE(N::Decide(N::Hint::mirror, down).up);
    CHECK_FALSE(N::Decide(N::Hint::mirror, std::nullopt).up);
    CHECK_FALSE(N::Decide(N::Hint::off, up, true).up);
}

TEST_CASE("navi hint fade: in over NaviHintIn's 10 frames, out again") {
    N::Fade f;
    CHECK(f.Step(false, 1000) == 0.0f);
    CHECK(f.Step(true, 1000 + N::Fade::kInMs / 2) == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(f.Step(true, 1000 + N::Fade::kInMs * 2) == 1.0f);
    CHECK(f.Step(false, 1000 + N::Fade::kInMs * 2 + N::Fade::kOutMs) == 0.0f);
    CHECK(f.Step(true, 999999) == 1.0f);   // (a long gap is at most 1 s)
}

// ---- Her icon's look -----------------------------------------------------------------------------------------------

std::vector<std::string> Files(const std::vector<N::Layer>& ls) {
    std::vector<std::string> out;
    for (const auto& l : ls) out.push_back(l.file);
    return out;
}

TEST_CASE("navi icon: at rest it is the game's flat look, as on the hardware") {
    const auto ls = N::Layers(100.0f, 50.0f, 40.0f, 0.0f, 0.0f, 0xFFFFFFFFu);
    CHECK(Files(ls) == std::vector<std::string>{"fairy-shadow.png", "fairy-rest.png"});
    // no glow, no full-colour body: those are the game's "Navi has advice" look
    for (const auto& l : ls) CHECK(l.file.find("flare") == std::string::npos);
    // the flat lavender measured on ChaoticSPARTAN1's photos, about 70 % covering, with a white tint
    CHECK((ls[1].tint & 0xFFFFFFu) == ((0xEEu << 16) | (0xC8u << 8) | 0xBEu));
    CHECK((ls[1].tint >> 24) == static_cast<std::uint32_t>(0.7f * 255.0f + 0.5f));
    CHECK((ls[0].tint & 0xFFFFFFu) == 0u);   // the rim is dark
    // centred, body 40 across, the rim 180 / 140 of it
    CHECK(ls[1].at.w == doctest::Approx(40.0f));
    CHECK(ls[1].at.x + ls[1].at.w * 0.5f == doctest::Approx(100.0f));
    CHECK(ls[1].at.y + ls[1].at.h * 0.5f == doctest::Approx(50.0f));
    CHECK(ls[0].at.w == doctest::Approx(40.0f * 180.0f / 140.0f));
}

TEST_CASE("navi icon: her fairy's tint colours the rest look") {
    const std::uint32_t red = 0xFF0000FFu;   // IM_COL32 red
    const auto ls = N::Layers(0, 0, 40.0f, 0.0f, 0.0f, red);
    REQUIRE(ls.size() == 2);
    CHECK((ls[1].tint & 0xFFu) == 0xBEu);                  // red kept
    CHECK(((ls[1].tint >> 8) & 0xFFu) == 200u * 128u / 255u);   // green and blue halved (half her tint: as light as
    CHECK(((ls[1].tint >> 16) & 0xFFu) == (238u * 128u + 127u) / 255u);   // the hardware's look, coloured)
    CHECK(N::HalfTint(0xFFFFFFFFu) == 0xFFFFFFFFu);
    CHECK(N::HalfTint(0xFF000000u) == 0xFF808080u);
}

TEST_CASE("navi icon: the hint look, its layers in the game's order and its loop") {
    const auto mid = N::Layers(0, 0, 40.0f, 1.0f, 0.5f, 0xFFFFFFFFu);
    CHECK(Files(mid) == std::vector<std::string>{"fairy-flare.png", "fairy-rays-03.png", "fairy-wingglow.png",
                                                 "fairy-body.png", "fairy-core.png"});   // (rim gone at the pulse's top)
    CHECK((mid[0].tint >> 24) == static_cast<std::uint32_t>(0.7f * 255.0f + 0.5f));   // the disc at its brightest
    CHECK(mid[1].at.w == doctest::Approx(40.0f * 180.0f / 140.0f));                      // the rays at full size
    CHECK((mid[3].tint >> 24) == 255u);                                                   // the body solid
    const auto start = N::Layers(0, 0, 40.0f, 1.0f, 0.0f, 0xFFFFFFFFu);
    CHECK(Files(start) == std::vector<std::string>{"fairy-bodysh.png", "fairy-body.png", "fairy-core.png"});
    // fading in: both looks at once, rest under hint
    const auto half = N::Layers(0, 0, 40.0f, 0.5f, 0.5f, 0xFFFFFFFFu);
    CHECK(Files(half).front() == "fairy-shadow.png");
    CHECK((half[1].tint >> 24) == static_cast<std::uint32_t>(0.7f * 0.5f * 255.0f + 0.5f));
}

TEST_CASE("navi icon: the rays' frames cover the quarter turn") {
    CHECK(N::RaysFile(0.0f) == "fairy-rays-00.png");
    CHECK(N::RaysFile(0.999f) == "fairy-rays-05.png");
    CHECK(N::RaysFile(1.5f) == "fairy-rays-05.png");
    CHECK(N::RaysFile(-1.0f) == "fairy-rays-00.png");
    CHECK(N::OwnPhase(0) == 0.0f);
    CHECK(N::OwnPhase(N::kLoopMs / 4) == doctest::Approx(0.25f));
    CHECK(N::OwnPhase(-N::kLoopMs / 4) == doctest::Approx(0.75f));
}

TEST_CASE("navi icon: nothing for an empty box") {
    CHECK(N::Layers(0, 0, 0.0f, 1.0f, 0.5f, 0xFFFFFFFFu).empty());
}

// ---- Fix round 1: player 1's Navi (with rc2hud-1's row), per player ------------------------------------------------

TEST_CASE("navi per player: player 1's Navi follows the game's hint, hers keeps her rule") {
    const N::Switches sw = N::SwitchesFrom(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    N::Seen up;
    up.up = true, up.phase = 0.4f;
    N::Seen down;
    const N::Glow p1 = N::DecideFor(0, sw, up);
    CHECK(p1.up);
    CHECK(p1.phase == doctest::Approx(0.4f));   // in step with the game's loop
    CHECK_FALSE(N::DecideFor(0, sw, down).up);
    CHECK_FALSE(N::DecideFor(0, sw, std::nullopt).up);   // (not known: at rest, the hardware's look without advice)
    CHECK(N::FollowsGame(0, sw));
    // hers, default own: never Navi's advice in her half, even while his glows
    CHECK_FALSE(N::DecideFor(1, sw, up).up);
    CHECK(N::DecideFor(1, sw, std::nullopt, true).up);
    CHECK_FALSE(N::FollowsGame(1, sw));
    // his rest switch: never glows; hers with mirror: in step with his
    const N::Switches rest = N::SwitchesFrom(nullptr, "mirror", nullptr, nullptr, "rest", nullptr);
    CHECK_FALSE(N::DecideFor(0, rest, up).up);
    CHECK(N::DecideFor(1, rest, up).up);
    CHECK(N::DecideFor(1, rest, up).phase == doctest::Approx(0.4f));
    CHECK_FALSE(N::DecideFor(0, N::SwitchesFrom(nullptr, nullptr, nullptr, nullptr, "0", nullptr), up).up);
}

TEST_CASE("navi per player: one fade each, so one half's glow never moves the other's") {
    std::array<N::Fade, 2> f;
    f[0].Step(true, 0);
    f[1].Step(false, 0);
    CHECK(f[0].Step(true, N::Fade::kInMs) == 1.0f);
    CHECK(f[1].Step(false, N::Fade::kInMs) == 0.0f);
    CHECK(f[1].Alpha() == 0.0f);
}

TEST_CASE("navi per player: his rest look is the photo's lavender, untinted, not a guessed blue") {
    const auto ls = N::Layers(0, 0, 40.0f, 0.0f, 0.0f, N::kP1Tint);
    REQUIRE(ls.size() == 2);
    CHECK(ls[1].file == "fairy-rest.png");
    CHECK((ls[1].tint & 0xFFFFFFu) == ((0xEEu << 16) | (0xC8u << 8) | 0xBEu));
    for (const auto& l : ls) CHECK(l.file.find("flare") == std::string::npos);
}

TEST_CASE("navi per player: the hint look alone, for a row that draws its own rest look") {
    CHECK(N::HintLayers(0, 0, 40.0f, 0.0f, 0.0f, N::kP1Tint).empty());   // (at rest: nothing over the row's own rest look)
    const auto half = N::HintLayers(0, 0, 40.0f, 0.5f, 0.5f, N::kP1Tint);
    REQUIRE_FALSE(half.empty());
    for (const auto& l : half) CHECK_FALSE(N::IsRestLayer(l));
    const auto all = N::Layers(0, 0, 40.0f, 0.5f, 0.5f, N::kP1Tint);
    CHECK(all.size() == half.size() + 2);   // (the rest look's shadow and silhouette, fading out, left to the row)
}

TEST_CASE("navi per player: the icon sits where the row's own fairy did, in either half") {
    namespace R = CoopLocalDpadRow;
    R::State s;
    s.fairy = true, s.ocarina = "Item_Ocarina_Time", s.max_life = 12, s.mp_max = 48;
    const CoopLocalHud::Box p1{0.0f, 0.0f, 960.0f, 540.0f}, p2{960.0f, 0.0f, 960.0f, 540.0f};
    for (const CoopLocalHud::Box& hud : {p1, p2}) {
        const R::Row row = R::Place(hud, s);
        const R::Pic* body = nullptr;
        for (const auto& p : row.pics)
            if (p.file == "fairy-body.png") body = &p;
        REQUIRE(body != nullptr);
        const auto at = N::SpotOf(hud, s);
        REQUIRE(at.has_value());
        CHECK(at->cx == doctest::Approx(body->at.x + body->at.w * 0.5f));
        CHECK(at->cy == doctest::Approx(body->at.y + body->at.h * 0.5f));
        CHECK(at->px == doctest::Approx(body->at.w));
    }
    CHECK(N::SpotOf(p2, s)->cx - N::SpotOf(p1, s)->cx == doctest::Approx(960.0f));   // (side by side: the same place)
    CHECK(N::SpotOf(p2, s)->cy == doctest::Approx(N::SpotOf(p1, s)->cy));
    CHECK_FALSE(N::SpotOf(CoopLocalHud::Box{}, s).has_value());
}

TEST_CASE("navi hint: the spot taken from a placed row is that row's own picture, the same as SpotOf on its box") {
    namespace R = CoopLocalDpadRow;
    R::State s;
    s.fairy = true, s.ocarina = "Item_Ocarina_Time", s.max_life = 12, s.mp_max = 48;
    for (const CoopLocalHud::Box& hud : {CoopLocalHud::Box{0.0f, 0.0f, 960.0f, 540.0f}, CoopLocalHud::Box{960.0f, 40.0f, 960.0f, 1080.0f}}) {
        const auto in = N::SpotIn(R::Place(hud, s), "fairy-body.png");
        const auto of = N::SpotOf(hud, s);
        REQUIRE(in.has_value());
        REQUIRE(of.has_value());
        CHECK(in->cx == doctest::Approx(of->cx));
        CHECK(in->cy == doctest::Approx(of->cy));
        CHECK(in->px == doctest::Approx(of->px));
    }
    CHECK_FALSE(N::SpotIn(R::Place(CoopLocalHud::Box{0.0f, 0.0f, 960.0f, 540.0f}, s), "no-such.png").has_value());
    CHECK_FALSE(N::SpotIn(R::Row{}, "fairy-body.png").has_value());
    R::Row flat;
    flat.pics.push_back({"fairy-body.png", CoopLocalHud::Box{10.0f, 10.0f, 0.0f, 0.0f}, 0xFFFFFFFFu});   // (no size: none)
    CHECK_FALSE(N::SpotIn(flat, "fairy-body.png").has_value());
}

// ---- The probe -----------------------------------------------------------------------------------------------------

N::Window W(std::uint8_t fill) {
    N::Window w{};
    w.fill(fill);
    return w;
}

TEST_CASE("navi probe: the first look and every change are said, the matrix alone is not a change") {
    N::Probe p;
    N::ProbeIn in;
    in.cross = W(1), in.navi = W(2), in.shortcut = 5;
    CHECK(p.Step(in, 0) == N::Probe::Say::change);
    CHECK(p.Step(in, 10) == N::Probe::Say::none);
    in.cross->at(N::kMatrixFrom + 4) = 9;   // (the matrix moved: the HUD moving, not a flag)
    CHECK(p.Step(in, 20) == N::Probe::Say::none);
    in.cross->at(N::kMatrixTo) = 9;   // (a byte after it: said)
    CHECK(p.Step(in, 30) == N::Probe::Say::change);
    in.shortcut = 6;
    CHECK(p.Step(in, 40) == N::Probe::Say::change);
    in.navi.reset();
    CHECK(p.Step(in, 50) == N::Probe::Say::change);
}

TEST_CASE("navi probe: a tick every 2 s while the panes are there, both capped") {
    N::Probe p;
    N::ProbeIn in;
    in.cross = W(1);
    CHECK(p.Step(in, 0) == N::Probe::Say::change);
    CHECK(p.Step(in, N::Probe::kProbeEveryMs - 1) == N::Probe::Say::none);
    CHECK(p.Step(in, N::Probe::kProbeEveryMs) == N::Probe::Say::tick);
    int ticks = 1;
    for (int i = 2; i < 100; i++)
        if (p.Step(in, i * N::Probe::kProbeEveryMs) == N::Probe::Say::tick) ticks++;
    CHECK(ticks == N::Probe::kTickLines);
    int changes = 1;
    for (int i = 0; i < 100; i++) {
        in.cross->at(0) = static_cast<std::uint8_t>(i + 2);
        if (p.Step(in, 1000000 + i) == N::Probe::Say::change) changes++;
    }
    CHECK(changes == N::Probe::kChangeLines);
    N::Probe none;
    N::ProbeIn empty;
    CHECK(none.Step(empty, 0) == N::Probe::Say::change);   // (said once: nothing found)
    CHECK(none.Step(empty, 5000) == N::Probe::Say::none);  // (no panes: no ticks)
}

TEST_CASE("navi probe: the pane's name is found in its window, the hex marks the matrix") {
    N::Window w{};
    const char* name = "Pa_GuideCross_00";
    std::memcpy(w.data() + 0x60, name, std::strlen(name));
    CHECK(N::NameAt(w, name) == 0x60);
    CHECK(N::NameAt(w, "N_Navi_00") == -1);
    const std::string h = N::Hex(w);
    CHECK(h.size() == N::kProbeBytes * 2 + 2);
    CHECK(h[N::kMatrixFrom * 2] == '[');
    CHECK(h[N::kMatrixTo * 2 + 1] == ']');
    CHECK(N::Hex(std::nullopt) == "none");
}

}  // namespace
