// Tests for split screen's per-player d-pad up / down hotkey (lichii/hook/coop_local_hotkey_p2.h, ledger B091).
// Credit: ChaoticSPARTAN1.
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_hotkey_p2.h"

namespace {

using namespace CoopLocalHotkeyP2;

constexpr const char* kBunny = "Armor_Child_Mask_Bunny";
constexpr const char* kKeaton = "Armor_Child_Mask_Keaton";
constexpr const char* kIron = "Armor_Adult_HeavyBoot";
constexpr const char* kHover = "Armor_Adult_HoverBoot";
constexpr std::uint64_t kLeft = 1ull << 12, kA = 1ull << 0;

Switches Env(std::map<std::string, std::string> vars) {
    return Switches::FromEnv([vars](const char* n) -> const char* {
        const auto it = vars.find(n);
        return it == vars.end() ? nullptr : it->second.c_str();
    });
}

bool Has(const std::vector<std::string>& notes, const std::string& part) {
    for (const std::string& n : notes)
        if (n.find(part) != std::string::npos) return true;
    return false;
}

struct Rig {
    Live live;
    Live::In in;
    std::vector<std::string> notes;
    Live::Out last;
    explicit Rig(Switches sw = {}) : live(sw) {
        in.local = true, in.split = true, in.p1_pad = true;
        in.seat[0].in_play = true, in.seat[0].pad = true;
        in.shared = Shared{"", "", "", ""};
        live.SetGameBits(1u << 17, 1u << 19);
    }
    void Step(int n = 1) {
        for (int i = 0; i < n; i++) {
            last = live.Step(in);
            for (auto& s : last.notes) notes.push_back(s);
        }
    }
    // Player 2 presses and lets go.
    void P2(std::uint64_t b) {
        in.seat[0].buttons = b;
        Step();
        in.seat[0].buttons = 0;
        Step();
    }
    void P1(std::uint64_t b) {
        in.p1 = b, in.p1_pad = true;
        Step();
        in.p1 = 0;
        Step();
    }
};

}  // namespace

TEST_CASE("hotkeys: the switches, own by default, each one off on its own") {
    const Switches d = Env({});
    CHECK(d.mode == Mode::own);
    CHECK(d.block);
    CHECK(d.puppet);
    CHECK(d.lines);
    CHECK_FALSE(d.game_up.has_value());
    CHECK(Env({{"LICHII_COOP_LOCAL_HOTKEY_P2", "0"}}).mode == Mode::off);
    CHECK(Env({{"LICHII_COOP_LOCAL_HOTKEY_P2", "probe"}}).mode == Mode::probe);
    CHECK(Env({{"LICHII_COOP_LOCAL_HOTKEY_P2", "1"}}).mode == Mode::own);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HOTKEY_BLOCK", "0"}}).block);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HOTKEY_PUPPET", "0"}}).puppet);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HOTKEY_PROBE", "0"}}).lines);
    const Switches g = Env({{"LICHII_COOP_LOCAL_HOTKEY_GAME_UP", "0x20000"}, {"LICHII_COOP_LOCAL_HOTKEY_GAME_DOWN", "npad"}});
    REQUIRE(g.game_up.has_value());
    CHECK(g.game_up->mask == 0x20000u);
    CHECK_FALSE(g.game_down.has_value());   // (the Npad bit is never the game's here)
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HOTKEY_GAME_UP", "B"}}).game_up.has_value());
}

TEST_CASE("hotkeys: masks and boots by name") {
    CHECK(IsMask(kBunny));
    CHECK(IsMask(kKeaton));
    CHECK_FALSE(IsMask("Armor_Child_Mask_"));
    CHECK_FALSE(IsMask(kIron));
    CHECK(IsBoot(kIron));
    CHECK(IsBoot(kHover));
    CHECK_FALSE(IsBoot("Armor_Adult_Zora"));
    CHECK(IsChangeCommand("MaskChange"));
    CHECK(IsChangeCommand("BootsChange"));
    CHECK_FALSE(IsChangeCommand("Wait"));
}

TEST_CASE("hotkeys: the slot's piece, the String64s first, then the worn flag, then the last one seen") {
    SlotMemo m;
    CHECK_FALSE(m.Seen());
    CHECK(m.Up().empty());
    m.See({kKeaton, "", "", ""});
    CHECK(m.Seen());
    CHECK(m.Up() == kKeaton);
    m.See({"", "", "", ""});   // (taken off: remembered)
    CHECK(m.Up() == kKeaton);
    m.See({kKeaton, "", kBunny, ""});   // (a String64 names a mask: it wins)
    CHECK(m.Up() == kBunny);
    m.See({"", kHover, "", kIron});
    CHECK(m.Down() == kIron);
    CHECK(m.Up() == kBunny);   // (the last mask seen)
    m.See({"", "", kIron, ""});
    CHECK(m.Up() == kBunny);   // (boots never fill the up slot)
    m.Forget();
    CHECK(m.Up().empty());
    CHECK(m.Down().empty());
}

TEST_CASE("hotkeys: player 2's d-pad up puts the slot's mask on HER and takes it off again, player 1 untouched") {
    Rig r;
    r.in.shared = Shared{kBunny, "", "", ""};   // (player 1 wears the hood: the slot holds it)
    r.Step();
    r.P2(kUp);
    CHECK(r.live.Of(1).head == kBunny);
    CHECK(r.live.Of(1).boots.empty());
    CHECK(Has(r.notes, "player 2's d-pad up: she puts on 'Armor_Child_Mask_Bunny' (her own"));
    CHECK(r.live.Of(0) == Own{});   // (player 1 has no own state: his is the game's)
    r.in.shared = Shared{"", "", "", ""};       // (player 1 takes his off: hers stays)
    r.Step();
    CHECK(r.live.Of(1).head == kBunny);
    r.P2(kUp);
    CHECK(r.live.Of(1).head.empty());
    CHECK(Has(r.notes, "she takes off 'Armor_Child_Mask_Bunny'"));
    // held: one press is one change
    r.in.seat[0].buttons = kUp;
    r.Step(5);
    CHECK(r.live.Of(1).head == kBunny);
}

TEST_CASE("hotkeys: an adult's d-pad down is her boots, her d-pad up nothing, a kid's d-pad down nothing") {
    Rig r;
    r.in.adult = true;
    r.in.shared = Shared{"", "", "", kIron};
    r.Step();
    r.P2(kUp);
    CHECK(r.live.Of(1).head.empty());
    CHECK(Has(r.notes, "masks are a kid's"));
    r.P2(kDown);
    CHECK(r.live.Of(1).boots == kIron);
    r.P2(kDown);
    CHECK(r.live.Of(1).boots.empty());
    Rig kid;
    kid.in.shared = Shared{"", kIron, "", ""};
    kid.Step();
    kid.P2(kDown);
    CHECK(kid.live.Of(1).boots.empty());
    CHECK(Has(kid.notes, "boots are an adult's"));
}

TEST_CASE("hotkeys: nothing known for her slot, nothing put on, said") {
    Rig r;
    r.Step();
    r.P2(kUp);
    CHECK(r.live.Of(1).head.empty());
    CHECK(Has(r.notes, "no mask known for the up slot yet"));
}

TEST_CASE("hotkeys: her press changes nothing while not split, in a menu, a quick swap or her Ocarina") {
    for (int c = 0; c < 4; c++) {
        Rig r;
        r.in.shared = Shared{kKeaton, "", "", ""};
        r.Step();
        if (c == 0) r.in.split = false;
        if (c == 1) r.in.merge = true;
        if (c == 2) r.in.qs_owner = 0;
        if (c == 3) r.in.oc_owner = 1;
        r.P2(kUp);
        CHECK(r.live.Of(1).head.empty());
    }
    // another player's Ocarina is not hers
    Rig r;
    r.in.shared = Shared{kKeaton, "", "", ""};
    r.in.oc_owner = 2;
    r.Step();
    r.P2(kUp);
    CHECK(r.live.Of(1).head == kKeaton);
}

TEST_CASE("hotkeys: player 1's own press never changes hers, and other d-pad buttons are not hotkeys") {
    Rig r;
    r.in.shared = Shared{kKeaton, "", "", ""};
    r.Step();
    r.P1(kUp);
    r.P1(kDown);
    CHECK(r.live.Of(1) == Own{});
    r.P2(kLeft);
    r.P2(kA);
    CHECK(r.live.Of(1) == Own{});
}

TEST_CASE("hotkeys: the strip keeps her d-pad up and down from her Player only while she is in play, own mode, block on") {
    Rig r;
    r.Step();
    CHECK(r.last.strip[1] == ((1u << 17) | (1u << 19)));
    CHECK(r.last.strip[0] == 0u);   // (player 1 is never stripped)
    CHECK(r.last.strip[2] == 0u);   // (no third player)
    CHECK(Has(r.notes, "player 2's Player reads her pad without the game's bits 0xa0000"));
    r.in.seat[0].in_play = false;
    r.Step();
    CHECK(r.last.strip[1] == 0u);
    for (const char* mode : {"probe", "0"}) {
        Rig p(Env({{"LICHII_COOP_LOCAL_HOTKEY_P2", mode}}));
        p.Step();
        CHECK(p.last.strip[1] == 0u);
    }
    Rig nb(Env({{"LICHII_COOP_LOCAL_HOTKEY_BLOCK", "0"}}));
    nb.in.shared = Shared{kKeaton, "", "", ""};
    nb.Step();
    CHECK(nb.last.strip[1] == 0u);
    nb.P2(kUp);
    CHECK(nb.live.Of(1).head == kKeaton);   // (her own state is kept even so)
}

TEST_CASE("hotkeys: a game bit not read yet is not stripped and is said") {
    Rig r;
    r.live.SetGameBits(0, 1u << 19);
    r.Step();
    CHECK(r.last.strip[1] == (1u << 19));
    CHECK(Has(r.notes, "player 2's d-pad up is NOT kept from her Player yet"));
    r.live.SetGameBits(1u << 17, 1u << 19);
    r.Step();
    CHECK(r.last.strip[1] == ((1u << 17) | (1u << 19)));
}

TEST_CASE("hotkeys: the game bit, the switch's or a learned one inside the cross only") {
    CHECK(GameBit(std::nullopt, -1) == 0u);
    CHECK(GameBit(std::nullopt, 17) == (1u << 17));
    CHECK(GameBit(std::nullopt, 2) == 0u);    // (ZL: never a d-pad)
    CHECK(GameBit(std::nullopt, 40) == 0u);
    CHECK(GameBit(CoopUnequipPad::GameBits{false, 0x40000}, -1) == 0x40000u);
    CHECK(GameBit(CoopUnequipPad::GameBits{false, 0x40000}, 17) == 0x40000u);
}

TEST_CASE("hotkeys: the shared learner reads the d-pad's game bits from a pad beside its controller words") {
    CoopUnequipPad::BitLearner bits;
    // (the glue feeds the d-pad up / down only and the cross bits only; up is the controller's bit 17 here)
    for (int press = 0; press < 4; press++) {
        for (int f = 0; f < 8; f++) bits.See(1, kUp, 0, (1u << 17) & kCross);
        for (int f = 0; f < 12; f++) bits.See(1, 0, 0, 0);
    }
    CHECK(bits.Bit(kUpButton) == 17);
    CHECK(GameBit(std::nullopt, bits.Bit(kUpButton)) == (1u << 17));
    CHECK(bits.Bit(kDownButton) == -1);
}

TEST_CASE("hotkeys: growing up takes her mask off, going back takes her boots off, leaving forgets") {
    Rig r;
    r.in.shared = Shared{kKeaton, "", "", ""};
    r.Step();
    r.P2(kUp);
    REQUIRE(r.live.Of(1).head == kKeaton);
    r.in.adult = true;
    r.Step();
    CHECK(r.live.Of(1).head.empty());
    CHECK(Has(r.notes, "is grown up now: her 'Armor_Child_Mask_Keaton' comes off"));
    r.in.shared = Shared{"", kHover, "", ""};
    r.Step();
    r.P2(kDown);
    REQUIRE(r.live.Of(1).boots == kHover);
    r.in.adult = false;
    r.Step();
    CHECK(r.live.Of(1).boots.empty());
    r.in.shared = Shared{kKeaton, "", "", ""};
    r.Step();
    r.P2(kUp);
    REQUIRE(r.live.Of(1).head == kKeaton);
    r.in.seat[0].listed = false, r.in.seat[0].in_play = false;   // (her seat no longer asked for: Seats() lacks it)
    r.Step();
    CHECK(r.live.Of(1) == Own{});
    CHECK(Has(r.notes, "player 2 left"));
    CHECK_FALSE(r.live.Dresses(1));
    r.in.seat[0].listed = true, r.in.seat[0].in_play = true;
    r.P2(kUp);
    REQUIRE(r.live.Of(1).head == kKeaton);
    r.in.local = false;
    r.Step();
    CHECK(r.live.Of(1) == Own{});
    CHECK_FALSE(r.live.Dresses(1));
    CHECK(r.last.strip[1] == 0u);
}

TEST_CASE("hotkeys: her puppet is dressed only in own mode with the puppet switch") {
    Rig r;
    CHECK_FALSE(r.live.Dresses(1));   // (not stepped yet)
    r.Step();
    CHECK(r.live.Dresses(1));
    CHECK_FALSE(r.live.Dresses(0));
    Rig np(Env({{"LICHII_COOP_LOCAL_HOTKEY_PUPPET", "0"}}));
    np.Step();
    CHECK_FALSE(np.live.Dresses(1));
    Rig pr(Env({{"LICHII_COOP_LOCAL_HOTKEY_P2", "probe"}}));
    pr.Step();
    CHECK_FALSE(pr.live.Dresses(1));
    // the dress itself: head and boots slots of the puppet's gear, nothing else
    std::array<std::optional<std::string>, 13> gear{};
    gear[0] = "Weapon_Sword_Kokiri";
    gear[2] = kKeaton;   // (the save's flag: player 1's)
    gear[4] = kIron;
    Dress(gear, Own{kBunny, ""});
    CHECK(gear[0] == std::optional<std::string>("Weapon_Sword_Kokiri"));
    CHECK(gear[2] == std::optional<std::string>(kBunny));
    CHECK(gear[4] == std::optional<std::string>(""));
    // through the board
    std::array<std::optional<Own>, kSeats> d{};
    d[1] = Own{"", kHover};
    TheBoard().Set(d);
    DressSeat(1, gear);
    CHECK(gear[2] == std::optional<std::string>(""));
    CHECK(gear[4] == std::optional<std::string>(kHover));
    gear[2] = kKeaton;
    DressSeat(2, gear);   // (no entry for player 3: left as it was)
    CHECK(gear[2] == std::optional<std::string>(kKeaton));
    TheBoard().Set({});
    DressSeat(1, gear);
    CHECK(gear[2] == std::optional<std::string>(kKeaton));
}

TEST_CASE("hotkeys: the probe names player 1's Link when his Link plays the change after her press") {
    Rig r;
    r.live.SetGameBits(0, 0);   // (not read yet: not blocked)
    r.in.shared = Shared{"", "", "", ""};
    r.in.look.p1_anim = "Wait";
    r.in.look.anim[0] = "Wait";
    r.in.look.shared = r.in.shared;
    r.Step();
    r.in.seat[0].buttons = kUp;
    CHECK(r.live.NeedsLook(r.in));
    r.Step();
    r.in.seat[0].buttons = 0;
    CHECK(r.live.Watching());
    r.Step(3);
    r.in.look.p1_anim = "MaskChange";
    r.in.look.shared = Shared{kBunny, "", "", ""};
    r.Step(kProbeFrames);
    CHECK_FALSE(r.live.Watching());
    CHECK(Has(r.notes, "hotkey probe: player 2's d-pad up (kid, NOT blocked"));
    CHECK(Has(r.notes, "player 1's Link 'MaskChange' at +5 (was 'Wait')"));
    CHECK(Has(r.notes, "player 2's Player no mask / boots command (was 'Wait')"));
    CHECK(Has(r.notes, "EquipHeadArmor '' -> 'Armor_Child_Mask_Bunny' at +5"));
    CHECK(Has(r.notes, "=> the game acted on PLAYER 1's Link (B091 as feared)"));
}

TEST_CASE("hotkeys: the probe names her own Player, the flag alone, nothing, and player 1's reference") {
    const auto run = [](int seat, const char* p1_anim, const char* her_anim, bool flag, bool bits) {
        Rig r;
        r.live.SetGameBits(bits ? 1u << 17 : 0, bits ? 1u << 19 : 0);
        r.in.look.p1_anim = "Wait", r.in.look.anim[0] = "Walk";
        r.in.look.shared = Shared{"", "", "", ""};
        r.Step();
        if (seat == 0) r.in.p1 = kUp;
        else r.in.seat[0].buttons = kUp;
        r.Step();
        r.in.p1 = 0, r.in.seat[0].buttons = 0;
        r.in.look.p1_anim = p1_anim, r.in.look.anim[0] = her_anim;
        if (flag) r.in.look.shared = Shared{kKeaton, "", "", ""};
        r.Step(kProbeFrames + 1);
        return r.notes;
    };
    CHECK(Has(run(1, "Wait", "MaskChange", false, false), "=> the game acted on her own Player"));
    CHECK(Has(run(1, "MaskChange", "MaskChange", false, false), "=> the game acted on BOTH Players"));
    CHECK(Has(run(1, "Wait", "Walk", true, false), "=> the shared flag changed (both characters follow it)"));
    CHECK(Has(run(1, "Wait", "Walk", false, true), "=> nothing reached the game (blocked, as wanted)"));
    CHECK(Has(run(1, "Wait", "Walk", false, true), "kept from her Player's read"));
    CHECK(Has(run(1, "Wait", "Walk", false, false), "=> nothing seen"));
    const auto ref = run(0, "MaskChange", "Walk", true, true);
    CHECK(Has(ref, "player 1's d-pad up (kid, the game's own: reference): player 1's Link 'MaskChange'"));
    CHECK(Has(ref, "=> the game's own d-pad works on player 1 (reference)"));
}

TEST_CASE("hotkeys: one watch at a time, a capped number of probe lines, none with the probe switch off") {
    Rig r;
    r.in.look.shared = Shared{"", "", "", ""};
    r.Step();
    r.P2(kUp);
    r.P2(kUp);   // (inside the first watch)
    r.Step(kProbeFrames);
    CHECK(Has(r.notes, "1 more press(es) in the watch"));
    int lines = 0;
    for (int i = 0; i < kProbeLines + 5; i++) {
        r.P2(kDown);
        r.Step(kProbeFrames);
    }
    for (const std::string& n : r.notes) lines += n.rfind("hotkey probe:", 0) == 0;
    CHECK(lines == kProbeLines);
    Rig off(Env({{"LICHII_COOP_LOCAL_HOTKEY_PROBE", "0"}}));
    off.in.seat[0].buttons = kUp;
    CHECK_FALSE(off.live.NeedsLook(off.in));
    off.Step();
    off.Step(kProbeFrames + 2);
    for (const std::string& n : off.notes) CHECK(n.rfind("hotkey probe:", 0) != 0);
}

TEST_CASE("hotkeys: the strip at the Link sites takes her bits out of her controller and puts them back") {
    struct Players {
        int Of(std::uint64_t actor) const { return actor == 0x5000 ? 1 : 0; }
    } players;
    std::map<std::uint64_t, std::uint64_t> mem;
    mem[0x100 + CoopUnequipPad::kComponentActor] = 0x5000;   // her Player's input component
    mem[0x200 + CoopUnequipPad::kComponentActor] = 0x6000;   // player 1's
    for (std::uint64_t w : CoopUnequipPad::kWords) mem[0x9000 + w] = (1u << 17) | (1u << 16) | 0x2u;   // her controller
    for (std::uint64_t w : CoopUnequipPad::kWords) mem[0x8000 + w] = (1u << 17) | 0x2u;                // controller 0
    const auto read = [&](std::uint64_t a, void* out, std::size_t n) {
        const auto it = mem.find(a);
        if (it == mem.end()) return false;
        std::memcpy(out, &it->second, n);
        return true;
    };
    const auto write = [&](std::uint64_t a, const void* in, std::size_t n) {
        std::uint64_t v = 0;
        std::memcpy(&v, in, n);
        mem[a] = v;
        return true;
    };
    CoopUnequipPad::Strip& strip = TheStrip();
    strip.SetMask(1, (1u << 17) | (1u << 19));
    OnLinkSite(0, 0x100, 0x9000, 0x8000, players, read, write);
    for (std::uint64_t w : CoopUnequipPad::kWords) CHECK(mem[0x9000 + w] == ((1u << 16) | 0x2u));   // (left, B kept)
    OnLinkSite(1, 0x100, 0x9000, 0x8000, players, read, write);
    for (std::uint64_t w : CoopUnequipPad::kWords) CHECK(mem[0x9000 + w] == ((1u << 17) | (1u << 16) | 0x2u));
    // player 1's read and the controller the game loaded are never written
    OnLinkSite(0, 0x200, 0x8000, 0x8000, players, read, write);
    OnLinkSite(0, 0x100, 0x8000, 0x8000, players, read, write);
    for (std::uint64_t w : CoopUnequipPad::kWords) CHECK(mem[0x8000 + w] == ((1u << 17) | 0x2u));
    OnLinkSite(1, 0x100, 0x8000, 0x8000, players, read, write);
    // with nothing kept nothing is read
    strip.SetMask(1, 0);
    mem.erase(0x100 + CoopUnequipPad::kComponentActor);
    OnLinkSite(0, 0x100, 0x9000, 0x8000, players, read, write);
    for (std::uint64_t w : CoopUnequipPad::kWords) CHECK(mem[0x9000 + w] == ((1u << 17) | (1u << 16) | 0x2u));
}

// ---- review round 2 (REVIEW.md B1, B2) ---------------------------------------------------------------------------

TEST_CASE("hotkeys: her Player made again at a door (actor 0 for some frames) keeps her mask, the slot and her dress") {
    Rig r;
    r.in.seat[0].listed = true;
    r.in.shared = Shared{kBunny, "", "", ""};
    r.Step();
    r.P2(kUp);
    REQUIRE(r.live.Of(1).head == kBunny);
    const std::size_t before = r.notes.size();
    r.in.seat[0].in_play = false, r.in.seat[0].pad = false;   // (the glue: SeatNow::actor 0 "while it is being made")
    r.in.shared = Shared{"", "", "", ""};                     // (player 1 took his off meanwhile)
    r.Step(30);
    CHECK(r.last.strip[1] == 0u);           // (no Player of hers to read: nothing taken out)
    CHECK(r.live.Of(1).head == kBunny);     // (kept)
    CHECK(r.live.Dresses(1));               // (her puppet keeps her own pieces, never the shared flag's)
    r.in.seat[0].in_play = true, r.in.seat[0].pad = true;
    r.Step();
    CHECK(r.last.strip[1] == ((1u << 17) | (1u << 19)));
    CHECK(r.live.Of(1).head == kBunny);
    for (std::size_t i = before; i < r.notes.size(); i++) {   // (a zone change costs no line)
        CHECK(r.notes[i].find("forgotten") == std::string::npos);
        CHECK(r.notes[i].find("reads her pad without") == std::string::npos);
    }
    r.P2(kUp);   // (her next press takes it off: the memo and her state were kept)
    CHECK(r.live.Of(1).head.empty());
    CHECK(Has(r.notes, "she takes off 'Armor_Child_Mask_Bunny'"));
}

TEST_CASE("hotkeys: frames with player 1's Player unread (a load) keep her pieces and the slot memo, lift the strip") {
    Rig r;
    r.in.seat[0].listed = true;
    r.in.shared = Shared{"", "", kBunny, ""};   // (the hood only in the slot's String64)
    r.Step();
    r.P2(kUp);
    REQUIRE(r.live.Of(1).head == kBunny);
    r.P2(kUp);
    REQUIRE(r.live.Of(1).head.empty());
    const std::size_t before = r.notes.size();
    // the glue in a gap: in.game false, only `listed` read (no Player, no pad, no flags)
    Live::In gap;
    gap.local = true, gap.game = false;
    gap.seat[0].listed = true;
    const Live::In back = r.in;
    r.in = gap;
    r.Step(40);
    CHECK(r.last.strip[1] == 0u);
    CHECK(r.live.Dresses(1));
    CHECK(r.live.Slots().Up() == kBunny);   // (the slot memo kept)
    CHECK(r.notes.size() == before);        // (no line at all)
    r.in = back;
    r.in.shared = Shared{"", "", "", ""};   // (after the load the String64 reads empty: the memo still knows the hood)
    r.Step();
    CHECK(r.last.strip[1] == ((1u << 17) | (1u << 19)));
    r.P2(kUp);
    CHECK(r.live.Of(1).head == kBunny);
    CHECK_FALSE(Has(r.notes, "no mask known"));
    // and with her hood on over a load, it is still on after it
    r.in = gap;
    r.Step(40);
    r.in = back;
    r.Step();
    CHECK(r.live.Of(1).head == kBunny);
    CHECK_FALSE(Has(r.notes, "forgotten"));
}

TEST_CASE("hotkeys: a press held while her Player is made again is not a new press, a seat that leaves in a load is forgotten") {
    Rig r;
    r.in.seat[0].listed = true;
    r.in.shared = Shared{kKeaton, "", "", ""};
    r.Step();
    r.in.seat[0].buttons = kUp;   // (pressed, held through the door)
    r.Step();
    REQUIRE(r.live.Of(1).head == kKeaton);
    r.in.seat[0].in_play = false, r.in.seat[0].pad = false;
    r.Step(10);
    r.in.seat[0].in_play = true, r.in.seat[0].pad = true;   // (still held)
    r.Step(3);
    CHECK(r.live.Of(1).head == kKeaton);   // (not toggled off by the same held press)
    r.in.seat[0].buttons = 0;
    r.Step();
    // she leaves during a load: forgotten then, and said
    Live::In gap;
    gap.local = true, gap.game = false;   // (Seats() does not list her any more)
    r.in = gap;
    r.Step();
    CHECK(r.live.Of(1) == Own{});
    CHECK(Has(r.notes, "player 2 left: her own pieces forgotten"));
    CHECK_FALSE(r.live.Dresses(1));
}

TEST_CASE("hotkeys: growing up during a load takes her mask off after it, no extra player asked for forgets all") {
    Rig r;
    r.in.seat[0].listed = true;
    r.in.shared = Shared{kKeaton, "", "", ""};
    r.Step();
    r.P2(kUp);
    REQUIRE(r.live.Of(1).head == kKeaton);
    Live::In gap;
    gap.local = true, gap.game = false, gap.adult = true;   // (the Master Sword's load)
    gap.seat[0].listed = true;
    const Live::In back = r.in;
    r.in = gap;
    r.Step(5);
    CHECK(r.live.Of(1).head == kKeaton);   // (nothing decided in the gap)
    r.in = back;
    r.in.adult = true;
    r.Step();
    CHECK(r.live.Of(1).head.empty());
    CHECK(Has(r.notes, "is grown up now: her 'Armor_Child_Mask_Keaton' comes off"));
    // no seat asked for at all: everything goes
    r.in = back;
    r.Step();
    r.P2(kUp);
    REQUIRE(r.live.Of(1).head == kKeaton);
    r.in.local = false;
    r.Step();
    CHECK(r.live.Of(1) == Own{});
    CHECK(Has(r.notes, "no extra player asked for: each seat's own pieces forgotten"));
    CHECK(r.live.Slots().Up().empty());
}

TEST_CASE("hotkeys: probe mode never says blocked, own mode does, with the same bits learned (review round 2 B2)") {
    const auto run = [](const char* mode) {
        Rig r(Env({{"LICHII_COOP_LOCAL_HOTKEY_P2", mode}}));
        r.live.SetGameBits(1u << 17, 1u << 19);   // (both learned)
        r.in.look.p1_anim = "Wait", r.in.look.anim[0] = "Wait";
        r.in.look.shared = Shared{"", "", "", ""};
        r.Step();
        r.in.seat[0].buttons = kUp;
        r.Step();
        CHECK(r.last.strip[1] == (std::string(mode) == "own" ? ((1u << 17) | (1u << 19)) : 0u));
        r.in.seat[0].buttons = 0;
        r.Step(kProbeFrames + 1);
        return r.notes;
    };
    const auto probe = run("probe");
    CHECK(Has(probe, "hotkey probe: player 2's d-pad up (kid, NOT blocked)"));
    CHECK(Has(probe, "=> nothing seen"));
    CHECK_FALSE(Has(probe, "kept from her Player's read"));
    CHECK_FALSE(Has(probe, "blocked, as wanted"));
    const auto own = run("own");
    CHECK(Has(own, "kept from her Player's read"));
    CHECK(Has(own, "=> nothing reached the game (blocked, as wanted)"));
    // block switch off in own mode: not blocked either
    Rig nb(Env({{"LICHII_COOP_LOCAL_HOTKEY_BLOCK", "0"}}));
    nb.in.look.shared = Shared{"", "", "", ""};
    nb.Step();
    nb.P2(kUp);
    nb.Step(kProbeFrames);
    CHECK(Has(nb.notes, "(kid, NOT blocked"));
    CHECK_FALSE(Has(nb.notes, "blocked, as wanted"));
}

TEST_CASE("hotkeys: a watch over a load waits, does not count the load's frames and says so") {
    Rig r;
    r.in.seat[0].listed = true;
    r.in.look.p1_anim = "Wait", r.in.look.anim[0] = "Wait";
    r.in.look.shared = Shared{"", "", "", ""};
    r.Step();
    r.in.seat[0].buttons = kUp;
    r.Step();
    r.in.seat[0].buttons = 0;
    REQUIRE(r.live.Watching());
    Live::In gap;
    gap.local = true, gap.game = false;
    gap.seat[0].listed = true;
    const Live::In back = r.in;
    r.in = gap;
    r.Step(kProbeFrames * 2);
    CHECK(r.live.Watching());   // (the load's frames are not the watch's)
    r.in = back;
    r.Step(kProbeFrames);
    CHECK_FALSE(r.live.Watching());
    CHECK(Has(r.notes, "a load inside the watch (180 frames without player 1's Player, not counted)"));
}
