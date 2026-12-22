// SPDX-License-Identifier: GPL-3.0-or-later
// Saria's own face (coop_face_own.txt beside coop_face.txt in the puppet pack, made from the player's game files by
// tools/puppet_pack/saria_face_own.py; never in this repository): her resting face, her own expressions and her own
// face animations, each a frame (or a run of frames) of one of her own skeletal animations.
//
// Why. Her model's bind is not her resting face: her own Face_Def_Normal_Wait starts 32 of her 57 face bones away
// from it (lower lids' middles 13 to 16 degrees up, lip corners 2 to 3 mm up and out: her soft smile; the bind is the
// flat model-sheet mouth). Link's Face_Default is his bind, so "Link at rest" used to give "Saria at bind". And the
// pause close-up's Saria (coop_pause_face.h) had no face of her own at all: Link's pouch animations wrote his locals
// on her rig, and holding her bind there left her frozen while Link's close-up blinks.
//
// What the file has (all her locals: rotation x y z w in the maths' form, offset in metres, scale):
//   open <deg>                    her lids' opening at bind (to tell her skeleton, as coop_face.txt)
//   rest <bone> q t s             Face_Def_Normal_Wait, frame 0
//   pose <name> <bone> q t s      angry (Face_Def_Angry_Wait), surprise (Face_Def_Surprise_Wait), hurt (Face_Damage)
//   clip <name> <frames> <fps> <loop>, bone <i> <bone>, at <frame>, k <i> q t s
//                                 wait (Face_Def_Normal_Wait), blink (Face_Def_Normal_Blink), random_a / random_b
//                                 (Face_Def_Wait_Random_A / _B), sampled: frames between two samples are blended
//
// Idle: her face while she stands in the pause close-up, the way the game's own close-up runs Link's (romfs
// AS/Player_Pouch.root.asb: Face_Default for 60 frames, then Face_Blink, again; for one age a stretch of
// Face_Eye_Random in place of Face_Default now and then). Hers: her wait, her blink over it every 60 frames, and now
// and then one of her two random waits (which blink by themselves) in place of the wait.
//
// No emulator code: the unit tests build it.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_face.h"

namespace CoopFaceOwn {

using CoopFace::Quat;
using CoopFace::Vec3;

struct Local {
    Quat q{0, 0, 0, 1};
    Vec3 t{};
    Vec3 s{1, 1, 1};
};
Local Blend(const Local& a, const Local& b, float t);   // (a at 0, b at 1)

struct Named {
    std::string bone;
    Local l;
};

struct Clip {
    std::string name;
    float frames = 0.0f;
    float fps = 30.0f;
    bool loop = false;
    std::vector<std::string> bones;
    std::vector<float> at;                     // the samples' frames, rising
    std::vector<std::vector<Local>> samples;   // per sample, per bone
    // Its bones at `frame` (a looping clip wraps, another holds its ends). `out` is sized to bones.
    void At(float frame, std::vector<Local>& out) const;
};

struct Data {
    float open = 0.0f;
    std::vector<Named> rest;
    std::map<std::string, std::vector<Named>, std::less<>> poses;
    std::map<std::string, Clip, std::less<>> clips;
    const Clip* ClipNamed(std::string_view name) const;
    const std::vector<Named>* PoseNamed(std::string_view name) const;
};
// (nullopt: no open line or no rest bone. A clip with a short sample or no sample is dropped.)
std::optional<Data> Parse(std::string_view text);

// The pack's (null: none). SetPackLoader (coop_puppet_config.cpp, once): how to read it, run at the first Pack() and
// never before, so a game that never asks (the normal co-op game: no local player 2) reads and keeps nothing.
void SetPack(std::shared_ptr<const Data> data);
void SetPackLoader(std::function<std::shared_ptr<const Data>()> loader);
std::shared_ptr<const Data> Pack();

enum class Level : unsigned char { rest, blink, own };   // her resting face held, + wait and blink, + random waits

inline constexpr float kBlinkEveryFrames = 60.0f;   // (the game's close-up: Face_Default's 60 frames, then the blink)
inline constexpr float kFadeFrames = 8.0f;          // (from one of her waits into another)
inline constexpr float kRandomChance = 0.25f;       // (after a blink: one of her random waits next)
inline constexpr float kBlinkIn = 1.0f, kBlinkOut = 2.0f;   // (frames: her lids from the wait's into the blink's)

class Idle {
public:
    Idle() = default;
    // random: a number in [0, 1) each call (the tests' own; empty: a fixed sequence).
    Idle(std::shared_ptr<const Data> data, Level level, std::function<float()> random = {});
    bool Ok() const { return data_ != nullptr; }
    Level Does() const { return level_; }             // (lower than asked when the file lacks a clip)
    const std::vector<Named>& Bones() const;          // the bones of Now(), in order (the file's rest bones)
    void Advance(float seconds);
    const std::vector<Local>& Now() const { return now_; }
    std::string_view Playing() const;                 // "rest", "wait", "random_a", "random_b"
    float Frame() const { return frame_; }
    float Blink() const { return blink_; }            // the blink's frame, below 0: none

private:
    struct Track {   // a clip and where its bones are among the rest bones
        const Clip* clip = nullptr;
        std::vector<int> to;
        std::vector<char> lid;
    };
    Track TrackOf(std::string_view name) const;
    void Compose();
    float Random();

    std::shared_ptr<const Data> data_;
    Level level_ = Level::rest;
    std::function<float()> random_;
    std::uint32_t seed_ = 0x2545f491u;
    Track wait_, blink_clip_, random_a_, random_b_;
    enum class Base : unsigned char { none, wait, random_a, random_b };
    Base base_ = Base::none;   // (what plays under the blink; not a pointer: an Idle is copied and moved)
    const Track* BaseTrack() const {
        return base_ == Base::wait ? &wait_ : base_ == Base::random_a ? &random_a_ : base_ == Base::random_b ? &random_b_ : nullptr;
    }
    float frame_ = 0.0f, blink_ = -1.0f, since_blink_ = 0.0f, fade_ = 0.0f;
    bool next_b_ = false;
    std::vector<Local> now_, from_, blink0_;
    mutable std::vector<Local> scratch_;
};

}  // namespace CoopFaceOwn
