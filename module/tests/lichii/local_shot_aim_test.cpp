// SPDX-License-Identifier: GPL-3.0-or-later
// Unit tests for CoopLocalShotAim (Bow/Slingshot aim redirect, prepared NormalArrow scan, Hookshot Sight_Line shift).
// Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>

#include "coop_local_aim.h"
#include "coop_local_audio.h"
#include "coop_local_haptics.h"
#include "coop_local_lockon_aim.h"
#include "coop_local_shot_aim.h"

namespace {

struct FakeMem {
    std::map<std::uint64_t, std::uint8_t> bytes;

    template <typename T>
    void Put(std::uint64_t addr, const T& val) {
        const auto* p = reinterpret_cast<const std::uint8_t*>(&val);
        for (std::size_t i = 0; i < sizeof(T); ++i) bytes[addr + i] = p[i];
    }
    template <typename T>
    T Get(std::uint64_t addr) const {
        T out{};
        auto* p = reinterpret_cast<std::uint8_t*>(&out);
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            const auto it = bytes.find(addr + i);
            p[i] = it != bytes.end() ? it->second : 0;
        }
        return out;
    }
    CoopLocalShotAim::ReadFn Reader() const {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            auto* p = static_cast<std::uint8_t*>(out);
            for (std::size_t i = 0; i < n; ++i) {
                const auto it = bytes.find(a + i);
                p[i] = it != bytes.end() ? it->second : 0;
            }
            return true;
        };
    }
    CoopLocalShotAim::WriteFn Writer() {
        return [this](std::uint64_t a, const void* in, std::size_t n) {
            const auto* p = static_cast<const std::uint8_t*>(in);
            for (std::size_t i = 0; i < n; ++i) bytes[a + i] = p[i];
            return true;
        };
    }
};

}  // namespace

TEST_CASE("local_shot_aim: AssignableIndexOf maps elemental arrows, slingshot, and boomerang") {
    using namespace CoopLocalShotAim;
    CHECK(AssignableIndexOf("Boomerang") == 3);
    CHECK(AssignableIndexOf("SlingShot") == 4);
    CHECK(AssignableIndexOf("Hookshot") == 5);
    CHECK(AssignableIndexOf("Longshot") == 6);
    CHECK(AssignableIndexOf("Bow") == 30);
    CHECK(AssignableIndexOf("FireArrow") == 46);
    CHECK(AssignableIndexOf("IceArrow") == 47);
    CHECK(AssignableIndexOf("LightArrow") == 48);
    CHECK(AssignableIndexOf("UnknownItem") == -1);
}

TEST_CASE("local_shot_aim: ScanShooter and RedirectEntryAim rewrite both ShooterComponent and ShootableComponent") {
    using namespace CoopLocalShotAim;
    FakeMem mem;
    const std::uint64_t player = 0x1050000000ull;
    const std::uint64_t parts = 0x1051000000ull;
    const std::uint64_t shooter = 0x1052000000ull;
    const std::uint64_t buckets = 0x1053000000ull;
    const std::uint64_t entries = 0x1054000000ull;
    const std::uint64_t holder = 0x1055000000ull;
    const std::uint64_t proj = 0x1056000000ull;
    const std::uint64_t pparts = 0x1057000000ull;
    const std::uint64_t shootable = 0x1058000000ull;

    mem.Put(player + addr::kActorParts, parts);
    mem.Put(parts + addr::kPartsShooterComp, shooter);
    mem.Put(shooter + addr::kShooterBuckets, buckets);
    mem.Put(shooter + addr::kShooterCap, std::uint32_t{4});

    const std::uint64_t b1 = buckets + addr::kBucketStride;
    mem.Put(b1 + addr::kBucketKeyHash, std::uint32_t{0x12345678u});
    mem.Put(b1 + addr::kBucketCount, std::uint32_t{1});
    mem.Put(b1 + addr::kBucketEntries, entries);

    mem.Put(entries + addr::kEntryLinkHolder, holder);
    mem.Put(entries + addr::kEntryLinkId, std::uint32_t{7});
    mem.Put(holder + addr::kHolderActor, proj);
    // Game writes ArrowInitialSpeed (1.875 for Bow) * old_dir at +0x7c, and (0,0,0) at muzzlePos (+0x88)!
    mem.Put(entries + addr::kEntryShootDir, Vec3{1.875f, 0.0f, 0.0f});
    mem.Put(entries + addr::kEntryMuzzlePos, Vec3{0.0f, 0.0f, 0.0f});
    mem.Put(entries + addr::kEntryShootSerial, std::uint32_t{42});
    mem.Put(entries + addr::kEntryStateA, std::uint8_t{0});
    mem.Put(entries + addr::kEntryStateB, std::uint8_t{2});  // launching
    mem.Put(entries + addr::kEntryStateC, std::uint8_t{1});

    mem.Put(proj + addr::kActorParts, pparts);
    mem.Put(pparts + addr::kPartsShootableComp, shootable);
    mem.Put(shootable + addr::kShootableEntry + addr::kEntryShootDir, Vec3{1.875f, 0.0f, 0.0f});
    mem.Put(shootable + addr::kShootableLaunchFlags, addr::kLaunchQueuedBit);

    const auto found = ScanShooter(mem.Reader(), player);
    REQUIRE(found.size() == 1);
    CHECK(found[0].proj_actor == proj);
    CHECK(found[0].shootable == shootable);
    CHECK(found[0].shoot_serial == 42u);
    CHECK(found[0].launching);
    CHECK_FALSE(found[0].prepared);

    CoopLocalHookAim::Look her;
    her.valid = true;
    her.eye = {10.0f, 1.5f, 18.0f};
    her.target = {10.0f, 1.5f, 25.0f};  // looking strictly along +Z
    const Vec3 feet{10.0f, 0.1f, 22.0f};

    AimRay ray{};
    REQUIRE(RedirectEntryAim(mem.Reader(), mem.Writer(), found[0], her, feet, 80.0f, addr::kBowDefaultSpeed, &ray));

    // Must preserve ArrowInitialSpeed (1.875) along +Z and never subtract zero muzzlePos.
    const Vec3 dir_s = mem.Get<Vec3>(entries + addr::kEntryShootDir);
    const Vec3 dir_p = mem.Get<Vec3>(shootable + addr::kShootableEntry + addr::kEntryShootDir);
    CHECK(dir_s[0] == doctest::Approx(0.0f).epsilon(1e-4));
    CHECK(dir_s[1] == doctest::Approx(0.0f).epsilon(1e-4));
    CHECK(dir_s[2] == doctest::Approx(1.875f).epsilon(1e-4));
    CHECK(dir_p[2] == doctest::Approx(1.875f).epsilon(1e-4));
    // aimOrigin must be projected to shooter depth - 0.6f: 22.0 - 0.6 = 21.4 (not camera eye 18.0).
    const Vec3 orig_p = mem.Get<Vec3>(shootable + addr::kShootableEntry + addr::kEntryAimOrigin);
    CHECK(orig_p[2] == doctest::Approx(21.4f).epsilon(1e-3));
    // kFlagAimTargetValid must be CLEARED (and aimTarget NaN) so OoT runs its native 20 m convergence curve cleanly!
    CHECK((mem.Get<std::uint8_t>(shootable + addr::kShootableEntry + addr::kEntryFlags) & addr::kFlagAimTargetValid) == 0);
    CHECK(std::isnan(mem.Get<Vec3>(shootable + addr::kShootableEntry + addr::kEntryAimTarget)[0]));
}

TEST_CASE("local_shot_aim: private camera requires exact P2 piece, live holder and fresh local view") {
    using namespace CoopLocalShotAim;
    namespace H = CoopLocalHookAim;
    FakeMem mem;
    const std::uint64_t component = 0x1060000000, piece = component + 0x1000, name = piece + 0x1000;
    const std::uint64_t holder = name + 0x1000, player = holder + 0x1000;
    mem.Put(component + H::addr::kAimPiece, piece);
    mem.Put(component + H::addr::kAimOwnerHolder, holder);
    mem.Put(component + H::addr::kAimOwnerId, std::uint32_t{3});
    mem.Put(holder + H::addr::kHolderId, std::uint32_t{3});
    mem.Put(holder + H::addr::kHolderActor, player);
    mem.Put(player + addr::kActorPosition, Vec3{-4.69f, 109.28f, 9.31f});
    mem.Put(piece + addr::kActorName, name);
    mem.Put(name, "Weapon_Range_SlingShot");
    H::Seats seats{};
    seats[0] = {player, H::Look{{-4.0f, 110.0f, 9.0f}, {4.6f, 112.9f, 9.5f}, true, 1000}};
    auto selected = [&] { return SelectSeatCamera(mem.Reader(), component, seats, 1010).selected; };
    REQUIRE(selected());
    SUBCASE("wrong player") { seats[0].first += 0x1000; }
    SUBCASE("seat empty") { seats[0] = {}; }
    SUBCASE("stale id") { mem.Put(holder + H::addr::kHolderId, std::uint32_t{4}); }
    SUBCASE("inactive owner") { mem.Put(player + H::addr::kActorState, std::uint32_t{7}); }
    SUBCASE("other piece") { mem.Put(name, "Weapon_Range_Hookshot"); }
    SUBCASE("stale view") { seats[0].second.at_ms = 0; }
    SUBCASE("future view") { seats[0].second.at_ms = 1011; }
    SUBCASE("degenerate view") { seats[0].second.eye = seats[0].second.target; }
    SUBCASE("nonfinite view") { seats[0].second.eye[0] = std::numeric_limits<float>::quiet_NaN(); }
    SUBCASE("distant view") { seats[0].second.eye[0] = 100; }
    CHECK_FALSE(selected());
}

TEST_CASE("local_shot_aim: Runner relaunches ShootableArrow once per (proj, serial) and supports pooled actor reuse") {
    using namespace CoopLocalShotAim;
    FakeMem mem;
    const std::uint64_t main_base = 0x80020000ull;
    const std::uint64_t player = 0x1050000000ull;
    const std::uint64_t parts = 0x1051000000ull;
    const std::uint64_t shooter = 0x1052000000ull;
    const std::uint64_t buckets = 0x1053000000ull;
    const std::uint64_t entries = 0x1054000000ull;
    const std::uint64_t holder = 0x1055000000ull;
    const std::uint64_t proj = 0x1056000000ull;
    const std::uint64_t pparts = 0x1057000000ull;
    const std::uint64_t shootable = 0x1058000000ull;
    const std::uint64_t action = 0x1059000000ull;

    mem.Put(player + addr::kActorPosition, Vec3{-11.0f, 149.3f, 160.0f});
    mem.Put(player + addr::kActorParts, parts);
    mem.Put(parts + addr::kPartsShooterComp, shooter);
    mem.Put(shooter + addr::kShooterBuckets, buckets);
    mem.Put(shooter + addr::kShooterCap, std::uint32_t{2});

    const std::uint64_t b0 = buckets;
    mem.Put(b0 + addr::kBucketKeyHash, std::uint32_t{0xABCDEF01u});
    mem.Put(b0 + addr::kBucketCount, std::uint32_t{1});
    mem.Put(b0 + addr::kBucketEntries, entries);

    mem.Put(entries + addr::kEntryLinkHolder, holder);
    mem.Put(entries + addr::kEntryLinkId, std::uint32_t{3});
    mem.Put(holder + addr::kHolderActor, proj);
    mem.Put(entries + addr::kEntryShootDir, Vec3{0.0f, 0.0f, -1.0f});  // Slingshot speed 1.0
    mem.Put(entries + addr::kEntryShootSerial, std::uint32_t{1});
    mem.Put(entries + addr::kEntryStateB, std::uint8_t{2});
    mem.Put(entries + addr::kEntryStateC, std::uint8_t{1});

    mem.Put(proj + addr::kActorParts, pparts);
    mem.Put(pparts + addr::kPartsShootableComp, shootable);
    mem.Put(shootable + addr::kShootableActiveAction, action);
    mem.Put(shootable + addr::kShootableEntry + addr::kEntryShootDir, Vec3{0.0f, 0.0f, -1.0f});
    mem.Put(shootable + addr::kShootableLaunchFlags, addr::kLaunchQueuedBit);
    mem.Put(shootable + addr::kShootableVisualOffset, Vec3{9.0f, 9.0f, 9.0f});
    mem.Put(action, main_base + addr::kShootableArrowVtable);
    mem.Put(action + addr::kActionFlags, std::uint16_t{0});

    CoopLocalHookAim::Seats seats{};
    seats[0].first = player;
    seats[0].second.valid = true;
    seats[0].second.at_ms = 1000;
    seats[0].second.eye = {-7.0f, 151.0f, 160.0f};
    seats[0].second.target = {-17.0f, 151.0f, 160.0f};  // strictly -X

    {
        FakeMem copy = mem;
        Runner native(true);
        const std::uint64_t name = proj + 0x10000;
        copy.Put(proj + addr::kActorName, name);
        copy.Put(name, "Shootable_DekuSeed");
        const Vec3 feet{-11.0f, 149.3f, 160.0f};
        copy.Put(holder + CoopLocalHookAim::addr::kHolderId, std::uint32_t{3});
        native.NoteSeatCamera(player, 1000, seats[0].second, feet);
        CHECK_FALSE(native.RecentP2Seed(1001));
        const auto before = copy.bytes;
        std::string line;
        CHECK_FALSE(native.Step(main_base, seats, 1010, copy.Reader(), copy.Writer(), false, &line));
        CHECK(line.find("native seat camera") != std::string::npos);
        CHECK_FALSE(native.Step(main_base, seats, 1020, copy.Reader(), copy.Writer(), false));
        CHECK(copy.bytes == before);
        const auto event = native.RecentP2Seed(1810);
        REQUIRE(event.has_value());
        CHECK(event->actor == player);
        CHECK(event->projectile == proj);
        CHECK(event->at_ms == 1010);
        CHECK(event->eye == seats[0].second.eye);
        CHECK(event->target == seats[0].second.target);
        CHECK(event->feet == feet);
        CHECK_FALSE(native.RecentP2Seed(1811));
        CHECK_FALSE(native.RecentP2Seed(1009));
        native.CompetingCamera(1021);
        CHECK_FALSE(native.RecentP2Seed(1022));
        for (int mode = 0; mode < 4; ++mode) {
            Runner competing(true);
            FakeMem other = copy;
            if (mode == 0) competing.CompetingCamera(10);
            if (mode == 1) competing.CompetingCamera(1009);
            if (mode == 2) other.Put(holder + CoopLocalHookAim::addr::kHolderId, std::uint32_t{4});
            if (mode == 3) competing.CompetingCamera(9);
            competing.NoteSeatCamera(player, 1010, seats[0].second, feet);
            CHECK_FALSE(competing.Step(main_base, seats, 1011, other.Reader(), other.Writer(), false));
            CHECK(competing.RecentP2Seed(1030).has_value() == (mode == 3));
        }
        copy.Put(entries + addr::kEntryShootSerial, std::uint32_t{2});
        CHECK(native.Step(main_base, seats, 1030, copy.Reader(), copy.Writer(), false).has_value());
        native.NoteSeatCamera(player, 800, seats[0].second, feet);
        copy.Put(entries + addr::kEntryShootSerial, std::uint32_t{3});
        CHECK(native.Step(main_base, seats, 1040, copy.Reader(), copy.Writer(), false).has_value());
        native.NoteSeatCamera(player, 1040, seats[0].second, feet);
        copy.Put(entries + addr::kEntryShootSerial, std::uint32_t{4});
        copy.Put(name, "NormalArrow");
        CHECK(native.Step(main_base, seats, 1050, copy.Reader(), copy.Writer(), false).has_value());
    }

    Runner runner(true);
    runner.NoteMuzzle(1, Vec3{-11.2f, 150.4f, 160.3f}, 1000);

    std::string note;
    const auto call1 = runner.Step(main_base, seats, 1010, mem.Reader(), mem.Writer(), false, &note);
    REQUIRE(call1.has_value());
    CHECK(call1->function == main_base + addr::kShootableArrowEnter);
    CHECK(call1->x[0] == action);
    CHECK((mem.Get<std::uint16_t>(action + addr::kActionFlags) & 0x1u) != 0);
    CHECK(mem.Get<std::uint32_t>(action + addr::kActionSubstate) == 1u);
    // visualOffset initialized to 0.885^2 * converge (NOT zeroed onto camera ray!) so P2's trail sweeps visibly from hand.
    const Vec3 conv = mem.Get<Vec3>(action + addr::kActionConvergeOffset);
    const Vec3 vis0 = mem.Get<Vec3>(shootable + addr::kShootableVisualOffset);
    CHECK(vis0[0] == doctest::Approx(conv[0] * addr::kConvergeFrame0Scale).epsilon(1e-3));
    CHECK(vis0[2] == doctest::Approx(conv[2] * addr::kConvergeFrame0Scale).epsilon(1e-3));
    CHECK(mem.Get<Vec3>(shootable + addr::kShootableEntry + addr::kEntryShootDir)[0] == doctest::Approx(-1.0f).epsilon(1e-4));

    // Same (proj, serial=1) on next frame must NOT relaunch again.
    CHECK_FALSE(runner.Step(main_base, seats, 1020, mem.Reader(), mem.Writer(), false).has_value());

    // Pooled reuse of same proj_actor with incremented shoot_serial=2 MUST relaunch again!
    mem.Put(entries + addr::kEntryShootSerial, std::uint32_t{2});
    const auto call2 = runner.Step(main_base, seats, 1030, mem.Reader(), mem.Writer(), false);
    REQUIRE(call2.has_value());
    CHECK(call2->function == main_base + addr::kShootableArrowEnter);
}

TEST_CASE("local_shot_aim: ShiftHookSightLine moves beam origin to carried muzzle while locking far hitpoint") {
    using namespace CoopLocalShotAim;
    FakeMem mem;
    const std::uint64_t main_base = 0x80020000ull;
    const std::uint64_t weapon = 0x1060000000ull;
    const std::uint64_t parts = 0x1061000000ull;
    const std::uint64_t hc = 0x1062000000ull;
    const std::uint64_t base_tbl = 0x1063000000ull;
    const std::uint64_t stride_tbl = 0x1064000000ull;
    const std::uint64_t pool_base = 0x1065000000ull;
    const std::uint64_t pool_stride = 0x200ull;
    const std::uint64_t emitter = pool_base + pool_stride * 3;
    const std::uint64_t emitter2 = pool_base + pool_stride * 4;

    mem.Put(weapon + addr::kActorParts, parts);
    mem.Put(parts + addr::kPartsHookshotComp, hc);
    struct Handle {
        std::int8_t pool_idx;
        std::uint8_t pad;
        std::int16_t slot_idx;
        std::uint32_t unique_id;
    } h{2, 0, 3, 0xABCD1234u}, h2{2, 0, 4, 0xDEAD5678u};
    mem.Put(hc + addr::kHookSightHandle, h);
    mem.Put(hc + addr::kHookSightHandle2, h2);
    mem.Put(main_base + addr::kVfxBaseTable, base_tbl);
    mem.Put(main_base + addr::kVfxStrideTable, stride_tbl);
    mem.Put(base_tbl + 16, pool_base);
    mem.Put(stride_tbl + 16, pool_stride);
    mem.Put(emitter + addr::kEmitterUniqueId, std::uint32_t{0xABCD1234u});
    mem.Put(emitter2 + addr::kEmitterUniqueId, std::uint32_t{0xDEAD5678u});
    // Old beam from (0, 1.5, 0) to (0, 1.5, 20.0): col1 = (0, 0, 20)
    const std::array<float, 12> old_m{
        1, 0, 0, 0.0f,
        0, 0, 1, 1.5f,
        0, 20.0f, 0, 0.0f,
    };
    mem.Put(emitter + addr::kEmitterMtx34, old_m);
    mem.Put(emitter + addr::kEmitterFlags, std::uint32_t{0x1});
    mem.Put(emitter2 + addr::kEmitter2Mtx34, old_m);
    mem.Put(emitter2 + addr::kEmitter2FlagsA, std::uint32_t{0x2});
    mem.Put(emitter2 + addr::kEmitter2FlagsB, std::uint32_t{0x4});

    SightShiftMemo memo;
    SightShiftReport rep;
    const auto shift_fn = [](const Vec3& p) { return Vec3{p[0] - 0.1f, p[1] - 0.15f, p[2]}; };
    REQUIRE(ShiftHookSightLine(main_base, mem.Reader(), mem.Writer(), weapon, shift_fn, &memo, &rep));
    CHECK(rep.h1_shifted);
    CHECK(rep.h2_shifted);
    CHECK(rep.beam_len == doctest::Approx(20.0008f).epsilon(1e-2));

    const auto new_m = mem.Get<std::array<float, 12>>(emitter + addr::kEmitterMtx34);
    // New origin shifted by (-0.1, -0.15, 0)
    CHECK(new_m[3] == doctest::Approx(-0.1f));
    CHECK(new_m[7] == doctest::Approx(1.35f));
    CHECK(new_m[11] == doctest::Approx(0.0f));
    // Far endpoint P_end = new_origin + new_col1 stays locked at (0, 1.5, 20.0)
    CHECK(new_m[3] + new_m[1] == doctest::Approx(0.0f).epsilon(1e-4));
    CHECK(new_m[7] + new_m[5] == doctest::Approx(1.5f).epsilon(1e-4));
    CHECK(new_m[11] + new_m[9] == doctest::Approx(20.0f).epsilon(1e-4));
    CHECK((mem.Get<std::uint32_t>(emitter + addr::kEmitterFlags) & addr::kEmitterDirtyBits) == addr::kEmitterDirtyBits);

    // Handle 2 (+0x5f0 -> emitter2+0x100) also shifted with dirty bits at +0xb8/+0xbc
    const auto new_m2 = mem.Get<std::array<float, 12>>(emitter2 + addr::kEmitter2Mtx34);
    CHECK(new_m2[3] == doctest::Approx(-0.1f));
    CHECK(new_m2[7] == doctest::Approx(1.35f));
    CHECK(new_m2[11] + new_m2[9] == doctest::Approx(20.0f).epsilon(1e-4));
    CHECK((mem.Get<std::uint32_t>(emitter2 + addr::kEmitter2FlagsA) & addr::kEmitter2DirtyBit) == addr::kEmitter2DirtyBit);
    CHECK((mem.Get<std::uint32_t>(emitter2 + addr::kEmitter2FlagsB) & addr::kEmitter2DirtyBit) == addr::kEmitter2DirtyBit);

    // Calling a second time without the game overwriting the emitters must NOT double-shift
    CHECK_FALSE(ShiftHookSightLine(main_base, mem.Reader(), mem.Writer(), weapon, shift_fn, &memo));
    CHECK(mem.Get<std::array<float, 12>>(emitter + addr::kEmitterMtx34)[7] == doctest::Approx(1.35f));
    CHECK(mem.Get<std::array<float, 12>>(emitter2 + addr::kEmitter2Mtx34)[7] == doctest::Approx(1.35f));
}

TEST_CASE("local_shot_aim: Boomerang patches ExecuteSetBoomerangLinearVelocity TargetPos and recomputes native arc once") {
    using namespace CoopLocalShotAim;
    FakeMem mem;
    const std::uint64_t main_base = 0x80020000ull;
    const std::uint64_t player = 0x1070000000ull;
    const std::uint64_t parts = 0x1071000000ull;
    const std::uint64_t shooter = 0x1072000000ull;
    const std::uint64_t buckets = 0x1073000000ull;
    const std::uint64_t entries = 0x1074000000ull;
    const std::uint64_t holder = 0x1075000000ull;
    const std::uint64_t proj = 0x1076000000ull;
    const std::uint64_t pparts = 0x1077000000ull;
    const std::uint64_t aih = 0x1078000000ull;
    const std::uint64_t aiset = 0x1079000000ull;
    const std::uint64_t aiarr = 0x107A000000ull;
    const std::uint64_t aientry = 0x107B000000ull;
    const std::uint64_t aictrl = 0x107C000000ull;
    const std::uint64_t aiow = 0x107D000000ull;
    const std::uint64_t narr = 0x107E000000ull;
    const std::uint64_t bnode = 0x107F000000ull;
    const std::uint64_t tpos = 0x1080000000ull;

    mem.Put(player + addr::kActorPosition, Vec3{0.0f, 0.0f, 0.0f});
    mem.Put(player + addr::kActorParts, parts);
    mem.Put(parts + addr::kPartsShooterComp, shooter);
    mem.Put(shooter + addr::kShooterBuckets, buckets);
    mem.Put(shooter + addr::kShooterCap, std::uint32_t{2});

    mem.Put(buckets + addr::kBucketKeyHash, addr::kBoomerangKeyHash);
    mem.Put(buckets + addr::kBucketCount, std::uint32_t{1});
    mem.Put(buckets + addr::kBucketEntries, entries);

    mem.Put(entries + addr::kEntryLinkHolder, holder);
    mem.Put(entries + addr::kEntryLinkId, std::uint32_t{9});
    mem.Put(holder + addr::kHolderActor, proj);
    mem.Put(entries + addr::kEntryShootSerial, std::uint32_t{5});
    mem.Put(entries + addr::kEntryStateB, std::uint8_t{2});
    mem.Put(entries + addr::kEntryStateC, std::uint8_t{1});

    // Wire AIController -> ExecuteSetBoomerangLinearVelocity node
    mem.Put(proj + addr::kActorParts, pparts);
    mem.Put(pparts + CoopLocalLockOnAim::addr::kPartsAiHolder, aih);
    mem.Put(aih + CoopLocalLockOnAim::addr::kAiHolderIdx, std::int32_t{0});
    mem.Put(aih + CoopLocalLockOnAim::addr::kAiHolderSet, aiset);
    mem.Put(aiset + CoopLocalLockOnAim::addr::kAiSetArray, aiarr);
    mem.Put(aiarr, aientry);
    mem.Put(aientry + CoopLocalLockOnAim::addr::kAiEntryCtrl, aictrl);
    mem.Put(aictrl + CoopLocalLockOnAim::addr::kAiCtrlOwnerWrap, aiow);
    mem.Put(aiow + CoopLocalLockOnAim::addr::kAiOwnerActor, proj);
    mem.Put(aictrl + CoopLocalLockOnAim::addr::kAiNodeCount, std::uint32_t{1});
    mem.Put(aictrl + CoopLocalLockOnAim::addr::kAiNodeArray, narr);
    mem.Put(narr, bnode);
    mem.Put(bnode, main_base + addr::kBoomLinVelVtA);
    mem.Put(bnode + addr::kBoomNodeStartPos, Vec3{1.0f, 1.0f, 2.0f});
    mem.Put(bnode + addr::kBoomNodeTargetPlug, tpos | 1ull);  // tagged plug ptr (& ~3ull)
    mem.Put(bnode + addr::kBoomNodeReflected, std::uint8_t{1});

    CoopLocalHookAim::Seats seats{};
    seats[0].first = player;
    seats[0].second.valid = true;
    seats[0].second.at_ms = 2000;
    seats[0].second.eye = {1.0f, 1.1f, -2.0f};
    seats[0].second.target = {1.0f, 1.1f, 8.0f};  // strictly +Z

    Runner runner(true);
    std::string note;
    const auto call1 = runner.Step(main_base, seats, 2010, mem.Reader(), mem.Writer(), false, &note);
    REQUIRE(call1.has_value());
    CHECK(call1->function == main_base + addr::kBoomLinVelCalcArc);
    CHECK(call1->x[0] == bnode);
    const Vec3 wt = mem.Get<Vec3>(tpos);
    CHECK(wt[0] == doctest::Approx(1.0f).epsilon(1e-3));
    CHECK(wt[1] == doctest::Approx(1.0f).epsilon(1e-3));
    CHECK(wt[2] == doctest::Approx(12.0f).epsilon(1e-3));  // StartPos.z (2.0) + kBoomRange (10.0)
    CHECK(mem.Get<std::uint8_t>(bnode + addr::kBoomNodeReflected) == 0u);

    // Same (proj, serial=5) must NOT recompute again on next frame!
    CHECK_FALSE(runner.Step(main_base, seats, 2020, mem.Reader(), mem.Writer(), false).has_value());
}

TEST_CASE("local_shot_aim: ShiftHookChainBase translates entry+0xa0 & shootable+0x208 without touching +0x6c0 normal") {
    using namespace CoopLocalShotAim;
    FakeMem mem;
    const std::uint64_t entry = 0x1080000000ull;
    const std::uint64_t shootable = 0x1081000000ull;
    mem.Put(entry + addr::kEntryAimOrigin, Vec3{1.0f, 1.5f, 2.0f});
    mem.Put(shootable + addr::kShootableEntry + addr::kEntryAimOrigin, Vec3{1.0f, 1.5f, 2.0f});
    mem.Put(shootable + 0x6c0ull, Vec3{0.0f, 1.0f, 0.0f});  // hit surface normal — MUST NOT BE TOUCHED!

    EntryInfo e{};
    e.entry_addr = entry;
    e.shootable = shootable;
    ChainShiftMemo memo;
    const Vec3 delta{-0.1f, -0.25f, 0.05f};

    REQUIRE(ShiftHookChainBase(mem.Reader(), mem.Writer(), e, delta, &memo));
    CHECK(mem.Get<Vec3>(entry + addr::kEntryAimOrigin)[1] == doctest::Approx(1.25f));
    CHECK(mem.Get<Vec3>(shootable + addr::kShootableEntry + addr::kEntryAimOrigin)[1] == doctest::Approx(1.25f));
    CHECK(mem.Get<Vec3>(shootable + 0x6c0ull)[1] == doctest::Approx(1.0f));  // untouched!

    CHECK_FALSE(ShiftHookChainBase(mem.Reader(), mem.Writer(), e, delta, &memo));
    CHECK(mem.Get<Vec3>(shootable + addr::kShootableEntry + addr::kEntryAimOrigin)[1] == doctest::Approx(1.25f));
}

TEST_CASE("local_haptics_and_audio: P2 sound key classification, priority mixer, audio proxy, and red hook reticle") {
    using namespace CoopLocalHaptics;
    CHECK(ClassifySoundKey("Release1_01") == Event::bow_release);
    CHECK(ClassifySoundKey("ShotStart") == Event::hook_fire);
    CHECK(ClassifySoundKey("HookReflect") == Event::hook_latch);
    CHECK(ClassifySoundKey("Chemical_Explosion_00") == Event::bomb_blast);
    CHECK(ClassifySoundKey("Chemical_Light") == Event::nut_flash);
    CHECK(ClassifySoundKey("Flying_00") == Event::boom_throw);
    CHECK(ClassifySoundKey("Guard_Wood") == Event::shield_guard);

    Mixer mx;
    int sent_cnt = 0;
    std::uint16_t last_lo = 0;
    const auto send = [&](std::uint16_t lo, std::uint16_t, std::uint32_t) {
        ++sent_cnt;
        last_lo = lo;
        return true;
    };
    CHECK(mx.Trigger(Event::bomb_blast, 1000, 1.0f, send));
    CHECK(sent_cnt == 1);
    CHECK(last_lo == 0xE000);
    // Lower priority bow draw during active bomb blast must NOT override it!
    CHECK_FALSE(mx.Trigger(Event::bow_draw, 1050, 1.0f, send));
    CHECK(sent_cnt == 1);
    // After blast expires (1000 + 260 = 1260), bow draw fires cleanly.
    CHECK(mx.Trigger(Event::bow_draw, 1300, 1.0f, send));
    CHECK(sent_cnt == 2);

    // Audio proxy position stays near P1's listener and panned right for P2's split-screen side.
    const auto ppos = CoopLocalAudio::ProxyPosition({0.0f, 1.5f, 0.0f}, {0.0f, 1.5f, -10.0f});
    CHECK(ppos[0] == doctest::Approx(1.8f).epsilon(1e-3));   // right of -Z forward = +X
    CHECK(ppos[2] == doctest::Approx(-2.5f).epsilon(1e-3));  // 2.5 m ahead of listener

    // Hookshot reticle turns bright red (ABGR 0xFF3838FF) with tightened gap when hit_valid is true.
    const CoopLocalAim::Switches asw{};
    const auto white_r = CoopLocalAim::Reticle(CoopLocalAim::Item::hookshot, 500, 500, 0.5f, 1.0f, asw, false);
    const auto red_r = CoopLocalAim::Reticle(CoopLocalAim::Item::hookshot, 500, 500, 0.5f, 1.0f, asw, true);
    REQUIRE(white_r.size() == 8);
    REQUIRE(red_r.size() == 8);
    CHECK(white_r[1].tint == 0xFFFFFFFFu);
    CHECK(red_r[1].tint == 0xFF3838FFu);
    CHECK(red_r[1].y0 > white_r[1].y0);  // tightened top bar gap
}

TEST_CASE("local audio: nested effects, concurrent sounds and seat changes preserve emitter ownership") {
    using CoopLocalAudio::Board;
    constexpr std::uint64_t user = 0x11000000, other = 0x12000000, pos = 0x13000000, proxy = 0x14000000;
    FakeMem mem;
    mem.Put(user + 0x20, pos);
    mem.Put(other + 0x20, pos);
    Board audio;
    audio.UpdateUsers({user, other}, 2);
    audio.ProbeRootOffset(user, pos, mem.Reader());
    audio.SetProxyBuf(proxy);
    audio.UpdatePositions({0, 0, 0}, {0, 0, -1}, {0, 0, 200});
    Board::SwapGuard first{}, second{};
    auto call = [&](int phase, std::uint64_t who, Board::SwapGuard& guard) {
        audio.OnSoundEmit(phase, who, 0, mem.Reader(), mem.Writer(), guard);
    };
    call(0, user, first);
    REQUIRE(mem.Get<std::uint64_t>(user + 0x20) == proxy);
    call(0, 0, first);   // a nested call on the same thread
    call(1, 0, first);
    call(0, other, second);   // another thread must leave the busy proxy alone
    CHECK(mem.Get<std::uint64_t>(other + 0x20) == pos);
    call(1, other, second);
    call(1, user, first);
    CHECK(mem.Get<std::uint64_t>(user + 0x20) == pos);
    call(0, user, first);
    mem.Put(user + 0x20, pos + 16);  // the game replaced its root before the callback returned
    call(1, user, first);
    CHECK(mem.Get<std::uint64_t>(user + 0x20) == pos + 16);
    audio.Clear();
    call(0, user, first);
    CHECK(mem.Get<std::uint64_t>(user + 0x20) == pos + 16);
    call(1, user, first);
}
