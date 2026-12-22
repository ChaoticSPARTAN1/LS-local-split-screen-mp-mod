// Tests for the hand bind's correction (lichii/hook/coop_ocarina.cpp: MeasureBindOffset, BindCorrection,
// PackBindMatrix). Fixtures: Saria's Weapon_R and her drawn Ocarina (Item_Ocarina_Time's Skl_Root), world matrices as
// the game had them in round 2 (2026-11-16, Coop/ocarina-sim/dumps/round2), adult (drawn 1.175 bigger) and child.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstring>

#include "coop_ocarina.h"

namespace {

using M16 = std::array<float, 16>;
constexpr M16 kAdultHand{-0.693694f, 0.302962f, -0.898681f, 0, -0.551374f, 0.777080f, 0.687575f,  0,
                         0.771622f,  0.827639f, -0.316604f, 0, 8.896759f,  4.327569f, 0.499864f, 0};
constexpr M16 kAdultItem{0.719519f, 0.569030f,  0.398117f,  0, 0.076539f, -0.634749f, 0.768919f, 0,
                         0.690242f, -0.522780f, -0.500266f, 0, 8.968552f, 4.340210f,  0.402618f, 0};
constexpr M16 kChildHand{-0.450951f, 0.256434f, -0.854918f, 0, -0.494950f, 0.725230f, 0.478609f, 0,
                         0.742743f,  0.638971f, -0.200121f, 0, -5.379444f, 9.214182f, 6.245840f, 0};
constexpr M16 kChildItem{0.697227f, 0.537103f,  0.474758f,  0, -0.086401f, -0.594491f, 0.799447f, 0,
                         0.711625f, -0.598416f, -0.368089f, 0, -5.306335f, 9.215836f,  6.172682f, 0};

// The player's EquipmentUserParam Accessory1 (the belt's) offset: RotateOffset (110, -130, -25) degrees as euler XYZ
// (R = Rz Ry Rx), maths form.
std::array<float, 9> BeltRotation() {
    const float x = 110.0f / 57.29578f, y = -130.0f / 57.29578f, z = -25.0f / 57.29578f;
    const float cx = std::cos(x), sx = std::sin(x), cy = std::cos(y), sy = std::sin(y), cz = std::cos(z), sz = std::sin(z);
    return {cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx,
            sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx,
            -sy,     cy * sx,                cy * cx};
}
float AngleDeg(const std::array<float, 9>& a, const std::array<float, 9>& b) {
    float tr = 0;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) tr += a[r * 3 + c] * b[r * 3 + c];   // trace(a^T b)
    return std::acos(std::fmax(-1.0f, std::fmin(1.0f, (tr - 1.0f) / 2.0f))) * 57.29578f;
}

}  // namespace

TEST_CASE("hand bind: Saria's drawn Ocarina is off her hand by exactly the belt's Accessory1 offset, adult and child") {
    const std::array<float, 9> belt = BeltRotation();
    const std::array<float, 3> belt_t{0.03f, -0.07f, 0.07f};
    for (const auto& [hand, item] : {std::pair{kAdultHand, kAdultItem}, std::pair{kChildHand, kChildItem}}) {
        const CoopOcarina::BindOffset o = CoopOcarina::MeasureBindOffset(hand, item);
        CHECK(o.degrees == doctest::Approx(133.2f).epsilon(0.01));
        CHECK(AngleDeg(o.rotation, belt) < 0.5f);
        for (int k = 0; k < 3; ++k) CHECK(std::fabs(o.translation[k] - belt_t[k]) < 0.002f);
    }
}

TEST_CASE("hand bind: the correction undoes the offset, and the identity packs as HandBind's own identity words") {
    const CoopOcarina::BindOffset o = CoopOcarina::MeasureBindOffset(kAdultHand, kAdultItem);
    const std::array<float, 12> c = CoopOcarina::BindCorrection(o, false);
    // offset x correction (both [R | t], maths form) is the identity
    for (int r = 0; r < 3; ++r) {
        for (int col = 0; col < 3; ++col) {
            float v = 0;
            for (int k = 0; k < 3; ++k) v += o.rotation[r * 3 + k] * c[k * 4 + col];
            CHECK(v == doctest::Approx(r == col ? 1.0f : 0.0f).epsilon(1e-4));
        }
        float t = o.translation[r];
        for (int k = 0; k < 3; ++k) t += o.rotation[r * 3 + k] * c[k * 4 + 3];
        CHECK(std::fabs(t) < 1e-5f);
    }
    // the transposed reading writes the 3x3 transposed, the same translation
    const std::array<float, 12> ct = CoopOcarina::BindCorrection(o, true);
    for (int r = 0; r < 3; ++r) {
        for (int col = 0; col < 3; ++col) CHECK(ct[r * 4 + col] == doctest::Approx(c[col * 4 + r]));
        CHECK(ct[r * 4 + 3] == doctest::Approx(c[r * 4 + 3]));
    }
    // HandBind's identity (coop_ocarina.cpp, kIdentity)
    const CoopOcarina::BindWords id = CoopOcarina::PackBindMatrix({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0});
    const CoopOcarina::BindWords want{0x3f800000ull, 0, 0x3f800000ull << 32, 0, 0, 0x3f800000ull};
    CHECK(id == want);
    // a hand without an offset needs none
    const CoopOcarina::BindOffset none = CoopOcarina::MeasureBindOffset(kAdultHand, kAdultHand);
    CHECK(none.degrees < 0.1f);
    CHECK(none.metres < 1e-5f);
}

TEST_CASE("hand bind: the registry gives HandBind the words set for a block, and none after it is cleared") {
    const CoopOcarina::BindWords w{1, 2, 3, 4, 5, 6};
    CoopOcarina::SetBindWords(0x1234, w);
    CHECK(CoopOcarina::BindWordsFor(0x1234) == w);
    CHECK_FALSE(CoopOcarina::BindWordsFor(0x9999));
    CoopOcarina::ClearBindWords(0x1234);
    CHECK_FALSE(CoopOcarina::BindWordsFor(0x1234));
}
