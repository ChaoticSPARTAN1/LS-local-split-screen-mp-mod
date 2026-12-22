// Tests for a local Saria's own Ocarina in her half (lichii/hook/coop_local_ocarina_self.h: the session, the pad gate,
// the game calls) and its staff (lichii/hook/coop_local_ocarina_staff.h). Ledger B082 and B047. Credit: ChaoticSPARTAN1.
// Fix round 2 (review B1, B2, S1 to S7): the cases from "her own quick-swap carousel" on, at the end of the file.
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_ocarina_p2.h"
#include "coop_local_ocarina_self.h"
#include "coop_local_ocarina_staff.h"
#include "coop_local_quickswap.h"
#if __has_include("coop_local_qs_nopause.h")
#include "coop_local_qs_nopause.h"   // (rc2-qs-nopause, when it is in the tree: its own pad rule is tested with ours)
#define OCARINA_SELF_TEST_HAS_QS_NOPAUSE 1
#endif

namespace {

namespace self = CoopLocalOcarinaSelf;
namespace staff = CoopLocalOcarinaStaff;
using self::Job;
using self::Phase;

self::Switches Env(std::map<std::string, std::string> vars) {
    return self::Switches::FromEnv([vars](const char* n) -> const char* {
        const auto it = vars.find(n);
        return it != vars.end() ? it->second.c_str() : nullptr;
    });
}

bool Has(const std::vector<std::string>& lines, const std::string& part) {
    for (const std::string& l : lines)
        if (l.find(part) != std::string::npos) return true;
    return false;
}

// One Saria in seat 1 (player 2), standing in a split game with an Ocarina in the save.
struct Rig {
    explicit Rig(self::Switches sw = {}) : live(std::move(sw)) {}
    self::Live live;
    self::In in = Standing();
    std::string anim = "Wait";
    std::vector<std::string> said;

    static self::In Standing() {
        self::In in;
        in.local = true, in.split = true;
        in.seat[0].saria = true, in.seat[0].actor = 0x5000, in.seat[0].has_ocarina = true, in.seat[0].pad = true;
        return in;
    }
    // One frame with her pad's word.
    self::Out Step(std::uint64_t buttons = 0) {
        in.seat[0].buttons = buttons;
        in.seat[0].anim = std::string_view(anim);
        self::Out o = live.Step(in);
        said.insert(said.end(), o.notes.begin(), o.notes.end());
        return o;
    }
    void Steps(int n, std::uint64_t buttons = 0) {
        for (int i = 0; i < n; i++) Step(buttons);
    }
    std::vector<Job> Jobs() {
        std::vector<Job> out;
        while (auto j = live.TakeJob()) out.push_back(*j);
        return out;
    }
    // Opened, her Player took the command, and notes play.
    void OpenAndPlay() {
        Step(self::kLeft);
        Step(0);
        anim = "DemoOcarina";
        Steps(static_cast<int>(self::kReadyFrames) + 2);
        Jobs();
    }
};

// Guest memory for the calls: a sparse byte map; reads of bytes never written fail.
struct Memory {
    std::map<std::uint64_t, std::uint8_t> bytes;
    bool fail_writes = false;
    std::uint64_t fail_write_at = 0;   // a write that starts here fails (0: none)
    self::ReadFn Read() {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            for (std::size_t i = 0; i < n; i++) {
                const auto it = bytes.find(a + i);
                if (it == bytes.end()) return false;
                static_cast<std::uint8_t*>(out)[i] = it->second;
            }
            return true;
        };
    }
    self::WriteFn Write() {
        return [this](std::uint64_t a, const void* in, std::size_t n) {
            if (fail_writes || (fail_write_at != 0 && a == fail_write_at)) return false;
            for (std::size_t i = 0; i < n; i++) bytes[a + i] = static_cast<const std::uint8_t*>(in)[i];
            return true;
        };
    }
    template <typename T>
    void Put(std::uint64_t a, T v) {
        Write()(a, &v, sizeof v);
    }
    template <typename T>
    T Get(std::uint64_t a) {
        T v{};
        REQUIRE(Read()(a, &v, sizeof v));
        return v;
    }
    std::string Text(std::uint64_t a) {
        std::string s;
        for (;; a++) {
            const auto it = bytes.find(a);
            if (it == bytes.end() || it->second == 0) return s;
            s += static_cast<char>(it->second);
        }
    }
};

constexpr std::uint64_t kMain = 0x7100000000ull, kBlock = 0x9000000ull, kActor = 0x5000;

}  // namespace

TEST_CASE("ocarina self: the switches, every one on by default and each with its own off") {
    const self::Switches d = Env({});
    CHECK(d.on);
    CHECK(d.pose);
    CHECK(d.hold);
    CHECK(d.sound);
    CHECK(d.staff);
    CHECK_FALSE(d.prompt_notes);
    CHECK(d.open == self::kLeft);
    CHECK(d.command == "DemoOcarina");
    CHECK(d.from == "Wait");
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF", "0"}}).on);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF", "off"}}).on);
    CHECK(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF", "1"}}).on);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_POSE", "0"}}).pose);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_HOLD", "0"}}).hold);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_SOUND", "0"}}).sound);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_STAFF", "0"}}).staff);
    CHECK(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_NOTES", "prompt"}}).prompt_notes);
    CHECK(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_DPAD", "up"}}).open == self::kUp);
    CHECK(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_DPAD", "right"}}).open == self::kRight);
    CHECK(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_DPAD", "down"}}).open == self::kDown);
    CHECK(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_DPAD", "sideways"}}).open == self::kLeft);
    CHECK(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_COMMAND", "OcarinaReadyStart"}}).command == "OcarinaReadyStart");
    // (a name with anything but letters, digits and '_' never reaches the game)
    CHECK(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_COMMAND", "Demo Ocarina"}}).command == "DemoOcarina");
    CHECK(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_COMMAND", "0123456789012345678901234567890"}}).command == "DemoOcarina");
    CHECK(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_FROM", "any"}}).from == "any");
}

TEST_CASE("ocarina self: the five notes are the game's staff heights, low to high L R A Y X") {
    CHECK(self::NoteOf(self::kL) == self::kNoteD);
    CHECK(self::NoteOf(self::kR) == self::kNoteF);
    CHECK(self::NoteOf(self::kA) == self::kNoteA);
    CHECK(self::NoteOf(self::kY) == self::kNoteB);
    CHECK(self::NoteOf(self::kX) == self::kNoteHighD);
    CHECK(self::NoteOf(self::kB) == 0);
    CHECK(self::NoteOf(self::kL | self::kR) == 0);
    // the game's note part: N_L_00 -150, N_R_00 -90, N_A_00 -30, N_Y_00 0, N_X_00 +60
    CHECK(self::StaffHeight(self::NoteOf(self::kL)) == -150);
    CHECK(self::StaffHeight(self::NoteOf(self::kR)) == -90);
    CHECK(self::StaffHeight(self::NoteOf(self::kA)) == -30);
    CHECK(self::StaffHeight(self::NoteOf(self::kY)) == 0);
    CHECK(self::StaffHeight(self::NoteOf(self::kX)) == 60);
    CHECK(self::StaffHeight(0) == 0);
    CHECK(self::AssetName(self::kNoteD) == "Ocarina_D");
    CHECK(self::AssetName(self::kNoteHighD) == "Ocarina_HighD");
    CHECK(self::AssetName(1) == "Ocarina_LowB");
    CHECK(self::AssetName(19) == "Ocarina_HighF");
    CHECK(self::AssetName(0).empty());
    CHECK(self::AssetName(20).empty());
    // the other reading (the prompt's order L R Y X A), as coop_ocarina_sound.cpp has it
    CHECK(self::NoteOf(self::kY, true) == self::kNoteA);
    CHECK(self::NoteOf(self::kX, true) == self::kNoteB);
    CHECK(self::NoteOf(self::kA, true) == self::kNoteHighD);
    CHECK(self::NoteOf(self::kL, true) == self::kNoteD);
}

TEST_CASE("ocarina self: note keys, the newest press wins and letting go falls back to a held one") {
    self::NoteKeys keys;
    CHECK_FALSE(keys.Update(0, false));
    auto n = keys.Update(self::kL, false);
    REQUIRE(n);
    CHECK(n->note == self::kNoteD);
    CHECK_FALSE(keys.Update(self::kL, false));   // held: nothing new
    n = keys.Update(self::kL | self::kX, false);
    REQUIRE(n);
    CHECK(n->note == self::kNoteHighD);
    CHECK(n->button == self::kX);
    n = keys.Update(self::kL, false);            // X let go: back to L
    REQUIRE(n);
    CHECK(n->note == self::kNoteD);
    n = keys.Update(0, false);
    REQUIRE(n);
    CHECK(n->note == 0);
    CHECK(keys.Sounding() == 0);
    // two in one frame: the higher note; buttons that are no notes do nothing
    n = keys.Update(self::kR | self::kA | self::kB | self::kLeft, false);
    REQUIRE(n);
    CHECK(n->note == self::kNoteA);
    // held when it began: counts only after it was let go
    keys.Hold(self::kY);
    CHECK_FALSE(keys.Update(self::kY, false));
    CHECK_FALSE(keys.Update(0, false));
    REQUIRE(keys.Update(self::kY, false));
}

TEST_CASE("ocarina self: the module's readers never see her Ocarina button, nor L and R while it is out") {
    Rig rig;
    const std::uint64_t word = self::kLeft | self::kL | self::kR | self::kA | (1ull << 10);
    const std::uint64_t plain = self::kLeft | self::kA | (1ull << 10);
    // before the first step nothing is covered: her own word
    CHECK(rig.live.OnModuleRead(1, word, 1000) == word);
    rig.Step(0);
    CHECK(rig.live.Covered(1));
    CHECK(rig.live.OnModuleRead(1, plain, 1000) == (plain & ~self::kLeft));
    CHECK(rig.live.Raw(1) == plain);                     // (her own word is kept for the session)
    // (fix round 2, review B1) with L or R held and no Ocarina out her d-pad is her quick swap's: her whole word,
    // on the pad's own thread, before any step has seen her carousel
    CHECK(rig.live.OnModuleRead(1, word, 1000) == word);
    CHECK(rig.live.OnModuleRead(1, self::kLeft | self::kR, 1000) == (self::kLeft | self::kR));
    CHECK(rig.live.OnModuleRead(2, word, 1000) == word);  // (player 3 does not play Saria here)
    CHECK(rig.live.OnModuleRead(0, word, 1000) == word);
    CHECK(rig.live.OnModuleRead(4, word, 1000) == word);
    rig.Step(self::kLeft);
    CHECK(rig.live.IsOut(1));
    CHECK(rig.live.OnModuleRead(1, word, 1000) == (word & ~(self::kLeft | self::kL | self::kR)));
}

TEST_CASE("ocarina self: a fresh press keeps the menus on player 1's controller and her Link on the idle one") {
    Rig rig(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_PRESS", "idle"}}));
    const std::uint64_t first = 0x100, hers = 0x200, idle = 0x400, other = 0x300;
    rig.live.SetControllers({hers, other, 0}, idle);
    rig.Step(0);
    // nothing pressed: every read as the router chose
    for (int site = 0; site < 6; site++) CHECK(rig.live.PadCtl(site, hers, first, 5000) == hers);
    rig.live.OnModuleRead(1, self::kLeft, 5000);
    CHECK(rig.live.PadCtl(2, hers, first, 5010) == first);    // the menus' read
    CHECK(rig.live.PadCtl(3, hers, first, 5010) == first);
    CHECK(rig.live.PadCtl(0, hers, first, 5010) == idle);     // her Link's buttons
    CHECK(rig.live.PadCtl(1, hers, first, 5010) == idle);     // and sticks
    CHECK(rig.live.PadCtl(2, first, first, 5010) == first);   // player 1's own: untouched
    CHECK(rig.live.PadCtl(0, other, first, 5010) == other);   // another player's: untouched
    CHECK(rig.live.PadCtl(0, 0, first, 5010) == 0);
    CHECK(rig.live.PadCtl(2, hers, first, 5000 + self::kFreshMs) == first);
    CHECK(rig.live.PadCtl(2, hers, first, 5001 + self::kFreshMs) == hers);   // the press is old: hers again
    CHECK(rig.live.PadCtl(0, hers, first, 5001 + self::kFreshMs) == hers);
    CHECK(rig.live.KeptReads() == 3);
    CHECK(rig.live.HeldReads() == 2);
    // while her Ocarina is out: every read, whatever the clock says
    rig.Step(self::kLeft);
    REQUIRE(rig.live.IsOut(1));
    rig.live.OnModuleRead(1, self::kA, 99000);
    CHECK(rig.live.PadCtl(2, hers, first, 99999) == first);
    CHECK(rig.live.PadCtl(0, hers, first, 99999) == idle);
    // her plus or minus alone still reaches the menus (the pause, the map); never with her Ocarina button
    rig.live.OnModuleRead(1, self::kPlus | self::kA, 99999);
    CHECK(rig.live.PadCtl(2, hers, first, 99999) == hers);
    CHECK(rig.live.PadCtl(0, hers, first, 99999) == idle);
    rig.live.OnModuleRead(1, self::kMinus, 99999);
    CHECK(rig.live.PadCtl(2, hers, first, 99999) == hers);
    rig.live.OnModuleRead(1, self::kPlus | self::kLeft, 200000);
    CHECK(rig.live.PadCtl(2, hers, first, 200001) == first);
    rig.live.OnModuleRead(1, self::kPlus, 200010);   // (the press is still fresh)
    CHECK(rig.live.PadCtl(2, hers, first, 200011) == first);
    // under a pause (the picture whole) nothing is kept back: the menus and her Link read her pad as before
    rig.in.split = false;
    rig.Step(0);
    CHECK_FALSE(rig.live.IsOut(1));
    CHECK(rig.live.PhaseOf(1) == Phase::asked);
    const std::uint64_t word = self::kLeft | self::kL | self::kR | self::kB;
    CHECK(rig.live.OnModuleRead(1, word, 300000) == word);
    CHECK(rig.live.PadCtl(2, hers, first, 300001) == hers);
    CHECK(rig.live.PadCtl(0, hers, first, 300001) == hers);
    rig.in.split = true;
    rig.Step(0);
    CHECK(rig.live.IsOut(1));
    CHECK(rig.live.PadCtl(0, hers, first, 400000) == idle);
}

TEST_CASE("ocarina self: without an idle controller, or with HOLD=0, her Link keeps her own pad") {
    {
        Rig rig;
        rig.live.SetControllers({0x200, 0, 0}, 0);
        rig.Step(self::kLeft);
        CHECK(rig.live.PadCtl(0, 0x200, 0x100, 1) == 0x200);
        CHECK(rig.live.PadCtl(2, 0x200, 0x100, 1) == 0x100);   // (the menus are still kept away)
    }
    {
        Rig rig(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_HOLD", "0"}}));
        rig.live.SetControllers({0x200, 0, 0}, 0x400);
        rig.Step(self::kLeft);
        CHECK(rig.live.PadCtl(0, 0x200, 0x100, 1) == 0x200);
        CHECK(rig.live.PadCtl(2, 0x200, 0x100, 1) == 0x100);
    }
}

TEST_CASE("ocarina self: her d-pad left takes it out, her Player takes the command, her notes play, her B puts it away") {
    Rig rig;
    rig.Step(0);
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    rig.Step(self::kLeft);
    CHECK(rig.live.PhaseOf(1) == Phase::asked);
    CHECK(Has(rig.said, "player 2's Saria takes out her own Ocarina"));
    CHECK(Has(rig.said, "asked to play 'DemoOcarina' after 'Wait'"));
    CHECK(Has(rig.said, "player 1 plays on"));
    auto jobs = rig.Jobs();
    REQUIRE(jobs.size() == 1);
    CHECK(jobs[0].kind == Job::Kind::play);
    CHECK(jobs[0].seat == 1);
    CHECK(jobs[0].actor == kActor);
    CHECK(jobs[0].name == "DemoOcarina");
    CHECK(rig.live.StaffNow(1).open);
    CHECK_FALSE(rig.live.StaffNow(1).ready);
    // her Player takes it two frames later
    rig.Step(0);
    rig.anim = "DemoOcarina";
    rig.Step(0);
    CHECK(rig.live.PhaseOf(1) == Phase::playing);
    CHECK(Has(rig.said, "player 2's Player plays 'DemoOcarina' (2 frames after it was asked, try 1)"));
    // a note pressed before it is ready is not played, and not played late either
    rig.Step(self::kA);
    CHECK(rig.Jobs().empty());
    rig.Steps(static_cast<int>(self::kReadyFrames), self::kA);
    CHECK(rig.Jobs().empty());
    CHECK(rig.live.StaffNow(1).ready);
    rig.Step(0);
    // her notes
    rig.Step(self::kL);
    jobs = rig.Jobs();
    REQUIRE(jobs.size() == 1);
    CHECK(jobs[0].kind == Job::Kind::note_on);
    CHECK(jobs[0].note == self::kNoteD);
    CHECK(Has(rig.said, "player 2 plays note 1: Ocarina_D"));
    rig.Step(self::kL);
    CHECK(rig.Jobs().empty());
    rig.Step(0);
    jobs = rig.Jobs();
    REQUIRE(jobs.size() == 1);
    CHECK(jobs[0].kind == Job::Kind::note_off);
    rig.Step(self::kX);
    rig.Step(0);
    jobs = rig.Jobs();
    REQUIRE(jobs.size() == 2);
    CHECK(jobs[0].note == self::kNoteHighD);
    const self::Staff st = rig.live.StaffNow(1);
    CHECK(st.count == 2);
    CHECK(st.notes[0].note == self::kNoteD);
    CHECK(st.notes[0].button == self::kL);
    CHECK(st.notes[1].note == self::kNoteHighD);
    CHECK(st.notes[1].button == self::kX);
    // her B, with a note still held: the note stops, her Player is asked for 'Wait' again
    rig.Step(self::kY);
    rig.Jobs();
    rig.Step(self::kY | self::kB);
    CHECK(rig.live.PhaseOf(1) == Phase::closing);
    CHECK(rig.live.IsOut(1));
    jobs = rig.Jobs();
    REQUIRE(jobs.size() == 2);
    CHECK(jobs[0].kind == Job::Kind::note_off);
    CHECK(jobs[1].kind == Job::Kind::play);
    CHECK(jobs[1].name == "Wait");
    CHECK(Has(rig.said, "player 2 pressed B: her Ocarina is put away"));
    rig.anim = "Wait";
    rig.Steps(static_cast<int>(self::kCloseMin) + 1);
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    CHECK_FALSE(rig.live.IsOut(1));
    CHECK(rig.live.Covered(1));
    CHECK_FALSE(rig.live.StaffNow(1).open);
    CHECK(Has(rig.said, "player 2's Ocarina is away after"));
    // and it opens again
    rig.Step(self::kLeft);
    CHECK(rig.live.PhaseOf(1) == Phase::asked);
    CHECK(rig.live.StaffNow(1).count == 0);
}

TEST_CASE("ocarina self: nothing opens while the picture is whole, in an event, without an Ocarina or while she moves") {
    const auto refused = [](const std::function<void(Rig&)>& change, const char* why, bool kept = true) {
        Rig rig;
        change(rig);
        rig.Step(0);
        rig.Step(self::kLeft);
        CHECK(rig.live.PhaseOf(1) == Phase::idle);
        CHECK(rig.Jobs().empty());
        CHECK_MESSAGE(Has(rig.said, why), why);
        CHECK(Has(rig.said, "player 2's d-pad left opened nothing"));
        // (her button is still kept from the game: the game's own Ocarina does not open either. But in an event that
        // left the views split, the game's own Ocarina in her half, her whole pad is the event's: fix round 2)
        CHECK(rig.live.OnModuleRead(1, self::kLeft, 1) == (kept ? 0 : self::kLeft));
        CHECK(rig.live.Covered(1) == kept);
    };
    {   // under a pause, a menu or a cutscene her d-pad is the menu's, as before: nothing opens, nothing is said or kept
        Rig rig;
        rig.in.split = false;
        rig.Step(0);
        rig.Step(self::kLeft);
        CHECK(rig.live.PhaseOf(1) == Phase::idle);
        CHECK(rig.Jobs().empty());
        CHECK(rig.said.empty());
        CHECK(rig.live.OnModuleRead(1, self::kLeft, 1) == self::kLeft);
        CHECK_FALSE(rig.live.Covered(1));
    }
    refused([](Rig& r) { r.in.event = true; }, "an event is up", false);
    refused([](Rig& r) { r.in.game_ocarina = true; }, "player 1's Ocarina is out", false);
    refused([](Rig& r) { r.in.seat[0].has_ocarina = false; }, "this save has no Ocarina equipped");
    refused([](Rig& r) { r.anim = "Run"; }, "she must stand still first (her Player plays 'Run')");
    // any command with LICHII_COOP_LOCAL_OCARINA_SELF_FROM=any
    Rig rig(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_FROM", "any"}}));
    rig.anim = "Run";
    rig.Step(0);
    rig.Step(self::kLeft);
    CHECK(rig.live.PhaseOf(1) == Phase::asked);
    // a held d-pad opens nothing again by itself, and another direction opens nothing
    Rig held;
    held.Step(self::kUp);
    held.Step(self::kUp | self::kRight);
    CHECK(held.live.PhaseOf(1) == Phase::idle);
}

TEST_CASE("ocarina self: a Player that does not take the command is asked three times, then notes and staff only") {
    Rig rig;
    rig.Step(self::kLeft);
    CHECK(rig.Jobs().size() == 1);
    rig.Steps(static_cast<int>(self::kAskFrames));
    CHECK(rig.live.PhaseOf(1) == Phase::asked);
    CHECK(Has(rig.said, "did not take 'DemoOcarina' in 30 frames (it plays 'Wait'): asked again (try 2)"));
    CHECK(rig.Jobs().size() == 1);
    rig.Steps(static_cast<int>(self::kAskFrames));
    CHECK(Has(rig.said, "asked again (try 3)"));
    CHECK(rig.Jobs().size() == 1);
    rig.Steps(static_cast<int>(self::kAskFrames));
    CHECK(rig.live.PhaseOf(1) == Phase::bare);
    CHECK(Has(rig.said, "did not take 'DemoOcarina' in 3 tries (it plays 'Wait'): notes and staff only"));
    CHECK(rig.Jobs().empty());
    // notes still play, and her B puts it away (her Player still plays 'Wait': nothing to ask back)
    rig.Steps(static_cast<int>(self::kReadyFrames) + 1);
    rig.Step(self::kR);
    auto jobs = rig.Jobs();
    REQUIRE(jobs.size() == 1);
    CHECK(jobs[0].note == self::kNoteF);
    rig.Step(self::kB);
    jobs = rig.Jobs();
    REQUIRE(jobs.size() == 1);
    CHECK(jobs[0].kind == Job::Kind::note_off);
    rig.Steps(static_cast<int>(self::kCloseMin) + 1);
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
}

TEST_CASE("ocarina self: the game putting her stand back is asked again, a hit ends it at once with no ask") {
    {
        Rig rig;
        rig.OpenAndPlay();
        rig.anim = "Wait";
        rig.Steps(static_cast<int>(self::kLostFrames) - 1);
        CHECK(rig.live.PhaseOf(1) == Phase::playing);
        rig.Step(0);
        CHECK(rig.live.PhaseOf(1) == Phase::asked);
        CHECK(Has(rig.said, "the game put 'Wait' back on player 2's Player after"));
        const auto jobs = rig.Jobs();
        REQUIRE(jobs.size() == 1);
        CHECK(jobs[0].kind == Job::Kind::play);
        CHECK(jobs[0].name == "DemoOcarina");
        // it holds this time
        rig.anim = "DemoOcarina";
        rig.Step(0);
        CHECK(rig.live.PhaseOf(1) == Phase::playing);
        // twice more: then notes only
        for (int t = 0; t < 2; t++) {
            rig.anim = "Wait";
            rig.Steps(static_cast<int>(self::kLostFrames));
            rig.anim = "DemoOcarina";
            rig.Step(0);
        }
        CHECK(rig.live.PhaseOf(1) == Phase::bare);
        CHECK(Has(rig.said, "back on her Player 3 times: notes and staff only"));
    }
    {
        Rig rig;
        rig.OpenAndPlay();
        rig.Step(self::kA);
        rig.Jobs();
        rig.anim = "DamageFront";
        rig.Steps(static_cast<int>(self::kLostFrames), self::kA);
        CHECK(rig.live.PhaseOf(1) == Phase::idle);
        CHECK_FALSE(rig.live.IsOut(1));
        CHECK(Has(rig.said, "player 2's Ocarina ends: her Player plays 'DamageFront' now"));
        const auto jobs = rig.Jobs();
        REQUIRE(jobs.size() == 1);   // (the note stops, and her Player is not asked for anything)
        CHECK(jobs[0].kind == Job::Kind::note_off);
    }
    {   // one short blip of another command does not count
        Rig rig;
        rig.OpenAndPlay();
        rig.anim = "Wait";
        rig.Steps(static_cast<int>(self::kLostFrames) - 1);
        rig.anim = "DemoOcarina";
        rig.Steps(3);
        rig.anim = "Wait";
        rig.Steps(static_cast<int>(self::kLostFrames) - 1);
        CHECK(rig.live.PhaseOf(1) == Phase::playing);
        CHECK(rig.Jobs().empty());
    }
}

TEST_CASE("ocarina self: an event or player 1's own Ocarina ends hers and gives her Player its stand back") {
    {
        Rig rig;
        rig.OpenAndPlay();
        rig.in.event = true;
        rig.in.split = false;
        rig.Step(0);
        CHECK(rig.live.PhaseOf(1) == Phase::idle);
        CHECK(Has(rig.said, "player 2's Ocarina ends: an event began"));
        const auto jobs = rig.Jobs();
        REQUIRE(jobs.size() == 1);
        CHECK(jobs[0].kind == Job::Kind::play);
        CHECK(jobs[0].name == "Wait");
    }
    {
        Rig rig;
        rig.OpenAndPlay();
        rig.in.game_ocarina = true;
        rig.Step(0);
        CHECK(rig.live.PhaseOf(1) == Phase::idle);
        CHECK(Has(rig.said, "player 1's Ocarina came out"));
    }
}

TEST_CASE("ocarina self: a pause over it waits silent and goes on after, its clocks stopped") {
    Rig rig;
    rig.Step(self::kLeft);
    rig.Jobs();
    rig.Steps(10);
    rig.in.split = false;   // (a pause: whole, no event)
    rig.Steps(200);
    CHECK(rig.live.PhaseOf(1) == Phase::asked);   // (not asked again, not given up)
    CHECK(rig.Jobs().empty());
    rig.in.split = true;
    rig.anim = "DemoOcarina";
    rig.Step(0);
    CHECK(rig.live.PhaseOf(1) == Phase::playing);
    rig.Steps(static_cast<int>(self::kReadyFrames) + 1);
    rig.Step(self::kY);
    REQUIRE(rig.Jobs().size() == 1);
    // paused with the note held: it stops, and neither her notes nor her B count under the pause
    rig.in.split = false;
    rig.Step(self::kY);
    auto jobs = rig.Jobs();
    REQUIRE(jobs.size() == 1);
    CHECK(jobs[0].kind == Job::Kind::note_off);
    rig.Step(self::kX);
    rig.Step(self::kB);
    CHECK(rig.Jobs().empty());
    CHECK(rig.live.PhaseOf(1) == Phase::playing);
    // back: a button held through the pause's end plays only after it was let go
    rig.in.split = true;
    rig.Step(self::kX);
    CHECK(rig.Jobs().empty());
    rig.Step(0);
    rig.Step(self::kX);
    CHECK(rig.Jobs().size() == 1);
}

TEST_CASE("ocarina self: a seat that leaves, is Link again or whose Player is made again drops its Ocarina") {
    {
        Rig rig;
        rig.OpenAndPlay();
        rig.Step(self::kA);
        rig.Jobs();
        rig.in.seat[0].saria = false;
        rig.Step(self::kA);
        CHECK(rig.live.PhaseOf(1) == Phase::idle);
        CHECK_FALSE(rig.live.Covered(1));
        CHECK_FALSE(rig.live.IsOut(1));
        const auto jobs = rig.Jobs();
        REQUIRE(jobs.size() == 1);
        CHECK(jobs[0].kind == Job::Kind::note_off);   // (the game's sound is stopped whoever is left)
        CHECK(Has(rig.said, "she is not in play as Saria any more"));
        // her pad is her own again for every reader
        CHECK(rig.live.OnModuleRead(1, self::kLeft | self::kL, 1) == (self::kLeft | self::kL));
    }
    {
        Rig rig;
        rig.OpenAndPlay();
        rig.in.seat[0].actor = 0x6000;
        rig.Step(0);
        CHECK(rig.live.PhaseOf(1) == Phase::idle);
        CHECK(Has(rig.said, "her Player was made again"));
        CHECK(rig.Jobs().empty());   // (the old Player is never asked for anything)
    }
    {
        Rig rig;
        rig.OpenAndPlay();
        rig.in.local = false;
        rig.Step(0);
        CHECK(rig.live.PhaseOf(1) == Phase::idle);
        CHECK_FALSE(rig.live.Covered(1));
    }
}

TEST_CASE("ocarina self: off, not local, another build or a seat that plays Link: nothing is touched") {
    const std::uint64_t word = self::kLeft | self::kL | self::kR;
    const auto untouched = [&](Rig& rig) {
        rig.live.SetControllers({0x200, 0, 0}, 0x400);
        rig.Step(0);
        rig.Step(self::kLeft);
        rig.live.OnModuleRead(1, word, 100);
        CHECK(rig.live.PhaseOf(1) == Phase::idle);
        CHECK_FALSE(rig.live.Covered(1));
        CHECK(rig.live.OnModuleRead(1, word, 100) == word);
        CHECK(rig.live.PadCtl(2, 0x200, 0x100, 110) == 0x200);
        CHECK(rig.live.PadCtl(0, 0x200, 0x100, 110) == 0x200);
        CHECK(rig.Jobs().empty());
        CHECK(rig.said.empty());
        CHECK_FALSE(rig.live.StaffNow(1).open);
    };
    {
        Rig rig(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF", "0"}}));
        untouched(rig);
    }
    {
        Rig rig;
        rig.in.local = false;
        untouched(rig);
    }
    {
        Rig rig;
        rig.in.usable = false;
        untouched(rig);
    }
    {
        Rig rig;
        rig.in.seat[0].saria = false;
        untouched(rig);
    }
    {
        Rig rig;
        rig.in.seat[0].actor = 0;
        untouched(rig);
    }
}

TEST_CASE("ocarina self: POSE=0 asks her Player nothing, SOUND=0 starts no sound, the staff still fills") {
    Rig rig(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_POSE", "0"}, {"LICHII_COOP_LOCAL_OCARINA_SELF_SOUND", "0"}}));
    rig.Step(self::kLeft);
    CHECK(rig.live.PhaseOf(1) == Phase::bare);
    CHECK(Has(rig.said, "notes and staff only (LICHII_COOP_LOCAL_OCARINA_SELF_POSE=0)"));
    rig.Steps(static_cast<int>(self::kReadyFrames) + 1);
    rig.Step(self::kA);
    rig.Step(0);
    rig.Step(self::kB);
    rig.Steps(static_cast<int>(self::kCloseMin) + 1);
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    CHECK(rig.Jobs().empty());
    CHECK(Has(rig.said, "player 2 plays note 1: Ocarina_A"));
    // the other reading of the notes
    Rig prompt(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_NOTES", "prompt"}}));
    prompt.OpenAndPlay();
    prompt.Step(self::kA);
    const auto jobs = prompt.Jobs();
    REQUIRE(jobs.size() == 1);
    CHECK(jobs[0].note == self::kNoteHighD);
}

TEST_CASE("ocarina self: the staff holds eight notes, the ninth starts it again") {
    Rig rig;
    rig.OpenAndPlay();
    const std::uint64_t keys[5] = {self::kL, self::kR, self::kA, self::kY, self::kX};
    for (int i = 0; i < 8; i++) {
        rig.Step(keys[i % 5]);
        rig.Step(0);
    }
    self::Staff st = rig.live.StaffNow(1);
    CHECK(st.count == 8);
    CHECK(st.played == 8);
    CHECK(st.notes[7].button == self::kA);
    rig.Step(self::kX);
    st = rig.live.StaffNow(1);
    CHECK(st.count == 1);
    CHECK(st.played == 9);
    CHECK(st.notes[0].note == self::kNoteHighD);
    // the queue of game calls never grows past its caps when nobody takes them (a note's stop always waits its turn:
    // review S2, its own case below)
    for (int i = 0; i < 100; i++) {
        rig.Step(keys[i % 5]);
        rig.Step(0);
    }
    CHECK(rig.live.Jobs() <= self::kMostJobsEver);
    CHECK(rig.live.Jobs() >= self::kMostJobs);
    CHECK(rig.live.DroppedJobs() > 0);
}

TEST_CASE("ocarina self: the log stays bounded") {
    Rig rig;
    for (int i = 0; i < 400; i++) {
        rig.Step(self::kLeft);
        rig.Step(self::kB);
        rig.Steps(static_cast<int>(self::kCloseFrames) + 1);
        rig.Jobs();
    }
    CHECK(rig.said.size() <= static_cast<std::size_t>(self::kMostLines));
    CHECK(rig.said.size() > 20);
}

TEST_CASE("ocarina self: the game's code is the same only with the words the calls were read from") {
    Memory m;
    CHECK(self::CodeCheck(kMain, m.Read()) == self::Code::unread);   // (nothing readable: the build id check stands)
    for (const self::game::Words& w : self::game::kWords) {
        m.Put<std::uint32_t>(kMain + w.at, w.w0);
        m.Put<std::uint32_t>(kMain + w.at + 4, w.w1);
    }
    CHECK(self::CodeCheck(kMain, m.Read()) == self::Code::same);
    CHECK(self::CodeCheck(0, m.Read()) == self::Code::unread);
    CHECK(self::CodeCheck(kMain, {}) == self::Code::unread);
    // one word of one function is another: nothing of this may run
    m.Put<std::uint32_t>(kMain + self::game::kNoteStart + 4, 0xd10143ffu);
    CHECK(self::CodeCheck(kMain, m.Read()) == self::Code::differs);
    m.Put<std::uint32_t>(kMain + self::game::kNoteStart + 4, 0xd10103ffu);
    m.Put<std::uint32_t>(kMain + self::game::kHandleStop, 0xd503237fu);
    CHECK(self::CodeCheck(kMain, m.Read()) == self::Code::differs);
    // the words are the game's own (build e0f3ccfa): the four functions' first two instructions
    CHECK(self::game::kWords.size() == 4);
    CHECK(self::game::kWords[2].at == 0xa44760);
    CHECK(self::game::kWords[2].w0 == 0xd503237fu);   // pacibsp
    CHECK(self::game::kWords[3].at == 0x3a48de0);
    CHECK(self::game::kWords[3].w0 == 0xaa0003e8u);   // mov x8, x0
}

TEST_CASE("ocarina self hands: one malloc, then her Player's play request as the game's own nodes make it") {
    Rig rig;
    Memory m;
    m.Put<std::uint32_t>(kActor + self::game::kActorState, self::game::kStatePresent);
    self::Hands hands;
    // nothing asked: no call, and no memory taken
    CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0));
    CHECK(hands.Block() == 0);
    rig.Step(self::kLeft);
    auto c = hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0);
    REQUIRE(c);
    CHECK(c->function == kMain + self::game::kMalloc);
    CHECK(c->x0 == self::block::kSize);
    c = hands.Next(rig.live, kMain, m.Read(), m.Write(), true, kBlock);
    REQUIRE(c);
    CHECK(hands.Block() == kBlock);
    CHECK(c->function == kMain + self::game::kPlayAs);
    CHECK(c->x0 == kBlock + self::block::kRequest);
    // the request: +0 the actor, +8 the name, +0x10 slot 0, +0x14 rate 1, +0x18 and +0x1c -1, +0x20.. 0
    CHECK(m.Get<std::uint64_t>(kBlock + 0x00) == kActor);
    // (name cell 0 is the game's plain stand, written with the block: review S5; the command gets the next one)
    const std::uint64_t name = m.Get<std::uint64_t>(kBlock + 0x08);
    CHECK(name == kBlock + self::block::kNames + self::block::kNameCell);
    CHECK(m.Text(name) == "DemoOcarina");
    CHECK(m.Text(kBlock + self::block::kNames) == "Wait");
    CHECK(m.Get<std::int32_t>(kBlock + 0x10) == 0);
    CHECK(m.Get<float>(kBlock + 0x14) == 1.0f);
    CHECK(m.Get<float>(kBlock + 0x18) == -1.0f);
    CHECK(m.Get<float>(kBlock + 0x1c) == -1.0f);
    CHECK(m.Get<std::uint64_t>(kBlock + 0x20) == 0);
    CHECK(m.Get<std::uint64_t>(kBlock + 0x28) == 0);
    // the block came zeroed with the game's 19 note names in it
    CHECK(m.Text(kBlock + self::block::kNotes) == "Ocarina_LowB");
    CHECK(m.Text(kBlock + self::block::kNotes + self::block::kNoteCell * 3) == "Ocarina_D");
    CHECK(m.Text(kBlock + self::block::kNotes + self::block::kNoteCell * 16) == "Ocarina_HighDsharp");
    CHECK(m.Get<std::uint64_t>(kBlock + self::block::kHandles) == 0);
    // done: nothing more this frame, and the result is said at the next step
    CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), true, 1));
    CHECK(hands.Plays() == 1);
    rig.Step(0);
    CHECK(Has(rig.said, "player 2's Player was asked to play 'DemoOcarina' (the game's play call returned 0x1)"));
    // the put-away's name has its own cell: the game may still hold the first pointer
    rig.OpenAndPlay();
    rig.Step(self::kB);
    c = hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0);
    REQUIRE(c);
    CHECK(c->function == kMain + self::game::kPlayAs);
    CHECK(m.Get<std::uint64_t>(kBlock + 0x08) == kBlock + self::block::kNames);
    CHECK(m.Text(kBlock + self::block::kNames) == "Wait");
    CHECK(m.Text(kBlock + self::block::kNames + self::block::kNameCell) == "DemoOcarina");
    CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), true, 1));
}

TEST_CASE("ocarina self hands: a note starts with the game's own argument block and stops through its handle") {
    Rig rig;
    Memory m;
    m.Put<std::uint32_t>(kActor + self::game::kActorState, self::game::kStatePresent);
    self::Hands hands;
    rig.OpenAndPlay();   // (its play job was taken by the rig: only notes from here)
    rig.Step(self::kL);
    auto c = hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0);
    REQUIRE(c);
    CHECK(c->function == kMain + self::game::kMalloc);
    c = hands.Next(rig.live, kMain, m.Read(), m.Write(), true, kBlock);
    REQUIRE(c);
    CHECK(c->function == kMain + self::game::kNoteStart);
    const std::uint64_t arg = kBlock + self::block::kArg;
    CHECK(c->x0 == arg);
    // {u8 0; name at +8; 0 at +0x10; 0.0f at +0x18; 1.0f at +0x1c; 0 at +0x20; -1 at +0x24}
    CHECK(m.Get<std::uint64_t>(arg + 0x00) == 0);
    CHECK(m.Text(m.Get<std::uint64_t>(arg + 0x08)) == "Ocarina_D");
    CHECK(m.Get<std::uint64_t>(arg + 0x10) == 0);
    CHECK(m.Get<float>(arg + 0x18) == 0.0f);
    CHECK(m.Get<float>(arg + 0x1c) == 1.0f);
    CHECK(m.Get<std::uint32_t>(arg + 0x20) == 0);
    CHECK(m.Get<std::int32_t>(arg + 0x24) == -1);
    // the game returns its sound object; its serial is the u32 at +0x10
    const std::uint64_t sound = 0x7777000;
    m.Put<std::uint32_t>(sound + self::game::kSoundSerial, 41u);
    CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), true, sound));
    const std::uint64_t handle = kBlock + self::block::kHandles;
    CHECK(m.Get<std::uint64_t>(handle) == sound);
    CHECK(m.Get<std::uint32_t>(handle + 8) == 41u);
    CHECK(hands.Sound(1) == sound);
    rig.Step(self::kL);
    CHECK(Has(rig.said, "player 2's note 'Ocarina_D': the game's sound 0x7777000 (serial 41)"));
    // another note while it sounds: the handle's stop first (at once: s0 below 0), then the new start
    rig.Step(self::kL | self::kX);
    c = hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0);
    REQUIRE(c);
    CHECK(c->function == kMain + self::game::kHandleStop);
    CHECK(c->x0 == handle);
    CHECK(c->s0 < 0.0f);
    c = hands.Next(rig.live, kMain, m.Read(), m.Write(), true, 0);
    REQUIRE(c);
    CHECK(m.Get<std::uint64_t>(handle) == 0);
    CHECK(c->function == kMain + self::game::kNoteStart);
    CHECK(m.Text(m.Get<std::uint64_t>(arg + 0x08)) == "Ocarina_HighD");
    m.Put<std::uint32_t>(sound + 0x100 + self::game::kSoundSerial, 42u);
    CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), true, sound + 0x100));
    CHECK(m.Get<std::uint32_t>(handle + 8) == 42u);
    // let go: the stop, and the handle is empty again
    rig.Step(0);
    c = hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0);
    REQUIRE(c);
    CHECK(c->function == kMain + self::game::kHandleStop);
    CHECK(c->s0 < 0.0f);
    CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), true, 0));
    CHECK(m.Get<std::uint64_t>(handle) == 0);
    CHECK(hands.Sound(1) == 0);
    // a stop with nothing sounding is no call at all
    rig.Step(self::kA);
    rig.Step(0);
    c = hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0);
    REQUIRE(c);
    CHECK(c->function == kMain + self::game::kNoteStart);
    CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), true, 0));   // the game played nothing (0): no handle
    CHECK(hands.Sound(1) == 0);
    rig.Step(0);
    CHECK(Has(rig.said, "note start returned 0x0 (no sound)"));
}

TEST_CASE("ocarina self hands: a Player that is gone is not asked, a call not made is tried again, no memory gives up") {
    {
        Rig rig;
        Memory m;   // (the actor's state cannot be read)
        self::Hands hands;
        rig.Step(self::kLeft);
        auto c = hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0);
        REQUIRE(c);
        CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), true, kBlock));
        rig.Step(0);
        CHECK(Has(rig.said, "player 2's Player is not there: 'DemoOcarina' not asked"));
        // present but not state 4: the same
        m.Put<std::uint32_t>(kActor + self::game::kActorState, 3u);
        rig.Steps(static_cast<int>(self::kAskFrames));
        CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0));
    }
    {
        Rig rig;
        Memory m;
        m.Put<std::uint32_t>(kActor + self::game::kActorState, self::game::kStatePresent);
        self::Hands hands;
        rig.Step(self::kLeft);
        // the frame ends before the malloc was made: asked again next frame, the job kept
        REQUIRE(hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0));
        auto c = hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0);
        REQUIRE(c);
        CHECK(c->function == kMain + self::game::kMalloc);
        // the game gives nothing three times: given up, the jobs dropped, a line said
        CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), true, 0));
        for (int i = 0; i < 2; i++) {
            c = hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0);
            REQUIRE(c);
            CHECK(c->function == kMain + self::game::kMalloc);
            CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), true, 0));
        }
        CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0));
        CHECK(rig.live.Jobs() == 0);
        rig.Step(0);
        CHECK(Has(rig.said, "the game gave no memory (3 tries)"));
    }
    {   // no game: nothing
        Rig rig;
        Memory m;
        self::Hands hands;
        rig.Step(self::kLeft);
        CHECK_FALSE(hands.Next(rig.live, 0, m.Read(), m.Write(), false, 0));
        CHECK_FALSE(hands.Next(rig.live, kMain, {}, m.Write(), false, 0));
    }
    {   // her Player was made again before the call could be made: the old actor is never called, though it reads present
        Rig rig;
        Memory m;
        m.Put<std::uint32_t>(kActor + self::game::kActorState, self::game::kStatePresent);
        self::Hands hands;
        rig.Step(self::kLeft);
        CHECK(rig.live.ActorNow(1) == kActor);
        rig.in.seat[0].actor = 0x6000;
        rig.Step(0);
        CHECK(rig.live.ActorNow(1) == 0x6000);
        REQUIRE(hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0));   // (the block)
        CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), true, kBlock));
        CHECK(hands.Plays() == 0);
        // and a seat that left has no actor at all
        rig.in.seat[0].saria = false;
        rig.Step(0);
        CHECK(rig.live.ActorNow(1) == 0);
        CHECK(rig.live.ActorNow(0) == 0);
        CHECK(rig.live.ActorNow(4) == 0);
    }
}

TEST_CASE("ocarina self hands: at most six game calls a frame") {
    Rig rig;
    Memory m;
    m.Put<std::uint32_t>(kActor + self::game::kActorState, self::game::kStatePresent);
    self::Hands hands;
    rig.OpenAndPlay();
    const std::uint64_t keys[5] = {self::kL, self::kR, self::kA, self::kY, self::kX};
    for (int i = 0; i < 10; i++) {
        rig.Step(keys[i % 5]);
        rig.Step(0);
    }
    int calls = 0;
    auto c = hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0);
    while (c) {
        calls++;
        REQUIRE(calls < 50);
        c = hands.Next(rig.live, kMain, m.Read(), m.Write(), true, c->function == kMain + self::game::kMalloc ? kBlock : 0);
    }
    CHECK(calls == self::Hands::kCallsPerFrame);
    CHECK(rig.live.Jobs() > 0);
}

TEST_CASE("ocarina staff: the game's screen sits at the bottom of her half, scaled to its width") {
    // side by side, 1920 x 1080: her half is the right 960 x 1080
    const staff::Box half{960, 0, 960, 1080};
    CHECK(staff::ScreenBox(half, 1920, 1080) == staff::Box{960, 540, 960, 540});
    // stacked: her half is the lower 1920 x 540: the screen is 960 x 540, centred
    CHECK(staff::ScreenBox({0, 540, 1920, 540}, 1920, 1080) == staff::Box{480, 540, 960, 540});
    // the whole picture: the whole screen
    CHECK(staff::ScreenBox({0, 0, 1920, 1080}, 1920, 1080) == staff::Box{0, 0, 1920, 1080});
    CHECK(staff::ScreenBox({0, 0, 0, 1080}, 1920, 1080) == staff::Box{});
    CHECK(staff::ScreenBox(half, 0, 1080) == staff::Box{});
    // layout units into it: the middle of the layout is the middle of the screen, y up
    const staff::Box screen{960, 540, 960, 540};
    const staff::Box mid = staff::Put(screen, 0, 0, 384, 216);
    CHECK(mid.x == doctest::Approx(960 + 480 - 48));
    CHECK(mid.y == doctest::Approx(540 + 270 - 27));
    CHECK(mid.w == doctest::Approx(96));
    CHECK(mid.h == doctest::Approx(54));
    const staff::Box low = staff::Put(screen, 0, -988, 1880, 152);   // the prompt strip: at the screen's bottom edge
    CHECK(low.y + low.h == doctest::Approx(1080 - 4));
    CHECK(low.x == doctest::Approx(960 + 245));
    CHECK(low.w == doctest::Approx(470));
}

TEST_CASE("ocarina staff: nothing while no Ocarina is out, the parchment alone before notes, the prompt once they play") {
    const staff::Box half{960, 0, 960, 1080};
    self::Staff st;
    staff::Layout l = staff::Place(half, 1920, 1080, st);
    CHECK(l.pieces.empty());
    CHECK_FALSE(l.bar);
    CHECK(l.texts.empty());
    st.open = true;
    l = staff::Place(half, 1920, 1080, st);
    REQUIRE(l.pieces.size() == 1);
    CHECK(l.pieces[0].art == staff::Art::Staff);
    CHECK_FALSE(l.bar);
    // the parchment: 1880 x 800 units at (0, -402): inside her half, in its lower part
    const staff::Box p = l.pieces[0].at;
    CHECK(p.w == doctest::Approx(470));
    CHECK(p.h == doctest::Approx(200));
    CHECK(p.x == doctest::Approx(960 + 245));
    CHECK(p.y == doctest::Approx(540 + (1080.0f + 402.0f - 400.0f) / 2160.0f * 540.0f));
    CHECK(p.x >= half.x);
    CHECK(p.x + p.w <= half.x + half.w);
    CHECK(p.y + p.h <= half.y + half.h);
    // an unusable view: nothing
    CHECK(staff::Place({960, 0, 0, 0}, 1920, 1080, st).pieces.empty());
    st.ready = true;
    l = staff::Place(half, 1920, 1080, st);
    REQUIRE(l.bar);
    REQUIRE(l.texts.size() == 2);
    CHECK(l.texts[0].s == "Play a note");
    CHECK(l.texts[1].s == "Cancel");
    // the prompt's keys: L R Y X A as the game lists them, then B, left to right, all inside the strip
    std::vector<staff::Art> keys;
    float last = l.texts[0].x;
    for (std::size_t i = 1; i < l.pieces.size(); i++) {
        keys.push_back(l.pieces[i].art);
        CHECK(l.pieces[i].at.x > last);
        last = l.pieces[i].at.x;
        CHECK(l.pieces[i].at.x >= l.bar->x);
        CHECK(l.pieces[i].at.x + l.pieces[i].at.w <= l.bar->x + l.bar->w);
        CHECK(l.pieces[i].at.y >= l.bar->y);
        CHECK(l.pieces[i].at.y + l.pieces[i].at.h <= l.bar->y + l.bar->h);
    }
    CHECK(keys == std::vector<staff::Art>{staff::Art::KeyL, staff::Art::KeyR, staff::Art::KeyY, staff::Art::KeyX, staff::Art::KeyA,
                                          staff::Art::KeyB});
    CHECK(l.texts[0].x >= l.bar->x);
    CHECK(l.texts[1].x > l.pieces[5].at.x);
    CHECK(l.texts[1].x < l.pieces[6].at.x);
    // a wider font moves the line's start left, still centred
    const staff::Layout wide = staff::Place(half, 1920, 1080, st, [](float px, const std::string& s) { return px * 0.7f * s.size(); });
    CHECK(wide.texts[0].x < l.texts[0].x);
    CHECK(wide.texts[0].px == doctest::Approx(l.texts[0].px));
}

TEST_CASE("ocarina staff: each note is its button's picture at its note's height, eight across the parchment") {
    const staff::Box half{960, 0, 960, 1080};
    self::Staff st;
    st.open = true;
    const std::uint64_t order[5] = {self::kL, self::kR, self::kA, self::kY, self::kX};
    for (int i = 0; i < 8; i++) st.notes[static_cast<std::size_t>(i)] = {self::NoteOf(order[i % 5]), order[i % 5]};
    st.count = 8;
    const staff::Layout l = staff::Place(half, 1920, 1080, st);
    REQUIRE(l.pieces.size() == 1 + 16);
    const staff::Box parchment = l.pieces[0].at;
    std::vector<staff::Box> keys;
    for (std::size_t i = 1; i < l.pieces.size(); i += 2) {
        CHECK(l.pieces[i].art == staff::Art::Shadow);
        CHECK((l.pieces[i].tint >> 24) < 0xFF);   // (the shadow is see-through)
        keys.push_back(l.pieces[i + 1].at);
    }
    CHECK(l.pieces[2].art == staff::Art::KeyL);
    CHECK(l.pieces[4].art == staff::Art::KeyR);
    CHECK(l.pieces[6].art == staff::Art::KeyA);
    CHECK(l.pieces[8].art == staff::Art::KeyY);
    CHECK(l.pieces[10].art == staff::Art::KeyX);
    // low to high on the staff is down to up in the picture: L lowest, then R, A, Y, X highest
    CHECK(keys[0].y > keys[1].y);
    CHECK(keys[1].y > keys[2].y);
    CHECK(keys[2].y > keys[3].y);
    CHECK(keys[3].y > keys[4].y);
    // the game's steps: 60, 60, 30, 60 units of 2160 in a 540 high screen
    CHECK(keys[0].y - keys[1].y == doctest::Approx(15.0f));
    CHECK(keys[1].y - keys[2].y == doctest::Approx(15.0f));
    CHECK(keys[2].y - keys[3].y == doctest::Approx(7.5f));
    CHECK(keys[3].y - keys[4].y == doctest::Approx(15.0f));
    // the same button again: the same height
    CHECK(keys[5].y == doctest::Approx(keys[0].y));
    // 130 units apart, every one on the parchment, the row centred on it
    for (std::size_t i = 0; i < keys.size(); i++) {
        if (i > 0) CHECK(keys[i].x - keys[i - 1].x == doctest::Approx(130.0f / 3840.0f * 960.0f));
        CHECK(keys[i].x >= parchment.x);
        CHECK(keys[i].x + keys[i].w <= parchment.x + parchment.w);
        CHECK(keys[i].y >= parchment.y);
        CHECK(keys[i].y + keys[i].h <= parchment.y + parchment.h);
        CHECK(keys[i].w == doctest::Approx(98.0f / 3840.0f * 960.0f));
    }
    const float left = keys.front().x - parchment.x, right = parchment.x + parchment.w - (keys.back().x + keys.back().w);
    CHECK(left == doctest::Approx(right));
    // a count past the staff is clamped
    st.count = 99;
    CHECK(staff::Place(half, 1920, 1080, st).pieces.size() == 1 + 16);
    st.count = -3;
    CHECK(staff::Place(half, 1920, 1080, st).pieces.size() == 1);
}

TEST_CASE("ocarina staff: every picture has a file under ocarina, and every key a plain letter") {
    for (int a = 0; a < static_cast<int>(staff::Art::Count); a++) {
        const std::string f = staff::ArtFile(static_cast<staff::Art>(a));
        CHECK(f.rfind("ocarina/", 0) == 0);
        CHECK(f.size() > 12);
    }
    CHECK(std::string(staff::ArtLetter(staff::Art::KeyL)) == "L");
    CHECK(std::string(staff::ArtLetter(staff::Art::KeyB)) == "B");
    CHECK(std::string(staff::ArtLetter(staff::Art::Staff)).empty());
    CHECK(staff::KeyArt(self::kL) == staff::Art::KeyL);
    CHECK(staff::KeyArt(self::kR) == staff::Art::KeyR);
    CHECK(staff::KeyArt(self::kA) == staff::Art::KeyA);
    CHECK(staff::KeyArt(self::kY) == staff::Art::KeyY);
    CHECK(staff::KeyArt(self::kX) == staff::Art::KeyX);
    CHECK(staff::KeyArt(self::kB) == staff::Art::KeyB);
}

// ---- Fix round 2 ---------------------------------------------------------------------------------------------------

namespace {

namespace qs = CoopLocalQuickSwap;
namespace p2 = CoopLocalOcarinaP2;

int Count(const std::vector<std::string>& lines, const std::string& part) {
    int n = 0;
    for (const std::string& l : lines)
        if (l.find(part) != std::string::npos) n++;
    return n;
}

// The module's frame around her session, as coop_local_game.cpp and the hook's local frame run it: the pad poll, her
// session's step, coop_local_ocarina_p2.h's step with her pad as the module's readers see it, then controller 0's
// word as the game gets it (player 1 presses nothing).
struct Both {
    explicit Both(self::Switches sw = {}) : rig(std::move(sw)) {}
    Rig rig;
    p2::Live game;                  // (mode own: an Ocarina her press opened is hers to play and to close)
    std::int64_t t = 50000;
    std::string p1 = "Wait";        // player 1's Link's command
    std::uint64_t pad = 0;
    int owner = -1;                 // coop_local_ocarina_p2.h: whose the game's Ocarina is

    std::uint64_t Seen() { return rig.live.OnModuleRead(1, pad, t); }
    // One frame with her pad's word: controller 0's word.
    std::uint64_t Frame(std::uint64_t her_pad) {
        pad = her_pad;
        t += 16;
        Seen();
        rig.in.now_ms = t;
        rig.in.game_ocarina = p1.find("Ocarina") != std::string::npos;
        rig.in.event = rig.in.game_ocarina;
        rig.in.p1_anim = std::string_view(p1);
        rig.Step(pad);
        p2::Live::In pi;
        pi.local = true, pi.in_play[0] = true, pi.p1_anim = std::string_view(p1);
        pi.extra[0] = Seen();
        owner = game.Step(pi).owner;
        bool alone = false;
        std::int32_t stick[4] = {};
        // (the real path: coop_local_ocarina_p2.h's OnPad asks her session for controller 0's word, after it kept
        // player 1's own word for its "whose press" rule)
        return game.OnPad(0, stick, [this](int, std::uint64_t* b, std::int32_t*) {
            *b = Seen();
            return true;
        }, &alone, rig.live, t);
    }
    void Frames(int n, std::uint64_t her_pad = 0) {
        for (int i = 0; i < n; i++) Frame(her_pad);
    }
    // Her own Ocarina out, her Player playing, notes ready.
    void Out() {
        Frame(0);
        Frame(self::kLeft);
        Frame(0);
        rig.anim = "DemoOcarina";
        Frames(static_cast<int>(self::kReadyFrames) + 2);
        rig.Jobs();
    }
};

}  // namespace

TEST_CASE("ocarina self: her own quick-swap carousel, her d-pad left moves it and no Ocarina comes out (review B1, RC2's filter)") {
    Rig rig;
    const std::uint64_t first = 0x100, hers = 0x200, idle = 0x400;
    rig.live.SetControllers({hers, 0, 0}, idle);
    rig.Step(0);
    REQUIRE(rig.live.Covered(1));
    // she holds R: the carousel is hers from the press that arms it (the frame glue says so)
    std::uint64_t pad = self::kR;
    rig.in.seat[0].carousel = true;
    rig.live.OnModuleRead(1, pad, 1000);
    rig.Step(pad);
    CHECK_FALSE(rig.live.Covered(1));
    // her d-pad left inside it: the module's readers get her whole pad, the frame of the press and after
    pad = self::kR | self::kLeft;
    CHECK(rig.live.OnModuleRead(1, pad, 1016) == pad);
    rig.Step(pad);
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    CHECK(rig.Jobs().empty());
    CHECK_FALSE(rig.live.IsOut(1));
    const std::uint64_t seen = rig.live.OnModuleRead(1, pad, 1033);
    CHECK(seen == pad);
    // no pad read changes: the menus, her Link and its input nodes
    for (int site = 0; site < 6; site++) CHECK(rig.live.PadCtl(site, hers, first, 1034) == hers);
    CHECK(rig.live.NodeMask(1, 1034) == 0);
    CHECK(rig.live.KeptReads() == 0);
    CHECK(rig.live.HeldReads() == 0);
    // RC2's own carousel filter (owner 1, the carousel up and locked) hands controller 0 her R and her d-pad left
    qs::Switches sw;
    qs::Snapshot snap;
    snap.on = true, snap.owner = 1, snap.ready = true, snap.lock = true;
    qs::ExtraPads pads{};
    pads[0].there = true, pads[0].buttons = seen;
    std::int32_t stick[4] = {};
    const std::uint64_t word = qs::Filter(sw, snap, 0, stick, pads, nullptr);
    CHECK((word & qs::kOpenButtons) == self::kR);
    CHECK((word & self::kLeft) != 0);
    CHECK_FALSE(Has(rig.said, "takes out her own Ocarina"));
    // the carousel fades (still hers), she lets R go and still holds d-pad left: nothing
    rig.Step(self::kLeft);
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    // the carousel is gone and her d-pad left is STILL held: that is no new press, nothing opens
    rig.in.seat[0].carousel = false;
    rig.Step(self::kLeft);
    rig.Step(self::kLeft);
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    CHECK(rig.live.Covered(1));
    // a new press after it is her Ocarina again
    rig.Step(0);
    rig.Step(self::kLeft);
    CHECK(rig.live.PhaseOf(1) == Phase::asked);
}

TEST_CASE("ocarina self: her own carousel under rc2-qs-nopause, her L and R stay in every read of her pad (review B1)") {
    // rc2-qs-nopause keeps the views split and her Link standing under her carousel, and reads her L / R through the
    // module's read of her pad on every poll (Game::ReadPad, its kOpen): the reads below are that read.
    const auto run = [](bool told) {
        Rig rig;
        rig.live.SetControllers({0x200, 0, 0}, 0x400);
        rig.Step(0);
        std::int64_t t = 1000;
        std::uint64_t worst = ~0ull, last = 0;
        bool ctl_changed = false;
        for (int f = 0; f < 60; f++) {
            // R held all through; d-pad left tapped three times (frames 10-12, 25-27, 40-42)
            const bool left = (f >= 10 && f < 13) || (f >= 25 && f < 28) || (f >= 40 && f < 43);
            const std::uint64_t pad = self::kR | (left ? self::kLeft : 0);
            rig.in.seat[0].carousel = told;
            for (int poll = 0; poll < 3; poll++) {
                last = rig.live.OnModuleRead(1, pad, t + poll * 5);
                if (f >= 1) worst &= last | ~pad;   // (a bit of her pad that some read did not get)
                ctl_changed = ctl_changed || rig.live.PadCtl(2, 0x200, 0x100, t + poll * 5) != 0x200 ||
                              rig.live.PadCtl(0, 0x200, 0x100, t + poll * 5) != 0x200 || rig.live.NodeMask(1, t + poll * 5) != 0;
            }
            rig.Step(pad);
            t += 16;
        }
        struct R {
            bool r_kept, left_kept, ctl_changed, opened;
        };
        return R{(worst & self::kR) != 0, (worst & self::kLeft) != 0, ctl_changed, rig.live.PhaseOf(1) != Phase::idle};
    };
    const auto fixed = run(true);
    CHECK(fixed.r_kept);
    CHECK(fixed.left_kept);
    CHECK_FALSE(fixed.ctl_changed);
    CHECK_FALSE(fixed.opened);
    // (RC3.0.2: even before frame glue sets carousel, holding L/R skips arming fresh_ so QuickSwap never freezes Link)
    const auto untold = run(false);
    CHECK_FALSE(untold.ctl_changed);
    CHECK(untold.left_kept);
    CHECK(untold.r_kept);
    CHECK_FALSE(untold.opened);
#ifdef OCARINA_SELF_TEST_HAS_QS_NOPAUSE
    // rc2-qs-nopause's own rule for controller 0 with her word as the module read it: her R is the game's open trigger
    {
        namespace np = CoopLocalQsNoPause;
        Rig rig;
        rig.Step(0);
        rig.in.seat[0].carousel = true;
        rig.Step(self::kR);
        const std::uint64_t pad = self::kR | self::kLeft;
        rig.Step(pad);
        const std::uint64_t seen = rig.live.OnModuleRead(1, pad, 2000);
        qs::Switches sw;
        qs::Snapshot snap;
        snap.on = true, snap.owner = 1, snap.ready = true;   // (armed: no lock yet)
        qs::ExtraPads pads{};
        pads[0].there = true, pads[0].buttons = seen;
        std::int32_t stick[4] = {};
        np::PadIn in;
        in.own = 0, in.filtered = qs::Filter(sw, snap, 0, stick, pads, nullptr);
        in.route_seat = 1, in.keep_open = true;
        CHECK((np::ForPad(in).word & np::kOpen) == self::kR);
        // and its drop's "does she still hold L or R" is the same read
        np::Live live{np::Switches{}};
        CHECK((seen & np::kOpen) != 0);
    }
#endif
}

TEST_CASE("ocarina self: nothing opens while she holds L or R, and an Ocarina that is out ends when her carousel comes up") {
    Rig rig;
    rig.Step(0);
    rig.Step(self::kR);
    rig.Step(self::kR | self::kLeft);   // (no carousel armed: the quick swap may be off for her seat)
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    CHECK(Has(rig.said, "opened nothing: she holds L or R (her quick swap's buttons)"));
    rig.Step(0);
    rig.Step(self::kL | self::kLeft);
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    // out, then her carousel is said to be up (it cannot start from her pad then; another build's path): hers ends
    rig.Step(0);
    rig.OpenAndPlay();
    REQUIRE(rig.live.PhaseOf(1) == Phase::playing);
    rig.Step(self::kL);
    rig.Jobs();
    rig.in.seat[0].carousel = true;
    rig.Step(0);
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    CHECK(Has(rig.said, "player 2's Ocarina ends: her quick swap came up"));
    const std::vector<Job> jobs = rig.Jobs();
    REQUIRE(jobs.size() == 2);
    CHECK(jobs[0].kind == Job::Kind::note_off);
    CHECK(jobs[1].kind == Job::Kind::play);
    CHECK(jobs[1].name == "Wait");
    CHECK(jobs[1].restore);
    CHECK_FALSE(rig.live.Covered(1));
    CHECK(rig.live.OnModuleRead(1, self::kL | self::kLeft, 1) == (self::kL | self::kLeft));
}

TEST_CASE("ocarina self: her d-pad left again hands over to the game's Ocarina, which is hers there (review B2)") {
    Both b;
    b.Out();
    REQUIRE(b.rig.live.PhaseOf(1) == Phase::playing);
    // her first press never reached controller 0 or the module's readers
    CHECK(b.owner == -1);
    CHECK(b.rig.live.HandPolls() == 0);
    // her d-pad left again: held on controller 0 from this very poll, and the module's readers see her press
    std::uint64_t word = b.Frame(self::kLeft);
    CHECK(b.rig.live.HandingOver(1));
    CHECK((word & self::kLeft) != 0);
    CHECK((b.Seen() & self::kLeft) != 0);
    CHECK((b.Seen() & (self::kL | self::kR)) == 0);
    CHECK(Has(b.rig.said, "player 2 pressed d-pad left again: over to the game's Ocarina"));
    CHECK(b.rig.live.PhaseOf(1) == Phase::playing);   // (hers stays out until the game's is seen)
    // she lets go at once: the press stays on controller 0 (a tap of hers is a whole press for the game)
    word = b.Frame(0);
    CHECK((word & self::kLeft) != 0);
    word = b.Frame(0);
    CHECK((word & self::kLeft) != 0);
    CHECK(b.owner == -1);
    // the game opens its Ocarina: player 1's Link plays an Ocarina command, the event flag is up
    b.p1 = "DemoOcarina";
    word = b.Frame(0);
    CHECK(b.rig.live.PhaseOf(1) == Phase::idle);
    CHECK_FALSE(b.rig.live.HandingOver(1));
    CHECK(Has(b.rig.said, "player 2's Ocarina ends: handed over: the game's Ocarina is out"));
    CHECK(b.owner == 1);   // coop_local_ocarina_p2.h: her press opened it, her pad plays it, her B puts it away
    CHECK((word & self::kLeft) == 0);   // (nothing is put in any more)
    // her Player is asked for its stand back (rc2-auto-3 poses Saria from Link from here)
    const std::vector<Job> jobs = b.rig.Jobs();
    REQUIRE(jobs.size() == 1);
    CHECK(jobs[0].kind == Job::Kind::play);
    CHECK(jobs[0].name == "Wait");
    // while the game's Ocarina is up nothing of her pad is kept from anyone (the views may stay split: rc2-auto-9)
    b.rig.anim = "Wait";
    CHECK_FALSE(b.rig.live.Covered(1));
    word = b.Frame(self::kL | self::kLeft | self::kA);
    CHECK(b.Seen() == (self::kL | self::kLeft | self::kA));
    CHECK(word == (self::kL | self::kLeft | self::kA));   // (controller 0 is her pad: she plays the game's notes)
    CHECK(b.rig.live.PadCtl(0, 0x200, 0x100, b.t) == 0x200);
    CHECK(b.rig.live.NodeMask(1, b.t) == 0);
    // her B puts the game's Ocarina away; then her d-pad left is her own Ocarina again
    b.Frame(self::kB);
    b.Frame(0);
    b.p1 = "Wait";
    b.Frames(5);
    CHECK(b.owner == -1);
    CHECK(b.rig.live.Covered(1));
    b.Frame(self::kLeft);
    CHECK(b.rig.live.PhaseOf(1) == Phase::asked);
    CHECK(Count(b.rig.said, "takes out her own Ocarina") == 2);
}

TEST_CASE("ocarina self: a hand-over the game does not answer leaves her own Ocarina out, and the press is not held on") {
    Both b;
    b.p1 = "Run";   // (player 1's Link cannot take it out now, or the game ignores the press)
    b.Out();
    std::uint64_t word = b.Frame(self::kLeft);
    REQUIRE(b.rig.live.HandingOver(1));
    CHECK((word & self::kLeft) != 0);
    // held kHandHoldMs at most, whatever her pad does
    int held = 1;
    for (int i = 0; i < 30; i++)
        if ((b.Frame(self::kLeft) & self::kLeft) != 0) held++;
    CHECK(held * 16 <= self::kHandHoldMs + 16);
    CHECK(held >= 6);
    CHECK((b.rig.live.OnFirstPad(0, b.t) & self::kLeft) == 0);
    b.Frames(static_cast<int>(self::kHandFrames));
    CHECK_FALSE(b.rig.live.HandingOver(1));
    CHECK(b.rig.live.PhaseOf(1) == Phase::playing);
    CHECK(Has(b.rig.said, "the game's Ocarina did not open for player 2's second press (nothing in 45 frames; player 1's Link "
                          "plays 'Run'): her own Ocarina stays out"));
    CHECK(b.owner == -1);
    // her notes still play, and she can ask again
    b.Frame(self::kL);
    CHECK(Has(b.rig.said, "player 2 plays note 1: Ocarina_D"));
    b.Frame(0);
    b.Frame(self::kLeft);
    CHECK(b.rig.live.HandingOver(1));
    // her B during it: put away, nothing held on controller 0 any more
    word = b.Frame(self::kB);
    CHECK(b.rig.live.PhaseOf(1) == Phase::closing);
    CHECK_FALSE(b.rig.live.HandingOver(1));
    CHECK((word & self::kLeft) == 0);
    // a clock far off never holds anything
    CHECK(b.rig.live.OnFirstPad(0x5, b.t + 100000) == 0x5);
    CHECK(b.rig.live.OnFirstPad(0x5, 1) == 0x5);
}

TEST_CASE("ocarina self: no hand-over under a quick swap, with SONG=0, on a bounce or under a pause") {
    {   // a quick swap of anyone's: her second press would move its cursor on controller 0
        Both b;
        b.Out();
        b.rig.in.quick_swap = true;
        const std::uint64_t word = b.Frame(self::kLeft);
        CHECK_FALSE(b.rig.live.HandingOver(1));
        CHECK((word & self::kLeft) == 0);
        CHECK(Has(b.rig.said, "player 2's second press hands nothing over: a quick swap is up"));
        // and one that comes up while she hands over ends the hand-over
        b.rig.in.quick_swap = false;
        b.Frame(0);
        CHECK((b.Frame(self::kLeft) & self::kLeft) != 0);
        b.rig.in.quick_swap = true;
        CHECK((b.Frame(0) & self::kLeft) == 0);
        CHECK_FALSE(b.rig.live.HandingOver(1));
        CHECK(Has(b.rig.said, "second press (a quick swap came up): her own Ocarina stays out"));
        CHECK(b.rig.live.PhaseOf(1) == Phase::playing);
    }
    {   // SONG=0: notes only, as round 1
        Both b(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_SONG", "0"}}));
        CHECK_FALSE(b.rig.live.Switch().song);
        b.Out();
        CHECK_FALSE(b.rig.live.StaffNow(1).song);
        const std::uint64_t word = b.Frame(self::kLeft);
        CHECK_FALSE(b.rig.live.HandingOver(1));
        CHECK(word == 0);
        CHECK((b.Seen() & self::kLeft) == 0);
        CHECK(b.rig.live.PhaseOf(1) == Phase::playing);
    }
    {   // a second edge within kHandMinFrames of the first (a bouncing d-pad) is not a second press
        Both b;
        b.Frame(0);
        b.Frame(self::kLeft);
        b.Frame(0);
        const std::uint64_t word = b.Frame(self::kLeft);
        CHECK_FALSE(b.rig.live.HandingOver(1));
        CHECK(word == 0);
    }
    {   // a pause over it (the picture whole): the hand-over is dropped with the rest, nothing is put in
        Both b;
        b.Out();
        CHECK((b.Frame(self::kLeft) & self::kLeft) != 0);
        b.rig.in.split = false;
        CHECK((b.Frame(0) & self::kLeft) == 0);
        CHECK_FALSE(b.rig.live.HandingOver(1));
        CHECK(b.rig.live.PhaseOf(1) == Phase::playing);
    }
    {   // off: OnFirstPad never changes a word
        Both b(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF", "0"}}));
        b.Frame(0);
        CHECK(b.Frame(self::kLeft) == 0);
        b.Frames(20);
        CHECK(b.Frame(self::kLeft) == 0);
        CHECK(b.rig.live.HandPolls() == 0);
    }
}

TEST_CASE("ocarina self: her Player's input nodes are held as its pad read is (found in fix round 2)") {
    Rig rig(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_PRESS", "idle"}}));
    rig.live.SetControllers({0x200, 0, 0}, 0x400);
    CHECK(rig.live.NodeMask(1, 1000) == 0);   // (nothing covered yet)
    rig.Step(0);
    CHECK(rig.live.NodeMask(1, 1000) == 0);
    // her press: everything, for as long as the pad read is on the idle controller
    rig.live.OnModuleRead(1, self::kLeft, 1000);
    CHECK(rig.live.NodeMask(1, 1010) == self::kAllBits);
    CHECK(rig.live.PadCtl(0, 0x200, 0x100, 1010) == 0x400);
    CHECK(rig.live.NodeMask(1, 1000 + self::kFreshMs) == self::kAllBits);
    CHECK(rig.live.NodeMask(1, 1001 + self::kFreshMs) == 0);
    CHECK(rig.live.NodeMask(2, 1010) == 0);   // (another seat)
    CHECK(rig.live.NodeMask(0, 1010) == 0);
    CHECK(rig.live.NodeMask(4, 1010) == 0);
    // out: everything, whatever the clock says (her note buttons never reach her Player)
    rig.Step(self::kLeft);
    REQUIRE(rig.live.IsOut(1));
    CHECK(rig.live.NodeMask(1, 900000) == self::kAllBits);
    // under a pause, in an event and under her own carousel: nothing
    rig.in.split = false;
    rig.Step(0);
    CHECK(rig.live.NodeMask(1, 900000) == 0);
    rig.in.split = true;
    rig.Step(0);
    CHECK(rig.live.NodeMask(1, 900000) == self::kAllBits);
    rig.in.seat[0].carousel = true;
    rig.Step(0);
    CHECK(rig.live.NodeMask(1, 900000) == 0);
    // HOLD=0: her Player keeps her pad, nodes and all
    Rig loose(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_HOLD", "0"}}));
    loose.Step(self::kLeft);
    REQUIRE(loose.live.IsOut(1));
    CHECK(loose.live.NodeMask(1, 5) == 0);
}

TEST_CASE("ocarina self: PRESS=strip takes only the cross out of her controller for her press, and puts it back (review S1)") {
    CHECK(Env({}).strip);   // (RC3.0.2: strip by default, PRESS=idle for legacy)
    CHECK(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_PRESS", "strip"}}).strip);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_PRESS", "idle"}}).strip);
    Rig rig(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_PRESS", "strip"}}));
    REQUIRE(rig.live.Strip());
    const std::uint64_t first = 0x100, hers = 0x20000, idle = 0x400;
    Memory m;
    // her controller: shield and a button held (bits 6 and 0), the cross's left (say bit 17)
    const std::uint32_t held = (1u << 17) | (1u << 6) | 1u;
    m.Put<std::uint32_t>(hers + 0x8, held);
    m.Put<std::uint32_t>(hers + 0xc, 1u << 17);
    m.Put<std::uint32_t>(hers + 0x114, held);
    rig.live.SetControllers({hers, 0, 0}, idle);
    rig.anim = "ShieldGuard";   // (she holds her shield up: no Ocarina opens)
    rig.Step(0);
    // nothing pressed: nothing is read or written
    CHECK(rig.live.PadCtl(0, hers, first, 1000, m.Read(), m.Write()) == hers);
    CHECK(m.Get<std::uint32_t>(hers + 0x8) == held);
    // her press: her Link keeps HER controller, without the cross; its nodes lose the cross alone
    rig.live.OnModuleRead(1, self::kLeft, 1000);
    rig.Step(self::kLeft);
    REQUIRE(rig.live.PhaseOf(1) == Phase::idle);
    CHECK(rig.live.PadCtl(0, hers, first, 1010, m.Read(), m.Write()) == hers);
    CHECK(m.Get<std::uint32_t>(hers + 0x8) == ((1u << 6) | 1u));
    CHECK(m.Get<std::uint32_t>(hers + 0xc) == 0);
    CHECK(m.Get<std::uint32_t>(hers + 0x114) == ((1u << 6) | 1u));
    CHECK(rig.live.NodeMask(1, 1010) == self::kCrossBits);
    CHECK(rig.live.PadCtl(2, hers, first, 1010, m.Read(), m.Write()) == first);   // (the menus: as before)
    // its stick read: her own controller, the very bits back
    CHECK(rig.live.PadCtl(1, hers, first, 1010, m.Read(), m.Write()) == hers);
    CHECK(m.Get<std::uint32_t>(hers + 0x8) == held);
    CHECK(m.Get<std::uint32_t>(hers + 0xc) == (1u << 17));
    CHECK(m.Get<std::uint32_t>(hers + 0x114) == held);
    CHECK(rig.live.CrossReads() == 1);
    CHECK(rig.live.HeldReads() == 0);
    // the bits come back even when she is not covered any more by the stick read (her carousel came up between)
    CHECK(rig.live.PadCtl(0, hers, first, 1020, m.Read(), m.Write()) == hers);
    CHECK(m.Get<std::uint32_t>(hers + 0x8) == ((1u << 6) | 1u));
    rig.in.seat[0].carousel = true;
    rig.Step(self::kLeft);
    CHECK(rig.live.PadCtl(1, hers, first, 1030, m.Read(), m.Write()) == hers);
    CHECK(m.Get<std::uint32_t>(hers + 0x8) == held);
    rig.in.seat[0].carousel = false;
    rig.Step(self::kLeft);
    // a controller that cannot be read or written: the idle controller, as without strip
    Memory none;
    rig.live.OnModuleRead(1, self::kLeft, 2000);
    CHECK(rig.live.PadCtl(0, hers, first, 2010, none.Read(), none.Write()) == idle);
    CHECK(rig.live.PadCtl(0, hers, first, 2010) == idle);
    // with her Ocarina out: her whole pad is kept back, strip or not
    rig.anim = "Wait";
    rig.Step(0);
    rig.Step(self::kLeft);
    REQUIRE(rig.live.IsOut(1));
    CHECK(rig.live.PadCtl(0, hers, first, 500000, m.Read(), m.Write()) == idle);
    CHECK(rig.live.PadCtl(1, hers, first, 500000, m.Read(), m.Write()) == idle);
    CHECK(rig.live.NodeMask(1, 500000) == self::kAllBits);
    CHECK(m.Get<std::uint32_t>(hers + 0x8) == held);
    // PRESS=idle never reads or writes her controller
    Rig plain(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_PRESS", "idle"}}));
    Memory locked;
    locked.fail_writes = true;
    plain.live.SetControllers({hers, 0, 0}, idle);
    plain.Step(0);
    plain.live.OnModuleRead(1, self::kLeft, 1000);
    CHECK(plain.live.PadCtl(0, hers, first, 1010, m.Read(), locked.Write()) == idle);
    CHECK(plain.live.NodeMask(1, 1010) == self::kAllBits);
    CHECK(plain.live.CrossReads() == 0);
}

TEST_CASE("ocarina self: the test switch's words, and off then on in a running game") {
    CHECK(self::CtlFrom("") == self::Ctl{});
    CHECK(self::CtlFrom("off\n").on == false);
    CHECK(self::CtlFrom("0").on == false);
    CHECK(self::CtlFrom("on").on == true);
    CHECK(self::CtlFrom(" 1 \r\n").on == true);
    CHECK_FALSE(self::CtlFrom("off").strip.has_value());
    CHECK(self::CtlFrom("on strip").strip == true);
    CHECK(self::CtlFrom("on\tstrip\nidle").strip == false);   // (the last of a kind wins)
    CHECK(self::CtlFrom("off on").on == true);
    CHECK(self::CtlFrom("offf onn strap") == self::Ctl{});     // (anything else is left out)
    Rig rig;
    rig.live.SetControllers({0x200, 0, 0}, 0x400);
    rig.OpenAndPlay();
    rig.Step(self::kL);
    rig.Jobs();
    REQUIRE(rig.live.IsOut(1));
    // off: her Ocarina ends with her stand back, and nothing is kept from any reader
    rig.live.SetRun(false);
    rig.Step(self::kL);
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    CHECK(Has(rig.said, "player 2's Ocarina ends: turned off by the test switch"));
    const std::vector<Job> jobs = rig.Jobs();
    REQUIRE(jobs.size() == 2);
    CHECK(jobs[0].kind == Job::Kind::note_off);
    CHECK(jobs[1].name == "Wait");
    CHECK(rig.live.ActorNow(1) == kActor);   // (her stand's play call is still made for her Player)
    CHECK_FALSE(rig.live.Covered(1));
    const std::uint64_t word = self::kLeft | self::kL | self::kR;
    CHECK(rig.live.OnModuleRead(1, word, 1000) == word);
    CHECK(rig.live.PadCtl(2, 0x200, 0x100, 1001) == 0x200);
    CHECK(rig.live.PadCtl(0, 0x200, 0x100, 1001) == 0x200);
    CHECK(rig.live.NodeMask(1, 1001) == 0);
    rig.anim = "Wait";
    rig.Step(0);
    const std::size_t lines = rig.said.size();
    rig.Step(self::kLeft);   // her d-pad left is the game's now: nothing opens, nothing is said
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    CHECK(rig.said.size() == lines);
    // on again while she still holds it: no press; a new press opens hers
    rig.live.SetRun(true);
    rig.Step(self::kLeft);
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    CHECK(rig.live.Covered(1));
    rig.Step(0);
    rig.Step(self::kLeft);
    CHECK(rig.live.PhaseOf(1) == Phase::asked);
    // the strip word at run time
    CHECK(rig.live.Strip());
    rig.live.SetStrip(false);
    CHECK_FALSE(rig.live.Strip());
    rig.live.SetStrip(true);
    CHECK(rig.live.Strip());
}

TEST_CASE("ocarina self: an event that keeps the views split covers nothing (the game's Ocarina in her half)") {
    Rig rig;
    rig.live.SetControllers({0x200, 0, 0}, 0x400);
    rig.Step(0);
    REQUIRE(rig.live.Covered(1));
    rig.in.event = true;   // (rc2-auto-9: the game's Ocarina her press opened keeps the split)
    rig.Step(0);
    CHECK_FALSE(rig.live.Covered(1));
    const std::uint64_t word = self::kLeft | self::kL | self::kA;
    CHECK(rig.live.OnModuleRead(1, word, 1000) == word);
    for (int site = 0; site < 6; site++) CHECK(rig.live.PadCtl(site, 0x200, 0x100, 1001) == 0x200);
    CHECK(rig.live.NodeMask(1, 1001) == 0);
    rig.in.event = false, rig.in.game_ocarina = true;
    rig.Step(0);
    CHECK_FALSE(rig.live.Covered(1));
    rig.in.game_ocarina = false;
    rig.Step(0);
    CHECK(rig.live.Covered(1));
}

TEST_CASE("ocarina self: a note's stop is never left out, and left-out starts are said (review S2)") {
    Rig rig;
    rig.OpenAndPlay();
    // 100 notes and no calc thread to take them
    for (int i = 0; i < 100; i++) {
        rig.Step(i % 2 == 0 ? self::kL : self::kX);
        rig.Step(0);
    }
    CHECK(rig.live.DroppedJobs() > 0);
    int on = 0, off = 0;
    for (const Job& j : rig.Jobs()) {
        if (j.kind == Job::Kind::note_on) on++;
        if (j.kind == Job::Kind::note_off) off++;
    }
    CHECK(off == 100);
    CHECK(on < 100);
    CHECK(on >= 16);
    CHECK(on + static_cast<int>(rig.live.DroppedJobs()) == 100);
    CHECK(Has(rig.said, "note starts were not passed on so far"));
    // her B's stand back is never left out either, with the queue full of starts
    Rig full;
    full.OpenAndPlay();
    for (int i = 0; i < 40; i++) {
        full.Step(self::kL);
        full.Step(0);
    }
    full.Step(self::kB);
    const std::vector<Job> jobs = full.Jobs();
    REQUIRE_FALSE(jobs.empty());
    CHECK(jobs.back().kind == Job::Kind::play);
    CHECK(jobs.back().name == "Wait");
    CHECK(jobs.back().restore);
    // and nothing grows without end when no calc thread ever comes
    Rig endless;
    endless.OpenAndPlay();
    for (int i = 0; i < 600; i++) {
        endless.Step(self::kL);
        endless.Step(0);
    }
    CHECK(endless.live.Jobs() <= self::kMostJobsEver);
}

TEST_CASE("ocarina self hands: a sound whose handle cannot be kept ends the note sounds for the run (review S2)") {
    Rig rig;
    Memory m;
    m.Put<std::uint32_t>(kActor + self::game::kActorState, self::game::kStatePresent);
    self::Hands hands;
    rig.OpenAndPlay();
    rig.Step(self::kL);
    REQUIRE(hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0));                 // the block
    auto c = hands.Next(rig.live, kMain, m.Read(), m.Write(), true, kBlock);
    REQUIRE(c);
    CHECK(c->function == kMain + self::game::kNoteStart);
    const std::uint64_t sound = 0x7777000;
    m.Put<std::uint32_t>(sound + self::game::kSoundSerial, 9u);
    m.fail_write_at = kBlock + self::block::kHandles;
    CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), true, sound));
    CHECK(hands.Sound(1) == 0);
    CHECK(hands.Mute());
    rig.Step(self::kL);
    CHECK(Has(rig.said, "the sound's handle could not be kept"));
    // no further note is started
    m.fail_write_at = 0;
    rig.Step(0);
    rig.Step(self::kX);
    CHECK_FALSE(hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0));
    CHECK(rig.live.Jobs() == 0);
}

TEST_CASE("ocarina self hands: her stand's name never waits on a cell, the plain Wait is asked instead (review S5)") {
    Rig rig(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_FROM", "any"}}));
    Memory m;
    m.Put<std::uint32_t>(kActor + self::game::kActorState, self::game::kStatePresent);
    self::Hands hands;
    const auto drain = [&] {
        std::vector<std::uint64_t> names;   // the name pointer of each play request made
        auto c = hands.Next(rig.live, kMain, m.Read(), m.Write(), false, 0);
        while (c) {
            const bool malloc = c->function == kMain + self::game::kMalloc;
            if (c->function == kMain + self::game::kPlayAs) names.push_back(m.Get<std::uint64_t>(kBlock + 0x08));
            c = hands.Next(rig.live, kMain, m.Read(), m.Write(), true, malloc ? kBlock : 1);
        }
        return names;
    };
    // cell 0 is the plain stand from the start, the command gets the next one
    rig.anim = "Wait";
    rig.Step(self::kLeft);
    std::vector<std::uint64_t> names = drain();
    REQUIRE(names.size() == 1);
    CHECK(m.Text(kBlock + self::block::kNames) == "Wait");
    CHECK(names[0] == kBlock + self::block::kNames + self::block::kNameCell);
    CHECK(m.Text(names[0]) == "DemoOcarina");
    // sessions from many different stands: each put-away's own name while cells are left, then the plain stand
    std::uint64_t last = 0;
    for (int i = 0; i < 16; i++) {
        const std::string stand = "Stand" + std::to_string(i);
        if (i > 0) {
            rig.anim = stand;
            rig.Step(0);
            rig.Step(self::kLeft);
        } else {
            rig.Step(0);
        }
        rig.in.seat[0].anim = std::string_view(rig.anim);
        rig.anim = "DemoOcarina";
        rig.Steps(3);
        rig.Step(self::kB);
        rig.anim = i > 0 ? stand : "Wait";
        rig.Steps(static_cast<int>(self::kCloseFrames) + 1);
        names = drain();
        REQUIRE_FALSE(names.empty());
        last = names.back();
        if (i > 0 && i <= self::block::kNameCells - 2) CHECK(m.Text(last) == stand);
    }
    CHECK(last == kBlock + self::block::kNames);   // (no cell left: the plain stand)
    CHECK(m.Text(last) == "Wait");
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    rig.Step(0);
    CHECK(Count(rig.said, "no name cell left for 'Stand") == 1);
    CHECK_FALSE(Has(rig.said, "no room for the command"));
}

TEST_CASE("ocarina self: each session has its own log lines, late in a long run too (review S6)") {
    Rig rig;
    for (int i = 0; i < 2500; i++) {
        rig.Step(self::kLeft);
        rig.Step(self::kB);
        rig.Steps(static_cast<int>(self::kCloseFrames) + 1);
        rig.Jobs();
    }
    // every one of them said its three lines, and the run's flood guard holds
    CHECK(rig.said.size() <= static_cast<std::size_t>(self::kMostLines));
    rig.said.clear();
    Rig late;
    for (int i = 0; i < 300; i++) {
        late.Step(self::kLeft);
        late.Step(self::kB);
        late.Steps(static_cast<int>(self::kCloseFrames) + 1);
        late.Jobs();
    }
    CHECK(Count(late.said, "takes out her own Ocarina") == 300);
    CHECK(Count(late.said, "pressed B: her Ocarina is put away") == 300);
    CHECK(Count(late.said, "Ocarina is away after") == 300);
    // one session cannot say more than kSeatLines, however long it is
    Rig one;
    one.anim = "Wait";
    one.Step(self::kLeft);
    for (int i = 0; i < 400; i++) {   // (the game keeps putting her stand back: asked again and again)
        one.anim = "DemoOcarina";
        one.Steps(static_cast<int>(self::kSteadyFrames) + 2);
        one.anim = "Wait";
        one.Steps(static_cast<int>(self::kLostFrames) + 1);
    }
    CHECK(one.said.size() <= static_cast<std::size_t>(self::kSeatLines));
    // refusals: six in a row, then quiet until a session opens
    Rig moving;
    moving.anim = "Run";
    for (int i = 0; i < 20; i++) {
        moving.Step(0);
        moving.Step(self::kLeft);
    }
    CHECK(Count(moving.said, "opened nothing: she must stand still first") == self::kRefusals);
    moving.anim = "Wait";
    moving.Step(0);
    moving.Step(self::kLeft);
    moving.Step(self::kB);
    moving.Steps(static_cast<int>(self::kCloseFrames) + 1);
    moving.anim = "Run";
    moving.Step(0);
    moving.Step(self::kLeft);
    CHECK(Count(moving.said, "opened nothing: she must stand still first") == self::kRefusals + 1);
}

TEST_CASE("ocarina self: a Player that kept the command is asked from try 1 again, a restless one ends bare (review S7)") {
    Rig rig;
    rig.Step(self::kLeft);
    rig.Jobs();
    // three stand-ins of the game's, each after the pose held for a while: asked again each time, never bare
    for (int i = 0; i < 3; i++) {
        rig.anim = "DemoOcarina";
        rig.Steps(static_cast<int>(self::kSteadyFrames) + 2);
        REQUIRE(rig.live.PhaseOf(1) == Phase::playing);
        rig.anim = "Wait";
        rig.Steps(static_cast<int>(self::kLostFrames));
        CHECK(rig.live.PhaseOf(1) == Phase::asked);
    }
    CHECK(Count(rig.said, "asked again (try 1)") == 3);
    CHECK_FALSE(Has(rig.said, "notes and staff only"));
    // a game that puts her stand back every time, for good: twelve asks in the session, then notes and staff only
    for (int i = 0; i < 20 && rig.live.PhaseOf(1) != Phase::bare; i++) {
        rig.anim = "DemoOcarina";
        rig.Steps(static_cast<int>(self::kSteadyFrames) + 2);
        rig.anim = "Wait";
        rig.Steps(static_cast<int>(self::kLostFrames));
    }
    CHECK(rig.live.PhaseOf(1) == Phase::bare);
    CHECK(Has(rig.said, "back on her Player 12 times: notes and staff only"));
    int plays = 0;
    for (const Job& j : rig.Jobs())
        if (j.kind == Job::Kind::play && !j.restore) plays++;
    CHECK(plays == 11);   // (the first ask's job was taken above)
    // quick losses, before the pose held kSteadyFrames: three tries, as before
    Rig quick;
    quick.Step(self::kLeft);
    for (int i = 0; i < 3; i++) {
        quick.anim = "DemoOcarina";
        quick.Steps(10);
        quick.anim = "Wait";
        quick.Steps(static_cast<int>(self::kLostFrames));
    }
    CHECK(quick.live.PhaseOf(1) == Phase::bare);
    CHECK(Has(quick.said, "back on her Player 3 times: notes and staff only"));
}

TEST_CASE("ocarina staff: the prompt names the hand-over with her d-pad key, and the line fits the strip") {
    self::Staff st;
    st.open = true, st.ready = true, st.song = true;
    const staff::Box view{960, 0, 960, 1080};
    const staff::Layout l = staff::Place(view, 1920, 1080, st);
    REQUIRE(l.bar);
    REQUIRE(l.texts.size() == 3);
    CHECK(l.texts[0].s == "Play a note");
    CHECK(l.texts[1].s == "Play a song");
    CHECK(l.texts[2].s == "Cancel");
    // the pieces after the parchment: L R Y X A, her d-pad key, B, from left to right, all inside the strip
    std::vector<staff::Art> keys;
    float x = l.bar->x;
    for (std::size_t i = 1; i < l.pieces.size(); i++) {
        const staff::Piece& p = l.pieces[i];
        keys.push_back(p.art);
        CHECK(p.at.x >= x);
        x = p.at.x + p.at.w;
        CHECK(p.at.y >= l.bar->y);
        CHECK(p.at.y + p.at.h <= l.bar->y + l.bar->h + 0.01f);
    }
    CHECK(x <= l.bar->x + l.bar->w);
    CHECK(keys == std::vector<staff::Art>{staff::Art::KeyL, staff::Art::KeyR, staff::Art::KeyY, staff::Art::KeyX, staff::Art::KeyA,
                                          staff::Art::KeyPad, staff::Art::KeyB});
    CHECK(l.texts[1].x > l.pieces[5].at.x);                       // "Play a song" comes after the note keys
    CHECK(l.pieces[6].at.x > l.texts[1].x);                       // and its key after it
    CHECK(l.texts[2].x > l.pieces[6].at.x + l.pieces[6].at.w);    // then "Cancel"
    // SONG=0: the line as round 1 had it
    st.song = false;
    const staff::Layout plain = staff::Place(view, 1920, 1080, st);
    REQUIRE(plain.texts.size() == 2);
    CHECK(plain.texts[1].s == "Cancel");
    for (const staff::Piece& p : plain.pieces) CHECK(p.art != staff::Art::KeyPad);
    // a font twice as wide: the whole line is made smaller, and still fits
    st.song = true;
    const staff::Layout wide = staff::Place(view, 1920, 1080, st, [](float px, const std::string& s) {
        return px * 1.4f * static_cast<float>(s.size());
    });
    REQUIRE(wide.bar);
    REQUIRE(wide.texts.size() == 3);
    CHECK(wide.texts[0].px < l.texts[0].px);
    CHECK(wide.texts[0].x >= wide.bar->x);
    const staff::Piece& b = wide.pieces.back();
    CHECK(b.art == staff::Art::KeyB);
    CHECK(b.at.x + b.at.w <= wide.bar->x + wide.bar->w);
    CHECK(b.at.w < l.pieces.back().at.w);
    // the session fills the staff's hand-over fields from its switches
    Rig rig(Env({{"LICHII_COOP_LOCAL_OCARINA_SELF_DPAD", "up"}}));
    rig.Step(self::kUp);
    CHECK(rig.live.StaffNow(1).song);
    CHECK(rig.live.StaffNow(1).open_key == self::kUp);
    // the strip's picture and the d-pad key's, by the button that opens it
    CHECK(std::string(staff::ArtFile(staff::Art::Bar)) == "ocarina/bar.png");
    CHECK(std::string(staff::ArtFile(staff::Art::KeyPad)) == "ocarina/key-dpad-left.png");
    CHECK(std::string(staff::ArtFile(staff::Art::KeyPad, self::kUp)) == "ocarina/key-dpad-up.png");
    CHECK(std::string(staff::ArtFile(staff::Art::KeyPad, self::kRight)) == "ocarina/key-dpad-right.png");
    CHECK(std::string(staff::ArtFile(staff::Art::KeyPad, self::kDown)) == "ocarina/key-dpad-down.png");
    CHECK(std::string(staff::ArtLetter(staff::Art::KeyPad)) == "+");
    CHECK(std::string(staff::ArtGlyphName(staff::Art::KeyL)) == "L");
    CHECK(std::string(staff::ArtGlyphName(staff::Art::KeyR)) == "R");
    CHECK(std::string(staff::ArtGlyphName(staff::Art::KeyA)) == "A");
    CHECK(std::string(staff::ArtGlyphName(staff::Art::KeyY)) == "Y");
    CHECK(std::string(staff::ArtGlyphName(staff::Art::KeyX)) == "X");
    CHECK(std::string(staff::ArtGlyphName(staff::Art::KeyB)) == "B");
    CHECK(std::string(staff::ArtGlyphName(staff::Art::KeyPad, self::kLeft)) == "Left");
    CHECK(std::string(staff::ArtGlyphName(staff::Art::KeyPad, self::kUp)) == "Up");
    CHECK(std::string(staff::ArtGlyphName(staff::Art::KeyPad, self::kRight)) == "Right");
    CHECK(std::string(staff::ArtGlyphName(staff::Art::KeyPad, self::kDown)) == "Down");
    CHECK(std::string(staff::ArtGlyphName(staff::Art::Staff)).empty());
    CHECK(std::string(staff::ArtGlyphName(staff::Art::Shadow)).empty());
    CHECK((staff::kBarTint >> 24) > 0x80);          // (dark, mostly opaque)
    CHECK((staff::kBarTint & 0xffffffu) == 0);
}

TEST_CASE("ocarina self: the frame glue's carousel flag from RC2's own session, from the arm to the end of its fade (review B1)") {
    // coop_local_ocarina_self_game.h: si.carousel = the quick swap's session is active and its owner is the seat's
    // player number (1: player 2). Here RC2's own Session gives that flag to the Rig each frame.
    qs::Session session;
    qs::SessionIn sin;
    sin.can_start = true, sin.may[0] = true, sin.may[1] = true;
    Rig rig;
    rig.Step(0);
    REQUIRE(rig.live.Covered(1));
    const auto frame = [&](std::uint64_t pad) {
        session.Step(sin);
        rig.in.seat[0].carousel = session.Active() && session.Owner() == 1;
        rig.Step(pad);
    };
    // her R: armed, hers, not covered
    sin.holds[1] = true;
    frame(self::kR);
    CHECK(session.Now() == qs::Phase::armed);
    CHECK(rig.in.seat[0].carousel);
    CHECK_FALSE(rig.live.Covered(1));
    // up (the world stopped, its backdrop drawn): her d-pad left moves it, nothing opens
    sin.world_stopped = true, sin.backdrop = true;
    frame(self::kR | self::kLeft);
    CHECK(session.Now() == qs::Phase::open);
    CHECK_FALSE(rig.live.Covered(1));
    CHECK(rig.live.PhaseOf(1) == Phase::idle);
    // she lets R go: closing, still hers through its whole fade, her d-pad left still held opens nothing
    sin.holds[1] = false;
    frame(self::kLeft);
    CHECK(session.Now() == qs::Phase::closing);
    sin.world_stopped = false, sin.backdrop = false;
    int covered_in_fade = 0;
    while (session.Active()) {
        frame(self::kLeft);
        if (session.Active() && rig.live.Covered(1)) covered_in_fade++;
    }
    CHECK(covered_in_fade == 0);
    CHECK_FALSE(rig.in.seat[0].carousel);
    CHECK(rig.live.Covered(1));
    CHECK(rig.live.PhaseOf(1) == Phase::idle);   // (the d-pad left held through it is no new press)
    frame(0);
    frame(self::kLeft);
    CHECK(rig.live.PhaseOf(1) == Phase::asked);
    // player 1's own carousel (seat 0) is never hers: her seat stays covered
    Rig other;
    qs::Session p1s;
    qs::SessionIn p1in;
    p1in.can_start = true, p1in.may[0] = true, p1in.may[1] = true, p1in.holds[0] = true;
    p1s.Step(p1in);
    REQUIRE(p1s.Active());
    CHECK(p1s.Owner() == 0);
    other.in.seat[0].carousel = p1s.Active() && p1s.Owner() == 1;
    other.Step(0);
    CHECK(other.live.Covered(1));
}
