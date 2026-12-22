// Tests for the marker over player 2's own Z-target placed by the game's own lock-on point of the target
// (lichii/hook/coop_local_mark_point.h, coop_local_fairy_aim.h MarkNow; ledger B101). Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <map>

#include "coop_local_fairy_aim.h"
#include "coop_local_mark_point.h"

namespace {

using CoopLocalFairyAim::Aim;
using CoopLocalFairyAim::Box;
using CoopLocalFairyAim::Look;
using CoopLocalFairyAim::Mark;
namespace MP = CoopLocalMarkPoint;

// A little guest memory: 8-byte pointers and 4-byte words, each at its own address.
struct Memory {
    std::map<std::uint64_t, std::uint64_t> ptrs;
    std::map<std::uint64_t, std::uint32_t> words;
    int reads = 0;
    auto Read() {
        return [this](std::uint64_t at, void* out, std::size_t size) {
            ++reads;
            if (size == 8) {
                const auto it = ptrs.find(at);
                if (it == ptrs.end()) return false;
                std::memcpy(out, &it->second, 8);
                return true;
            }
            const auto it = words.find(at);
            if (it == words.end() || size != 4) return false;
            std::memcpy(out, &it->second, 4);
            return true;
        };
    }
    void Point(std::uint64_t att, float x, float y, float z) {
        for (const auto& [i, v] : {std::pair<int, float>{0, x}, {1, y}, {2, z}}) {
            std::uint32_t w = 0;
            std::memcpy(&w, &v, 4);
            words[att + MP::addr::kLockPoint + 4 * static_cast<std::uint64_t>(i)] = w;
        }
    }
};

constexpr std::uint64_t kActor = 0x1053a9c2f0, kParts = 0x2000, kAtt = 0x3000;

Memory WithPoint(float x, float y, float z) {
    Memory m;
    m.ptrs[kActor + MP::addr::kActorParts] = kParts;
    m.ptrs[kParts + MP::addr::kAttention] = kAtt;
    m.Point(kAtt, x, y, z);
    return m;
}

// Round rc2.1r1b, still kid-zlock-p2-kokiri-2: Saria at (-11.51, 109.97, 3.28), the sitting Kokiri
// Npc_Kokiri_Saria_Child_OcarinaHolder with its feet at (-18.9, 110.0, 1.1), its head's top about 1.1 m over them.
// Her camera (coop_local_cam2.h, framing her target): about 2.5 m behind her, its eye 2.5 m over her feet, looking a
// little of the way to the target. Her part: the right half of the 3840 x 2160 picture.
constexpr float kFeetY = 110.0f, kHeadTop = 1.1f, kHeadMiddle = 0.95f;
const MP::Vec3 kFeet{-18.9f, kFeetY, 1.1f};
const Box kHers{1920, 0, 1920, 2160};
Look HerCamera() {
    const double sx = -11.51, sy = 109.97, sz = 3.28;
    const double dx = kFeet[0] - sx, dz = kFeet[2] - sz, d = std::hypot(dx, dz);
    const double ux = dx / d, uz = dz / d;
    return Look{{sx - 2.5 * ux, sy + 2.5, sz - 2.5 * uz}, {sx + 1.2 * ux, sy + 1.2, sz + 1.2 * uz}};
}
// The picture's y of a point over the target's feet.
double YOf(const Look& look, float over_feet) {
    const auto p = CoopLocalFairyAim::Project(look, {kFeet[0], kFeetY + over_feet, kFeet[2]}, kHers.w / kHers.h,
                                              45.0 * 3.14159265358979323846 / 180.0);
    REQUIRE(p.has_value());
    return kHers.y + (*p)[1] * kHers.h;
}
float TipY(const Mark& m) { return m.y0 + (m.y1 - m.y0) * CoopLocalFairyAim::kTipY; }

}  // namespace

TEST_CASE("mark point, the switches: the game's point by default, 0 or old for the RC2.1 height, the lift in bounds") {
    const MP::Switches d = MP::Switches::Parse("", "", "");
    CHECK(d.on);
    CHECK(d.log);
    CHECK(d.lift == doctest::Approx(0.0f));
    CHECK_FALSE(MP::Switches::Parse("0", "", "").on);
    CHECK_FALSE(MP::Switches::Parse("old", "", "").on);
    CHECK_FALSE(MP::Switches::Parse("old", "", "").log);   // no probe lines with the old height
    CHECK(MP::Switches::Parse("game", "", "").on);
    CHECK(MP::Switches::Parse("", "0.5", "").lift == doctest::Approx(0.5f));
    CHECK(MP::Switches::Parse("", "0", "").lift == doctest::Approx(0.0f));
    CHECK(MP::Switches::Parse("", "2.0", "").lift == doctest::Approx(0.0f));   // out of bounds: the default
    CHECK(MP::Switches::Parse("", "-1", "").lift == doctest::Approx(0.0f));
    CHECK_FALSE(MP::Switches::Parse("", "", "0").log);
}

TEST_CASE("mark point, the read: the game's own point 2 of the actor's lock-on component, as f_833f45c0 takes it") {
    Memory m = WithPoint(-18.85f, 111.0f, 1.12f);
    MP::Read r = MP::ReadPoint(kActor, kFeet, m.Read());
    REQUIRE(r.point.has_value());
    CHECK(r.why == MP::Why::ok);
    CHECK((*r.point)[0] == doctest::Approx(-18.85f));
    CHECK((*r.point)[1] == doctest::Approx(111.0f));
    CHECK((*r.point)[2] == doctest::Approx(1.12f));
    // The addresses the game's code uses: [actor + 0x270], [that + 0x128], that + 0x2c.
    CHECK(MP::addr::kActorParts == 0x270);
    CHECK(MP::addr::kAttention == 0x128);
    CHECK(MP::addr::kLockPoint == 0x2c);
    // No component table / no component: the game marks the feet; here: none (the old height, over the feet).
    m.ptrs[kActor + MP::addr::kActorParts] = 0;
    r = MP::ReadPoint(kActor, kFeet, m.Read());
    CHECK_FALSE(r.point.has_value());
    CHECK(r.why == MP::Why::no_parts);
    m = WithPoint(-18.85f, 111.0f, 1.12f);
    m.ptrs[kParts + MP::addr::kAttention] = 0;
    r = MP::ReadPoint(kActor, kFeet, m.Read());
    CHECK_FALSE(r.point.has_value());
    CHECK(r.why == MP::Why::no_component);
    // The NaN the game tests for (0x7fc00000 in the first word).
    m = WithPoint(-18.85f, 111.0f, 1.12f);
    m.words[kAtt + MP::addr::kLockPoint] = MP::addr::kNone;
    r = MP::ReadPoint(kActor, kFeet, m.Read());
    CHECK_FALSE(r.point.has_value());
    CHECK(r.why == MP::Why::no_point);
    // Unreadable at any step.
    Memory empty;
    CHECK(MP::ReadPoint(kActor, kFeet, empty.Read()).why == MP::Why::unreadable);
    CHECK(MP::ReadPoint(0, kFeet, empty.Read()).why == MP::Why::unreadable);
    m = WithPoint(-18.85f, 111.0f, 1.12f);
    m.words.erase(kAtt + MP::addr::kLockPoint + 8);
    CHECK(MP::ReadPoint(kActor, kFeet, m.Read()).why == MP::Why::unreadable);
    // A strange point (far to the side, far over it, under its feet, not a number): none.
    for (const MP::Vec3& p : {MP::Vec3{-10.0f, 111.0f, 1.1f}, MP::Vec3{-18.9f, 125.0f, 1.1f}, MP::Vec3{-18.9f, 109.0f, 1.1f},
                              MP::Vec3{-18.9f, INFINITY, 1.1f}}) {
        m = WithPoint(p[0], p[1], p[2]);
        r = MP::ReadPoint(kActor, kFeet, m.Read());
        CHECK_FALSE(r.point.has_value());
        CHECK(r.why == MP::Why::strange);
    }
    // A big enemy's point high over it and a little off its middle is kept.
    m = WithPoint(-17.0f, kFeetY + 6.0f, 2.0f);
    CHECK(MP::ReadPoint(kActor, kFeet, m.Read()).point.has_value());
    for (const MP::Why w : {MP::Why::ok, MP::Why::no_parts, MP::Why::no_component, MP::Why::no_point, MP::Why::unreadable,
                            MP::Why::strange})
        CHECK(std::string(MP::WhyText(w)) != "?");
}

TEST_CASE("mark point, the board: each thing's last read, fresh for half a second, bounded") {
    MP::Board b;
    const MP::Read ok{MP::Vec3{1, 2, 3}, MP::Why::ok};
    b.Note(7, kFeet, ok, 1000);
    auto e = b.Of(7, 1400);
    REQUIRE(e.has_value());
    REQUIRE(e->point.has_value());
    CHECK((*e->point)[1] == doctest::Approx(2.0f));
    CHECK(e->feet[1] == doctest::Approx(kFeetY));
    CHECK_FALSE(b.Of(7, 1000 + MP::Board::kFreshMs + 1).has_value());   // stale
    CHECK_FALSE(b.Of(8, 1000).has_value());                              // never seen
    b.Note(0, kFeet, ok, 1000);                                           // no actor: nothing
    CHECK_FALSE(b.Of(0, 1000).has_value());
    b.Note(7, kFeet, MP::Read{std::nullopt, MP::Why::no_point}, 2000);   // a later read without a point replaces it
    e = b.Of(7, 2000);
    REQUIRE(e.has_value());
    CHECK_FALSE(e->point.has_value());
    CHECK(e->why == MP::Why::no_point);
    for (std::uint64_t i = 1; i <= MP::Board::kMost + 10; ++i) b.Note(100 + i, kFeet, ok, 5000 + i);
    CHECK(b.Of(100 + MP::Board::kMost + 10, 5000 + MP::Board::kMost + 10).has_value());   // the newest is kept
    b.Clear();
    CHECK_FALSE(b.Of(100 + MP::Board::kMost + 10, 5000 + MP::Board::kMost + 10).has_value());
}

TEST_CASE("mark point, the anchor: switched off or without a point it is the RC2.1 height over the feet, exactly") {
    const MP::Switches on = MP::Switches::Parse("", "", ""), off = MP::Switches::Parse("0", "", "");
    const MP::Board::Entry with{MP::Vec3{-18.88f, kFeetY + kHeadMiddle, 1.1f}, kFeet, MP::Why::ok, 1};
    const MP::Board::Entry without{std::nullopt, kFeet, MP::Why::no_component, 1};
    const float old_h = CoopLocalFairyAim::MarkHeight(CoopLocalFairyFlight::Kind::person);
    CHECK(old_h == doctest::Approx(1.9f));   // the person height that put B101's arrow 0.8 m over the Kokiri's head
    for (const auto& [sw, e] : {std::pair{off, std::optional(with)}, std::pair{on, std::optional(without)},
                                std::pair{on, std::optional<MP::Board::Entry>{}}}) {
        const MP::Anchor a = MP::AnchorOf(e, kFeet, old_h, CoopLocalFairyAim::kAnchorLowest, sw);
        CHECK_FALSE(a.game);
        CHECK(a.base == kFeet);
        CHECK(a.height == doctest::Approx(old_h));
        CHECK(a.lowest == doctest::Approx(CoopLocalFairyAim::kAnchorLowest));
        const Aim aim{0x77, kFeet, old_h};
        const Aim m = CoopLocalFairyAim::MarkAim(aim, a);
        CHECK(m.id == aim.id);
        CHECK(m.at == aim.at);
        CHECK(m.height == aim.height);
    }
    const MP::Anchor a = MP::AnchorOf(with, kFeet, old_h, CoopLocalFairyAim::kAnchorLowest, on);
    CHECK(a.game);
    CHECK(a.base == *with.point);
    CHECK(a.height == doctest::Approx(0.0f));
    CHECK(a.lowest == doctest::Approx(0.0f));
    CHECK(a.over_feet == doctest::Approx(kHeadMiddle));
}

TEST_CASE("mark point, B101: the sitting Kokiri, the arrow just over its head, not near the top of her half") {
    const Look look = HerCamera();
    const double head_top = YOf(look, kHeadTop), fairy = YOf(look, 1.6f);
    const float old_h = CoopLocalFairyAim::MarkHeight(CoopLocalFairyFlight::Kind::person);
    // RC2.1: the old height (1.9 m over its feet), placed as MarkNow placed it (the anchor rule).
    const Aim aim{kActor, kFeet, old_h};
    const auto old_mark = CoopLocalFairyAim::PlaceMarkOver(look, aim, kHers, 45.0f, 0);
    REQUIRE(old_mark.has_value());
    CHECK(TipY(*old_mark) < fairy);              // over her fairy, which circles at 1.6 m
    CHECK(head_top - TipY(*old_mark) > 150.0);   // far over the head (the round's still: some 250 to 380 px at 4K)
    // Now: over the game's own elevated cursor point (att+0x2c is already ~0.1 m over head top), lift default 0.0 m.
    const MP::Board::Entry e{MP::Vec3{kFeet[0], kFeetY + kHeadTop + 0.1f, kFeet[2]}, kFeet, MP::Why::ok, 1};
    const MP::Anchor a = MP::AnchorOf(e, kFeet, old_h, CoopLocalFairyAim::kAnchorLowest, MP::Switches::Parse("", "", ""));
    bool clamped = true;
    const auto mark = CoopLocalFairyAim::PlaceMarkOver(look, CoopLocalFairyAim::MarkAim(aim, a), kHers, 45.0f, 0, &clamped,
                                                       nullptr, a.lowest);
    REQUIRE(mark.has_value());
    CHECK_FALSE(clamped);
    const double tip = TipY(*mark);
    CHECK(tip < head_top);            // over the head ...
    CHECK(head_top - tip < 60.0);     // ... just over it (0.1 m)
    CHECK(tip > fairy);               // under her fairy
    CHECK(mark->y0 > kHers.y + kHers.h * 0.08f);   // not at the top of her half
    // Its middle over the target's middle, across.
    const auto mid = CoopLocalFairyAim::Project(look, {kFeet[0], kFeetY, kFeet[2]}, kHers.w / kHers.h,
                                                45.0 * 3.14159265358979323846 / 180.0);
    REQUIRE(mid.has_value());
    CHECK((mark->x0 + mark->x1) * 0.5f == doctest::Approx(kHers.x + (*mid)[0] * kHers.w).epsilon(0.002));
    // In her half only.
    CHECK(mark->x0 >= kHers.x);
    CHECK(mark->x1 <= kHers.x + kHers.w);
    CHECK(mark->y0 >= kHers.y);
    CHECK(mark->y1 <= kHers.y + kHers.h);
}

TEST_CASE("mark point, her half only: over the game's point the arrow never leaves her part, any place, any lift") {
    const Look look = HerCamera();
    for (const Box part : {Box{1920, 0, 1920, 2160}, Box{960, 0, 960, 1080}, Box{0, 540, 1920, 540}}) {
        for (int ix = -12; ix <= 12; ++ix)
            for (int iy = 0; iy <= 8; ++iy)
                for (const float lift : {0.0f, 0.2f, 1.5f}) {
                    const MP::Vec3 point{kFeet[0] + static_cast<float>(ix) * 0.7f, kFeetY + static_cast<float>(iy) * 0.75f,
                                         kFeet[2] + static_cast<float>(ix) * 0.3f};
                    const MP::Board::Entry e{point, kFeet, MP::Why::ok, 1};
                    const MP::Anchor a = MP::AnchorOf(e, kFeet, 1.9f, CoopLocalFairyAim::kAnchorLowest,
                                                      MP::Switches::Parse("", lift == 0.2f ? "" : std::to_string(lift), ""));
                    const auto m = CoopLocalFairyAim::PlaceMarkOver(look, CoopLocalFairyAim::MarkAim(Aim{1, kFeet, 1.9f}, a),
                                                                    part, 45.0f, static_cast<std::uint64_t>(ix * 31 + iy * 7),
                                                                    nullptr, nullptr, a.lowest);
                    if (!m) continue;
                    CHECK(m->x0 >= part.x);
                    CHECK(m->x1 <= part.x + part.w);
                    CHECK(m->y0 >= part.y);
                    CHECK(m->y1 <= part.y + part.h);
                }
    }
    // A point that is no number: no marker rather than one in the wrong place.
    CHECK_FALSE(CoopLocalFairyAim::PlaceMarkOver(look, Aim{1, kFeet, 0.2f}, kHers, 45.0f, 0, nullptr, nullptr, NAN).has_value());
}
