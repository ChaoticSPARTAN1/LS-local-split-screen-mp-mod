// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (rc2-auto-24, ledger B085, credit ChaoticSPARTAN1): the shot probe. Did a player's bow or slingshot
// really shoot, and whose shot was it?
//
// B085: in no round did player 2's bow or slingshot fire, yet the item cells counted as done. What the rounds show:
//  - saa6 (adult): the save had no bow, no quiver and no arrows (the log's "inventory probe" at load). The route wrote
//    PouchData.Item_Arrow_Normal.StockNum 30 twice ("set") and Item_Quiver_Small, but never the arrow CAPACITY (Int
//    0x418db791 of struct 0xf80f8077, docs/items.md "Ammo capacity"). Every save the game wrote after the bow cell
//    holds arrows 0, capacity 0 (the quiver and the 20 bombs of the same command stuck). Player 1's own HUD shows the
//    bow with no count, and "You don't have any arrows." stays up two minutes after the 30 was written.
//  - sak12 (kid): the same gap for the seeds (capacity 0xae8cc742): player 1's slot shows the slingshot with 0.
//  So the game had no ammo: neither player could shoot, and the test never checked a shot.
//  [guess] the game puts the stock back to the capacity (0). This probe's ammo line decides it.
//  Unknown: whether HER Player (the game's second Player) nocks and lets go its own arrow or seed once there is ammo.
//  This probe's "made" / "shot" / "gone" lines decide it.
//
// What is known of a shot (docs/objects.md, docs/spawns.md issue 158): the seed (Shootable_DekuSeed) is made in the
// sling when the slingshot is drawn (ZR held), let go when ZR is let go, gone 0.1 to 0.35 s later, and a new one is
// made at once; one seed less in the pouch per shot. Its place (+0x31c) may NOT move in flight (never settled). A walk
// of the actor list from another thread sees actors drop out and come back within 0.1 s. NormalArrow (the arrow, also
// fire / ice / light [inferred]) is assumed to behave the same [guess].
//
// So, every period_ms while player 2's Player exists (split screen), reads only, nothing is written:
//  - the ammo flags (stock and capacity of arrows and seeds); one less = one used;
//  - the shots on the actor list, each followed from its first sample: whose Player it was made at (the nearer within
//    kNear), how far its place went, and when it left the list (after kGoneMisses walks without it);
//  - a use is matched to the first shot of its kind that starts to fly or leaves the list within kMatchMs of it: that
//    shot was LET GO by its owner.
// Lines (log prefix "coop: local shots: "):
//   ammo arrows 30/30, seeds 0/0                          on every change (stock/capacity; "?" = not read)
//   ammo: an arrow was used (30 -> 29): P1 'anim', P2 'anim'
//   made: NormalArrow #3f20a0 at (x, y, z): P2's Player 0.62 m, P1's Link 4.10 m: P2 (P2 'anim')
//   flying: NormalArrow #3f20a0 of P2 is 3.40 m from where it was made (after 180 ms)
//   shot: NormalArrow #3f20a0 of P2 let go (an arrow was used 120 ms before)
//   gone: NormalArrow #3f20a0 of P2 after 900 ms: went 11.20 m: SHOT, FLEW
//         (or: SHOT, ITS PLACE DID NOT MOVE (issue 158) / NOT SHOT (put away or remade))
//   ammo: an arrow was used, no shot of it was seen on the list: P1 'anim', P2 'anim'
//   tally: P1 arrows 0/0 seeds 0/0, P2 arrows 1/1 seeds 0/0                (shot/flew, after each shot)
// The round's shot check (sa-steps.sh item, rc2-auto-24-round.patch) greps "shot: <name> #... of P2" (or P1).
//
// LICHII_COOP_LOCAL_SHOT_PROBE=0 (or off): nothing read, no line (RC2 exactly). Default on, but it only ever runs while
// a local player 2 is in the game (split screen); a normal launch never gets there. LICHII_COOP_LOCAL_SHOT_PROBE_MS:
// the period, 50 to 1000 (default 100).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_aim_p1p2.h"   // (rc2r1-aim-p1p2: the heading check)

namespace CoopLocalShotProbe {

// The ammo flags (docs/items.md: pouch hashes, and the capacity struct 0xf80f8077's members).
inline constexpr std::uint32_t kArrowStock = 0x518ec74b;   // PouchData.Item_Arrow_Normal.StockNum
inline constexpr std::uint32_t kArrowCap = 0x418db791;     // 0xf80f8077.Arrow
inline constexpr std::uint32_t kSeedStock = 0x5fadf7fc;    // PouchData.Item_DekuSeed.StockNum
inline constexpr std::uint32_t kSeedCap = 0xae8cc742;      // 0xf80f8077.DekuSeed

inline constexpr float kNear = 2.5f;              // a shot made this near a Player (its feet) is that Player's
inline constexpr float kTie = 0.3f;               // both nearer than kNear and this close to each other: unclear
inline constexpr float kFlewM = 1.0f;             // a shot whose place went this far flew (a nocked one stays put)
inline constexpr int kGoneMisses = 2;             // walks without it before a shot counts as gone (the list races)
inline constexpr std::uint64_t kMatchMs = 1500;   // a use and its shot's flight or going: at most this far apart
inline constexpr std::size_t kMostTracks = 16;
inline constexpr int kMostLines = 400;

struct Switches {
    bool on = true;
    std::uint64_t period_ms = 100;
};

inline Switches ParseSwitches(const char* on, const char* period) {
    Switches s;
    if (on != nullptr) {
        const std::string_view v(on);
        if (v == "0" || v == "off" || v == "OFF" || v == "false") s.on = false;
    }
    if (period != nullptr && *period != '\0') {
        char* end = nullptr;
        const long ms = std::strtol(period, &end, 10);
        if (end != period && *end == '\0') s.period_ms = static_cast<std::uint64_t>(std::clamp(ms, 50L, 1000L));
    }
    return s;
}

inline const Switches& TheSwitches() {
    static const Switches s =
        ParseSwitches(std::getenv("LICHII_COOP_LOCAL_SHOT_PROBE"), std::getenv("LICHII_COOP_LOCAL_SHOT_PROBE_MS"));
    return s;
}

enum class Kind { arrow, seed };

inline std::optional<Kind> ShotKind(std::string_view actor_name) {
    if (actor_name == "NormalArrow") return Kind::arrow;
    if (actor_name == "Shootable_DekuSeed") return Kind::seed;
    return std::nullopt;
}
inline const char* ShotName(Kind k) { return k == Kind::arrow ? "NormalArrow" : "Shootable_DekuSeed"; }
inline std::size_t KindIndex(Kind k) { return k == Kind::arrow ? 0 : 1; }

struct Ammo {
    std::optional<int> arrows, arrow_cap, seeds, seed_cap;
    bool operator==(const Ammo&) const = default;
};

inline std::string Num(const std::optional<int>& v) { return v ? std::to_string(*v) : std::string("?"); }

inline std::string AmmoText(const Ammo& a) {
    return "arrows " + Num(a.arrows) + "/" + Num(a.arrow_cap) + ", seeds " + Num(a.seeds) + "/" + Num(a.seed_cap);
}

using V3 = std::array<float, 3>;

inline float Dist(const V3& a, const V3& b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}
inline bool Finite(const V3& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

// Who is where this sample: player 1's Link and player 2's Player (feet), and what each plays (its AS command).
struct Who {
    std::optional<V3> p1, p2;
    std::string p1_anim, p2_anim;
    // (rc2r1-aim-p1p2) which way each player aims / faces, for the "flying:" line's heading check; off: no check
    bool headings = false;
    CoopLocalAimP1P2::Refs refs;
};

// The player a shot made at `at` belongs to: 1 or 2 (the nearer within kNear), 0 neither or unclear.
inline int Owner(const V3& at, const Who& who, float* d1 = nullptr, float* d2 = nullptr) {
    const float a = who.p1 ? Dist(at, *who.p1) : -1.0f, b = who.p2 ? Dist(at, *who.p2) : -1.0f;
    if (d1 != nullptr) *d1 = a;
    if (d2 != nullptr) *d2 = b;
    const bool near1 = a >= 0.0f && a <= kNear, near2 = b >= 0.0f && b <= kNear;
    if (near1 && near2) return std::fabs(a - b) < kTie ? 0 : (a < b ? 1 : 2);
    return near1 ? 1 : near2 ? 2 : 0;
}

inline std::string OwnerText(int owner) { return owner == 1 ? "P1" : owner == 2 ? "P2" : "nobody"; }

inline std::string Fixed(float v, int places = 2) {
    char b[32];
    std::snprintf(b, sizeof b, "%.*f", places, static_cast<double>(v));
    return b;
}

inline std::string Tag(std::uint64_t actor) {
    char b[24];
    std::snprintf(b, sizeof b, "#%06llx", static_cast<unsigned long long>(actor & 0xffffffULL));
    return b;
}

// One shot on the actor list this sample.
struct Seen {
    std::uint64_t actor = 0;
    Kind kind = Kind::arrow;
    V3 at{};
};

class Tracker {
public:
    // One sample: the ammo now, who is where, and every shot on the list. Returns the log lines (no prefix).
    std::vector<std::string> Step(std::uint64_t now_ms, const Ammo& ammo, const Who& who, const std::vector<Seen>& seen) {
        std::vector<std::string> out;
        AmmoStep(now_ms, ammo, who, out);
        for (const Seen& s : seen) {
            if (!Finite(s.at)) continue;
            auto it = std::find_if(tracks_.begin(), tracks_.end(),
                                   [&](const Track& t) { return t.actor == s.actor && t.kind == s.kind; });
            if (it == tracks_.end()) {
                if (tracks_.size() >= kMostTracks) continue;
                Track t;
                t.actor = s.actor, t.kind = s.kind, t.born = s.at, t.last = s.at, t.born_ms = now_ms;
                float d1 = -1.0f, d2 = -1.0f;
                t.owner = Owner(s.at, who, &d1, &d2);
                tracks_.push_back(t);
                std::string line = std::string("made: ") + ShotName(s.kind) + " " + Tag(s.actor) + " at (" + Fixed(s.at[0]) +
                                   ", " + Fixed(s.at[1]) + ", " + Fixed(s.at[2]) + "): P2's Player " +
                                   (d2 >= 0.0f ? Fixed(d2) + " m" : std::string("not read")) + ", P1's Link " +
                                   (d1 >= 0.0f ? Fixed(d1) + " m" : std::string("not read")) + ": " + OwnerText(t.owner);
                if (t.owner == 1) line += " (P1 '" + who.p1_anim + "')";
                if (t.owner == 2) line += " (P2 '" + who.p2_anim + "')";
                Say(out, line);
                continue;
            }
            Track& t = *it;
            t.misses = 0;
            const float d = Dist(t.born, s.at);
            t.most = std::max(t.most, d);
            const V3 from = Dist(t.last, s.at) >= 0.3f ? t.last : t.born;   // (rc2r1-aim-p1p2: its last step's way)
            t.last = s.at;
            if (!t.said_flying && t.most >= kFlewM) {
                t.said_flying = true;
                Say(out, std::string("flying: ") + ShotName(t.kind) + " " + Tag(t.actor) + " of " + OwnerText(t.owner) +
                             " is " + Fixed(d) + " m from where it was made (after " + std::to_string(now_ms - t.born_ms) +
                             " ms)" +
                             (who.headings ? CoopLocalAimP1P2::FlyText({s.at[0] - from[0], s.at[1] - from[1], s.at[2] - from[2]},
                                                                       t.owner, who.refs)
                                           : std::string()));
                Match(t, now_ms, out);
            }
        }
        // the shots not seen in this walk: left the list after kGoneMisses walks in a row; said gone once matched to a
        // use, or kMatchMs after leaving with none (the use may be read a sample after the shot left)
        for (auto it = tracks_.begin(); it != tracks_.end();) {
            const bool here = std::any_of(seen.begin(), seen.end(),
                                          [&](const Seen& s) { return s.actor == it->actor && s.kind == it->kind; });
            if (here) {
                it->misses = 0, it->left_ms.reset();
                ++it;
                continue;
            }
            if (++it->misses < kGoneMisses) {
                ++it;
                continue;
            }
            if (!it->left_ms) it->left_ms = now_ms;
            Match(*it, now_ms, out);
            if (!it->shot && now_ms - *it->left_ms <= kMatchMs) {
                ++it;
                continue;
            }
            const bool flew = it->most >= kFlewM;
            Say(out, std::string("gone: ") + ShotName(it->kind) + " " + Tag(it->actor) + " of " + OwnerText(it->owner) +
                         " after " + std::to_string(*it->left_ms - it->born_ms) + " ms: went " + Fixed(it->most) + " m: " +
                         (it->shot ? (flew ? "SHOT, FLEW" : "SHOT, ITS PLACE DID NOT MOVE (issue 158)")
                                   : (flew ? "NOT SHOT, FLEW" : "NOT SHOT (put away or remade)")));
            if (it->shot && flew && it->owner >= 1 && it->owner <= 2) ++flew_[static_cast<std::size_t>(it->owner)][KindIndex(it->kind)];
            if (it->shot) Say(out, TallyText());
            it = tracks_.erase(it);
        }
        // uses no shot came for
        for (std::size_t k = 0; k < 2; ++k) {
            if (use_ms_[k] && now_ms - *use_ms_[k] > kMatchMs) {
                use_ms_[k].reset();
                Say(out, std::string("ammo: ") + (k == 0 ? "an arrow" : "a seed") +
                             " was used, no shot of it was seen on the list: P1 '" + who.p1_anim + "', P2 '" + who.p2_anim +
                             "'");
            }
        }
        return out;
    }

    // Shots of `player` (1, 2) of that kind that were let go / that flew (and are gone).
    int Shot(int player, Kind k) const {
        return player < 1 || player > 2 ? 0 : shot_[static_cast<std::size_t>(player)][KindIndex(k)];
    }
    int Flew(int player, Kind k) const {
        return player < 1 || player > 2 ? 0 : flew_[static_cast<std::size_t>(player)][KindIndex(k)];
    }
    std::string TallyText() const {
        const auto one = [&](int p) {
            return "P" + std::to_string(p) + " arrows " + std::to_string(Shot(p, Kind::arrow)) + "/" +
                   std::to_string(Flew(p, Kind::arrow)) + " seeds " + std::to_string(Shot(p, Kind::seed)) + "/" +
                   std::to_string(Flew(p, Kind::seed));
        };
        return "tally: " + one(1) + ", " + one(2) + " (shot/flew)";
    }
    std::size_t Tracks() const { return tracks_.size(); }
    // Player 2 left (or the seats emptied): forget the shots and open uses, keep the tally and the last ammo.
    void Forget() {
        tracks_.clear();
        use_ms_ = {};
    }

private:
    struct Track {
        std::uint64_t actor = 0;
        Kind kind = Kind::arrow;
        V3 born{};
        V3 last{};   // (rc2r1-aim-p1p2) where the last sample saw it
        std::uint64_t born_ms = 0;
        float most = 0.0f;
        int owner = 0, misses = 0;
        std::optional<std::uint64_t> left_ms;   // when it left the list (kGoneMisses walks without it)
        bool said_flying = false, shot = false;
    };

    void Say(std::vector<std::string>& out, std::string line) {
        if (lines_ >= kMostLines) return;
        if (++lines_ == kMostLines) line += " (the shot probe's last line: LICHII_COOP_LOCAL_SHOT_PROBE)";
        out.push_back(std::move(line));
    }

    // An open use of the track's kind, near enough in time: the track was let go.
    void Match(Track& t, std::uint64_t now_ms, std::vector<std::string>& out) {
        auto& use = use_ms_[KindIndex(t.kind)];
        if (t.shot || !use || now_ms - *use > kMatchMs) return;
        t.shot = true;
        if (t.owner >= 1 && t.owner <= 2) ++shot_[static_cast<std::size_t>(t.owner)][KindIndex(t.kind)];
        Say(out, std::string("shot: ") + ShotName(t.kind) + " " + Tag(t.actor) + " of " + OwnerText(t.owner) + " let go (" +
                     (t.kind == Kind::arrow ? "an arrow" : "a seed") + " was used " + std::to_string(now_ms - *use) +
                     " ms before)");
        use.reset();
    }

    void AmmoStep(std::uint64_t now_ms, const Ammo& ammo, const Who& who, std::vector<std::string>& out) {
        if (ammo_seen_ && ammo == ammo_) return;
        Say(out, "ammo " + AmmoText(ammo));
        const auto used = [&](const std::optional<int>& was, const std::optional<int>& now, Kind k) {
            // (one at a time: a shot; a bigger drop is a test command writing the count)
            if (!ammo_seen_ || !was || !now || *now != *was - 1) return;
            Say(out, std::string("ammo: ") + (k == Kind::arrow ? "an arrow" : "a seed") + " was used (" + std::to_string(*was) +
                         " -> " + std::to_string(*now) + "): P1 '" + who.p1_anim + "', P2 '" + who.p2_anim + "'");
            use_ms_[KindIndex(k)] = now_ms;
            // (a shot already flying, or one that left the list a sample or two before: matched now)
            for (Track& t : tracks_)
                if (t.kind == k && (t.said_flying || t.left_ms) && !t.shot) {
                    Match(t, now_ms, out);
                    break;
                }
        };
        used(ammo_.arrows, ammo.arrows, Kind::arrow);
        used(ammo_.seeds, ammo.seeds, Kind::seed);
        ammo_ = ammo;
        ammo_seen_ = true;
    }

    std::vector<Track> tracks_;
    Ammo ammo_;
    bool ammo_seen_ = false;
    std::array<std::optional<std::uint64_t>, 2> use_ms_{};
    std::array<std::array<int, 2>, 3> shot_{}, flew_{};
    int lines_ = 0;
};

}  // namespace CoopLocalShotProbe
