// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: each player's d-pad UP (mask) and DOWN (boots) hotkey works on THAT player's own character (stream
// rc2hud-26, ledger B091, 2026-11-21). Credit: ChaoticSPARTAN1.
//
// What the game's code says (read 2026-11-21 from the game image; listings in Coop/work-split/rc2hud-26/scratch/re):
//  - Player 2's controller reaches only three of the game's reads (coop_local_pad.h Router::Choose): her own Player's
//    pad read (patch 0024's sites 0 and 1, main+0x574ab0) and the menus' read (site 2, main+0x3303ca0). Sites 3 to 5
//    are hers only with LICHII_COOP_LOCAL_MENU_MORE=1 (off by default) [proven: the Router's code].
//  - The menus' read tests only the bits 0x40, 0x200 and 0x400 of the pressed word (+0x8), for the pause and map
//    buttons: `and w24, 0x440 / cmp 0x400` and `and w24, 0x240 / cmp 0x200` are its only uses of that word
//    (a_83323ca0.txt, main+0x3303e4c and +0x3303f34) [proven]. So her d-pad does NOT act through the menus' read.
//    (coop_local_ocarina_p2.h says her d-pad left "reaches the game's menu read"; the listing says otherwise.)
//  - Her own Player's read takes its controller's words +0x8, +0xc and +0x114 and passes the controller's bits 16 to
//    19 on into the Player's own input bits 0x100 to 0x800 (fairy-full's a_80594ab0.txt, main+0x574bb8..+0x574bc4 and
//    +0x575f10..+0x575f2c) [proven]. Those four bits are the cross (coop_local_fairy_aim.h: "the cross 16 to 19")
//    [inferred]; which of them is up and which is down is NOT known (learned below).
//  - So her d-pad up / down reaches the game only through her OWN Player's read [proven by elimination, given the
//    switches' defaults]. Yet the Ocarina her d-pad left started was player 1's (round saa2: Link played it). The
//    game's shortcut cross therefore hands its item to the game's FIRST Player, or to the save's one worn flag that
//    the first Player follows [inferred, unseen for masks and boots]. The masks and the boots are one shared worn
//    flag (PlayerStatus.EquipHeadArmor / EquipBoot): her Saria puppet also wears whatever that flag names
//    (CoopLocalSaria::AddTargets -> PlayerReader::read_equipment). So today her press most likely puts the mask on
//    BOTH characters, or on Link alone [guess: the probe below decides, first round].
//
// What this file does, only while local co-op has an extra player in play (LICHII_COOP_LOCAL_HOTKEY_P2):
//   own (default)  1. BLOCK: her d-pad up / down are taken out of HER controller for her Player's read alone (site 0)
//                     and put back at its stick read (site 1), as coop_unequip_pad.h and the round-3 Z guard do. Never
//                     player 1's controller, never the controller the game loaded. The game bits are learned from the
//                     players' own pads beside their controllers' words (CoopUnequipPad::BitLearner, kept to the
//                     cross 16..19), or set with LICHII_COOP_LOCAL_HOTKEY_GAME_UP / _DOWN=0x<hex>. Until a bit is
//                     known her button is NOT blocked (one line says so).
//                  2. HER OWN worn state: her d-pad up (a kid) puts the up slot's mask on or off HER; her d-pad down
//                     (an adult) puts the down slot's boots on or off HER. Only while the picture is split, no menu is
//                     merged, no quick swap is open and she is not playing an Ocarina she opened (her d-pad are notes
//                     then). Player 1's own press stays the game's own, on his Link, with the save's worn flag.
//                  3. HER PUPPET wears her own state: her head and boots pieces come from (2), not from the shared
//                     flag (CoopLocalSaria::AddTargets). A mask player 1 puts on is no longer put on her too.
//   probe          RC2 as before (nothing blocked, nothing changed) with the probe lines only.
//   0              off: nothing read, nothing written, no line.
// Sub-switches: LICHII_COOP_LOCAL_HOTKEY_BLOCK=0 (her presses reach the game again, her own state still kept),
// LICHII_COOP_LOCAL_HOTKEY_PUPPET=0 (her puppet wears the shared flag's pieces as before), LICHII_COOP_LOCAL_HOTKEY_PROBE=0
// (no probe lines).
//
// The slot's piece (shared items, ChaoticSPARTAN1's decision 8: both players' up slot holds the same mask) [guess, the probe's
// lines decide]: a mask (up) / boots (down) named in either of PlayerStatus's two saved, unnamed String64s (rc2hud-2:
// keys 0xa1f7ee2b, 0x2342b619; maybe the game's remembered shortcut), else the one the worn flag names now, else the
// last one either named this run. None known: her press does nothing and says so.
//
// How long her own pieces last (review round 2): while her seat stays asked for (CoopLocalGame::Seats() lists it).
// A door, a load or a cutscene hide makes her Player again (its actor 0 for a while) or leaves player 1's Player unread
// for some frames: her pieces, the slot memo and her puppet's dress are KEPT over those frames (only the strip is
// lifted). They are forgotten when her seat is no longer asked for, or when no extra player is (off, or no seat).
//
// The probe (both players, also with `probe`): on each d-pad up / down press it watches kProbeFrames calc frames and
// says ONE line: whose Player played a mask / boots change command (player 1's Link, her own Player, none), and how
// the worn flags and the two String64s changed. Player 1's own press is the reference (what the game does for him).
//
// NOT done here: the boots' effect on HER Player (Iron Boots weight, Hover Boots float). Her Player gets no boots
// piece from this file; Saria's skeleton does not wear Link's boots anyway (coop_saria_outfit.h StripsBoots). Her
// boots state is hers (her HUD slot, the log) and player 1's Link no longer gets her boots [needs the game's equip
// call on her Player's armor link, as coop_local_gear.h F1 does for the sword; a follow-up].
//
// Threads: Live::Step on the frame thread (LocalFrameOff); the strip on the game threads at patch 0024's Link sites
// (lock-free masks); the board read by the present thread (CoopLocalSaria::AddTargets), under its own lock.
// Standard C++ only, so the tests build it (tests/lichii/local_hotkey_p2_test.cpp).
#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_input.h"
#include "coop_unequip_pad.h"

namespace CoopLocalHotkeyP2 {

inline constexpr int kSeats = CoopLocalInput::kMostExtra + 1;   // player 1 and the extra players
static_assert(kSeats <= CoopUnequipPad::kSeats);
// Npad bits (the module's pad words): the d-pad.
inline constexpr std::uint64_t kUp = 1ull << 13, kDown = 1ull << 15;
inline constexpr int kUpButton = 13, kDownButton = 15;
inline constexpr std::uint64_t kHotkeys = kUp | kDown;
// The controller's own bits of the cross (the Player's read: 16 to 19 -> its bits 0x100 to 0x800).
inline constexpr std::uint32_t kCross = 0xfu << 16;

// The save's flags (docs/items.md; GameDataList of build e0f3ccfa).
inline constexpr std::uint32_t kEquipHeadArmor = 0x59d9c7b3;   // PlayerStatus.EquipHeadArmor
inline constexpr std::uint32_t kEquipBoot = 0xd107a85d;        // PlayerStatus.EquipBoot
inline constexpr std::uint32_t kUnnamedA = 0xa1f7ee2b, kUnnamedB = 0x2342b619;   // two saved, unnamed String64s

// The puppet's gear indexes (CoopPuppet::kGearNames: "head" 2, "boots" 4; checked where both are seen).
inline constexpr std::size_t kGearHead = 2, kGearBoots = 4;

inline constexpr std::uint32_t kProbeFrames = 90;   // calc frames a press is watched
inline constexpr int kProbeLines = 24;              // probe lines at most
inline constexpr int kNothingLines = 12;            // "nothing in her slot" / "not a kid's" lines at most

// ---- Switches ------------------------------------------------------------------------------------------------------
enum class Mode : std::uint8_t { off, probe, own };
struct Switches {
    Mode mode = Mode::own;
    bool block = true;     // LICHII_COOP_LOCAL_HOTKEY_BLOCK=0: false
    bool puppet = true;    // LICHII_COOP_LOCAL_HOTKEY_PUPPET=0: false
    bool lines = true;     // LICHII_COOP_LOCAL_HOTKEY_PROBE=0: false
    std::optional<CoopUnequipPad::GameBits> game_up, game_down;   // LICHII_COOP_LOCAL_HOTKEY_GAME_UP / _DOWN
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto is = [&](const char* n, const char* v) {
            const char* s = get(n);
            return s != nullptr && std::strcmp(s, v) == 0;
        };
        Switches s;
        if (is("LICHII_COOP_LOCAL_HOTKEY_P2", "0")) s.mode = Mode::off;
        else if (is("LICHII_COOP_LOCAL_HOTKEY_P2", "probe")) s.mode = Mode::probe;
        s.block = !is("LICHII_COOP_LOCAL_HOTKEY_BLOCK", "0");
        s.puppet = !is("LICHII_COOP_LOCAL_HOTKEY_PUPPET", "0");
        s.lines = !is("LICHII_COOP_LOCAL_HOTKEY_PROBE", "0");
        s.game_up = CoopUnequipPad::GameBitsFrom(get("LICHII_COOP_LOCAL_HOTKEY_GAME_UP"));
        s.game_down = CoopUnequipPad::GameBitsFrom(get("LICHII_COOP_LOCAL_HOTKEY_GAME_DOWN"));
        if (s.game_up && s.game_up->npad) s.game_up.reset();       // (the Npad bit is never the game's here)
        if (s.game_down && s.game_down->npad) s.game_down.reset();
        return s;
    }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// ---- Pieces ----------------------------------------------------------------------------------------------------------
inline bool IsMask(std::string_view n) { return n.starts_with("Armor_Child_Mask_") && n.size() > 17; }
inline bool IsBoot(std::string_view n) { return n == "Armor_Adult_HoverBoot" || n == "Armor_Adult_HeavyBoot"; }

// The save's shared flags this frame ("" none).
struct Shared {
    std::string head, boot, a, b;
    bool operator==(const Shared&) const = default;
};

// The up / down slot's piece, shared by both players [guess: see the header].
class SlotMemo {
public:
    void See(const Shared& s) {
        for (const std::string* n : {&s.head, &s.a, &s.b}) {
            if (IsMask(*n)) last_up_ = *n;
        }
        for (const std::string* n : {&s.boot, &s.a, &s.b}) {
            if (IsBoot(*n)) last_down_ = *n;
        }
        now_ = s;
        seen_ = true;
    }
    std::string Up() const { return Pick(true); }
    std::string Down() const { return Pick(false); }
    bool Seen() const { return seen_; }
    void Forget() { *this = SlotMemo{}; }

private:
    std::string Pick(bool up) const {
        const auto fits = [up](const std::string& n) { return up ? IsMask(n) : IsBoot(n); };
        if (fits(now_.a)) return now_.a;
        if (fits(now_.b)) return now_.b;
        if (fits(up ? now_.head : now_.boot)) return up ? now_.head : now_.boot;
        return up ? last_up_ : last_down_;
    }
    Shared now_;
    std::string last_up_, last_down_;
    bool seen_ = false;
};

// An extra player's own worn pieces ("" none).
struct Own {
    std::string head, boots;
    bool operator==(const Own&) const = default;
};

// The puppet's gear (an array of optional names, CoopPuppet::Gear) dressed in her own pieces.
template <typename Gear>
void Dress(Gear& gear, const Own& own) {
    gear[kGearHead] = own.head;
    gear[kGearBoots] = own.boots;
}

// ---- The probe (pure) ---------------------------------------------------------------------------------------------
// What a watch looks at each frame (nullopt: not read).
struct Look {
    std::optional<std::string> p1_anim;                                    // player 1's Link's AS command
    std::array<std::optional<std::string>, CoopLocalInput::kMostExtra> anim;   // each extra player's Player's
    std::optional<Shared> shared;
};
inline bool IsChangeCommand(std::string_view anim) {
    return anim.find("Mask") != std::string_view::npos || anim.find("Boots") != std::string_view::npos;
}

class Probe {
public:
    bool Watching() const { return seat_ >= 0; }
    // A press (seat 0: player 1). `mine`: her own state changed by it (own mode, words for the line), `blocked`: the
    // game bit was taken out of her Player's read.
    void Press(int seat, bool up, bool adult, bool blocked, const std::string& mine, const Look& now) {
        if (seat_ >= 0) {
            more_++;
            return;
        }
        seat_ = seat, up_ = up, adult_ = adult, blocked_ = blocked, mine_ = mine, frames_ = 0, more_ = 0, gap_ = 0;
        start_ = now;
        p1_hit_.reset(), seat_hit_.reset(), p1_at_ = seat_at_ = 0;
        changes_.clear();
    }
    // Each frame while Watching: the line at the end (or nullopt).
    std::optional<std::string> Step(const Look& now) {
        if (seat_ < 0) return std::nullopt;
        frames_++;
        if (!p1_hit_ && now.p1_anim && IsChangeCommand(*now.p1_anim)) p1_hit_ = *now.p1_anim, p1_at_ = frames_;
        if (seat_ >= 1) {
            const auto& a = now.anim[static_cast<std::size_t>(seat_ - 1)];
            if (!seat_hit_ && a && IsChangeCommand(*a)) seat_hit_ = *a, seat_at_ = frames_;
        }
        if (now.shared && start_.shared) Changes(*start_.shared, *now.shared);
        if (now.shared && !start_.shared) start_.shared = now.shared;
        if (frames_ < kProbeFrames) return std::nullopt;
        std::string line = Line();
        seat_ = -1;
        return line;
    }
    void Cancel() { seat_ = -1; }
    // A frame of a gap (a load: player 1's Player unread) inside a watch: not counted, said in the line.
    void Gap() {
        if (seat_ >= 0) gap_++;
    }

private:
    void Changes(const Shared& from, const Shared& to) {
        const auto one = [&](const char* name, const std::string& a, const std::string& b) {
            if (a == b) return;
            for (const Change& c : changes_)
                if (c.name == name) return;   // (the first change only)
            changes_.push_back({name, a, b, frames_});
        };
        one("EquipHeadArmor", from.head, to.head);
        one("EquipBoot", from.boot, to.boot);
        one("String64 0xa1f7ee2b", from.a, to.a);
        one("String64 0x2342b619", from.b, to.b);
    }
    std::string Line() const {
        const std::string who = "player " + std::to_string(seat_ + 1);
        std::string s = "hotkey probe: " + who + "'s d-pad " + (up_ ? "up" : "down") + " (" + (adult_ ? "adult" : "kid") +
                        (seat_ == 0 ? ", the game's own: reference" : blocked_ ? ", kept from her Player's read" : ", NOT blocked") +
                        (mine_.empty() ? "" : "; " + mine_) + "): player 1's Link ";
        s += p1_hit_ ? "'" + *p1_hit_ + "' at +" + std::to_string(p1_at_) : std::string("no mask / boots command");
        if (start_.p1_anim) s += " (was '" + *start_.p1_anim + "')";
        if (seat_ >= 1) {
            s += "; " + who + "'s Player ";
            s += seat_hit_ ? "'" + *seat_hit_ + "' at +" + std::to_string(seat_at_) : std::string("no mask / boots command");
            const auto& a = start_.anim[static_cast<std::size_t>(seat_ - 1)];
            if (a) s += " (was '" + *a + "')";
        }
        s += "; flags: ";
        if (!start_.shared) s += "unread";
        else if (changes_.empty())
            s += "no change (EquipHeadArmor '" + start_.shared->head + "', EquipBoot '" + start_.shared->boot +
                 "', String64s '" + start_.shared->a + "', '" + start_.shared->b + "')";
        else
            for (std::size_t i = 0; i < changes_.size(); ++i)
                s += (i ? ", " : "") + changes_[i].name + " '" + changes_[i].from + "' -> '" + changes_[i].to + "' at +" +
                     std::to_string(changes_[i].at);
        if (more_ > 0) s += "; " + std::to_string(more_) + " more press(es) in the watch";
        if (gap_ > 0) s += "; a load inside the watch (" + std::to_string(gap_) + " frames without player 1's Player, not counted)";
        s += " => " + Verdict();
        return s;
    }
    std::string Verdict() const {
        const bool flag = !changes_.empty();
        if (seat_ == 0) return p1_hit_ || flag ? "the game's own d-pad works on player 1 (reference)" : "nothing seen for player 1";
        if (p1_hit_ && !seat_hit_) return "the game acted on PLAYER 1's Link (B091 as feared)";
        if (p1_hit_ && seat_hit_) return "the game acted on BOTH Players";
        if (seat_hit_) return std::string("the game acted on her own Player") + (flag ? " and the shared flag" : "");
        if (flag) return "the shared flag changed (both characters follow it), no change command seen";
        return blocked_ ? "nothing reached the game (blocked, as wanted)" : "nothing seen";
    }
    struct Change {
        std::string name, from, to;
        std::uint32_t at = 0;
    };
    int seat_ = -1, more_ = 0;
    std::uint32_t gap_ = 0;
    bool up_ = false, adult_ = false, blocked_ = false;
    std::string mine_;
    std::uint32_t frames_ = 0, p1_at_ = 0, seat_at_ = 0;
    Look start_;
    std::optional<std::string> p1_hit_, seat_hit_;
    std::vector<Change> changes_;
};

// ---- The live state (the frame thread) -----------------------------------------------------------------------------
class Live {
public:
    explicit Live(Switches sw = {}) : sw_(sw) {}
    const Switches& Switch() const { return sw_; }

    struct SeatIn {
        bool listed = false;    // its seat is asked for (CoopLocalGame::Seats() lists it; a live Player counts as listed)
        bool in_play = false;   // its Player is live (not 0: not being made again)
        bool pad = false;       // its pad was read this frame
        std::uint64_t buttons = 0;
    };
    struct In {
        bool local = false;    // an extra player is asked for (CoopLocalGame::HasSeats)
        bool game = true;      // player 1's Player is readable this frame (false: a load, the title; only `listed` read)
        bool split = false;    // the picture is split now (CoopLocalGame::Game::SplitNow)
        bool merge = false;    // a menu or a frozen world: pads merged into player 1's
        bool adult = false;
        int qs_owner = -1;     // the quick swap's opener (-1 none)
        int oc_owner = -1;     // the seat whose Ocarina is up (coop_local_ocarina_p2.h; -1 none)
        std::uint64_t p1 = 0;  // player 1's Npad word (hos_coop_pad's, before the module's changes)
        bool p1_pad = false;
        std::array<SeatIn, CoopLocalInput::kMostExtra> seat{};
        std::optional<Shared> shared;   // the flags, when read this frame
        Look look;                      // (the probe) when NeedsLook said so
    };
    struct Out {
        std::vector<std::string> notes;
        std::array<std::uint32_t, kSeats> strip{};   // game bits kept from each seat's Player read
    };

    // The game bits of up and down (the switches', else learned; 0: not known).
    void SetGameBits(std::uint32_t up, std::uint32_t down) { up_bit_ = up, down_bit_ = down; }
    std::uint32_t UpBit() const { return up_bit_; }
    std::uint32_t DownBit() const { return down_bit_; }

    // Whether the frame thread should read the probe's looks this frame (a press now, or a watch open).
    bool NeedsLook(const In& in) const {
        if (sw_.mode == Mode::off || !sw_.lines) return false;
        if (probe_.Watching()) return true;
        if (in.p1_pad && (in.p1 & ~was_[0] & kHotkeys) != 0) return true;
        for (int k = 1; k < kSeats; ++k) {
            const SeatIn& s = in.seat[I(k - 1)];
            if (s.pad && (s.buttons & ~was_[I(k)] & kHotkeys) != 0) return true;
        }
        return false;
    }

    Out Step(const In& in) {
        Out o;
        if (sw_.mode == Mode::off || !in.local) {
            if (active_ && Any()) o.notes.push_back("hotkeys: no extra player asked for: each seat's own pieces forgotten");
            Reset();
            return o;
        }
        active_ = true;
        // a seat no longer asked for: her own pieces go (never for actor 0 or a gap: review round 2, B1)
        for (int k = 1; k < kSeats; ++k) {
            const SeatIn& s = in.seat[I(k - 1)];
            listed_[I(k)] = s.listed || s.in_play;
            if (!listed_[I(k)] && own_[I(k)] != Own{}) {
                o.notes.push_back("hotkeys: player " + std::to_string(k + 1) + " left: her own pieces forgotten");
                own_[I(k)] = Own{};
            }
        }
        if (!in.game) {
            // a gap (a load, a door, the title): nothing read; her pieces, the slot memo, the age and the presses are
            // kept, the strip is lifted (o.strip all 0, no line), a watch waits
            probe_.Gap();
            return o;
        }
        if (in.shared) slots_.See(*in.shared);
        // age: a mask is a kid's only, boots an adult's only
        if (adult_seen_ && *adult_seen_ != in.adult)
            for (int k = 1; k < kSeats; ++k) {
                Own& own = own_[I(k)];
                std::string& gone = in.adult ? own.head : own.boots;
                if (!gone.empty()) {
                    o.notes.push_back("hotkeys: player " + std::to_string(k + 1) + " is " + (in.adult ? "grown up" : "a kid") +
                                      " now: her '" + gone + "' comes off");
                    gone.clear();
                }
            }
        adult_seen_ = in.adult;
        const bool own_mode = sw_.mode == Mode::own;
        // presses: player 1's (the probe and the reference only) and each extra player's
        std::array<std::uint64_t, kSeats> now{};
        now[0] = in.p1_pad ? in.p1 & kHotkeys : was_[0];
        for (int k = 1; k < kSeats; ++k) {
            const SeatIn& s = in.seat[I(k - 1)];
            // (not asked for: nothing held; her Player being made again: her buttons as they were, so a press held
            // over it is not a new one)
            now[I(k)] = !listed_[I(k)] ? 0 : s.in_play && s.pad ? s.buttons & kHotkeys : was_[I(k)];
        }
        for (int k = 0; k < kSeats; ++k) {
            const std::uint64_t rise = now[I(k)] & ~was_[I(k)];
            for (const bool up : {true, false}) {
                if ((rise & (up ? kUp : kDown)) == 0) continue;
                std::string mine;
                if (k >= 1 && own_mode) mine = Act(k, up, in, o);
                if (sw_.lines && probe_lines_ < kProbeLines)
                    probe_.Press(k, up, in.adult, k >= 1 && own_mode && Blocks(k, in) && (up ? up_bit_ : down_bit_) != 0, mine,
                                 in.look);   // (blocked only when the strip runs: own mode, review round 2 B2)
            }
        }
        was_ = now;
        if (probe_.Watching()) {
            if (auto line = probe_.Step(in.look)) {
                probe_lines_++;
                o.notes.push_back(std::move(*line));
            }
        }
        // the strip: her d-pad up / down out of her Player's read
        for (int k = 1; k < kSeats; ++k) {
            const bool blocks = own_mode && Blocks(k, in);
            o.strip[I(k)] = blocks ? (up_bit_ | down_bit_) : 0;
            const bool unknown = blocks && (up_bit_ == 0 || down_bit_ == 0);
            // (lines only while her Player is live: her Player made again at a door lifts the strip for a few frames
            // without a line, so a zone change costs no log lines; a seat that left says it again when back)
            const bool live = in.seat[I(k - 1)].in_play;
            if (!listed_[I(k)]) strip_said_[I(k)] = 0, unknown_said_[I(k)] = false;
            if (live && unknown != unknown_said_[I(k)]) {
                unknown_said_[I(k)] = unknown;
                if (unknown)
                    o.notes.push_back("hotkeys: player " + std::to_string(k + 1) + "'s d-pad " +
                                      (up_bit_ == 0 && down_bit_ == 0 ? "up and down are" : up_bit_ == 0 ? "up is" : "down is") +
                                      " NOT kept from her Player yet: the game's own bit is not read yet (either player "
                                      "presses it about 4 times in split play; or LICHII_COOP_LOCAL_HOTKEY_GAME_UP / _DOWN=0x<hex>)");
            }
            if (live && o.strip[I(k)] != strip_said_[I(k)]) {
                strip_said_[I(k)] = o.strip[I(k)];
                o.notes.push_back("hotkeys: player " + std::to_string(k + 1) + "'s Player reads her pad without the game's bits " +
                                  Hex(o.strip[I(k)]) + (o.strip[I(k)] == 0 ? " (nothing taken out)" : " (her d-pad up / down are hers alone)"));
            }
        }
        return o;
    }

    Own Of(int player) const { return player >= 1 && player < kSeats ? own_[I(player)] : Own{}; }
    // Whether this player's own pieces are what her puppet wears now (own mode with the puppet switch, her seat asked
    // for; also while her Player is being made and over a gap, so her puppet never takes the shared flag's pieces then).
    bool Dresses(int player) const {
        return active_ && sw_.mode == Mode::own && sw_.puppet && player >= 1 && player < kSeats && listed_[I(player)];
    }
    const SlotMemo& Slots() const { return slots_; }
    bool Watching() const { return probe_.Watching(); }

    static std::string Hex(std::uint64_t v) {
        static const char* d = "0123456789abcdef";
        std::string s;
        do s.insert(s.begin(), d[v & 15]), v >>= 4;
        while (v != 0);
        return "0x" + s;
    }

private:
    static std::size_t I(int i) { return static_cast<std::size_t>(i); }
    bool Blocks(int k, const In& in) const {
        return sw_.block && in.seat[I(k - 1)].in_play;
    }
    // Her press, own mode: her own piece on or off. The words for the probe's line.
    std::string Act(int k, bool up, const In& in, Out& o) {
        const std::string who = "player " + std::to_string(k + 1);
        const char* dir = up ? "up" : "down";
        if (!in.split || in.merge || in.qs_owner >= 0 || in.oc_owner == k) {
            return std::string("her own piece not changed (") +
                   (in.oc_owner == k ? "her Ocarina is up" : in.qs_owner >= 0 ? "a quick swap is open" : in.merge ? "a menu" : "not split") + ")";
        }
        if (up == in.adult) {
            if (nothing_said_ < kNothingLines) {
                nothing_said_++;
                o.notes.push_back("hotkeys: " + who + "'s d-pad " + dir + ": " + (up ? "masks are a kid's" : "boots are an adult's") +
                                  ": nothing");
            }
            return up ? "masks are a kid's" : "boots are an adult's";
        }
        std::string& worn = up ? own_[I(k)].head : own_[I(k)].boots;
        if (!worn.empty()) {
            const std::string off = worn;
            worn.clear();
            o.notes.push_back("hotkeys: " + who + "'s d-pad " + dir + ": she takes off '" + off + "' (her own; player 1's " +
                              "Link keeps what the save's flag names)");
            return "she takes off '" + off + "'";
        }
        const std::string piece = up ? slots_.Up() : slots_.Down();
        if (piece.empty()) {
            if (nothing_said_ < kNothingLines) {
                nothing_said_++;
                o.notes.push_back("hotkeys: " + who + "'s d-pad " + dir + ": no " + (up ? "mask" : "boots") +
                                  " known for the " + dir + " slot yet (nothing worn, nothing in the save's two String64s)");
            }
            return std::string("no ") + (up ? "mask" : "boots") + " known";
        }
        worn = piece;
        o.notes.push_back("hotkeys: " + who + "'s d-pad " + dir + ": she puts on '" + piece + "' (her own; player 1's Link " +
                          "is not changed)");
        return "she puts on '" + piece + "'";
    }
    bool Any() const {
        for (const Own& o : own_)
            if (o != Own{}) return true;
        return false;
    }
    void Reset() {
        active_ = false;
        own_ = {}, was_ = {}, strip_said_ = {}, unknown_said_ = {}, listed_ = {};
        slots_.Forget();
        probe_.Cancel();
        adult_seen_.reset();
    }

    Switches sw_;
    bool active_ = false;
    std::array<Own, kSeats> own_{};
    std::array<std::uint64_t, kSeats> was_{};
    std::array<std::uint32_t, kSeats> strip_said_{};
    std::array<bool, kSeats> unknown_said_{};
    std::array<bool, kSeats> listed_{};
    std::uint32_t up_bit_ = 0, down_bit_ = 0;
    std::optional<bool> adult_seen_;
    SlotMemo slots_;
    Probe probe_;
    int probe_lines_ = 0, nothing_said_ = 0;
};

// The game bit of one hotkey: the switch's, else the learner's (only inside the cross), else 0.
inline std::uint32_t GameBit(const std::optional<CoopUnequipPad::GameBits>& set, int learned_bit) {
    if (set) return set->mask;
    if (learned_bit < 0 || learned_bit > 31) return 0;
    const std::uint32_t b = 1u << learned_bit;
    return (b & kCross) != 0 ? b : 0;
}

// ---- Shared between threads ------------------------------------------------------------------------------------------
// Her own pieces for the present thread (CoopLocalSaria::AddTargets).
class Board {
public:
    void Set(const std::array<std::optional<Own>, kSeats>& dress) {
        std::lock_guard lock(m_);
        dress_ = dress;
    }
    std::optional<Own> Get(int player) const {
        if (player < 1 || player >= kSeats) return std::nullopt;
        std::lock_guard lock(m_);
        return dress_[static_cast<std::size_t>(player)];
    }

private:
    mutable std::mutex m_;
    std::array<std::optional<Own>, kSeats> dress_{};
};
inline Board& TheBoard() {
    static Board b;
    return b;
}
// The strip (the same class as the sword / shield take-off's, its own instance: disjoint bits, each puts back only
// what it took).
inline CoopUnequipPad::Strip& TheStrip() {
    static CoopUnequipPad::Strip s;
    return s;
}

// coop_local_game.cpp, Game::PadCtl, after the router chose: a Link site's read. Cheap when nothing is kept.
template <typename Players, typename R, typename W>
void OnLinkSite(int site, std::uint64_t component, std::uint64_t chosen, std::uint64_t first, const Players& players,
                R&& read, W&& write) {
    CoopUnequipPad::Strip& strip = TheStrip();
    if ((site != 0 && site != 1) || component == 0 || strip.Idle()) return;
    std::uint64_t actor = 0;
    if (!read(component + CoopUnequipPad::kComponentActor, &actor, sizeof(actor))) return;
    const int seat = players.Of(actor);
    if (seat == 0) return;
    strip.OnLinkRead(site, seat, chosen, first, read, write);
}

// CoopLocalSaria::AddTargets: her puppet's gear in her own pieces (when the board says so).
template <typename Gear>
void DressSeat(int player, Gear& gear) {
    if (const std::optional<Own> own = TheBoard().Get(player)) Dress(gear, *own);
}

}  // namespace CoopLocalHotkeyP2
