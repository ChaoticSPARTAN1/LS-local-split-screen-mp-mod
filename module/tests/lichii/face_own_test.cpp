// SPDX-License-Identifier: GPL-3.0-or-later
// Saria's own face: the pack's file, her animations' samples, and her face in the pause close-up over time
// (lichii/hook/coop_face_own.h).
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "coop_face_own.h"

namespace {

namespace O = CoopFaceOwn;
using CoopFace::Quat;
using CoopFace::Vec3;

constexpr float kDeg = 3.14159265f / 180.0f;

Quat AboutZ(float deg) { return {0, 0, std::sin(deg * kDeg / 2), std::cos(deg * kDeg / 2)}; }
float AngleDeg(const Quat& a, const Quat& b) {
    const float d = std::fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
    return 2 * std::acos(std::min(1.0f, d)) / kDeg;
}
std::string Row(float deg, float x = 0, float s = 1) {
    const Quat q = AboutZ(deg);
    char t[160];
    std::snprintf(t, sizeof t, "%.7f %.7f %.7f %.7f %.5f 0 0 %.3f 1 1", q[0], q[1], q[2], q[3], x, s);
    return t;
}

// A small face: a lid, a brow, a lip, an eyeball. Rest: all at 0 degrees. Her wait swings her lip (0 -> 10 -> 0 over
// 100 frames, looping), her blink shuts her lid 40 degrees by frame 4 of 16 and lifts her brow 6 degrees with it, her
// random waits turn her eyeball (a: 20 degrees, 30 frames; b: -20 degrees, 30 frames).
std::string Text() {
    std::string t = "# her face\nopen 51.5\n";
    for (const char* b : {"Eyelid_Up_L", "Eyebrow_In_L", "Lip_Down", "Eyeball_L"}) t += std::string("rest ") + b + " " + Row(0) + "\n";
    t += "pose angry Eyebrow_In_L " + Row(12) + "\npose angry Lip_Down " + Row(5) + "\n";
    t += "clip wait 100 30 1\nbone 0 Lip_Down\nat 0\nk 0 " + Row(0) + "\nat 50\nk 0 " + Row(10, 0.002f) + "\nat 100\nk 0 " + Row(0) + "\n";
    t += "clip blink 16 30 0\nbone 0 Eyelid_Up_L\nbone 1 Eyebrow_In_L\nat 0\nk 0 " + Row(0) + "\nk 1 " + Row(0) + "\nat 4\nk 0 " +
         Row(40) + "\nk 1 " + Row(6) + "\nat 16\nk 0 " + Row(0) + "\nk 1 " + Row(0) + "\n";
    t += "clip random_a 30 30 1\nbone 0 Eyeball_L\nat 0\nk 0 " + Row(0) + "\nat 15\nk 0 " + Row(20) + "\nat 30\nk 0 " + Row(0) + "\n";
    t += "clip random_b 30 30 1\nbone 0 Eyeball_L\nat 0\nk 0 " + Row(0) + "\nat 15\nk 0 " + Row(-20) + "\nat 30\nk 0 " + Row(0) + "\n";
    return t;
}

std::shared_ptr<const O::Data> Face(const std::string& text = Text()) {
    auto d = O::Parse(text);
    REQUIRE(d.has_value());
    return std::make_shared<const O::Data>(std::move(*d));
}

int At(const O::Idle& idle, const char* bone) {
    for (std::size_t i = 0; i < idle.Bones().size(); ++i)
        if (idle.Bones()[i].bone == bone) return static_cast<int>(i);
    return -1;
}
float Turn(const O::Idle& idle, const char* bone) { return AngleDeg(idle.Now()[static_cast<std::size_t>(At(idle, bone))].q, {0, 0, 0, 1}); }
void Frames(O::Idle& idle, float frames) {   // (in steps of half a frame, as a 60 fps game)
    for (float f = 0; f < frames - 1e-4f; f += 0.5f) idle.Advance(0.5f / 30.0f);
}

}  // namespace

TEST_CASE("face own: the file parses, comments and broken rows skipped, none without an open line or a rest bone") {
    const auto d = O::Parse(Text() + "rest Broken 0 0\nnonsense\nk 0 1 2\n");
    REQUIRE(d.has_value());
    CHECK(d->open == doctest::Approx(51.5f));
    CHECK(d->rest.size() == 4);
    REQUIRE(d->PoseNamed("angry") != nullptr);
    CHECK(d->PoseNamed("angry")->size() == 2);
    CHECK(d->PoseNamed("sad") == nullptr);
    REQUIRE(d->ClipNamed("wait") != nullptr);
    CHECK(d->ClipNamed("wait")->loop);
    CHECK(d->ClipNamed("wait")->frames == doctest::Approx(100.0f));
    CHECK(d->ClipNamed("wait")->samples.size() == 3);
    CHECK_FALSE(d->ClipNamed("blink")->loop);
    CHECK(d->ClipNamed("blink")->bones.size() == 2);
    CHECK(d->ClipNamed("none") == nullptr);
    CHECK_FALSE(O::Parse("rest Lip_Down " + Row(0) + "\n").has_value());
    CHECK_FALSE(O::Parse("open 50\n").has_value());
    CHECK_FALSE(O::Parse("").has_value());
}

TEST_CASE("face own: a clip with a sample short of a bone, frames out of order or no sample is dropped, the rest kept") {
    const std::string head = "open 50\nrest Lip_Down " + Row(0) + "\n";
    auto d = O::Parse(head + "clip a 10 30 0\nbone 0 Lip_Down\nbone 1 Chin\nat 0\nk 0 " + Row(0) + "\nk 1 " + Row(0) + "\nat 5\nk 0 " +
                      Row(1) + "\nclip b 10 30 0\nbone 0 Lip_Down\nat 0\nk 0 " + Row(0) + "\nat 10\nk 0 " + Row(3) + "\n");
    REQUIRE(d.has_value());
    CHECK(d->ClipNamed("a") == nullptr);   // (its second sample lacks a bone)
    REQUIRE(d->ClipNamed("b") != nullptr);
    d = O::Parse(head + "clip c 10 30 0\nbone 0 Lip_Down\nat 5\nk 0 " + Row(0) + "\nat 2\nk 0 " + Row(1) + "\n");
    REQUIRE(d.has_value());
    CHECK(d->ClipNamed("c") == nullptr);   // (frames must rise)
    d = O::Parse(head + "clip e 10 30 0\nbone 0 Lip_Down\nclip f 0 30 0\n");
    REQUIRE(d.has_value());
    CHECK(d->clips.empty());               // (no sample, no length)
}

TEST_CASE("face own: a clip's bones between two samples are blended, a looping clip wraps, another holds its ends") {
    const auto d = Face();
    std::vector<O::Local> out;
    const O::Clip& wait = *d->ClipNamed("wait");
    wait.At(25, out);
    REQUIRE(out.size() == 1);
    CHECK(AngleDeg(out[0].q, AboutZ(5)) < 0.01f);
    CHECK(out[0].t[0] == doctest::Approx(0.001f));
    wait.At(50, out);
    CHECK(AngleDeg(out[0].q, AboutZ(10)) < 0.01f);
    wait.At(125, out);   // (a loop: frame 25 again)
    CHECK(AngleDeg(out[0].q, AboutZ(5)) < 0.01f);
    wait.At(-25, out);
    CHECK(AngleDeg(out[0].q, AboutZ(5)) < 0.01f);
    const O::Clip& blink = *d->ClipNamed("blink");
    blink.At(2, out);
    REQUIRE(out.size() == 2);
    CHECK(AngleDeg(out[0].q, AboutZ(20)) < 0.01f);
    CHECK(AngleDeg(out[1].q, AboutZ(3)) < 0.01f);
    blink.At(99, out);   // (not a loop: its last frame)
    CHECK(AngleDeg(out[0].q, AboutZ(0)) < 0.01f);
    blink.At(-3, out);
    CHECK(AngleDeg(out[0].q, AboutZ(0)) < 0.01f);
    const O::Local a{AboutZ(0), {0, 0, 0}, {1, 1, 1}}, b{AboutZ(90), {2, 0, 0}, {3, 1, 1}};
    CHECK(AngleDeg(O::Blend(a, b, 0.5f).q, AboutZ(45)) < 0.01f);
    CHECK(O::Blend(a, b, 0.5f).t[0] == doctest::Approx(1.0f));
    CHECK(O::Blend(a, b, 0.5f).s[0] == doctest::Approx(2.0f));
    CHECK(O::Blend(a, b, -1).t[0] == 0.0f);
    CHECK(O::Blend(a, b, 2).t[0] == 2.0f);
}

TEST_CASE("face own: the pack's file is kept for whoever asks, and none is none") {
    O::SetPack(nullptr);
    CHECK(O::Pack() == nullptr);
    const auto d = Face();
    O::SetPack(d);
    CHECK(O::Pack() == d);
    O::SetPack(nullptr);
    CHECK(O::Pack() == nullptr);
    // a loader runs at the first ask and only once, and never when nobody asks
    int runs = 0;
    O::SetPackLoader([&] { ++runs; return d; });
    CHECK(runs == 0);
    CHECK(O::Pack() == d);
    CHECK(O::Pack() == d);
    CHECK(runs == 1);
    O::SetPackLoader([&]() -> std::shared_ptr<const O::Data> { ++runs; return nullptr; });
    CHECK(O::Pack() == nullptr);
    CHECK(O::Pack() == nullptr);
    CHECK(runs == 2);
    O::SetPackLoader([&] { ++runs; return d; });
    O::SetPack(nullptr);   // (set by hand: the loader is dropped)
    CHECK(O::Pack() == nullptr);
    CHECK(runs == 2);
}

TEST_CASE("face own: the rest level holds her resting face, whatever the time") {
    O::Idle idle(Face(), O::Level::rest);
    REQUIRE(idle.Ok());
    CHECK(idle.Bones().size() == 4);
    Frames(idle, 300);
    for (const char* b : {"Eyelid_Up_L", "Eyebrow_In_L", "Lip_Down", "Eyeball_L"}) CHECK(Turn(idle, b) < 0.01f);
    CHECK(idle.Playing() == "rest");
    CHECK_FALSE(O::Idle().Ok());
    CHECK(O::Idle().Bones().empty());
}

TEST_CASE("face own: her wait plays and loops, her blink comes every 60 frames, shuts her lids on her own pose and ends") {
    O::Idle idle(Face(), O::Level::blink);
    REQUIRE(idle.Does() == O::Level::blink);
    CHECK(Turn(idle, "Lip_Down") < 0.01f);
    Frames(idle, 25);
    CHECK(idle.Playing() == "wait");
    CHECK(Turn(idle, "Lip_Down") == doctest::Approx(5.0f).epsilon(1e-2));
    CHECK(Turn(idle, "Eyelid_Up_L") < 0.01f);
    CHECK(idle.Blink() < 0.0f);
    Frames(idle, 35);   // (frame 60: the blink starts)
    CHECK(idle.Blink() == doctest::Approx(0.0f));
    Frames(idle, 4);    // (the blink's frame 4: her lid on her closed pose, her brow moved as far as the blink moves it)
    CHECK(Turn(idle, "Eyelid_Up_L") == doctest::Approx(40.0f).epsilon(1e-3));
    CHECK(Turn(idle, "Eyebrow_In_L") == doctest::Approx(6.0f).epsilon(1e-2));
    CHECK(Turn(idle, "Lip_Down") == doctest::Approx(10.0f - (64.0f - 50.0f) / 5.0f).epsilon(1e-2));   // (her wait goes on under it)
    Frames(idle, 12);   // (over)
    CHECK(idle.Blink() < 0.0f);
    CHECK(Turn(idle, "Eyelid_Up_L") < 0.01f);
    CHECK(Turn(idle, "Eyebrow_In_L") < 0.01f);
    Frames(idle, 60);   // (the next: 60 frames after the last ended)
    CHECK(idle.Blink() == doctest::Approx(0.0f));
    // never a random wait at this level, and the wait wraps
    float most = 0;
    for (int i = 0; i < 2000; ++i) {
        idle.Advance(1.0f / 30.0f);
        most = std::max(most, Turn(idle, "Eyeball_L"));
        CHECK(idle.Frame() < 100.0f);
    }
    CHECK(most < 0.01f);
    CHECK(idle.Playing() == "wait");
}

TEST_CASE("face own: a blink starts from where the wait has her lids, without a jump") {
    // (her wait lowers her lid 4 degrees; the blink's own lid starts at 0: eased over the blink's first frame)
    std::string text = Text();
    const std::string from = "clip wait 100 30 1\nbone 0 Lip_Down\nat 0\nk 0 " + Row(0) + "\n";
    const auto at = text.find(from);
    REQUIRE(at != std::string::npos);
    text.replace(at, from.size(), "clip wait 100 30 1\nbone 0 Lip_Down\nbone 1 Eyelid_Up_L\nat 0\nk 0 " + Row(0) + "\nk 1 " + Row(4) + "\n");
    auto pos = text.find("at 50\nk 0 " + Row(10, 0.002f) + "\n");
    REQUIRE(pos != std::string::npos);
    text.insert(pos + ("at 50\nk 0 " + Row(10, 0.002f) + "\n").size(), "k 1 " + Row(4) + "\n");
    pos = text.find("at 100\nk 0 " + Row(0) + "\n");
    REQUIRE(pos != std::string::npos);
    text.insert(pos + ("at 100\nk 0 " + Row(0) + "\n").size(), "k 1 " + Row(4) + "\n");
    O::Idle idle(Face(text), O::Level::blink);
    REQUIRE(idle.Does() == O::Level::blink);
    Frames(idle, 60);
    float last = Turn(idle, "Eyelid_Up_L");
    CHECK(last == doctest::Approx(4.0f).epsilon(1e-2));
    float jump = 0;
    for (int i = 0; i < 40; ++i) {   // (through the blink in half frames: the blink itself moves 10 degrees a frame)
        idle.Advance(0.5f / 30.0f);
        const float now = Turn(idle, "Eyelid_Up_L");
        jump = std::max(jump, std::fabs(now - last));
        last = now;
    }
    CHECK(jump < 6.0f);
    CHECK(last == doctest::Approx(4.0f).epsilon(1e-2));   // (back on the wait's)
}

TEST_CASE("face own: at the own level one of her random waits follows a blink now and then, once through, eased both ways") {
    int calls = 0;
    O::Idle idle(Face(), O::Level::own, [&calls] { return ++calls == 2 || calls == 3 ? 0.0f : 0.9f; });
    REQUIRE(idle.Does() == O::Level::own);
    Frames(idle, 76.5f);   // (the first blink ended: the dice said no)
    CHECK(calls == 1);
    CHECK(idle.Playing() == "wait");
    Frames(idle, 76.5f);   // (the second: yes, her first random wait)
    CHECK(calls == 2);
    CHECK(idle.Playing() == "random_a");
    CHECK(idle.Blink() < 0.0f);
    const float lip_then = Turn(idle, "Lip_Down");
    CHECK(lip_then > 1.0f);   // (the wait's lip, fading out: no jump)
    Frames(idle, 14);
    CHECK(Turn(idle, "Eyeball_L") == doctest::Approx(20.0f).epsilon(5e-2));
    CHECK(Turn(idle, "Lip_Down") < 0.01f);   // (faded: the random wait leaves her lip at her rest)
    Frames(idle, 17);      // (through: her wait again, from its start)
    CHECK(idle.Playing() == "wait");
    Frames(idle, 76.5f);   // (the next yes takes the other one)
    CHECK(calls == 3);
    CHECK(idle.Playing() == "random_b");
    Frames(idle, 31);
    CHECK(idle.Playing() == "wait");
    // the fixed sequence (no dice given) gets there too, and the levels fall back without the clips
    O::Idle fixed(Face(), O::Level::own);
    bool seen = false;
    for (int i = 0; i < 6000 && !seen; ++i) {
        fixed.Advance(1.0f / 30.0f);
        seen = fixed.Playing() != "wait";
    }
    CHECK(seen);
    std::string no_random = Text();
    no_random.erase(no_random.find("clip random_a"));
    CHECK(O::Idle(Face(no_random), O::Level::own).Does() == O::Level::blink);
    std::string no_blink = Text();
    no_blink.erase(no_blink.find("clip blink"));
    CHECK(O::Idle(Face(no_blink), O::Level::own).Does() == O::Level::rest);
}

TEST_CASE("face own: no time, negative time and a long stall move nothing wrong") {
    O::Idle idle(Face(), O::Level::own, [] { return 0.9f; });
    idle.Advance(0.0f);
    idle.Advance(-1.0f);
    CHECK(idle.Frame() == 0.0f);
    idle.Advance(5.0f);   // (150 frames at once: the blink starts, the wait wraps)
    CHECK(idle.Frame() == doctest::Approx(50.0f));
    CHECK(idle.Blink() == doctest::Approx(0.0f));
    for (const auto& l : idle.Now()) CHECK(std::isfinite(l.q[3]));
}

// The player's own file (not in this repository): checked when LICHII_TEST_FACE_OWN names one, else nothing to do.
TEST_CASE("face own: a real coop_face_own.txt parses whole, and her face in the close-up blinks on her closed lids and stays sound") {
    const char* path = std::getenv("LICHII_TEST_FACE_OWN");
    if (path == nullptr || *path == '\0') return;
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto parsed = O::Parse(text);
    REQUIRE(parsed.has_value());
    const auto d = std::make_shared<const O::Data>(std::move(*parsed));
    CHECK(d->rest.size() >= 50);
    for (const char* c : {"wait", "blink", "random_a", "random_b"}) {
        CAPTURE(c);
        REQUIRE(d->ClipNamed(c) != nullptr);
        CHECK(d->ClipNamed(c)->at.front() == 0.0f);
        CHECK(d->ClipNamed(c)->at.back() == d->ClipNamed(c)->frames);
    }
    CHECK(d->PoseNamed("angry") != nullptr);
    O::Idle idle(d, O::Level::own);
    REQUIRE(idle.Does() == O::Level::own);
    const int lid = At(idle, "Eyelid_Up_Mid_L");
    REQUIRE(lid >= 0);
    const Quat rest = idle.Now()[static_cast<std::size_t>(lid)].q;
    float most = 0, step = 0, last = 0;
    int blinks = 0, randoms = 0;
    bool shut = false;
    std::string playing = "wait";
    for (int i = 0; i < 60 * 240; ++i) {   // (four minutes at 60 frames a second)
        idle.Advance(1.0f / 60.0f);
        const auto& now = idle.Now();
        const float a = AngleDeg(now[static_cast<std::size_t>(lid)].q, rest);
        most = std::max(most, a);
        step = std::max(step, std::fabs(a - last));
        last = a;
        if (!shut && a > 18.0f) { shut = true; ++blinks; }
        if (shut && a < 5.0f) shut = false;
        if (idle.Playing() != playing) {
            playing = std::string(idle.Playing());
            if (playing != "wait") ++randoms;
        }
        for (const auto& l : now) {
            const float n = l.q[0] * l.q[0] + l.q[1] * l.q[1] + l.q[2] * l.q[2] + l.q[3] * l.q[3];
            REQUIRE(std::fabs(n - 1.0f) < 1e-3f);
            REQUIRE(std::isfinite(l.t[0] + l.t[1] + l.t[2] + l.s[0] + l.s[1] + l.s[2]));
        }
    }
    MESSAGE("her lid's most turn " << most << " deg, most in one step " << step << " deg, blinks " << blinks << ", random waits " << randoms);
    CHECK(most > 20.0f);    // (her closed lids: 20.8 degrees from her rest on this bone)
    CHECK(most < 22.5f);
    CHECK(step < 15.0f);    // (never more in a step than her own blink's fastest frame, 14 degrees: no jump)
    CHECK(blinks > 60);     // (every 76 frames at the least while her wait plays)
    CHECK(randoms >= 1);
}
