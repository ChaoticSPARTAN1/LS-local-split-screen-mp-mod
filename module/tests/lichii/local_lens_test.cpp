// Tests for split screen's Lens of Truth per player (stream rc2hud-24, ledger B049; lichii/hook/coop_local_lens.h).
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop/protocol/codec.hpp"
#include "coop_local_lens.h"

namespace {

using namespace CoopLocalLens;

// ---- A fake guest memory: bytes at addresses ----------------------------------------------------------------------
struct Fake {
    std::map<std::uint64_t, std::uint8_t> bytes;
    template <typename T>
    void Put(std::uint64_t at, T v) {
        std::uint8_t b[sizeof v];
        std::memcpy(b, &v, sizeof v);
        for (std::size_t i = 0; i < sizeof v; ++i) bytes[at + i] = b[i];
    }
    void Text(std::uint64_t at, const std::string& s) {
        for (std::size_t i = 0; i < s.size(); ++i) bytes[at + i] = static_cast<std::uint8_t>(s[i]);
        for (std::size_t i = 0; i < 16; ++i) bytes[at + s.size() + i] = 0;
    }
    template <typename T>
    T Get(std::uint64_t at) const {
        T v{};
        std::uint8_t b[sizeof v];
        for (std::size_t i = 0; i < sizeof v; ++i) b[i] = bytes.at(at + i);
        std::memcpy(&v, b, sizeof v);
        return v;
    }
    ReadFn Reader() const {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            auto* o = static_cast<std::uint8_t*>(out);
            for (std::size_t i = 0; i < n; ++i) {
                const auto it = bytes.find(a + i);
                if (it == bytes.end()) return false;
                o[i] = it->second;
            }
            return true;
        };
    }
};

// A Player at `player` wearing `name` in armor link `link` (or hand slot `slot` when link < 0).
void Wear(Fake& f, std::uint64_t player, const std::string& name, int link, int slot = -1, std::uint32_t state = 4,
          bool good_holder = true) {
    const Offsets o;
    const std::uint64_t parts = player + 0x10000, eu = player + 0x20000, holder = player + 0x30000, piece = player + 0x40000,
                        name_at = player + 0x50000;
    f.Put<std::uint64_t>(player + o.parts, parts);
    f.Put<std::uint64_t>(parts + o.equipment_user, eu);
    for (std::uint32_t i = 0; i < o.armor_count; ++i) f.Put<std::uint32_t>(eu + o.armor + o.stride * i + o.link_id, kEmptyId);
    for (std::uint32_t i = 0; i < o.slot_count; ++i) f.Put<std::uint32_t>(eu + o.slots + o.stride * i + o.link_id, kEmptyId);
    const std::uint64_t link_at = link >= 0 ? eu + o.armor + o.stride * static_cast<std::uint64_t>(link)
                                            : eu + o.slots + o.stride * static_cast<std::uint64_t>(slot);
    f.Put<std::uint32_t>(link_at + o.link_id, 7u);
    f.Put<std::uint64_t>(link_at + o.link_holder, holder);
    f.Put<std::uint32_t>(holder + o.holder_id, good_holder ? 7u : 8u);
    f.Put<std::uint64_t>(holder + o.holder_actor, piece);
    f.Put<std::uint32_t>(piece + o.actor_state, state);
    f.Put<std::uint64_t>(piece + o.actor_name, name_at);
    f.Text(name_at, name);
}

GetEnv Env(std::map<std::string, std::string> m) {
    auto held = std::make_shared<std::map<std::string, std::string>>(std::move(m));
    return [held](const char* n) -> const char* {
        const auto it = held->find(n);
        return it == held->end() ? nullptr : it->second.c_str();
    };
}

// The magic over time: the game takes `rate` MP a second (with fractions kept), sampled every 100 ms; the keeper's
// writes land at once (the game's queue applies them before the next sample).
struct Sim {
    int mp = 200;
    DrainKeeper k;
    std::int64_t t = 0;
    long acc_milli = 0;   // (thousandths of an MP: whole numbers, no rounding drift)
    int writes = 0, taken = 0;
    void Run(int users, int ms, double rate, int every_ms = 100) {
        for (int e = 0; e < ms; e += every_ms) {
            t += every_ms;
            acc_milli += std::lround(rate * every_ms);
            while (acc_milli >= 1000 && mp > 0) mp--, acc_milli -= 1000;
            const DrainKeeper::Out o = k.Step(users, mp, t, kMpPerSecond);
            if (o.write) {
                CHECK(*o.write >= 0);
                CHECK(*o.write < mp);
                taken += mp - *o.write;
                mp = *o.write;
                writes++;
            }
        }
    }
};

}  // namespace

TEST_CASE("lens: the game's names hash to the constants") {
    using coop::protocol::flag_hash;
    CHECK(flag_hash("PlayerStatus.IsActiveGlassTruth") == hash::kActive);
    CHECK(flag_hash("PlayerStatus.MP") == hash::kMP);
    CHECK(flag_hash("PlayerStatus.MPMax") == hash::kMPMax);
    CHECK(flag_hash("IsGet.Armor_GlassTruth") == hash::kOwned);
    CHECK(hash::kMP == CoopLocalHud::hash::kMP);
    CHECK(hash::kMPMax == CoopLocalHud::hash::kMPMax);
}

TEST_CASE("lens: the game's curves, CurveEnable keys and CurveDisable") {
    CHECK(Enable(0.0f) == doctest::Approx(0.0f));
    CHECK(Enable(2.5f) == doctest::Approx(0.4f));
    CHECK(Enable(5.5124998093f) == doctest::Approx(0.75f));
    CHECK(Enable(7.5f) == doctest::Approx(0.9f));
    CHECK(Enable(10.0f) == doctest::Approx(1.0f));
    CHECK(Enable(-3.0f) == doctest::Approx(0.0f));
    CHECK(Enable(42.0f) == doctest::Approx(1.0f));
    CHECK(Enable(std::numeric_limits<float>::quiet_NaN()) == doctest::Approx(0.0f));
    float last = -1.0f;
    for (int i = 0; i <= 100; i++) {   // (rises all the way, never past 0..1)
        const float y = Enable(i * 0.1f);
        CHECK(y >= last - 1e-6f);
        CHECK(y >= 0.0f);
        CHECK(y <= 1.0f);
        last = y;
    }
    CHECK(Disable(0.0f) == doctest::Approx(1.0f));
    CHECK(Disable(5.0f) == doctest::Approx(0.5f));
    CHECK(Disable(10.0f) == doctest::Approx(0.0f));
    CHECK(Disable(11.0f) == doctest::Approx(0.0f));
}

TEST_CASE("lens: switches, defaults and each off") {
    const Switches d = SwitchesFrom(Env({}));
    CHECK(d.on);
    CHECK(d.view);
    CHECK(d.drain);
    CHECK(d.glow);
    CHECK(d.probe);
    CHECK(d.ramp_ms == 400);
    CHECK(d.mp_per_s == 2);
    CHECK(d.glow_rgb == 0xFFFFFFu);
    CHECK(SwitchesFrom(nullptr).on);
    const Switches off = SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS", "0"}}));
    CHECK_FALSE(off.on);
    CHECK_FALSE(off.view);
    CHECK_FALSE(off.drain);
    CHECK_FALSE(off.glow);
    CHECK_FALSE(off.probe);
    CHECK(SwitchText(off).find("off") != std::string::npos);
    CHECK_FALSE(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_VIEW", "0"}})).view);
    CHECK(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_VIEW", "0"}})).drain);
    CHECK_FALSE(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_DRAIN", "off"}})).drain);
    CHECK_FALSE(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_GLOW", "0"}})).glow);
    CHECK_FALSE(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_PROBE", "0"}})).probe);
    CHECK(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_VIEW", "1"}})).view);
    CHECK(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_RAMP_MS", "250"}})).ramp_ms == 250);
    CHECK(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_RAMP_MS", "10"}})).ramp_ms == 400);    // (too short: kept)
    CHECK(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_RAMP_MS", "3x"}})).ramp_ms == 400);
    CHECK(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_MP_PER_S", "4"}})).mp_per_s == 4);
    CHECK(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_MP_PER_S", "0"}})).mp_per_s == 2);
    CHECK(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_GLOW_RGB", "C080FF"}})).glow_rgb == 0xC080FFu);
    CHECK(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_GLOW_RGB", "C08"}})).glow_rgb == 0xFFFFFFu);
    CHECK(SwitchesFrom(Env({{"LICHII_COOP_LOCAL_LENS_GLOW_RGB", "GG0000"}})).glow_rgb == 0xFFFFFFu);
    CHECK(SwitchText(d).find("per half") != std::string::npos);
}

TEST_CASE("lens: a Player's lens piece, child and adult, armor link or hand slot") {
    Fake f;
    Wear(f, 0x1000000, "Armor_Child_GlassTruth", 3);
    const auto p = FindLens(f.Reader(), 0x1000000);
    REQUIRE(p.has_value());
    CHECK(p->name == "Armor_Child_GlassTruth");
    CHECK(p->armor);
    CHECK(p->index == 3);
    CHECK(p->actor == 0x1000000 + 0x40000);
    Fake g;
    Wear(g, 0x2000000, "Armor_Adult_GlassTruth", -1, 5);
    const auto q = FindLens(g.Reader(), 0x2000000);
    REQUIRE(q.has_value());
    CHECK_FALSE(q->armor);
    CHECK(q->index == 5);
    CHECK(IsLens("Armor_Adult_GlassTruth"));
    CHECK_FALSE(IsLens("Armor_GlassTruth"));           // (the base actor, never worn)
    CHECK_FALSE(IsLens("Armor_Child_Mask_Truth"));     // (the Mask of Truth is not the lens)
}

TEST_CASE("lens: no piece when it is another piece, absent, badly linked or unreadable") {
    Fake f;
    Wear(f, 0x1000000, "Armor_Child_Mask_Bunny", 2);
    CHECK_FALSE(FindLens(f.Reader(), 0x1000000).has_value());
    Fake g;
    Wear(g, 0x1000000, "Armor_Child_GlassTruth", 2, -1, 3);   // (not present)
    CHECK_FALSE(FindLens(g.Reader(), 0x1000000).has_value());
    Fake h;
    Wear(h, 0x1000000, "Armor_Child_GlassTruth", 2, -1, 4, false);   // (the holder's id differs)
    CHECK_FALSE(FindLens(h.Reader(), 0x1000000).has_value());
    Fake empty;
    CHECK_FALSE(FindLens(empty.Reader(), 0x1000000).has_value());
    CHECK_FALSE(FindLens(f.Reader(), 0).has_value());
    CHECK_FALSE(FindLens(ReadFn{}, 0x1000000).has_value());
}

TEST_CASE("lens: who has their lens on") {
    CHECK(UsersOf(false, false, false) == Users{});
    CHECK(UsersOf(true, false, true) == Users{true, false, false});
    CHECK(UsersOf(false, true, true) == Users{false, true, false});
    CHECK(UsersOf(true, true, true).Count() == 2);
    const Users unseen = UsersOf(false, false, true);   // (the Bool on, no piece seen: player 1's, said as unseen)
    CHECK(unseen.p1);
    CHECK_FALSE(unseen.p2);
    CHECK(unseen.unseen);
    CHECK(UsersOf(false, true, false).p2);   // (her piece counts even before the Bool is read on)
}

TEST_CASE("lens: a piece worn with the lens off is no sign of use") {
    PieceSense s;
    CHECK(s.Reliable());
    s.Note(true, false, true, 0);       // (worn while on: a use)
    s.Note(true, false, false, 100);    // (just turned off, the piece still there)
    s.Note(true, false, false, 1900);
    CHECK(s.Reliable());
    s.Note(false, false, false, 2000);  // (gone: it came and went with the lens)
    s.Note(false, true, false, 3000);
    s.Note(false, true, false, 4999);
    CHECK(s.Reliable());
    s.Note(false, true, false, 5000);   // (2 s worn with the lens off: maybe always worn)
    CHECK_FALSE(s.Reliable());
    CHECK(s.Latches() == 1);
    s.Note(false, true, false, 9000);   // (still worn: an always-worn piece keeps it off)
    CHECK_FALSE(s.Reliable());
    s.Note(false, false, false, 9100);  // (gone: but only 1 s with no piece clears it)
    s.Note(false, false, false, 10099);
    CHECK_FALSE(s.Reliable());
    s.Note(false, false, false, 10100);
    CHECK(s.Reliable());
    CHECK(s.Cleared() == 1);
    s.Note(false, true, false, 10200);  // (a short gap does not count: the 1 s starts again)
    s.Note(false, false, false, 10300);
    s.Note(false, false, false, 11299);
    CHECK(s.Reliable());
    CHECK(s.Latches() == 1);
}

TEST_CASE("lens: two Players sharing the one Bool, one turns off while the other stays on, then both off: tracking comes back") {
    // L3b: Link and Saria both on, Link turns his off, the game drops its one Bool while her piece stays on for 3 s
    // (or her unequip lags). That latches, but once neither Player wears a piece for 1 s, each lens counts again (L4, L6).
    PieceSense s;
    std::int64_t t = 0;
    for (; t <= 2000; t += 16) s.Note(true, true, true, t);          // (both on)
    CHECK(s.Reliable());
    for (; t <= 5000; t += 16) s.Note(false, true, false, t);        // (his off, the Bool off, her piece still on 3 s)
    CHECK_FALSE(s.Reliable());
    CHECK(UsersOf(s.Reliable() && false, s.Reliable() && true, false) == Users{});   // (meanwhile: the game's, as RC2)
    for (; t <= 5600; t += 16) s.Note(false, false, false, t);       // (both off, not yet 1 s)
    CHECK_FALSE(s.Reliable());
    for (; t <= 6200; t += 16) s.Note(false, false, false, t);
    REQUIRE(s.Reliable());
    // L6 afterwards: her lens on alone, the Bool on: hers counts, his does not
    for (; t <= 7000; t += 16) s.Note(false, true, true, t);
    CHECK(s.Reliable());
    const Users u = UsersOf(s.Reliable() && false, s.Reliable() && true, true);
    CHECK(u.p2);
    CHECK_FALSE(u.p1);
    CHECK_FALSE(u.unseen);
    // and a piece that really is always worn (never goes away) stays latched
    PieceSense always;
    for (std::int64_t m = 0; m <= 60000; m += 16) always.Note(true, false, m >= 30000 && m < 31000, m);
    CHECK_FALSE(always.Reliable());
    CHECK(always.Cleared() == 0);
}

TEST_CASE("lens: each player's own rate rises along CurveEnable and falls along CurveDisable") {
    Ramp r;
    CHECK(r.At(0, 400) == doctest::Approx(0.0f));
    r.Set(false, 0, 400);
    CHECK(r.At(1000, 400) == doctest::Approx(0.0f));
    r.Set(true, 1000, 400);
    CHECK(r.On());
    CHECK(r.At(1000, 400) == doctest::Approx(0.0f));
    CHECK(r.At(1100, 400) == doctest::Approx(Enable(2.5f)));
    CHECK(r.At(1300, 400) == doctest::Approx(Enable(7.5f)));
    CHECK(r.At(1400, 400) == doctest::Approx(1.0f));
    CHECK(r.At(9000, 400) == doctest::Approx(1.0f));
    r.Set(true, 2000, 400);   // (the same state again: nothing restarts)
    CHECK(r.At(2000, 400) == doctest::Approx(1.0f));
    r.Set(false, 3000, 400);
    CHECK(r.At(3200, 400) == doctest::Approx(0.5f));
    // turned on again half way down: no jump, then up from there
    r.Set(true, 3200, 400);
    CHECK(r.At(3200, 400) == doctest::Approx(0.5f));
    CHECK(r.At(3300, 400) == doctest::Approx(0.5f + 0.5f * Enable(2.5f)));
    CHECK(r.At(3600, 400) == doctest::Approx(1.0f));
    CHECK(r.At(3600, 0) == doctest::Approx(1.0f));   // (a 0 ms ramp is treated as 1 ms)
}

TEST_CASE("lens: what a view build shows, never above the game's") {
    CHECK(ShownFor(0.0f, 1.0f) == doctest::Approx(0.0f));     // (player 1 has no lens on, hers is: none in his half)
    CHECK(ShownFor(1.0f, 1.0f) == doctest::Approx(1.0f));
    CHECK(ShownFor(1.0f, 0.4f) == doctest::Approx(0.4f));     // (the game's fade-in: not faster than the game's)
    CHECK(ShownFor(0.3f, 0.8f) == doctest::Approx(0.3f));
    CHECK(ShownFor(std::numeric_limits<float>::quiet_NaN(), 0.8f) == doctest::Approx(0.0f));
    CHECK(ShownFor(0.5f, std::numeric_limits<float>::quiet_NaN()) == doctest::Approx(0.0f));
    CHECK(ShownFor(-1.0f, 0.5f) == doctest::Approx(0.0f));
}

TEST_CASE("lens: the GlassTruth controller is found through the graphics module and checked") {
    Fake f;
    const std::uint64_t main = 0x7100000000ull, module = 0x9000000, ext = 0xA000000, ctrl = 0xB000000;
    f.Put<std::uint64_t>(main + addr::kGfxModule, module);
    f.Put<std::uint64_t>(module + addr::kModuleExt, ext);
    f.Put<std::uint64_t>(ext + addr::kExtLens, ctrl);
    f.Put<float>(ctrl + addr::kRate, 0.25f);
    f.Put<float>(ctrl + addr::kShown, 0.25f);
    f.Put<float>(ctrl + addr::kShownFactor, 1.0f);
    f.Put<std::uint64_t>(ctrl + addr::kParam, 0xC000000ull);
    CHECK(FindController(f.Reader(), main) == ctrl);
    CHECK(FindController(f.Reader(), 0) == 0);
    f.Put<float>(ctrl + addr::kShown, 7.0f);   // (not a rate: not the controller)
    CHECK(FindController(f.Reader(), main) == 0);
    f.Put<float>(ctrl + addr::kShown, std::numeric_limits<float>::quiet_NaN());
    CHECK(FindController(f.Reader(), main) == 0);
    f.Put<float>(ctrl + addr::kShown, 0.0f);
    f.Put<std::uint64_t>(ctrl + addr::kParam, 0ull);
    CHECK(FindController(f.Reader(), main) == 0);
    f.Put<std::uint64_t>(ctrl + addr::kParam, 0xC000000ull);
    f.Put<std::uint64_t>(ext + addr::kExtLens, 0ull);
    CHECK(FindController(f.Reader(), main) == 0);
    f.Put<std::uint64_t>(ext + addr::kExtLens, ctrl);
    f.Put<float>(ctrl + addr::kRate, 9.0f);    // (the rate out of range too: not the controller)
    CHECK(FindController(f.Reader(), main) == 0);
    f.Put<float>(ctrl + addr::kRate, 0.5f);
    const auto now = ReadController(f.Reader(), main);
    REQUIRE(now.has_value());
    CHECK(now->at == ctrl);
    CHECK(now->rate == doctest::Approx(0.5f));
    CHECK(now->shown == doctest::Approx(0.0f));
    CHECK_FALSE(ReadController(ReadFn{}, main).has_value());
    CHECK(ControllerLooksRight(0.0f, 0.0f, 1));
    CHECK(ControllerLooksRight(1.0f, 1.0f, 1));
    CHECK_FALSE(ControllerLooksRight(-0.5f, 1.0f, 1));
    CHECK(addr::kShown == addr::kRate + 4);          // (the copy sits right after the rate, as main+0x47b3e8 stores it)
    CHECK(addr::kShownFactor == addr::kFactor + 4);
}

namespace {
// The GlassTruth controller chain in a fake memory: main -> module -> ext -> ctrl, with its numbers.
struct Chain {
    Fake f;
    std::uint64_t main = 0x7100000000ull;
    void Point(std::uint64_t module, std::uint64_t ext, std::uint64_t ctrl, float rate, float shown, float factor = 1.0f) {
        f.Put<std::uint64_t>(main + addr::kGfxModule, module);
        f.Put<std::uint64_t>(module + addr::kModuleExt, ext);
        f.Put<std::uint64_t>(ext + addr::kExtLens, ctrl);
        f.Put<float>(ctrl + addr::kRate, rate);
        f.Put<float>(ctrl + addr::kShown, shown);
        f.Put<float>(ctrl + addr::kShownFactor, factor);
        f.Put<std::uint64_t>(ctrl + addr::kParam, 0xC000000ull);
    }
    void Forget(std::uint64_t from, std::uint64_t n) {   // (freed: that memory reads nothing)
        for (std::uint64_t a = from; a < from + n; ++a) f.bytes.erase(a);
    }
};
}  // namespace

TEST_CASE("lens view build: written only where the chain still ends, and only when the numbers look right") {
    Chain c;
    const std::uint64_t ctrl = 0xB000000;
    c.Point(0x9000000, 0xA000000, ctrl, 1.0f, 1.0f);
    const std::uint64_t found = FindController(c.f.Reader(), c.main);   // (the calc step's walk)
    REQUIRE(found == ctrl);
    // the same chain at the build: his own rate 0 while hers is on: +24 set to 0
    BuildPlan p = PlanBuild(c.f.Reader(), c.main, found, 0.0f);
    CHECK(p.skip == BuildPlan::Skip::none);
    CHECK(p.at == ctrl);
    REQUIRE(p.write.has_value());
    CHECK(*p.write == doctest::Approx(0.0f));
    CHECK(PlanBuild(c.f.Reader(), c.main, found, 1.0f).write == std::nullopt);   // (shows it already: nothing written)
    // a scene change between the calc step and the build: the module made again, the controller elsewhere
    c.Point(0x9100000, 0xA100000, 0xB100000, 1.0f, 1.0f);
    p = PlanBuild(c.f.Reader(), c.main, found, 0.0f);
    CHECK(p.skip == BuildPlan::Skip::moved);
    CHECK_FALSE(p.write.has_value());
    // the old controller's memory reused for something else, the chain pointing at it again but its numbers garbage
    c.Point(0x9000000, 0xA000000, ctrl, 3.0e7f, -42.0f);
    p = PlanBuild(c.f.Reader(), c.main, found, 0.0f);
    CHECK(p.skip == BuildPlan::Skip::unreadable);
    CHECK_FALSE(p.write.has_value());
    c.Point(0x9000000, 0xA000000, ctrl, 0.5f, std::numeric_limits<float>::quiet_NaN());
    CHECK(PlanBuild(c.f.Reader(), c.main, found, 0.0f).skip == BuildPlan::Skip::unreadable);
    c.Point(0x9000000, 0xA000000, ctrl, 0.5f, 0.5f, 99.0f);   // (the factor garbage)
    CHECK(PlanBuild(c.f.Reader(), c.main, found, 0.0f).skip == BuildPlan::Skip::unreadable);
    // freed (title, reset): the module pointer 0, or the extension gone
    c.Point(0x9000000, 0xA000000, ctrl, 1.0f, 1.0f);
    c.f.Put<std::uint64_t>(c.main + addr::kGfxModule, 0ull);
    CHECK(PlanBuild(c.f.Reader(), c.main, found, 0.0f).skip == BuildPlan::Skip::unreadable);
    c.f.Put<std::uint64_t>(c.main + addr::kGfxModule, 0x9000000ull);
    c.Forget(0xA000000, 0x1000);
    CHECK(PlanBuild(c.f.Reader(), c.main, found, 0.0f).skip == BuildPlan::Skip::unreadable);
    // nothing found this calc frame, or no main: nothing read at all
    CHECK(PlanBuild(c.f.Reader(), c.main, 0, 0.0f).skip == BuildPlan::Skip::no_controller);
    CHECK(PlanBuild(c.f.Reader(), 0, ctrl, 0.0f).skip == BuildPlan::Skip::unreadable);
    // back as it was: written again
    c.Point(0x9000000, 0xA000000, ctrl, 1.0f, 1.0f);
    CHECK(PlanBuild(c.f.Reader(), c.main, found, 0.25f).write == std::optional<float>(0.25f));
}

TEST_CASE("lens view build: a stale shown value never turns the writes on") {
    // The calc step only counts a controller it walked to this frame and that looks right (ReadController): garbage at
    // an old address is never read as "the lens is fading".
    Chain c;
    c.Point(0x9000000, 0xA000000, 0xB000000, 0.0f, 0.0f);
    c.f.Put<float>(0xB000000 + addr::kShown, 1.0e9f);   // (garbage where the rate was)
    CHECK_FALSE(ReadController(c.f.Reader(), c.main).has_value());
    c.f.Put<float>(0xB000000 + addr::kShown, -3.0f);
    CHECK_FALSE(ReadController(c.f.Reader(), c.main).has_value());
    c.f.Put<float>(0xB000000 + addr::kShown, 0.6f);
    REQUIRE(ReadController(c.f.Reader(), c.main).has_value());
    CHECK(ReadController(c.f.Reader(), c.main)->shown == doctest::Approx(0.6f));
}

TEST_CASE("lens drain: one lens never takes anything and learns the game's drain") {
    Sim s;
    s.Run(1, 3000, 2.0);
    CHECK(s.writes == 0);
    CHECK(s.mp == 194);
    CHECK(s.k.SingleRate() == doctest::Approx(2.0f).epsilon(0.3));
    CHECK(s.k.Mode() == DrainMode::idle);
    Sim none;
    none.Run(0, 2000, 0.0);
    CHECK(none.writes == 0);
    CHECK(none.mp == 200);
}

TEST_CASE("lens drain: both lenses and the game draining once: the second lens's share is taken too") {
    Sim s;
    s.Run(1, 2000, 2.0);   // (learns 2 MP a second)
    const int before = s.mp;
    s.Run(2, 3000, 2.0);
    CHECK(s.k.Mode() == DrainMode::once);
    CHECK(s.writes > 0);
    const int drop = before - s.mp;
    CHECK(drop >= 11);   // (the game's 6 and the second lens's 6, within one MP)
    CHECK(drop <= 13);
    CHECK(s.taken >= 5);
    CHECK(s.taken <= 7);
    // back to one lens: nothing more is taken
    const int writes = s.writes;
    s.Run(1, 2000, 2.0);
    CHECK(s.writes == writes);
    CHECK(s.k.Mode() == DrainMode::idle);
}

TEST_CASE("lens drain: unlearnt, the parameter's 2 MP a second is the one-lens drain") {
    Sim s;
    s.Run(2, 2500, 2.0);   // (judged over 2 s)
    CHECK(s.k.Mode() == DrainMode::once);
    CHECK(s.writes > 0);
}

TEST_CASE("lens drain: a game that drains for each lens already: nothing is taken") {
    Sim s;
    s.Run(1, 2000, 2.0);
    s.Run(2, 3000, 4.0);
    CHECK(s.k.Mode() == DrainMode::per_player);
    CHECK(s.writes == 0);
    CHECK(std::string(DrainText(DrainMode::per_player)).find("nothing taken") != std::string::npos);
}

TEST_CASE("lens drain: a spell's big drop is never doubled, a refill is never taken, empty stays at 0") {
    Sim s;
    s.Run(2, 2500, 2.0);   // (judged: once)
    REQUIRE(s.k.Mode() == DrainMode::once);
    const int taken = s.taken;
    s.mp -= 12;            // (Din's Fire, say)
    s.Run(2, 100, 0.0);
    CHECK(s.taken == taken);
    s.mp -= 2;             // (a magic arrow's 2 MP in one frame: not a lens's drop either)
    s.Run(2, 100, 0.0);
    CHECK(s.taken == taken);
    s.mp -= 3;
    s.Run(2, 100, 0.0);
    CHECK(s.taken == taken);
    s.mp += 48;            // (a magic jar)
    s.Run(2, 100, 0.0);
    CHECK(s.taken == taken);
    Sim low;
    low.mp = 3;
    low.Run(2, 5000, 2.0);
    CHECK(low.mp == 0);
    CHECK(low.mp >= 0);
}

TEST_CASE("lens drain: an unread magic resets, a write not yet applied is waited for") {
    DrainKeeper k;
    CHECK_FALSE(k.Step(2, std::nullopt, 0, 2).write);
    CHECK(k.Mode() == DrainMode::idle);
    // judge 1 s at 2 MP a second, then the write
    int mp = 100;
    std::optional<int> w;
    for (int t = 100; t <= 2100 && !w; t += 100) {
        if (t % 500 == 0) mp--;
        w = k.Step(2, mp, t, 2).write;
    }
    REQUIRE(w.has_value());
    CHECK(*w < mp);
    // the game still shows the old value for a while: nothing new taken, nothing counted
    CHECK_FALSE(k.Step(2, mp, 2200, 2).write);
    CHECK_FALSE(k.Step(2, mp, 2300, 2).write);
    // applied: counting goes on from the written value
    CHECK_FALSE(k.Step(2, *w, 2400, 2).write);
    CHECK(k.Mode() == DrainMode::once);
    CHECK(k.Step(2, std::nullopt, 2500, 2).mode_changed);
    CHECK(k.Mode() == DrainMode::idle);
}

namespace {
// The magic at real calc-frame pacing (16 or 33 ms a frame, whole-MP drops, a write applied one frame later), as the
// 19:20 review sampled it.
struct FrameSim {
    int mp = 240;
    DrainKeeper k;
    std::int64_t t = 0;
    long acc = 0;
    std::optional<int> queued;
    int writes = 0;
    void Run(int users, int ms, double rate, int frame_ms) {
        for (int e = 0; e < ms; e += frame_ms) {
            t += frame_ms;
            if (queued) mp = *queued, queued.reset();
            acc += std::lround(rate * frame_ms);
            while (acc >= 1000 && mp > 0) mp--, acc -= 1000;
            const DrainKeeper::Out o = k.Step(users, mp, t, kMpPerSecond);
            if (o.write) queued = *o.write, writes++;
        }
    }
};
}  // namespace

TEST_CASE("lens drain: judged right at 60 and 30 fps whatever the phase of the game's drops") {
    int wrong_once = 0, wrong_unlearnt = 0, wrong_per = 0, total = 0;
    for (int phase = 0; phase < 1000; phase += 10)
        for (int fm : {16, 33}) {
            total++;
            FrameSim a;   // (learnt with one lens, then both, the game draining once)
            a.acc = phase;
            a.Run(1, 4000, 2.0, fm);
            a.Run(2, 3000, 2.0, fm);
            if (a.k.Mode() != DrainMode::once) wrong_once++;
            FrameSim b;   // (both at once, nothing learnt)
            b.acc = phase;
            b.Run(2, 3000, 2.0, fm);
            if (b.k.Mode() != DrainMode::once) wrong_unlearnt++;
            FrameSim c;   // (the game draining for each lens already)
            c.acc = phase;
            c.Run(1, 4000, 2.0, fm);
            c.Run(2, 3000, 4.0, fm);
            if (c.k.Mode() != DrainMode::per_player || c.writes != 0) wrong_per++;
        }
    CHECK(total == 200);
    CHECK(wrong_once == 0);
    CHECK(wrong_unlearnt == 0);
    CHECK(wrong_per == 0);
    for (int fm : {16, 33}) {   // (5 s with both on and the game draining once: about 2 x 2 x 5 MP)
        FrameSim s;
        s.Run(1, 4000, 2.0, fm);
        const int before = s.mp;
        s.Run(2, 5000, 2.0, fm);
        CHECK(before - s.mp >= 18);
        CHECK(before - s.mp <= 22);
    }
}

TEST_CASE("lens glow: player 2's bar fill drawn again, pulsing, only while her lens is on") {
    CoopLocalHud::Layout l;
    l.pieces.push_back({CoopLocalHud::Art::MpBase, {}, {10, 20, 100, 7}, CoopLocalHud::kMpBaseTint});
    l.pieces.push_back({CoopLocalHud::Art::MpFill, {}, {10, 20, 10, 7}});
    l.pieces.push_back({CoopLocalHud::Art::MpFill, {}, {20, 20, 10, 7}});
    l.pieces.push_back({CoopLocalHud::Art::Heart4, {}, {0, 0, 10, 10}});
    CHECK(GlowPieces(l, 0.0f, 300).empty());
    CHECK(GlowPieces(l, std::numeric_limits<float>::quiet_NaN(), 300).empty());
    const std::vector<CoopLocalHud::Piece> on = GlowPieces(l, 1.0f, 300, 0xFFFFFFu);   // (a quarter period: the pulse's top)
    REQUIRE(on.size() == 2);
    CHECK(on[0].art == CoopLocalHud::Art::MpFill);
    CHECK(on[0].at == l.pieces[1].at);
    CHECK(on[1].at == l.pieces[2].at);
    CHECK((on[0].tint >> 24) == 200u);
    CHECK((on[0].tint & 0xFFFFFFu) == 0xFFFFFFu);
    CHECK(l.pieces.size() == 4);   // (her layout itself is left as it is)
    // the pulse's bottom (three quarters): dimmer but on
    const std::uint32_t low = GlowTint(1.0f, 900, 0xFFFFFFu);
    CHECK((low >> 24) == 20u);
    // half strength halves it; the colour goes in ImGui's order (red lowest)
    CHECK((GlowTint(0.5f, 300, 0xFFFFFFu) >> 24) == 100u);
    CHECK((GlowTint(1.0f, 300, 0xC08010u) & 0xFFFFFFu) == 0x1080C0u);
    CHECK(GlowTint(0.0f, 300, 0xFFFFFFu) == 0u);
    CHECK(GlowTint(1.0f, -900, 0xFFFFFFu) == GlowTint(1.0f, 300, 0xFFFFFFu));   // (any clock, the same pulse)
}

TEST_CASE("lens board: what the threads share") {
    Board b;
    CHECK_FALSE(b.Busy());
    CHECK(b.Own(0) == doctest::Approx(0.0f));
    b.Set(0.25f, 0.75f, 0x1234, true, 0x7100000000ull);
    CHECK(b.MainBase() == 0x7100000000ull);
    CHECK(b.Own(0) == doctest::Approx(0.25f));
    CHECK(b.Own(1) == doctest::Approx(0.75f));
    CHECK(b.Own(2) == doctest::Approx(0.0f));
    CHECK(b.Own(-1) == doctest::Approx(0.0f));
    CHECK(b.Controller() == 0x1234u);
    CHECK(b.Busy());
    b.SetGlow(0.5f);
    CHECK(b.GlowNow() == doctest::Approx(0.5f));
    b.Clear();
    CHECK_FALSE(b.Busy());
    CHECK(b.Controller() == 0u);
    CHECK(b.MainBase() == 0u);
    CHECK(b.Own(1) == doctest::Approx(0.0f));
}

TEST_CASE("lens timing note: full once, said once") {
    Timing t;
    int said = 0;
    for (int i = 0; i < Timing::kMost + 5; i++)
        if (t.Note(i % 3 == 0 ? 'c' : (i % 3 == 1 ? '1' : '2'), 0.5f, 0.25f)) said++;
    CHECK(said == 1);
    CHECK(t.Full());
    CHECK(t.Text().rfind("c 0.500/0.250, 1 0.500/0.250", 0) == 0);
}
