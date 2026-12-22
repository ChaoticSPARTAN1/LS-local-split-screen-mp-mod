// SPDX-License-Identifier: GPL-3.0-or-later
// Local co-op from the menu, live (coop_local_join.h has the rules): the saved settings with the environment over
// them, the "press A to join" watch, and the start and stop through the switchboard (coop_local.h).
//
// - The game side (CoopLocalGame::Install) hands it a way to sample the controllers; CoopLocalGame::Frame calls Frame
//   on the calc thread each frame hook, before the switchboard's own Frame.
// - The Multiplayer tab (hookshot/src/coop_pause.cpp) calls SetSaved, Arm, Leave and Get, and Feed while its Local
//   co-op page is drawn (so a join is seen even if the game's frames wait under the menu [guess]).
// Off-switch: LICHII_COOP_LOCAL_MENU=0: the page is the old placeholder, nothing here samples or starts anything.
// Off by default in effect: with local_coop off and the watch not armed, nothing is sampled (the game as today).
// Thread-safe.
#pragma once

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "coop_local.h"
#include "coop_local_join.h"

namespace CoopLocalMenu {

using CoopLocalJoin::Env;
using CoopLocalJoin::Hearts;
using CoopLocalJoin::Settings;
using CoopLocalJoin::Split;

enum class Player2 : std::uint8_t { Idle, Watching, Starting, Joined, Stopping };

// What the Local co-op page shows.
struct Snapshot {
    bool available = false;   // installed, and LICHII_COOP_LOCAL_MENU is not 0
    bool supported = false;   // this game build has local co-op (CoopLocal::Devices not empty)
    bool in_play = false;     // a save is loaded and Link is there
    Player2 p2 = Player2::Idle;
    std::string pad;          // player 2's controller while joined
    std::string why;          // why the last join did not work ("": it did, or none was tried)
    Env env;                  // the variables over the saved settings (the rows say so)
};

class Live {
public:
    using Sample = std::function<std::vector<CoopLocalJoin::Pad>()>;
    using Log = std::function<void(const std::string&)>;
    using Clock = std::function<std::int64_t()>;

    // At the game side's start. keyboard_slot: CoopLocalGame's Device slot of the keyboard and mouse.
    void Install(Sample sample, int keyboard_slot, Env env, bool menu_on, Log log = {}, Clock clock = {}) {
        std::lock_guard lock(mutex_);
        sample_ = std::move(sample);
        keyboard_ = keyboard_slot;
        env_ = env;
        menu_on_ = menu_on;
        log_ = std::move(log);
        clock_ = std::move(clock);
        installed_ = true;
        boot_ = menu_on_ && CoopLocalJoin::ArmAtBoot(saved_, env_);
        if (boot_) Say("local co-op is on (coop-options.ini local_coop): player 2 presses A on their controller to join");
    }

    // The saved settings: from the files at the module's start (at_boot), then each change on the menu. A split
    // change counts at once while local co-op is on; turning it off stops local co-op.
    void SetSaved(const Settings& s, bool at_boot) {
        std::lock_guard lock(mutex_);
        const Settings before = CoopLocalJoin::Effective(saved_, env_);
        saved_ = s;
        if (at_boot) {
            boot_ = installed_ && menu_on_ && CoopLocalJoin::ArmAtBoot(saved_, env_);
            return;
        }
        if (!installed_ || !menu_on_) return;
        const Settings now = CoopLocalJoin::Effective(saved_, env_);
        if (now.split != before.split) CoopLocal::SetSplit(now.split);
        if (!s.on) {
            boot_ = false;
            watch_.Disarm();
            if (CoopLocal::Get().state != CoopLocal::State::Off) {
                CoopLocal::Stop();
                Say("local co-op turned off on the menu: player 2 leaves");
            }
        }
    }

    // The menu's "join": the next A on another controller joins (player 1's are the ones just used).
    void Arm() {
        std::lock_guard lock(mutex_);
        if (!installed_ || !menu_on_ || !saved_.on) return;
        StepLocked(Now(), false);   // (a fresh sample first, so the controller that pressed is player 1's)
        watch_.Arm(Now(), CoopLocalJoin::Rule::Recent);
        why_.clear();
        Say("local co-op: waiting for player 2 to press A");
    }

    // The menu's "leave": player 2 goes, and nothing joins until the next Arm.
    void Leave() {
        std::lock_guard lock(mutex_);
        boot_ = false;
        watch_.Disarm();
        if (CoopLocal::Get().state != CoopLocal::State::Off) {
            CoopLocal::Stop();
            Say("local co-op: player 2 left (menu)");
        }
    }

    // The calc thread, each frame hook.
    void Frame(bool in_play) {
        std::lock_guard lock(mutex_);
        in_play_ = in_play;
        if (!installed_ || !menu_on_) return;
        if (boot_ && in_play) {
            boot_ = false;
            StepLocked(Now(), false);
            watch_.Arm(Now(), CoopLocalJoin::Rule::Last);
            const auto& o = watch_.Owners();
            Say(std::string("local co-op: in play; waiting for player 2 to press A") +
                (o.empty() ? " (any controller)" : " (not on player 1's last controller)"));
        }
        if (watch_.Armed() || boot_) StepLocked(Now(), in_play);
    }

    // The menu's thread, while its Local co-op page is drawn: also before a join is asked for, so the controller
    // player 1 moves through the page with is known as player 1's when the watch is armed.
    void Feed() {
        std::lock_guard lock(mutex_);
        if (installed_ && menu_on_) StepLocked(Now(), in_play_);   // (only while the page shows: never in play)
    }

    Snapshot Get() const {
        std::lock_guard lock(mutex_);
        Snapshot s;
        s.available = installed_ && menu_on_;
        s.env = env_;
        s.in_play = in_play_;
        s.why = why_;
        if (!s.available) return s;
        const std::vector<CoopLocal::Device> devices = CoopLocal::Devices();
        s.supported = !devices.empty();
        const CoopLocal::Status st = CoopLocal::Get();
        switch (st.state) {
        case CoopLocal::State::Starting: s.p2 = Player2::Starting; break;
        case CoopLocal::State::Stopping: s.p2 = Player2::Stopping; break;
        case CoopLocal::State::On: s.p2 = Player2::Joined; break;
        case CoopLocal::State::Off: s.p2 = watch_.Armed() || boot_ ? Player2::Watching : Player2::Idle; break;
        }
        if (st.state == CoopLocal::State::On && st.players >= 2) {
            for (const CoopLocal::Device& d : devices)
                if (d.slot == st.seat[1].device) s.pad = d.name;
            if (s.pad.empty()) s.pad = pad_;
        }
        if (st.state == CoopLocal::State::Off && st.why != CoopLocal::Why::Ok) s.why = std::string(CoopLocal::Text(st.why));
        return s;
    }

    // The settings that count now (saved, with the variables over them): other features read the hearts here.
    Settings Effective() const {
        std::lock_guard lock(mutex_);
        return CoopLocalJoin::Effective(saved_, env_);
    }
    std::optional<std::uint32_t> P1OwnerSerial() const {
        std::lock_guard lock(mutex_);
        return p1_owner_serial_;
    }

private:
    std::int64_t Now() const {
        if (clock_) return clock_();
        using namespace std::chrono;
        return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    }
    void Say(const std::string& line) const {
        if (log_) log_(line);
    }

    void StepLocked(std::int64_t now, bool allowed) {
        if (!sample_) return;
        const std::optional<std::uint32_t> owner_before = watch_.PrimaryOwner();
        const std::optional<CoopLocalJoin::Pad> pad = watch_.Step(now, sample_(), allowed);
        if (!pad) return;
        const std::uint32_t p1_ser = owner_before.value_or(0);
        if (p1_ser != 0) p1_owner_serial_ = p1_ser;
        CoopLocal::Config config;
        config.seats = {{keyboard_, "", std::nullopt, p1_ser, p1_ser},
                        {pad->slot, "", std::nullopt, pad->serial, p1_ser}};
        config.split = CoopLocalJoin::Effective(saved_, env_).split;
        const CoopLocal::Why why = CoopLocal::Start(config);
        if (why != CoopLocal::Why::Ok) watch_.ReArmKeepOwners();
        pad_ = pad->name.empty() ? "Controller" : pad->name;
        why_ = why == CoopLocal::Why::Ok ? std::string() : std::string(CoopLocal::Text(why));
        Say("local co-op: \"" + pad_ + "\" (controller " + std::to_string(pad->slot) + ") pressed A: player 2 joins: " +
            std::string(CoopLocal::Text(why)));
    }

    mutable std::mutex mutex_;
    Sample sample_;
    Log log_;
    Clock clock_;
    int keyboard_ = -1;
    Env env_;
    Settings saved_;
    bool installed_ = false;
    bool menu_on_ = false;
    bool boot_ = false;      // arm the watch at the first frame in play (local_coop = on at the start)
    bool in_play_ = false;
    CoopLocalJoin::Watch watch_;
    std::optional<std::uint32_t> p1_owner_serial_;
    std::string pad_, why_;
};

inline Live& TheLive() {
    static Live live;
    return live;
}

// The environment, read once (LICHII_COOP_LOCAL, LICHII_COOP_LOCAL_SPLIT, LICHII_COOP_LOCAL_HEARTS).
inline Env EnvNow() {
    return CoopLocalJoin::ReadEnv(std::getenv("LICHII_COOP_LOCAL"), std::getenv("LICHII_COOP_LOCAL_SPLIT"),
                                  std::getenv("LICHII_COOP_LOCAL_HEARTS"));
}
// LICHII_COOP_LOCAL_MENU=0 (also off, no, false): this whole feature is off. Default on.
inline bool MenuOn() {
    const char* e = std::getenv("LICHII_COOP_LOCAL_MENU");
    return !(e && CoopLocalJoin::OnWord(e) == false);
}

}  // namespace CoopLocalMenu
