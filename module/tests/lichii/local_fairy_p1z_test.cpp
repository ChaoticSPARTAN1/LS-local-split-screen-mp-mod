// Credit: ChaoticSPARTAN1.
// Tests for rc2-linkz: the fairy probe's reading of player 1's ZL. Round 3 (sak9, sak10) read it from the controller's
// +0x8 word, the buttons pressed THIS frame, as if it were held: every 5 s hold of his ZL was one frame long for the
// probe and the Navi watch ("held 1 frames"), and the cursor's words were read on the press frame alone. Now the held
// word (+0x114) is read too, each hold is counted, and the cursor's words are read again later in the hold.
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "coop_local_fairy_flight.h"
#include "coop_local_fairy_sense.h"

namespace {

using CoopLocalFairyFlight::CursorWordsLine;
using CoopLocalFairyFlight::FirstZl;
using CoopLocalFairyFlight::kPadHeld;
using CoopLocalFairyFlight::kPadPressed;
using CoopLocalFairyFlight::kPadZl;
using CoopLocalFairySense::NaviFrame;
using CoopLocalFairySense::NaviWatch;
using Vec3 = std::array<float, 3>;

bool Has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

// A real 5 s hold at 60 frames a second, as the game's controller words show it: the press frame has the bit in both
// words, every later frame in the held word only, and the let-go frame in neither.
struct Hold {
    std::uint32_t frames = 300;
    std::uint32_t Pressed(std::uint32_t f) const { return f == 0 ? kPadZl : 0u; }
    std::uint32_t Held(std::uint32_t f) const { return f < frames ? kPadZl : 0u; }
};

}  // namespace

TEST_CASE("rc2-linkz: the controller words are pressed at +0x8 and held at +0x114, ZL bit 2") {
    CHECK(kPadPressed == 0x8);
    CHECK(kPadHeld == 0x114);
    CHECK(kPadZl == (1u << 2));
}

TEST_CASE("rc2-linkz: a 5 s hold is held 300 frames, not 1 (round 3's reading of +0x8 alone)") {
    const Hold h;
    FirstZl now, old;
    std::uint32_t held_now = 0, held_old = 0;
    std::string line_now, line_old;
    for (std::uint32_t f = 0; f <= h.frames; ++f) {
        const auto a = now.Step(h.Pressed(f), h.Held(f));
        const auto b = old.Step(h.Pressed(f), h.Held(f), true);
        held_now += a.held ? 1 : 0;
        held_old += b.held ? 1 : 0;
        if (!a.line.empty()) line_now = a.line;
        if (!b.line.empty()) line_old = b.line;
    }
    CHECK(held_now == 300);
    CHECK(held_old == 1);   // what sak9 / sak10 counted: "held 1 frames"
    CHECK(Has(line_now, "player 1's ZL was down 300 frames: the held word (+0x114) in 300, the pressed word (+0x8) in 1"));
    CHECK_FALSE(Has(line_now, "ONLY A PRESS"));
    // (the old reading: the pressed word alone; the held word was not asked, so the capital line is not said either)
    CHECK(Has(line_old, "was down 1 frames"));
}

TEST_CASE("rc2-linkz: a press that never reaches the held word is said in capitals (the game saw a tap)") {
    FirstZl z;
    CHECK(z.Step(kPadZl, 0u).held);
    const auto up = z.Step(0u, 0u);
    CHECK_FALSE(up.held);
    CHECK(Has(up.line, "was down 1 frames: the held word (+0x114) in 0, the pressed word (+0x8) in 1"));
    CHECK(Has(up.line, "ONLY A PRESS REACHED THE GAME"));
}

TEST_CASE("rc2-linkz: a held word that comes a frame after the press still counts from the press") {
    FirstZl z;
    const auto a = z.Step(kPadZl, 0u);   // press frame, held word not yet set
    const auto b = z.Step(0u, kPadZl);
    const auto c = z.Step(0u, kPadZl);
    CHECK(a.held);
    CHECK(b.held);
    CHECK(c.frame == 3);
    const auto up = z.Step(0u, 0u);
    CHECK(Has(up.line, "was down 3 frames: the held word (+0x114) in 2, the pressed word (+0x8) in 1"));
    CHECK_FALSE(Has(up.line, "ONLY A PRESS"));
}

TEST_CASE("rc2-linkz: the cursor's words are read at the press and again 20 frames into the hold, once each") {
    const Hold h;
    FirstZl z;
    int reads = 0;
    std::uint32_t at[2] = {0, 0};
    for (std::uint32_t f = 0; f <= h.frames; ++f) {
        const auto o = z.Step(h.Pressed(f), h.Held(f));
        if (o.words) {
            if (reads < 2) at[reads] = o.frame;
            ++reads;
        }
    }
    CHECK(reads == 2);
    CHECK(at[0] == 1);
    CHECK(at[1] == FirstZl::kLateWords);
    // a hold shorter than kLateWords: the press only
    FirstZl s;
    int short_reads = 0;
    for (std::uint32_t f = 0; f < 6; ++f) short_reads += s.Step(f == 0 ? kPadZl : 0u, f < 5 ? kPadZl : 0u).words ? 1 : 0;
    CHECK(short_reads == 1);
}

TEST_CASE("rc2-linkz: unread words end a hold (said so) and never count as held") {
    FirstZl z;
    CHECK(z.Step(kPadZl, kPadZl).held);
    CHECK(z.Step(0u, kPadZl).held);
    const auto lost = z.Step(std::nullopt, std::nullopt);
    CHECK_FALSE(lost.held);
    CHECK_FALSE(lost.known);
    CHECK(Has(lost.line, "was down 2 frames"));
    CHECK(Has(lost.line, "could not be read"));
    // nothing held, nothing read: no line
    CHECK(z.Step(std::nullopt, std::nullopt).line.empty());
    CHECK(z.Step(0u, 0u).line.empty());
}

TEST_CASE("rc2-linkz: other buttons in the words are not ZL") {
    FirstZl z;
    const std::uint32_t not_zl = ~kPadZl;
    CHECK_FALSE(z.Step(not_zl, not_zl).held);
    CHECK(z.Step(not_zl, not_zl).line.empty());
}

TEST_CASE("rc2-linkz: the cursor words line says the press and the later read apart") {
    const std::array<std::uint32_t, 6> nan{0x7fc00000u, 0, 0, 0x7fc00000u, 0, 0};
    const std::string press = CursorWordsLine(0x1066d1c640ull, nan);
    const std::string late = CursorWordsLine(0x1066d1c640ull, nan, 20);
    // the press line is word for word round 3's (fx-steps.sh zp1 greps "player 1's Z down: the game's cursor object")
    CHECK(press ==
          "local co-op: fairy probe: player 1's Z down: the game's cursor object 0x1066d1c640, +0xbf4 7fc00000 00000000 "
          "00000000, +0xc00 7fc00000 00000000 00000000");
    CHECK(Has(late, "player 1's Z held 20 frames: the game's cursor object 0x1066d1c640, +0xbf4 7fc00000"));
    CHECK(Has(CursorWordsLine(0, std::nullopt, 20), "player 1's Z held 20 frames: the game's cursor object 0 (none)"));
}

TEST_CASE("rc2-linkz: with the hold read right, the Navi watch counts the whole hold of player 1's own target") {
    // Round sak9's places: player 1 at (36.6, 114.4, -7.4) facing a withered Deku Baba at (39.3, 113.8, -8.7); Navi
    // goes to it after the press. The watch counts frames with his Z held and his thing known: with +0x8 alone the
    // hold ended after the press frame ("held 1 frames"); with the held word it is the whole hold.
    const Vec3 p1{36.6f, 114.4f, -7.4f};
    const Vec3 thing{39.3f, 113.8f, -8.7f};
    const Hold h{120};
    for (const bool old : {false, true}) {
        NaviWatch watch;
        FirstZl z;
        std::string end;
        for (std::uint32_t f = 0; f <= h.frames; ++f) {
            const auto o = z.Step(h.Pressed(f), h.Held(f), old);
            NaviFrame fr;
            fr.p1 = p1;
            fr.p2 = Vec3{40.1f, 113.7f, -16.9f};
            fr.navi = f < 10 ? Vec3{36.3f, 115.7f, -8.6f} : Vec3{39.3f, 114.6f, -8.7f};   // flies to it after the press
            fr.z1 = o.held;
            if (o.held) fr.p1_thing = thing;
            fr.now_ms = 1000 + static_cast<std::uint64_t>(f) * 16;
            for (const std::string& l : watch.Step(fr)) {
                if (Has(l, "player 1's own target was held")) end = l;
            }
        }
        if (old) {
            CHECK(Has(end, "player 1's own target was held 1 frames"));
        } else {
            CHECK(Has(end, "player 1's own target was held 120 frames"));
            CHECK(watch.p1_at_frames() >= 100);
        }
    }
}
