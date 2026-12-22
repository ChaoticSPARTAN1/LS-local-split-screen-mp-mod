// Tests for the face tier of the pose send (lichii/hook/coop_pose.cpp, BonePicker; PLAN-saria-face.md).
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "coop/protocol/messages.hpp"
#include "coop_pose.h"

namespace {

namespace proto = coop::protocol;

// 200 body bones turning a lot and, after them, 30 face bones turning a little (a blink, a word).
std::vector<proto::PoseBone> Moving(int frame) {
    std::vector<proto::PoseBone> out;
    for (std::uint16_t b = 0; b < 230; ++b) {
        proto::PoseBone p;
        p.bone = b;
        const int step = b < 200 ? 3000 : 400;
        p.rotation = std::array<std::int16_t, 4>{static_cast<std::int16_t>((frame * step + b) % 30000), 0, 0, 32767};
        out.push_back(p);
    }
    return out;
}

std::size_t FaceIn(const std::vector<proto::PoseBone>& sent) {
    return static_cast<std::size_t>(std::count_if(sent.begin(), sent.end(), [](const auto& p) { return p.bone >= 200; }));
}

}  // namespace

TEST_CASE("pose: face tier: face bones that move are sent over and above the body's budget") {
    std::vector<char> face(230, 0);
    std::fill(face.begin() + 200, face.end(), 1);
    CoopPose::BonePicker without, with;
    std::uint64_t ms = 1000;
    std::size_t face_without = 0, face_with = 0;
    for (int f = 0; f < 30; ++f, ms += 1000 / CoopPose::kSendHz) {
        const auto a = without.Pick(0x1234, Moving(f), ms);
        const auto b = with.Pick(0x1234, Moving(f), ms, CoopPose::kMaxSendBones, &face, CoopPose::kFaceSendBones);
        CHECK(a.size() <= CoopPose::kMaxSendBones);
        CHECK(b.size() <= CoopPose::kMaxSendBones + CoopPose::kFaceSendBones);
        CHECK(std::is_sorted(b.begin(), b.end(), [](const auto& x, const auto& y) { return x.bone < y.bone; }));
        CHECK(std::adjacent_find(b.begin(), b.end(), [](const auto& x, const auto& y) { return x.bone == y.bone; }) == b.end());
        if (f >= 10) {   // (past the first sends, which carry everything never sent)
            face_without += FaceIn(a);
            face_with += FaceIn(b);
            CHECK(FaceIn(b) >= CoopPose::kFaceSendBones);
            CHECK(b.size() - FaceIn(b) >= a.size() - FaceIn(a) - CoopPose::kRefreshBones);   // (the body loses nothing)
        }
    }
    MESSAGE("face bones sent in 20 sends: without the tier " << face_without << ", with it " << face_with);
    CHECK(face_with > face_without + 20 * CoopPose::kFaceSendBones / 2);
}

TEST_CASE("pose: face tier: a still face takes nothing") {
    std::vector<char> face(230, 0);
    std::fill(face.begin() + 200, face.end(), 1);
    CoopPose::BonePicker picker;
    auto still = Moving(0);
    std::uint64_t ms = 1000;
    for (int f = 0; f < 40; ++f, ms += 1000 / CoopPose::kSendHz) {
        auto now = Moving(f);
        std::copy(still.begin() + 200, still.end(), now.begin() + 200);   // (the face as it was)
        const auto sent = picker.Pick(0x1234, now, ms, CoopPose::kMaxSendBones, &face, CoopPose::kFaceSendBones);
        if (f >= 10) CHECK(sent.size() <= CoopPose::kMaxSendBones);
    }
}
