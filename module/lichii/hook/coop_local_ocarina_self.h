// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: a local Saria plays HER OWN Ocarina in her own half (ledger B082 and B047). Credit: ChaoticSPARTAN1.
//
// What went wrong before (round saa6, adult-oc-1-raise .. adult-oc-4-notes-b): player 2's d-pad left reached the game's
// "UI" read (patch 0024's site 2 hands her controller to it while player 1 presses nothing, coop_local_pad.h). The
// game has ONE Ocarina (OcarinaMgr, UIOcarinaScreen, the Player node ExexutePlayerPlayOcarina) and runs it as an event
// on its FIRST Player. So player 1's Link played it, the event made the picture whole, player 1's pad waited
// (coop_local_ocarina_p2.h), and no staff or note was ever drawn for her. rc2-auto-3 (Saria posed from Link) and
// rc2-auto-9 (the split kept) soften that; Link still plays and player 1 still waits.
//
// What this file does, only in local co-op, only while the views are split, only for a seat that plays Saria:
//   1. Her d-pad left never reaches the game's menu reads, and never her own Player (PadCtl: its pad read; NodeMask:
//      its two input nodes, which the module fills from her controller, coop_local_game.cpp NodeWrap): the game's
//      Ocarina does not open for it. No event, no whole picture, player 1 untouched.
//   2. Her d-pad left opens a session of her own (Live::Step) when she stands still and the save has an Ocarina. Her B
//      ends it; so does a hit, an event, player 1's own Ocarina, or her leaving.
//   3. While it is open her Link reads the manager's idle controller and its input nodes get zeros (it stands still,
//      as a Link whose pad is gone), and the module's own readers of her pad do not see L and R (the quick swap). Her
//      plus and minus still reach the menus (the pause, the map). Under a pause, a menu or a cutscene (the picture
//      whole) nothing of her pad is kept back: the menus are hers as before, and her Ocarina waits, silent.
//   4. Her Player (the hidden second Link) is asked to play the game's own free-play command with the game's own play
//      call (Hands, CoopPuppet::addr::kPlayAs). The pose copy then shows Saria raising and holding her Ocarina, and
//      CoopOcarina::HandBind puts her worn Ocarina in her hand, as for a network player who plays.
//      GUESS, not seen in a run: that her Player keeps the command while it stands. The log decides it (`her Player
//      plays '...'` / `the game put '...' back`); after kTries the session goes on with notes and staff only.
//   5. Her pad's five note buttons start the game's own note sounds with the game's own call (Hands; read from
//      OcarinaMgr's update, main+0x3294df0: the name table at +0x40, the start at main+0xa44760, the handle's stop at
//      main+0x3a48de0). Not run yet: the first notes are logged with what the game returned.
//   6. The notes she played are kept for the staff drawn in her half (coop_local_ocarina_staff.h).
//   7. (fix round 2, review B2) Songs: the world only answers the game's own Ocarina. While hers is out, her d-pad
//      left AGAIN hands over to it: the module presses d-pad left on controller 0 for a moment (OnFirstPad, called
//      by coop_local_ocarina_p2.h's OnPad on the game's input thread), as when player 1 presses his own, and shows her
//      press to the module's readers, so coop_local_ocarina_p2.h names her the owner: Link plays it, her pad plays it, her B puts it away (with rc2-auto-3 Saria is posed from him, with
//      rc2-auto-9 the views stay split). Her own Ocarina ends when the game's is seen; if the game opens none
//      (kHandFrames), hers stays out. Never while a quick swap is up. LICHII_COOP_LOCAL_OCARINA_SELF_SONG=0: off.
//   8. (fix round 2, review B1) A seat whose own quick-swap carousel is armed, open or closing is not covered at
//      all: no session, nothing kept from any reader, PadCtl and NodeMask change nothing. Her d-pad left there moves
//      her carousel. Nothing opens either while she holds L or R (the carousel's buttons).
// Which note a button plays: the game's own note part (layout PaOcarinaSingleNote_00) puts X highest, then Y, A, R
// and L lowest, two staff steps between all but Y and A (one). The five notes of Ocarina of Time are D, F, A, B and
// the high D, so L = D, R = F, A = A, Y = B, X = high D. (coop_ocarina_sound.cpp reads the prompt's order instead:
// Y = A, X = B, A = high D. LICHII_COOP_LOCAL_OCARINA_SELF_NOTES=prompt takes that reading.)
//
// Not done here: songs on her OWN Ocarina. A melody she plays there has no effect in the world (no warp, sun, storm
// or door): that is the game's OcarinaMgr, which only the game's Ocarina drives (point 7 is the way to it).
//
// Switches (read once):
//   LICHII_COOP_LOCAL_OCARINA_SELF=0|off    all of this off: rc2-auto-3 and rc2-auto-9 act as before
//   LICHII_COOP_LOCAL_OCARINA_SELF_POSE=0   her Player is never asked to play (notes and staff only)
//   LICHII_COOP_LOCAL_OCARINA_SELF_HOLD=0   her Link keeps reading her own pad while her Ocarina is out
//   LICHII_COOP_LOCAL_OCARINA_SELF_SOUND=0  no note sounds
//   LICHII_COOP_LOCAL_OCARINA_SELF_STAFF=0  no staff, notes or prompt drawn
//   LICHII_COOP_LOCAL_OCARINA_SELF_DPAD=left|up|right|down   the d-pad direction that opens it (left)
//   LICHII_COOP_LOCAL_OCARINA_SELF_NOTES=prompt             L R Y X A from low to high
//   LICHII_COOP_LOCAL_OCARINA_SELF_COMMAND=<AS command>     what her Player is asked to play (DemoOcarina)
//   LICHII_COOP_LOCAL_OCARINA_SELF_FROM=<prefix>|any        the commands she may take it out from (Wait)
//   LICHII_COOP_LOCAL_OCARINA_SELF_SONG=0   her second press does not hand over to the game's Ocarina (notes only)
//   LICHII_COOP_LOCAL_OCARINA_SELF_PRESS=strip   (review S1, opt-in, unseen in a game) her PRESS alone, with no
//                                           Ocarina out, takes only the cross (the controller's bits 16 to 19,
//                                           as coop_local_fairy_aim.h and rc2hud-26 read them) out of her Player's
//                                           reads for kFreshMs, not her whole pad: a raised shield stays up. The
//                                           default (idle) hands her Link the idle controller for that time.
//   LICHII_COOP_LOCAL_OCARINA_SELF_CTL=<file>   test only: a file with `off` / `on` (and `strip` / `idle`), looked at
//                                           twice a second, turns all of this off and on in a running game
//                                           (coop_local_ocarina_self_game.h), so one launch can test both ways.
//
// Threads: Step on the frame thread (coop_local_ocarina_self_game.h Frame). OnModuleRead, OnFirstPad, PadCtl and
// NodeMask on any thread (atomics only). TakeJob and Say on the calc thread, StaffNow on the draw thread (one small lock).
// Standard C++ only, so the tests build it (tests/lichii/local_ocarina_self_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_input.h"
#include "coop_local_minigame.h"
#include "coop_local_tandem.h"

namespace CoopLocalOcarinaSelf {

inline constexpr int kMost = CoopLocalInput::kMostExtra;   // the extra seats: 1 to 3 (players 2 to 4)
// Switch NpadButton bits (hos_coop_pad's word, the pads' own reads).
inline constexpr std::uint64_t kA = 1ull << 0, kB = 1ull << 1, kX = 1ull << 2, kY = 1ull << 3, kL = 1ull << 6, kR = 1ull << 7;
inline constexpr std::uint64_t kPlus = 1ull << 10, kMinus = 1ull << 11;
inline constexpr std::uint64_t kLeft = 1ull << 12, kUp = 1ull << 13, kRight = 1ull << 14, kDown = 1ull << 15;
inline constexpr std::uint64_t kNoteButtons = kA | kX | kY | kL | kR;
inline constexpr std::uint64_t kQuickSwapButtons = kL | kR;   // (coop_local_quickswap.h kOpenButtons)

inline constexpr std::uint32_t kAskFrames = 30;    // frames her Player has to take the command before it is asked again
inline constexpr std::uint32_t kLostFrames = 6;    // frames without an Ocarina command before it counts as lost
inline constexpr std::uint32_t kReadyFrames = 12;  // frames after the command (or the open, without pose) before notes play
inline constexpr std::uint32_t kCloseMin = 4;      // frames a put-away lasts at least
inline constexpr std::uint32_t kCloseFrames = 24;  // and at most: her pad is hers again then, whatever her Player plays
inline constexpr int kTries = 3;                   // asks per session
inline constexpr std::int64_t kFreshMs = 150;      // her d-pad press keeps the reads away this long
inline constexpr int kStaffNotes = 8;              // notes on the staff (the next one starts it again)
inline constexpr int kSeatLines = 80;              // log lines of one seat's one session (review S6: not of the run)
inline constexpr int kMostLines = 6000;            // and of a run (a flood guard only)
inline constexpr int kRefusals = 6;                // "opened nothing" lines in a row (a new session, or a minute, starts the count again)
inline constexpr std::uint32_t kRefusalFrames = 1800;
inline constexpr std::size_t kMostJobs = 32;       // waiting note starts; a stop or a play call is never dropped (review S2)
inline constexpr std::size_t kMostJobsEver = 256;  // (no calc thread at all: nothing grows without end)
inline constexpr std::uint32_t kSteadyFrames = 90; // her Player kept the command this long: the asks count from 0 again (review S7)
inline constexpr std::uint32_t kHandMinFrames = 8; // her second press counts from this many frames after the first (a bounce)
inline constexpr std::uint32_t kHandFrames = 45;   // frames the game has to open its Ocarina (coop_local_ocarina_p2.h kOwnWindow)
inline constexpr std::int64_t kHandHoldMs = 200;   // her handed-over press is held on controller 0 this long at most

inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ---- Switches ------------------------------------------------------------------------------------------------------

struct Switches {
    bool on = true;
    bool pose = true;
    bool hold = true;
    bool sound = true;
    bool staff = true;
    bool song = true;            // her second press hands over to the game's Ocarina
    bool strip = true;           // (RC3.0.2) her press alone takes only the cross out of her Player's reads (no 150 ms freeze; _PRESS=idle for old)
    bool prompt_notes = false;
    std::uint64_t open = kLeft;
    std::string command = "DemoOcarina";
    std::string from = "Wait";

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0);
        };
        Switches s;
        s.on = !off("LICHII_COOP_LOCAL_OCARINA_SELF");
        s.pose = !off("LICHII_COOP_LOCAL_OCARINA_SELF_POSE");
        s.hold = !off("LICHII_COOP_LOCAL_OCARINA_SELF_HOLD");
        s.sound = !off("LICHII_COOP_LOCAL_OCARINA_SELF_SOUND");
        s.staff = !off("LICHII_COOP_LOCAL_OCARINA_SELF_STAFF");
        s.song = !off("LICHII_COOP_LOCAL_OCARINA_SELF_SONG");
        if (const char* v = get("LICHII_COOP_LOCAL_OCARINA_SELF_PRESS")) s.strip = std::strcmp(v, "idle") != 0;
        if (const char* v = get("LICHII_COOP_LOCAL_OCARINA_SELF_NOTES")) s.prompt_notes = std::strcmp(v, "prompt") == 0;
        if (const char* v = get("LICHII_COOP_LOCAL_OCARINA_SELF_DPAD")) {
            if (std::strcmp(v, "up") == 0) s.open = kUp;
            else if (std::strcmp(v, "right") == 0) s.open = kRight;
            else if (std::strcmp(v, "down") == 0) s.open = kDown;
        }
        // (an AS command or prefix: letters, digits and '_' only, so a typing slip never reaches the game)
        const auto name = [&](const char* n, std::string& into) {
            const char* v = get(n);
            if (v == nullptr || *v == 0 || std::strlen(v) > 30) return;
            for (const char* c = v; *c != 0; c++)
                if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_')) return;
            into = v;
        };
        name("LICHII_COOP_LOCAL_OCARINA_SELF_COMMAND", s.command);
        name("LICHII_COOP_LOCAL_OCARINA_SELF_FROM", s.from);
        return s;
    }
};

inline const char* DpadName(std::uint64_t bit) {
    return bit == kUp ? "up" : bit == kRight ? "right" : bit == kDown ? "down" : "left";
}

// The test switch's file (LICHII_COOP_LOCAL_OCARINA_SELF_CTL): words apart by spaces or line ends; the last of each
// kind wins. `off` / `0` and `on` / `1`: all of this off or on; `strip` and `idle`: what her press alone keeps from
// her Player. Anything else is left out.
struct Ctl {
    std::optional<bool> on;
    std::optional<bool> strip;
    bool operator==(const Ctl&) const = default;
};
inline Ctl CtlFrom(std::string_view text) {
    Ctl c;
    std::size_t at = 0;
    while (at < text.size()) {
        while (at < text.size() && (text[at] == ' ' || text[at] == '\n' || text[at] == '\r' || text[at] == '\t')) at++;
        std::size_t end = at;
        while (end < text.size() && text[end] != ' ' && text[end] != '\n' && text[end] != '\r' && text[end] != '\t') end++;
        const std::string_view w = text.substr(at, end - at);
        if (w == "off" || w == "0") c.on = false;
        else if (w == "on" || w == "1") c.on = true;
        else if (w == "strip") c.strip = true;
        else if (w == "idle") c.strip = false;
        at = end;
    }
    return c;
}

// ---- The notes -----------------------------------------------------------------------------------------------------

// OcarinaMgr's own table (its constructor, main+0xe7c570; coop_ocarina_sound.cpp has the same): a note is its index
// plus one, and its sound's name is "Ocarina_" and the entry.
inline constexpr int kNoteCount = 19;
inline constexpr std::array<const char*, kNoteCount> kNoteNames{
    "LowB", "LowC", "LowCsharp", "D", "Dsharp", "E",  "F",     "Fsharp",     "G",     "Gsharp",
    "A",    "Asharp", "B",       "C", "Csharp", "HighD", "HighDsharp", "HighE", "HighF"};
inline constexpr std::uint8_t kNoteD = 4, kNoteF = 7, kNoteA = 11, kNoteB = 13, kNoteHighD = 16;
inline const char* NoteName(std::uint8_t note) {
    return note >= 1 && note <= kNoteCount ? kNoteNames[static_cast<std::size_t>(note - 1)] : "";
}
inline std::string AssetName(std::uint8_t note) {
    return note >= 1 && note <= kNoteCount ? std::string("Ocarina_") + NoteName(note) : std::string();
}
// The note one button plays (0: not a note button). `prompt`: the other reading (the prompt's order).
inline std::uint8_t NoteOf(std::uint64_t button, bool prompt = false) {
    if (button == kL) return kNoteD;
    if (button == kR) return kNoteF;
    if (button == kA) return prompt ? kNoteHighD : kNoteA;
    if (button == kY) return prompt ? kNoteA : kNoteB;
    if (button == kX) return prompt ? kNoteB : kNoteHighD;
    return 0;
}
// A note's height on the game's staff, in the game's layout units from the note part's own middle: 30 a staff step,
// D -150 and the high D +60 as PaOcarinaSingleNote_00 has them (N_L_00 .. N_X_00).
inline int StaffHeight(std::uint8_t note) {
    static constexpr std::array<int, kNoteCount> kSteps{-2, -1, -1, 0, 0, 1, 2, 2, 3, 3, 4, 4, 5, 6, 6, 7, 7, 8, 9};
    return note >= 1 && note <= kNoteCount ? -150 + 30 * kSteps[static_cast<std::size_t>(note - 1)] : 0;
}

// Her note buttons into notes: the newest press wins (of two in one frame the higher note); letting it go goes back
// to another one still held, or to silence.
class NoteKeys {
public:
    struct Now {
        std::uint8_t note = 0;        // 0: silence
        std::uint64_t button = 0;
    };
    // Each frame. A value when the sounding note changes.
    std::optional<Now> Update(std::uint64_t buttons, bool prompt) {
        const std::uint64_t held = buttons & kNoteButtons;
        const std::uint64_t pressed = held & ~held_;
        held_ = held;
        const auto highest = [&](std::uint64_t of) {
            Now best;
            for (const std::uint64_t bit : {kL, kR, kA, kY, kX})
                if ((of & bit) != 0 && NoteOf(bit, prompt) > best.note) best = {NoteOf(bit, prompt), bit};
            return best;
        };
        if (pressed != 0) {
            now_ = highest(pressed);
            return now_;
        }
        if (now_.note != 0 && (held & now_.button) == 0) {
            now_ = highest(held);
            return now_;
        }
        return std::nullopt;
    }
    void Reset() { held_ = 0, now_ = {}; }
    // (held buttons count as pressed again only after they were let go)
    void Hold(std::uint64_t buttons) { held_ = buttons & kNoteButtons, now_ = {}; }
    std::uint8_t Sounding() const { return now_.note; }

private:
    std::uint64_t held_ = 0;
    Now now_;
};

// ---- What the other threads get -------------------------------------------------------------------------------------

// The staff of one seat, for the draw thread.
struct StaffNote {
    std::uint8_t note = 0;
    std::uint64_t button = 0;
};
struct Staff {
    bool open = false;
    bool ready = false;      // notes play now (the prompt shows)
    bool song = false;       // her open button again hands over to the game's Ocarina (its key is in the prompt)
    std::uint64_t open_key = kLeft;   // that button
    int count = 0;
    std::array<StaffNote, kStaffNotes> notes{};
    std::uint32_t played = 0;   // notes since it opened
};

// One game call for the calc thread (Hands).
struct Job {
    enum class Kind : std::uint8_t { play, note_on, note_off };
    Kind kind = Kind::play;
    int seat = 0;               // 1 to 3
    std::uint64_t actor = 0;    // play: her Player
    std::string name;           // play: the AS command
    std::uint8_t note = 0;      // note_on
    bool restore = false;       // play: her stand back (no name cell left: the game's plain `Wait`)
    std::uint32_t session = 0;  // the seat's session (the log's counts start again with each)
};

enum class Phase : std::uint8_t { idle, asked, playing, bare, closing };
inline const char* PhaseText(Phase p) {
    switch (p) {
    case Phase::asked: return "asked";
    case Phase::playing: return "playing";
    case Phase::bare: return "notes only";
    case Phase::closing: return "closing";
    default: return "idle";
    }
}

inline bool IsOcarina(std::optional<std::string_view> anim) {
    return anim && anim->find("Ocarina") != std::string_view::npos;
}

struct SeatIn {
    bool saria = false;                     // the seat plays Saria and its Player is live
    std::uint64_t actor = 0;                // her Player
    std::optional<std::string_view> anim;   // her Player's AS command (none: not read this frame)
    bool has_ocarina = false;               // the save has an Ocarina equipped (read while her open button is down)
    bool pad = false;                       // her pad was read
    std::uint64_t buttons = 0;              // her pad's own word (before the masks)
    bool carousel = false;                  // HER OWN quick-swap carousel is armed, open or closing (review B1)
};
struct In {
    bool local = false;          // local co-op in a game with an extra player in play
    bool split = false;          // the views are split now
    bool event = false;          // the game's event flag (a cutscene, a talk, the game's own Ocarina)
    bool game_ocarina = false;   // player 1's Link plays an Ocarina command
    bool usable = true;          // the game's code is not another build's (CodeCheck)
    bool quick_swap = false;     // a quick-swap carousel of ANY player's is armed, open or closing
    std::optional<std::string_view> p1_anim;   // player 1's Link's AS command, for the log (none: not read)
    std::int64_t now_ms = 0;     // the clock (0: NowMs(); the tests give their own)
    std::array<SeatIn, kMost> seat{};
};
struct Out {
    std::vector<std::string> notes;   // for the log
};

using ReadFn = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;
using WriteFn = std::function<bool(std::uint64_t address, const void* in, std::size_t size)>;

// The controller's button words her Player's pad read takes (main+0x574b88 / +0x574b8c: +0x8, +0xc and +0x114, as
// coop_unequip_pad.h kWords), and the cross in them: bits 16 to 19 (coop_local_fairy_aim.h "the cross 16 to 19",
// rc2hud-26's listing of the read) [inferred, not seen in a game]. Only PRESS=strip uses them.
inline constexpr std::array<std::uint64_t, 3> kPadWords{0x8, 0xc, 0x114};
inline constexpr std::uint32_t kCrossBits = 0xfu << 16;
inline constexpr std::uint32_t kAllBits = 0xffffffffu;

class Live {
public:
    explicit Live(Switches sw = {}) : sw_(std::move(sw)) { strip_.store(sw_.strip, std::memory_order_relaxed); }
    const Switches& Switch() const { return sw_; }

    // ---- any thread ----

    // The test switch (LICHII_COOP_LOCAL_OCARINA_SELF_CTL): all of this off and on in a running game. Off: the next
    // step ends every Ocarina of hers (her Player gets its stand back) and nothing is kept from any reader.
    void SetRun(bool on) { run_.store(on, std::memory_order_relaxed); }
    bool Run() const { return run_.load(std::memory_order_relaxed); }
    // What her press alone keeps from her Player: only the cross (true, the default), or her whole pad (false, PRESS=idle).
    void SetStrip(bool strip) { strip_.store(strip, std::memory_order_relaxed); }
    bool Strip() const { return strip_.load(std::memory_order_relaxed); }

    // Every read of an extra player's pad by the module (CoopLocalGame::Game::ReadPad): her own word in, the word the
    // module's readers get out. While her seat is covered and the views are split her open button is left out
    // (coop_local_ocarina_p2.h never takes her press for the game's Ocarina), but not while she holds L or R; while
    // her Ocarina is out, L and R are left out too (the quick swap). While she hands it over (her second press) the readers DO see her open button, so
    // coop_local_ocarina_p2.h names her the owner of the game's Ocarina that follows. Never while the picture is
    // whole, in an event or under her own quick-swap carousel: every reader gets her whole pad then.
    std::uint64_t OnModuleRead(int player, std::uint64_t raw, std::int64_t now_ms = NowMs()) {
        if (player < 1 || player > kMost) return raw;
        const std::size_t i = I(player);
        raw_[i].store(raw, std::memory_order_relaxed);
        const std::uint32_t g = gate_[i].load(std::memory_order_relaxed);
        if ((g & kCover) == 0) return raw;
        // (review B1 / RC3.0.2: check quick swap BEFORE updating fresh_ so holding L/R + d-pad never triggers a 150 ms Link freeze)
        if ((g & kOut) == 0 && (raw & kQuickSwapButtons) != 0) return raw;
        if ((raw & sw_.open) != 0) fresh_[i].store(now_ms, std::memory_order_relaxed);
        std::uint64_t mask = sw_.open;
        if ((g & kOut) != 0) mask |= kQuickSwapButtons;
        std::uint64_t word = raw & ~mask;
        if ((g & kHand) != 0 && Handing(now_ms)) word |= sw_.open;
        return word;
    }
    std::uint64_t Raw(int player) const {
        return player >= 1 && player <= kMost ? raw_[I(player)].load(std::memory_order_relaxed) : 0;
    }

    // Controller 0's word as the game is about to get it (CoopLocalOcarinaP2::Live::OnPad, from Game::MenuMerge on the
    // game's input thread, after it kept player 1's own word). While a seat hands her Ocarina over, her open button is
    // held on it for kHandHoldMs at most: the game opens its own Ocarina for it as for player 1's own press. Nothing
    // else is ever put in.
    std::uint64_t OnFirstPad(std::uint64_t p1, std::int64_t now_ms = NowMs()) const {
        if (!Handing(now_ms)) return p1;
        hand_polls_.fetch_add(1, std::memory_order_relaxed);
        return p1 | sw_.open;
    }
    std::uint64_t HandPolls() const { return hand_polls_.load(std::memory_order_relaxed); }

    // The frame thread: each extra player's own controller of the game's manager, and the manager's idle one (0: none).
    void SetControllers(const std::array<std::uint64_t, kMost>& own, std::uint64_t idle) {
        for (int k = 1; k <= kMost; k++) own_[I(k)].store(own[I(k)], std::memory_order_relaxed);
        idle_.store(idle, std::memory_order_relaxed);
    }
    // Patch 0024's pad reads, after the router chose (hos_coop_local_ctl): `chosen` is what the read would take,
    // `first` what the game loaded (controller 0). While a covered seat's open button is fresh, or her Ocarina is out:
    // a menu read keeps controller 0, and her own Link's read takes the idle controller (it stands still).
    // PRESS=strip (with `read` and `write`): her press alone, with no Ocarina out, takes only the cross out of her
    // own controller's button words at her Link's button read (site 0) and puts the very bits back at its stick read
    // (site 1, the same thread), as coop_unequip_pad.h does for a sword's button.
    std::uint64_t PadCtl(int site, std::uint64_t chosen, std::uint64_t first, std::int64_t now_ms = NowMs(),
                         const ReadFn& read = {}, const WriteFn& write = {}) const {
        if (chosen == 0 || chosen == first) return chosen;
        const bool hold_any = CoopLocalTandem::The().HoldIdle(1) || CoopLocalMinigame::The().HoldIdle(1);
        if (!any_.load(std::memory_order_relaxed) && !taken_any_.load(std::memory_order_relaxed) && !hold_any) return chosen;
        // At Site 1 (LinkSticks), if QsNoPause redirected `chosen` to idle right after a Site 0 TakeCross, restore any
        // pending stripped cross bits on the seat's own controller so they never leak to a later frame.
        if (site == 1 && taken_any_.load(std::memory_order_relaxed)) {
            const std::uint64_t idle = idle_.load(std::memory_order_relaxed);
            if (chosen == idle && idle != 0) {
                for (int k = 1; k <= kMost; k++) {
                    const std::uint64_t own = own_[I(k)].load(std::memory_order_relaxed);
                    if (own != 0 && own != first) PutCross(I(k), own, read, write);
                }
            }
        }
        for (int k = 1; k <= kMost; k++) {
            const std::size_t i = I(k);
            if (own_[i].load(std::memory_order_relaxed) != chosen) continue;
            if (site == 1) PutCross(i, chosen, read, write);   // (whatever the gate says by now)
            // (coop_local_tandem.h & coop_local_minigame.h: hold P2's real Link idle while tandem riding or driving a minigame)
            if ((site == 0 || site == 1) && (CoopLocalTandem::The().HoldIdle(k) || CoopLocalMinigame::The().HoldIdle(k))) {
                const std::uint64_t idle = idle_.load(std::memory_order_relaxed);
                if (idle != 0 && idle != chosen) return idle;
            }
            const std::uint32_t g = gate_[i].load(std::memory_order_relaxed);
            if ((g & kCover) == 0) return chosen;
            const bool fresh = Fresh(i, now_ms);
            if ((g & kOut) == 0 && !fresh) return chosen;
            if (site == 0 || site == 1) {   // (her Link's buttons and sticks)
                if (!sw_.hold) return chosen;
                if ((g & kOut) == 0 && strip_.load(std::memory_order_relaxed) && (site == 1 || TakeCross(i, chosen, read, write)))
                    return chosen;
                const std::uint64_t idle = idle_.load(std::memory_order_relaxed);
                if (idle == 0 || idle == chosen) return chosen;
                held_reads_.fetch_add(1, std::memory_order_relaxed);
                return idle;
            }
            // (her plus or minus alone, with her Ocarina out: the pause and the map still open for her)
            const std::uint64_t raw = raw_[i].load(std::memory_order_relaxed);
            if (!fresh && (raw & (kPlus | kMinus)) != 0 && (raw & sw_.open) == 0) return chosen;
            kept_reads_.fetch_add(1, std::memory_order_relaxed);
            return first;   // (a menu read: player 1's controller, as the game loaded it)
        }
        return chosen;
    }
    // Her Player's two input nodes (Hookshot patch 0023's wraps 20 and 21; coop_local_game.cpp NodeWrap fills them
    // from HER controller, whatever PadCtl answered): the bits to clear in the button words it copied. kAllBits: all
    // of them and both sticks (her Player stands still, as at its pad read); kCrossBits: the cross alone (PRESS=strip,
    // her press with no Ocarina out); 0: nothing. The same rule as PadCtl's for her Link's read.
    std::uint32_t NodeMask(int player, std::int64_t now_ms = NowMs()) const {
        if (player < 1 || player > kMost || !any_.load(std::memory_order_relaxed) || !sw_.hold) return 0;
        const std::size_t i = I(player);
        const std::uint32_t g = gate_[i].load(std::memory_order_relaxed);
        if ((g & kCover) == 0) return 0;
        if ((g & kOut) != 0) return kAllBits;
        if (!Fresh(i, now_ms)) return 0;
        return strip_.load(std::memory_order_relaxed) ? kCrossBits : kAllBits;
    }
    std::uint64_t HeldReads() const { return held_reads_.load(std::memory_order_relaxed); }
    std::uint64_t KeptReads() const { return kept_reads_.load(std::memory_order_relaxed); }
    std::uint64_t CrossReads() const { return cross_reads_.load(std::memory_order_relaxed); }
    // Her Ocarina is out and her pad is kept back for it (any thread; not under a pause).
    bool IsOut(int player) const {
        return player >= 1 && player <= kMost && (gate_[I(player)].load(std::memory_order_relaxed) & kOut) != 0;
    }
    bool Covered(int player) const {
        return player >= 1 && player <= kMost && (gate_[I(player)].load(std::memory_order_relaxed) & kCover) != 0;
    }
    // Her Player as the last step saw it (0: not in play as Saria): a call for another actor is never made.
    std::uint64_t ActorNow(int player) const {
        return player >= 1 && player <= kMost ? actor_now_[I(player)].load(std::memory_order_relaxed) : 0;
    }

    // ---- the calc thread (Hands) ----
    std::optional<Job> TakeJob() {
        std::lock_guard lock(mutex_);
        if (jobs_.empty()) return std::nullopt;
        Job j = std::move(jobs_.front());
        jobs_.pop_front();
        return j;
    }
    // A line for the log from another thread: the frame thread writes it at its next step.
    void Say(std::string line) {
        std::lock_guard lock(mutex_);
        if (said_later_.size() < 16) said_later_.push_back(std::move(line));
    }

    // ---- the draw thread ----
    Staff StaffNow(int player) const {
        std::lock_guard lock(mutex_);
        return player >= 1 && player <= kMost ? staff_[I(player)] : Staff{};
    }

    // ---- the frame thread, each frame ----
    Out Step(const In& in) {
        Out o;
        frame_++;
        const std::int64_t now_ms = in.now_ms != 0 ? in.now_ms : NowMs();
        std::uint32_t dropped = 0;
        {
            std::lock_guard lock(mutex_);
            for (std::string& line : said_later_) Note(o, std::move(line));
            said_later_.clear();
            dropped = dropped_jobs_;
        }
        if (dropped != dropped_said_ && frame_ - dropped_at_ >= 120) {   // (review S2: never silent)
            dropped_said_ = dropped, dropped_at_ = frame_;
            Note(o, "ocarina self: " + std::to_string(dropped) + " note starts were not passed on so far (the calc thread took no calls for them)");
        }
        const bool run = run_.load(std::memory_order_relaxed);
        bool any = false;
        for (int k = 1; k <= kMost; k++) {
            Seat& s = seats_[I(k)];
            const SeatIn& si = in.seat[I(k)];
            const bool seat = sw_.on && in.usable && in.local && si.saria && si.actor != 0;
            if (!seat) {
                if (s.phase != Phase::idle) Drop(k, s, o, "she is not in play as Saria any more");
                s = Seat{};
                gate_[I(k)].store(0, std::memory_order_relaxed);
                actor_now_[I(k)].store(0, std::memory_order_relaxed);
                continue;
            }
            actor_now_[I(k)].store(si.actor, std::memory_order_relaxed);
            if (s.phase != Phase::idle && si.actor != s.actor) Drop(k, s, o, "her Player was made again");
            s.actor = si.actor;
            const std::uint64_t pressed = si.pad ? (si.buttons & ~s.was) : 0;
            if (si.pad) s.was = si.buttons;   // (also while she is not covered: a button held through it is no new press)
            // (the test switch is off, or her own quick-swap carousel is armed, open or closing (review B1): no
            // session, nothing kept from any reader, no change to any pad read)
            if (!run || si.carousel) {
                if (s.phase != Phase::idle)
                    End(k, s, si, o, true, !run ? "turned off by the test switch" : "her quick swap came up");
                gate_[I(k)].store(0, std::memory_order_relaxed);
                continue;
            }
            StepSeat(k, s, si, in, pressed, now_ms, o);
            // (the picture whole: a pause, a menu or a cutscene has every pad, as before; so has an event that keeps
            // the views split, the game's own Ocarina that rc2-auto-9 leaves in her half: her whole pad plays it)
            std::uint32_t g = 0;
            if (in.split && !in.event && !in.game_ocarina && !CoopLocalMinigame::The().HoldIdle(k))
                g = kCover | (s.phase != Phase::idle ? kOut : 0u) | (s.hand_at != 0 ? kHand : 0u);
            gate_[I(k)].store(g, std::memory_order_relaxed);
            any = any || g != 0;
        }
        any_.store(any, std::memory_order_relaxed);
        return o;
    }

    Phase PhaseOf(int player) const { return player >= 1 && player <= kMost ? seats_[I(player)].phase : Phase::idle; }
    // She pressed her open button again and the game's Ocarina is waited for (the frame thread).
    bool HandingOver(int player) const { return player >= 1 && player <= kMost && seats_[I(player)].hand_at != 0; }
    std::size_t Jobs() const {
        std::lock_guard lock(mutex_);
        return jobs_.size();
    }
    std::uint32_t DroppedJobs() const {
        std::lock_guard lock(mutex_);
        return dropped_jobs_;
    }

private:
    static constexpr std::uint32_t kCover = 1, kOut = 2, kHand = 4;
    static std::size_t I(int player) { return static_cast<std::size_t>(player - 1); }

    struct Seat {
        Phase phase = Phase::idle;
        std::uint64_t actor = 0;
        std::uint64_t was = 0;          // her buttons last frame
        std::string restore;            // what her Player played when she took it out
        int tries = 0;                  // asks since her Player last kept the command for kSteadyFrames
        int asks = 0;                   // asks in this session
        int said = 0;                   // log lines of this session
        std::uint32_t session = 0;      // its number
        std::uint64_t opened_at = 0, asked_at = 0, play_at = 0, close_at = 0;
        std::uint64_t hand_at = 0;      // her second press: the game's Ocarina is waited for since this frame (0: not)
        std::uint32_t lost = 0;
        bool asked_once = false;        // her Player was asked to play (a put-away asks it back)
        bool frozen = false;            // the picture is whole under it (a pause): it waits
        bool ready = false;             // the staff was told that notes play now
        NoteKeys keys;
    };
    static constexpr int kMostAsks = 12;   // asks in one session, then notes and staff only

    static std::string Who(int k) { return "player " + std::to_string(k + 1); }
    static std::string Cmd(std::optional<std::string_view> anim) {
        return anim ? "'" + std::string(*anim) + "'" : std::string("an unread command");
    }
    bool Stands(std::optional<std::string_view> anim) const {
        if (sw_.from == "any") return true;
        return anim && anim->rfind(sw_.from, 0) == 0;
    }
    bool Fresh(std::size_t i, std::int64_t now_ms) const {
        const std::int64_t at = fresh_[i].load(std::memory_order_relaxed);
        return at != 0 && now_ms - at <= kFreshMs && now_ms >= at;
    }
    bool Handing(std::int64_t now_ms) const {
        const std::int64_t until = hand_until_.load(std::memory_order_relaxed);
        return until != 0 && now_ms <= until && now_ms + kHandHoldMs >= until;
    }
    // PRESS=strip, site 0: the cross out of her controller's button words (rolls back earlier words on partial failure).
    bool TakeCross(std::size_t i, std::uint64_t controller, const ReadFn& read, const WriteFn& write) const {
        if (!read || !write) return false;
        std::array<std::uint32_t, 3> removed{};
        for (std::size_t w = 0; w < kPadWords.size(); w++) {
            std::uint32_t v = 0;
            if (!read(controller + kPadWords[w], &v, 4)) {
                for (std::size_t r = 0; r < w; r++) {
                    if (removed[r] != 0 && read(controller + kPadWords[r], &v, 4)) {
                        v |= removed[r];
                        write(controller + kPadWords[r], &v, 4);
                    }
                }
                return false;
            }
            const std::uint32_t off = v & kCrossBits;
            if (off == 0) continue;
            v &= ~off;
            if (!write(controller + kPadWords[w], &v, 4)) {
                for (std::size_t r = 0; r < w; r++) {
                    if (removed[r] != 0 && read(controller + kPadWords[r], &v, 4)) {
                        v |= removed[r];
                        write(controller + kPadWords[r], &v, 4);
                    }
                }
                return false;
            }
            removed[w] = off;
        }
        for (std::size_t w = 0; w < kPadWords.size(); w++) {
            if (removed[w] != 0) {
                taken_[i][w].fetch_or(removed[w], std::memory_order_relaxed);
                taken_any_.store(true, std::memory_order_relaxed);
            }
        }
        cross_reads_.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    // Site 1: the very bits put back.
    void PutCross(std::size_t i, std::uint64_t controller, const ReadFn& read, const WriteFn& write) const {
        if (!taken_any_.load(std::memory_order_relaxed)) return;
        for (std::size_t w = 0; w < kPadWords.size(); w++) {
            const std::uint32_t off = taken_[i][w].exchange(0, std::memory_order_relaxed);
            std::uint32_t v = 0;
            if (off == 0 || !read || !write || !read(controller + kPadWords[w], &v, 4)) continue;
            v |= off;
            write(controller + kPadWords[w], &v, 4);
        }
    }
    void Note(Out& o, std::string line) {
        if (lines_ >= kMostLines) return;
        lines_++;
        o.notes.push_back(std::move(line));
    }
    // A line of one session (review S6: each session has its own count, so a long run's late step still has its lines).
    void Note(Seat& s, Out& o, std::string line) {
        if (s.said >= kSeatLines) return;
        s.said++;
        Note(o, std::move(line));
    }
    void Refuse(Out& o, std::string line) {
        if (frame_ - refused_at_ > kRefusalFrames) refused_ = 0;
        if (refused_ >= kRefusals) return;
        refused_++, refused_at_ = frame_;
        Note(o, std::move(line));
    }
    void Push(Job j) {
        std::lock_guard lock(mutex_);
        // (review S2: a note's stop and a play call always wait their turn; only a note's start can be left out)
        if ((j.kind == Job::Kind::note_on && jobs_.size() >= kMostJobs) || jobs_.size() >= kMostJobsEver) {
            dropped_jobs_++;
            return;
        }
        jobs_.push_back(std::move(j));
    }
    void SetStaff(int k, const std::function<void(Staff&)>& change) {
        std::lock_guard lock(mutex_);
        change(staff_[I(k)]);
    }
    Job Play(int k, const Seat& s, std::string name, bool restore) const {
        Job j;
        j.kind = Job::Kind::play, j.seat = k, j.actor = s.actor, j.name = std::move(name), j.restore = restore, j.session = s.session;
        return j;
    }
    Job NoteJob(int k, const Seat& s, std::uint8_t note) const {
        Job j;
        j.kind = note != 0 ? Job::Kind::note_on : Job::Kind::note_off, j.seat = k, j.note = note, j.session = s.session;
        return j;
    }
    void Silence(int k, Seat& s) {
        if (s.keys.Sounding() != 0 && sw_.sound) Push(NoteJob(k, s, 0));
        s.keys.Reset();
    }
    void Ask(int k, Seat& s) {
        s.tries++, s.asks++;
        s.asked_at = frame_;
        s.asked_once = true;
        s.lost = 0;
        s.phase = Phase::asked;
        Push(Play(k, s, sw_.command, false));
    }
    void Restore(int k, const Seat& s) { Push(Play(k, s, s.restore.empty() ? std::string("Wait") : s.restore, true)); }
    void Unhand(Seat& s) {
        if (s.hand_at == 0) return;
        s.hand_at = 0;
        hand_until_.store(0, std::memory_order_relaxed);
    }
    void Idle(int k, Seat& s) {
        Unhand(s);
        s.phase = Phase::idle;
        s.asked_once = false, s.frozen = false, s.ready = false, s.tries = 0, s.asks = 0, s.lost = 0;
        SetStaff(k, [](Staff& st) { st = Staff{}; });
    }
    // Put away by her B: her Player is asked for what it played before, her pad comes back when it took it.
    void Close(int k, Seat& s, const SeatIn& si, Out& o) {
        Silence(k, s);
        Unhand(s);
        if (s.asked_once && IsOcarina(si.anim)) Restore(k, s);
        s.phase = Phase::closing;
        s.close_at = frame_;
        s.ready = false;
        SetStaff(k, [](Staff& st) { st.ready = false; });
        Note(s, o, "ocarina self: " + Who(k) + " pressed B: her Ocarina is put away");
    }
    // Ended by something else: at once.
    void End(int k, Seat& s, const SeatIn& si, Out& o, bool restore, const std::string& why) {
        Silence(k, s);
        if (restore && s.asked_once && IsOcarina(si.anim)) Restore(k, s);
        Note(s, o, "ocarina self: " + Who(k) + "'s Ocarina ends: " + why);
        Idle(k, s);
    }
    void Drop(int k, Seat& s, Out& o, const char* why) {
        Silence(k, s);
        Note(s, o, "ocarina self: " + Who(k) + "'s Ocarina ends: " + why);
        Idle(k, s);
    }
    void Bare(int k, Seat& s, Out& o, const std::string& why) {
        s.phase = Phase::bare;
        s.play_at = frame_;
        s.lost = 0;
        Note(s, o, "ocarina self: " + Who(k) + ": " + why + ": notes and staff only (her body keeps her own pose)");
    }

    void StepSeat(int k, Seat& s, const SeatIn& si, const In& in, std::uint64_t pressed, std::int64_t now_ms, Out& o) {
        if (s.phase == Phase::idle) {
            if ((pressed & sw_.open) == 0) return;
            if (!in.split) return;   // (a pause, a menu, a cutscene: her d-pad is the menu's, as before)
            const char* why = nullptr;
            if (in.event) why = "an event is up";
            else if (in.game_ocarina) why = "player 1's Ocarina is out";
            else if ((si.buttons & kQuickSwapButtons) != 0) why = "she holds L or R (her quick swap's buttons)";
            else if (!si.has_ocarina) why = "this save has no Ocarina equipped";
            else if (!Stands(si.anim)) why = "she must stand still first";
            if (why != nullptr) {
                Refuse(o, "ocarina self: " + Who(k) + "'s d-pad " + DpadName(sw_.open) + " opened nothing: " + why +
                              " (her Player plays " + Cmd(si.anim) + ")");
                return;
            }
            s.restore = si.anim ? std::string(*si.anim) : std::string();
            s.tries = 0, s.asks = 0, s.lost = 0, s.said = 0, s.hand_at = 0;
            s.asked_once = false, s.frozen = false, s.ready = false;
            s.session = ++sessions_;
            refused_ = 0;
            s.opened_at = s.play_at = frame_;
            s.keys.Hold(si.buttons);
            SetStaff(k, [this](Staff& st) {
                st = Staff{};
                st.open = true, st.song = sw_.song, st.open_key = sw_.open;
            });
            if (sw_.pose) {
                Ask(k, s);
                Note(s, o, "ocarina self: " + Who(k) + "'s Saria takes out her own Ocarina (her d-pad " + DpadName(sw_.open) +
                               "): her Player is asked to play '" + sw_.command + "' after " + Cmd(si.anim) +
                               ", player 1 plays on");
            } else {
                s.phase = Phase::bare;
                Note(s, o, "ocarina self: " + Who(k) + "'s Saria takes out her own Ocarina (her d-pad " + DpadName(sw_.open) +
                               "): notes and staff only (LICHII_COOP_LOCAL_OCARINA_SELF_POSE=0), player 1 plays on");
            }
            return;
        }
        // Her Ocarina is out.
        if (in.event || in.game_ocarina) {
            End(k, s, si, o, true,
                s.hand_at != 0 ? std::string("handed over: the game's Ocarina is out (Link plays it for her, her pad plays "
                                             "it and her B puts it away, coop_local_ocarina_p2.h)")
                               : std::string(in.game_ocarina ? "player 1's Ocarina came out" : "an event began"));
            return;
        }
        if (!in.split) {   // (a pause or a menu over it: it waits, silent)
            if (!s.frozen) {
                s.frozen = true;
                Silence(k, s);
                Unhand(s);
            }
            // (its clocks wait too)
            s.asked_at++, s.play_at++, s.close_at++, s.opened_at++;
            return;
        }
        if (s.frozen) {
            s.frozen = false;
            s.keys.Hold(si.buttons);
        }
        const bool b = (pressed & kB) != 0;
        switch (s.phase) {
        case Phase::asked:
            if (IsOcarina(si.anim)) {
                s.phase = Phase::playing;
                s.play_at = frame_;
                s.lost = 0;
                Note(s, o, "ocarina self: " + Who(k) + "'s Player plays " + Cmd(si.anim) + " (" +
                               std::to_string(frame_ - s.asked_at) + " frames after it was asked, try " + std::to_string(s.tries) +
                               "): Saria is posed from it");
            } else if (frame_ - s.asked_at >= kAskFrames) {
                if (s.tries < kTries && s.asks < kMostAsks) {
                    Note(s, o, "ocarina self: " + Who(k) + "'s Player did not take '" + sw_.command + "' in " +
                                   std::to_string(kAskFrames) + " frames (it plays " + Cmd(si.anim) + "): asked again (try " +
                                   std::to_string(s.tries + 1) + ")");
                    Ask(k, s);
                } else {
                    Bare(k, s, o, "her Player did not take '" + sw_.command + "' in " + std::to_string(s.tries) + " tries (it plays " +
                                      Cmd(si.anim) + ")");
                }
            }
            if (b && s.phase != Phase::idle) Close(k, s, si, o);
            return;
        case Phase::playing:
            if (!IsOcarina(si.anim)) {
                if (++s.lost >= kLostFrames) {
                    if (Stands(si.anim) || !si.anim) {
                        if (s.tries < kTries && s.asks < kMostAsks) {
                            Note(s, o, "ocarina self: the game put " + Cmd(si.anim) + " back on " + Who(k) + "'s Player after " +
                                           std::to_string(frame_ - s.play_at) + " frames: asked again (try " +
                                           std::to_string(s.tries + 1) + ")");
                            Silence(k, s);
                            Ask(k, s);
                        } else {
                            Bare(k, s, o, "the game put " + Cmd(si.anim) + " back on her Player " + std::to_string(s.asks) + " times");
                        }
                    } else {
                        End(k, s, si, o, false, "her Player plays " + Cmd(si.anim) + " now (a hit, a fall)");
                    }
                    return;
                }
            } else {
                s.lost = 0;
                // (review S7: a Player that kept the command this long has taken it; a later stand-in of the game's,
                // an idle fidget, is asked again from try 1)
                if (s.tries > 0 && frame_ - s.play_at >= kSteadyFrames) s.tries = 0;
            }
            break;
        case Phase::bare:
            if (si.anim && !Stands(si.anim) && !IsOcarina(si.anim)) {
                if (++s.lost >= kLostFrames) {
                    End(k, s, si, o, false, "her Player plays " + Cmd(si.anim) + " now (a hit, a fall)");
                    return;
                }
            } else {
                s.lost = 0;
            }
            break;
        case Phase::closing: {
            const std::uint64_t n = frame_ - s.close_at;
            if ((n >= kCloseMin && !IsOcarina(si.anim)) || n >= kCloseFrames) {
                Note(s, o, "ocarina self: " + Who(k) + "'s Ocarina is away after " + std::to_string(n) + " frames (her Player plays " +
                               Cmd(si.anim) + (IsOcarina(si.anim) ? ": it kept the Ocarina command, her pad is hers again anyway)" : ")"));
                Idle(k, s);
            }
            return;
        }
        default:
            return;
        }
        // playing or bare: her B, then her open button again (over to the game's Ocarina), then her notes
        if (b) {
            Close(k, s, si, o);
            return;
        }
        if (s.hand_at != 0) {
            if (in.quick_swap || frame_ - s.hand_at > kHandFrames) {
                Note(s, o, "ocarina self: the game's Ocarina did not open for " + Who(k) + "'s second press (" +
                               (in.quick_swap ? std::string("a quick swap came up")
                                              : "nothing in " + std::to_string(kHandFrames) + " frames; player 1's Link plays " + Cmd(in.p1_anim)) +
                               "): her own Ocarina stays out");
                Unhand(s);
            }
        } else if (sw_.song && (pressed & sw_.open) != 0 && frame_ - s.opened_at >= kHandMinFrames) {
            if (in.quick_swap) {
                Note(s, o, "ocarina self: " + Who(k) + "'s second press hands nothing over: a quick swap is up");
            } else {
                s.hand_at = frame_;
                hand_until_.store(now_ms + kHandHoldMs, std::memory_order_relaxed);
                Note(s, o, "ocarina self: " + Who(k) + " pressed d-pad " + DpadName(sw_.open) + " again: over to the game's Ocarina (d-pad " +
                               DpadName(sw_.open) + " is held on controller 0 for up to " + std::to_string(kHandHoldMs) +
                               " ms, as player 1's own press; player 1's Link plays " + Cmd(in.p1_anim) + ")");
            }
        }
        const bool ready = frame_ - s.play_at >= kReadyFrames;
        if (!ready) {
            s.keys.Hold(si.pad ? si.buttons : 0);
            return;
        }
        if (!s.ready) {
            s.ready = true;
            SetStaff(k, [](Staff& st) { st.ready = true; });
        }
        if (!si.pad) return;
        if (const auto n = s.keys.Update(si.buttons, sw_.prompt_notes)) {
            if (n->note != 0) {
                if (sw_.sound) Push(NoteJob(k, s, n->note));
                std::uint32_t played = 0;
                SetStaff(k, [&](Staff& st) {
                    if (st.count >= kStaffNotes) st.count = 0;
                    st.notes[static_cast<std::size_t>(st.count++)] = StaffNote{n->note, n->button};
                    played = ++st.played;
                });
                if (played <= 12)
                    Note(s, o, "ocarina self: " + Who(k) + " plays note " + std::to_string(played) + ": " + AssetName(n->note));
            } else if (sw_.sound) {
                Push(NoteJob(k, s, 0));
            }
        }
    }

    Switches sw_;
    std::uint64_t frame_ = 0;
    std::array<Seat, kMost> seats_{};
    int lines_ = 0, refused_ = 0;
    std::uint64_t refused_at_ = 0, dropped_at_ = 0;
    std::uint32_t sessions_ = 0;
    std::uint32_t dropped_jobs_ = 0, dropped_said_ = 0;
    std::atomic<bool> run_{true}, strip_{false};
    std::array<std::atomic<std::uint32_t>, kMost> gate_{};
    std::array<std::atomic<std::uint64_t>, kMost> raw_{}, own_{}, actor_now_{};
    std::array<std::atomic<std::int64_t>, kMost> fresh_{};
    std::atomic<std::uint64_t> idle_{0};
    std::atomic<std::int64_t> hand_until_{0};   // her handed-over press is held on controller 0 until then (0: not)
    std::atomic<bool> any_{false};
    mutable std::array<std::array<std::atomic<std::uint32_t>, 3>, kMost> taken_{};   // (PRESS=strip) the bits out now
    mutable std::atomic<bool> taken_any_{false};
    mutable std::atomic<std::uint64_t> held_reads_{0}, kept_reads_{0}, cross_reads_{0}, hand_polls_{0};
    mutable std::mutex mutex_;
    std::deque<Job> jobs_;
    std::vector<std::string> said_later_;
    std::array<Staff, kMost> staff_{};
};

// The process's (the module's threads).
inline Live& The() {
    static Live live(Switches::FromEnv());
    return live;
}

// ---- The game calls (the calc thread) --------------------------------------------------------------------------------

// main+ offsets, read from the game's code (build e0f3ccfa; listings in Coop/work-split/rc2-auto-21/scratch/re).
namespace game {
inline constexpr std::uint64_t kMalloc = 0x14c6c90;      // (size) -> block: CoopPuppet::addr::kMalloc
inline constexpr std::uint64_t kPlayAs = 0x2022a0;       // (request): CoopPuppet::addr::kPlayAs
// OcarinaMgr's update (main+0x3294df0) starts a note at main+0x3295420..0x3295680: an argument block on its stack
// {u8 0; char* name at +8; u64 0 at +0x10; f32 0 at +0x18; f32 1 at +0x1c; u32 0 at +0x20; s32 -1 at +0x24} goes to
// main+0xa44760, which returns the sound object in x0 and its serial in w1; the manager keeps both as a handle
// (+0x30, +0x38). The handle's helpers (main+0x3a48db0 alive, +0x3a48de0 stop) compare the handle's serial with the
// u32 at object + 0x10; the stop (main+0x3a49e00) stops at once when s0 is negative.
inline constexpr std::uint64_t kNoteStart = 0xa44760;    // (argument block) -> sound object
inline constexpr std::uint64_t kHandleStop = 0x3a48de0;  // (handle), s0
inline constexpr std::uint64_t kSoundSerial = 0x10;      // u32 in the sound object
inline constexpr std::uint64_t kActorState = 0x2c;       // u32: 4 while the actor is present (CoopPuppet::addr)
inline constexpr std::uint32_t kStatePresent = 4;
// The first two words of each function called here: a game whose words differ turns all of this off.
struct Words {
    std::uint64_t at;
    std::uint32_t w0, w1;
};
inline constexpr std::array<Words, 4> kWords{{{kMalloc, 0xd503237f, 0xa9bf7bfd},
                                              {kPlayAs, 0xd503237f, 0xd10203ff},
                                              {kNoteStart, 0xd503237f, 0xd10103ff},
                                              {kHandleStop, 0xaa0003e8, 0xf9400000}}};
}  // namespace game

// Whether the game's code at `main_base` is the build the calls were read from: `same`, `differs` (a word is another:
// nothing of this may run), or `unread` (the code cannot be read here: the caller's own build check stands, as for
// every other game call of the module).
enum class Code : std::uint8_t { same, differs, unread };
inline Code CodeCheck(std::uint64_t main_base, const ReadFn& read) {
    if (main_base == 0 || !read) return Code::unread;
    for (const game::Words& w : game::kWords) {
        std::uint32_t have[2] = {};
        if (!read(main_base + w.at, have, sizeof have)) return Code::unread;
        if (have[0] != w.w0 || have[1] != w.w1) return Code::differs;
    }
    return Code::same;
}

// The module's own block in the game's memory (one malloc, kept for the run): the play request, the note's argument
// block, a sound handle for each seat, the 19 note names and the AS command names (the game keeps the pointer it was
// given). Name cell 0 is the game's plain stand, `Wait`, written with the block (review S5): a put-away whose own
// stand name finds no cell left asks for that one, so her Player never keeps the Ocarina pose for want of a cell.
namespace block {
inline constexpr std::uint64_t kRequest = 0x000;   // 0x30
inline constexpr std::uint64_t kArg = 0x030;       // 0x28
inline constexpr std::uint64_t kHandles = 0x060;   // kMost x 0x10
inline constexpr std::uint64_t kNotes = 0x090;     // kNoteCount x kNoteCell
inline constexpr std::uint64_t kNoteCell = 0x18;
inline constexpr std::uint64_t kNames = 0x260;     // kNameCells x kNameCell
inline constexpr std::uint64_t kNameCell = 0x20;
inline constexpr int kNameCells = 12;
inline constexpr const char* kStand = "Wait";      // cell 0
inline constexpr std::uint64_t kSize = 0x400;
static_assert(kHandles + 0x10 * kMost <= kNotes && kNotes + kNoteCell * kNoteCount <= kNames &&
              kNames + kNameCell * kNameCells <= kSize);
}  // namespace block

class Hands {
public:
    struct Call {
        std::uint64_t function = 0;   // absolute
        std::uint64_t x0 = 0;
        float s0 = 0.0f;
    };
    static constexpr int kCallsPerFrame = 6;

    // The calc thread, as a CoopCallers caller: `after_call` false starts a frame; true gives the last call's x0.
    std::optional<Call> Next(Live& live, std::uint64_t main_base, const ReadFn& read, const WriteFn& write, bool after_call,
                             std::uint64_t result) {
        if (after_call) {
            Finish(live, read, write, result);
        } else {
            calls_ = 0;
            malloc_asked_ = false;
            pending_ = Pending::none;   // (a call the cave did not make: its job is tried again)
        }
        if (main_base == 0 || !read || !write) return std::nullopt;
        while (calls_ < kCallsPerFrame) {
            if (!job_) job_ = live.TakeJob();
            if (!job_) return std::nullopt;
            if (block_ == 0) {
                if (failed_) {   // (no block: nothing can be asked)
                    job_.reset();
                    continue;
                }
                if (malloc_asked_) return std::nullopt;   // (once a frame)
                malloc_asked_ = true;
                return Make(Pending::malloc, Call{main_base + game::kMalloc, block::kSize, 0.0f});
            }
            const Job& j = *job_;
            const std::size_t i = static_cast<std::size_t>(j.seat >= 1 && j.seat <= kMost ? j.seat - 1 : 0);
            const std::uint64_t handle = block_ + block::kHandles + 0x10 * i;
            if (j.session != session_) session_ = j.session, plays_ = 0, starts_ = 0;   // (review S6: each session's own lines)
            if (j.kind == Job::Kind::play) {
                // (only her Player as the frame thread sees it now, and only while the game has it present)
                std::uint32_t state = 0;
                if (j.actor == 0 || live.ActorNow(j.seat) != j.actor || !read(j.actor + game::kActorState, &state, 4) ||
                    state != game::kStatePresent) {
                    live.Say("ocarina self: player " + std::to_string(j.seat + 1) + "'s Player is not there: '" + j.name +
                             "' not asked");
                    job_.reset();
                    continue;
                }
                int cell = NameCell(j.name, write);
                if (cell < 0 && j.restore) {   // (review S5: her stand back never waits on a cell)
                    cell = 0;
                    if (!stand_said_)
                        live.Say("ocarina self: no name cell left for '" + j.name + "': her Player is asked for '" +
                                 block::kStand + "' instead");
                    stand_said_ = true;
                }
                if (cell < 0) {
                    live.Say("ocarina self: no room for the command '" + j.name + "': not asked");
                    job_.reset();
                    continue;
                }
                std::array<std::uint8_t, 0x30> request{};
                const std::uint64_t text = block_ + block::kNames + block::kNameCell * static_cast<std::uint64_t>(cell);
                const float rate = 1.0f, unset = -1.0f;
                std::memcpy(request.data() + 0x00, &j.actor, 8);
                std::memcpy(request.data() + 0x08, &text, 8);
                // (+0x10 the slot: 0; +0x20 skip-if-same and +0x28 the node: 0)
                std::memcpy(request.data() + 0x14, &rate, 4);
                std::memcpy(request.data() + 0x18, &unset, 4);
                std::memcpy(request.data() + 0x1c, &unset, 4);
                if (!write(block_ + block::kRequest, request.data(), request.size())) {
                    job_.reset();
                    continue;
                }
                return Make(Pending::play, Call{main_base + game::kPlayAs, block_ + block::kRequest, 0.0f});
            }
            if (j.kind == Job::Kind::note_off) {
                if (sound_[i] == 0) {
                    job_.reset();
                    continue;
                }
                return Make(Pending::stop, Call{main_base + game::kHandleStop, handle, -1.0f});
            }
            // note_on: the note before stops first
            if (sound_[i] != 0) return Make(Pending::stop_first, Call{main_base + game::kHandleStop, handle, -1.0f});
            if (j.note < 1 || j.note > kNoteCount || mute_) {   // (mute_: a sound's handle could not be kept, below)
                job_.reset();
                continue;
            }
            std::array<std::uint8_t, 0x28> arg{};
            const std::uint64_t name = block_ + block::kNotes + block::kNoteCell * static_cast<std::uint64_t>(j.note - 1);
            const float volume = 1.0f;
            const std::int32_t minus = -1;
            std::memcpy(arg.data() + 0x08, &name, 8);
            std::memcpy(arg.data() + 0x1c, &volume, 4);
            std::memcpy(arg.data() + 0x24, &minus, 4);
            if (!write(block_ + block::kArg, arg.data(), arg.size())) {
                job_.reset();
                continue;
            }
            return Make(Pending::start, Call{main_base + game::kNoteStart, block_ + block::kArg, 0.0f});
        }
        return std::nullopt;
    }

    std::uint64_t Block() const { return block_; }
    std::uint64_t Sound(int seat) const { return seat >= 1 && seat <= kMost ? sound_[static_cast<std::size_t>(seat - 1)] : 0; }
    std::uint32_t Plays() const { return plays_; }     // (of the session the last job came from)
    std::uint32_t Starts() const { return starts_; }
    bool Mute() const { return mute_; }

private:
    enum class Pending : std::uint8_t { none, malloc, play, start, stop, stop_first };

    std::optional<Call> Make(Pending p, Call c) {
        pending_ = p;
        calls_++;
        return c;
    }
    int NameCell(const std::string& name, const WriteFn& write) {
        if (name.empty() || name.size() + 1 > block::kNameCell) return -1;
        for (std::size_t c = 0; c < names_.size(); c++)
            if (names_[c] == name) return static_cast<int>(c);
        if (static_cast<int>(names_.size()) >= block::kNameCells) return -1;
        std::array<char, block::kNameCell> text{};
        std::memcpy(text.data(), name.data(), name.size());
        if (!write(block_ + block::kNames + block::kNameCell * names_.size(), text.data(), text.size())) return -1;
        names_.push_back(name);
        return static_cast<int>(names_.size() - 1);
    }
    void Finish(Live& live, const ReadFn& read, const WriteFn& write, std::uint64_t result) {
        const Pending p = pending_;
        pending_ = Pending::none;
        if (p == Pending::none) return;
        if (p == Pending::malloc) {
            malloc_tries_++;
            if (result == 0) {
                if (malloc_tries_ >= 3) {
                    failed_ = true;
                    live.Say("ocarina self: the game gave no memory (3 tries): no pose and no note sounds this run");
                }
                return;
            }
            // (all zero, then the 19 note names and the plain stand's name in cell 0: the handles start empty)
            std::array<std::uint8_t, block::kSize> zero{};
            for (int n = 1; n <= kNoteCount; n++) {
                const std::string name = AssetName(static_cast<std::uint8_t>(n));
                std::memcpy(zero.data() + block::kNotes + block::kNoteCell * static_cast<std::size_t>(n - 1), name.data(),
                            std::min(name.size(), static_cast<std::size_t>(block::kNoteCell - 1)));
            }
            std::memcpy(zero.data() + block::kNames, block::kStand, std::strlen(block::kStand));
            if (!write(result, zero.data(), zero.size())) {
                failed_ = true;
                live.Say("ocarina self: the game's memory block could not be written: no pose and no note sounds this run");
                return;
            }
            block_ = result;
            names_.assign(1, block::kStand);
            return;
        }
        if (!job_) return;
        const Job j = *job_;
        const std::size_t i = static_cast<std::size_t>(j.seat >= 1 && j.seat <= kMost ? j.seat - 1 : 0);
        const std::uint64_t handle = block_ + block::kHandles + 0x10 * i;
        const std::array<std::uint8_t, 0x10> none{};
        char hex[40];
        std::snprintf(hex, sizeof hex, "0x%llx", static_cast<unsigned long long>(result));
        switch (p) {
        case Pending::play:
            if (plays_++ < 24)
                live.Say("ocarina self: player " + std::to_string(j.seat + 1) + "'s Player was asked to play '" + j.name +
                         "' (the game's play call returned " + hex + ")");
            job_.reset();
            break;
        case Pending::stop_first:   // (the note_on job goes on)
            write(handle, none.data(), none.size());
            sound_[i] = 0;
            break;
        case Pending::stop:
            write(handle, none.data(), none.size());
            sound_[i] = 0;
            job_.reset();
            break;
        case Pending::start: {
            std::uint32_t serial = 0;
            const bool ok = result != 0 && read(result + game::kSoundSerial, &serial, 4);
            if (ok) {
                std::array<std::uint8_t, 0x10> h{};
                std::memcpy(h.data(), &result, 8);
                std::memcpy(h.data() + 8, &serial, 4);
                if (write(handle, h.data(), h.size())) {
                    sound_[i] = result;
                } else if (!mute_) {
                    // (review S2: a sound with no handle cannot be stopped: no further note is started this run)
                    mute_ = true;
                    live.Say("ocarina self: the sound's handle could not be kept (the block is not writable): this note may "
                             "sound on, and no further note is started this run");
                }
            }
            if (starts_++ < 12)
                live.Say("ocarina self: player " + std::to_string(j.seat + 1) + "'s note '" + AssetName(j.note) + "': the game's " +
                         (ok ? std::string("sound ") + hex + " (serial " + std::to_string(serial) + ")"
                             : std::string("note start returned ") + hex + " (no sound)"));
            job_.reset();
            break;
        }
        default:
            break;
        }
    }

    std::uint64_t block_ = 0;
    bool failed_ = false, malloc_asked_ = false, mute_ = false, stand_said_ = false;
    std::uint32_t session_ = 0;
    int malloc_tries_ = 0, calls_ = 0;
    Pending pending_ = Pending::none;
    std::optional<Job> job_;
    std::vector<std::string> names_;
    std::array<std::uint64_t, kMost> sound_{};
    std::uint32_t plays_ = 0, starts_ = 0;
};

}  // namespace CoopLocalOcarinaSelf
