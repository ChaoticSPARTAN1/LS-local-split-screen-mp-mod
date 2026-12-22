// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the game's side of coop_local_ocarina_self.h (a local Saria's own Ocarina). Credit: ChaoticSPARTAN1.
//
// Frame: the frame thread, from coop_local_ocarina_p2_game.h's Frame (the hook's local frame, after
// CoopLocalGame::Frame). It reads each Saria seat's pad and her Player's AS command, player 1's event flag and command,
// and the controller manager's controllers, steps the sessions and writes their log lines.
// Caller: the calc thread, a CoopCallers caller after the puppets: the game calls the sessions ask for (her Player's
// play call, the note's start and stop), through CoopLocalOcarinaSelf::Hands.
// Reads only, but for the module's own block (one game malloc) and what the game's own calls do.
//
// Fix round 2: Frame also tells each seat whether HER OWN quick-swap carousel is armed, open or closing (review B1:
// such a seat is not covered), and whether any carousel is (no hand-over then). With rc2-qs-nopause in the build its
// own window and drop count too. And the test switch: LICHII_COOP_LOCAL_OCARINA_SELF_CTL=<file>, looked at twice a
// second (`off`, `on`, `strip`, `idle`), so one launch can test with this and without it.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_callers.h"
#include "coop_character.h"
#include "coop_local_game.h"
#include "coop_local_input.h"
#include "coop_local_ocarina_self.h"
#include "coop_local_pad.h"
#include "coop_local_saria.h"
#include "coop_puppet.h"
#if __has_include("coop_local_qs_nopause.h")
#include "coop_local_qs_nopause.h"   // (rc2-qs-nopause, when it is in the build: its window and its drop)
#define COOP_OCARINA_SELF_HAS_QS_NOPAUSE 1
#endif
#include "coop_local_qs_padswap.h"   // (rc2r1-quickswap: the manager's slots as they were while her carousel trades them)

namespace CoopLocalOcarinaSelfGame {

static_assert(CoopLocalOcarinaSelf::game::kMalloc == CoopPuppet::addr::kMalloc);
static_assert(CoopLocalOcarinaSelf::game::kPlayAs == CoopPuppet::addr::kPlayAs);
static_assert(CoopLocalOcarinaSelf::game::kActorState == CoopPuppet::addr::kActorState &&
              CoopLocalOcarinaSelf::game::kStatePresent == CoopPuppet::addr::kStatePresent);

inline constexpr int kCallerOrder = 70;   // after the puppets and every other caller (the boss rooms are 50, the hook's 60)

inline std::atomic<std::uint64_t>& MainBase() {
    static std::atomic<std::uint64_t> base{0};
    return base;
}

// The calc thread (CoopCallers): one game call at a time.
inline std::optional<CoopPuppet::Call> Caller(CoopPuppet::Guest& guest, bool after_call, std::uint64_t result,
                                              std::uint64_t /*now_ms*/) {
    static CoopLocalOcarinaSelf::Hands hands;
    const auto read = [&guest](std::uint64_t a, void* out, std::size_t n) { return guest.Read(a, out, n); };
    const auto write = [&guest](std::uint64_t a, const void* in, std::size_t n) { return guest.Write(a, in, n); };
    const auto c = hands.Next(CoopLocalOcarinaSelf::The(), MainBase().load(std::memory_order_relaxed), read, write, after_call, result);
    if (!c) return std::nullopt;
    CoopPuppet::Call out;
    out.function = c->function;
    out.x[0] = c->x0;
    out.s0 = c->s0;
    return out;
}

// The test switch's file: read when it is there, at most every 30 frames. Its words: CoopLocalOcarinaSelf::CtlFrom.
inline void TestSwitch(CoopLocalOcarinaSelf::Live& live, std::uint64_t frame, const std::function<void(const std::string&)>& say) {
    static const char* path = std::getenv("LICHII_COOP_LOCAL_OCARINA_SELF_CTL");
    static std::string last;
    static bool said = false;
    if (path == nullptr || *path == 0 || frame % 30 != 1) return;
    if (!said) said = true, say(std::string("ocarina self: test switch: watching ") + path + " (off, on, strip, idle)");
    std::ifstream f(path);
    if (!f) return;
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (text.size() > 200) text.resize(200);
    if (text == last) return;
    last = text;
    const CoopLocalOcarinaSelf::Ctl c = CoopLocalOcarinaSelf::CtlFrom(text);
    if (c.on && *c.on != live.Run()) {
        live.SetRun(*c.on);
        say(*c.on ? "ocarina self: test switch: ON again (a local Saria's d-pad takes out her own Ocarina)"
                  : "ocarina self: test switch: OFF (her d-pad reaches the game as without this: rc2-auto-3 and rc2-auto-9 act)");
    }
    if (c.strip && *c.strip != live.Strip()) {
        live.SetStrip(*c.strip);
        say(*c.strip ? "ocarina self: test switch: her press alone takes only the cross out of her Player's reads (strip)"
                     : "ocarina self: test switch: her press alone hands her Link the idle controller (idle)");
    }
}

inline void Frame(coop::host::GameMemory& memory, bool in_game, const std::function<void(const std::string&)>& log = {}) {
    namespace self = CoopLocalOcarinaSelf;
    self::Live& live = self::The();
    if (!live.Switch().on) return;
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    self::In in;
    static int known = 0;   // 0: not looked yet, 1: the build the calls were read from (or unreadable), 2: another
    static bool added = false, idle_said = false;
    static std::uint64_t status_at = 0, frame = 0;
    frame++;
    std::array<std::optional<std::string>, self::kMost> anims;
    std::optional<std::string> p1_anim;
    const auto say = [&log](const std::string& line) {
        if (log) log("local co-op: " + line);
    };
    TestSwitch(live, frame, say);
    if (game != nullptr && in_game && CoopLocalGame::HasSeats()) {
        const std::uint64_t base = memory.main_base();
        const auto read = [&memory](std::uint64_t a, void* out, std::size_t n) {
            return memory.read(a, std::span<std::uint8_t>(static_cast<std::uint8_t*>(out), n));
        };
        std::array<bool, 4> in_use{true, false, false, false};
        bool any_saria = false;
        for (const CoopLocalGame::SeatNow& s : CoopLocalGame::Seats()) {
            if (s.player < 1 || s.player > self::kMost) continue;
            in_use[CoopLocalInput::ControllerFor(s.player)] = true;
            if (s.actor == 0) continue;
            in.local = true;
            if (!CoopLocalSaria::PlaysSaria(CoopLocalSaria::TheSwitches(), s.player, CoopCharacter::Of(s.player))) continue;
            any_saria = true;
            const auto i = static_cast<std::size_t>(s.player - 1);
            self::SeatIn& si = in.seat[i];
            si.saria = true;
            si.actor = s.actor;
            std::uint64_t b = 0;
            std::int32_t st[4] = {};
            si.pad = game->ReadPad(s.player, &b, st);   // (the module's word back; her own word is kept by OnModuleRead)
            si.buttons = si.pad ? live.Raw(s.player) : 0;
            coop::host::PlayerReader reader(memory);
            reader.set_actor(s.actor);
            if (const auto a = reader.read_animation()) anims[i] = a->name;
            if (anims[i]) si.anim = std::string_view(*anims[i]);
            if ((si.buttons & live.Switch().open) != 0) {   // (only while she asks for it: the save's equipped Ocarina)
                const auto e = reader.read_equipment();
                si.has_ocarina = e && e->ocarina && e->ocarina->rfind("Item_Ocarina_", 0) == 0;
            }
            // (review B1) Her own quick-swap carousel, from the press that arms it to the end of its fade: this
            // thread steps it (CoopLocalGame::Frame, just before this), so its session is read as it is now.
            const CoopLocalQuickSwap::Session& qs = game->QuickSwap().TheSession();
            si.carousel = qs.Active() && qs.Owner() == s.player;
#ifdef COOP_OCARINA_SELF_HAS_QS_NOPAUSE
            if (CoopLocalQsNoPause::The().Switch().on)
                si.carousel = si.carousel || CoopLocalQsNoPause::The().Owner() == s.player ||
                              CoopLocalQsNoPause::The().DropSeat() == s.player;
#endif
        }
        in.quick_swap = game->QuickSwap().TheSession().Active();
#ifdef COOP_OCARINA_SELF_HAS_QS_NOPAUSE
        in.quick_swap = in.quick_swap || (CoopLocalQsNoPause::The().Switch().on && CoopLocalQsNoPause::The().Busy());
#endif
        if (any_saria) {
            if (known == 0) {
                const self::Code code = self::CodeCheck(base, read);
                known = code == self::Code::differs ? 2 : 1;
                say(known == 1 ? std::string("ocarina self: on: a local Saria's d-pad ") + self::DpadName(live.Switch().open) +
                                     " takes out her own Ocarina in her half, notes low to high " +
                                     (live.Switch().prompt_notes ? "L R Y X A" : "L R A Y X") +
                                     (live.Switch().song ? ", the same button again hands over to the game's Ocarina (songs)"
                                                         : ", no hand-over to the game's Ocarina (SONG=0)") +
                                     (live.Strip() ? ", her press alone takes only the cross out of her Player's reads (PRESS=strip)" : "") +
                                     " (LICHII_COOP_LOCAL_OCARINA_SELF=0: off; the game's "
                                     "code " + (code == self::Code::same ? "is the build its calls were read from)"
                                                                        : "could not be read here: going by the build id)")
                               : std::string("ocarina self: off: the game's code is not the build its calls were read from"));
            }
            in.usable = known == 1;
            in.split = game->SplitNow();
            coop::host::PlayerReader p1(memory);   // (no actor set: player 1's Link)
            in.event = p1.read_event_running().value_or(false);
            if (const auto a = p1.read_animation()) {
                in.game_ocarina = a->name.find("Ocarina") != std::string::npos;
                p1_anim = a->name;
            }
            if (p1_anim) in.p1_anim = std::string_view(*p1_anim);
            // The manager's controllers: each extra player's own, and one no seat uses with no pad on it (the idle one).
            std::uint64_t manager = 0;
            read(base + CoopLocalInput::addr::kControllerManager, &manager, 8);
            const auto slot = [&](std::uint32_t index) {
                std::uint64_t c = 0;
                // (rc2r1-quickswap S1: while controller 0 and hers are traded under her carousel, her "own" stays HER
                // controller, so his Link's reads are never taken for hers here)
                return manager != 0 && CoopLocalQsPadSwap::The().Swap().UnswappedRead(read, manager + CoopLocalInput::ControllerSlot(index), &c, 8) ? c : 0;
            };
            std::array<std::uint64_t, self::kMost> own{};
            for (int k = 1; k <= self::kMost; k++) own[static_cast<std::size_t>(k - 1)] = slot(CoopLocalInput::ControllerFor(k));
            std::uint64_t idle = 0;
            const auto connected = [&](std::uint32_t index) -> std::optional<std::uint8_t> {
                const std::uint64_t c = slot(index);
                std::uint8_t byte = 0;
                if (c == 0 || !read(c + CoopLocalPad::addr::kConnected, &byte, 1)) return std::nullopt;
                return byte;
            };
            if (const auto index = CoopLocalPad::IdleIndex(in_use, connected)) idle = slot(*index);
            live.SetControllers(own, idle);
            if (!idle_said && in.usable) {
                idle_said = true;
                char line[200];
                std::snprintf(line, sizeof line,
                              idle != 0 ? "ocarina self: her Link will read the idle controller 0x%llx while her Ocarina is out (it stands still)"
                                        : "ocarina self: the game has no idle controller (0x%llx): her Link keeps her pad while her Ocarina is out",
                              static_cast<unsigned long long>(idle));
                say(line);
            }
            MainBase().store(base, std::memory_order_relaxed);
            if (!added && in.usable) {
                added = true;
                CoopCallers::Add(kCallerOrder, &Caller);
            }
        }
    }
    const self::Out o = live.Step(in);
    for (const std::string& line : o.notes) say(line);
    // (a round reads these: the reads that were kept away while an Ocarina was out, every 10 s at most)
    bool out = false;
    for (int k = 1; k <= self::kMost; k++) out = out || live.PhaseOf(k) != self::Phase::idle;
    if (out && frame - status_at >= 300) {
        status_at = frame;
        char line[240];
        std::snprintf(line, sizeof line,
                      "ocarina self: so far %llu menu reads kept on player 1's controller, %llu reads of her Link on the idle controller, "
                      "%llu with only the cross out, %llu polls of controller 0 with her handed-over press; player 2's session: %s",
                      static_cast<unsigned long long>(live.KeptReads()), static_cast<unsigned long long>(live.HeldReads()),
                      static_cast<unsigned long long>(live.CrossReads()), static_cast<unsigned long long>(live.HandPolls()),
                      self::PhaseText(live.PhaseOf(1)));
        say(line);
    }
}

}  // namespace CoopLocalOcarinaSelfGame
