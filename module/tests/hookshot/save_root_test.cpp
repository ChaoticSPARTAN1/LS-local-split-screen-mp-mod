// SPDX-License-Identifier: GPL-3.0-or-later
// CoopSaveRoot (hookshot/src/coop_save_root.h): the account save's committed folder without Longshot 3.1's save lock
// (RC3.0.1, ledger B119). Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "coop_save_root.h"

namespace {
using CoopSaveRoot::AccountRoot;
using CoopSaveRoot::Choose;
using CoopSaveRoot::CommittedOf;
using CoopSaveRoot::Way;

// A user folder like a round's (<round>/saves/longshot) and the account uid round rc3.0r1's log mounted.
const std::string kUser = "/media/sd/oot/rounds/r1/saves/longshot";
const std::string kUid = "5a3c9e1f0b7d24680000000000000001";
}  // namespace

TEST_CASE("save root B119: a staged host never gets the exe's call while the switch is on") {
    CHECK(Choose(true, true, true) == Way::work_lock);    // Longshot 3.1 with patch 0008: the RC3.0 hang's case
    CHECK(Choose(true, true, false) == Way::work_lock);
    CHECK(Choose(true, false, true) == Way::exe);         // Longshot 3.0 (RC2.4): its call lets its lock go
    CHECK(Choose(true, false, false) == Way::none);       // no patch 0008: nothing kept, as before
    CHECK(Choose(false, true, true) == Way::exe);         // LICHII_COOP_SAVE_ROOT_SAFE=0: RC3.0 as it was
    CHECK(Choose(false, false, false) == Way::none);
}

TEST_CASE("save root B119: the switch reads 0, off, false and no as off, anything else as on") {
    CHECK(CoopSaveRoot::SwitchOn(nullptr));
    CHECK(CoopSaveRoot::SwitchOn("1"));
    CHECK(CoopSaveRoot::SwitchOn("on"));
    CHECK(CoopSaveRoot::SwitchOn(""));
    CHECK_FALSE(CoopSaveRoot::SwitchOn("0"));
    CHECK_FALSE(CoopSaveRoot::SwitchOn("off"));
    CHECK_FALSE(CoopSaveRoot::SwitchOn("false"));
    CHECK_FALSE(CoopSaveRoot::SwitchOn("no"));
}

TEST_CASE("save root B119: the work copy's lock file names the committed folder") {
    const auto c = CommittedOf(kUser + "/save-work/" + kUid + ".lock");
    REQUIRE(c.has_value());
    CHECK(*c == kUser + "/save/" + kUid);
    // the same folder the RC3.0 module wrote its record beside (save/<uid>.coop-characters.ini, round rc3.0r1-diag2)
    CHECK(*c + ".coop-characters.ini" == kUser + "/save/" + kUid + ".coop-characters.ini");
}

TEST_CASE("save root B119: other open files are not taken") {
    CHECK_FALSE(CommittedOf(kUser + "/save-work/" + kUid + "-coop.lock").has_value());       // a guest's own copy
    CHECK_FALSE(CommittedOf(kUser + "/save-work/" + kUid + ".lock (deleted)").has_value());
    CHECK_FALSE(CommittedOf(kUser + "/save-work/" + kUid + ".journal").has_value());
    CHECK_FALSE(CommittedOf(kUser + "/save-work/" + kUid).has_value());
    CHECK_FALSE(CommittedOf(kUser + "/save/" + kUid + ".lock").has_value());                 // not under save-work
    CHECK_FALSE(CommittedOf(kUser + "/save-work/5A3C9E1F0B7D24680000000000000001.lock").has_value());   // upper case
    CHECK_FALSE(CommittedOf(kUser + "/save-work/5a3c9e1f.lock").has_value());                // too short
    CHECK_FALSE(CommittedOf("save-work/" + kUid + ".lock").has_value());                     // not absolute
    CHECK_FALSE(CommittedOf("/save-work/" + kUid + ".lock").has_value());                    // no user folder
    CHECK_FALSE(CommittedOf("/" + kUid + ".lock").has_value());
    CHECK_FALSE(CommittedOf("").has_value());
    CHECK_FALSE(CommittedOf("socket:[123456]").has_value());
    CHECK_FALSE(CommittedOf("/dev/dri/renderD128").has_value());
}

TEST_CASE("save root B119: of all open files, the one account lock") {
    const std::string lock = kUser + "/save-work/" + kUid + ".lock";
    const std::vector<std::string> fds{"/dev/null", "pipe:[1]", kUser + "/save-work/" + kUid + "-coop.lock", lock,
                                       "/media/sd/oot/split31/data/game/image.bin"};
    const auto r = AccountRoot(fds);
    REQUIRE(r.has_value());
    CHECK(*r == kUser + "/save/" + kUid);
    CHECK(AccountRoot({lock, lock}) == r);   // the same file twice: the same folder
    CHECK_FALSE(AccountRoot({}).has_value());
    CHECK_FALSE(AccountRoot({"/dev/null"}).has_value());
    // two different accounts: not known which one is the game's
    CHECK_FALSE(AccountRoot({lock, kUser + "/save-work/00000000000000010000000000000002.lock"}).has_value());
}

TEST_CASE("save root B119: way names for the log") {
    CHECK(std::string(CoopSaveRoot::NameOf(Way::exe)) == "exe");
    CHECK(std::string(CoopSaveRoot::NameOf(Way::work_lock)) == "work copy's lock file");
    CHECK(std::string(CoopSaveRoot::NameOf(Way::none)) == "none");
}
