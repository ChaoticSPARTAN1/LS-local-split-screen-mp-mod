// SPDX-License-Identifier: GPL-3.0-or-later
// The pause close-up's Saria (coop_local_pause_saria.h, the pouch manager's own CoopPouchSaria_<Age>): her BODY as
// her in-play puppet's. Credit: ChaoticSPARTAN1.
//
// Her pouch actor is not retargeted: it plays Link's own Player_Pouch animations straight onto her skeleton, bone by
// name. On an adult save those carry adult Link's bone offsets, half as long again as hers (thigh 0.371 against
// 0.242, forearm 0.245 against 0.139, hips 0.906 against 0.599: saria-tools/skel.py), on her own slim mesh at its own
// size: long and lanky (round PD6, sariapause-adult.png). Her in-play adult look (CoopPose's retarget, the look
// chosen 2026-11-15) is another figure:
//   - the source's bone offsets divided by 1.25 and the whole actor drawn 1.25 x 0.94 bigger (wider body, a little
//     shorter than the man she copies);
//   - the hips at the source's own height, divided the same way;
//   - the head 0.82 and the eyes 0.78 written as local scales (the game's update does not use them: her puppet's
//     Head and eyeballs carry the scale-is-one flag bits, and its world matrices in play show 1.175 on the head as
//     on every bone, Coop/ocarina-sim/dumps/adult-saria*.txt; the same holds in the close-up, round AP1);
//   - the bind correction where adult Link's bind and hers differ (clavicles 10 degrees, legs 5);
//   - her back and arm mounts held where Link's are, her hair's root at her own bind.
//
// So the close-up takes the SAME code: CoopPose::PauseBodyOf reads what Link's animation left on her bones, as the
// retarget reads player 2's Link, and passes it through the retarget's own writer (WriteMapped, the one her in-play
// puppet is written with, its own switches and numbers). A later change to her in-play look is the close-up's too.
// Her face is not touched here (coop_pause_face.h and the face retarget own it); only her eyeballs' scale is.
//
// Here: what that needs and the unit tests can build with no emulator code. The switches, and the Tracker, which
// tells the animation's values on her skeleton from the ones written by us: the source is read off the very bones
// that are written, in several places of a frame (the puppet step, and the game's skeleton update: wrap 22), so a
// value written by us must never be taken for the animation's and mapped again.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace CoopPauseBody {

// How her bigger draw (CoopPose::DrawScaleFor: 1.25 x 0.94 for an adult's proportions) is put on the close-up:
//   root   her Root bone's world matrix scaled in the game's skeleton update (wrap 22), before the update builds
//          every other bone's from it: the whole figure about her feet, exactly what the scaled actor matrix gives
//          her in-play puppet (whose Root's world matrix carries the 1.175). The default.
//   none   not at all (the same proportions, the whole figure 1.175 times smaller).
// Not possible otherwise (round AP1): the pouch manager writes her actor's matrix itself every frame (a scale written
// there never draws), and a bone's local scale is not passed down (segment scale compensation: a scale on Skl_Root
// with the hips' offset only lifted her off the floor).
enum class Draw : std::uint8_t { root, none };

struct Switches {
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_BODY: unset, 1, on, adult: an adult save's close-up (the default); all: a
    // kid's too (her own offsets, the hips by her own hip height, as her in-play kid); 0, off, link: never, Link's
    // pouch animation as it is (round PD6).
    bool on = true;
    bool kid = false;
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_BODY_DRAW: root (default), none.
    Draw draw = Draw::root;
    // Steady (round M16b: the adult's close-up jumped for a tenth of a second every 2.5 to 4.5 s, the whole figure
    // dropping, the head turning). LICHII_COOP_LOCAL_P2_PAUSE_SARIA_BODY_STEADY, read by TakeSteady: unset, 1, on,
    // steady: restore (the launch's default); all: restore and noscale; noscale: that alone; 0, off, jumpy: neither
    // (as round M16b). A Switches{} has neither: the body exactly as first delivered.
    //   restore   our values are on her bones only while the game's update builds her world matrices from them: the
    //             update's after call puts the animation's own values back, and the puppet step writes nothing. So
    //             whatever the game's animation makes from the bones it finds (a blend out of the pose held on them
    //             when its Wait loops or changes) is made from its own values, never from ours. A value made from
    //             ours is neither the animation's nor what we wrote: the Tracker takes it for new and it is mapped a
    //             second time (the offsets divided twice: limbs 0.8 long, the hips down; the bind correction twice).
    //   noscale   her Head's and eyeballs' scales are left as the animation has them (the retarget's 0.82 / 0.78 draw
    //             nothing in play or here, see the top). A test's second part, off unless asked.
    bool restore = false;
    bool noscale = false;
    // The debug file only (face / noface): her own face on or off at run time, as
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_FACE=0 does for a whole launch (the manager reads it, the body does not).
    bool noface = false;
    // One word of either variable, or of the debug file: off / 0 / link, on / 1 / adult, all, root, none; steady,
    // jumpy, restore, norestore, noscale, scale; face, noface. Anything else is ignored.
    void Take(std::string_view word);
    // LICHII_COOP_LOCAL_P2_PAUSE_SARIA_BODY_STEADY (see above). Unset or any other word: restore.
    void TakeSteady(const char* value);
    // Every word of `text` (blanks, commas or new lines between them).
    void TakeAll(std::string_view text);
    static Switches From(const char* body, const char* draw);
    std::string Name() const;
    bool operator==(const Switches&) const = default;
};

// A bone's local transform, the three parts the game keeps (rotation rows as stored: three of 4 floats).
struct Parts {
    std::array<float, 12> rows{};
    std::array<float, 3> t{};
    std::array<float, 3> s{1, 1, 1};
};
namespace part {
inline constexpr std::uint8_t kRows = 1, kT = 2, kS = 4;
}

// Which values on her skeleton are the animation's and which are ours. Per bone and part: a value that is exactly
// what was last written stands for the source it was made from; any other value is the animation's new one.
class Tracker {
public:
    void Reset(std::size_t bones);
    std::size_t Size() const { return source_.size(); }
    // The skeleton as read now. True when any part is new (or nothing was written yet): there is something to map.
    bool See(const std::vector<Parts>& now);
    // The skeleton as the animation left it (after See).
    const std::vector<Parts>& Source() const { return source_; }
    // `out`: the mapped skeleton. Which parts differ from `now` and so are to be written; all of `out` is kept as
    // what is on the skeleton once they are.
    struct Change {
        std::uint16_t bone = 0;
        std::uint8_t parts = 0;
    };
    std::vector<Change> Wrote(const std::vector<Parts>& now, const std::vector<Parts>& out);
    // The parts on the skeleton now that are ours, with the animation's value for each: to take our writes off again
    // (a switch turned at run time). `now` as read.
    std::vector<Change> Ours(const std::vector<Parts>& now) const;

private:
    std::vector<Parts> source_, wrote_;
    bool have_ = false;
};

// A bone's world matrix as the game's skeleton keeps it: 4 rows of 4 (p' = p * M): three axes, then the place.
using World = std::array<float, 16>;
// The bigger draw on her Root's world matrix: every axis at length `draw`, whatever its length was (set again in
// each update over whatever the game put there: it never grows), the place kept. Not a matrix (an axis of no
// length): left as it is.
World RootAtDraw(const World& root, float draw);
// Whether a bone's world matrix has the draw in it (its first axis' length, within 2 percent).
bool HasDraw(const World& bone, float draw);
// A bone's world matrix the update built without the draw (its range held the Root, or the Root was written after
// us): scaled about the Root's place, as if built from the scaled Root.
World BoneAtDraw(const World& bone, const World& root, float draw);

}  // namespace CoopPauseBody
