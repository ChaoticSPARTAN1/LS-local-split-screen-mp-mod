// SPDX-License-Identifier: GPL-3.0-or-later
// The stall watch's decisions (hookshot/src/coop_stall_detect.h) and its symbol lookup (coop_stall_elf.h), with lines
// from the sak13 freeze (2026-11-21), the sak0r2 hitch that recovered (2026-11-20) and saa9's start. Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "coop_stall_detect.h"
#include "coop_stall_elf.h"

using CoopStallDetect::Detector;
using CoopStallDetect::Reason;

extern "C" __attribute__((noinline, used)) int coop_stall_test_marker_fn(int x) { return x * 3 + 1; }

namespace {

const char* kEscape =
    "[hos PreActorModelCompose] vcores: PreActorModelCompose (priority 26) ran without a core after 2000.5 ms: core 5: "
    "ModuleSystemWorker5 (16) asked;";
const char* kStatsEsc =
    "[hos PreActorModelCompose] vcores: 8319 takes, 133 waits (mean 45480 us, longest 2000.5 ms, 3 over HOS_VCORE_LOG_MS), "
    "68 kicks, 68 yields, 0 starved grants, 3 escapes in 6 s";
const char* kStatsQuiet =
    "[hos nn.npln.Worker] vcores: 101988 takes, 17096 waits (mean 111 us, longest 15.4 ms, 0 over HOS_VCORE_LOG_MS), 7792 "
    "kicks, 8031 yields, 0 starved grants, 0 escapes in 5 s";

// A detector that has seen `presents` presents at time 0
Detector Playing(std::uint64_t presents = 30000) {
    Detector d;
    d.Presents(presents, 0);
    return d;
}

}   // namespace

TEST_CASE("stall watch: the runtime's lines are read as they are written") {
    CHECK(CoopStallDetect::IsEscapeLine(kEscape));
    CHECK_FALSE(CoopStallDetect::IsEscapeLine(kStatsEsc));
    CHECK(CoopStallDetect::EscapesInStats(kStatsEsc) == 3);
    CHECK(CoopStallDetect::EscapesInStats(kStatsQuiet) == 0);
    CHECK(CoopStallDetect::EscapesInStats(kEscape) == -1);
    CHECK(CoopStallDetect::EscapesInStats("[hos host] vk: 30240 presents, 48.6 fps") == -1);
    CHECK(CoopStallDetect::EscapesInStats("vcores: 5 takes, 1 waits, x escapes in 5 s") == -1);
    CHECK(CoopStallDetect::IsClosingLine("[hos host] display: window closed, exiting"));
    CHECK(CoopStallDetect::IsClosingLine("[hos host] stop: close work done (a file the game was writing waited for, at most 3 s)"));
    CHECK_FALSE(CoopStallDetect::IsClosingLine(kEscape));
}

TEST_CASE("stall watch: sak13's freeze: presents stop, the dump comes 10 s after the last present, once") {
    Detector d = Playing(30688);
    for (std::int64_t t = 1000; t < 10000; t += 1000) CHECK(d.Tick(t) == Reason::None);
    d.Presents(30688, 10000);   // (no new present)
    CHECK(d.Tick(10000) == Reason::PresentsStopped);
    CHECK_FALSE(CoopStallDetect::StepMayTrace(Reason::PresentsStopped));   // (a /proc look only: nothing is stopped)
    CHECK(d.SincePresentMs(10000) == 10000);
    for (std::int64_t t = 11000; t < 20000; t += 1000) {
        d.Presents(30688, t);
        CHECK(d.Tick(t) == Reason::None);
    }
    d.Presents(30688, 20000);
    CHECK(d.Tick(20000) == Reason::FrozenStacks);   // (frozen for real: the stacks step, if asked for)
    CHECK(CoopStallDetect::StepMayTrace(Reason::FrozenStacks));
    for (std::int64_t t = 21000; t < 200000; t += 1000) {
        d.Presents(30688, t);
        CHECK(d.Tick(t) == Reason::None);   // (each step once a run)
    }
}

TEST_CASE("stall watch: presents that go on never count as a freeze (5 fps is slow, not stopped)") {
    Detector d = Playing(1000);
    std::uint64_t n = 1000;
    for (std::int64_t t = 0; t < 120000; t += 200) {   // (one present every 200 ms)
        d.Presents(++n, t);
        CHECK(d.Tick(t) == Reason::None);
    }
}

TEST_CASE("stall watch: before 600 presents (the start, its loads) nothing is watched") {
    Detector d;
    d.Presents(10, 0);
    for (int i = 0; i < 10; ++i) d.Line(kEscape, 100 * i);   // (saa9 and sak0r2 had these at their loads)
    CHECK(d.Tick(30000) == Reason::None);
    CHECK(d.EscapesInWindow() == 0);
    d.Presents(599, 31000);
    CHECK(d.Tick(60000) == Reason::None);
    d.Presents(600, 61000);
    CHECK(d.Armed());
    CHECK(d.Tick(70999) == Reason::None);
    CHECK(d.Tick(71000) == Reason::PresentsStopped);
}

TEST_CASE("stall watch: sak13's escapes (4 in 6 s) dump once, sak0r2's recovered hitch (3) does not") {
    SUBCASE("sak13") {
        Detector d = Playing();
        std::uint64_t n = 30000;
        const std::int64_t at[] = {1000, 3000, 5000, 7000};
        for (const std::int64_t t : at) {
            d.Presents(n += 10, t);
            d.Line(kEscape, t);
        }
        CHECK(d.Tick(7000) == Reason::CoreEscapes);
        d.Line(kEscape, 9000);
        CHECK(d.Tick(9000) == Reason::None);
    }
    SUBCASE("sak0r2") {
        Detector d = Playing();
        std::uint64_t n = 30000;
        for (const std::int64_t t : {1000, 1100, 1200}) d.Line(kEscape, t);
        d.Line(kStatsEsc, 4000);
        d.Line(kStatsQuiet, 9000);
        for (std::int64_t t = 0; t < 60000; t += 100) {
            d.Presents(n += 3, t);
            CHECK(d.Tick(t) == Reason::None);
        }
    }
    SUBCASE("escapes spread out (one every 20 s) are hitches, not a freeze") {
        Detector d = Playing();
        std::uint64_t n = 30000;
        for (std::int64_t t = 0; t < 300000; t += 100) {
            if (t % 20000 == 0) d.Line(kEscape, t);
            d.Presents(n += 3, t);
            CHECK(d.Tick(t) == Reason::None);
        }
    }
}

TEST_CASE("stall watch: past the runtime's 40 escape lines, 3 five-second lines with escapes in a row dump") {
    Detector d = Playing();
    d.Line(kStatsEsc, 5000);
    d.Line(kStatsEsc, 10000);
    d.Line(kStatsQuiet, 15000);   // (the run starts again)
    d.Line(kStatsEsc, 20000);
    d.Line(kStatsEsc, 25000);
    d.Presents(30001, 25000);
    CHECK(d.Tick(25000) == Reason::None);
    d.Line(kStatsEsc, 30000);
    d.Presents(30002, 30000);
    CHECK(d.Tick(30000) == Reason::CoreEscapes);
}

TEST_CASE("stall watch: both signs dump, each once, the presents first") {
    Detector d = Playing();
    for (const std::int64_t t : {1000, 2000, 3000, 4000}) d.Line(kEscape, t);
    CHECK(d.Tick(10000) == Reason::PresentsStopped);
    CHECK(d.Tick(11000) == Reason::CoreEscapes);
    CHECK(d.Tick(12000) == Reason::None);
    CHECK(d.Tick(19999) == Reason::None);
    CHECK(d.Tick(20000) == Reason::FrozenStacks);
    CHECK(d.Tick(21000) == Reason::None);
}

TEST_CASE("stall watch: escapes on a game that still presents never reach the stacks step (no tracer on a live game)") {
    Detector d = Playing();
    std::uint64_t n = 30000;
    for (const std::int64_t t : {1000, 2000, 3000, 4000}) d.Line(kEscape, t);   // (sak13's 4 escapes before the stop)
    int escapes_step = 0;
    for (std::int64_t t = 4000; t < 180000; t += 100) {
        d.Presents(n += 1, t);   // (10 fps: slow, still presenting)
        const Reason r = d.Tick(t);
        CHECK(r != Reason::FrozenStacks);
        CHECK(r != Reason::PresentsStopped);
        CHECK_FALSE(CoopStallDetect::StepMayTrace(r));
        escapes_step += r == Reason::CoreEscapes;
    }
    CHECK(escapes_step == 1);
    CHECK_FALSE(CoopStallDetect::StepMayTrace(Reason::CoreEscapes));
    CHECK_FALSE(CoopStallDetect::StepMayTrace(Reason::None));
}

TEST_CASE("stall watch: a stop that ended before 20 s (a hitch, a long load) gets no stacks, a later 20 s stop does") {
    Detector d = Playing(5000);
    CHECK(d.Tick(10000) == Reason::PresentsStopped);
    std::uint64_t n = 5000;
    for (std::int64_t t = 15000; t < 60000; t += 100) {   // (presents again from 15 s)
        d.Presents(++n, t);
        CHECK(d.Tick(t) == Reason::None);
    }
    // (stopped again at 59.9 s: the presents step was already taken this run, the stacks step comes at 20 s of it)
    CHECK(d.Tick(70000) == Reason::None);
    CHECK(d.Tick(79899) == Reason::None);
    CHECK(d.Tick(79900) == Reason::FrozenStacks);
}

TEST_CASE("stall watch: the stacks step's switch: off unless asked for") {
    using CoopStallDetect::ParseStacksMode;
    using CoopStallDetect::StacksMode;
    CHECK(ParseStacksMode(nullptr) == StacksMode::Off);   // (unset: a round's driver takes the stacks)
    CHECK(ParseStacksMode("") == StacksMode::Off);
    CHECK(ParseStacksMode("0") == StacksMode::Off);
    CHECK(ParseStacksMode("off") == StacksMode::Off);
    CHECK(ParseStacksMode("yes please") == StacksMode::Off);
    CHECK(ParseStacksMode("auto") == StacksMode::Auto);
    CHECK(ParseStacksMode("on") == StacksMode::Auto);
    CHECK(ParseStacksMode("1") == StacksMode::Auto);
    CHECK(ParseStacksMode("eu-stack") == StacksMode::EuStack);
    CHECK(ParseStacksMode("gdb") == StacksMode::Gdb);
}

TEST_CASE("stall watch: the tracer runs in a scope of its own (768 MB, no swap), ended at 45 s, never in the game's unit") {
    using CoopStallDetect::StacksArgv;
    using CoopStallDetect::StacksMode;
    const char* tool = nullptr;
    const std::vector<std::string> eu = StacksArgv(StacksMode::Auto, true, true, true, "1234", "coop-stall-stacks-1234-9", &tool);
    REQUIRE(eu.size() > 12);
    CHECK(std::string(tool) == "eu-stack");
    const std::vector<std::string> head = {"/usr/bin/systemd-run", "--user", "--scope", "--quiet", "--collect",
                                           "--unit=coop-stall-stacks-1234-9", "-p", "MemoryMax=768M", "-p",
                                           "MemorySwapMax=0", "--", "/usr/bin/nice", "-n", "5", "/usr/bin/timeout", "-k",
                                           "5", "45"};
    REQUIRE(eu.size() == head.size() + 3);
    for (std::size_t i = 0; i < head.size(); ++i) CHECK(eu[i] == head[i]);
    CHECK(eu[head.size()] == "/usr/bin/eu-stack");
    CHECK(eu[head.size() + 1] == "-p");
    CHECK(eu[head.size() + 2] == "1234");
    // gdb: when eu-stack is not there (auto), or asked for
    const std::vector<std::string> g = StacksArgv(StacksMode::Auto, true, false, true, "77", "u", &tool);
    CHECK(std::string(tool) == "gdb");
    REQUIRE(g.size() > head.size());
    CHECK(g[0] == "/usr/bin/systemd-run");
    CHECK(g[head.size()] == "/usr/bin/gdb");
    CHECK(g.back() == "thread apply all bt 40");
    CHECK(StacksArgv(StacksMode::Gdb, true, true, true, "77", "u", &tool)[head.size()] == "/usr/bin/gdb");
    // nothing when off, without systemd-run (no fallback inside the game's unit), without the tracer asked for, or no pid
    CHECK(StacksArgv(StacksMode::Off, true, true, true, "1", "u").empty());
    CHECK(StacksArgv(StacksMode::Auto, false, true, true, "1", "u").empty());
    CHECK(StacksArgv(StacksMode::EuStack, true, false, true, "1", "u", &tool).empty());
    CHECK(std::string(tool) == "none");
    CHECK(StacksArgv(StacksMode::Gdb, true, true, false, "1", "u").empty());
    CHECK(StacksArgv(StacksMode::Auto, true, true, true, "", "u").empty());
}

TEST_CASE("stall watch: the stacks are written inside the freeze rule's 90 s") {
    const CoopStallDetect::Config c;
    CHECK(c.stop_ms < c.stacks_after_ms);
    // (the last present -> the stacks step -> the tracer's end at the latest, plus 5 s for the /proc look and the files)
    const std::int64_t worst_s = c.stacks_after_ms / 1000 + CoopStallDetect::kStacksTimeoutS + CoopStallDetect::kStacksKillAfterS + 5;
    CHECK(worst_s <= 75);
}

TEST_CASE("stall watch: stacks.done, as a round's driver reads it") {
    const std::string t = CoopStallDetect::StacksDoneText("eu-stack", 0, 3.24, 154000, "");
    CHECK(t == "tool eu-stack\nrc 0\nseconds 3.2\npeak_rss_kb 154000\n");
    const std::string n = CoopStallDetect::StacksDoneText("none", -1, 0.0, 0, "not taken");
    CHECK(n.find("rc -1\n") != std::string::npos);
    CHECK(n.find("note not taken\n") != std::string::npos);
}

TEST_CASE("stall watch: a closing game is never a freeze") {
    Detector d = Playing();
    d.Line("[hos host] display: window closed, exiting", 500);
    for (const std::int64_t t : {1000, 2000, 3000, 4000}) d.Line(kEscape, t);
    CHECK(d.Tick(60000) == Reason::None);
    Detector e = Playing();
    e.Closing();
    CHECK(e.Tick(60000) == Reason::None);
}

TEST_CASE("stall watch: log bytes become lines, a line cut by a read waits for its end") {
    CoopStallDetect::LineSplitter s;
    std::vector<std::string> got;
    auto add = [&](std::string_view l) { got.emplace_back(l); };
    s.Feed("one\ntw", add);
    CHECK(got.size() == 1);
    s.Feed("o\n\nthree", add);
    REQUIRE(got.size() == 3);
    CHECK(got[0] == "one");
    CHECK(got[1] == "two");
    CHECK(got[2].empty());
    s.Feed(std::string(10000, 'x') + "\n", add);
    REQUIRE(got.size() == 4);
    CHECK(got[3].size() == 4096);   // (long lines are cut at 4096)
    CHECK(got[3].rfind("threexx", 0) == 0);   // ("three" waited for its end)
}

TEST_CASE("stall watch: the dump's folder") {
    using CoopStallDetect::PickDir;
    const std::string round = "/tmp/coop-test-rounds/sak13";
    CHECK(PickDir("/x/stalls", round + "/live.txt", "/a/log.txt", "/g") == "/x/stalls");
    CHECK(PickDir("", round + "/live.txt", "/a/log.txt", "/g") == round);
    CHECK(PickDir("", "", "/oot/last-run-log-coop-split.txt", "/g") == "/oot");
    CHECK(PickDir("", "", "", "/g") == "/g");
    CHECK(PickDir("", "live.txt", "", "/g") == "/g");
    CHECK(CoopStallDetect::DirOf("/log.txt") == "/");
}

TEST_CASE("stall watch: a thread's /proc stat line") {
    CoopStallDetect::TaskStat t;
    // (a real line's shape: the name may hold spaces and parentheses)
    const std::string line = "1685060 (sead::MainThr (x)) D 1 2 3 4 5 6 7777 8 99 10 1234 567 1 2 20 0 60 0 100 200 300 "
                             "18446744073709551615 1 1 0 0 0 0 0 0 0 0 0 0 17 4 0 0";
    REQUIRE(CoopStallDetect::ParseTaskStat(line, t));
    CHECK(t.state == 'D');
    CHECK(t.minflt == 7777);
    CHECK(t.majflt == 99);
    CHECK(t.utime == 1234);
    CHECK(t.stime == 567);
    CHECK(t.cpu == 4);
    CoopStallDetect::TaskStat bad;
    CHECK_FALSE(CoopStallDetect::ParseTaskStat("no parenthesis here", bad));
    CHECK_FALSE(CoopStallDetect::ParseTaskStat("1 (x) S 1", bad));
}

#if defined(__linux__)
TEST_CASE("stall watch: a function's address from an executable's .symtab") {
    const std::uint64_t at = CoopStallElf::FindFunction("/proc/self/exe", "coop_stall_test_marker_fn");
    REQUIRE(at != 0);
    // (the address in the file plus the load bias is the function; PIE or not)
    const auto here = reinterpret_cast<std::uintptr_t>(&coop_stall_test_marker_fn);
    CHECK((here - at) % 4096 == 0);
    CHECK(CoopStallElf::FindFunction("/proc/self/exe", "coop_stall_test_marker_f") == 0);   // (a prefix is not the name)
    CHECK(CoopStallElf::FindFunction("/proc/self/exe", "no_such_function_anywhere_42") == 0);
    // (a tail of a longer name that no symbol has: the static constructor's "_GLOBAL__sub_I_coop_stall_...")
    CHECK(CoopStallElf::FindFunction("/proc/self/exe", "sub_I_coop_stall_test_marker_fn") == 0);
    CHECK(CoopStallElf::FindFunction("/proc/self/status", "main") == 0);   // (not an ELF file)
    CHECK(CoopStallElf::FindFunction("/no/such/file", "main") == 0);
}
#endif
