// SPDX-License-Identifier: GPL-3.0-or-later
// Local split, ledger B108 (round rc2.1r1b, adult): "in the spin attack Saria's Hylian Shield floats flat above her
// head, off her arm" (adult-sw-10-spin-a.p2.png). Credit: ChaoticSPARTAN1.
//
// What the evidence says (BUILD-READY.md of rc2r1-shield has the frames):
//   - the attach probe, every line of 'ChargeAttack' and 'ChargeWait': her copy of the shield on HER Weapon_R,
//     `d 0.000 ang 0.0` (rc2.1r1b last-run-log.txt lines 71735-71766): it is in her hand, never off it;
//   - Link's own animations (romfs Player_Adult_03_Animation: Sword_Attack_Charge_Full_From_L / _R) hold Weapon_R still
//     against Wrist_R (Euler 1.58 0 0, no curve, the same as Sword_Charge_Wait_L), so no animation key moves the shield
//     off the forearm;
//   - the 30 fps clip of the cell (adult-sword.mp4, 29.05 to 29.55 s, her half) shows the shield on her extended right
//     forearm through the whole spin (arms out level, as Link's own spin: adult-p1-sw-10-spin-a.p1.png); on the frames
//     where that arm points away from her camera it is hidden behind her head and the shield, seen from above and behind,
//     looks flat over her head (the cited still is one of those frames).
// So it is most likely NOT a bug [a reasoned conclusion, not yet a measurement]. What is not proven: that her arm and
// hand turn as his do during the spin (a retarget fault would show the same way). This probe decides it, measure only:
// on every frame her Player plays a listed animation (LICHII_COOP_LOCAL_BODYFRAME_ANIMS, default
// "ChargeAttack,ChargeWait,BoomerangThrow", the last for B095's shield), each hand bone of both bodies is taken into its
// own body's frame (its Root's world: place and turn), so the whole body's yaw (and any frame of lag in a fast spin, the
// attach line's "hands R 0.662") drops out, and her hand is compared with her Player's: the gap of place and the angle
// between the turns, each against the same gap at rest (the last 'Wait' frame: the two skeletons' binds differ, so a
// constant offset is no fault). One line per such frame, kMostLines a session.
//   LICHII_COOP_LOCAL_BODYFRAME=1 turns it on (OFF by default: measure-only research; the round sets it).
// Verdict per hand: "same" when place and turn stay within kSameM / kSameDeg of the rest gap, else "DIFFERS".
// Never writes the game.
// Standard C++ only, tested in tests/lichii/local_bodyframe_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace CoopLocalBodyFrame {

using M4 = std::array<float, 16>;   // a skeleton world entry: rows, p' = p * M, the place in [12..14]
using M3 = std::array<float, 9>;    // rows
using V3 = std::array<float, 3>;

inline constexpr float kSameM = 0.12f;     // metres
inline constexpr float kSameDeg = 20.0f;   // degrees
inline constexpr unsigned kMostLines = 600;

struct Switches {
    bool on = false;                                             // LICHII_COOP_LOCAL_BODYFRAME=1: on
    std::string anims = "ChargeAttack,ChargeWait,BoomerangThrow";   // LICHII_COOP_LOCAL_BODYFRAME_ANIMS (parts, or *)
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        Switches s;
        const char* v = get("LICHII_COOP_LOCAL_BODYFRAME");
        s.on = v != nullptr && v[0] != 0 && std::strcmp(v, "0") != 0;
        if (const char* a = get("LICHII_COOP_LOCAL_BODYFRAME_ANIMS"); a != nullptr && a[0] != 0) s.anims = a;
        return s;
    }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// Whether `anim` is one of the comma-separated parts of `list` ("*": every animation).
inline bool Wanted(std::string_view list, std::string_view anim) {
    if (anim.empty()) return false;
    if (list == "*") return true;
    while (!list.empty()) {
        const std::size_t comma = list.find(',');
        const std::string_view part = list.substr(0, comma);
        if (!part.empty() && anim.find(part) != std::string_view::npos) return true;
        if (comma == std::string_view::npos) break;
        list.remove_prefix(comma + 1);
    }
    return false;
}
// A rest animation (its gap is the reference): 'Wait' itself, or any '...Wait' but the charge's.
inline bool Rest(std::string_view anim) {
    return anim.find("Wait") != std::string_view::npos && anim.find("Charge") == std::string_view::npos;
}

// The 3x3 of a world entry with each row at length 1 (a draw scale taken off). None: flat or not finite.
inline std::optional<M3> TurnOf(const M4& m) {
    M3 out{};
    for (int r = 0; r < 3; ++r) {
        const float x = m[static_cast<std::size_t>(r * 4)], y = m[static_cast<std::size_t>(r * 4 + 1)],
                    z = m[static_cast<std::size_t>(r * 4 + 2)];
        const float n = std::sqrt(x * x + y * y + z * z);
        if (!std::isfinite(n) || n < 1e-6f) return std::nullopt;
        out[static_cast<std::size_t>(r * 3)] = x / n;
        out[static_cast<std::size_t>(r * 3 + 1)] = y / n;
        out[static_cast<std::size_t>(r * 3 + 2)] = z / n;
    }
    return out;
}
inline float AngleDeg(const M3& a, const M3& b) {
    float trace = 0;
    for (std::size_t i = 0; i < 9; ++i) trace += a[i] * b[i];
    return std::acos(std::clamp((trace - 1.0f) * 0.5f, -1.0f, 1.0f)) * 57.29577951f;
}

// A bone in its body's frame: its place from the Root along the Root's rows, and its turn against the Root's
// (rows: bone = rel * root, so rel = bone * root^T).
struct InBody {
    V3 at{};
    M3 turn{};
};
inline std::optional<InBody> InBodyOf(const M4& root, const M4& bone) {
    const auto r = TurnOf(root), b = TurnOf(bone);
    if (!r || !b) return std::nullopt;
    const float d[3] = {bone[12] - root[12], bone[13] - root[13], bone[14] - root[14]};
    if (!std::isfinite(d[0] + d[1] + d[2])) return std::nullopt;
    InBody out;
    for (std::size_t i = 0; i < 3; ++i)
        out.at[i] = d[0] * (*r)[i * 3] + d[1] * (*r)[i * 3 + 1] + d[2] * (*r)[i * 3 + 2];
    for (std::size_t i = 0; i < 3; ++i)
        for (std::size_t j = 0; j < 3; ++j)
            out.turn[i * 3 + j] = (*b)[i * 3] * (*r)[j * 3] + (*b)[i * 3 + 1] * (*r)[j * 3 + 1] + (*b)[i * 3 + 2] * (*r)[j * 3 + 2];
    return out;
}

// Her hand against her Player's, each in its own body's frame.
struct Gap {
    float place = 0.0f;   // metres
    float turn = 0.0f;    // degrees
};
inline std::optional<Gap> GapOf(const M4& his_root, const M4& his_bone, const M4& her_root, const M4& her_bone) {
    const auto h = InBodyOf(his_root, his_bone), s = InBodyOf(her_root, her_bone);
    if (!h || !s) return std::nullopt;
    const float x = h->at[0] - s->at[0], y = h->at[1] - s->at[1], z = h->at[2] - s->at[2];
    return Gap{std::sqrt(x * x + y * y + z * z), AngleDeg(h->turn, s->turn)};
}
// Same as at rest (`rest`: the gap on the last rest frame; none: nothing to judge against yet).
inline const char* Verdict(const Gap& now, const std::optional<Gap>& rest) {
    if (!rest) return "no-rest-yet";
    return std::fabs(now.place - rest->place) <= kSameM && std::fabs(now.turn - rest->turn) <= kSameDeg ? "same" : "DIFFERS";
}

// The rest gaps of one seat (per hand, 0: Weapon_L, 1: Weapon_R) and the line count.
class Memory {
public:
    void Rest(int hand, const Gap& g) {
        if (hand == 0 || hand == 1) rest_[static_cast<std::size_t>(hand)] = g;
    }
    std::optional<Gap> RestOf(int hand) const {
        return hand == 0 || hand == 1 ? rest_[static_cast<std::size_t>(hand)] : std::nullopt;
    }
    bool Take() {   // (one more line allowed)
        if (lines_ >= kMostLines) return false;
        ++lines_;
        return true;
    }

private:
    std::array<std::optional<Gap>, 2> rest_{};
    unsigned lines_ = 0;
};

// One line: "coop: local co-op: B108 body frame: P2 adult anim 'ChargeAttack' R gap 0.031 m 3.2 deg (rest 0.028 m 2.9
// deg) same; L ...". A hand with no reading says "-".
inline std::string Line(int player, bool adult, std::string_view anim, const std::array<std::optional<Gap>, 2>& now,
                        const std::array<std::optional<Gap>, 2>& rest) {
    std::string out = "coop: local co-op: B108 body frame: P" + std::to_string(player + 1) + (adult ? " adult" : " kid") +
                      " anim '" + std::string(anim) + "'";
    static constexpr const char* kName[2] = {"L", "R"};
    for (int h : {1, 0}) {
        const auto i = static_cast<std::size_t>(h);
        char text[160];
        if (!now[i]) {
            std::snprintf(text, sizeof text, "%s %s -", h == 1 ? "" : ";", kName[i]);
        } else if (!rest[i]) {
            std::snprintf(text, sizeof text, "%s %s gap %.3f m %.1f deg (rest -) %s", h == 1 ? "" : ";", kName[i],
                          static_cast<double>(now[i]->place), static_cast<double>(now[i]->turn), Verdict(*now[i], rest[i]));
        } else {
            std::snprintf(text, sizeof text, "%s %s gap %.3f m %.1f deg (rest %.3f m %.1f deg) %s", h == 1 ? "" : ";",
                          kName[i], static_cast<double>(now[i]->place), static_cast<double>(now[i]->turn),
                          static_cast<double>(rest[i]->place), static_cast<double>(rest[i]->turn), Verdict(*now[i], rest[i]));
        }
        out += text;
    }
    return out;
}

}  // namespace CoopLocalBodyFrame
