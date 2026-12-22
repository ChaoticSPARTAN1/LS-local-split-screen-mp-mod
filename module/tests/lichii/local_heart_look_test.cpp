// Tests for player 2's game-look hearts in split screen (lichii/hook/coop_local_heart_look.h; bug #11, stream
// rc2-auto-11). Credit: ChaoticSPARTAN1.
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_heart_look.h"

namespace L = CoopLocalHeartLook;

TEST_CASE("heart look: switches default on, 0 turns them off") {
    CHECK(L::On(nullptr));
    CHECK(L::On("1"));
    CHECK_FALSE(L::On("0"));
    CHECK(L::RingOn(nullptr));
    CHECK_FALSE(L::RingOn("0"));
}

TEST_CASE("heart look: the pulse period, default and bounds") {
    CHECK(L::PulseMs(nullptr) == 1000);
    CHECK(L::PulseMs("") == 1000);
    CHECK(L::PulseMs("abc") == 1000);
    CHECK(L::PulseMs("12x") == 1000);
    CHECK(L::PulseMs("800") == 800);
    CHECK(L::PulseMs("5") == 200);
    CHECK(L::PulseMs("99999") == 5000);
}

TEST_CASE("heart look: the pack's file for each quarter count, clamped") {
    CHECK(std::string(L::GameHeartFile(0)) == "heart-game-0.png");
    CHECK(std::string(L::GameHeartFile(4)) == "heart-game-4.png");
    CHECK(std::string(L::GameHeartFile(-3)) == "heart-game-0.png");
    CHECK(std::string(L::GameHeartFile(9)) == "heart-game-4.png");
    CHECK(std::string(L::kRingFile) == "heart-ring.png");
}

TEST_CASE("heart look: low health as the original game, by heart containers") {
    // 3 hearts (12 quarters): 1 heart or less (saa6: player 1 at 1 of 3 shows the outline)
    CHECK(L::LowHealth(4, 12));
    CHECK(L::LowHealth(1, 12));
    CHECK_FALSE(L::LowHealth(5, 12));
    CHECK_FALSE(L::LowHealth(0, 12));   // dead: no outline
    CHECK_FALSE(L::LowHealth(-1, -1));  // not read
    // 5 hearts the last with the 1 heart limit, 6 to 10 hearts: 1.5
    CHECK(L::LowLimit(20) == 4);
    CHECK(L::LowLimit(24) == 6);
    CHECK(L::LowLimit(40) == 6);
    CHECK(L::LowLimit(44) == 8);
    CHECK(L::LowLimit(60) == 8);
    CHECK(L::LowLimit(64) == 11);
    CHECK(L::LowLimit(80) == 11);
    // ChaoticSPARTAN1's hardware photo: 3.25 of 7 hearts, no outline
    CHECK_FALSE(L::LowHealth(13, 28));
    CHECK(L::LowHealth(6, 28));
    CHECK(L::LowHealth(11, 80));
    CHECK_FALSE(L::LowHealth(12, 80));
}

TEST_CASE("heart look: the outline follows the game's Pinch animation, once a period") {
    // the game's curve: 0 at frame 0, 0.85 at 10, 0 at 30, 0 to 60
    CHECK(L::PinchAlpha(0.0f) == doctest::Approx(0.0f));
    CHECK(L::PinchAlpha(5.0f) == doctest::Approx(0.425f));
    CHECK(L::PinchAlpha(10.0f) == doctest::Approx(0.85f));
    CHECK(L::PinchAlpha(20.0f) == doctest::Approx(0.425f));
    CHECK(L::PinchAlpha(30.0f) == doctest::Approx(0.0f));
    CHECK(L::PinchAlpha(45.0f) == doctest::Approx(0.0f));
    CHECK(L::PinchAlpha(-1.0f) == doctest::Approx(0.0f));
    // 1000 ms = 60 frames: the peak (scaled to 1) at 1/6 s, back to 0 at 0.5 s, resting to 1 s
    CHECK(L::Pulse(0, 1000) == doctest::Approx(0.0f));
    CHECK(L::Pulse(167, 1000) == doctest::Approx(1.0f).epsilon(0.01));
    CHECK(L::Pulse(1167, 1000) == doctest::Approx(1.0f).epsilon(0.01));
    CHECK(L::Pulse(333, 1000) == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(L::Pulse(500, 1000) == doctest::Approx(0.0f));
    CHECK(L::Pulse(750, 1000) == doctest::Approx(0.0f));
    CHECK(L::Pulse(1000, 1000) == doctest::Approx(0.0f));
    CHECK(L::Pulse(123456789u, 1000) >= 0.0f);
    CHECK(L::Pulse(123456789u, 1000) <= 1.0f);
    CHECK(L::Pulse(100, 1) == L::Pulse(100, 200));   // period clamped
    CHECK(L::Pulse(333, 2000) == doctest::Approx(1.0f).epsilon(0.01));   // stretched
}

TEST_CASE("heart look: the outline's tint, alone and over a tinted piece") {
    CHECK(L::RingTint(1.0f) == 0xFFFFFFFFu);
    CHECK(L::RingTint(0.0f) == 0x00FFFFFFu);
    CHECK(L::RingTint(2.0f) == 0xFFFFFFFFu);
    CHECK(L::RingTint(-1.0f) == 0x00FFFFFFu);
    CHECK((L::RingTint(0.5f) >> 24) == 128u);
    // the piece's colour and alpha carry over (a dimmed HUD dims the outline too)
    CHECK(L::RingTint(1.0f, 0x80FFFFFFu) == 0x80FFFFFFu);
    CHECK((L::RingTint(0.5f, 0x80FFFFFFu) >> 24) == 64u);
    CHECK((L::RingTint(1.0f, 0xFF102030u) & 0x00FFFFFFu) == 0x00102030u);
    CHECK((L::RingTint(1.0f, 0x00FFFFFFu) >> 24) == 0u);
}

TEST_CASE("heart look: the six pictures, their files and count") {
    CHECK(L::Count(true) == 6);
    CHECK(L::Count(false) == 5);
    CHECK(std::string(L::File(0)) == "heart-game-0.png");
    CHECK(std::string(L::File(4)) == "heart-game-4.png");
    CHECK(std::string(L::File(5)) == "heart-ring.png");
}

TEST_CASE("heart look: all six pictures or none, never a mixed row") {
    std::vector<int> asked;
    // every one made
    auto all = L::Resolve([&](int i) { asked.push_back(i); return 100 + i; }, true);
    CHECK(all.Game());
    CHECK(all.why == L::Why::Game);
    CHECK(asked.size() == 6u);
    for (int q = 0; q <= 4; q++) CHECK(all.Heart(q) == 100 + q);
    CHECK(all.Heart(9) == 104);
    CHECK(all.Heart(-2) == 100);
    CHECK(all.ring == 105);
    // the outline off: the ring is not made, the hearts still are
    asked.clear();
    auto no_ring = L::Resolve([&](int i) { asked.push_back(i); return 100 + i; }, false);
    CHECK(no_ring.Game());
    CHECK(asked.size() == 5u);
    CHECK(no_ring.ring == 0);
    // one picture not made (budget spent, a broken PNG): none used, and it stops there
    for (int bad = 0; bad < 6; bad++) {
        asked.clear();
        auto part = L::Resolve([&](int i) { asked.push_back(i); return i == bad ? 0 : 100 + i; }, true);
        CHECK_FALSE(part.Game());
        CHECK(part.why == L::Why::NotMade);
        CHECK(asked.size() == static_cast<std::size_t>(bad + 1));
        for (int q = 0; q <= 4; q++) CHECK(part.Heart(q) == 0);
        CHECK(part.ring == 0);
    }
    // the default: not the game's look
    CHECK_FALSE(L::Pictures{}.Game());
}

TEST_CASE("heart look: room in the picture budget for all of them") {
    CHECK(L::Room(60, 7, 15, 6));
    CHECK(L::Room(60, 7, 47, 6));    // 53 = 60 - 7: just fits
    CHECK_FALSE(L::Room(60, 7, 48, 6));
    CHECK_FALSE(L::Room(13, 7, 2, 6));   // the kit's cap: no room for optional pictures
    CHECK(L::Room(13, 7, 0, 6));
    CHECK_FALSE(L::Room(60, 7, 0, -1));
}

TEST_CASE("heart look: each state is said once, however they follow each other") {
    std::atomic<std::uint32_t> said{0};
    int lines = 0;
    for (int frame = 0; frame < 60; frame++)
        for (const auto w : {L::Why::Game, L::Why::NotMade, L::Why::Game})
            if (L::FirstTime(said, static_cast<unsigned>(w))) lines++;
    CHECK(lines == 2);
    CHECK(L::FirstTime(said, static_cast<unsigned>(L::Why::NoRoom)));
    CHECK_FALSE(L::FirstTime(said, static_cast<unsigned>(L::Why::NoRoom)));
    for (unsigned w = 0; w < static_cast<unsigned>(L::Why::Count); w++) CHECK(std::string(L::WhyText(static_cast<L::Why>(w))) != "?");
}
