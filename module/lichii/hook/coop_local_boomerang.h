// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: the kid's boomerang in Saria's hand, and her boomerang aim (stream rc2r1-boomerang, ledger B095 + B096).
// Credit: ChaoticSPARTAN1.
//
// WHAT THE RC2.1 ROUND SHOWED (Coop-v3/rounds/rc2.1r1b + rc2.1r1c, stills in Coop-v3/evidence/rc2.1r1/):
//  - B095: no boomerang in her hand in any still (kid-it-Boomerang-2-aim.p2, -4-fired-a/b.p2), while every rc2-hookhand
//    draw line for it read `boomerang gates-open 0 gate mask (game: mask) ... mask 0x80 ... inherit 0xffff ... units
//    1/0/0 ... | owner mask 0x80` and each hold ended `the game had it shut 188 / 164 / 154 / 210 / 178 / 132`.
//  - B096: no aim view and no reticle in her half; her command was 'LockOnTurn' (an aiming command) for 60 of the
//    probe's lines, yet the aim side never printed `player 2 holds the boomerang` (it prints that line for every
//    command while an aim item is in hand: it did for her slingshot, bow, hookshot and longshot).
//
// CAUSE (proved from the code and those lines):
//  B096: coop_local_aim_game.h senses the aim item ONLY from her Player's EquipmentUser hand slots (PlayerReader
//    read_equipment -> InHand). The kid's boomerang is never in a hand slot: it is an actor of its own bound to her
//    Player's hand (rc2-hookhand: "no hand slot, no copy on her puppet"; that is why FindBoomerang walks the actor
//    list for it). So `item` stayed none, Aiming() was false, and nothing of the aim (her camera, her angle, the edge
//    blur, her reticle) ever started, although the boomerang's own camera / reticle data were already there
//    (ParamsFor(boomerang), Reticle(boomerang)).
//  B095: the boomerang's model carries the hide byte 0x80, which is exactly co-op's own reason bit (kOurs) and nothing
//    else; its draw units have no hideable unit (1/0/0), so the rc2-hookhand unit fix had nothing to open, and its
//    boomerang path (unlike the hook's carry and the bombs' Thrown) never takes our bit off. Nothing of ours writes
//    the bit on it either (local Saria hides only her Player's model and its EquipmentUser pieces, and the boomerang
//    is in neither): it reached the boomerang from the hidden owner (owner mask 0x80, the piece's inherit word 0xffff).
//    [GUESS, decided by the probe line below: whether the game copies the owner's byte EVERY frame or once at
//    take-out. The fix takes it off every frame, so it holds either way.] A bomb has the same model kind (0xe00083)
//    and inherit word (0xffff) and IS drawn in her hands once Thrown takes the bit off (rc2.1r1b/c bomb PASS), so the
//    bit is the gate. And it sits at her Player's hand, not hers (`at-her-hand 0`, root 0.16-0.27 m from her hand):
//    shown there it would float beside her (rc2-hookhand review B3), so it is first carried to her hand, as the hook is.
//
// WHAT THIS ADDS (coop_local_gear_game.cpp, the boomerang rc2-hookhand's FindBoomerang has pinned at her Player's hand,
// kid only, her Player hidden):
//  1. Carry (LICHII_COOP_LOCAL_BOOM_CARRY): on each frame the game placed it anew, its actor place (+ request), rows
//     (+ request) and its own skeleton matrices go from her Player's hand bone to hers (the hook's carry, PlanCarry /
//     RigidBetween; with LICHII_COOP_LOCAL_BOOM_TURN=0 moved only, not turned). A frame the game did not place it
//     (it is where we left it) is not moved again (CarryMemo), and FindBoomerang keeps it then.
//  2. Show (LICHII_COOP_LOCAL_BOOM_SHOW): our hide bit (0x80 only) taken off its model each frame it is AT HER HAND
//     (carried there this frame, kept where the carry left it, or within kNearHand of her hand bone: MayShow). Never
//     her Player's own model; the game's own hide reasons are never touched.
//  3. Aim (LICHII_COOP_LOCAL_BOOM_AIM): while it is pinned at her Player's hand, the aim side counts it as her aim item
//     (the board below; the aim still needs her aiming command or her ZR, as for every other item).
//  4. A line per hold (LICHII_COOP_LOCAL_BOOM_LOG): frames held, frames our bit was found set again and taken off,
//     carried / kept / not carried (and why), at her hand. `bit found` close to `held` = the game copies the owner's
//     byte every frame; 1 = only at take-out. That decides the guess above.
//  LICHII_COOP_LOCAL_BOOM=0: all of it off (RC2.1 exactly). Nothing at all unless a local co-op Saria seat exists:
//  the gear side runs only for local seats, the aim side only in split. Player 1 is never read or written by this.
//
// Standard C++ only (tests/lichii/local_boomerang_test.cpp).
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>

namespace CoopLocalBoomerang {

inline constexpr std::uint8_t kOurs = 0x80;          // co-op's own reason bit of a model's hide byte (coop_local_saria.h)
inline constexpr std::uint64_t kHeldFreshMs = 150;   // the aim side trusts a sighting this old at most
inline constexpr int kSeats = 4;                     // player numbers 0..3 (CoopLocalInput::kMostExtra + 1)

// --- Switches ---------------------------------------------------------------------------------------------------------

struct Switches {
    bool on = true;      // LICHII_COOP_LOCAL_BOOM=0: everything below off
    bool carry = true;   // LICHII_COOP_LOCAL_BOOM_CARRY=0
    bool turn = true;    // LICHII_COOP_LOCAL_BOOM_TURN=0: carried by her hand's place only
    bool show = true;    // LICHII_COOP_LOCAL_BOOM_SHOW=0
    bool aim = true;     // LICHII_COOP_LOCAL_BOOM_AIM=0
    bool log = true;     // LICHII_COOP_LOCAL_BOOM_LOG=0
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return static_cast<const char*>(std::getenv(n));
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0);
        };
        Switches s;
        s.on = !off("LICHII_COOP_LOCAL_BOOM");
        s.carry = s.on && !off("LICHII_COOP_LOCAL_BOOM_CARRY");
        s.turn = s.carry && !off("LICHII_COOP_LOCAL_BOOM_TURN");
        s.show = s.on && !off("LICHII_COOP_LOCAL_BOOM_SHOW");
        s.aim = s.on && !off("LICHII_COOP_LOCAL_BOOM_AIM");
        s.log = s.on && !off("LICHII_COOP_LOCAL_BOOM_LOG");
        return s;
    }
    // The gear side has anything to do with a pinned boomerang.
    bool Acts() const { return on && (carry || show || aim || log); }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// --- The show step ----------------------------------------------------------------------------------------------------

// What to do with the piece's hide byte this frame: take our bit off only when it is set, the piece is at her hand,
// and the model is not her Player's own. `now`: the byte after (the game's own reasons are kept).
struct ShowStep {
    bool found = false;   // our bit was set when looked at
    bool clear = false;   // take it off now
    std::uint8_t now = 0;
};
inline ShowStep Show(std::uint8_t mask, bool at_her_hand, bool owner_model, const Switches& s) {
    ShowStep st;
    st.found = (mask & kOurs) != 0;
    st.clear = s.show && st.found && at_her_hand && !owner_model;
    st.now = st.clear ? static_cast<std::uint8_t>(mask & ~kOurs) : mask;
    return st;
}

// --- The carry step ---------------------------------------------------------------------------------------------------

enum class Carry : std::uint8_t {
    off,        // LICHII_COOP_LOCAL_BOOM_CARRY=0, or her Player is shown
    carried,    // moved to her hand this frame
    kept,       // the game did not place it anew: where our last carry left it (not moved twice)
    refused,    // PlanCarry said no (no hand bone, not in her Player's hand, her hand too far)
    unread,     // its place could not be read (or is not a number)
};
inline const char* Text(Carry c) {
    switch (c) {
    case Carry::off: return "off";
    case Carry::carried: return "carried";
    case Carry::kept: return "kept";
    case Carry::refused: return "refused";
    case Carry::unread: return "unread";
    }
    return "?";
}
// Which carry case applies (the game side then does the writes for `carried`).
inline Carry CarryCase(const Switches& s, bool link_hidden, bool place_read, bool fresh, bool plan_ok) {
    if (!s.carry || !link_hidden) return Carry::off;
    if (!place_read) return Carry::unread;
    if (!fresh) return Carry::kept;
    return plan_ok ? Carry::carried : Carry::refused;
}

// --- One hold's tally and its line ----------------------------------------------------------------------------------

class Tally {
public:
    // A new piece (another actor than the one tallied): the old one's counters are dropped; call LetGo first.
    void Start(std::uint64_t piece, const std::string& name) {
        *this = Tally{};
        piece_ = piece, name_ = name;
    }
    void Frame(Carry c, const ShowStep& sh, bool at_her_hand, const char* refused_why = nullptr) {
        ++frames_;
        switch (c) {
        case Carry::carried: ++carried_; break;
        case Carry::kept: ++kept_; break;
        case Carry::refused:
            ++refused_;
            if (refused_why != nullptr) why_ = refused_why;
            break;
        case Carry::unread: ++unread_; break;
        case Carry::off: break;
        }
        if (sh.found) ++found_;
        if (sh.clear) ++cleared_;
        if (at_her_hand) ++at_hand_;
    }
    std::uint64_t Piece() const { return piece_; }
    std::int64_t Frames() const { return frames_; }
    std::int64_t Found() const { return found_; }
    std::int64_t Cleared() const { return cleared_; }
    std::int64_t Carried() const { return carried_; }
    std::int64_t Kept() const { return kept_; }
    std::int64_t Refused() const { return refused_; }
    std::int64_t AtHand() const { return at_hand_; }
    // "coop: boomerang: P2 kid 'Weapon_Boomerang' held 210 frames: our hide bit found set 210 (taken off 208), carry:
    //  carried 205, kept 3, not carried 2 (last: her hand is too far from her Player's), unread 0, at her hand 208
    //  (not proof: stills decide)". Nothing ("") when nothing was tallied.
    std::string LetGoLine(int player, bool adult) const {
        if (piece_ == 0 || frames_ == 0) return {};
        char b[420];
        std::snprintf(b, sizeof b,
                      "coop: boomerang: P%d %s '%s' held %lld frames: our hide bit found set %lld (taken off %lld), "
                      "carry: carried %lld, kept %lld, not carried %lld%s%s%s, unread %lld, at her hand %lld (not proof: "
                      "stills decide)",
                      player + 1, adult ? "adult" : "kid", name_.c_str(), static_cast<long long>(frames_),
                      static_cast<long long>(found_), static_cast<long long>(cleared_), static_cast<long long>(carried_),
                      static_cast<long long>(kept_), static_cast<long long>(refused_), why_.empty() ? "" : " (last: ",
                      why_.c_str(), why_.empty() ? "" : ")", static_cast<long long>(unread_),
                      static_cast<long long>(at_hand_));
        return b;
    }

private:
    std::uint64_t piece_ = 0;
    std::string name_, why_;
    std::int64_t frames_ = 0, found_ = 0, cleared_ = 0, carried_ = 0, kept_ = 0, refused_ = 0, unread_ = 0, at_hand_ = 0;
};

// --- The board: the gear side (main thread) tells the aim side (calc thread) who holds a boomerang -------------------

inline std::uint64_t SteadyMs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

class Board {
public:
    // Player `player` (0..3) has a boomerang pinned at its Player's hand at `now_ms` (SteadyMs).
    void Saw(int player, std::uint64_t now_ms) {
        if (player < 0 || player >= kSeats) return;
        seen_[static_cast<std::size_t>(player)].store(now_ms == 0 ? 1 : now_ms, std::memory_order_relaxed);
    }
    // It left the hand (thrown, put away, the seat gone).
    void Forget(int player) {
        if (player < 0 || player >= kSeats) return;
        seen_[static_cast<std::size_t>(player)].store(0, std::memory_order_relaxed);
    }
    bool Holds(int player, std::uint64_t now_ms, std::uint64_t fresh_ms = kHeldFreshMs) const {
        if (player < 0 || player >= kSeats) return false;
        const std::uint64_t at = seen_[static_cast<std::size_t>(player)].load(std::memory_order_relaxed);
        if (at == 0) return false;
        if (now_ms < at) return at - now_ms <= 5;   // (the other thread read its clock a moment later)
        return now_ms - at <= fresh_ms;
    }

private:
    std::array<std::atomic<std::uint64_t>, kSeats> seen_{};
};
inline Board& TheBoard() {
    static Board b;
    return b;
}

// The aim side: whether `player`'s aim item is the boomerang although no hand slot holds an aim item. `hands_item`: the
// hand slots gave an aim item (then they decide, as in RC2.1).
inline bool AimHolds(bool hands_item, int player, std::uint64_t now_ms, const Switches& s = TheSwitches(),
                     const Board& b = TheBoard()) {
    return s.aim && !hands_item && b.Holds(player, now_ms);
}

}  // namespace CoopLocalBoomerang
