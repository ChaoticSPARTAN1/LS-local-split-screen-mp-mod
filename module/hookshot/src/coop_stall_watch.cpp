// SPDX-License-Identifier: GPL-3.0-or-later
// The stall watch: coop_stall_watch.h. Credit: ChaoticSPARTAN1.
#include "coop_stall_watch.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <string>

#if defined(__linux__)
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <link.h>
#include <spawn.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "common/logging.h"
#include "coop_stall_detect.h"
#include "coop_stall_elf.h"

extern char** environ;
#endif

namespace CoopStallWatch {

namespace {
std::atomic<std::uint64_t> g_presents{0};
std::atomic<bool> g_stop{false};
std::atomic<bool> g_started{false};
std::atomic<bool> g_done{false};     // (the watch thread has returned: Stop may join it)
std::atomic<int> g_child{0};         // (the tracer's pid while one runs: Stop ends it)
}   // namespace

void NotePresent() { g_presents.fetch_add(1, std::memory_order_relaxed); }

#if defined(__linux__)
namespace {

std::string Env(const char* name) {
    const char* v = std::getenv(name);
    return v != nullptr ? std::string(v) : std::string();
}

std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::string ReadSmall(const std::string& path, std::size_t max = 1 << 16) {
    std::string out;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
        char buf[4096];
        std::size_t n;
        while (out.size() < max && (n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
        std::fclose(f);
    }
    if (out.size() > max) out.resize(max);
    return out;
}

std::string Trimmed(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}

// The file the game's log goes to: LICHII_COOP_STALL_LOG, else stdout's or stderr's when it is a regular file
std::string LogPath() {
    if (std::string p = Env("LICHII_COOP_STALL_LOG"); !p.empty()) return p;
    for (const char* fd : {"/proc/self/fd/1", "/proc/self/fd/2"}) {
        char buf[4096];
        const ssize_t n = readlink(fd, buf, sizeof buf - 1);
        if (n <= 0) continue;
        buf[n] = 0;
        struct stat st {};
        if (buf[0] == '/' && stat(buf, &st) == 0 && S_ISREG(st.st_mode)) return buf;
    }
    return std::string();
}

struct Task {
    std::string tid, comm, wchan, syscall;
    CoopStallDetect::TaskStat st;
};
std::vector<Task> Tasks() {
    std::vector<Task> out;
    if (DIR* d = opendir("/proc/self/task")) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
            Task t;
            t.tid = e->d_name;
            const std::string base = std::string("/proc/self/task/") + t.tid + "/";
            t.comm = Trimmed(ReadSmall(base + "comm", 64));
            t.wchan = Trimmed(ReadSmall(base + "wchan", 128));
            t.syscall = Trimmed(ReadSmall(base + "syscall", 256));
            CoopStallDetect::ParseTaskStat(ReadSmall(base + "stat", 2048), t.st);
            out.push_back(std::move(t));
        }
        closedir(d);
    }
    return out;
}

void WriteTasks(std::FILE* f, const std::vector<Task>& a, const std::vector<Task>& b) {
    std::fprintf(f, "# every thread of the game, two looks 2 s apart: state (R run, S sleep, D disk/page wait), kernel wait\n"
                    "# (wchan), syscall (number and args; 'running' = in user code), major faults (pages read from disk or\n"
                    "# swap) and CPU ticks in the 2 s. A thread in D or with major faults while frozen waits for memory.\n");
    std::fprintf(f, "%-8s %-16s %-2s %-28s %8s %8s %8s  %s\n", "tid", "name", "st", "wchan", "majflt+", "cpu+", "majflt",
                 "syscall");
    for (const Task& t : b) {
        const Task* o = nullptr;
        for (const Task& x : a)
            if (x.tid == t.tid) o = &x;
        const unsigned long long maj = o ? t.st.majflt - o->st.majflt : 0;
        const unsigned long long cpu = o ? (t.st.utime + t.st.stime) - (o->st.utime + o->st.stime) : 0;
        std::fprintf(f, "%-8s %-16s %-2c %-28s %8llu %8llu %8llu  %s\n", t.tid.c_str(), t.comm.c_str(), t.st.state,
                     t.wchan.c_str(), maj, cpu, t.st.majflt, t.syscall.substr(0, 120).c_str());
    }
}

void WriteMemory(std::FILE* f) {
    auto section = [f](const char* title, const std::string& text) {
        std::fprintf(f, "== %s\n%s\n", title, text.c_str());
    };
    section("/proc/pressure/memory", ReadSmall("/proc/pressure/memory"));
    section("/proc/pressure/io", ReadSmall("/proc/pressure/io"));
    section("/proc/pressure/cpu", ReadSmall("/proc/pressure/cpu"));
    section("/proc/swaps", ReadSmall("/proc/swaps"));
    section("/proc/meminfo", ReadSmall("/proc/meminfo"));
    section("/proc/self/status", ReadSmall("/proc/self/status"));
    // the game's unit (cgroup v2): its limit, use, swap and events
    std::string cg = ReadSmall("/proc/self/cgroup");
    const std::size_t at = cg.find("0::");
    if (at != std::string::npos) {
        std::string rel = cg.substr(at + 3);
        rel = rel.substr(0, rel.find('\n'));
        const std::string dir = "/sys/fs/cgroup" + rel + "/";
        section(("cgroup " + rel).c_str(), "");
        for (const char* k : {"memory.current", "memory.max", "memory.high", "memory.swap.current", "memory.swap.max",
                              "memory.events", "memory.pressure"})
            section(k, Trimmed(ReadSmall(dir + k)));
        section("memory.stat (head)", ReadSmall(dir + "memory.stat", 1500));
    }
    // tmpfs: what lives in RAM or swap without a process (stale Steam segments, agents' scratch)
    for (const char* m : {"/dev/shm", "/tmp"}) {
        struct statvfs v {};
        if (statvfs(m, &v) == 0)
            std::fprintf(f, "== tmpfs %s: %llu MB used of %llu MB\n", m,
                         static_cast<unsigned long long>((v.f_blocks - v.f_bfree) * v.f_frsize >> 20),
                         static_cast<unsigned long long>(v.f_blocks * v.f_frsize >> 20));
    }
}

bool Exists(const char* path) { return access(path, X_OK) == 0; }

// Runs argv (no shell) without the game's preloads, its stdout and stderr into `out_path`, and waits for it. The pid is
// kept in g_child meanwhile (Stop ends it). rusage: the child's and its waited-for children's (ru_maxrss: the largest).
int Spawn(const std::vector<std::string>& args, const std::string& out_path, rusage* ru) {
    std::vector<std::string> env_keep;
    for (char** e = environ; e != nullptr && *e != nullptr; ++e)
        if (std::strncmp(*e, "LD_PRELOAD=", 11) != 0 && std::strncmp(*e, "LD_LIBRARY_PATH=", 16) != 0) env_keep.emplace_back(*e);
    std::vector<char*> envp;
    for (std::string& s : env_keep) envp.push_back(s.data());
    envp.push_back(nullptr);
    std::vector<std::string> a = args;
    std::vector<char*> argv;
    for (std::string& s : a) argv.push_back(s.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 1, out_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_adddup2(&fa, 1, 2);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    pid_t pid = 0;
    const int err = posix_spawn(&pid, argv[0], &fa, nullptr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&fa);
    if (err != 0) return -1;
    g_child.store(pid);
    if (g_stop.load()) kill(pid, SIGTERM);   // (a Stop that came while it started)
    int status = 0;
    rusage r{};
    while (wait4(pid, &status, 0, &r) < 0 && errno == EINTR) {}
    g_child.store(0);
    if (ru != nullptr) *ru = r;
    return WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : -1;
}

void Append(const std::string& path, const std::string& text) {
    if (std::FILE* f = std::fopen(path.c_str(), "a")) {
        std::fputs(text.c_str(), f);
        std::fclose(f);
    }
}

// (written whole, then renamed: a reader never sees half of it)
void WriteWhole(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".tmp";
    if (std::FILE* f = std::fopen(tmp.c_str(), "w")) {
        std::fputs(text.c_str(), f);
        std::fclose(f);
        std::rename(tmp.c_str(), path.c_str());
    }
}

bool SleepUnlessStopped(int ms) {
    for (int i = 0; i < ms / 100; ++i) {
        if (g_stop.load()) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return !g_stop.load();
}

// The executable's load bias (PIE), for a .symtab address
std::uintptr_t ExeBias() {
    std::uintptr_t bias = 0;
    dl_iterate_phdr(
        [](dl_phdr_info* info, std::size_t, void* data) {
            *static_cast<std::uintptr_t*>(data) = info->dlpi_addr;
            return 1;   // (the first entry is the executable)
        },
        &bias);
    return bias;
}

// A look at the game from /proc and the runtime's own dump. It never stops a thread (no tracer): safe on a game that is
// still running (the escapes step) and quick (about 2 s). Returns the folder, or empty.
std::string Snapshot(CoopStallDetect::Reason why, const CoopStallDetect::Detector& det, std::int64_t now_ms,
                     const std::string& dir, const std::string& log, const std::vector<std::string>& recent) {
    char stamp[32];
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tm);
    const std::string out = dir + "/stall-" + stamp + "-" + CoopStallDetect::ReasonName(why);
    if (mkdir(out.c_str(), 0755) != 0 && errno != EEXIST) return std::string();
    const std::string pid = std::to_string(getpid());
    if (std::FILE* f = std::fopen((out + "/info.txt").c_str(), "w")) {
        std::fprintf(f, "stall watch (rc2-freeze): %s at %s\npid %s; presents %llu, the last %.1f s ago; escapes in the "
                        "last 30 s: %d\nlog: %s\n\nthe log's last stall lines:\n",
                     CoopStallDetect::ReasonName(why), stamp, pid.c_str(),
                     static_cast<unsigned long long>(det.PresentCount()), det.SincePresentMs(now_ms) / 1000.0,
                     det.EscapesInWindow(), log.c_str());
        for (const std::string& l : recent) std::fprintf(f, "%s\n", l.c_str());
        std::fclose(f);
    }
    const std::vector<Task> first = Tasks();
    if (std::FILE* f = std::fopen((out + "/memory.txt").c_str(), "w")) {
        WriteMemory(f);
        std::fclose(f);
    }
    if (!SleepUnlessStopped(2000)) return out;
    if (std::FILE* f = std::fopen((out + "/threads.txt").c_str(), "w")) {
        WriteTasks(f, first, Tasks());
        std::fclose(f);
    }
    // the runtime's own guest thread dump (guest registers and frame chains), into the game's log: it reads the runtime's
    // thread list under its lock, shared, and stops nothing
    if (Env("LICHII_COOP_STALL_HOS_DUMP") != "0" && !g_stop.load()) {
        const std::uint64_t at = CoopStallElf::FindFunction("/proc/self/exe", "hos_thread_dump");
        const std::uint64_t flush = CoopStallElf::FindFunction("/proc/self/exe", "hos_log_flush");
        Append(out + "/info.txt", std::string("runtime thread dump: ") +
                                      (at ? "in the game's log (lines 'thread <name> lr ...')\n" : "not found\n"));
        // (on a thread of its own: if the runtime's thread list lock is held for good, only that thread waits, and the
        // watch still reaches its stacks step; one at a time)
        static std::atomic<bool> busy{false};
        if (at != 0 && !busy.exchange(true)) {
            LOG_INFO(Core, "coop: stall watch: the runtime's thread dump follows ({})", CoopStallDetect::ReasonName(why));
            const std::uintptr_t fn = ExeBias() + at, fl = flush != 0 ? ExeBias() + flush : 0;
            std::thread([fn, fl] {
                reinterpret_cast<void (*)()>(fn)();
                if (fl != 0) reinterpret_cast<void (*)()>(fl)();
                busy.store(false);
            }).detach();
        }
    }
    LOG_WARNING(Core, "coop: stall watch: {}: threads and memory written to {} (no thread was stopped)",
                CoopStallDetect::ReasonName(why), out);
    return out;
}

// The native stacks of every thread (frozen for real: 20 s with no present). Only when LICHII_COOP_STALL_STACKS asks for
// them; the tracer runs through systemd-run in a scope of its own (768 MB, no swap: never charged to the game's unit),
// ended at 45 s. stacks.lock (made before the attach) and stacks.done (after it) tell a round's driver, which takes its
// own stacks only when these are not there (tools/stall-stacks-wait.sh).
void Stacks(const std::string& out, CoopStallDetect::StacksMode mode) {
    const std::string info = out + "/info.txt";
    if (mode == CoopStallDetect::StacksMode::Off) {
        Append(info, "\nstacks: not taken here (LICHII_COOP_STALL_STACKS unset or off: the round's driver takes them)\n");
        return;
    }
    const std::string pid = std::to_string(getpid());
    const std::string unit = "coop-stall-stacks-" + pid + "-" + std::to_string(static_cast<long long>(std::time(nullptr)));
    const char* tool = "none";
    const std::vector<std::string> argv =
        CoopStallDetect::StacksArgv(mode, Exists("/usr/bin/systemd-run"), Exists("/usr/bin/eu-stack"),
                                    Exists("/usr/bin/gdb"), pid, unit, &tool);
    if (argv.empty()) {
        WriteWhole(out + "/stacks.done", CoopStallDetect::StacksDoneText(tool, -1, 0.0, 0,
                                                                         "not taken: no systemd-run or no tracer (never "
                                                                         "traced from inside the game's unit)"));
        Append(info, "\nstacks: not taken (no systemd-run or no tracer)\n");
        return;
    }
    // (only one tracer can attach: the lock says one is on its way; another taker that finds it waits for stacks.done)
    const int lk = open((out + "/stacks.lock").c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (lk < 0) {
        Append(info, "\nstacks: another taker has stacks.lock: not taken here\n");
        return;
    }
    const std::string lock_text = "pid " + pid + "\nstarted " + std::to_string(static_cast<long long>(std::time(nullptr))) +
                                  "\ntool " + tool + "\nunit " + unit + "\n";
    if (write(lk, lock_text.data(), lock_text.size()) < 0) {}
    close(lk);
    // (Yama ptrace_scope 1: only an ancestor may attach; the game lets any of the user's processes, for this call only)
    prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY, 0, 0, 0);
    const auto t0 = std::chrono::steady_clock::now();
    rusage ru{};
    const int rc = g_stop.load() ? -2 : Spawn(argv, out + "/stacks.txt", &ru);
    prctl(PR_SET_PTRACER, 0, 0, 0, 0);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    WriteWhole(out + "/stacks.done", CoopStallDetect::StacksDoneText(tool, rc, secs, ru.ru_maxrss, ""));
    char line[256];
    std::snprintf(line, sizeof line, "\nstacks: %s in scope %s -> rc %d, %.1f s, peak RSS %ld MB\n", tool, unit.c_str(), rc,
                  secs, ru.ru_maxrss / 1024);
    Append(info, line);
    LOG_WARNING(Core, "coop: stall watch: FROZEN: native stacks ({}, its own scope {}) rc {}, {:.1f} s, peak RSS {} MB: {}",
                tool, unit, rc, secs, ru.ru_maxrss / 1024, out);
}

void Run(std::string game_dir) {
    const std::string log = LogPath();
    const std::string dir = CoopStallDetect::PickDir(Env("LICHII_COOP_STALL_DIR"), Env("LICHII_COOP_LOCAL_LIVE_FILE"), log,
                                                     game_dir);
    const CoopStallDetect::StacksMode stacks = CoopStallDetect::ParseStacksMode(std::getenv("LICHII_COOP_STALL_STACKS"));
    LOG_INFO(Core, "coop: stall watch: on (presents stop 10 s, or threads keep running without a core): dumps to {}; "
                   "log {}; native stacks 20 s after the last present: {} (LICHII_COOP_STALL_STACKS; LICHII_COOP_STALL_WATCH=0: "
                   "off)",
             dir.empty() ? "nowhere" : dir, log.empty() ? "not a file (escapes not watched)" : log,
             stacks == CoopStallDetect::StacksMode::Off ? "off (the round's driver)" : "on, in their own scope");
    if (dir.empty()) return;
    CoopStallDetect::Detector det;
    CoopStallDetect::LineSplitter split;
    std::vector<std::string> recent;   // (the last stall lines, for info.txt)
    std::FILE* f = log.empty() ? nullptr : std::fopen(log.c_str(), "rb");
    if (f != nullptr) std::fseek(f, 0, SEEK_END);   // (from now: the start's loads are not watched)
    std::vector<char> buf(1 << 16);
    std::string stop_folder;              // (the presents step's folder ...)
    std::uint64_t stop_presents = 0;      // (... and the present count it saw: the same stop when it is unchanged)
    while (!g_stop.load()) {
        for (int i = 0; i < 4 && !g_stop.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(250));
        if (g_stop.load()) break;
        const std::int64_t now = NowMs();
        det.Presents(g_presents.load(std::memory_order_relaxed), now);
        for (int reads = 0; f != nullptr && reads < 16; ++reads) {   // (at most 1 MB a second)
            const std::size_t n = std::fread(buf.data(), 1, buf.size(), f);
            if (n == 0) {
                std::clearerr(f);
                break;
            }
            split.Feed(std::string_view(buf.data(), n), [&](std::string_view line) {
                det.Line(line, now);
                if (CoopStallDetect::IsEscapeLine(line) || CoopStallDetect::EscapesInStats(line) > 0 ||
                    line.find("read no controller") != std::string_view::npos) {
                    recent.emplace_back(line);
                    if (recent.size() > 40) recent.erase(recent.begin());
                }
            });
        }
        const CoopStallDetect::Reason why = det.Tick(now);
        if (why == CoopStallDetect::Reason::None || g_stop.load()) continue;
        if (CoopStallDetect::StepMayTrace(why)) {   // (FrozenStacks only)
            std::string folder = stop_folder;
            if (folder.empty() || stop_presents != det.PresentCount()) folder = Snapshot(why, det, now, dir, log, recent);
            if (!folder.empty() && !g_stop.load()) Stacks(folder, stacks);
            continue;
        }
        const std::string folder = Snapshot(why, det, now, dir, log, recent);
        if (why == CoopStallDetect::Reason::PresentsStopped) stop_folder = folder, stop_presents = det.PresentCount();
    }
    if (f != nullptr) std::fclose(f);
}

std::thread* g_thread = nullptr;   // (never destroyed at exit: a joinable std::thread there would end the process)

}   // namespace

void Start(const char* game_dir) {
    const char* e = std::getenv("LICHII_COOP_STALL_WATCH");
    if (e != nullptr && (std::strcmp(e, "0") == 0 || std::strcmp(e, "off") == 0)) return;
    if (g_started.exchange(true)) return;
    g_stop.store(false);
    g_done.store(false);
    g_thread = new std::thread([dir = std::string(game_dir != nullptr ? game_dir : "")] {
        Run(dir);
        g_done.store(true);
    });
}

// No step starts after it; a tracer that runs is ended (SIGTERM: timeout passes it on, and a tracer that ends detaches,
// the game is never left stopped). The thread is joined when it ends within 1 s, else left to the process's end.
void Stop() {
    g_stop.store(true);
    if (const int c = g_child.load(); c > 0) kill(c, SIGTERM);
    if (g_thread == nullptr) return;
    for (int i = 0; i < 100 && !g_done.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (g_done.load()) g_thread->join();
    else g_thread->detach();
    delete g_thread;
    g_thread = nullptr;
}

#else
void Start(const char*) {}
void Stop() { g_stop.store(true); }
#endif

} // namespace CoopStallWatch
