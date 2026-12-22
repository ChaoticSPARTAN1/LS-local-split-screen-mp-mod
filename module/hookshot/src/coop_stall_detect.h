// SPDX-License-Identifier: GPL-3.0-or-later
// The stall watch's decisions (coop_stall_watch.h runs them): when a running game counts as FROZEN, from what the module
// can see in its own process. Plain logic, no I/O: tests/hookshot/stall_watch_test.cpp.
//
// Three steps, each acted on once a run (Coop/PARALLEL-RULES.md "Freeze rule", 2026-11-21):
//  - the presents stop: no present for 10 s once the game has presented 600 times (loads and pause present too;
//    the title's first start, before the module, is not watched) -> a /proc look (threads, memory) + the runtime's dump;
//  - the runtime's virtual cores keep running threads without a core: 4 "ran without a core" lines in 30 s, or 3
//    "vcores: ... N escapes in" lines in a row with N > 0 (the runtime logs only its first 40 escape lines a run, the
//    5 s line counts them all). sak13 (2026-11-21) had 4 in 6 s at its freeze; sak0r2's hitch that recovered had 3, and
//    one 5 s line with escapes. Escapes before 600 presents (the start's loads) are not counted. The game may still be
//    running here, so this step NEVER stops a thread (no tracer): only the /proc look and the runtime's dump;
//  - frozen for real: still no present 20 s after the last one -> the native stacks, and only when asked for
//    (LICHII_COOP_STALL_STACKS, off by default: a test round's driver takes its own). The tracer runs in its own memory
//    scope, never in the game's unit, and is ended at 45 s, so the stacks are written about 70 s after the last present
//    at the latest, inside the freeze rule's 90 s.
// Credit: ChaoticSPARTAN1.
#ifndef COOP_STALL_DETECT_H
#define COOP_STALL_DETECT_H

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace CoopStallDetect {

enum class Reason { None, PresentsStopped, CoreEscapes, FrozenStacks };

inline const char* ReasonName(Reason r) {
    switch (r) {
    case Reason::PresentsStopped: return "presents-stopped";
    case Reason::CoreEscapes: return "core-escapes";
    case Reason::FrozenStacks: return "frozen-stacks";
    default: return "none";
    }
}

struct Config {
    std::int64_t stop_ms = 10000;          // no present this long = frozen
    std::uint64_t arm_presents = 600;      // watched only after this many presents
    int escape_lines = 4;                  // "ran without a core" lines ...
    std::int64_t escape_window_ms = 30000; // ... within this long
    int stats_run = 3;                     // "N escapes in" lines in a row with N > 0
    std::int64_t stacks_after_ms = 20000;  // no present this long = frozen for real: the stacks step
};

// "ran without a core": one escape (host/hos_thread.c vc_acquire)
inline bool IsEscapeLine(std::string_view line) { return line.find("ran without a core after") != std::string_view::npos; }

// The 5 s "vcores: T takes, ... N escapes in S s" line: N, or -1 when the line is not one
inline int EscapesInStats(std::string_view line) {
    if (line.find("vcores: ") == std::string_view::npos || line.find(" takes, ") == std::string_view::npos) return -1;
    const std::size_t at = line.rfind(" escapes in ");
    if (at == std::string_view::npos) return -1;
    std::size_t b = at;
    while (b > 0 && line[b - 1] >= '0' && line[b - 1] <= '9') --b;
    if (b == at) return -1;
    int n = 0;
    for (std::size_t i = b; i < at && n < 1000000; ++i) n = n * 10 + (line[i] - '0');
    return n;
}

// The game is closing: its window closed, or the runtime's stop (no more presents is expected then)
inline bool IsClosingLine(std::string_view line) {
    return line.find("display: window closed") != std::string_view::npos ||
           line.find("[hos host] stop: ") != std::string_view::npos ||
           line.find("svcExitProcess") != std::string_view::npos;
}

class Detector {
public:
    explicit Detector(Config c = {}) : c_(c) {}

    // The module's present count (hos_coop_frame at HOS_COOP_SITE_PRESENT), read at each tick
    void Presents(std::uint64_t total, std::int64_t now_ms) {
        if (!seen_ || total != presents_) {
            seen_ = true;
            presents_ = total;
            last_change_ms_ = now_ms;
        }
    }

    void Line(std::string_view line, std::int64_t now_ms) {
        if (IsClosingLine(line)) {
            closing_ = true;
            return;
        }
        if (!Armed()) return;
        if (IsEscapeLine(line)) {
            escapes_.push_back(now_ms);
            Trim(now_ms);
            if (static_cast<int>(escapes_.size()) >= c_.escape_lines) escape_due_ = true;
            return;
        }
        const int n = EscapesInStats(line);
        if (n > 0) {
            if (++stats_run_ >= c_.stats_run) escape_due_ = true;
        } else if (n == 0) {
            stats_run_ = 0;
        }
    }

    void Closing() { closing_ = true; }

    bool Armed() const { return seen_ && presents_ >= c_.arm_presents; }
    std::int64_t SincePresentMs(std::int64_t now_ms) const { return seen_ ? now_ms - last_change_ms_ : 0; }
    std::uint64_t PresentCount() const { return presents_; }
    int EscapesInWindow() const { return static_cast<int>(escapes_.size()); }

    // What to dump now (each reason once a run); None while closing
    Reason Tick(std::int64_t now_ms) {
        if (closing_) return Reason::None;
        Trim(now_ms);
        if (Armed() && !fired_presents_ && now_ms - last_change_ms_ >= c_.stop_ms) {
            fired_presents_ = true;
            return Reason::PresentsStopped;
        }
        if (escape_due_ && !fired_escapes_) {
            fired_escapes_ = true;
            return Reason::CoreEscapes;
        }
        // (only after the presents step, and only while the presents are still stopped: a hitch that ended is not it)
        if (fired_presents_ && !fired_stacks_ && now_ms - last_change_ms_ >= c_.stacks_after_ms) {
            fired_stacks_ = true;
            return Reason::FrozenStacks;
        }
        return Reason::None;
    }

private:
    void Trim(std::int64_t now_ms) {
        while (!escapes_.empty() && now_ms - escapes_.front() > c_.escape_window_ms) escapes_.pop_front();
    }

    Config c_;
    bool seen_ = false, closing_ = false, escape_due_ = false, fired_presents_ = false, fired_escapes_ = false,
         fired_stacks_ = false;
    std::uint64_t presents_ = 0;
    std::int64_t last_change_ms_ = 0;
    std::deque<std::int64_t> escapes_;
    int stats_run_ = 0;
};

// Splits a stream of log bytes into lines (a line cut at a read's end waits for the rest; very long lines are cut)
class LineSplitter {
public:
    template <typename F>
    void Feed(std::string_view bytes, F&& on_line) {
        for (const char ch : bytes) {
            if (ch == '\n') {
                on_line(std::string_view(part_));
                part_.clear();
            } else if (part_.size() < 4096) {
                part_.push_back(ch);
            }
        }
    }

private:
    std::string part_;
};

// Where a dump goes: LICHII_COOP_STALL_DIR, else the round folder (the folder of LICHII_COOP_LOCAL_LIVE_FILE), else the
// log's folder, else the game's folder. Empty candidates are skipped.
inline std::string DirOf(const std::string& path) {
    const std::size_t at = path.find_last_of('/');
    if (at == std::string::npos) return std::string();
    return at == 0 ? std::string("/") : path.substr(0, at);
}
inline std::string PickDir(const std::string& stall_dir, const std::string& live_file, const std::string& log_path,
                           const std::string& game_dir) {
    if (!stall_dir.empty()) return stall_dir;
    if (const std::string d = DirOf(live_file); !d.empty()) return d;
    if (const std::string d = DirOf(log_path); !d.empty()) return d;
    return game_dir;
}

// Whether a step may stop the game's threads (attach a tracer): only the stacks step, frozen for real. The presents and
// escapes steps only read /proc and call the runtime's dump (the game may still be running there: sak13's 4th escape
// came before its presents stopped, and a tracer's stop would make every queued thread escape at once on resume).
inline bool StepMayTrace(Reason r) { return r == Reason::FrozenStacks; }

// ---- the stacks step (FrozenStacks): which tracer, and how it runs ----------------------------------------------------
// LICHII_COOP_STALL_STACKS: off (the default: unset, empty or any other word) | auto (eu-stack, else gdb) | eu-stack | gdb.
// Off by default because a test round's driver takes the stacks itself (freeze rule) and only one tracer can attach.
enum class StacksMode { Off, Auto, EuStack, Gdb };
inline StacksMode ParseStacksMode(const char* v) {
    const std::string_view s = v != nullptr ? std::string_view(v) : std::string_view();
    if (s == "auto" || s == "1" || s == "on") return StacksMode::Auto;
    if (s == "eu-stack") return StacksMode::EuStack;
    if (s == "gdb") return StacksMode::Gdb;
    return StacksMode::Off;
}

// The tracer's limits: its own scope of 768 MB with no swap (never charged to the game's 9G unit, whose OOM killer would
// pick the game), ended at 45 s (a KILL 5 s later), so stacks_after_ms + 45 + 5 s stays well inside the 90 s rule.
inline constexpr int kStacksTimeoutS = 45;
inline constexpr int kStacksKillAfterS = 5;
inline constexpr const char* kStacksMemoryMax = "768M";

// The command (argv) of the stacks step, or empty when no tracer is wanted or found. It always goes through systemd-run:
// there is no fallback that traces from inside the game's unit. `unit`: the transient scope's name.
inline std::vector<std::string> StacksArgv(StacksMode mode, bool have_systemd_run, bool have_eu_stack, bool have_gdb,
                                           const std::string& pid, const std::string& unit, const char** tool = nullptr) {
    const bool eu = (mode == StacksMode::Auto || mode == StacksMode::EuStack) && have_eu_stack;
    const bool gdb = !eu && (mode == StacksMode::Auto || mode == StacksMode::Gdb) && have_gdb;
    if (tool != nullptr) *tool = eu ? "eu-stack" : gdb ? "gdb" : "none";
    if (mode == StacksMode::Off || !have_systemd_run || (!eu && !gdb) || pid.empty()) return {};
    std::vector<std::string> a = {"/usr/bin/systemd-run", "--user", "--scope", "--quiet", "--collect", "--unit=" + unit,
                                  "-p", std::string("MemoryMax=") + kStacksMemoryMax, "-p", "MemorySwapMax=0", "--",
                                  "/usr/bin/nice", "-n", "5", "/usr/bin/timeout", "-k", std::to_string(kStacksKillAfterS),
                                  std::to_string(kStacksTimeoutS)};
    if (eu) {
        for (const char* x : {"/usr/bin/eu-stack", "-p"}) a.emplace_back(x);
    } else {
        for (const char* x : {"/usr/bin/gdb", "-nx", "-batch", "-iex", "set debuginfod enabled off", "-iex", "set auto-load off",
                              "-p"})
            a.emplace_back(x);
    }
    a.push_back(pid);
    if (!eu)
        for (const char* x : {"-ex", "info threads", "-ex", "thread apply all bt 40"}) a.emplace_back(x);
    return a;
}

// stacks.done: what a round's driver reads before it takes stacks of its own (Coop/work-split/rc2-freeze/tools/
// stall-stacks-wait.sh). One "key value" per line.
inline std::string StacksDoneText(const char* tool, int rc, double seconds, long peak_rss_kb, const std::string& note) {
    std::string s = std::string("tool ") + tool + "\nrc " + std::to_string(rc) + "\nseconds ";
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", seconds);
    s += buf;
    s += "\npeak_rss_kb " + std::to_string(peak_rss_kb) + "\n";
    if (!note.empty()) s += "note " + note + "\n";
    return s;
}

// /proc/<pid>/task/<tid>/stat after the ")" of the name: state and the counters a dump shows (fields 3, 10, 12, 14,
// 15 and 39 of proc(5)); false when the text is not one
struct TaskStat {
    char state = '?';
    unsigned long long minflt = 0, majflt = 0, utime = 0, stime = 0;
    int cpu = -1;
};
inline bool ParseTaskStat(std::string_view text, TaskStat& out) {
    const std::size_t close = text.rfind(')');
    if (close == std::string_view::npos || close + 2 >= text.size()) return false;
    std::string_view rest = text.substr(close + 2);   // field 3 on
    int field = 3;
    while (!rest.empty()) {
        const std::size_t sp = rest.find(' ');
        const std::string_view f = rest.substr(0, sp);
        const unsigned long long v = std::strtoull(std::string(f).c_str(), nullptr, 10);
        if (field == 3 && !f.empty()) out.state = f[0];
        if (field == 10) out.minflt = v;
        if (field == 12) out.majflt = v;
        if (field == 14) out.utime = v;
        if (field == 15) out.stime = v;
        if (field == 39) { out.cpu = static_cast<int>(v); break; }
        if (sp == std::string_view::npos) break;
        rest = rest.substr(sp + 1);
        ++field;
    }
    return field >= 15;
}

} // namespace CoopStallDetect

#endif
