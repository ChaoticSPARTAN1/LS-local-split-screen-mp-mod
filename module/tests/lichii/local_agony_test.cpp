// Tests for split screen's Stone of Agony indicator, each half for its own player (stream rc2hud-4,
// lichii/hook/coop_local_agony.h). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop/protocol/codec.hpp"
#include "coop_local_agony.h"

namespace {

using namespace CoopLocalAgony;
using CoopLocalHud::Box;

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
        for (std::size_t i = 0; i < 16; ++i) bytes[at + s.size() + i] = 0;   // (what follows a name is readable)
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

constexpr std::uint64_t kPlayer = 0x10000, kParts = 0x20000, kEu = 0x30000;
// A Player whose EquipmentUser has every slot and link empty.
Fake Player() {
    Fake f;
    const Offsets o;
    f.Put<std::uint64_t>(kPlayer + o.parts, kParts);
    f.Put<std::uint64_t>(kParts + o.equipment_user, kEu);
    for (std::uint32_t i = 0; i < o.slot_count; ++i) f.Put<std::uint32_t>(kEu + o.slots + o.stride * i + o.link_id, kEmptyId);
    for (std::uint32_t i = 0; i < o.armor_count; ++i) f.Put<std::uint32_t>(kEu + o.armor + o.stride * i + o.link_id, kEmptyId);
    return f;
}
// A piece `name` (actor at `actor`, its holder at actor + 0x1000) in armor link (or hand slot) `index`.
void Wear(Fake& f, std::uint64_t actor, const std::string& name, std::uint32_t index, bool armor = true,
          std::uint32_t state = 4, std::uint32_t holder_id = 7) {
    const Offsets o;
    const std::uint64_t link = kEu + (armor ? o.armor : o.slots) + o.stride * index;
    const std::uint64_t holder = actor + 0x1000;
    f.Put<std::uint32_t>(link + o.link_id, 7);
    f.Put<std::uint64_t>(link + o.link_holder, holder);
    f.Put<std::uint32_t>(holder + o.holder_id, holder_id);
    f.Put<std::uint64_t>(holder + o.holder_actor, actor);
    f.Put<std::uint32_t>(actor + o.actor_state, state);
    f.Put<std::uint64_t>(actor + o.actor_name, actor + 0x800);
    f.Text(actor + 0x800, name);
}

// ---- Switches and the game's values -------------------------------------------------------------------------------

TEST_CASE("agony: switches") {
    CHECK(ModeFrom(nullptr) == Mode::both);
    CHECK(ModeFrom("1") == Mode::both);
    CHECK(ModeFrom("0") == Mode::off);
    CHECK(ModeFrom("p2") == Mode::p2);
    CHECK(AtFrom(nullptr) == At::photo);
    CHECK(AtFrom("row") == At::row);
    CHECK(AtFrom("x") == At::photo);
}

TEST_CASE("agony: the game's names hash to the values used") {
    using coop::protocol::flag_hash;
    CHECK(flag_hash("IsGet.Item_AgonyStone") == hash::kIsGet);
    CHECK(flag_hash("AgonyStoneResponse") == hash::kResponse);
    CHECK(flag_hash("None") == hash::kNone);
    CHECK(flag_hash("Weak") == hash::kWeak);
    CHECK(flag_hash("Strong") == hash::kStrong);
    CHECK(flag_hash("AgonyStone_ForceReact") == hash::kForceReact);
}

TEST_CASE("agony: responses, their hashes and the piece's AS commands") {
    for (const Response r : {Response::none, Response::weak, Response::strong}) CHECK(FromHash(HashOf(r)) == r);
    CHECK_FALSE(FromHash(0x12345678u));
    CHECK(FromCommand("OnNear") == Response::strong);
    CHECK(FromCommand("OnFar") == Response::weak);
    CHECK(FromCommand("Off") == Response::none);
    CHECK(FromCommand("OffFade") == Response::none);
    CHECK(FromCommand("") == Response::none);
    CHECK_FALSE(FromCommand("Wait"));
    // What was read of the AS command: nothing read is unknown, never none (review B1).
    CHECK_FALSE(ResponseOf(std::nullopt));
    CHECK(ResponseOf(std::string("OnNear")) == Response::strong);
    CHECK(ResponseOf(std::string("OnFar")) == Response::weak);
    CHECK(ResponseOf(std::string("Off")) == Response::none);
    CHECK_FALSE(ResponseOf(std::string("Wait")));
    CHECK(IsStone("Armor_Child_AgonyStone"));
    CHECK(IsStone("Armor_Adult_AgonyStone"));
    CHECK_FALSE(IsStone("Item_AgonyStone"));
    CHECK_FALSE(IsStone("Armor_Child_Gauntlet_Goron"));
}

// ---- Finding a Player's stone -------------------------------------------------------------------------------------

TEST_CASE("agony: a Player's stone piece is found in any armor link or hand slot") {
    Fake f = Player();
    CHECK_FALSE(FindStone(f.Reader(), kPlayer));
    Wear(f, 0x50000, "Item_Ocarina_Time", 8);
    Wear(f, 0x60000, "Armor_Child_Gauntlet_Goron", 9);
    CHECK_FALSE(FindStone(f.Reader(), kPlayer));
    Wear(f, 0x70000, "Armor_Child_AgonyStone", 11);
    auto p = FindStone(f.Reader(), kPlayer);
    REQUIRE(p);
    CHECK(p->actor == 0x70000);
    CHECK(p->name == "Armor_Child_AgonyStone");
    CHECK(p->armor);
    CHECK(p->index == 11);
    Fake g = Player();
    Wear(g, 0x80000, "Armor_Adult_AgonyStone", 6, false);
    p = FindStone(g.Reader(), kPlayer);
    REQUIRE(p);
    CHECK_FALSE(p->armor);
    CHECK(p->index == 6);
}

TEST_CASE("agony: a gone piece, a stale link or unreadable parts are no stone") {
    Fake gone = Player();
    Wear(gone, 0x70000, "Armor_Child_AgonyStone", 3, true, 8);
    CHECK_FALSE(FindStone(gone.Reader(), kPlayer));
    Fake stale = Player();
    Wear(stale, 0x70000, "Armor_Child_AgonyStone", 3, true, 4, 99);
    CHECK_FALSE(FindStone(stale.Reader(), kPlayer));
    Fake none;
    CHECK_FALSE(FindStone(none.Reader(), kPlayer));
    CHECK_FALSE(FindStone(Player().Reader(), 0));
    CHECK_FALSE(FindStone(ReadFn{}, kPlayer));
    Fake self = Player();   // (a link back to the Player itself)
    Wear(self, kPlayer, "Armor_Child_AgonyStone", 2);
    CHECK_FALSE(FindStone(self.Reader(), kPlayer));
}

TEST_CASE("agony: actor names are read in pieces and must be printable") {
    Fake f;
    f.Text(0x9009, "Armor_Adult_AgonyStone");   // (crosses a 16-byte line)
    CHECK(NameAt(f.Reader(), 0x9009) == std::optional<std::string>("Armor_Adult_AgonyStone"));
    f.Text(0xA000, "");
    CHECK_FALSE(NameAt(f.Reader(), 0xA000));
    f.Text(0xB000, std::string(60, 'x'));
    CHECK_FALSE(NameAt(f.Reader(), 0xB000));
    f.Text(0xC000, "bad\x01name");
    CHECK_FALSE(NameAt(f.Reader(), 0xC000));
}

// ---- Player 1's half ----------------------------------------------------------------------------------------------

TEST_CASE("agony: player 1's value is put back only after her stone's change settles") {
    P1Keeper k;
    // The same: nothing.
    CHECK_FALSE(k.Step(Mode::both, true, Response::none, hash::kNone, 0));
    // Her stone set Strong; his is none: not at once, then once it has lasted kSettleMs.
    CHECK_FALSE(k.Step(Mode::both, true, Response::none, hash::kStrong, 100));
    CHECK_FALSE(k.Step(Mode::both, true, Response::none, hash::kStrong, 100 + P1Keeper::kSettleMs - 1));
    const auto w = k.Step(Mode::both, true, Response::none, hash::kStrong, 100 + P1Keeper::kSettleMs);
    REQUIRE(w);
    CHECK(*w == hash::kNone);
    // Not again before kRetryMs (the queue applies it on the game's next update).
    CHECK_FALSE(k.Step(Mode::both, true, Response::none, hash::kStrong, 100 + P1Keeper::kSettleMs + 50));
    CHECK(k.Step(Mode::both, true, Response::none, hash::kStrong, 100 + P1Keeper::kSettleMs + P1Keeper::kRetryMs));
    CHECK(k.Writes() == 2);
}

TEST_CASE("agony: his own change is never undone (his piece's AS command comes a frame later)") {
    P1Keeper k;
    // He walks near: the game's value is his new Weak while his piece still plays Off for two frames.
    CHECK_FALSE(k.Step(Mode::both, true, Response::none, hash::kWeak, 0));
    CHECK_FALSE(k.Step(Mode::both, true, Response::none, hash::kWeak, 33));
    CHECK_FALSE(k.Step(Mode::both, true, Response::weak, hash::kWeak, 66));
    CHECK_FALSE(k.Step(Mode::both, true, Response::weak, hash::kWeak, 1000));
    CHECK(k.Writes() == 0);
}

TEST_CASE("agony: nothing is written in the p2 mode, without the stone, or with anything unknown") {
    P1Keeper k;
    for (std::int64_t t = 0; t < 2000; t += 33) {
        CHECK_FALSE(k.Step(Mode::p2, true, Response::none, hash::kStrong, t));
        CHECK_FALSE(k.Step(Mode::off, true, Response::none, hash::kStrong, t));
        CHECK_FALSE(k.Step(Mode::both, false, Response::none, hash::kStrong, t));
        CHECK_FALSE(k.Step(Mode::both, true, std::nullopt, hash::kStrong, t));
        CHECK_FALSE(k.Step(Mode::both, true, Response::none, std::nullopt, t));
        CHECK_FALSE(k.Step(Mode::both, true, Response::none, 0x12345678u, t));
    }
}

TEST_CASE("agony: his piece's AS not readable writes nothing, so his own Weak or Strong stays (review B1)") {
    P1Keeper k;
    // His stone set Weak (then Strong); his piece's AS read fails every frame for 3 s: no write, ever.
    for (std::int64_t t = 0; t < 3000; t += 16) {
        CHECK_FALSE(k.Step(Mode::both, true, ResponseOf(std::nullopt), t < 1500 ? hash::kWeak : hash::kStrong, t));
    }
    CHECK(k.Writes() == 0);
    // Once it reads again, his state counts as before: the same value, nothing.
    CHECK_FALSE(k.Step(Mode::both, true, ResponseOf(std::string("OnNear")), hash::kStrong, 3016));
    CHECK_FALSE(k.Step(Mode::both, true, ResponseOf(std::string("OnNear")), hash::kStrong, 3016 + 2 * P1Keeper::kRetryMs));
    CHECK(k.Writes() == 0);
}

// ---- Player 2's indicator ------------------------------------------------------------------------------------------

TEST_CASE("agony: her indicator shows only with the stone, her own response and her HUD up") {
    State s;
    s.p2 = Response::weak;
    CHECK(Target(s) == Response::none);   // (not had)
    s.owned = true;
    CHECK(Target(s) == Response::weak);
    s.p2 = Response::strong;
    CHECK(Target(s) == Response::strong);
    s.b = CoopLocalHud::BLook::hidden;
    CHECK(Target(s) == Response::none);   // (her event: the game's HUD is away)
    s.b = CoopLocalHud::BLook::dim;
    CHECK(Target(s) == Response::strong);
    s.p2.reset();
    CHECK(Target(s) == Response::none);   // (no piece of hers: never player 1's)
}

TEST_CASE("agony: it appears, pulses weak or strong, and fades") {
    Anim a;
    CHECK_FALSE(a.Step(Response::none, 0).Visible());
    Look l = a.Step(Response::weak, 1000);   // (its first frame: still clear, at its biggest)
    CHECK(l.alpha == doctest::Approx(0.0f));
    CHECK(l.scale == doctest::Approx(kInScale));
    l = a.Step(Response::weak, 1000 + kInMs / 2);
    CHECK(l.Visible());
    CHECK(l.alpha == doctest::Approx(0.5f));
    CHECK(l.scale < kInScale);
    CHECK(l.scale > 1.0f);
    l = a.Step(Response::weak, 1000 + kInMs);
    CHECK(l.alpha == doctest::Approx(1.0f));
    CHECK(l.scale == doctest::Approx(1.0f));
    CHECK(l.loop == Response::weak);
    // The weak pulse: its glow comes back each kWeakMs; low at its start, high halfway.
    const float g0 = a.Step(Response::weak, 1000 + kWeakMs).glow;
    const float gh = a.Step(Response::weak, 1000 + kWeakMs + kWeakMs / 2).glow;
    CHECK(g0 == doctest::Approx(kWeakGlow[0]));
    CHECK(gh == doctest::Approx(kWeakGlow[1]));
    // Strong: a faster pulse, from its own start.
    l = a.Step(Response::strong, 5000);
    CHECK(l.loop == Response::strong);
    CHECK(l.glow == doctest::Approx(kStrongGlow[0]));
    CHECK(a.Step(Response::strong, 5000 + kStrongMs / 2).glow == doctest::Approx(kStrongGlow[1]));
    CHECK(a.Step(Response::strong, 5000 + kStrongMs / 2).ring_scale > 1.0f);
    // Gone: a fade out, then nothing.
    l = a.Step(Response::none, 7000);
    CHECK(l.alpha == doctest::Approx(1.0f));
    CHECK(a.Step(Response::none, 7000 + kOutMs / 2).alpha == doctest::Approx(0.5f));
    CHECK_FALSE(a.Step(Response::none, 7000 + kOutMs).Visible());
    // Back during a fade: from where it was.
    a.Step(Response::weak, 9000);
    a.Step(Response::weak, 9000 + kInMs);
    a.Step(Response::none, 10000);
    l = a.Step(Response::strong, 10000 + kOutMs / 2);
    CHECK(l.alpha == doctest::Approx(0.5f));
    CHECK(a.Step(Response::strong, 10000 + kOutMs / 2 + kInMs).alpha == doctest::Approx(1.0f));
}

TEST_CASE("agony: where it goes, as in ChaoticSPARTAN1's photo 2, in her HUD box") {
    State s;
    s.owned = true, s.p2 = Response::weak, s.max_life = 28, s.mp_max = 48;   // (7 hearts and magic, as the photo)
    Look l;
    l.alpha = 1.0f;
    const Box hud{960, 0, 960, 540};   // (her half of 1920 x 1080 side by side: 0.75 a grid unit)
    const auto pics = Place(hud, s, l);
    REQUIRE(pics.size() == 2);   // (no glow and no outline pulse in this look: the hexagon and the icon)
    CHECK(pics[0].file == "agony-base.png");
    CHECK(pics[1].file == "icons/Item_AgonyStone.png");
    const float u = 540.0f / 720.0f;
    CHECK(pics[0].at.x + pics[0].at.w / 2 == doctest::Approx(960 + kX * u));
    CHECK(pics[0].at.y + pics[0].at.h / 2 == doctest::Approx((kY + CoopLocalHud::kMpGap + CoopLocalHud::kMpH) * u));
    CHECK(pics[0].at.w == doctest::Approx(kBasePx * u));
    CHECK(pics[0].tint == 0xE0000000u);   // (the hexagon dark)
    CHECK(pics[1].tint == 0xFFFFFFFFu);
    CHECK(CentreY(28, 48) == doctest::Approx(268.8f).epsilon(0.01));   // (the photo's 229 px: 51 + 199 x 1.0947)
    // No magic: up by the bar's room; a second row of hearts: down a row.
    CHECK(CentreY(28, 0) == doctest::Approx(kY));
    CHECK(CentreY(48, 0) == doctest::Approx(kY + CoopLocalHud::kHeartStep));
    CHECK(CentreY(-1, -1) == doctest::Approx(kY));
}

TEST_CASE("agony: the pulse's pictures, back to front, and the row anchor") {
    State s;
    s.owned = true, s.p2 = Response::strong;
    Look l;
    l.alpha = 1.0f, l.glow = 0.5f, l.ring_alpha = 0.4f, l.ring_scale = 1.3f;
    const Box hud{0, 0, 1280, 720};
    auto pics = Place(hud, s, l);
    REQUIRE(pics.size() == 5);
    CHECK(pics[0].file == "agony-halo.png");
    CHECK(pics[1].file == "agony-base.png");
    CHECK(pics[2].file == "agony-outline.png");
    CHECK(pics[2].at.w == doctest::Approx(kBasePx * 1.3f));
    CHECK(pics[3].file == "icons/Item_AgonyStone.png");
    CHECK(pics[4].file == "agony-glow.png");
    CHECK((pics[4].tint >> 24) == 128u);
    pics = Place(hud, s, l, At::row);
    CoopLocalDpadRow::State r;
    CHECK(pics[1].at.x + pics[1].at.w / 2 == doctest::Approx(CoopLocalDpadRow::kCrossX));
    CHECK(pics[1].at.y + pics[1].at.h / 2 == doctest::Approx(CoopLocalDpadRow::RowY(r) + kBelowRow));
    // Nothing when not visible or no box.
    CHECK(Place(hud, s, Look{}).empty());
    CHECK(Place(Box{}, s, l).empty());
}

TEST_CASE("agony: the board goes stale") {
    Board b;
    const auto t0 = Board::Clock::now();
    CHECK_FALSE(b.Get(t0));
    b.Set({true, Response::weak}, t0);
    REQUIRE(b.Get(t0));
    CHECK(b.Get(t0)->p2 == Response::weak);
    CHECK_FALSE(b.Get(t0 + std::chrono::milliseconds(Board::kStaleMs + 1)));
    b.Clear();
    CHECK_FALSE(b.Get(t0));
}

}  // namespace
