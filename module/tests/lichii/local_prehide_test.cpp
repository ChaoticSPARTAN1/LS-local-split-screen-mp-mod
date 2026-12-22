// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: an extra player's own Link kept out of sight until they can be seen as who they play
// (lichii/hook/coop_local_prehide.h and coop_local_prehide_game.h, rc2-auto-14): the switches, one seat's plan, the
// writes, and the Director's frame together with coop_local_saria.cpp's own hide. Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "coop_local_prehide_game.h"

namespace {

namespace P = CoopLocalPrehide;
namespace S = CoopLocalSaria;

class Memory : public CoopPuppet::Guest {
public:
    void Map(std::uint64_t address, std::size_t size) {
        for (std::uint64_t i = 0; i < size; ++i) bytes_[address + i];
    }
    bool Read(std::uint64_t address, void* out, std::size_t size) override {
        auto* o = static_cast<std::uint8_t*>(out);
        for (std::size_t i = 0; i < size; ++i) {
            const auto it = bytes_.find(address + i);
            if (it == bytes_.end()) return false;
            o[i] = it->second;
        }
        return true;
    }
    bool Write(std::uint64_t address, const void* in, std::size_t size) override {
        const auto* p = static_cast<const std::uint8_t*>(in);
        for (std::size_t i = 0; i < size; ++i) {
            const auto it = bytes_.find(address + i);
            if (it == bytes_.end()) return false;
            it->second = p[i];
        }
        ++writes;
        return true;
    }
    template <typename T>
    void Put(std::uint64_t address, const T& value) {
        Map(address, sizeof(T));
        Write(address, &value, sizeof(T));
    }
    template <typename T>
    T Get(std::uint64_t address) {
        T value{};
        Read(address, &value, sizeof(T));
        return value;
    }
    void Text(std::uint64_t address, const std::string& text) {
        Map(address, (text.size() + 1 + 7) & ~std::size_t{7});
        Write(address, text.c_str(), text.size() + 1);
    }
    int writes = 0;

private:
    std::map<std::uint64_t, std::uint8_t> bytes_;
};

// A Player at `actor` with its model (mask byte, dirty word) and its EquipmentUser; `base` keeps this file's
// Players apart from every other test's (coop_local_saria.cpp remembers the Players it hid by address).
struct World {
    Memory m;
    std::uint64_t actor, parts, model, eu;
    explicit World(std::uint64_t base = 0x7e100000) : actor(base), parts(base + 0x10000), model(base + 0x20000), eu(base + 0x30000) {
        m.Put<std::uint32_t>(actor + CoopPuppet::addr::kActorState, CoopPuppet::addr::kStatePresent);
        m.Put<std::uint64_t>(actor + CoopPuppet::addr::kActorParts, parts);
        m.Put<std::uint64_t>(parts + 0x260, model);
        m.Put<std::uint8_t>(model + S::hide::kMask, 0);
        m.Put<std::uint32_t>(model + S::hide::kDirty, 0);
        m.Put<std::uint64_t>(parts + CoopPuppet::addr::kPartsEquipmentUser, eu);
        for (std::uint64_t i = 0; i < 8; ++i)
            m.Put<std::uint32_t>(eu + CoopPuppet::addr::kEquipSlots + 0x18 * i + 0x10, 0xFFFFFFFFu);
        for (std::uint64_t i = 0; i < CoopPuppet::addr::kArmorLinkCount; ++i)
            m.Put<std::uint32_t>(eu + CoopPuppet::addr::kArmorLinks + 0x18 * i + 0x10, 0xFFFFFFFFu);
    }
    // A piece in hand slot `slot`, named `name`, with its own model (returned).
    std::uint64_t Piece(std::uint64_t slot, std::uint64_t at, const std::string& name) {
        const std::uint64_t link = eu + CoopPuppet::addr::kEquipSlots + 0x18 * slot;
        const std::uint64_t holder = at + 0x900;
        m.Put<std::uint32_t>(link + 0x10, 7);
        m.Put<std::uint64_t>(link + 0x08, holder);
        m.Put<std::uint64_t>(holder + 0x40, at);
        m.Put<std::uint32_t>(holder + CoopPuppet::addr::kHolderId, 7);
        m.Put<std::uint32_t>(at + CoopPuppet::addr::kActorState, CoopPuppet::addr::kStatePresent);
        m.Put<std::uint64_t>(at + 0x270, at + 0x400);
        m.Put<std::uint64_t>(at + 0x400 + 0x260, at + 0x600);
        m.Put<std::uint8_t>(at + 0x600 + S::hide::kMask, 0);
        m.Put<std::uint32_t>(at + 0x600 + S::hide::kDirty, 0);
        m.Put<std::uint64_t>(at + 0x260, at + 0x800);
        m.Text(at + 0x800, name);
        return at + 0x600;
    }
    std::uint8_t Mask() { return m.Get<std::uint8_t>(model + S::hide::kMask); }
    std::uint8_t Mask(std::uint64_t of) { return m.Get<std::uint8_t>(of + S::hide::kMask); }
};

constexpr std::uint64_t kA = 0x1000, kB = 0x2000;   // two Players (the pure plan never reads them)

P::Facts Picking(std::uint64_t actor) {
    P::Facts f;
    f.actor = actor;
    f.picking = true;
    return f;
}
P::Facts Saria(std::uint64_t actor, bool covered) {
    P::Facts f;
    f.actor = actor;
    f.chosen = true;
    f.saria = true;
    f.covered = covered;
    return f;
}
P::Facts Link(std::uint64_t actor) {
    P::Facts f;
    f.actor = actor;
    f.chosen = true;
    return f;
}

CoopCharacter::Pick PickOf(CoopCharacter::Character who) {
    CoopCharacter::Pick p;
    p.character = who;
    return p;
}

// Whether a second Link would be on screen this frame: her Player is present and neither this file nor
// coop_local_saria.cpp (a live puppet for that Player) hides it.
bool LinkDrawn(const P::Facts& f, const P::Step& s) { return f.actor != 0 && s.act != P::Act::hide && !(f.saria && f.covered); }

}  // namespace

TEST_CASE("local prehide: the switches from their values") {
    const P::Switches d = P::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr);
    CHECK(d.on);
    CHECK(d.pick);
    CHECK(d.make);
    CHECK(d.log);
    CHECK(d.max_ms == 8000);
    const P::Switches off = P::Switches::From("0", "off", "0", "500", "0");
    CHECK_FALSE(off.on);
    CHECK_FALSE(off.pick);
    CHECK_FALSE(off.make);
    CHECK_FALSE(off.log);
    CHECK(off.max_ms == 500);
    CHECK(P::Switches::From("1", "1", "1", "1", "1").max_ms == P::Switches::kMaxMsLow);        // (clamped)
    CHECK(P::Switches::From("1", "1", "1", "999999", "1").max_ms == P::Switches::kMaxMsHigh);
    CHECK(P::Switches::From("1", "1", "1", "soon", "1").max_ms == 8000);                        // (not a number: default)
    CHECK(P::Switches::From("1", "1", "1", "-5", "1").max_ms == 8000);
    CHECK(P::Switches::From("1", "1", "1", "12x", "1").max_ms == 8000);
    CHECK(P::Switches::From("anything", nullptr, nullptr, "", nullptr).on);
}

TEST_CASE("local prehide: hidden from the first frame of their Player while they still choose") {
    P::Seat seat;
    const P::Switches sw;
    P::Step s = seat.Frame(sw, Picking(0), 1000);   // (joined, their Player is still being made)
    CHECK(s.act == P::Act::none);
    s = seat.Frame(sw, Picking(kA), 1022);
    CHECK(s.act == P::Act::hide);
    CHECK(s.why == P::Why::picking);
    CHECK(s.began);
    CHECK(seat.Hidden() == kA);
    for (std::uint64_t t = 1044; t < 4000; t += 22) {   // (each frame while it lasts, said once)
        s = seat.Frame(sw, Picking(kA), t);
        CHECK(s.act == P::Act::hide);
        CHECK_FALSE(s.began);
        CHECK_FALSE(s.changed);
    }
}

TEST_CASE("local prehide: chose Saria, out of sight until her puppet is live, then handed over without a write") {
    P::Seat seat;
    const P::Switches sw;
    seat.Frame(sw, Picking(kA), 1000);
    P::Step s = seat.Frame(sw, Saria(kA, false), 4000);   // (chosen: her puppet is being made)
    CHECK(s.act == P::Act::hide);
    CHECK(s.why == P::Why::making);
    CHECK(s.changed);
    CHECK_FALSE(s.began);
    s = seat.Frame(sw, Saria(kA, false), 4022);
    CHECK(s.act == P::Act::hide);
    CHECK_FALSE(s.changed);
    s = seat.Frame(sw, Saria(kA, true), 4650);   // (her puppet is live for this Player)
    CHECK(s.act == P::Act::hand_over);
    CHECK(s.why == P::Why::none);
    CHECK(s.held_ms == 3650);
    CHECK(seat.Hidden() == 0);
    s = seat.Frame(sw, Saria(kA, true), 4672);
    CHECK(s.act == P::Act::none);
}

TEST_CASE("local prehide: chose Link, drawn once at the choice") {
    P::Seat seat;
    const P::Switches sw;
    seat.Frame(sw, Picking(kA), 1000);
    P::Facts both = Link(kA);
    both.picking = true;   // (the pick is set a moment before the selector lets go)
    P::Step s = seat.Frame(sw, both, 2000);
    CHECK(s.act == P::Act::show);
    CHECK(s.held_ms == 1000);
    CHECK_FALSE(s.gave_up);
    s = seat.Frame(sw, Link(kA), 2022);
    CHECK(s.act == P::Act::none);
    CHECK(seat.Hidden() == 0);
}

TEST_CASE("local prehide: the selector closed without a choice, their Link is drawn as before") {
    P::Seat seat;
    const P::Switches sw;
    seat.Frame(sw, Picking(kA), 1000);
    P::Facts none;
    none.actor = kA;
    CHECK(seat.Frame(sw, none, 1500).act == P::Act::show);
    CHECK(seat.Frame(sw, none, 1522).act == P::Act::none);
}

TEST_CASE("local prehide: choosing again from the menu never hides who is in play") {
    P::Seat seat;
    const P::Switches sw;
    P::Facts link = Link(kA);
    link.picking = true;
    CHECK(seat.Frame(sw, link, 1000).act == P::Act::none);
    P::Facts saria = Saria(kA, true);
    saria.picking = true;
    CHECK(seat.Frame(sw, saria, 1022).act == P::Act::none);
    // From Link to Saria in the menu: out of sight only while she is made.
    CHECK(seat.Frame(sw, Saria(kA, false), 1044).act == P::Act::hide);
    CHECK(seat.Frame(sw, Saria(kA, true), 1500).act == P::Act::hand_over);
}

TEST_CASE("local prehide: her puppet not made in time, the Link is drawn until she was live once") {
    P::Seat seat;
    P::Switches sw;
    sw.max_ms = 1000;
    std::uint64_t t = 1000;
    P::Step s = seat.Frame(sw, Saria(kA, false), t);
    CHECK(s.began);
    int hidden = 1;
    for (;;) {
        t += 20;
        s = seat.Frame(sw, Saria(kA, false), t);
        if (s.act != P::Act::hide) break;
        ++hidden;
        REQUIRE(hidden < 200);
    }
    CHECK(s.act == P::Act::show);
    CHECK(s.gave_up);
    CHECK(hidden == 51);                                    // (the first frame and 1000 ms of 20 ms frames)
    CHECK(seat.Frame(sw, Saria(kA, false), t + 20).act == P::Act::none);
    // Another Player of the same seat (a new scene) while she was never live: drawn too (no pack: not 8 s each scene).
    CHECK(seat.Frame(sw, Saria(kB, false), t + 40).act == P::Act::none);
    // She was live once: the next time she is made again the Link is out of sight again.
    CHECK(seat.Frame(sw, Saria(kB, true), t + 60).act == P::Act::none);
    s = seat.Frame(sw, Saria(kB, false), t + 80);
    CHECK(s.act == P::Act::hide);
    CHECK(s.began);
}

TEST_CASE("local prehide: a load or a pause does not use up the wait for her puppet") {
    P::Seat seat;
    P::Switches sw;
    sw.max_ms = 1000;
    CHECK(seat.Frame(sw, Saria(kA, false), 1000).act == P::Act::hide);
    CHECK(seat.Frame(sw, Saria(kA, false), 1020).act == P::Act::hide);
    // The world stood still for 30 s (a pause while the game was still making her): one frame's worth is counted.
    P::Step s = seat.Frame(sw, Saria(kA, false), 31020);
    CHECK(s.act == P::Act::hide);
    CHECK_FALSE(s.gave_up);
    CHECK(seat.Frame(sw, Saria(kA, false), 31040).act == P::Act::hide);
    // A clock that goes back is no wait at all.
    CHECK(seat.Frame(sw, Saria(kA, false), 500).act == P::Act::hide);
}

TEST_CASE("local prehide: a Player made again is hidden from its own first frame, the one before is never written") {
    P::Seat seat;
    const P::Switches sw;
    CHECK(seat.Frame(sw, Saria(kA, false), 1000).began);
    P::Step s = seat.Frame(sw, Saria(0, false), 1022);   // (a new scene: deleted, hers too)
    CHECK(s.act == P::Act::none);
    CHECK(seat.Hidden() == 0);
    s = seat.Frame(sw, Saria(kB, false), 3000);
    CHECK(s.act == P::Act::hide);
    CHECK(s.began);
    // Straight from one Player to the next with no empty frame between: still a hide of the new one only.
    P::Seat other;
    other.Frame(sw, Saria(kA, false), 1000);
    s = other.Frame(sw, Saria(kB, false), 1022);
    CHECK(s.act == P::Act::hide);
    CHECK(s.began);
    CHECK(other.Hidden() == kB);
    // And when nothing is to be hidden any more while the hidden Player is gone: no show of a deleted Player.
    P::Seat third;
    third.Frame(sw, Picking(kA), 1000);
    s = third.Frame(sw, Link(kB), 1022);
    CHECK(s.act == P::Act::none);
    CHECK(third.Hidden() == 0);
}

TEST_CASE("local prehide: each switch turns its own part off") {
    P::Switches off;
    off.on = false;
    P::Seat a;
    CHECK(a.Frame(off, Picking(kA), 1000).act == P::Act::none);
    CHECK(a.Frame(off, Saria(kA, false), 1022).act == P::Act::none);

    P::Switches no_pick;
    no_pick.pick = false;
    P::Seat b;
    CHECK(b.Frame(no_pick, Picking(kA), 1000).act == P::Act::none);
    CHECK(b.Frame(no_pick, Saria(kA, false), 1022).act == P::Act::hide);

    P::Switches no_make;
    no_make.make = false;
    P::Seat c;
    CHECK(c.Frame(no_make, Picking(kA), 1000).act == P::Act::hide);
    CHECK(c.Frame(no_make, Saria(kA, false), 1022).act == P::Act::show);   // (as before this file from here)
    CHECK(c.Frame(no_make, Saria(kA, false), 1044).act == P::Act::none);

    // LICHII_COOP_LOCAL_P2_SARIA_SHOW_LINK=1: the Link is wanted on screen.
    P::Seat d;
    P::Facts shown = Picking(kA);
    shown.show_link = true;
    CHECK(d.Frame(P::Switches{}, shown, 1000).act == P::Act::none);
    shown = Saria(kA, false);
    shown.show_link = true;
    CHECK(d.Frame(P::Switches{}, shown, 1022).act == P::Act::none);
}

// The join of Coop-v3/rounds/sak13 (tlog.txt, last-run-log.txt): player 2's Player at 12:02:08.477, "chosen: P2 saria"
// at 12:02:11.423, her puppet asked for after her pause close-up was made and spawned 121 ms after that (about
// 600 ms after the choice in all), at 46 fps. And saa6 (adult): 629 ms for her puppet alone.
TEST_CASE("local prehide: the sak13 and saa6 joins, no frame shows a second Link, with the switch off it is back") {
    struct Join {
        std::uint64_t chosen_ms, live_ms;
    };
    for (const Join j : {Join{2946, 3550}, Join{3915, 4990}}) {
        for (const bool on : {true, false}) {
            P::Switches sw;
            sw.on = on;
            P::Seat seat;
            int drawn = 0, frames = 0;
            for (std::uint64_t t = 0; t < 8000; t += 22) {
                P::Facts f;
                f.actor = kA;
                f.picking = t < j.chosen_ms;
                f.chosen = !f.picking;
                f.saria = f.chosen;
                f.covered = t >= j.live_ms;
                const P::Step s = seat.Frame(sw, f, 500000 + t);
                drawn += LinkDrawn(f, s) ? 1 : 0;
                ++frames;
            }
            CAPTURE(on);
            CAPTURE(j.chosen_ms);
            if (on) CHECK(drawn == 0);
            else CHECK(drawn == static_cast<int>((j.live_ms + 21) / 22));   // (what the clips show: 1 to 4 s of Link)
            CHECK(frames > 300);
        }
    }
}

TEST_CASE("local prehide: the writes, co-op's own bit on the model and the worn pieces, never the hookshot") {
    World w;
    w.m.Put<std::uint8_t>(w.model + S::hide::kMask, 0x04);   // (a reason of the game's own)
    const std::uint64_t sword = w.Piece(0, w.actor + 0x100000, "Weapon_Sword_Kokiri");
    const std::uint64_t hook = w.Piece(3, w.actor + 0x200000, "Weapon_Range_Hookshot");
    std::vector<std::string> lines;
    const auto log = [&lines](const std::string& l) { lines.push_back(l); };
    P::Seat seat;
    const P::Switches sw;
    P::FrameSeat(w.m, sw, true, seat, 1, Picking(w.actor), 1000, log);
    CHECK(w.Mask() == 0x84);
    CHECK(w.Mask(sword) == 0x80);
    CHECK((w.m.Get<std::uint32_t>(sword + S::hide::kDirty) & S::hide::kDirtyDrawn) != 0);
    CHECK(w.Mask(hook) == 0x00);
    CHECK_FALSE(S::hide::GameHides(0x80));   // (her puppet is not parked for it: not one of the game's reasons)
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("prehide: player 2's Link") == 0);
    CHECK(lines[0].find("is not drawn yet") != std::string::npos);
    // The same frame again: nothing new is written or said.
    const int writes = w.m.writes;
    P::FrameSeat(w.m, sw, true, seat, 1, Picking(w.actor), 1022, log);
    CHECK(w.m.writes == writes);
    CHECK(lines.size() == 1);
    // The game takes its own reason off meanwhile: ours stays.
    w.m.Put<std::uint8_t>(w.model + S::hide::kMask, 0x80);
    // They chose Link: drawn, the pieces too.
    P::FrameSeat(w.m, sw, true, seat, 1, Link(w.actor), 2000, log);
    CHECK(w.Mask() == 0x00);
    CHECK((w.m.Get<std::uint32_t>(w.model + S::hide::kDirty) & S::hide::kDirtyDrawn) != 0);
    CHECK(w.Mask(sword) == 0x00);
    REQUIRE(lines.size() == 2);
    CHECK(lines[1].find("they play Link") != std::string::npos);
}

TEST_CASE("local prehide: the hand-over writes nothing, and gives the pieces back with GEAR=source") {
    World w;
    const std::uint64_t sword = w.Piece(0, w.actor + 0x100000, "Weapon_Sword_Kokiri");
    P::Seat seat;
    const P::Switches sw;
    P::FrameSeat(w.m, sw, true, seat, 1, Saria(w.actor, false), 1000, {});
    REQUIRE(w.Mask() == 0x80);
    REQUIRE(w.Mask(sword) == 0x80);
    const int writes = w.m.writes;
    std::vector<std::string> lines;
    const P::Step s = P::FrameSeat(w.m, sw, true, seat, 1, Saria(w.actor, true), 1400,
                                   [&lines](const std::string& l) { lines.push_back(l); });
    CHECK(s.act == P::Act::hand_over);
    CHECK(w.m.writes == writes);
    CHECK(w.Mask() == 0x80);
    CHECK(w.Mask(sword) == 0x80);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("never drawn") != std::string::npos);

    World x(0x7e900000);
    const std::uint64_t shield = x.Piece(1, x.actor + 0x100000, "Weapon_Shield_Deku");
    P::Seat other;
    P::FrameSeat(x.m, sw, false, other, 1, Saria(x.actor, false), 1000, {});
    REQUIRE(x.Mask(shield) == 0x80);
    P::FrameSeat(x.m, sw, false, other, 1, Saria(x.actor, true), 1400, {});
    CHECK(x.Mask(shield) == 0x00);   // (her Player's own pieces stay drawn in that mode)
    CHECK(x.Mask() == 0x80);         // (the Link itself is coop_local_saria.cpp's now)
}

TEST_CASE("local prehide: no lines with the log switch off, the writes are the same") {
    World w;
    P::Switches sw;
    sw.log = false;
    P::Seat seat;
    int said = 0;
    P::FrameSeat(w.m, sw, true, seat, 1, Picking(w.actor), 1000, [&said](const std::string&) { ++said; });
    CHECK(w.Mask() == 0x80);
    CHECK(said == 0);
}

TEST_CASE("local prehide: the Director's frame, from the join to her puppet, with the Saria seats' own hide") {
    CoopCharacter::ResetForTests();
    P::TheSeats() = {};
    P::TheSeen() = {};
    World w(0x7ea00000);
    const std::uint64_t sword = w.Piece(0, w.actor + 0x100000, "Weapon_Sword_Kokiri");
    const std::vector<std::uint64_t> players{w.actor};
    const P::Players own{w.actor, 0, 0};
    std::vector<std::string> lines;
    const auto log = [&lines](const std::string& l) { lines.push_back(l); };
    const auto frame = [&](const std::vector<S::Driven>& driven, std::uint64_t now) {
        S::CaveFrame(w.m, driven, players, now, log);   // (the order of coop_puppet.cpp)
        P::CaveFrame(w.m, driven, own, players, now, log);
    };
    // Joined: the selector is open for player 2, nothing chosen. No Saria target yet.
    CoopCharacter::SetPicking(1, true);
    frame({}, 1000);
    CHECK(w.Mask() == 0x80);
    CHECK(w.Mask(sword) == 0x80);
    // Chose Saria: her target names the Player, her puppet is still being made.
    CoopCharacter::Set(1, PickOf(CoopCharacter::Character::saria));
    CoopCharacter::SetPicking(1, false);
    S::Driven d{S::NumberFor(1), w.actor, 0, 0, false, false};
    frame({d}, 4000);
    CHECK(w.Mask() == 0x80);
    // Her puppet is live: the Saria seats' hide has it, this one lets go without a write.
    d.puppet = 0x7eb00000;
    d.live = true;
    frame({d}, 4600);
    CHECK(w.Mask() == 0x80);
    CHECK(P::TheSeats()[0].Hidden() == 0);
    // Her puppet is made again (another outfit): coop_local_saria.cpp draws the Link again, and in the same frame it is
    // out of sight again before anything is drawn.
    d.live = false;
    frame({d}, 9000);
    CHECK(w.Mask() == 0x80);
    CHECK(P::TheSeats()[0].Hidden() == w.actor);
    d.live = true;
    frame({d}, 9400);
    CHECK(w.Mask() == 0x80);
    // She is live, but her target still names the Player of before (the present thread is a frame behind): hidden.
    World n(0x7ec00000);
    S::Driven old = d;
    const auto next = [&](const std::vector<S::Driven>& driven, std::uint64_t now) {
        S::CaveFrame(n.m, driven, {n.actor}, now, log);
        P::CaveFrame(n.m, driven, P::Players{n.actor, 0, 0}, {n.actor}, now, log);
    };
    next({old}, 12000);
    CHECK(n.Mask() == 0x80);
    CHECK(P::TheSeats()[0].Hidden() == n.actor);
    old.source = n.actor;
    next({old}, 12022);
    CHECK(n.Mask() == 0x80);
    CHECK(P::TheSeats()[0].Hidden() == 0);
    // The seat leaves: nothing of ours is left to do (their Player is deleted by the Director).
    CoopCharacter::Clear(1);
    next({}, 13000);   // (coop_local_saria.cpp draws its Link again while it is still present)
    CHECK(n.Mask() == 0x00);
    bool began = false, handed = false;
    for (const auto& l : lines) {
        began = began || l.find("prehide: player 2's Link") != std::string::npos;
        handed = handed || l.find("never drawn") != std::string::npos;
    }
    CHECK(began);
    CHECK(handed);
    CoopCharacter::ResetForTests();
    P::TheSeats() = {};
    P::TheSeen() = {};
}

TEST_CASE("local prehide: the Director's frame, they chose Link, and a Player not present is never written") {
    CoopCharacter::ResetForTests();
    P::TheSeats() = {};
    P::TheSeen() = {};
    World w(0x7ed00000);
    CoopCharacter::SetPicking(1, true);
    P::CaveFrame(w.m, {}, P::Players{w.actor, 0, 0}, {w.actor}, 1000, {});
    CHECK(w.Mask() == 0x80);
    CoopCharacter::Set(1, PickOf(CoopCharacter::Character::link));
    CoopCharacter::SetPicking(1, false);
    P::CaveFrame(w.m, {}, P::Players{w.actor, 0, 0}, {w.actor}, 2000, {});
    CHECK(w.Mask() == 0x00);
    // Seats 3 and 4 are their own: player 3 picking does not touch player 2's Link.
    CoopCharacter::SetPicking(2, true);
    P::CaveFrame(w.m, {}, P::Players{w.actor, 0, 0}, {w.actor}, 2022, {});
    CHECK(w.Mask() == 0x00);
    CoopCharacter::SetPicking(2, false);

    // A Player still being made (state not present) or already gone: no write at all.
    CoopCharacter::ResetForTests();
    P::TheSeats() = {};
    P::TheSeen() = {};
    World x(0x7ee00000);
    x.m.Put<std::uint32_t>(x.actor + CoopPuppet::addr::kActorState, 2);
    CoopCharacter::SetPicking(1, true);
    const int writes = x.m.writes;
    P::CaveFrame(x.m, {}, P::Players{x.actor, 0, 0}, {}, 1000, {});
    CHECK(x.m.writes == writes);
    CHECK(x.Mask() == 0x00);
    x.m.Put<std::uint32_t>(x.actor + CoopPuppet::addr::kActorState, CoopPuppet::addr::kStatePresent);
    P::CaveFrame(x.m, {}, P::Players{x.actor, 0, 0}, {x.actor}, 1022, {});
    CHECK(x.Mask() == 0x80);
    const int after = x.m.writes;
    P::CaveFrame(x.m, {}, P::Players{0, 0, 0}, {}, 1044, {});   // (deleted: the Director has no Player for the seat)
    CoopCharacter::SetPicking(1, false);
    P::CaveFrame(x.m, {}, P::Players{0, 0, 0}, {}, 1066, {});
    CHECK(x.m.writes == after);
    CHECK(x.Mask() == 0x80);   // (its memory is the game's: never written after)
    CoopCharacter::ResetForTests();
    P::TheSeats() = {};
    P::TheSeen() = {};
}

// A cutscene deletes player 2's Player and makes it again when it ends (coop_local_away.h), while her puppet stays
// live, parked. The new Player is present a few frames before her target names it, and it is one of the Director's
// live Players only from the frame after it went live: coop_local_saria.cpp hides it from then on, this file before.
TEST_CASE("local prehide: back from a cutscene, the new Player is never drawn before her target names it") {
    CoopCharacter::ResetForTests();
    P::TheSeats() = {};
    P::TheSeen() = {};
    CoopCharacter::Set(1, PickOf(CoopCharacter::Character::saria));
    World a(0x7f100000);
    std::vector<std::string> lines;
    const auto log = [&lines](const std::string& l) { lines.push_back(l); };
    S::Driven d{S::NumberFor(1), a.actor, 0x7f300000, 0, true, true};
    // In play as Saria: the Saria seats' hide has her Player.
    S::CaveFrame(a.m, {d}, {a.actor}, 1000, log);
    P::CaveFrame(a.m, {d}, P::Players{a.actor, 0, 0}, {a.actor}, 1000, log);
    CHECK(a.Mask() == 0x80);
    CHECK(P::TheSeats()[0].Hidden() == 0);
    // The cutscene: her Player is deleted, she is parked (live, no source).
    d.source = 0;
    d.shown = false;
    S::CaveFrame(a.m, {d}, {}, 2000, log);
    P::CaveFrame(a.m, {d}, P::Players{0, 0, 0}, {}, 2000, log);
    // It ends: the new Player is being made for 3 frames (its model there from the second), read only.
    World b(0x7f500000);
    b.m.Put<std::uint32_t>(b.actor + CoopPuppet::addr::kActorState, 2);
    b.m.Put<std::uint64_t>(b.parts + 0x260, std::uint64_t{0});
    const int writes = b.m.writes;
    for (int i = 0; i < 3; ++i) {
        if (i == 1) {
            b.m.Put<std::uint64_t>(b.parts + 0x260, b.model);
            b.m.Put<std::uint32_t>(b.actor + CoopPuppet::addr::kActorState, 3);
        }
        const int before = b.m.writes;
        S::CaveFrame(b.m, {d}, {}, 9000 + 22 * static_cast<std::uint64_t>(i), log);
        P::CaveFrame(b.m, {d}, P::Players{0, 0, 0}, {}, 9000 + 22 * static_cast<std::uint64_t>(i), log, P::Players{b.actor, 0, 0});
        CHECK(b.m.writes == before);   // (a Player being made is never written)
        CHECK(b.Mask() == 0x00);
    }
    CHECK(b.m.writes == writes + 2);   // (the test's own two)
    // Present: live for the Director in this frame, not yet one of its `players`, her target still without a source.
    b.m.Put<std::uint32_t>(b.actor + CoopPuppet::addr::kActorState, CoopPuppet::addr::kStatePresent);
    lines.clear();
    S::CaveFrame(b.m, {d}, {}, 9066, log);
    P::CaveFrame(b.m, {d}, P::Players{b.actor, 0, 0}, {}, 9066, log);
    CHECK(b.Mask() == 0x80);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("her Saria is being made") != std::string::npos);
    CHECK(lines[0].find("seen being made for 3 frames (its model there in 2, last state 3), present for 0 frames before this") !=
          std::string::npos);
    // The next frame it is one of `players`, the target still has no source: still ours.
    S::CaveFrame(b.m, {d}, {b.actor}, 9088, log);
    P::CaveFrame(b.m, {d}, P::Players{b.actor, 0, 0}, {b.actor}, 9088, log);
    CHECK(b.Mask() == 0x80);
    CHECK(P::TheSeats()[0].Hidden() == b.actor);
    // Her target names it: the Saria seats' hide takes it, in the same frame, with no frame drawn between.
    d.source = b.actor;
    S::CaveFrame(b.m, {d}, {b.actor}, 9110, log);
    P::CaveFrame(b.m, {d}, P::Players{b.actor, 0, 0}, {b.actor}, 9110, log);
    CHECK(b.Mask() == 0x80);
    CHECK(P::TheSeats()[0].Hidden() == 0);
    CHECK(lines.back().find("never drawn") != std::string::npos);
    CoopCharacter::ResetForTests();
    P::TheSeats() = {};
    P::TheSeen() = {};
}

// Her target can name the new Player in the very frame the Director first sees it live (the present thread read it
// while it was being made). coop_local_saria.cpp does not hide a Player that is not one of `players` yet, so that
// frame is this file's, not a hand-over.
TEST_CASE("local prehide: covered only when the Saria seats' hide really has the Player this frame") {
    const std::uint64_t actor = 0x5000;
    S::Driven d{S::NumberFor(1), actor, 0x6000, 0, true, true};
    CHECK_FALSE(P::Covered({d}, {}, 1, actor));           // (live for the Director this frame only: not in `players`)
    CHECK(P::Covered({d}, {actor}, 1, actor));
    CHECK_FALSE(P::Covered({d}, {actor}, 2, actor));      // (another seat's Saria)
    CHECK_FALSE(P::Covered({d}, {actor}, 1, 0));
    d.live = false;
    CHECK_FALSE(P::Covered({d}, {actor}, 1, actor));      // (her puppet is being made)
    d.live = true;
    d.source = 0x7000;
    CHECK_FALSE(P::Covered({d}, {actor, 0x7000}, 1, actor));   // (her target still names the Player of before)

    CoopCharacter::ResetForTests();
    P::TheSeats() = {};
    P::TheSeen() = {};
    CoopCharacter::Set(1, PickOf(CoopCharacter::Character::saria));
    World w(0x7f700000);
    S::Driven live{S::NumberFor(1), w.actor, 0x7f900000, 0, true, true};
    S::CaveFrame(w.m, {live}, {}, 1000, {});
    CHECK(w.Mask() == 0x00);   // (what the Saria seats' hide leaves this frame: a Link on screen)
    P::CaveFrame(w.m, {live}, P::Players{w.actor, 0, 0}, {}, 1000, {});
    CHECK(w.Mask() == 0x80);
    CHECK(P::TheSeats()[0].Hidden() == w.actor);
    S::CaveFrame(w.m, {live}, {w.actor}, 1022, {});
    P::CaveFrame(w.m, {live}, P::Players{w.actor, 0, 0}, {w.actor}, 1022, {});
    CHECK(w.Mask() == 0x80);
    CHECK(P::TheSeats()[0].Hidden() == 0);
    CoopCharacter::ResetForTests();
    P::TheSeats() = {};
    P::TheSeen() = {};
}

// The probe counts frames a Player was present before its hide began (0 at a join: hidden in the first frame; more
// when the reason came later, as when her puppet is made again).
TEST_CASE("local prehide: the first line says how long the Player was present before it") {
    CoopCharacter::ResetForTests();
    P::TheSeats() = {};
    P::TheSeen() = {};
    World w(0x7fb00000);
    std::vector<std::string> lines;
    const auto log = [&lines](const std::string& l) { lines.push_back(l); };
    CoopCharacter::Set(1, PickOf(CoopCharacter::Character::link));
    for (std::uint64_t t = 0; t < 5; ++t) P::CaveFrame(w.m, {}, P::Players{w.actor, 0, 0}, {w.actor}, 1000 + 22 * t, log);
    CHECK(lines.empty());
    CHECK(w.Mask() == 0x00);
    CoopCharacter::Set(1, PickOf(CoopCharacter::Character::saria));   // (Character in the co-op menu: Link to Saria)
    P::CaveFrame(w.m, {}, P::Players{w.actor, 0, 0}, {w.actor}, 2000, log);
    CHECK(w.Mask() == 0x80);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("seen being made for 0 frames (its model there in 0, last state 0), present for 5 frames before this") !=
          std::string::npos);
    CoopCharacter::ResetForTests();
    P::TheSeats() = {};
    P::TheSeen() = {};
}
