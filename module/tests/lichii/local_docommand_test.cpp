// Tests for each player's own action button prompt in split screen (lichii/hook/coop_local_docommand.h).
// Stream rc2hud-10, credit ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_docommand.h"

namespace {

using namespace CoopLocalDoCommand;
using CoopLocalHud::Box;

// A guest memory made of u64 / u32 cells.
struct Mem {
    std::map<std::uint64_t, std::uint64_t> q;
    std::map<std::uint64_t, std::uint32_t> w;
    ReadFn Fn() const {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            if (n == 8) {
                const auto it = q.find(a);
                if (it == q.end()) return false;
                std::memcpy(out, &it->second, 8);
                return true;
            }
            if (n == 4) {
                const auto it = w.find(a);
                if (it == w.end()) return false;
                std::memcpy(out, &it->second, 4);
                return true;
            }
            return false;
        };
    }
    // A Link at `actor` whose action component's command word is `c`.
    void Link(std::uint64_t actor, std::uint32_t c, std::uint64_t back = 0) {
        const std::uint64_t table = actor + 0x10000, comp = actor + 0x20000;
        q[actor + 0x270] = table;
        q[table + 0x358] = comp;
        q[comp + 0x18] = back != 0 ? back : actor;
        w[comp + 0x1850] = c;
    }
};

// Round sak13 / sak12: side by side at 1920 x 1080, player 1 left, player 2 right.
constexpr Box kWhole{0, 0, 1920, 1080}, kP1{0, 0, 960, 1080}, kP2{960, 0, 960, 1080};
float FakeWidth(const std::string& s, float px) { return static_cast<float>(s.size()) * px * 0.5f; }

int Index(const char* name) {
    for (int i = 0; i < kCount; i++)
        if (std::strcmp(kCommands[static_cast<std::size_t>(i)].name, name) == 0) return i;
    return -1;
}

}  // namespace

TEST_CASE("docommand: the command table is the game's 37, in its order, with the labels its screen asks for") {
    CHECK(kCount == 37);
    CHECK(Index("None") == 0);
    CHECK(Index("Talk") == 1);
    CHECK(Index("OpenTreasureBox") == 6);
    CHECK(Index("Check") == 10);
    CHECK(Index("DiggingHoleTour") == 28);
    CHECK(Index("TalkOnRide") == 29);
    CHECK(Index("Dive") == 36);
    CHECK(std::string(LabelOf(1)) == "Talk");
    CHECK(std::string(LabelOf(Index("Lift"))) == "Have");   // ("Pick Up")
    CHECK(std::string(LabelOf(Index("OpenDoor"))) == "Open");
    CHECK(std::string(LabelOf(Index("OpenForEvent"))) == "Open");
    CHECK(std::string(LabelOf(Index("OpenShutter"))) == "Open");
    CHECK(std::string(LabelOf(Index("OpenChainLock"))) == "Open");
    CHECK(std::string(LabelOf(Index("CheckOnRide"))) == "Check");
    CHECK(std::string(LabelOf(Index("TalkOnRide"))) == "Talk");
    CHECK(LabelOf(0) == nullptr);
    CHECK(LabelOf(Index("UseBeansHole")) == nullptr);
    CHECK(LabelOf(Index("Climb")) == nullptr);
    CHECK(LabelOf(-1) == nullptr);
    CHECK(LabelOf(37) == nullptr);
    // (the Player's own set is the game's mask)
    for (int i = 0; i < kCount; i++) CHECK(kCommands[static_cast<std::size_t>(i)].player_set == (((kPlayerSetMask >> i) & 1u) != 0));
}

TEST_CASE("docommand: each Link's command word is read through its own action component") {
    Mem m;
    m.Link(0x90000000, 1);    // player 1 by a Kokiri: Talk
    m.Link(0x91000000, 0);    // player 2 next to nothing
    Miss why = Miss::none;
    CHECK(ReadCommand(0x90000000, m.Fn(), &why) == std::optional<int>(1));
    CHECK(why == Miss::none);
    CHECK(ReadCommand(0x91000000, m.Fn()) == std::optional<int>(0));
}

TEST_CASE("docommand: a chain that does not lead back to the Link, or a strange word, is not read") {
    Mem m;
    Miss why = Miss::none;
    CHECK_FALSE(ReadCommand(0, m.Fn(), &why));
    CHECK(why == Miss::no_actor);
    CHECK_FALSE(ReadCommand(0x90000000, m.Fn(), &why));
    CHECK(why == Miss::no_table);
    m.Link(0x90000000, 1, 0x12345678);
    CHECK_FALSE(ReadCommand(0x90000000, m.Fn(), &why));
    CHECK(why == Miss::not_its_actor);
    m.Link(0x90000000, 37);
    CHECK_FALSE(ReadCommand(0x90000000, m.Fn(), &why));
    CHECK(why == Miss::out_of_range);
    m.Link(0x90000000, 0xFFFFFFFFu);
    CHECK_FALSE(ReadCommand(0x90000000, m.Fn(), &why));
    CHECK(why == Miss::out_of_range);
    Mem n;
    n.q[0x90000000 + 0x270] = 0x5000;
    CHECK_FALSE(ReadCommand(0x90000000, n.Fn(), &why));
    CHECK(why == Miss::no_component);
    n.q[0x5000 + 0x358] = 0x6000;
    n.q[0x6000 + 0x18] = 0x90000000;
    CHECK_FALSE(ReadCommand(0x90000000, n.Fn(), &why));
    CHECK(why == Miss::no_word);
    CHECK_FALSE(ReadCommand(0x90000000, ReadFn{}, &why));
}

TEST_CASE("docommand: the game-wide gate, and fail-open when it does not read") {
    Mem m;
    const std::uint64_t main = 0x80020000;
    CHECK_FALSE(ReadGate(main, m.Fn()).has_value());
    m.q[main + 0x4e94840] = 0;
    CHECK(ReadGate(main, m.Fn()) == std::optional<bool>(false));
    m.q[main + 0x4e94840] = 0xA000;
    CHECK_FALSE(ReadGate(main, m.Fn()).has_value());
    m.q[0xA000 + 0x68] = 0;
    CHECK(ReadGate(main, m.Fn()) == std::optional<bool>(false));
    m.q[0xA000 + 0x68] = 1;
    CHECK(ReadGate(main, m.Fn()) == std::optional<bool>(true));
    CHECK_FALSE(ReadGate(0, m.Fn()).has_value());
}

TEST_CASE("docommand: what a player sees: none in an event or with the gate up, unknown when not read") {
    CHECK(PromptOf(false, false, 1) == 1);
    CHECK(PromptOf(true, false, 1) == 0);
    CHECK(PromptOf(false, true, 1) == 0);
    CHECK(PromptOf(false, false, std::nullopt) == kUnknown);
    CHECK(PromptOf(true, false, std::nullopt) == 0);
    CHECK(PromptOf(false, false, 0) == 0);
    CHECK(PromptOf(false, false, Index("UseBeansHole")) == 0);   // (the game's screen shows nothing for it)
    CHECK(PromptOf(false, false, Index("OpenDoor")) == Index("OpenDoor"));
    CHECK(PromptOf(false, false, Index("OpenForEvent")) == Index("OpenForEvent"));
    CHECK(PromptOf(true, true, Index("OpenForEvent")) == 0);
}

TEST_CASE("docommand: a prompt shows at once, and changes or goes only after two samples") {
    Steady s;
    CHECK(s.Step(0) == 0);
    CHECK(s.Step(1) == 1);        // (next to a Kokiri: at once)
    CHECK(s.Step(0) == 1);        // (one sample of nothing: kept)
    CHECK(s.Step(1) == 1);
    CHECK(s.Step(0) == 1);
    CHECK(s.Step(0) == 0);        // (two in a row: gone)
    CHECK(s.Step(10) == 10);
    CHECK(s.Step(6) == 10);       // (another prompt: after two)
    CHECK(s.Step(6) == 6);
    CHECK(s.Step(kUnknown) == kUnknown);   // (not read: at once, fail-open)
    CHECK(s.Step(1) == 1);        // (read again: at once)
    s.Reset();
    CHECK(s.Now() == 0);
}

TEST_CASE("docommand: a new prompt that reads with gaps still takes over (review S5)") {
    Steady s;
    CHECK(s.Step(10) == 10);          // Check
    CHECK(s.Step(6) == 10);           // Open, none, Open, none...: it used to stay Check for as long as it alternated
    CHECK(s.Step(0) == 6);            // (two samples away from Check: the real prompt seen in them)
    for (int i = 0; i < 20; i++) CHECK(s.Step(i % 2 == 0 ? 6 : 0) == 6);   // (and its own gaps never blink it)
    CHECK(s.Step(0) == 0);            // (two in a row of nothing: gone; the loop ended on one)
    // gap first, then the new prompt: the same
    CHECK(s.Step(10) == 10);
    CHECK(s.Step(0) == 10);
    CHECK(s.Step(6) == 6);
    // two different new prompts in a row: the later one
    CHECK(s.Step(1) == 6);
    CHECK(s.Step(10) == 10);
    // back to the shown one in between: nothing changes, and the count starts again
    CHECK(s.Step(6) == 10);
    CHECK(s.Step(10) == 10);
    CHECK(s.Step(6) == 10);
    CHECK(s.Step(10) == 10);
    CHECK(s.Step(0) == 10);
    CHECK(s.Step(0) == 0);            // (the 6 seen before the last 10 is forgotten)
}

TEST_CASE("docommand: the plan hides the game's prompt and draws each player's own (always)") {
    const Plan p = PlanFor(true, true, 1, 0);
    CHECK(p.hide_game);
    CHECK(p.p1 == 1);
    CHECK(p.p2 == 0);
    const Plan q = PlanFor(true, true, 0, 6);   // (she is at a chest, he is not: his half gets none of hers)
    CHECK(q.hide_game);
    CHECK(q.p1 == 0);
    CHECK(q.p2 == 6);
    const Plan both = PlanFor(true, true, 0, 0);
    CHECK(both.hide_game);
    CHECK(both.p1 == 0);
    CHECK(both.p2 == 0);
}

TEST_CASE("docommand: differ mode leaves the game's prompt while both are the same") {
    const Plan same = PlanFor(true, true, 1, 1, HideMode::differ);
    CHECK_FALSE(same.hide_game);
    CHECK(same.p1 == 0);
    CHECK(same.p2 == 1);
    const Plan none = PlanFor(true, true, 0, 0, HideMode::differ);
    CHECK_FALSE(none.hide_game);
    const Plan d = PlanFor(true, true, 1, 0, HideMode::differ);
    CHECK(d.hide_game);
    CHECK(d.p1 == 1);
    CHECK(HideModeOf(nullptr) == HideMode::always);
    CHECK(HideModeOf("always") == HideMode::always);
    CHECK(HideModeOf("0") == HideMode::differ);
    CHECK(HideModeOf("differ") == HideMode::differ);
}

TEST_CASE("docommand: fail-open: off, no art, or a command not read leaves the game's prompt") {
    CHECK(PlanFor(false, true, 1, 6) == Plan{});
    CHECK(PlanFor(true, false, 1, 6) == Plan{});
    const Plan u = PlanFor(true, true, kUnknown, 6);
    CHECK_FALSE(u.hide_game);
    CHECK(u.p1 == 0);
    CHECK(u.p2 == 6);   // (hers is still known: drawn in her half)
    const Plan v = PlanFor(true, true, 1, kUnknown);
    CHECK_FALSE(v.hide_game);
    CHECK(v.p2 == 0);
}

TEST_CASE("docommand: the board hides only the prompt screen, and only while fresh") {
    Board b;
    CHECK_FALSE(b.Get(1000));
    b.Set(PlanFor(true, true, 1, 36), 1000);
    const auto p = b.Get(1200);
    REQUIRE(p);
    CHECK(p->hide_game);
    CHECK(p->p1 == 1);
    CHECK(p->p2 == 36);
    CHECK(b.HidesGame(kDoCommand, 1200));
    CHECK_FALSE(b.HidesGame(0x84c05318, 1200));   // (CtrlGuide_00: the guides' own)
    CHECK_FALSE(b.HidesGame(kDoCommand, 2101));   // (stale: shown again)
    CHECK_FALSE(b.HidesGame(kDoCommand, 999));
    b.Clear();
    CHECK_FALSE(b.HidesGame(kDoCommand, 1200));
    b.Set(PlanFor(true, true, kUnknown, 0), 1000);
    CHECK_FALSE(b.HidesGame(kDoCommand, 1100));
}

TEST_CASE("docommand: the prompt lands where the game puts it on the full picture (sak13 go-castle-gate-kid)") {
    const auto l = Lay(kWhole, 1920, 1080, "Talk");
    REQUIRE(l);
    const float ax = l->face.x + l->face.w * 0.5f, ay = l->face.y + l->face.h * 0.5f;
    CHECK(ax == doctest::Approx(1077.0f).epsilon(0.002));
    CHECK(ay == doctest::Approx(910.0f).epsilon(0.002));
    CHECK(l->face.w == doctest::Approx(45.0f));            // (22.5 px round on the still)
    CHECK(l->text_x == doctest::Approx(1109.0f));          // ("Talk" from x 1109)
    CHECK(l->text_px == doctest::Approx(32.0f));
    CHECK(l->bar.x == doctest::Approx(ax - 46.5f));
    CHECK(l->bar.h == doctest::Approx(80.0f));
    CHECK(l->word == "Talk");
    // (the faint letters: X left, B right, Y above the cross, 40 px from its middle at 1077, 870)
    CHECK(l->faint[0].first == 'B');
    CHECK(l->faint[0].second.x + l->faint[0].second.w * 0.5f == doctest::Approx(1117.0f));
    CHECK(l->faint[1].second.x + l->faint[1].second.w * 0.5f == doctest::Approx(1037.0f));
    CHECK(l->faint[2].second.y + l->faint[2].second.h * 0.5f == doctest::Approx(830.0f));
}

TEST_CASE("docommand: side by side, each half's prompt is at the same place of its own half") {
    const auto a = Lay(kP1, 1920, 1080, "Talk"), b = Lay(kP2, 1920, 1080, "Open");
    REQUIRE(a);
    REQUIRE(b);
    CHECK(b->face.x - a->face.x == doctest::Approx(960.0f));
    CHECK(b->face.y == doctest::Approx(a->face.y));
    // (the HUD box at the bottom of the half: 960 x 540 at y 540, a quarter unit per pixel)
    CHECK(a->face.x + a->face.w * 0.5f == doctest::Approx(480.0f + 58.5f));
    CHECK(a->face.y + a->face.h * 0.5f == doctest::Approx(540.0f + 270.0f + 185.0f));
    CHECK(a->face.y + a->face.h < 1080.0f);
    CHECK(b->bar.x + b->bar.w <= 1920.0f);
    CHECK(a->bar.x + a->bar.w <= 960.0f);   // (nothing cut at the half's edge)
    CHECK(b->bar.x >= 960.0f);
}

TEST_CASE("docommand: a long word stretches the bar, a short one keeps the game's") {
    const auto s = Lay(kWhole, 1920, 1080, "Talk", FakeWidth);
    const auto l = Lay(kWhole, 1920, 1080, "Climb Down Now", FakeWidth);
    REQUIRE(s);
    REQUIRE(l);
    CHECK(s->bar.w == doctest::Approx(230.0f));
    CHECK(l->bar.w > s->bar.w);
    CHECK(l->bar.x + l->bar.w >= l->text_x + FakeWidth("Climb Down Now", l->text_px));
    CHECK_FALSE(Lay(kWhole, 1920, 1080, ""));
    CHECK_FALSE(Lay(Box{0, 0, 0, 0}, 1920, 1080, "Talk"));
}

TEST_CASE("docommand: switches") {
    CHECK(On(nullptr));
    CHECK_FALSE(On("0"));
    CHECK(GateOn(nullptr));
    CHECK_FALSE(GateOn("0"));
    CHECK(FaintOn("1"));
    CHECK(ProveOn(nullptr));
    CHECK_FALSE(ProveOn("0"));
    CHECK_FALSE(FaintOn("0"));
    CHECK(std::string(FaintFile('B')) == "key-b.png");
    CHECK(std::string(FaintFile('A')).empty());
    CHECK(std::string(NameOf(HideMode::always)) == "always");
    CHECK(std::string(NameOf(Miss::not_its_actor)).find("not this Link") != std::string::npos);
    CHECK(std::string(NameOfCommand(36)) == "Dive");
    CHECK(std::string(NameOfCommand(99)) == "?");
}

TEST_CASE("docommand: nothing is hidden until a command word was read as a real prompt once") {
    Proven proven;
    CHECK_FALSE(proven.Yes());
    CHECK_FALSE(proven.Step(std::nullopt, std::nullopt));
    CHECK_FALSE(proven.Step(0, 0));              // (no prompt: a word that is always 0 proves nothing)
    CHECK_FALSE(proven.Step(kCount, -3));        // (out of the game's 37)
    // not proven: the game's prompt stays, hers is still drawn when she has one
    CHECK(PlanFor(true, true, 0, 0, HideMode::always, proven.Yes()) == Plan{false, 0, 0});
    CHECK(PlanFor(true, true, 1, 0, HideMode::always, proven.Yes()) == Plan{false, 0, 0});
    CHECK(PlanFor(true, true, 0, 10, HideMode::always, proven.Yes()) == Plan{false, 0, 10});
    CHECK(proven.Step(std::nullopt, 1));         // (player 2 next to someone: Talk)
    CHECK(proven.Step(0, 0));                    // (for good)
    CHECK(PlanFor(true, true, 0, 0, HideMode::always, proven.Yes()) == Plan{true, 0, 0});
    CHECK(PlanFor(true, true, 1, 0, HideMode::always, proven.Yes()) == Plan{true, 1, 0});
    CHECK(PlanFor(true, true, 1, 10, HideMode::always, proven.Yes()) == Plan{true, 1, 10});
    // the default argument is the switch off: hidden from the start
    CHECK(PlanFor(true, true, 0, 0, HideMode::always) == Plan{true, 0, 0});
}

// ---- Review 1, B2: the fail-safe's draw side -------------------------------------------------------------------------
TEST_CASE("docommand: a draw side that has not looked yet hides nothing (review B2)") {
    Art art;
    CHECK(art.State() == Art::kNotLooked);
    CHECK_FALSE(art.Can(5000));
    CHECK_FALSE(art.CanP1(5000));
    CHECK(art.Why(5000) == Art::Lack::not_looked);
    // both players read, the word proven, a real prompt for player 1: still the game's own, and none drawn
    CHECK(PlanFor(true, art.Can(5000), 1, 0, HideMode::always, true, art.CanP1(5000)) == Plan{});
    CHECK(PlanFor(true, art.Can(5000), 1, 6, HideMode::differ, true, art.CanP1(5000)) == Plan{});
    Board b;
    b.Set(PlanFor(true, art.Can(5000), 1, 0, HideMode::always, true, art.CanP1(5000)), 5000);
    CHECK_FALSE(b.HidesGame(kDoCommand, 5001));
    // Keep (a whole-picture frame) never makes a yes
    art.Keep(5000);
    CHECK(art.State() == Art::kNotLooked);
    CHECK_FALSE(art.Can(5001));
}

TEST_CASE("docommand: only a fresh yes from the draw side hides the game's prompt") {
    Art art;
    art.Say(true, true, 1000);
    CHECK(art.State() == Art::kThere);
    CHECK(art.Can(1000));
    CHECK(art.CanP1(1500));
    CHECK(art.Why(1500) == Art::Lack::none);
    CHECK(PlanFor(true, art.Can(1500), 1, 0, HideMode::always, true, art.CanP1(1500)) == Plan{true, 1, 0});
    CHECK(art.Can(2000));
    // the draw side stopped coming (the HUD draw returns early for a reason of its own): a second later, nothing hidden
    CHECK_FALSE(art.Can(2001));
    CHECK_FALSE(art.CanP1(2001));
    CHECK(art.Why(2001) == Art::Lack::stale);
    CHECK(PlanFor(true, art.Can(2001), 1, 0, HideMode::always, true, art.CanP1(2001)) == Plan{});
    CHECK_FALSE(art.Can(999));   // (a clock that went back: not fresh)
    // it draws again
    art.Say(true, true, 3000);
    CHECK(art.Can(3100));
    // the picture goes whole for a long event: the draw side keeps the yes alive, so the first split sample hides
    for (std::int64_t t = 3016; t < 20000; t += 16) art.Keep(t);
    CHECK(art.CanP1(20100));
    CHECK(PlanFor(true, art.Can(20100), 1, 0, HideMode::always, true, art.CanP1(20100)) == Plan{true, 1, 0});
    art.Reset();
    CHECK(art.State() == Art::kNotLooked);
    CHECK_FALSE(art.Can(20100));
}

TEST_CASE("docommand: each early way out of the HUD draw takes the yes back at once (no look, no pack folder, no view)") {
    Art art;
    art.Say(true, true, 1000);
    REQUIRE(art.CanP1(1010));
    art.Say(false, true, 1016);          // (CoopLocalDoCommandDraw::Cannot: the next frame cannot draw)
    CHECK(art.State() == Art::kNone);
    CHECK_FALSE(art.Can(1016));
    CHECK(art.Why(1016) == Art::Lack::cannot);
    CHECK(PlanFor(true, art.Can(1016), 1, 6, HideMode::always, true, art.CanP1(1016)) == Plan{});
    art.Keep(1032);                      // (a whole-picture frame after it: still no)
    CHECK_FALSE(art.Can(1033));
    CHECK(art.State() == Art::kNone);
    // a pack without the prompt art from the start: said no on the first frame, never hidden
    Art none;
    none.Say(false, true, 50);
    CHECK_FALSE(none.Can(50));
    CHECK(PlanFor(true, none.Can(60), 1, 0, HideMode::always, true, none.CanP1(60)) == Plan{});
    CHECK(std::string(Art::NameOf(Art::Lack::cannot)).find("cannot draw") != std::string::npos);
    CHECK(std::string(Art::NameOf(Art::Lack::none)).empty());
}

TEST_CASE("docommand: no view for player 1: his prompt stays the game's, hers is still drawn") {
    Art art;
    art.Say(true, false, 1000);
    CHECK(art.State() == Art::kP2Only);
    CHECK(art.Can(1100));
    CHECK_FALSE(art.CanP1(1100));
    CHECK(art.Why(1100) == Art::Lack::no_p1);
    CHECK(PlanFor(true, art.Can(1100), 1, 6, HideMode::always, true, art.CanP1(1100)) == Plan{false, 0, 6});
    CHECK(PlanFor(true, true, 1, 6, HideMode::differ, true, false) == Plan{false, 0, 6});
    CHECK(PlanFor(true, true, 1, 6, HideMode::always, true, true) == Plan{true, 1, 6});
    art.Keep(1900);                      // (a yes of either kind is kept alive)
    CHECK(art.Can(2800));
    CHECK_FALSE(art.CanP1(2800));
}

TEST_CASE("docommand: a prompt of player 1's that the pack has no word for stays the game's (review S2)") {
    // the 18 words of the pack's docommand.json (from the game's DoCommand_00.msbt)
    const std::vector<std::string> pack{"BringAlong", "Check", "Crawl", "DiggingHoleTour", "Dive", "FatalBlow", "Grab",
                                        "GrabForPushOnly", "GrabSword", "Hang", "Have", "Open", "PullOut", "PutIn", "Ride",
                                        "Take", "Talk", "Touch"};
    const std::uint64_t mask = MaskOf([&pack](const char* label) {
        for (const std::string& w : pack)
            if (w == label) return true;
        return false;
    });
    std::vector<std::string> wordless;
    for (int c = 1; c < kCount; c++)
        if (LabelOf(c) != nullptr && !HasWord(c, mask)) wordless.push_back(NameOfCommand(c));
    CHECK(wordless == std::vector<std::string>{"Awake", "PickUp", "Sleep", "Buy", "Catch", "Rematch"});
    CHECK(HasWord(Index("Talk"), mask));
    CHECK(HasWord(Index("OpenDoor"), mask));       // (label Open)
    CHECK(HasWord(Index("OpenForEvent"), mask));
    CHECK(HasWord(Index("Lift"), mask));           // (label Have)
    CHECK_FALSE(HasWord(0, mask));
    CHECK_FALSE(HasWord(Index("Climb"), mask));    // (no label at all: the game shows none, PromptOf makes it none)
    CHECK_FALSE(HasWord(-1, mask));
    CHECK_FALSE(HasWord(64, mask));
    CHECK_FALSE(HasWord(Index("Talk"), 0));        // (the draw side has not read the pack yet)
    CHECK(MaskOf({}) == 0);
    // player 1 at a shop item (Buy): not hidden, the game's own prompt as in RC2; hers still drawn
    CHECK(P1ForPlan(Index("Buy"), mask) == kUnknown);
    CHECK(P1ForPlan(Index("Talk"), mask) == Index("Talk"));
    CHECK(P1ForPlan(0, mask) == 0);
    CHECK(P1ForPlan(kUnknown, mask) == kUnknown);
    CHECK(PlanFor(true, true, P1ForPlan(Index("Buy"), mask), 1) == Plan{false, 0, 1});
    CHECK(PlanFor(true, true, P1ForPlan(Index("Talk"), mask), Index("Buy")) == Plan{true, 1, Index("Buy")});
}

TEST_CASE("docommand: the switch names are the prompt's own and the routing's, never the view manager's") {
    CHECK(std::string(kSwitch) == "LICHII_COOP_LOCAL_DOCMD");
    CHECK(std::string(kRouteMaster) == "LICHII_COOP_LOCAL_UIROUTE");
    CHECK(std::string(kRouteSwitch) == "LICHII_COOP_LOCAL_UIROUTE_DOCMD");
    CHECK(std::string(kRouteMaster) != "LICHII_COOP_LOCAL_ROUTE");
}
