// Tests for the split-screen notice's fit into player 2's half (lichii/hook/coop_local_notice_fit.h). No game, no font:
// the measure is a fixed width per character, as wide as the game's font runs on average (0.5 of the size).
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "coop_local_notice_fit.h"

using namespace CoopLocalNoticeFit;

namespace {
// 27 px text (1080 / 40), 0.5 of the size a character.
float Width(std::string_view s) { return static_cast<float>(s.size()) * 13.5f; }
// Player 2's half of a 1920 x 1080 window, less the margin on both sides (DrawNotice: one size each).
constexpr float kHalfRoom = 960.0f - 2.0f * 27.0f;
const char* const kAuto = "Split screen: Automatic chose Compatibility mode (this build of the game cannot do it)";
std::string Joined(const Fit& f) {
    std::string s;
    for (const std::string& l : f.lines) s += (s.empty() ? "" : " ") + l;
    return s;
}
}  // namespace

TEST_SUITE("local notice fit") {

TEST_CASE("N1 the Automatic note was wider than a half, and now takes two lines that both fit") {
    CHECK(Width(kAuto) > kHalfRoom);   // (batch 2's still: cut at the right edge)
    const Fit f = Wrap(kAuto, kHalfRoom, Width);
    REQUIRE(f.lines.size() == 2);
    CHECK(f.lines[0] == "Split screen: Automatic chose Compatibility mode");
    CHECK(f.lines[1] == "(this build of the game cannot do it)");
    CHECK(Width(f.lines[0]) <= kHalfRoom);
    CHECK(Width(f.lines[1]) <= kHalfRoom);
    CHECK(f.scale == 1.0f);
    CHECK(Joined(f) == kAuto);
}

TEST_CASE("N2 every notice the view manager raises fits a half at full size") {
    const char* const all[] = {
        kAuto,
        "Split screen: Automatic chose Compatibility mode (Full rate is not measured on this machine yet)",
        "Split screen: Automatic chose Compatibility mode (Full rate is switched off for this start)",
        "Split screen: Automatic chose Compatibility mode (Full rate is not running yet)",
        "Split screen: Compatibility mode (keeping the frame rate up)",
        "Split screen: Full rate again",
        "Split screen: FSR 4 is off for now (the renderer is getting ready)",
        "Split screen: FSR 4 is off for now (not enough video memory)",
        "Split screen is not possible right now (this build of the game cannot do it)",
    };
    for (const char* text : all) {
        CAPTURE(text);
        const Fit f = Wrap(text, kHalfRoom, Width);
        CHECK(f.lines.size() >= 1);
        CHECK(f.lines.size() <= kMostLines);
        CHECK(f.scale == 1.0f);
        for (const std::string& l : f.lines) CHECK(Width(l) <= kHalfRoom);
        CHECK(Joined(f) == text);
    }
}

TEST_CASE("N3 a notice that fits stays one line, on the whole picture too") {
    const Fit half = Wrap("Split screen: Full rate again", kHalfRoom, Width);
    CHECK(half.lines.size() == 1);
    const Fit whole = Wrap(kAuto, 1920.0f - 54.0f, Width);
    REQUIRE(whole.lines.size() == 1);
    CHECK(whole.lines[0] == kAuto);
    CHECK(whole.scale == 1.0f);
}

TEST_CASE("N4 a narrow view (a small window, top and bottom is not narrower): words wrap, at most three lines, then it shrinks") {
    const float room = 480.0f - 54.0f;   // (a 960-wide window's half)
    const Fit f = Wrap(kAuto, room, Width);
    CHECK(f.lines.size() == 3);
    CHECK(Joined(f) == kAuto);
    CHECK(Width(f.lines[0]) <= room);
    CHECK(Width(f.lines[1]) <= room);
    float widest = 0.0f;
    for (const std::string& l : f.lines) widest = Width(l) > widest ? Width(l) : widest;
    if (widest > room) {
        CHECK(f.scale < 1.0f);
        CHECK(f.scale >= kLeastScale);
        CHECK((widest * f.scale <= room + 0.01f || f.scale == kLeastScale));
    } else {
        CHECK(f.scale == 1.0f);
    }
}

TEST_CASE("N5 one word wider than the room is shrunk, never below the least size, and never lost") {
    const Fit f = Wrap("Supercalifragilisticexpialidocious", 300.0f, Width);
    REQUIRE(f.lines.size() == 1);
    CHECK(f.lines[0] == "Supercalifragilisticexpialidocious");
    CHECK(f.scale == doctest::Approx(300.0f / Width("Supercalifragilisticexpialidocious")));
    const Fit g = Wrap("Supercalifragilisticexpialidocious", 100.0f, Width);
    CHECK(g.scale == kLeastScale);
}

TEST_CASE("N6 no room, no measure, an empty line, runs of blanks") {
    CHECK(Wrap("", kHalfRoom, Width).lines.empty());
    CHECK(Wrap("   ", kHalfRoom, Width).lines.empty());
    const Fit none = Wrap(kAuto, 0.0f, Width);
    REQUIRE(none.lines.size() == 1);
    CHECK(none.lines[0] == kAuto);
    CHECK(none.scale == 1.0f);
    const Fit blind = Wrap(kAuto, kHalfRoom, Measure{});
    REQUIRE(blind.lines.size() == 1);
    CHECK(Wrap("a   b  c", 1000.0f, Width).lines[0] == "a b c");
}

TEST_CASE("N7 the last line stays where the one line was, the others stack upward") {
    CHECK(LineTop(999.0f, 27.0f, 1.0f, 0, 1) == 999.0f);
    CHECK(LineTop(999.0f, 27.0f, 1.0f, 1, 2) == 999.0f);
    CHECK(LineTop(999.0f, 27.0f, 1.0f, 0, 2) == doctest::Approx(999.0f - 33.75f));
    CHECK(LineTop(999.0f, 27.0f, 0.8f, 0, 3) == doctest::Approx(999.0f - 2.0f * 27.0f));
}

}  // TEST_SUITE
