// Tests for the kid's boomerang in Saria's hand and her boomerang aim (lichii/hook/coop_local_boomerang.h, stream
// rc2r1-boomerang, ledger B095 + B096): the switches, the show step, the carry cases, the hold's tally and line, the
// board the aim side reads, and the RC2.1 failure replayed through the aim and draw-gate logic. Credit: ChaoticSPARTAN1.
#include <cstdint>
#include <map>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_aim.h"
#include "coop_local_boomerang.h"
#include "coop_local_hook_draw.h"

namespace {

namespace bm = CoopLocalBoomerang;

bm::Switches Env(const std::map<std::string, std::string>& env) {
    return bm::Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

}  // namespace

TEST_CASE("boomerang switches: all on by default, each off on its own, BOOM=0 turns everything off") {
    const bm::Switches d = Env({});
    CHECK(d.on);
    CHECK(d.carry);
    CHECK(d.turn);
    CHECK(d.show);
    CHECK(d.aim);
    CHECK(d.log);
    CHECK(d.Acts());
    const bm::Switches all = Env({{"LICHII_COOP_LOCAL_BOOM", "0"}});
    CHECK_FALSE(all.on);
    CHECK_FALSE(all.carry);
    CHECK_FALSE(all.turn);
    CHECK_FALSE(all.show);
    CHECK_FALSE(all.aim);
    CHECK_FALSE(all.log);
    CHECK_FALSE(all.Acts());
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_BOOM", "off"}}).Acts());
    const bm::Switches c = Env({{"LICHII_COOP_LOCAL_BOOM_CARRY", "0"}});
    CHECK_FALSE(c.carry);
    CHECK_FALSE(c.turn);   // (no carry, no turn)
    CHECK(c.show);
    CHECK(c.aim);
    const bm::Switches t = Env({{"LICHII_COOP_LOCAL_BOOM_TURN", "0"}});
    CHECK(t.carry);
    CHECK_FALSE(t.turn);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_BOOM_SHOW", "0"}}).show);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_BOOM_AIM", "0"}}).aim);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_BOOM_LOG", "0"}}).log);
    // (anything but 0 / off leaves the default)
    CHECK(Env({{"LICHII_COOP_LOCAL_BOOM", "1"}}).Acts());
    CHECK(Env({{"LICHII_COOP_LOCAL_BOOM_SHOW", "yes"}}).show);
    // (all four parts off but the master on: still nothing to do)
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_BOOM_CARRY", "0"},
                     {"LICHII_COOP_LOCAL_BOOM_SHOW", "0"},
                     {"LICHII_COOP_LOCAL_BOOM_AIM", "0"},
                     {"LICHII_COOP_LOCAL_BOOM_LOG", "0"}})
                    .Acts());
}

TEST_CASE("boomerang show step: only our bit, only at her hand, never her Player's own model") {
    const bm::Switches s = Env({});
    // (the RC2.1 line: mask 0x80, ours alone)
    bm::ShowStep a = bm::Show(0x80, true, false, s);
    CHECK(a.found);
    CHECK(a.clear);
    CHECK(a.now == 0x00);
    // (the game's own reasons are kept)
    a = bm::Show(0x81, true, false, s);
    CHECK(a.clear);
    CHECK(a.now == 0x01);
    // (at her Player's hand, beside her: left hidden)
    a = bm::Show(0x80, false, false, s);
    CHECK(a.found);
    CHECK_FALSE(a.clear);
    CHECK(a.now == 0x80);
    // (her Player's own model: never)
    a = bm::Show(0x80, true, true, s);
    CHECK_FALSE(a.clear);
    // (nothing of ours: nothing to do, not counted)
    a = bm::Show(0x00, true, false, s);
    CHECK_FALSE(a.found);
    CHECK_FALSE(a.clear);
    a = bm::Show(0x01, true, false, s);
    CHECK_FALSE(a.found);
    CHECK(a.now == 0x01);
    // (switched off: seen, never written)
    a = bm::Show(0x80, true, false, Env({{"LICHII_COOP_LOCAL_BOOM_SHOW", "0"}}));
    CHECK(a.found);
    CHECK_FALSE(a.clear);
    CHECK(a.now == 0x80);
}

TEST_CASE("boomerang carry cases: off, unread, kept, refused, carried") {
    const bm::Switches s = Env({});
    CHECK(bm::CarryCase(s, true, true, true, true) == bm::Carry::carried);
    CHECK(bm::CarryCase(s, true, true, true, false) == bm::Carry::refused);
    CHECK(bm::CarryCase(s, true, true, false, true) == bm::Carry::kept);
    CHECK(bm::CarryCase(s, true, true, false, false) == bm::Carry::kept);
    CHECK(bm::CarryCase(s, true, false, true, true) == bm::Carry::unread);
    // (her Player shown, LICHII_COOP_LOCAL_P2_SARIA_SHOW_LINK=1: its pieces stay at its own hands)
    CHECK(bm::CarryCase(s, false, true, true, true) == bm::Carry::off);
    CHECK(bm::CarryCase(Env({{"LICHII_COOP_LOCAL_BOOM_CARRY", "0"}}), true, true, true, true) == bm::Carry::off);
    CHECK(bm::CarryCase(Env({{"LICHII_COOP_LOCAL_BOOM", "0"}}), true, true, true, true) == bm::Carry::off);
    CHECK(std::string(bm::Text(bm::Carry::carried)) == "carried");
    CHECK(std::string(bm::Text(bm::Carry::kept)) == "kept");
    CHECK(std::string(bm::Text(bm::Carry::refused)) == "refused");
    CHECK(std::string(bm::Text(bm::Carry::unread)) == "unread");
    CHECK(std::string(bm::Text(bm::Carry::off)) == "off");
}

TEST_CASE("boomerang tally: counts per hold and the let-go line") {
    bm::Tally t;
    CHECK(t.LetGoLine(1, false).empty());   // (nothing held)
    t.Start(0x1050aa0000, "Weapon_Boomerang");
    CHECK(t.LetGoLine(1, false).empty());   // (held, no frame yet)
    const bm::Switches s = Env({});
    const bm::ShowStep set_cleared = bm::Show(0x80, true, false, s);
    const bm::ShowStep set_left = bm::Show(0x80, false, false, s);
    const bm::ShowStep none = bm::Show(0x00, true, false, s);
    t.Frame(bm::Carry::carried, set_cleared, true);
    t.Frame(bm::Carry::carried, set_cleared, true);
    t.Frame(bm::Carry::kept, none, true);
    t.Frame(bm::Carry::refused, set_left, false, "her hand is too far from her Player's");
    t.Frame(bm::Carry::unread, none, false);
    CHECK(t.Piece() == 0x1050aa0000);
    CHECK(t.Frames() == 5);
    CHECK(t.Found() == 3);
    CHECK(t.Cleared() == 2);
    CHECK(t.Carried() == 2);
    CHECK(t.Kept() == 1);
    CHECK(t.Refused() == 1);
    CHECK(t.AtHand() == 3);
    CHECK(t.LetGoLine(1, false) ==
          "coop: boomerang: P2 kid 'Weapon_Boomerang' held 5 frames: our hide bit found set 3 (taken off 2), carry: "
          "carried 2, kept 1, not carried 1 (last: her hand is too far from her Player's), unread 1, at her hand 3 (not "
          "proof: stills decide)");
    // (no refusal: no reason in brackets)
    bm::Tally u;
    u.Start(7, "Weapon_Boomerang");
    u.Frame(bm::Carry::carried, set_cleared, true);
    CHECK(u.LetGoLine(1, false) ==
          "coop: boomerang: P2 kid 'Weapon_Boomerang' held 1 frames: our hide bit found set 1 (taken off 1), carry: "
          "carried 1, kept 0, not carried 0, unread 0, at her hand 1 (not proof: stills decide)");
    // (a new piece starts from zero)
    t.Start(0x99, "Item_Boomerang");
    CHECK(t.Frames() == 0);
    CHECK(t.Found() == 0);
    CHECK(t.Piece() == 0x99);
}

TEST_CASE("boomerang board: fresh, stale, forgotten, per player") {
    bm::Board b;
    CHECK_FALSE(b.Holds(1, 1000));
    b.Saw(1, 1000);
    CHECK(b.Holds(1, 1000));
    CHECK(b.Holds(1, 1000 + bm::kHeldFreshMs));
    CHECK_FALSE(b.Holds(1, 1000 + bm::kHeldFreshMs + 1));
    CHECK_FALSE(b.Holds(0, 1000));   // (player 1 never set by the gear side)
    CHECK_FALSE(b.Holds(2, 1000));
    // (another thread's clock a hair behind)
    CHECK(b.Holds(1, 997));
    CHECK_FALSE(b.Holds(1, 900));
    b.Forget(1);
    CHECK_FALSE(b.Holds(1, 1000));
    // (out of range: ignored, never true)
    b.Saw(-1, 1000);
    b.Saw(bm::kSeats, 1000);
    CHECK_FALSE(b.Holds(-1, 1000));
    CHECK_FALSE(b.Holds(bm::kSeats, 1000));
    // (a clock at 0 still counts as seen)
    b.Saw(1, 0);
    CHECK(b.Holds(1, 0));
    CHECK(b.Holds(1, 100));
}

TEST_CASE("boomerang aim: the board names it only when no hand slot gave an aim item and the switch is on") {
    bm::Board b;
    const bm::Switches on = Env({});
    CHECK_FALSE(bm::AimHolds(false, 1, 5000, on, b));
    b.Saw(1, 5000);
    CHECK(bm::AimHolds(false, 1, 5010, on, b));
    CHECK_FALSE(bm::AimHolds(true, 1, 5010, on, b));   // (the hand slots decide, as in RC2.1)
    CHECK_FALSE(bm::AimHolds(false, 1, 5010, Env({{"LICHII_COOP_LOCAL_BOOM_AIM", "0"}}), b));
    CHECK_FALSE(bm::AimHolds(false, 1, 5010, Env({{"LICHII_COOP_LOCAL_BOOM", "0"}}), b));
    CHECK_FALSE(bm::AimHolds(false, 1, 5000 + bm::kHeldFreshMs + 50, on, b));   // (thrown: no longer seen)
}

TEST_CASE("B096 replayed: her LockOnTurn with no hand-slot item never aims, with the pinned boomerang it does") {
    using namespace CoopLocalAim;
    const CoopLocalAim::Switches as = CoopLocalAim::Switches::FromEnv([](const char*) -> const char* { return nullptr; });
    // (RC2.1: no hand slot holds the boomerang; her command LockOnTurn, her ZR held)
    Sense rc21;
    rc21.item = InHand({{"Weapon_Sword_Kokiri", false}, {"Weapon_Shield_Deku", true}});
    rc21.command = AimCommand("LockOnTurn");
    rc21.trigger = true;
    CHECK(rc21.item == Item::none);
    CHECK(rc21.command);
    CHECK_FALSE(Aiming(rc21));
    // (this stream: the board says she holds it)
    bm::Board b;
    b.Saw(1, 100);
    Sense now = rc21;
    if (bm::AimHolds(now.item != Item::none, 1, 120, Env({}), b)) now.item = Item::boomerang;
    CHECK(now.item == Item::boomerang);
    CHECK(Aiming(now));
    Detector d;
    const Detector::Out o = d.Step(Aiming(now), now.item, 1.0 / 30.0, as);
    CHECK(o.started);
    CHECK(o.item == Item::boomerang);
    // (the game's own Boomerang camera parameters and its four-bar pointer are used)
    const CamParams p = ParamsFor(Item::boomerang, false);
    CHECK(p.side == doctest::Approx(0.28));
    CHECK(p.fovy_deg == doctest::Approx(40.0));
    CHECK(Reticle(Item::boomerang, 960.0f, 540.0f, 0.5f, 1.0f, as).size() == 8u);
    // (the edge blur in her view only)
    CHECK(FxFor(1, 1.0, as).has_value());
    // (only aiming with a command or her ZR, as every other item: holding it out does not aim)
    Sense idle = now;
    idle.command = AimCommand("Wait");
    idle.trigger = false;
    CHECK_FALSE(Aiming(idle));
}

TEST_CASE("B095 replayed: the RC2.1 gate is our mask bit, taken off it the gate waits for the model update, then opens") {
    namespace hd = CoopLocalHookDraw;
    // (the rc2.1r1c line: piece mask 0x80 kind 0xe00083 actor 0x1f70000 units 1/0/0; ref mask 0 actor 0x1ff0000)
    hd::State ref;
    ref.read = true;
    ref.mask = 0;
    ref.actor_flags = 0x1ff0000;
    hd::State piece;
    piece.read = true;
    piece.mask = 0x80;
    piece.kind = 0xe00083;
    piece.inherit = 0xffff;
    piece.actor_flags = 0x1f70000;
    piece.units.read = true;
    piece.units.units = 1;
    CHECK(hd::Judge(piece, &ref) == hd::Gate::mask);
    // (the units fix has nothing to open: no hideable unit; the line stays shut)
    CHECK(hd::After(hd::Judge(piece, &ref), piece, &ref, false) == hd::Gate::mask);
    // (this stream's show step takes our bit off; SetModelHidden marks the model dirty)
    const bm::ShowStep sh = bm::Show(piece.mask, true, false, Env({}));
    REQUIRE(sh.clear);
    piece.mask = sh.now;
    piece.dirty |= hd::addr::kDirtyVisible;
    CHECK(hd::Judge(piece, &ref) == hd::Gate::waits);
    // (the model update took it: bit 19 set, as on the drawn bomb of the same kind: actor 0x1ff0400)
    piece.dirty = 0;
    piece.actor_flags = 0x1ff0400;
    CHECK(hd::Judge(piece, &ref) == hd::Gate::open);
}
