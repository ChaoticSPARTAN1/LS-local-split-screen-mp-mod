// SPDX-License-Identifier: GPL-3.0-or-later
// The account save's committed folder (<user>/save/<uid>), for the module's own files beside it (the character
// selector's record, coop_charselect_live.cpp) and the co-op save switch (coop_save.h, through coop_hookshot.cpp).
// Stream RC3.0.1 fix, ledger B119. Credit: ChaoticSPARTAN1.
//
// Why this is not simply the exe's hos_coop_fs_save_root (the multiplayer mod's patch 0008):
//  - On Longshot 3.0 that call took the host's mount lock, copied the folder's name and let the lock go.
//  - Longshot 3.1 stages saves (the game writes a work copy, <user>/save-work/<uid>, published into the committed folder
//    at each Commit). Its hos_fs_save_root now RETURNS WITH THE SAVE LOCK HELD (a pthread read lock) whenever it has a
//    folder to give, for a second call, hos_fs_save_end, to let it go (host/nn_fs.c; host/control.c's save bridge pairs
//    them). The mod's branch longshot-31 exports hos_coop_fs_save_root as the first call alone, and the exe does not
//    export hos_fs_save_end at all. So every call the module made kept one read lock for good.
//  - The game's next save file open (OpenFile on the staged save takes the save lock for writing) then waits for ever:
//    Continue -> Load puts the black loading screen up and the game never gets into play (round rc3.0r1, B119). The
//    character selector called it twice every 2 s while the title was up, so every co-op launch with the selector on
//    hung; with the selector off (LICHII_COOP_CHARSELECT=0) or the module off nothing called it and the save loaded.
//
// What the module does instead (LICHII_COOP_SAVE_ROOT_SAFE, on unless "0"): on a host that stages saves it NEVER calls
// hos_coop_fs_save_root. The folder comes from the work copy's ownership file, which the host keeps open for the whole
// run (save_own: <user>/save-work/<uid>.lock, an open file of this process, so /proc/self/fd names it): <user>/save/<uid>.
// A staged host is one that exports hos_posix_save_walk (3.1's save helpers; 3.0 has none) or has such a file open.
// On a 3.0 host (no staging) the exe's call is used as before: it lets its lock go there. A guest's own co-op work copy
// (<uid>-coop.lock) is not the account's and is never taken. Windows has no /proc: the exe's call as before (a Windows
// 3.1 build would need the export to release its lock). LICHII_COOP_SAVE_ROOT_SAFE=0: the exe's call always (RC3.0;
// it hangs the load on 3.1).
//
// Standard C++ only above the live part, so the tests build it (tests/hookshot/save_root_test.cpp).
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace CoopSaveRoot {

// How the folder is found.
enum class Way : unsigned char {
    exe,         // the exe's hos_coop_fs_save_root (Longshot 3.0: it lets its lock go)
    work_lock,   // the staged save's ownership file, never the exe's call (Longshot 3.1)
    none,        // no way: the module's files beside the save are not kept (as an exe without patch 0008)
};
inline const char* NameOf(Way w) {
    return w == Way::exe ? "exe" : w == Way::work_lock ? "work copy's lock file" : "none";
}

// `on`: LICHII_COOP_SAVE_ROOT_SAFE not "0". `staged`: the host stages saves. `exe_call`: the exe exports
// hos_coop_fs_save_root. A staged host never gets the exe's call while the switch is on.
inline Way Choose(bool on, bool staged, bool exe_call) {
    if (on && staged) return Way::work_lock;
    return exe_call ? Way::exe : Way::none;
}

inline bool SwitchOn(const char* v) {
    if (v == nullptr) return true;
    const std::string_view s(v);
    return !(s == "0" || s == "off" || s == "false" || s == "no");
}

// The account's uid as the host names its save folders: 32 lower-case hex digits ("%016llx%016llx").
inline bool IsUid(std::string_view s) {
    if (s.size() != 32) return false;
    for (const char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

// One open file's path (a /proc/self/fd link's target): the committed folder of the account save whose work copy's
// ownership file it is ("<user>/save-work/<uid>.lock" -> "<user>/save/<uid>"); nothing for any other path, a deleted
// file, or a guest's co-op copy ("<uid>-coop.lock").
inline std::optional<std::string> CommittedOf(std::string_view link) {
    static constexpr std::string_view kDeleted = " (deleted)";
    static constexpr std::string_view kLock = ".lock";
    static constexpr std::string_view kWork = "save-work";
    if (link.empty() || link.front() != '/') return std::nullopt;
    if (link.size() >= kDeleted.size() && link.substr(link.size() - kDeleted.size()) == kDeleted) return std::nullopt;
    const std::size_t slash = link.rfind('/');
    const std::string_view name = link.substr(slash + 1);
    if (name.size() <= kLock.size() || name.substr(name.size() - kLock.size()) != kLock) return std::nullopt;
    const std::string_view uid = name.substr(0, name.size() - kLock.size());
    if (!IsUid(uid)) return std::nullopt;   // (also refuses "<uid>-coop")
    if (slash == 0) return std::nullopt;
    const std::string_view dir = link.substr(0, slash);   // <user>/save-work
    const std::size_t up = dir.rfind('/');
    if (up == std::string_view::npos || dir.substr(up + 1) != kWork || up == 0) return std::nullopt;
    const std::string_view user = dir.substr(0, up);
    return std::string(user) + "/save/" + std::string(uid);
}

// Of all the open files' paths, the account save's committed folder: the one ownership file there is. Several
// different ones (more than one account mounted): nothing, as the account is not known then.
inline std::optional<std::string> AccountRoot(const std::vector<std::string>& links) {
    std::optional<std::string> found;
    for (const std::string& l : links) {
        const auto c = CommittedOf(l);
        if (!c) continue;
        if (found && *found != *c) return std::nullopt;
        found = c;
    }
    return found;
}

// ---- The live part (coop_save_root.cpp; the module only) -----------------------------------------------------------
// The folder (no trailing separator; on Linux with '/'), or nothing when it is not known (yet). Any thread. The staged
// way keeps the first folder it found (the account's does not change in a run) and looks again at most every 2 s.
std::optional<std::string> Get();
// Whether there is any way (the exe's export, or a staged host): false = "this Hookshot has no save-folder export".
bool Available();

}  // namespace CoopSaveRoot
