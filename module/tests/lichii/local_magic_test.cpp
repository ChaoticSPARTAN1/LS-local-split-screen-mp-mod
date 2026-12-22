// SPDX-License-Identifier: GPL-3.0-or-later
// Unit tests for RC3.0.3 shared magic pool (coop_local_magic.h), heart pieces 1-3 full-heal tracker
// (coop_local_hearts.h), and A-button talker priority (coop_local_pad.h). Credit: ChaoticSPARTAN1.
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_hearts.h"
#include "coop_local_magic.h"
#include "coop_local_pad.h"

namespace {

struct FakeMem {
    std::map<std::uint64_t, std::vector<std::uint8_t>> blocks;
    void Put(std::uint64_t a, const void* p, std::size_t n) {
        auto& v = blocks[a];
        v.assign(static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n);
    }
    void Put64(std::uint64_t a, std::uint64_t v) { Put(a, &v, 8); }
    void Put32(std::uint64_t a, std::int32_t v) { Put(a, &v, 4); }
    bool Read(std::uint64_t a, void* out, std::size_t n) const {
        for (const auto& [base, b] : blocks)
            if (a >= base && a + n <= base + b.size()) {
                std::memcpy(out, b.data() + (a - base), n);
                return true;
            }
        return false;
    }
    CoopLocalMagic::Read Fn() const {
        return [this](std::uint64_t a, void* out, std::size_t n) { return Read(a, out, n); };
    }
};

}  // namespace

TEST_SUITE("local magic and progression") {

TEST_CASE("MpOf follows actor -> components -> PlayerComponent -> mMP and rejects out-of-range") {
    FakeMem m;
    const std::uint64_t actor = 0x1000, table = 0x2000, pcomp = 0x3000;
    m.Put64(actor + CoopLocalMagic::addr::kActorComponents, table);
    m.Put64(table + CoopLocalMagic::addr::kComponentPlayer, pcomp);
    m.Put32(pcomp + CoopLocalMagic::addr::kMpValue, 240);
    const auto got = CoopLocalMagic::MpOf(m.Fn(), actor);
    REQUIRE(got);
    CHECK(got->mp_addr == pcomp + CoopLocalMagic::addr::kMpValue);
    CHECK(got->mp == 240);
    m.Put32(pcomp + CoopLocalMagic::addr::kMpValue, 481);
    CHECK_FALSE(CoopLocalMagic::MpOf(m.Fn(), actor).has_value());
    m.Put32(pcomp + CoopLocalMagic::addr::kMpValue, -1);
    CHECK_FALSE(CoopLocalMagic::MpOf(m.Fn(), actor).has_value());
    CHECK_FALSE(CoopLocalMagic::MpOf(m.Fn(), 0).has_value());
}

TEST_CASE("Pool shares Magic unlock, Double Magic, refills, spell spend, and Lens 2x drain") {
    CoopLocalMagic::Pool pool;
    // Start at MPMax = 0, both 0.
    auto o = pool.Step(true, 0, {{0, 0}, {1, 0}});
    CHECK(o.started);
    CHECK(o.pool == 0);
    CHECK(o.writes.empty());

    // Great Fairy unlocks Magic (0 -> 240): PouchSystemActor fills P1 to 240; P2 is still 0.
    o = pool.Step(true, 240, {{0, 240}, {1, 0}});
    CHECK_FALSE(o.started);
    CHECK(o.pool == 240);
    REQUIRE(o.writes.size() == 1);
    CHECK(o.writes[0] == CoopLocalMagic::Write{1, 240});

    // P2 casts a spell (-60) while P1 is unchanged: pool drops to 180, P1 written 180.
    o = pool.Step(true, 240, {{0, 240}, {1, 180}});
    CHECK(o.pool == 180);
    REQUIRE(o.writes.size() == 1);
    CHECK(o.writes[0] == CoopLocalMagic::Write{0, 180});

    // P1 picks up a Magic Jar (+40) on the same frame P2 uses Fire Arrow (-20): net +20 -> 200.
    o = pool.Step(true, 240, {{0, 220}, {1, 160}});
    CHECK(o.pool == 200);
    REQUIRE(o.writes.size() == 2);
    CHECK(o.writes[0] == CoopLocalMagic::Write{0, 200});
    CHECK(o.writes[1] == CoopLocalMagic::Write{1, 200});

    // Second Lens-of-Truth drain (-10 extra_delta): both drop to 190.
    o = pool.Step(true, 240, {{0, 200}, {1, 200}}, -10);
    CHECK(o.pool == 190);
    REQUIRE(o.writes.size() == 2);
    CHECK(o.writes[0] == CoopLocalMagic::Write{0, 190});
    CHECK(o.writes[1] == CoopLocalMagic::Write{1, 190});

    // Double Magic unlock (240 -> 480) refills P1 to 480: P2 also jumps to 480.
    o = pool.Step(true, 480, {{0, 480}, {1, 190}});
    CHECK(o.pool == 480);
    REQUIRE(o.writes.size() == 1);
    CHECK(o.writes[0] == CoopLocalMagic::Write{1, 480});

    // LensDrain atomic accumulator.
    CoopLocalMagic::LensDrain ld;
    ld.Add(-4);
    ld.Add(-6);
    CHECK(ld.Take() == -10);
    CHECK(ld.Take() == 0);

    // Off-switch resets pool cleanly.
    CHECK(CoopLocalMagic::AllowedFrom(nullptr));
    CHECK_FALSE(CoopLocalMagic::AllowedFrom("0"));
    CHECK_FALSE(CoopLocalMagic::AllowedFrom("off"));
    o = pool.Step(false, 480, {{0, 480}, {1, 480}});
    CHECK_FALSE(o.pool.has_value());
    CHECK(o.writes.empty());
}

TEST_CASE("HeartPieceTracker triggers full heal on pieces 1-3 and not on init or 4th-piece wrap") {
    CoopLocalHearts::HeartPieceTracker t;
    CHECK_FALSE(t.Step(true, 0));   // initial observation
    CHECK(t.Step(true, 1));         // piece 1
    CHECK_FALSE(t.Step(true, 1));   // steady
    CHECK(t.Step(true, 2));         // piece 2
    CHECK(t.Step(true, 3));         // piece 3
    CHECK_FALSE(t.Step(true, 0));   // 4th piece wraps 3 -> 0 (handled by SyncContainer)
    CHECK_FALSE(t.Step(false, 1));  // off resets
    CHECK_FALSE(t.Step(true, 2));   // re-init after off does not spuriously heal
}

TEST_CASE("Pad Router::NoteInteract prioritizes A-button press over P1 combat presses") {
    CoopLocalPad::Router r;
    const auto empty_read = [](std::uint64_t, void*, std::size_t) { return false; };
    // Advance a few frames; P2 presses A to open a chest/shop at frame 5, then P1 swings sword at frame 8.
    for (int i = 0; i < 5; i++) r.Step(0, {}, empty_read);
    r.NoteInteract(1);
    for (int i = 0; i < 3; i++) r.Step(0, {}, empty_read);
    // Simulate a non-A button press by P1 via See(talk) after NoteInteract(1): P2 still owns talk!
    r.See({false, true, false});
    // Without own_[0] populated, owner falls back to 0 (pad lost safety), so verify via Talker indirectly
    // by populating a fake controller manager so seat 1's pad is live.
    CoopLocalPad::Router r2;
    FakeMem m;
    const std::uint64_t mgr = 0x10000, c1 = 0x20000;
    m.Put64(mgr + CoopLocalInput::ControllerSlot(1), c1);
    CoopLocalPad::Seats seats{};
    seats[0].wanted = true;
    const auto read_fn = m.Fn();
    for (int i = 0; i < 5; i++) r2.Step(mgr, seats, read_fn);
    r2.NoteInteract(1);
    r2.Step(mgr, seats, read_fn);
    r2.See({false, true, false});
    CHECK(r2.TalkOwner() == 1);
    r2.See({false, false, false});
    CHECK(r2.TalkOwner() == -1);
}

}  // namespace
