// Tests for split screen's Ocarina that player 2's d-pad opens (lichii/hook/coop_local_ocarina_p2.h) and for when each
// HUD screen came on screen (lichii/hook/coop_local_prompts.h). Credit: ChaoticSPARTAN1.
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_ocarina_p2.h"
#include "coop_local_prompts.h"

namespace {

using namespace CoopLocalOcarinaP2;

constexpr std::uint64_t kA = 1ull << 0, kX = 1ull << 2, kL = 1ull << 6, kLeft = 1ull << 12, kUp = 1ull << 13;
constexpr std::uint64_t kStickClick = 1ull << 4;

Switches Env(const char* v) {
    return Switches::FromEnv([v](const char* n) -> const char* {
        return std::strcmp(n, "LICHII_COOP_LOCAL_OCARINA_P2") == 0 ? v : nullptr;
    });
}

struct Rig {
    Live live;
    Live::In in;
    std::string anim = "Wait";
    bool anim_read = true;
    std::uint64_t p2 = 0;
    std::int32_t p2_stick[4] = {};
    std::vector<std::string> notes;
    explicit Rig(Switches sw = {}) : live(sw) {
        in.local = true;
        in.in_play[0] = true;
    }
    Live::Out Frame() {
        in.extra[0] = p2;
        in.p1_anim = anim_read ? std::optional<std::string_view>(anim) : std::nullopt;
        Live::Out o = live.Step(in);
        for (const std::string& n : o.notes) notes.push_back(n);
        return o;
    }
    std::uint64_t Poll(std::uint64_t p1, std::int32_t stick[4], bool* alone = nullptr) {
        return live.OnPad(p1, stick, [this](int k, std::uint64_t* b, std::int32_t* s) {
            if (k != 1) return false;
            *b = p2;
            std::memcpy(s, p2_stick, sizeof p2_stick);
            return true;
        }, alone);
    }
    bool Said(const std::string& part) const {
        for (const std::string& n : notes)
            if (n.find(part) != std::string::npos) return true;
        return false;
    }
};

TEST_CASE("ocarina p2: own by default, close and off by the switch") {
    CHECK(Env(nullptr).mode == Mode::own);
    CHECK(Env("0").mode == Mode::off);
    CHECK(Env("close").mode == Mode::close);
    CHECK(Env("1").mode == Mode::own);
    CHECK(PlaysOcarina(std::string_view("OcarinaPlay")));
    CHECK(PlaysOcarina(std::string_view("DemoOcarinaStart")));
    CHECK_FALSE(PlaysOcarina(std::string_view("Wait")));
    CHECK_FALSE(PlaysOcarina(std::nullopt));
}

TEST_CASE("ocarina p2: her d-pad opens Link's Ocarina, her pad plays it and her B puts it away") {
    Rig r;
    std::int32_t stick[4] = {-20000, 0, 0, 0};
    r.Frame();
    r.p2 = kLeft;   // (her d-pad left)
    r.Frame();
    r.p2 = 0;
    for (int i = 0; i < 10; i++) r.Frame();   // (the game takes some frames to start the command)
    r.anim = "OcarinaStart";
    CHECK(r.Frame().owner == 1);
    CHECK(r.Said("player 2's d-pad opened Link's Ocarina"));
    // her notes reach controller 0; player 1's A and stick do not
    r.p2 = kA | kX, r.p2_stick[2] = 30000;
    bool alone = false;
    CHECK(r.Poll(kL | kPlus, stick, &alone) == (kA | kX | kPlus));
    CHECK(alone);
    CHECK(stick[0] == 0);
    CHECK(stick[2] == 30000);
    // never her plus, minus or stick clicks
    r.p2 = kPlus | kMinus | kStickClick | kA;
    CHECK(r.Poll(0, stick) == kA);
    // her B: to the game, and once it went out and she let it go, nothing of hers
    r.p2 = kB;
    CHECK((r.Poll(0, stick) & kB) != 0);
    r.p2 = 0;
    r.Frame();
    CHECK(r.Said("pressed B"));
    stick[0] = -20000;
    CHECK(r.Poll(kA, stick, &alone) == kA);
    CHECK_FALSE(alone);
    CHECK(stick[0] == -20000);
    r.p2 = 0;
    r.anim = "Wait";
    for (std::uint32_t i = 0; i <= kEndFrames; i++) r.Frame();
    CHECK(r.live.Owner() == -1);
    CHECK(r.Said("put away"));
    CHECK(r.Poll(kA, stick) == kA);
}

// Her Ocarina is up (owner 1) after her d-pad press.
void OpenHers(Rig& r) {
    r.Frame();
    r.p2 = kLeft;
    r.Frame();
    r.p2 = 0;
    r.Frame();
    r.anim = "OcarinaPlay";
    r.Frame();
}

TEST_CASE("ocarina p2: her B seen by the calc step before any poll still reaches controller 0") {
    Rig r;
    std::int32_t stick[4] = {};
    OpenHers(r);
    REQUIRE(r.live.Owner() == 1);
    r.p2 = kB;
    r.Frame();   // (the calc step reads her B first: it must not shut her pad out yet)
    CHECK_FALSE(r.Said("pressed B"));
    CHECK_FALSE(r.live.Now().closing);
    r.Frame();   // (held over another step, still not passed on)
    CHECK_FALSE(r.live.Now().closing);
    CHECK((r.Poll(kA, stick) & kB) != 0);   // (the next poll gives the game her B)
    r.p2 = 0;
    r.Frame();
    CHECK(r.Said("pressed B"));
    CHECK(r.live.Now().closing);
    CHECK(r.Poll(kA, stick) == kA);
    // a short tap the calc step never sees counts too
    Rig t;
    OpenHers(t);
    t.p2 = kB;
    CHECK((t.Poll(0, stick) & kB) != 0);
    t.p2 = 0;
    t.Frame();
    CHECK(t.Said("pressed B"));
}

TEST_CASE("ocarina p2: her B held counts after a few polls") {
    Rig r;
    std::int32_t stick[4] = {};
    OpenHers(r);
    r.p2 = kB;
    for (std::uint32_t i = 0; i + 1 < kBPolls; i++) CHECK((r.Poll(0, stick) & kB) != 0);
    r.Frame();
    CHECK_FALSE(r.live.Now().closing);
    CHECK((r.Poll(0, stick) & kB) != 0);
    r.Frame();
    CHECK(r.live.Now().closing);
    CHECK(r.Poll(kX, stick) == kX);
}

TEST_CASE("ocarina p2: her B too early for the game, the Ocarina stays up and her pad is hers again") {
    Rig r;
    std::int32_t stick[4] = {};
    OpenHers(r);
    r.anim = "OcarinaStart";   // (the game does not take B yet)
    r.p2 = kB;
    CHECK((r.Poll(0, stick) & kB) != 0);
    r.p2 = 0;
    r.Frame();
    REQUIRE(r.live.Now().closing);
    for (std::uint32_t i = 0; i + 2 < kRetryFrames; i++) r.Frame();
    CHECK(r.live.Now().closing);   // (not yet)
    CHECK_FALSE(r.Said("works it again"));
    r.Frame();
    r.Frame();
    CHECK(r.Said("her pad works it again"));
    CHECK_FALSE(r.live.Now().closing);
    CHECK(r.live.Owner() == 1);
    r.p2 = kA;
    bool alone = false;
    CHECK(r.Poll(kX, stick, &alone) == kA);   // (her pad, not player 1's X)
    CHECK(alone);
    // her second B closes it
    r.anim = "OcarinaPlay";
    r.p2 = kB;
    r.Frame();
    CHECK_FALSE(r.live.Now().closing);
    CHECK((r.Poll(0, stick) & kB) != 0);
    r.p2 = 0;
    r.Frame();
    CHECK(r.live.Now().closing);
    r.anim = "Wait";
    for (std::uint32_t i = 0; i <= kEndFrames; i++) r.Frame();
    CHECK(r.live.Owner() == -1);
    CHECK(r.Said("put away"));
    // a new Ocarina of hers starts fresh: an old B count does not close it
    OpenHers(r);
    REQUIRE(r.live.Owner() == 1);
    r.Frame();
    CHECK_FALSE(r.live.Now().closing);
}

TEST_CASE("ocarina p2: an Ocarina player 1 opened is never touched") {
    Rig r;
    std::int32_t stick[4] = {};
    r.Frame();
    r.Poll(kUp, stick);   // (his d-pad)
    r.Frame();
    r.Poll(0, stick);
    r.anim = "OcarinaStart";
    CHECK(r.Frame().owner == -1);
    r.p2 = kA;
    CHECK(r.Poll(kX, stick) == kX);
    // her press before his: still his (the later press wins)
    Rig t;
    t.Frame();
    t.p2 = kLeft;
    t.Frame();
    t.p2 = 0;
    t.Frame();
    t.Poll(1ull << 9, stick);   // (his item button: an Ocarina on ZR)
    t.Frame();
    t.anim = "OcarinaStart";
    CHECK(t.Frame().owner == -1);
}

TEST_CASE("ocarina p2: a d-pad press too long before the Ocarina is not hers") {
    Rig r;
    r.Frame();
    r.p2 = kLeft;
    r.Frame();
    r.p2 = 0;
    for (std::uint32_t i = 0; i < kOwnWindow + 5; i++) r.Frame();
    r.anim = "OcarinaStart";
    CHECK(r.Frame().owner == -1);
}

TEST_CASE("ocarina p2: she leaves, or local co-op ends, and player 1's pad is his at once") {
    Rig r;
    std::int32_t stick[4] = {};
    r.Frame();
    r.p2 = kLeft;
    r.Frame();
    r.anim = "OcarinaPlay";
    r.Frame();
    REQUIRE(r.live.Owner() == 1);
    r.in.in_play[0] = false;
    r.Frame();
    CHECK(r.live.Owner() == -1);
    CHECK(r.Poll(kA, stick) == kA);
    Rig t;
    t.Frame();
    t.p2 = kLeft;
    t.Frame();
    t.anim = "OcarinaPlay";
    t.Frame();
    REQUIRE(t.live.Owner() == 1);
    t.in.local = false;
    t.Frame();
    CHECK_FALSE(t.live.Now().on);
    t.p2 = kA;
    CHECK(t.Poll(kX, stick) == kX);
}

TEST_CASE("ocarina p2: an unread command ends it after a few frames, a one-frame gap does not") {
    Rig r;
    r.Frame();
    r.p2 = kLeft;
    r.Frame();
    r.anim = "OcarinaPlay";
    r.Frame();
    r.anim_read = false;
    r.Frame();
    CHECK(r.live.Owner() == 1);
    r.anim_read = true;
    r.Frame();
    CHECK(r.live.Owner() == 1);
    r.anim_read = false;
    for (std::uint32_t i = 0; i < kEndFrames; i++) r.Frame();
    CHECK(r.live.Owner() == -1);
}

TEST_CASE("ocarina p2: close mode presses B on controller 0 for a few polls, then tries again, then gives up") {
    Rig r(Env("close"));
    std::int32_t stick[4] = {};
    r.Frame();
    r.p2 = kLeft;
    r.Frame();
    r.p2 = 0;
    r.anim = "OcarinaPlay";
    r.Frame();
    int b = 0;
    for (int i = 0; i < 10; i++)
        if (r.Poll(0, stick) & kB) b++;
    CHECK(b == static_cast<int>(kClosePolls));
    CHECK(r.Said("try 1"));
    // still up: tried again after kCloseRetry frames, at most kCloseTries times
    for (int round = 0; round < 6; round++) {
        for (std::uint32_t i = 0; i < kCloseRetry; i++) r.Frame();
        for (int i = 0; i < 6; i++) r.Poll(0, stick);
    }
    CHECK(r.Said("try 3"));
    CHECK_FALSE(r.Said("try 4"));
    CHECK(r.Said("left to the players"));
    // her own pad is never put in, in close mode
    r.p2 = kA;
    CHECK(r.Poll(kX, stick) == kX);
}

TEST_CASE("ocarina p2: off, nothing is read or put in") {
    Rig r(Env("0"));
    std::int32_t stick[4] = {};
    r.Frame();
    r.p2 = kLeft;
    r.Frame();
    r.anim = "OcarinaPlay";
    CHECK(r.Frame().owner == -1);
    r.p2 = kA;
    CHECK(r.Poll(kX, stick) == kX);
    CHECK_FALSE(r.live.Now().on);
}

TEST_CASE("ocarina p2: the snapshot survives the atomic word") {
    Snapshot s;
    s.on = true, s.owner = 2, s.closing = true, s.close_seq = 77;
    const Snapshot t = Snapshot::Unpack(s.Pack());
    CHECK(t.on);
    CHECK(t.owner == 2);
    CHECK(t.closing);
    CHECK(t.close_seq == 77);
    CHECK(Snapshot::Unpack(0).owner == -1);
}

// ---- coop_local_prompts.h ----

TEST_CASE("prompts appear: a screen's run starts when it comes up and ends after a break") {
    CoopLocalPrompts::Appear a;
    CHECK_FALSE(a.RunStart(0x84c0ac28, 10));
    a.Note(0x84c0ac28, 10);
    a.Note(0x84c0ac28, 11);
    a.Note(0x84c0ac28, 13);   // (a frame skipped: the same run)
    REQUIRE(a.RunStart(0x84c0ac28, 13));
    CHECK(*a.RunStart(0x84c0ac28, 13) == 10);
    CHECK(a.RunStart(0x84c0ac28, 15));      // (two frames after the last draw: still up)
    CHECK_FALSE(a.RunStart(0x84c0ac28, 16));
    a.Note(0x84c0ac28, 40);   // (up again: a new run)
    CHECK(*a.RunStart(0x84c0ac28, 40) == 40);
    a.Note(0, 41);            // (no vtable read: nothing)
    CHECK_FALSE(a.RunStart(0, 41));
}

TEST_CASE("prompts appear: many screens are kept apart, and a full table never claims a run") {
    CoopLocalPrompts::Appear a;
    for (std::uint64_t i = 0; i < CoopLocalPrompts::kScreens; i++) a.Note(0x84c00000 + i * 8, 5);
    for (std::uint64_t i = 0; i < CoopLocalPrompts::kScreens; i++) CHECK(a.RunStart(0x84c00000 + i * 8, 5) == 5u);
    a.Note(0x99990000, 6);
    CHECK_FALSE(a.RunStart(0x99990000, 6));
    a.Reset();
    CHECK_FALSE(a.RunStart(0x84c00000, 5));
}

TEST_CASE("RC2 ocarina p2: her d-pad press that opens nothing is said once, a press that opens it is not") {
    Rig r;
    r.Frame();
    r.p2 = kLeft;   // (kid round sak9: her d-pad left, no Ocarina on the kid)
    r.Frame();
    r.p2 = 0;
    for (std::uint32_t i = 0; i < kOwnWindow; i++) r.Frame();
    CHECK_FALSE(r.Said("opened nothing"));
    r.Frame();
    r.Frame();
    CHECK(r.Said("player 2's d-pad left opened nothing in 45 frames (player 1's Link plays 'Wait')"));
    CHECK(r.live.Owner() == -1);
    // the next press that opens it: owner, and no new "nothing" line for it
    Rig q;
    q.Frame();
    q.p2 = kUp;
    q.Frame();
    q.p2 = 0;
    for (int i = 0; i < 5; i++) q.Frame();
    q.anim = "OcarinaStart";
    CHECK(q.Frame().owner == 1);
    for (std::uint32_t i = 0; i < kOwnWindow + 5; i++) q.Frame();
    CHECK_FALSE(q.Said("opened nothing"));
}

TEST_CASE("RC2 ocarina p2: at most a few 'opened nothing' lines") {
    Rig r;
    int lines = 0;
    for (int n = 0; n < kNothingNotes + 4; n++) {
        r.p2 = kLeft;
        r.Frame();
        r.p2 = 0;
        for (std::uint32_t i = 0; i < kOwnWindow + 2; i++)
            for (const auto& note : r.Frame().notes) lines += note.find("opened nothing") != std::string::npos;
    }
    CHECK(lines == kNothingNotes);
    CHECK(std::string(DpadName(kUp)) == "up");
    CHECK(std::string(DpadName(0)) == "?");
}

}  // namespace
