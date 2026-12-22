// Tests for player 1's minimap probe, the left-stick merge fix and player 2's own minimap toggle
// (lichii/hook/coop_local_p1map_probe.h, ledger B022, stream rc2-b022). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_p1map_probe.h"
#include "coop_local_split.h"

namespace {

using namespace CoopLocalP1MapProbe;

}  // namespace

TEST_CASE("p1map probe: the hash is the game's Murmur3, checked on names the saves and the module already know") {
    // Sequence_IsChildhood: found in every round save's progress.sav at 0x11980 (rc2-b022 scratch/re/flags.py).
    CHECK(Hash("Sequence_IsChildhood") == 0xcea220d3u);
    // PlayerStatus.EquipOcarina: coop_local_dpad_row.h's kEquipOcarina.
    CHECK(Hash("PlayerStatus.EquipOcarina") == 0xb72cd3fcu);
    // Short tails (1, 2, 3 bytes) and the empty name.
    CHECK(Hash("") == 0u);
    CHECK(Hash("Pro") == kModePro);
    CHECK(Hash("Normal") == kModeNormal);
    CHECK(Hash("Master") == kModeMaster);
    CHECK(Hash("UI_MapMenuIsUnvisibleByLsPush") == kToggle);
    CHECK(Hash("OptionData.DisplayMode") == kDisplayMode);
}

TEST_CASE("p1map probe: switches, defaults and words") {
    CHECK(ProbeModeFrom(nullptr) == ProbeMode::split);
    CHECK(ProbeModeFrom("") == ProbeMode::split);
    CHECK(ProbeModeFrom("0") == ProbeMode::off);
    CHECK(ProbeModeFrom("off") == ProbeMode::off);
    CHECK(ProbeModeFrom("always") == ProbeMode::always);
    CHECK(ProbeModeFrom("1") == ProbeMode::split);
    // Fix A on by default: the push is NOT merged unless asked for.
    CHECK_FALSE(MergeLsFrom(nullptr));
    CHECK_FALSE(MergeLsFrom("0"));
    CHECK(MergeLsFrom("1"));
    CHECK(MergeLsFrom("on"));
    // Fix B on by default.
    CHECK(P2ToggleFrom(nullptr));
    CHECK(P2ToggleFrom("1"));
    CHECK_FALSE(P2ToggleFrom("0"));
    CHECK_FALSE(P2ToggleFrom("off"));
}

TEST_CASE("p1map probe: left-stick pushes are counted on the rising edge per seat") {
    LsWatch w;
    CHECK_FALSE(w.Step(0, 0, 100));
    CHECK(w.Step(0, kLsPush, 110));
    CHECK_FALSE(w.Step(0, kLsPush | 1, 120));   // held, plus A: no new push
    CHECK_FALSE(w.Step(0, 1, 130));
    CHECK(w.Step(0, kLsPush, 140));
    CHECK(w.Last(0).count == 2);
    CHECK(w.Last(0).ms == 140);
    CHECK(w.Last(1).ms == -1);
    CHECK(w.Step(1, kLsPush, 150));
    CHECK_FALSE(w.Last(1).merged);
    w.Merged(1);
    CHECK(w.Last(1).merged);
    w.Merged(0);   // (player 1's own push is never "merged")
    CHECK_FALSE(w.Last(0).merged);
    // Other buttons (A B X Y, StickR 1 << 5) are not the push; out-of-range seats are ignored.
    CHECK_FALSE(w.Step(2, 0xFull | (1ull << 5), 160));
    CHECK_FALSE(w.Step(9, kLsPush, 170));
    CHECK(w.Last(9).count == 0);
}

TEST_CASE("p1map probe: who flipped the game's toggle") {
    Press p1, p2;
    CHECK(WhoFlipped(p1, p2, 1000) == Who::none);
    p1.ms = 600;
    CHECK(WhoFlipped(p1, p2, 1000) == Who::p1);
    CHECK(WhoFlipped(p1, p2, 1700) == Who::none);   // too long ago
    CHECK(WhoFlipped(p1, p2, 500) == Who::none);    // after the flip: not its cause
    p2.ms = 900;
    p2.merged = true;
    CHECK(WhoFlipped(p1, p2, 1000) == Who::p1);     // his own push wins
    p1.ms = -1;
    CHECK(WhoFlipped(p1, p2, 1000) == Who::extra_merged);
    p2.merged = false;
    CHECK(WhoFlipped(p1, p2, 1000) == Who::extra_own);
    CHECK(std::string(WhoText(Who::extra_merged)).find("merged") != std::string::npos);
}

TEST_CASE("p1map probe: the verdict, in the order the causes rule each other out") {
    Facts f;
    CHECK(VerdictOf(f) == Verdict::unread);
    f.toggle = false, f.mode = kModeNormal, f.event = false;
    CHECK(VerdictOf(f) == Verdict::game_shows);   // alone (not split): the canvas does not matter
    f.split = true, f.canvas = Canvas::fitted, f.screen = true;   // (RC2.1: and the game draws MapMenu_00)
    CHECK(VerdictOf(f) == Verdict::game_shows);
    f.canvas = Canvas::not_noted;
    CHECK(VerdictOf(f) == Verdict::module_not_noted);
    f.canvas = Canvas::original;
    CHECK(VerdictOf(f) == Verdict::module_not_fitted);
    f.canvas = Canvas::noted_unread;
    CHECK(VerdictOf(f) == Verdict::module_not_fitted);
    f.canvas = Canvas::unknown;   // (the old HUD fit path: nothing known about the canvas)
    CHECK(VerdictOf(f) == Verdict::game_shows);
    f.event = true;
    CHECK(VerdictOf(f) == Verdict::event);
    f.mode = kModePro;
    CHECK(VerdictOf(f) == Verdict::display_mode);
    f.toggle = true;
    CHECK(VerdictOf(f) == Verdict::toggle);   // the game's own toggle explains it first
    f.toggle.reset(), f.mode = kModeNormal, f.event = false, f.canvas = Canvas::fitted;
    CHECK(VerdictOf(f) == Verdict::unread);
}

TEST_CASE("p1map probe: the line names every reading, and changes are judged without his place") {
    Facts f;
    f.seated = true, f.split = true, f.toggle = true, f.mode = kModeNormal, f.area = 3, f.event = false;
    f.map_type = Hash("Field"), f.canvas = Canvas::fitted, f.scene = "HyruleField_Adult";
    f.pos = std::array<float, 3>{198.3f, 163.2f, 310.0f};
    Press p1, p2;
    p2.ms = 900, p2.count = 2;
    const std::string line = Line(f, p1, p2, 1, 1000);
    for (const char* want : {"minimap probe (B022)", "left-stick minimap toggle is on", "toggle 1", "display mode Normal",
                             "map type Field", "field area 3", "event 0", "fitted into player 1's view", "views split",
                             "player 2 seated", "HyruleField_Adult", "(198.3, 163.2, 310.0)", "player 1 none",
                             "player 2 2, last 100 ms ago", "1 of hers kept out"})
        CHECK_MESSAGE(line.find(want) != std::string::npos, want);
    CHECK(ModeText(std::nullopt) == "unread");
    CHECK(ModeText(kModeMaster) == "Master");
    CHECK(ModeText(0x12345678u) == "0x12345678");
    CHECK(MapTypeText(Hash("Dungeon")) == "Dungeon");
    CHECK(MapTypeText(Hash("MapInvisible_GuideOff")) == "MapInvisible_GuideOff");
    CHECK(MapTypeText(Hash("MapInvisible_GuideOn")) == "MapInvisible_GuideOn");
    CHECK(MapTypeText(Hash("Dungeon_Icon")) == "Dungeon_Icon");
    {
        Facts ad;
        ad.toggle = false, ad.mode = kModeNormal, ad.child = false, ad.dm_time_temple_65 = false;
        CHECK(VerdictOf(ad) == Verdict::adult_story_gate);
        ad.dm_time_temple_65 = true;
        CHECK(VerdictOf(ad) != Verdict::adult_story_gate);
    }
    Facts g = f;
    g.pos = std::array<float, 3>{0, 0, 0};
    CHECK(KeyOf(f) == KeyOf(g));   // his place alone: no new line
    g.toggle = false;
    CHECK_FALSE(KeyOf(f) == KeyOf(g));
    g = f, g.scene = "KokiriForest_Adult";
    CHECK_FALSE(KeyOf(f) == KeyOf(g));
    g = f, g.canvas = Canvas::original;
    CHECK_FALSE(KeyOf(f) == KeyOf(g));
}

TEST_CASE("p1map probe: fix A keeps her left-stick push out of player 1's pad, every other button goes in") {
    Board b;
    std::uint64_t her = kLsPush | 1ull;   // left-stick push + A
    const auto read = [&](int k, std::uint64_t* out) {
        if (k != 1) return false;
        *out = her;
        return true;
    };
    b.Pads(0, 100, false, true, read);
    CHECK(b.Merged(1, her, false) == 1ull);
    CHECK(b.Merged(1, her, false) == 1ull);   // still held: counted once
    CHECK(b.KeptOut() == 1);
    her = 1ull;
    b.Pads(0, 120, false, true, read);
    CHECK(b.Merged(1, her, false) == 1ull);
    her = kLsPush;
    b.Pads(0, 140, false, true, read);
    CHECK(b.Merged(1, her, false) == 0ull);
    CHECK(b.KeptOut() == 2);
    // Off (LICHII_COOP_LOCAL_MERGE_LS=1): merged as before, and the push is marked as merged for the probe.
    CHECK(b.Merged(1, her, true) == kLsPush);
    CHECK(b.Last(1).merged);
    CHECK(b.KeptOut() == 2);
    // A word with no push is untouched; seat 0 (player 1) is never stripped.
    CHECK(b.Merged(1, 0xF0F0ull & ~kLsPush, false) == (0xF0F0ull & ~kLsPush));
    CHECK(b.Merged(0, kLsPush, false) == kLsPush);
}

TEST_CASE("p1map probe: fix B, her own push toggles her minimap only when allowed") {
    Board b;
    std::uint64_t her = 0;
    const auto read = [&](int k, std::uint64_t* out) {
        if (k != 1) return false;
        *out = her;
        return true;
    };
    b.Pads(0, 0, true, true, read);
    CHECK_FALSE(b.P2Hidden());
    her = kLsPush;
    b.Pads(0, 10, true, true, read);
    CHECK(b.P2Hidden());
    CHECK(b.P2Flips() == 1);
    b.Pads(0, 20, true, true, read);   // held
    CHECK(b.P2Flips() == 1);
    her = 0;
    b.Pads(0, 30, true, true, read);
    her = kLsPush;
    b.Pads(0, 40, false, true, read);   // a menu merges the pads (or her carousel is up): no flip
    CHECK(b.P2Hidden());
    CHECK(b.P2Flips() == 1);
    her = 0;
    b.Pads(0, 50, true, true, read);
    her = kLsPush;
    b.Pads(0, 60, true, true, read);
    CHECK_FALSE(b.P2Hidden());
    CHECK(b.P2Flips() == 2);
    // His push never touches her minimap; the switch off never flips it.
    her = 0;
    b.Pads(kLsPush, 70, true, true, read);
    CHECK_FALSE(b.P2Hidden());
    her = kLsPush;
    b.Pads(0, 80, true, false, read);
    CHECK_FALSE(b.P2Hidden());
    CHECK(b.Last(0).count == 1);
    // She leaves: her next seat starts with her minimap shown.
    her = 0;
    b.Pads(0, 90, true, true, read);
    her = kLsPush;
    b.Pads(0, 100, true, true, read);
    CHECK(b.P2Hidden());
    b.P2Reset();
    CHECK_FALSE(b.P2Hidden());
    // No pad for her seat: nothing flips, her push state is let go.
    const auto none = [](int, std::uint64_t*) { return false; };
    b.Pads(0, 110, true, true, none);
    CHECK_FALSE(b.P2Hidden());
}

TEST_CASE("p1map probe: the HUD site's canvas state for MapMenu_00 (HudCanvases::SeenOf)") {
    std::vector<std::uint8_t> mem(0x1000, 0);
    const std::uint64_t base = 0x10000, c1 = base + 0x200;
    const auto at = [&](std::uint64_t a) { return mem.data() + (a - base); };
    CoopLocalSplit::CanvasMtx m{};
    m[0] = 2.0f / 3840, m[5] = 2.0f / 2160, m[10] = 1, m[15] = 1;
    CoopLocalSplit::CanvasMtx stored = m;
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) stored[16 + j * 4 + i] = m[j * 4 + i];
        stored[16 + j * 4 + 1] = -m[j * 4 + 1];
    }
    std::memcpy(at(c1 - CoopLocalSplit::kCanvasScreen), &kMapMenuScreen, 8);
    std::memcpy(at(c1 + CoopLocalSplit::kCanvasMtx), stored.data(), sizeof stored);
    const CoopLocalSplit::HudCanvases::Read read = [&](std::uint64_t a, void* o, std::size_t n) {
        if (a < base || a + n > base + mem.size()) return false;
        std::memcpy(o, at(a), n);
        return true;
    };
    const CoopLocalSplit::HudCanvases::Write write = [&](std::uint64_t a, const void* v, std::size_t n) {
        if (a < base || a + n > base + mem.size()) return false;
        std::memcpy(at(a), v, n);
        return true;
    };
    CoopLocalSplit::HudCanvases h;
    CHECK(CanvasOf(h.SeenOf(kMapMenuScreen)) == Canvas::not_noted);
    CHECK(h.Note(c1, kMapMenuScreen, 1));
    CHECK(CanvasOf(h.SeenOf(kMapMenuScreen)) == Canvas::noted_unread);
    const CoopLocalSplit::Fit half{0.5, 0.5, -0.5, -0.5};
    CHECK(h.Step(false, half, 2, read, write) == 0);   // (settling: the original is read once 2 frames passed)
    CHECK(h.Step(false, half, 3, read, write) == 0);
    CHECK(CanvasOf(h.SeenOf(kMapMenuScreen)) == Canvas::original);
    CHECK(h.Step(true, half, 4, read, write) == 1);
    CHECK(CanvasOf(h.SeenOf(kMapMenuScreen)) == Canvas::fitted);
    CHECK(h.SeenOf(kMapMenuScreen)->canvas == c1);
    CHECK(h.Step(false, half, 5, read, write) == 1);   // whole again: the original
    CHECK(CanvasOf(h.SeenOf(kMapMenuScreen)) == Canvas::original);
    // Another screen's vtable now at that address: dropped, so not noted any more.
    const std::uint64_t other = 0x84c0b710ull;
    std::memcpy(at(c1 - CoopLocalSplit::kCanvasScreen), &other, 8);
    h.Step(true, half, 6, read, write);
    CHECK(CanvasOf(h.SeenOf(kMapMenuScreen)) == Canvas::not_noted);
}

TEST_CASE("p1map probe: the board's canvas and split state") {
    Board b;
    CHECK(b.CanvasNow() == Canvas::unknown);
    CHECK_FALSE(b.SplitNow());
    b.SetCanvas(Canvas::fitted, true);
    CHECK(b.CanvasNow() == Canvas::fitted);
    CHECK(b.SplitNow());
    CHECK(b.KeptOut() == 0);
}

TEST_CASE("p1map probe (RC2.1): the map-hiding area flag, age and visited names are the game's") {
    CHECK(Hash("MapIconDeactivateByAreaActor") == kAreaHider);   // (the renderer's teleport restore uses 0x9a4dd779)
    CHECK(kAreaHider == 0x9a4dd779u);
    CHECK(Hash("Sequence_IsChildhood") == kChildhood);
    CHECK(LocationOf("KokiriForest_Adult") == "KokiriForest");
    CHECK(LocationOf("KokiriForest_Child") == "KokiriForest");
    CHECK(LocationOf("BottomOfTheWell") == "BottomOfTheWell");
    CHECK(LocationOf("_Adult") == "_Adult");   // (nothing left before the tail: kept whole)
    CHECK(LocationOf("") == "");
    // IsVisitLocation.KokiriForest is in GameDataList.Product.110 (hash found there, rc2-b022 scratch/re).
    CHECK(VisitHash("KokiriForest_Adult") == 0x2e315eb6u);
    CHECK(VisitHash("KokiriForest_Child") == VisitHash("KokiriForest_Adult"));
}

TEST_CASE("p1map probe (RC2.1): the verdict with the area flag and the game's own MapMenu_00 drawing") {
    Facts f;
    f.toggle = false, f.mode = kModeNormal, f.event = false, f.split = true, f.canvas = Canvas::fitted;
    CHECK(VerdictOf(f) == Verdict::not_drawn);   // split, the canvas fitted, the game draws no MapMenu_00
    f.screen = true;
    CHECK(VerdictOf(f) == Verdict::game_shows);
    f.split = false, f.screen = false;
    CHECK(VerdictOf(f) == Verdict::game_shows);   // alone: the HUD site's note is not known, so no "not drawn"
    f.split = true;
    f.hider = true;
    CHECK(VerdictOf(f) == Verdict::area_hider);
    f.event = true, f.mode = kModePro;
    CHECK(VerdictOf(f) == Verdict::area_hider);   // the saved area flag explains it before the mode or an event
    f.toggle = true;
    CHECK(VerdictOf(f) == Verdict::toggle);
    f.toggle = false, f.hider = false, f.mode = kModeNormal, f.event = false, f.canvas = Canvas::original;
    CHECK(VerdictOf(f) == Verdict::module_not_fitted);   // a module cause still comes before "not drawn"
    CHECK(std::string(VerdictText(Verdict::not_drawn)).find("GAME does not draw") != std::string::npos);
    CHECK(std::string(VerdictText(Verdict::area_hider)).find("MapIconDeactivateByAreaActor = 1") != std::string::npos);
}

TEST_CASE("p1map probe (RC2.1): the picture budget is shown, and a full one is named as B105, not his minimap") {
    Facts f;
    f.seated = true, f.split = true, f.toggle = false, f.mode = kModeNormal, f.event = false, f.canvas = Canvas::fitted;
    f.scene = "KokiriForest_Adult", f.hider = false, f.child = false, f.visited = true, f.screen = false;
    f.pictures = 30, f.pictures_cap = 60;
    CHECK_FALSE(f.BudgetFull());
    Press none;
    std::string line = Line(f, none, none, 0, 10);
    for (const char* want : {"MapIconDeactivateByAreaActor) 0", "age adult", "IsVisitLocation.KokiriForest 1",
                             "MapMenu_00 NOT drawn", "module pictures 30 of 60, 0 refused", "GAME does not draw"})
        CHECK_MESSAGE(line.find(want) != std::string::npos, want);
    CHECK(line.find("B105") == std::string::npos);
    Facts g = f;
    g.pictures = 60;
    CHECK(g.BudgetFull());
    CHECK_FALSE(KeyOf(f) == KeyOf(g));   // the budget filling up says a new line
    g.pictures = 59, g.pictures_refused = 1;   // (an optional picture refused at the reserve: full for her minimap too)
    CHECK(g.BudgetFull());
    line = Line(g, none, none, 0, 10);
    CHECK(line.find("FULL: player 2's minimap picture cannot be made, ledger B105") != std::string::npos);
    CHECK(line.find("does not hide player 1's game minimap") != std::string::npos);
    Facts h = f;
    h.pictures = 31;   // a count alone moving is no new line
    CHECK(KeyOf(f) == KeyOf(h));
    h = f, h.child = true;
    CHECK_FALSE(KeyOf(f) == KeyOf(h));
    h = f, h.hider = true;
    CHECK_FALSE(KeyOf(f) == KeyOf(h));
    h = f, h.screen = true;
    CHECK_FALSE(KeyOf(f) == KeyOf(h));
    h = f, h.visited = false;
    CHECK_FALSE(KeyOf(f) == KeyOf(h));
    Facts u;
    CHECK(Line(u, none, none, 0, 0).find("module pictures not read") != std::string::npos);
    CHECK(Line(u, none, none, 0, 0).find("IsVisitLocation.? unread") != std::string::npos);
}
