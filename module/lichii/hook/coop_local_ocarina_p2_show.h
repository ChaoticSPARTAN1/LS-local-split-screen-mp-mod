// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: Saria plays the Ocarina that player 2's d-pad opened. Credit: ChaoticSPARTAN1.
//
// What the game does (round saa6, adult-oc-1..3, bug #3; the kid case has the same cause): player 2's d-pad starts the
// game's free Ocarina play on its FIRST Player, player 1's Link. coop_local_ocarina_p2.h makes that Ocarina hers to play
// and to put away (her pad works it), but on screen Link raises the Ocarina and plays, while her Saria (posed from her
// own Player, which stands in 'Wait') stands still with empty hands.
//
// What this file decides, once a frame for each Saria seat: while the Ocarina is hers (coop_local_ocarina_p2.h's owner is
// her seat, mode own) and player 1's Link plays an Ocarina command, her puppet takes Link's Ocarina command (so her OWN
// Ocarina goes to her hand: CoopOcarina::HandBind, CoopPose::AttachHeldOcarinas, and her hand pieces are put away, as
// for a puppet whose player plays) and her body is posed from Link's skeleton (raise, at the mouth, the fingers), while
// she keeps her own place and turn (her Player's) and her own Player stays hidden. When Link's Ocarina command ends (her
// B put it away) she is posed from her own Player again.
//   LICHII_COOP_LOCAL_OCARINA_P2_SHOW=0   off: as RC2 (Link plays, she stands).
// Never for an Ocarina player 1 opened (owner -1), never when her own Player plays one (her own command wins), never
// outside local co-op (the owner is only set there).
//
// Not done here (needs the game's code): the game's Ocarina on HER Player with HER camera. Link still holds his
// Ocarina in the game's whole-screen Ocarina view; the notes are still played by Link's Ocarina.
//
// Standard C++ only, so the tests build it (tests/lichii/local_ocarina_p2_show_test.cpp).
#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace CoopLocalOcarinaP2Show {

struct Switches {
    bool on = true;
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        Switches s;
        const char* v = get("LICHII_COOP_LOCAL_OCARINA_P2_SHOW");
        if (v != nullptr && (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0)) s.on = false;
        return s;
    }
};

inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// An Ocarina command (the same test as CoopOcarina::HandBind::Playing and CoopLocalOcarinaP2::PlaysOcarina).
inline bool Ocarina(std::optional<std::string_view> anim) {
    return anim && anim->find("Ocarina") != std::string_view::npos;
}

struct In {
    int seat = 0;                              // her seat (1 to 3: player 2 to 4)
    bool saria = false;                        // the seat plays Saria
    std::uint64_t actor = 0;                   // her Player (0: not live this frame)
    std::optional<std::string_view> own_anim;  // her Player's AS command
    int owner = -1;                            // coop_local_ocarina_p2.h's owner seat now (-1 none)
    bool own_mode = true;                      // coop_local_ocarina_p2.h mode is own (not close, not off)
    std::uint64_t p1_actor = 0;                // player 1's Link (0: not found)
    std::optional<std::string_view> p1_anim;   // player 1's Link's AS command
};

struct Out {
    bool on = false;
    std::string anim;             // the Ocarina command she takes (Link's)
    std::uint64_t pose_from = 0;  // the skeleton her body is posed from (Link's)
};

inline Out Decide(const Switches& sw, const In& in) {
    Out o;
    if (!sw.on || !in.saria || in.seat < 1 || in.actor == 0 || !in.own_mode || in.owner != in.seat) return o;
    if (Ocarina(in.own_anim)) return o;   // (her own Player plays one: her own pose and command, as before)
    if (in.p1_actor == 0 || in.p1_actor == in.actor || !Ocarina(in.p1_anim)) return o;
    o.on = true;
    o.anim = std::string(*in.p1_anim);
    o.pose_from = in.p1_actor;
    return o;
}

// The log: one line when a seat's show starts, one when it ends (at most kMostLines in all).
class Notes {
public:
    static constexpr int kMostLines = 40;
    static constexpr int kSeats = 4;
    std::vector<std::string> Step(int seat, const Out& o) {
        std::vector<std::string> lines;
        if (seat < 1 || seat >= kSeats) return lines;
        bool& was = on_[seat];
        if (o.on == was) return lines;
        was = o.on;
        if (said_ >= kMostLines) return lines;
        said_++;
        const std::string who = "player " + std::to_string(seat + 1) + "'s Saria";
        lines.push_back(o.on ? "ocarina show: " + who + " plays her own Ocarina, posed from player 1's Link ('" + o.anim + "')"
                             : "ocarina show: " + who + " is posed from her own Player again");
        return lines;
    }

private:
    bool on_[kSeats] = {};
    int said_ = 0;
};

}  // namespace CoopLocalOcarinaP2Show
