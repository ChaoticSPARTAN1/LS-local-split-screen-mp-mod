// SPDX-License-Identifier: GPL-3.0-or-later
// The account save's committed folder without the Longshot 3.1 save lock (coop_save_root.h, ledger B119).
// Credit: ChaoticSPARTAN1.
#include "coop_save_root.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <mutex>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <dlfcn.h>
#include <unistd.h>
#endif

#include "common/logging.h"
#include "coop_host_sym.h"

namespace CoopSaveRoot {

namespace {

using RootFn = int (*)(char*, size_t);

void* ExeSymbol(const char* name) {
    return CoopHostSym::Find(name);
}

RootFn ExeRoot() {
    static const RootFn fn = reinterpret_cast<RootFn>(ExeSymbol("hos_coop_fs_save_root"));
    return fn;
}

std::uint64_t NowMs() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

// The paths of this process's open files.
std::vector<std::string> OpenFiles() {
    std::vector<std::string> out;
#ifndef _WIN32
    DIR* d = opendir("/proc/self/fd");
    if (d == nullptr) return out;
    while (const dirent* e = readdir(d)) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        const std::string link = std::string("/proc/self/fd/") + e->d_name;
        char buf[4096];
        const ssize_t n = readlink(link.c_str(), buf, sizeof buf - 1);
        if (n <= 0) continue;
        buf[n] = 0;
        out.emplace_back(buf);
    }
    closedir(d);
#endif
    return out;
}

std::mutex g_mutex;
bool g_decided = false;
Way g_way = Way::none;
std::optional<std::string> g_found;   // (the staged way: the first folder found, kept)
std::uint64_t g_looked_ms = 0;
int g_said = 0;

// Under g_mutex: the way, decided at the first call (the save is mounted by then: the game mounts it at its start).
void DecideLocked() {
    if (g_decided) return;
    g_decided = true;
    const bool on = SwitchOn(std::getenv("LICHII_COOP_SAVE_ROOT_SAFE"));
    bool staged = ExeSymbol("hos_posix_save_walk") != nullptr;
    std::optional<std::string> lock;
    if (!staged) {
        lock = AccountRoot(OpenFiles());
        staged = lock.has_value();
    }
    g_way = Choose(on, staged, ExeRoot() != nullptr);
    LOG_INFO(Core, "coop: save folder: {} (host {}; LICHII_COOP_SAVE_ROOT_SAFE{}){}", NameOf(g_way),
             staged ? "stages saves: Longshot 3.1" : "does not stage saves", on ? " on" : "=0",
             g_way == Way::work_lock ? ": the exe's hos_coop_fs_save_root is never called here (on 3.1 it keeps the save "
                                       "lock, and the next save load waits for ever: B119)"
             : on || !staged         ? ""
                                     : ": the exe's call on a staged host (it keeps the save lock: a save load can hang)");
}

}  // namespace

std::optional<std::string> Get() {
    std::lock_guard lock(g_mutex);
    DecideLocked();
    if (g_way == Way::none) return std::nullopt;
    if (g_way == Way::exe) {
        char buf[1024] = {};
        if (!ExeRoot()(buf, sizeof buf) || buf[0] == 0) return std::nullopt;
        return std::string(buf);
    }
    if (g_found) return g_found;
    const std::uint64_t now = NowMs();
    if (g_looked_ms != 0 && now - g_looked_ms < 2000) return std::nullopt;
    g_looked_ms = now;
    g_found = AccountRoot(OpenFiles());
    if (g_said < 3) {
        if (g_found) {
            g_said = 3;
            LOG_INFO(Core, "coop: save folder: {} (from its work copy's lock file)", *g_found);
        } else {
            ++g_said;
            LOG_INFO(Core, "coop: save folder: no work copy's lock file open yet (the module's files beside the save wait "
                           "for it)");
        }
    }
    return g_found;
}

bool Available() {
    // (not decided here: the module starts before the game mounts its save)
    return ExeRoot() != nullptr || ExeSymbol("hos_posix_save_walk") != nullptr;
}

}  // namespace CoopSaveRoot
