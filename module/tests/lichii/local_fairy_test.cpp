// Tests for a local Saria's own fairy in split screen (lichii/hook/coop_local_fairy.h): which of the puppets'
// targets the fairies' follower is given, and that the follower then keeps a fairy by her shoulder.
#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <vector>

#include "coop_fairy.h"
#include "coop_local_fairy.h"
#include "coop_rooms.h"

namespace {

using CoopLocalFairy::Numbers;
using CoopLocalFairy::Switches;
using CoopPuppet::Input;
using CoopPuppet::Show;
using CoopPuppet::Target;

// As CoopLocalSaria::NumberFor(1) with 16 session players and 3 extra seats: 20, 21, 22.
constexpr Numbers kLocal{20, 3};

Target Puppet(std::uint8_t number, CoopPuppet::Vec3 at, bool child = true, Show show = Show::show) {
    Target t;
    t.number = number;
    t.actor = "CoopSaria_Child";
    t.position = at;
    t.child = child;
    t.show = show;
    t.why = "local player";
    t.source = 0x1234;
    t.gear[0] = std::string("Weapon_Sword_Kokiri");
    t.drawn = std::uint8_t{1};
    return t;
}

Input Frame(std::vector<Target> targets, std::uint64_t main_base = 0x80000000) {
    Input in;
    in.main_base = main_base;
    in.scene = "KokiriForest";
    in.targets = std::move(targets);
    return in;
}

CoopFairy::Settings Still() {
    CoopFairy::Settings s;
    s.bob = 0.0f;
    s.circle = 0.0f;
    return s;
}

}  // namespace

TEST_CASE("local fairy: the switch is off unless it is set to something other than 0") {
    CHECK_FALSE(Switches::Parse("", "").on);
    CHECK_FALSE(Switches::Parse("0", "").on);
    CHECK(Switches::Parse("1", "").on);
    CHECK(Switches::Parse("1", "").actor.empty());
    CHECK(Switches::Parse("1", "CoopFairy_Saria").actor == "CoopFairy_Saria");
    CHECK_FALSE(Switches{}.on);
}

TEST_CASE("local fairy: the numbers are the local Saria seats' only") {
    CHECK_FALSE(kLocal.Has(0));
    CHECK_FALSE(kLocal.Has(1));
    CHECK_FALSE(kLocal.Has(17));   // a local Player (CoopLocalGame::LocalNumber)
    CHECK_FALSE(kLocal.Has(19));
    CHECK(kLocal.Has(20));
    CHECK(kLocal.Has(22));
    CHECK_FALSE(kLocal.Has(23));
    CHECK_FALSE(Numbers{}.Has(0));
    CHECK_FALSE((Numbers{250, 10}.Has(3)));   // no wrap past 255
    CHECK((Numbers{250, 10}.Has(255)));
}

TEST_CASE("local fairy: only the local Saria targets are picked, cut down to what a fairy follows") {
    const Input in = Frame({Puppet(2, {1, 0, 0}), Puppet(17, {2, 0, 0}), Puppet(20, {3, 4, 5}, false, Show::hide)});
    const auto picked = CoopLocalFairy::Pick(in, kLocal);
    REQUIRE(picked.size() == 1);
    const Target& t = picked[0];
    CHECK(t.number == 20);
    CHECK(t.position == CoopPuppet::Vec3{3, 4, 5});
    CHECK(t.show == Show::hide);
    CHECK(std::string(t.why) == "local player");
    CHECK_FALSE(t.child);
    CHECK(t.actor == "LocalSaria_Adult");
    CHECK(t.source == 0);   // nothing of the puppet's own goes to the fairies' Director
    CHECK_FALSE(t.gear[0].has_value());
    CHECK_FALSE(t.drawn.has_value());
    CHECK(t.form == Target::Form::director);
}

TEST_CASE("local fairy: a child Saria is marked a child, whatever her puppet's actor is called") {
    Target p = Puppet(21, {0, 0, 0}, true);
    p.actor = "CoopSaria_Adult";   // (a name that does not say her age)
    const auto picked = CoopLocalFairy::Pick(Frame({p}), kLocal);
    REQUIRE(picked.size() == 1);
    CHECK(picked[0].actor == "LocalSaria_Child");
    CHECK(picked[0].child);
}

TEST_CASE("local fairy: nothing is picked with no game, with no numbers, or from a pause close-up copy") {
    CHECK(CoopLocalFairy::Pick(Frame({Puppet(20, {0, 0, 0})}, 0), kLocal).empty());
    CHECK(CoopLocalFairy::Pick(Frame({Puppet(20, {0, 0, 0})}), Numbers{}).empty());
    CHECK(CoopLocalFairy::Pick(Frame({}), kLocal).empty());
    Target closeup = Puppet(20, {0, 0, 0});
    closeup.form = Target::Form::menu;
    CHECK(CoopLocalFairy::Pick(Frame({closeup}), kLocal).empty());
}

TEST_CASE("local fairy: the picked ones join the remote players' puppets once") {
    Input remotes = Frame({Puppet(2, {1, 0, 0})});
    const auto picked = CoopLocalFairy::Pick(Frame({Puppet(20, {3, 0, 0}), Puppet(21, {4, 0, 0})}), kLocal);
    CHECK(CoopLocalFairy::Add(remotes, picked) == 2);
    REQUIRE(remotes.targets.size() == 3);
    CHECK(remotes.targets[0].number == 2);
    CHECK(remotes.targets[1].number == 20);
    CHECK(remotes.targets[2].number == 21);
    CHECK(CoopLocalFairy::Add(remotes, picked) == 0);   // never twice
    CHECK(remotes.targets.size() == 3);
    Input no_game = Frame({}, 0);
    CHECK(CoopLocalFairy::Add(no_game, picked) == 0);
    CHECK(no_game.targets.empty());
}

TEST_CASE("local fairy: only a local Saria's fairy takes the chosen actor") {
    Input fairies = Frame({Puppet(2, {0, 0, 0}), Puppet(20, {0, 0, 0})});
    fairies.targets[0].actor = "Dm_Npc_Navi";
    fairies.targets[1].actor = "Dm_Npc_Navi";
    CHECK(CoopLocalFairy::Dress(fairies, kLocal, "") == 0);
    CHECK(fairies.targets[1].actor == "Dm_Npc_Navi");
    CHECK(CoopLocalFairy::Dress(fairies, kLocal, "CoopFairy_Saria") == 1);
    CHECK(fairies.targets[0].actor == "Dm_Npc_Navi");
    CHECK(fairies.targets[1].actor == "CoopFairy_Saria");
}

TEST_CASE("local fairy: the follower puts a fairy by a local Saria's shoulder, shown with her") {
    CoopFairy::Follower follower(Still());
    Input puppets = Frame({});
    CoopLocalFairy::Add(puppets, CoopLocalFairy::Pick(Frame({Puppet(20, {10, 2, -5})}), kLocal));
    const Input fairies = follower.Follow(puppets, 1000, 1u << 20);
    REQUIRE(fairies.targets.size() == 1);
    const Target& f = fairies.targets[0];
    const auto& o = follower.settings().offset;
    CHECK(f.number == 20);
    CHECK(f.actor == follower.settings().actor);
    CHECK(f.show == Show::show);
    CHECK(f.position[0] == doctest::Approx(10 + o[0]));
    CHECK(f.position[1] == doctest::Approx(2 + o[1]));
    CHECK(f.position[2] == doctest::Approx(-5 + o[2]));
    CHECK(fairies.main_base == puppets.main_base);
    CHECK(fairies.scene == "KokiriForest");
}

TEST_CASE("local fairy: an adult Saria's fairy hovers higher, by her age") {
    CoopFairy::Follower follower(Still());
    Input puppets = Frame({});
    Target adult = Puppet(20, {0, 0, 0}, false);
    adult.actor = "CoopSaria_Child";   // (the child actor kept for an adult: the name must not decide)
    CoopLocalFairy::Add(puppets, CoopLocalFairy::Pick(Frame({adult, Puppet(21, {0, 0, 0}, true)}), kLocal));
    const Input fairies = follower.Follow(puppets, 1000, (1u << 20) | (1u << 21));
    REQUIRE(fairies.targets.size() == 2);
    const float y = follower.settings().offset[1];
    CHECK(fairies.targets[0].position[1] == doctest::Approx(y * follower.settings().adult_scale));
    CHECK(fairies.targets[1].position[1] == doctest::Approx(y));
}

TEST_CASE("local fairy: her fairy is parked while she is, and while her puppet is not live") {
    CoopFairy::Follower follower(Still());
    Input hidden = Frame({});
    CoopLocalFairy::Add(hidden, CoopLocalFairy::Pick(Frame({Puppet(20, {0, 0, 0}, true, Show::hide)}), kLocal));
    Input out = follower.Follow(hidden, 1000, 1u << 20);
    REQUIRE(out.targets.size() == 1);
    CHECK(out.targets[0].show == Show::hide);
    Input shown = Frame({});
    CoopLocalFairy::Add(shown, CoopLocalFairy::Pick(Frame({Puppet(20, {0, 0, 0})}), kLocal));
    out = follower.Follow(shown, 1100, 0);   // her puppet is still being made
    REQUIRE(out.targets.size() == 1);
    CHECK(out.targets[0].show == Show::hide);
    CHECK(std::string(out.targets[0].why) == "her puppet is not shown");
    out = follower.Follow(shown, 1200, 1u << 20);
    CHECK(out.targets[0].show == Show::show);
}

TEST_CASE("local fairy: the room rule parks a remote player's fairy, never a local Saria's") {
    // Two rooms of one dungeon, 40 units apart: we (player 1) stand in room 0, the others in room 1.
    CoopRooms::Table table(CoopRooms::Parse("Dungeon 0 0 0 0\nDungeon 1 40 0 0\n"));
    REQUIRE(table.Has("Dungeon"));
    CoopFairy::Settings s = Still();
    s.rooms_free_first = kLocal.first;
    s.rooms_free_count = kLocal.count;
    CoopFairy::Follower follower(s, table);
    Input puppets = Frame({Puppet(2, {40, 0, 0})});
    puppets.scene = "Dungeon";
    Input locals = Frame({Puppet(20, {40, 0, 1})});
    CoopLocalFairy::Add(puppets, CoopLocalFairy::Pick(locals, kLocal));
    const Input out = follower.Follow(puppets, 1000, (1u << 2) | (1u << 20), CoopPuppet::Vec3{0, 0, 0});
    REQUIRE(out.targets.size() == 2);
    CHECK(out.targets[0].number == 2);
    CHECK(out.targets[0].show == Show::hide);
    CHECK(std::string(out.targets[0].why) == "her player is in another room");
    CHECK(out.targets[1].number == 20);
    CHECK(out.targets[1].show == Show::show);
    // With no free numbers (the default) the local one would be parked too: the rule as it was.
    CoopFairy::Follower plain(Still(), table);
    const Input was = plain.Follow(puppets, 1000, (1u << 2) | (1u << 20), CoopPuppet::Vec3{0, 0, 0});
    REQUIRE(was.targets.size() == 2);
    CHECK(was.targets[1].show == Show::hide);
}

TEST_CASE("local fairy: with no local Saria this frame the fairies' input has none, so the Director deletes hers") {
    CoopFairy::Follower follower(Still());
    Input with = Frame({});
    CoopLocalFairy::Add(with, CoopLocalFairy::Pick(Frame({Puppet(20, {0, 0, 0})}), kLocal));
    CHECK(follower.Follow(with, 1000, 1u << 20).targets.size() == 1);
    Input without = Frame({});
    CoopLocalFairy::Add(without, CoopLocalFairy::Pick(Frame({Puppet(17, {0, 0, 0})}), kLocal));   // (player 2 is Link)
    CHECK(follower.Follow(without, 1100, 1u << 17).targets.empty());
}

TEST_CASE("local fairy: the shelf holds the newest offer only") {
    CoopLocalFairy::Shelf shelf;
    CHECK(shelf.Take().empty());
    shelf.Offer(CoopLocalFairy::Pick(Frame({Puppet(20, {1, 0, 0}), Puppet(21, {2, 0, 0})}), kLocal));
    CHECK(shelf.Take().size() == 2);
    CHECK(shelf.Take().size() == 2);   // read, not taken away: the same frame may ask again
    shelf.Offer(CoopLocalFairy::Pick(Frame({Puppet(21, {2, 0, 0})}), kLocal));
    REQUIRE(shelf.Take().size() == 1);
    CHECK(shelf.Take()[0].number == 21);
    shelf.Offer({});
    CHECK(shelf.Take().empty());
}

TEST_CASE("local fairy: one log line when the local fairies change, none while they stay") {
    CoopLocalFairy::Said said;
    Input none = Frame({Puppet(2, {0, 0, 0})});
    CHECK(said.Line(none, kLocal).empty());
    Input one = Frame({Puppet(20, {0, 0, 0})});
    one.targets[0].actor = "Dm_Npc_Navi";
    const std::string first = said.Line(one, kLocal);
    CHECK(first.find("1 local Saria fairy target(s), 1 shown") != std::string::npos);
    CHECK(first.find("Dm_Npc_Navi") != std::string::npos);
    CHECK(first.find(';') == std::string::npos);
    CHECK(said.Line(one, kLocal).empty());
    one.targets[0].show = Show::hide;
    CHECK(said.Line(one, kLocal).find("0 shown") != std::string::npos);
    CHECK(said.Line(none, kLocal).find("her fairy goes") != std::string::npos);
    CHECK(said.Line(none, kLocal).empty());
}
