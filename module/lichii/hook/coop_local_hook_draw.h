// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: is what Saria holds of her Player's OWN pieces really drawn (stream rc2-hookhand). Credit: ChaoticSPARTAN1.
//
// ChaoticSPARTAN1 2026-11-21: "There's also no item in Saria's hand with the hookshot either." Round saa6 (RC2 module 31284345):
// in every hookshot / longshot still (out, aim, fired, walk) her hand is empty and no hook is drawn ANYWHERE (not at her
// hand, not at her Player's hand 0.04 to 0.7 m away, no chain when fired), while the log said
//   coop: attach: P2 adult free 'Weapon_Range_Hookshot' to hand 0.000 hidden 0
//   coop: attach: P2 adult slot 3 'Weapon_Range_Hookshot(carried)' hand bone Weapon_L d 0.000
// and attach-report.py passed the longshot ("free ... hidden while carried 0 ok").
//
// WHY THE EARLIER FIXES (gear F7, round 3 H3, RC2 H3b) DID NOT SHOW IT
// 1. The metric could not fail. For a carried piece the probe printed the place the carry had just COMPUTED
//    (CoopLocalGear Probe: `hp.at = carried->after`), so `d` / `to hand` were 0.000 by construction; `hidden` was only
//    our own reason bit (0x80) of the model's hide byte (+0xe4). Neither says whether the game draws the piece.
// 2. The hook's hide byte was 0 at every carry (saa6 l.11581 / 14228-14384, longshot 15501: `model mask 0x0`) and
//    still nothing was drawn. What saa6 shows of the byte at take-out: local Saria's line one before each first carry
//    names the hook's actor by ADDRESS (l.11580 / 11714 / 12954 piece 0x105398e8e0 = the hook of l.11581; l.15500 /
//    15654 piece 0x10548612d8 = the longshot of l.15501): `drawn as hers (mask 0x80)`, i.e. our bit WAS set on the
//    hook's own model at take-out and local Saria took it off in that same frame, before the carry read 0x0 (which is
//    why the carry line has no "(our hide bit taken off: drawn)" suffix). What is NOT shown: where that bit came from
//    (the game copying the hidden owner's byte into the newly bound piece is a guess, not measured), and whether the
//    game's per-model hide (main+0x86ded0, run by the model update when the byte becomes non-zero) ever ran on the
//    hook's model in the frames the bit was set. Nothing has read flag 0x400 as set on the hook's own draw units.
//    The pattern in the stills for EVERY item: what her PUPPET wears as a copy is drawn (sword, shield, bow,
//    slingshot, Deku stick); what is her PLAYER'S OWN piece while it is bound to her hidden Player's hand is never
//    drawn (hookshot, longshot, the kid's boomerang before the throw) - and the very same boomerang actor IS drawn the
//    moment it flies free (sak12 kid-it-Boomerang-4-fired-a). So the gate is something of the HIDDEN OWNER that
//    reaches the pieces bound to it. Code read (main e0f3ccfa, llvm-mc): the game's hide of a model (main+0x86ded0,
//    models with kind bit 0x100) sets the hidden flag 0x400 on each draw unit of the model's actor that can be hidden
//    (unit flag 0x8), on the actor's further unit lists (parts + 0x1d0), and tells every node bound to those units
//    "nothing" (0); its show (main+0x2e1ee10) undoes it (-1).
//    CAUSE: A HYPOTHESIS, NOT PROVEN; the A/B launch decides. Candidates that fit the same evidence equally well:
//      (i)   flag 0x400 on the piece's own hideable units (the only one this patch's write addresses);
//      (ii)  the bound-node "nothing" notify of the owner's hide (not reachable by plain stores; not visible here);
//      (iii) the renderer drawing bound children inside the hidden owner's own draw (not visible here);
//      (iv)  a model-level state such as kind bit 0x1000 ("its units hidden"; read and printed, judged `unknown`).
//
// WHAT THIS ADDS (LICHII_COOP_LOCAL_HOOK_SHOW, coop_local_gear_game.cpp DrawOne)
//   - The draw line: each frame her Player's own held piece (hookshot / longshot in its hand slot, the kid's
//     boomerang pinned at its hand, a bomb / nut the round-3 walk picked) has the game-side draw gates WE KNOW OF read:
//     the hide byte, the draw units' hidden flags, the model's kind / dirty / inherit words and the actor's word
//     +0x4ac (bit 19 is the model update's own "drawn" mirror, bit 23 the AI's SetVisible), against her PUPPET (drawn,
//     the reference) and her Player (the hidden owner). `gates-open 1` means only: no gate we model is shut after our
//     own writes this frame. It is NOT proof the piece is drawn (with SHOW=units our write opens the unit gate, so it
//     is close to certain by construction; the bound-node path (ii) and the renderer (iii) are not seen at all); `?`:
//     a gate we cannot judge (a custom list getter, a list cut at our bound, kind bit 0x1000). The STILLS decide.
//     `root(carry)`: the piece's stored skeleton root to her hand bone - on a carried piece that is our carry's own
//     write (the same array, earlier in this AfterPose), so it says where the carry put it, NOT where it is drawn.
//     Lines on every change and once a second while held, with frames held / frames gates-open / frames unknown.
//   - The fix (default `units`): every frame it is held IN HER HAND (review B3/B4, MayShow: the hook carried to her
//     hand this frame, or kept where the carry left it and within kNearHand of HER hand bone; a boomerang / bomb /
//     nut only within kNearHand of HER hand bone), the hidden flag 0x400 is taken off the piece's own hideable draw
//     units (exactly the units, and the flag, the game's own show clears), and a piece whose byte is 0 but whose
//     model never took the change (bit 19 clear while the reference's is set, nothing pending) gets the game's own
//     "redo" request (dirty bit 0x1 at +0x120, what the game's setter writes), at most every kRedoFrames frames.
//     Only the held piece's own words are written; never her Player's model, never another actor.
//   LICHII_COOP_LOCAL_HOOK_SHOW=0: off (RC2 exactly). =log: the lines only, nothing written.
//   LICHII_COOP_LOCAL_HOOK_DRAWLOG=0: no draw lines and the probe's RC2 lines.
//   LICHII_COOP_LOCAL_HOOK_BOOMERANG=0: the kid's held boomerang is not looked for (the walk, 4 times a second).
//
// Offsets: main of game build e0f3ccfaf50065ae (the Longshot v3 exefs; read with llvm-mc, rc2-hookhand 2026-11-21).
// The walker is the game's own (show main+0x2e1ee10 / hide main+0x86ded0) step for step; every pointer is read, counts
// are bounded, and nothing is written when a read fails. Standard C++ only; tested in tests/lichii/local_hook_draw_test.cpp
// with a fake memory.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>

#include "coop_puppet.h"

namespace CoopLocalHookDraw {

namespace addr {
inline constexpr std::uint64_t kActorParts = 0x270;        // actor -> parts
inline constexpr std::uint64_t kActorFlags = 0x4ac;        // u32
inline constexpr std::uint32_t kActorModelDrawn = 0x80000;     // bit 19: the model update's mirror of "hide byte 0"
inline constexpr std::uint32_t kActorSetVisible = 0x800000;    // bit 23: ExecuteModelSetVisible (IsVisible 1 sets it)
inline constexpr std::uint64_t kPartsComponent = 0x8;      // parts -> the model component (its unit list)
inline constexpr std::uint64_t kPartsMoreLists = 0x1d0;    // parts -> a list of further unit lists
inline constexpr std::uint64_t kPartsModel = 0x260;        // parts -> model (CoopColors::ModelOf)
inline constexpr std::uint64_t kComponentList = 0x18;      // the component's unit list, when its getter is the default
inline constexpr std::uint64_t kComponentGetter = 0xf8;    // the getter's vtable slot
inline constexpr std::uint64_t kDefaultGetterCell = 0x4cb9d58;   // main + this: the cell holding the default getter
inline constexpr std::uint64_t kListCount = 0x20;          // u32 (signed in the game: < 1 is empty)
inline constexpr std::uint64_t kListArray = 0x28;          // pointer to the entries
inline constexpr std::uint64_t kMoreStride = 0x28;         // the further lists' entries: a list pointer at +0
inline constexpr std::uint64_t kEntryUnit = 0x0;           // a unit list entry -> unit
inline constexpr std::uint64_t kUnitRender = 0x78;         // unit -> render
inline constexpr std::uint64_t kRenderNode = 0x18;         // render -> node holding the flags
inline constexpr std::uint64_t kNodeFlags = 0x88;          // u32
inline constexpr std::uint32_t kFlagHideable = 0x8;        // the game hides / shows only these
inline constexpr std::uint32_t kFlagHidden = 0x400;        // set by the game's hide, cleared by its show
inline constexpr std::uint64_t kModelActor = 0x18;         // model -> its actor
inline constexpr std::uint64_t kModelMask = 0xe4;          // u8, drawn while 0 (coop_local_saria.h hide::)
inline constexpr std::uint64_t kModelDirty = 0x120;        // u32
inline constexpr std::uint32_t kDirtyVisible = 0x1;        // the hide byte changed: the update redoes its visible step
inline constexpr std::uint64_t kModelKind = 0x128;         // u32: 0x100 the unit hide applies, 0x1000 its units hidden
inline constexpr std::uint32_t kKindUnitsHidden = 0x1000;  // (its meaning not measured: a piece with it is judged unknown)
inline constexpr std::uint64_t kModelInherit = 0x2a8;      // u16: what a bound model copies from its parent (bit 0 the byte)
inline constexpr std::uint8_t kOurs = 0x80;                // co-op's own reason bit of the hide byte
}  // namespace addr

inline constexpr int kMostLists = 16;      // further unit lists walked (the game: any; ours: bounded)
inline constexpr int kMostUnits = 128;     // units per list
inline constexpr int kRedoFrames = 15;     // frames between two "redo" requests for one piece
inline constexpr int kMostRedos = 40;      // per piece; then only the line says it
inline constexpr std::uint64_t kSayMs = 1000;
inline constexpr float kNearHand = 0.15f;  // a place within this of HER hand bone is "in her hand" (the regrip's kOnBone)

// --- Switches -----------------------------------------------------------------------------------------------------

struct Switches {
    enum class Show : std::uint8_t { off, log, units };
    Show show = Show::units;   // LICHII_COOP_LOCAL_HOOK_SHOW=0 / log / (default) units
    bool log = true;           // LICHII_COOP_LOCAL_HOOK_DRAWLOG=0
    bool boomerang = true;     // LICHII_COOP_LOCAL_HOOK_BOOMERANG=0
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto is = [&](const char* n, const char* v) {
            const char* s = get(n);
            return s != nullptr && std::strcmp(s, v) == 0;
        };
        Switches s;
        if (is("LICHII_COOP_LOCAL_HOOK_SHOW", "0") || is("LICHII_COOP_LOCAL_HOOK_SHOW", "off")) s.show = Show::off;
        else if (is("LICHII_COOP_LOCAL_HOOK_SHOW", "log")) s.show = Show::log;
        s.log = !is("LICHII_COOP_LOCAL_HOOK_DRAWLOG", "0");
        s.boomerang = !is("LICHII_COOP_LOCAL_HOOK_BOOMERANG", "0");
        return s;
    }
    // Anything at all runs (off + no lines: RC2 exactly, not even a read).
    bool Acts() const { return show != Show::off || log; }
    bool Writes() const { return show == Show::units; }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}
inline const char* Text(Switches::Show s) {
    return s == Switches::Show::off ? "off" : s == Switches::Show::log ? "log" : "units";
}

// --- Which pieces --------------------------------------------------------------------------------------------------

// The hookshot / longshot: her Player's own piece in its hand slot (never worn on a puppet, issue 232).
inline bool IsHookName(std::string_view n) {
    return n.find("Hookshot") != std::string_view::npos || n.find("Longshot") != std::string_view::npos;
}
// The kid's boomerang actor (Weapon_Boomerang / Item_Boomerang): her Player's own, never a copy on her puppet; not
// our stand-ins (CoopShot_Boomerang, a remote player's).
inline bool IsBoomerangName(std::string_view n) {
    return n.find("Boomerang") != std::string_view::npos && !n.starts_with("Coop") &&
           (n.starts_with("Weapon_") || n.starts_with("Item_"));
}

// --- The game's draw gates -----------------------------------------------------------------------------------------

template <typename T>
bool ReadAt(CoopPuppet::Guest& g, std::uint64_t address, T& out) {
    return address != 0 && g.Read(address, &out, sizeof(T));
}

struct Units {
    bool read = false;       // the actor's parts were read
    bool custom = false;     // the component's getter is not the default one: its list not walked
    bool cut = false;        // a list longer than our bound
    int lists = 0;           // unit lists walked (the component's + the further ones)
    int units = 0;           // units with a readable flag word
    int hideable = 0;        // of them, flag 0x8
    int hidden = 0;          // of the hideable, flag 0x400 (as read, before any show)
    int shown = 0;           // flags 0x400 taken off by this walk
};

namespace detail {
// One unit list (count at +0x20, entries at +0x28, each entry -> unit at +0), as the game's show walks it.
inline void WalkList(CoopPuppet::Guest& g, std::uint64_t list, bool show, Units& u) {
    std::int32_t count = 0;
    std::uint64_t array = 0;
    if (list == 0 || !ReadAt(g, list + addr::kListCount, count) || count < 1 || !ReadAt(g, list + addr::kListArray, array) ||
        array == 0)
        return;
    ++u.lists;
    if (count > kMostUnits) u.cut = true, count = kMostUnits;
    for (std::int32_t i = 0; i < count; ++i) {
        std::uint64_t entry = 0, unit = 0, render = 0, node = 0;
        std::uint32_t flags = 0;
        if (!ReadAt(g, array + 8ull * static_cast<std::uint64_t>(i), entry) || entry == 0 ||
            !ReadAt(g, entry + addr::kEntryUnit, unit) || unit == 0 || !ReadAt(g, unit + addr::kUnitRender, render) ||
            render == 0 || !ReadAt(g, render + addr::kRenderNode, node) || node == 0 || !ReadAt(g, node + addr::kNodeFlags, flags))
            continue;
        ++u.units;
        if ((flags & addr::kFlagHideable) == 0) continue;
        ++u.hideable;
        if ((flags & addr::kFlagHidden) == 0) continue;
        ++u.hidden;
        if (!show) continue;
        const std::uint32_t now = flags & ~addr::kFlagHidden;
        if (g.Write(node + addr::kNodeFlags, &now, sizeof now)) ++u.shown;
    }
}
}  // namespace detail

// The draw units of `actor` (its model component's list, then its further lists), counted; with `show`, the hidden
// flag is taken off each hideable unit (the game's own show step, without its bound-node calls).
inline Units WalkUnits(CoopPuppet::Guest& g, std::uint64_t main_base, std::uint64_t actor, bool show) {
    Units u;
    std::uint64_t parts = 0;
    if (actor == 0 || !ReadAt(g, actor + addr::kActorParts, parts) || parts == 0) return u;
    u.read = true;
    std::uint64_t component = 0, vtable = 0, getter = 0, fallback = 0;
    if (ReadAt(g, parts + addr::kPartsComponent, component) && component != 0 && ReadAt(g, component, vtable) && vtable != 0 &&
        ReadAt(g, vtable + addr::kComponentGetter, getter)) {
        // (the game calls the getter; we only read the default getter's list: any other getter is left alone)
        if (main_base != 0 && ReadAt(g, main_base + addr::kDefaultGetterCell, fallback) && getter == fallback) {
            std::uint64_t list = 0;
            if (ReadAt(g, component + addr::kComponentList, list)) detail::WalkList(g, list, show, u);
        } else {
            u.custom = true;
        }
    }
    std::uint64_t more = 0;
    if (ReadAt(g, parts + addr::kPartsMoreLists, more) && more != 0) {
        std::int32_t count = 0;
        std::uint64_t array = 0;
        if (ReadAt(g, more + addr::kListCount, count) && count >= 1 && ReadAt(g, more + addr::kListArray, array) && array != 0) {
            if (count > kMostLists) u.cut = true, count = kMostLists;
            for (std::int32_t i = 0; i < count; ++i) {
                std::uint64_t list = 0;
                if (ReadAt(g, array + addr::kMoreStride * static_cast<std::uint64_t>(i), list)) detail::WalkList(g, list, show, u);
            }
        }
    }
    return u;
}

// One actor's model and draw words, as read this frame.
struct State {
    bool read = false;            // the model and its words were read
    std::uint64_t actor = 0, model = 0;
    std::uint8_t mask = 0;
    std::uint32_t dirty = 0, kind = 0, actor_flags = 0;
    std::uint16_t inherit = 0;
    Units units;
};
// `walk_units` false: the words only (the reference and the owner on a frame with no line: cheap).
inline State ReadState(CoopPuppet::Guest& g, std::uint64_t main_base, std::uint64_t actor, bool show_units,
                       bool walk_units = true) {
    State s;
    s.actor = actor;
    std::uint64_t parts = 0;
    if (actor == 0 || !ReadAt(g, actor + addr::kActorParts, parts) || parts == 0 || !ReadAt(g, parts + addr::kPartsModel, s.model) ||
        s.model == 0)
        return s;
    s.read = ReadAt(g, s.model + addr::kModelMask, s.mask) && ReadAt(g, s.model + addr::kModelDirty, s.dirty) &&
             ReadAt(g, s.model + addr::kModelKind, s.kind) && ReadAt(g, s.model + addr::kModelInherit, s.inherit) &&
             ReadAt(g, actor + addr::kActorFlags, s.actor_flags);
    // (the units are read before any show: `hidden` is what the game left; `shown` what we took off)
    if (walk_units) s.units = WalkUnits(g, main_base, actor, show_units && s.read);
    return s;
}

// Which gate keeps a piece off (judged on what the GAME left, before our writes), against a drawn reference (her
// puppet) when there is one.
enum class Gate : std::uint8_t {
    open,         // every gate we know is open
    unreadable,   // its model / words could not be read
    mask,         // the hide byte is not 0 (ours or the game's own reasons)
    units,        // hideable draw units carry the hidden flag 0x400
    waits,        // the byte is 0, the model update has the change still to do (dirty bit 0x1)
    not_taken,    // the byte is 0, nothing pending, but the update's "drawn" mirror (bit 19) is clear (the reference's set)
    no_units,     // no draw unit at all was found on a default-getter list
    unknown,      // a gate we cannot judge: a custom list getter (not walked), a list cut at our bound, kind bit 0x1000
};
inline const char* Text(Gate g) {
    switch (g) {
    case Gate::open: return "open";
    case Gate::unreadable: return "unreadable";
    case Gate::mask: return "mask";
    case Gate::units: return "units";
    case Gate::waits: return "waits";
    case Gate::not_taken: return "not-taken";
    case Gate::no_units: return "no-units";
    case Gate::unknown: return "unknown";
    }
    return "?";
}
// The reference's bit 19 tells whether bit 19 means "drawn" here at all: only a drawn reference with it set makes a
// clear bit 19 on the piece a shut gate.
inline bool RefDrawsBit19(const State* ref) {
    return ref != nullptr && ref->read && ref->mask == 0 && (ref->actor_flags & addr::kActorModelDrawn) != 0;
}
inline Gate Judge(const State& s, const State* ref) {
    if (!s.read) return Gate::unreadable;
    if (s.mask != 0) return Gate::mask;
    if (s.units.hidden > 0) return Gate::units;
    if ((s.actor_flags & addr::kActorModelDrawn) == 0 && RefDrawsBit19(ref))
        return (s.dirty & addr::kDirtyVisible) != 0 ? Gate::waits : Gate::not_taken;
    // (review B2: what we cannot see is not open)
    if (s.units.custom || s.units.cut || (s.kind & addr::kKindUnitsHidden) != 0) return Gate::unknown;
    if (s.units.read && s.units.hideable == 0 && s.units.units == 0) return Gate::no_units;
    return Gate::open;
}
// After our writes this frame: the units we showed are open, a redo asked is pending. What the line calls
// `gates-open` (open: no gate WE MODEL is shut after our own writes; never proof that the piece is drawn).
inline Gate After(Gate before, const State& s, const State* ref, bool redo_asked) {
    if (before == Gate::units && s.units.shown >= s.units.hidden) {
        // (the units are open now; the gates after them are judged as the game left them)
        State t = s;
        t.units.hidden = 0;
        return After(Judge(t, ref), t, ref, redo_asked);
    }
    if (before == Gate::not_taken && redo_asked) return Gate::waits;
    return before;
}
// Whether the game's own "redo" request is due: the byte is 0, the units open, the update never took it.
inline bool WantsRedo(Gate before) { return before == Gate::not_taken; }
// `gates-open` as printed: 1 open, ? unknown, 0 shut (or unreadable).
inline const char* OpenText(Gate after) { return after == Gate::open ? "1" : after == Gate::unknown ? "?" : "0"; }
// A gate we model is shut (or the piece unreadable); `unknown` is neither shut nor open.
inline bool Shut(Gate g) { return g != Gate::open && g != Gate::unknown; }

// --- May the fix write this frame (review B3 / B4) -----------------------------------------------------------------

// Where the piece is against HER (the puppet's) hand this frame. A piece the fix shows is drawn where it is: at her
// Player's hand (0.03-0.7 m from hers, sak12 / saa6) it would float beside Saria, on her Player's body it would be on
// her back. So it is shown only when it is at HER hand.
struct ShowGate {
    bool carried_now = false;   // our carry put it at her hand this frame
    bool kept = false;          // the game did not place it anew: it is where our last carry left it
    bool needs_carry = true;    // the hook: only ever shown carried (or kept); a boomerang / bomb / nut: by place
    float to_her_hand = -1.0f;  // its place (the actor's, read back) to HER nearest hand bone or grip; -1 unread
};
inline bool MayShow(const ShowGate& g) {
    if (g.carried_now) return true;
    if (!(g.to_her_hand >= 0.0f && g.to_her_hand <= kNearHand)) return false;   // (NaN / unread / away: never)
    return !g.needs_carry || g.kept;
}

// --- One held piece's watch (per seat) -----------------------------------------------------------------------------

// Frames held, frames gates-open (after our writes; not proof of drawing), frames unknown, frames the game had it shut,
// redo pacing, when to say.
class Watch {
public:
    struct Step {
        bool say = false;    // a draw line now (a new piece, the verdict changed, or a second passed)
        bool redo = false;   // ask the game's redo now
    };
    struct Summary {
        std::uint64_t piece = 0;
        std::int64_t frames = 0, open = 0, shut = 0, unknown = 0;
        int redos = 0;
    };
    Step Frame(std::uint64_t piece, Gate before, Gate after, bool redo_wanted, std::uint64_t now_ms) {
        Step st;
        if (piece != piece_) {
            *this = Watch{};
            piece_ = piece;
            st.say = true;
        }
        ++frames_;
        if (after == Gate::open) ++open_;
        if (after == Gate::unknown) ++unknown_;
        if (before != Gate::open) ++shut_;
        if (redo_wanted && redos_ < kMostRedos && (redo_at_ < 0 || frames_ - redo_at_ >= kRedoFrames)) {
            st.redo = true;
            ++redos_;
            redo_at_ = frames_;
        }
        if (after != said_after_ || before != said_before_ || now_ms - said_ms_ >= kSayMs) st.say = true;
        if (st.say) said_after_ = after, said_before_ = before, said_ms_ = now_ms;
        return st;
    }
    // The piece left her Player's hand (or the seat went): its counters (piece 0: nothing was held), the watch empty.
    Summary LetGo() {
        const Summary s{piece_, frames_, open_, shut_, unknown_, redos_};
        *this = Watch{};
        return s;
    }
    std::uint64_t Piece() const { return piece_; }
    Summary Now() const { return {piece_, frames_, open_, shut_, unknown_, redos_}; }

private:
    std::uint64_t piece_ = 0;
    std::int64_t frames_ = 0, open_ = 0, shut_ = 0, unknown_ = 0, redo_at_ = -1;
    int redos_ = 0;
    Gate said_after_ = Gate::unreadable, said_before_ = Gate::unreadable;
    std::uint64_t said_ms_ = 0;
};

// --- The line --------------------------------------------------------------------------------------------------------

struct Line {
    int player = 1;             // 1 to 3 (printed as P<player + 1>)
    bool adult = false;
    std::string name, what;     // the piece's actor name; "hook", "boomerang", "thrown"
    Switches::Show show = Switches::Show::units;
    Gate before = Gate::unreadable, after = Gate::unreadable;
    State piece, owner, ref;    // her Player's piece, her Player (the hidden owner), her puppet (drawn)
    float root_to_hand = -1.0f; // its STORED skeleton root to her nearest hand bone (on a carried piece: our carry's own
                                // write, so where the carry put it, not where it is drawn); -1 unread
    float scale = -1.0f;        // that root's scale (row length)
    bool redo = false;          // the redo request was written this frame
    bool may_show = false;      // MayShow this frame (at her hand): the fix may write
    std::int64_t frames = 0, open = 0, shut_by_game = 0, unknown = 0;
    int redos = 0;
};
inline std::string Hex(std::uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%llx", static_cast<unsigned long long>(v));
    return b;
}
inline std::string UnitsText(const Units& u) {
    char b[96];
    std::snprintf(b, sizeof b, "%d/%d/%d%s%s", u.units, u.hideable, u.hidden, u.custom ? " custom" : "", u.cut ? " cut" : "");
    return b;
}
// "coop: draw: P2 adult 'Weapon_Range_Hookshot' hook gates-open 1 gate open (game: units) show units at-her-hand 1
//  mask 0x0 kind 0x100 inherit 0x7 actor 0x80000 units 5/5/5 shown 5 root(carry) 0.031 scale 0.940 redo 0 frames 46
//  open 46 unknown 0 shut 46 redos 0 | owner mask 0x80 kind 0x100 actor 0x0 units 30/30/30 | ref mask 0x0 kind 0x100
//  actor 0x80000 units 20/20/0 (not proof: stills decide)"
// (draw-report.py reads `gates-open`, `gate`, `game`, `show`, `root(carry)`, `scale`, `frames`, `open`, `unknown`.)
inline std::string DrawLine(const Line& l) {
    char b[704];
    std::snprintf(b, sizeof b,
                  "coop: draw: P%d %s '%s' %s gates-open %s gate %s (game: %s) show %s at-her-hand %d mask %s kind %s "
                  "inherit %s actor %s units %s shown %d root(carry) %.3f scale %.3f redo %d frames %lld open %lld "
                  "unknown %lld shut %lld redos %d | owner mask %s kind %s actor %s units %s | ref mask %s kind %s actor %s "
                  "units %s (not proof: stills decide)",
                  l.player + 1, l.adult ? "adult" : "kid", l.name.c_str(), l.what.c_str(), OpenText(l.after),
                  Text(l.after), Text(l.before), Text(l.show), l.may_show ? 1 : 0, Hex(l.piece.mask).c_str(),
                  Hex(l.piece.kind).c_str(), Hex(l.piece.inherit).c_str(), Hex(l.piece.actor_flags).c_str(),
                  UnitsText(l.piece.units).c_str(), l.piece.units.shown, static_cast<double>(l.root_to_hand),
                  static_cast<double>(l.scale), l.redo ? 1 : 0, static_cast<long long>(l.frames),
                  static_cast<long long>(l.open), static_cast<long long>(l.unknown),
                  static_cast<long long>(l.shut_by_game), l.redos, l.owner.read ? Hex(l.owner.mask).c_str() : "?",
                  l.owner.read ? Hex(l.owner.kind).c_str() : "?", l.owner.read ? Hex(l.owner.actor_flags).c_str() : "?",
                  UnitsText(l.owner.units).c_str(), l.ref.read ? Hex(l.ref.mask).c_str() : "?",
                  l.ref.read ? Hex(l.ref.kind).c_str() : "?", l.ref.read ? Hex(l.ref.actor_flags).c_str() : "?",
                  UnitsText(l.ref.units).c_str());
    return b;
}
// The let-go summary: "coop: draw: P2 adult 'Weapon_Range_Hookshot' let go: held 230 frames, gates open 228 (99%),
// unknown 0, the game had it shut 230 (not proof: stills decide)".
inline std::string LetGoLine(int player, bool adult, const std::string& name, std::int64_t frames, std::int64_t open,
                             std::int64_t unknown, std::int64_t shut) {
    char b[320];
    const long long pct = frames > 0 ? (100 * open) / frames : 0;
    std::snprintf(b, sizeof b,
                  "coop: draw: P%d %s '%s' let go: held %lld frames, gates open %lld (%lld%%), unknown %lld, the game had "
                  "it shut %lld (not proof: stills decide)",
                  player + 1, adult ? "adult" : "kid", name.c_str(), static_cast<long long>(frames),
                  static_cast<long long>(open), pct, static_cast<long long>(unknown), static_cast<long long>(shut));
    return b;
}

// A skeleton entry's scale: the length of its first row (0: flat; a piece drawn at scale 0 is not seen).
inline float RowScale(const std::array<float, 16>& m) { return std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]); }

}  // namespace CoopLocalHookDraw
