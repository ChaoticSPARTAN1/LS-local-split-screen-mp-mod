// Tests for split screen's bottle drink in the drinker's half (lichii/hook/coop_local_drink_half.h, ledger bug B098).
// The command names are the game's own, as rounds rc2.1r1b / rc2.1r1c logged them for player 2's red potion: 'Wait',
// then 'WeaponEquipOn' (the bottle out, the event already up), 'DemoDrinkBottle', 'DemoDrinkBottle-Ed'. "EvtWait" stands
// for a talk, "DemoMagicFarore" for another event's own command (a name made up for the test: any "Demo..." that is
// not a drink). Credit: ChaoticSPARTAN1.
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_drink_half.h"
#include "coop_local_moments.h"

namespace {

using namespace CoopLocalDrinkHalf;

Switches Env(std::map<std::string, std::string> vars) {
    return Switches::FromEnv([vars](const char* n) -> const char* {
        const auto it = vars.find(n);
        return it == vars.end() ? nullptr : it->second.c_str();
    });
}

// Player 1 and player 2 in play, split, no event, both Links in 'Wait'.
struct Rig {
    Keeper keeper;
    In in;
    std::array<std::string, kSeats> anim{"Wait", "Wait", "", ""};
    std::vector<std::string> notes;
    explicit Rig(Switches sw = {}) : keeper(std::move(sw)) {
        in.split = true;
        in.in_play[0] = in.in_play[1] = true;
        in.place[0] = Place{-15.5f, 110.14f, -31.65f};
        in.place[1] = Place{-0.74f, 110.42f, -12.10f};
    }
    Out Frame() {
        for (int s = 0; s < kSeats; s++) in.anim[static_cast<std::size_t>(s)] = anim[static_cast<std::size_t>(s)];
        Out o = keeper.Step(in);
        for (const std::string& n : o.notes) notes.push_back(n);
        return o;
    }
    // `frames` frames as they are; how many of them kept the split.
    int Kept(int frames) {
        int kept = 0;
        for (int i = 0; i < frames; i++) kept += Frame().keep ? 1 : 0;
        return kept;
    }
    void Press(int seat) {   // the item button down for one frame, then up
        in.buttons[static_cast<std::size_t>(seat)] = kZR;
        Frame();
        in.buttons[static_cast<std::size_t>(seat)] = 0;
    }
    bool Said(const std::string& part) const {
        for (const std::string& n : notes)
            if (n.find(part) != std::string::npos) return true;
        return false;
    }
};

// rc2.1r1b step 24 in order: her ZR, the event a frame later with both Links still in 'Wait', the bottle out, the drink.
void HerDrinkBegins(Rig& r) {
    r.Press(1);
    r.in.event = true;
    const Out first = r.Frame();
    CHECK(first.keep);   // (her press: kept split while her drink comes)
    CHECK(first.seat == 1);
    CHECK(r.keeper.Now() == Phase::wait);
    r.anim[1] = "WeaponEquipOn";
    CHECK(r.Kept(10) == 10);
    r.anim[1] = "DemoDrinkBottle";
    const Out o = r.Frame();
    CHECK(o.keep);
    CHECK(o.seat == 1);
    CHECK(r.keeper.Now() == Phase::own);
}

}  // namespace

TEST_CASE("drink half: on by default, each part off by its own switch, numbers in range only") {
    const Switches d = Env({});
    CHECK(d.on);
    CHECK(d.p1);
    CHECK(d.probe);
    CHECK(d.wait == 30);
    CHECK(d.press == 12);
    CHECK(d.after == 15);
    REQUIRE(d.commands.size() == 3);
    CHECK(d.commands[0] == "DemoDrinkBottle");
    CHECK(d.commands[1] == "DemoOutBottle");
    CHECK(d.commands[2] == "EvtBeansPlant");
    const Switches s = Env({{"LICHII_COOP_LOCAL_DRINK_HALF", "0"}, {"LICHII_COOP_LOCAL_DRINK_HALF_P1", "0"},
                            {"LICHII_COOP_LOCAL_DRINK_HALF_PROBE", "0"}, {"LICHII_COOP_LOCAL_DRINK_HALF_WAIT", "60"},
                            {"LICHII_COOP_LOCAL_DRINK_HALF_PRESS", "0"}, {"LICHII_COOP_LOCAL_DRINK_HALF_AFTER", "0"},
                            {"LICHII_COOP_LOCAL_DRINK_HALF_CMDS", "DemoDrinkBottle, DemoGetBottleContent,,"}});
    CHECK_FALSE(s.on);
    CHECK_FALSE(s.p1);
    CHECK_FALSE(s.probe);
    CHECK(s.wait == 60);
    CHECK(s.press == 0);
    CHECK(s.after == 0);
    REQUIRE(s.commands.size() == 2);
    CHECK(s.commands[1] == "DemoGetBottleContent");
    const Switches bad = Env({{"LICHII_COOP_LOCAL_DRINK_HALF", "no"}, {"LICHII_COOP_LOCAL_DRINK_HALF_WAIT", "121"},
                              {"LICHII_COOP_LOCAL_DRINK_HALF_PRESS", "-1"}, {"LICHII_COOP_LOCAL_DRINK_HALF_AFTER", "9x"},
                              {"LICHII_COOP_LOCAL_DRINK_HALF_CMDS", " , "}});
    CHECK(bad.on);   // (only "0" turns it off)
    CHECK(bad.wait == 30);
    CHECK(bad.press == 12);
    CHECK(bad.after == 15);
    REQUIRE(bad.commands.size() == 3);   // (an empty list keeps the default)
}

TEST_CASE("drink half: the drink commands, other events and the probe's bottle commands") {
    const Switches d;
    CHECK(Drink(d, "DemoDrinkBottle"));
    CHECK(Drink(d, "DemoDrinkBottle-Ed"));
    CHECK_FALSE(Drink(d, ""));
    CHECK_FALSE(Drink(d, "WeaponEquipOn"));
    CHECK_FALSE(Drink(d, "BottleSwing"));
    CHECK(Drink(d, "DemoOutBottleFairy"));   // (the AS file's names: a fairy let out, blue fire, a bug poured out)
    CHECK(Drink(d, "DemoOutBottleBlueFire"));
    CHECK(Drink(d, "DemoOutBottle"));
    CHECK_FALSE(Drink(d, "DemoGetBottleContent"));   // (a catch: its box stays whole)
    CHECK_FALSE(Drink(d, "DemoInsertBottle"));
    CHECK_FALSE(Drink(Env({{"LICHII_COOP_LOCAL_DRINK_HALF_CMDS", "DemoDrinkBottle"}}), "DemoOutBottleFairy"));
    CHECK(OtherEvent(d, "DemoOcarina"));
    CHECK(OtherEvent(d, "OcarinaReadyStart"));
    CHECK(OtherEvent(d, "EvtWait"));
    CHECK(OtherEvent(d, "DemoMagicFarore"));
    CHECK_FALSE(OtherEvent(d, "DemoDrinkBottle"));
    CHECK_FALSE(OtherEvent(d, "WeaponEquipOn"));
    CHECK_FALSE(OtherEvent(d, "Wait"));
    CHECK_FALSE(OtherBottle(d, "DemoOutBottleFairy"));
    CHECK(OtherBottle(d, "DemoGetBottleContent"));
    CHECK(OtherBottle(d, "DemoInsertBottle"));
    CHECK_FALSE(OtherBottle(d, "DemoDrinkBottle-Ed"));
    CHECK_FALSE(OtherBottle(d, "Pose_Bottle"));
    CHECK(CommandText("") == "?");
    CHECK(CommandText("a'b") == "a.b");
    CHECK(CommandText(std::string(60, 'x')).size() == kMostCommandText + 3);
}

TEST_CASE("drink half: B098, her red potion keeps the views split from her ZR to the drink's end") {
    Rig r;
    HerDrinkBegins(r);
    CHECK(r.Said("player 2's ZR"));
    CHECK(r.Said("player 2's drink keeps the views split (after its ZR, their Link plays 'DemoDrinkBottle'"));
    r.anim[1] = "DemoDrinkBottle-Ed";
    CHECK(r.Kept(40) == 40);
    r.anim[1] = "Wait";   // (the drink over, the flag still up a few frames)
    CHECK(r.Kept(5) == 5);
    CHECK(r.keeper.Now() == Phase::after);
    r.in.event = false;
    CHECK_FALSE(r.Frame().keep);
    CHECK(r.keeper.Now() == Phase::idle);
    CHECK(r.Said("player 2's drink: the event is over, the views stay split"));
    CHECK(r.Said("player 1 moved 0.00 m"));   // (the probe: player 1 stood still in this rig)
    CHECK(r.Said("player 2 moved 0.00 m"));
}

TEST_CASE("drink half: the probe says how far each Link went during the drink") {
    Rig r;
    HerDrinkBegins(r);
    r.in.place[0] = Place{-15.5f + 3.0f, 110.14f, -31.65f + 4.0f};   // (player 1 walked on: 5 m)
    r.in.place[2] = std::nullopt;
    r.Kept(3);
    r.in.event = false;
    r.Frame();
    CHECK(r.Said("player 1 moved 5.00 m"));
    CHECK(r.Said("player 2 moved 0.00 m"));
}

TEST_CASE("drink half: off, not split, or no extra player in play: every event whole as before") {
    {
        Rig r(Env({{"LICHII_COOP_LOCAL_DRINK_HALF", "0"}}));
        r.Press(1);
        r.in.event = true;
        r.anim[1] = "DemoDrinkBottle";
        CHECK(r.Kept(20) == 0);
        CHECK(r.notes.empty());
    }
    {
        Rig r;
        r.in.split = false;   // (single player, or local co-op not split)
        r.Press(1);
        r.in.event = true;
        r.anim[1] = "DemoDrinkBottle";
        CHECK(r.Kept(20) == 0);
    }
    {
        Rig r;
        r.in.in_play[1] = false;   // (her Player is not there: her command is not looked at)
        r.Press(1);
        r.in.event = true;
        r.anim[1] = "DemoDrinkBottle";
        CHECK(r.Kept(20) == 0);
    }
}

TEST_CASE("drink half: the split stops being wanted mid-drink: ended, nothing kept") {
    Rig r;
    HerDrinkBegins(r);
    r.in.split = false;
    CHECK_FALSE(r.Frame().keep);
    CHECK(r.Said("drink half: ended (not split)"));
    CHECK(r.keeper.Now() == Phase::idle);
}

TEST_CASE("drink half: a talk, a chest or a cutscene with no ZR before it is whole at once") {
    Rig r;
    r.in.event = true;
    r.anim[0] = "EvtWait";
    CHECK_FALSE(r.Frame().keep);
    CHECK(r.keeper.Now() == Phase::refused);
    CHECK(r.Kept(30) == 0);
    // (a drink that starts later in the same event is not looked at: the event was the game's)
    r.anim[1] = "DemoDrinkBottle";
    CHECK(r.Kept(5) == 0);
}

TEST_CASE("drink half: a ZR too long before the event does not claim it") {
    Rig r;
    r.Press(1);
    r.Kept(13);   // (PRESS is 12 frames)
    r.in.event = true;
    CHECK_FALSE(r.Frame().keep);
    CHECK(r.keeper.Now() == Phase::refused);
}

TEST_CASE("drink half: a ZR then no drink: whole after WAIT frames, exactly") {
    Rig r(Env({{"LICHII_COOP_LOCAL_DRINK_HALF_WAIT", "6"}}));
    r.Press(1);
    r.in.event = true;
    CHECK(r.Kept(20) == 6);
    CHECK(r.Said("whole as before (no drink followed the ZR"));
}

TEST_CASE("drink half: a ZR then another event's own command (a spell, the Ocarina): whole at once") {
    Rig r;
    r.Press(1);
    r.in.event = true;
    CHECK(r.Frame().keep);
    r.anim[1] = "DemoMagicFarore";
    CHECK_FALSE(r.Frame().keep);
    CHECK(r.Said("whole as before (another event of that player's"));
    CHECK(r.Kept(10) == 0);
}

TEST_CASE("drink half: a drink already playing as the event begins is kept with no press") {
    Rig r;
    r.anim[1] = "DemoDrinkBottle";
    r.in.event = true;
    const Out o = r.Frame();
    CHECK(o.keep);
    CHECK(o.seat == 1);
    CHECK(r.Said("seen as the event began"));
}

TEST_CASE("drink half: player 1's own drink keeps the split too, unless _P1=0") {
    {
        Rig r;
        r.Press(0);
        r.in.event = true;
        CHECK(r.Frame().seat == 0);
        r.anim[0] = "DemoDrinkBottle";
        const Out o = r.Frame();
        CHECK(o.keep);
        CHECK(o.seat == 0);
        CHECK(r.Said("player 1's drink keeps the views split"));
    }
    {
        Rig r(Env({{"LICHII_COOP_LOCAL_DRINK_HALF_P1", "0"}}));
        r.Press(0);
        r.in.event = true;
        CHECK_FALSE(r.Frame().keep);   // (his ZR claims nothing)
        r.anim[0] = "DemoDrinkBottle";
        CHECK(r.Kept(10) == 0);
    }
    {
        Rig r(Env({{"LICHII_COOP_LOCAL_DRINK_HALF_P1", "0"}}));   // (hers still split)
        HerDrinkBegins(r);
    }
}

TEST_CASE("drink half: the latest ZR claims the event when both pressed") {
    Rig r;
    r.Press(0);
    r.Press(1);
    r.in.event = true;
    CHECK(r.Frame().seat == 1);
}

TEST_CASE("drink half: two drinks at once stay with the first, then go to the other while it plays") {
    Rig r;
    HerDrinkBegins(r);
    r.anim[0] = "DemoDrinkBottle";   // (player 1 drinks too)
    CHECK(r.Frame().seat == 1);
    r.anim[1] = "Wait";              // (hers is over, his goes on)
    const Out o = r.Frame();
    CHECK(o.keep);
    CHECK(o.seat == 0);
    CHECK(r.Said("another player's drink"));
}

TEST_CASE("drink half: the event goes on after the drink (a talk right after it): whole after AFTER frames") {
    Rig r(Env({{"LICHII_COOP_LOCAL_DRINK_HALF_AFTER", "4"}}));
    HerDrinkBegins(r);
    r.anim[1] = "EvtWait";
    CHECK(r.Kept(10) == 4);
    CHECK(r.keeper.Now() == Phase::refused);
    CHECK(r.Said("whole as before (the event goes on after the drink"));
    // (the event ends; the next drink is kept again)
    r.in.event = false;
    r.anim[1] = "Wait";
    r.Frame();
    HerDrinkBegins(r);
}

TEST_CASE("drink half: AFTER 0 goes whole the frame the drink ends with the event up") {
    Rig r(Env({{"LICHII_COOP_LOCAL_DRINK_HALF_AFTER", "0"}}));
    HerDrinkBegins(r);
    r.anim[1] = "Wait";
    CHECK_FALSE(r.Frame().keep);
    CHECK(r.Said("whole as before (the drink is over, the event goes on"));
}

TEST_CASE("drink half: a drink again inside AFTER keeps the split") {
    Rig r;
    HerDrinkBegins(r);
    r.anim[1] = "Wait";
    CHECK(r.Frame().keep);
    CHECK(r.keeper.Now() == Phase::after);
    r.anim[1] = "DemoDrinkBottle";
    CHECK(r.Frame().keep);
    CHECK(r.keeper.Now() == Phase::own);
}

TEST_CASE("drink half: the event ends during the wait: said, back to idle") {
    Rig r;
    r.Press(1);
    r.in.event = true;
    CHECK(r.Frame().keep);
    r.in.event = false;
    CHECK_FALSE(r.Frame().keep);
    CHECK(r.Said("the event ended before any drink"));
    CHECK(r.keeper.Now() == Phase::idle);
}

TEST_CASE("drink half: the probe names other bottle commands in an event, once each, and the list switch adds them") {
    {
        Rig r;
        r.in.event = true;
        r.anim[1] = "DemoGetBottleContent";
        CHECK(r.Kept(5) == 0);
        int said = 0;
        for (const std::string& n : r.notes) said += n.find("probe: player 2's Link plays 'DemoGetBottleContent'") != std::string::npos ? 1 : 0;
        CHECK(said == 1);
    }
    {
        Rig r(Env({{"LICHII_COOP_LOCAL_DRINK_HALF_PROBE", "0"}}));
        r.in.event = true;
        r.anim[1] = "DemoGetBottleContent";
        r.Kept(3);
        CHECK_FALSE(r.Said("probe"));
    }
    {
        Rig r(Env({{"LICHII_COOP_LOCAL_DRINK_HALF_CMDS", "DemoDrinkBottle,DemoGetBottleContent"}}));
        r.Press(1);
        r.in.event = true;
        r.anim[1] = "DemoGetBottleContent";
        const Out o = r.Frame();
        CHECK(o.keep);
        CHECK(o.seat == 1);
        CHECK_FALSE(r.Said("probe"));
    }
}

TEST_CASE("drink half: with the moments, her drink is not a whole-picture moment, anything else still is") {
    // (coop_local_game.cpp StepAway: cutscene_ = the game's flag && !drink keeps; StepMoments hands cutscene_ on as in.event)
    namespace M = CoopLocalMoments;
    M::Switches ms;
    ms.settle = 0;
    M::Watch watch(ms);
    Rig r;
    const auto moment = [&](bool event, bool keep) {
        M::In in;
        in.views = true, in.game = true, in.scene = "Kokiri", in.first = std::array<float, 3>{0, 0, 0};
        in.event = event && !keep;
        return watch.Step(in);
    };
    for (int i = 0; i < 30; i++) moment(false, false);   // (settled in the scene)
    CHECK_FALSE(moment(false, false).whole);
    r.Press(1);
    r.in.event = true;
    r.anim[1] = "WeaponEquipOn";
    CHECK_FALSE(moment(true, r.Frame().keep).whole);
    r.anim[1] = "DemoDrinkBottle";
    for (int i = 0; i < 60; i++) CHECK_FALSE(moment(true, r.Frame().keep).whole);
    // (the same drink with the switch off: whole, why "a cutscene or a talk", as rc2.1r1b logged it)
    Rig off(Env({{"LICHII_COOP_LOCAL_DRINK_HALF", "0"}}));
    off.Press(1);
    off.in.event = true;
    off.anim[1] = "DemoDrinkBottle";
    const M::Out o = moment(true, off.Frame().keep);
    CHECK(o.whole);
    CHECK(o.why == M::Why::event);
}

TEST_CASE("Magic Bean planting keeps the planter visible without suppressing other events") {
    for (int seat : {0, 1}) {
        Rig r;
        r.Press(seat);
        r.in.event = true;
        CHECK(r.Frame().keep);  // input arrives before the animation
        r.anim[seat] = "EvtBeansPlant";
        CHECK(r.Kept(60) == 60);
        CHECK(r.keeper.Seat() == seat);
        r.in.event = false;
        CHECK_FALSE(r.Frame().keep);
        CHECK(r.keeper.Now() == Phase::idle);
    }
    Rig story;
    story.Press(1);
    story.in.event = true;
    CHECK(story.Frame().keep);  // same initial input, followed by a different event
    story.anim[1] = "EvtWait";
    CHECK_FALSE(story.Frame().keep);
}
