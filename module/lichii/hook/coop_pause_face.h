// SPDX-License-Identifier: GPL-3.0-or-later
// The pause close-up's Saria (coop_local_pause_saria.h, the pouch manager's own CoopPouchSaria_<Age>): her own face.
//
// Her pouch actor is not retargeted. It plays Link's own Player_Pouch animation set (romfs AS/Player_Pouch.root.asb:
// Wait, Wait_Sword, Pouch_Turn_L/_R, Pouch_Equip_*, Mask_Change_*, Boots_Change and the faces Face_Default,
// Face_Blink, Face_Eye_Random, all from Player_<Age>_0x_Animation) straight onto her skeleton, bone by name. Every
// one of those names Link's face bones with Link's locals (the body sets too: 277 bones child, 295 adult), and her
// face has the same names hung and turned differently (coop_face.h): against child Link's her upper lids are bound 79
// to 95 degrees apart and up to 5 cm off, her lower lids 32 to 71 degrees, brows 6 to 13, lips and smile lines 5 to 15
// (hers hang from Face_Root, his from Mouth_Root), eye sockets 9 mm (measured from the game files, saria-tools/skel.py
// against the animations' base values). Round PD6 showed it once her hair was right: lashes smeared over her temple,
// lidless eyes, the mouth pulled down.
//
// So her face bones are hers, every frame (Face, below), and what they show is her own face, alive, the way the
// game's close-up keeps Link's alive (coop_face_own.h, Idle): her own resting face (her Face_Def_Normal_Wait; her
// bind is the flat model-sheet face, 32 of her face bones off her rest), her own wait over it, her own blink
// (Face_Def_Normal_Blink) every 60 frames as the close-up's Link blinks, and now and then one of her own random
// waits (Face_Def_Wait_Random_A / _B). All from her own animations in the player's game files (coop_face_own.txt in
// the puppet pack); without that file her face keeps her bind, still.
//
// The adult. In play the adult Saria's head is drawn 0.82 and her eyes 0.78 (coop_pose.cpp, kAdultHead / kAdultEye,
// ChaoticSPARTAN1 2026-11-15); the close-up showed her whole child-size head on the adult's frame (round PD6). The same two
// scales go on her Head (its scale only: Link's animation keeps turning it) and her eyeballs.
//
// Not kept: her helper bones (Ph_*: her own HelperBoneList drives them, the pack keeps it) and her body (Link's pose
// and bone lengths there are the look wanted: the pouch stance, the adult's proportions).
//
// No emulator code: the unit tests build it.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "coop_face.h"
#include "coop_face_own.h"

namespace CoopPauseFace {

// LICHII_COOP_LOCAL_P2_PAUSE_SARIA_FACE:
//   unset, 1, on, own   own: her resting face, her wait, her blink and her random waits (the default)
//   blink               blink: her resting face, her wait and her blink (no random waits)
//   rest                rest: her resting face, held still
//   bind                face: her model's bind, held still (the first fix; also what the levels above fall back to
//                       when the puppet pack has no coop_face_own.txt)
//   eyes                face_eyes_free: her bind, but her eyeballs (Eyeball_L/_R, not their sockets) are left to
//                       Link's animation. A look test only: her lids do not follow them.
//   0, off, link        hair: only Hair_Root (as round PD6: Link's face pose on her face)
enum class Keep : unsigned char { hair, face, face_eyes_free, rest, blink, own };
Keep KeepFrom(const char* value);
const char* KeepName(Keep keep);

inline constexpr const char* kHairRoot = "Hair_Root";

// The bones (indices into `bones`, ascending) that are hers and not Link's animation's: Hair_Root and her face. A
// skeleton without Face_Root gives at most Hair_Root, so another model's pouch actor is left as it was.
std::vector<int> OwnBindBones(const std::vector<CoopFace::Bone>& bones, Keep keep);

// One of her bones to write this frame. q: the maths' rotation (coop_face.h); the game's rows are its transpose.
struct BoneWrite {
    int bone = -1;
    bool local = true;     // rotation and offset written (false: the scale only, the animation's turn kept)
    bool scale = true;     // scale written (false: left, her eyeballs' on a child or when the adult's look is off)
    CoopFace::Quat q{0, 0, 0, 1};
    CoopFace::Vec3 t{};
    CoopFace::Vec3 s{1, 1, 1};
};

class Face {
public:
    Face() = default;
    // bind: her skeleton. own: the pack's file (null: none). head, eye: the adult's scales (1: none, the child).
    Face(const std::vector<CoopFace::Bone>& bind, Keep keep, std::shared_ptr<const CoopFaceOwn::Data> own,
         float head = 1.0f, float eye = 1.0f, std::function<float()> random = {});
    bool Empty() const { return writes_.empty(); }
    Keep Does() const { return keep_; }               // (what it does: lower than asked without the file's parts)
    std::size_t FaceBones() const { return face_bones_; }
    // Her bones now. `seconds` since the last call move her face on when `animate` (a menu is open).
    const std::vector<BoneWrite>& Step(float seconds, bool animate);
    std::string Describe() const;                     // (one log line's text)
    std::string Now() const;                          // (a debug line: what plays, its frame, the blink's frame)

private:
    Keep keep_ = Keep::hair;
    CoopFaceOwn::Idle idle_;
    std::vector<int> from_idle_;    // per write: the idle's bone, -1 none
    std::vector<BoneWrite> writes_, bind_;
    std::size_t face_bones_ = 0;
    float head_ = 1.0f, eye_ = 1.0f;
};

}  // namespace CoopPauseFace
