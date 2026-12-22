// SPDX-License-Identifier: GPL-3.0-or-later
// Full-body pose copy for puppets (docs/puppet.md, "Pose").
//
// Each game frame, on the game's calc thread (the puppet cave's SVC), the
// local Link's skeleton is read: every bone's local transform as the game's
// animation left it. The network thread sends the bones that move as
// PLAYER_POSE at most kSendHz times a second. A received pose is kept per
// player; each frame the newest two are blended and written onto that
// player's puppet skeleton.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <map>
#include <vector>

#include "coop/protocol/messages.hpp"
#include "coop_pause_body.h"

namespace coop::net {
class Client;
struct Event;
}  // namespace coop::net

namespace CoopPuppet {
class Guest;
}

namespace CoopPose {

using Quat = std::array<float, 4>;  // x, y, z, w
using Vec3 = std::array<float, 3>;
using Rows = std::array<float, 9>;  // 3x3 rotation as the game stores it, rows

// Read from the running game with the emulator's debug server (2026-11-09,
// Kakariko, child): see docs/puppet.md, Pose.
namespace addr {
// Actor -> skeleton object: read a pointer at each offset in turn. The model
// object sits inline at +0x120 of the fourth, its skeleton pointer at +0x20.
inline constexpr std::array<std::uint64_t, 5> kSkeletonPath{0x270, 0x8, 0x18, 0x18, 0x140};
inline constexpr std::uint64_t kModelResource = 0x120;  // of the fourth: "FMDL"
inline constexpr std::uint64_t kModelName = 0x8;  // FMDL: pointer to u16 length + chars
inline constexpr std::uint64_t kBoneCount = 0x48;       // u16 in the skeleton object
inline constexpr std::uint64_t kLocalArray = 0x18;      // pointer to the local transforms
inline constexpr std::uint64_t kLocalStride = 0x60;
// One local transform: u32 flags (bits 23 to 30 change with the pose),
// scale (3 floats at +0x10), rotation (3 rows of 4 floats at +0x20, the 4th
// of each 0) and translation (3 floats at +0x50).
inline constexpr std::uint32_t kFlagShift = 23;
inline constexpr std::uint32_t kFlagMask = 0xffu << kFlagShift;
}  // namespace addr

inline constexpr std::size_t kMaxBones = 512;
// Link's pose goes 15 times a second (30 before the 16-player work); the
// receiver's Track blends the last two, so it still plays smooth.
inline constexpr int kSendHz = 15;
// At most this many of Link's bones go in one pose (about 300 move). First up
// to kRefreshBones of those unsent for kBoneRefreshMs or longer, oldest first
// (a lost or thinned pose, a late joiner: every bone goes again within about
// kBoneRefreshMs + 300 / kRefreshBones sends, ~3 s), then the ones changed most
// since they were last sent. The receiver keeps the rest from its newest pose
// (Track::Fill).
// About 48 x 18 bytes x 15/s = 13 KB/s per player, where every moving bone at
// 30/s was about 160 KB/s.
inline constexpr std::size_t kMaxSendBones = 48;
// Face bones (coop_face.h: Face_Root's subtree and the ears, no helper bones) have a tier of their own, over and
// above kMaxSendBones: up to kFaceSendBones of those that changed most, so a blink or a word is not starved by a
// running body (a blink is 15 frames; the lips' small turns lost to the limbs' big ones). Only face bones that
// move take it: about 16 x 18 bytes x 15/s = 4 KB/s more while the face moves, nothing while it is still.
// LICHII_COOP_FACE_SEND=0: no tier (as before); LICHII_COOP_FACE_SEND_BONES=<n>: another size (0 to 48).
inline constexpr std::size_t kFaceSendBones = 16;
inline constexpr std::uint64_t kBoneRefreshMs = 500;
inline constexpr std::size_t kRefreshBones = 8;
// A bone is changed once a packed part moved more than this (in the packed
// units: 1/32767 of a quaternion part, 1/kPoseUnit of a translation or scale).
inline constexpr int kBoneStep = 8;
// A part counts as moving once it differs from the first read by more than this.
inline constexpr float kMoved = 1e-4f;

// Held pieces (issue 158). The pieces in a Link's hands have skeletons of
// their own that the game animates apart from Link's: the slingshot's band
// pulled back with a seed in it, then let go when it shoots; the bow's string.
// The puppet's copy of the piece is not animated by anyone, so it stayed
// pulled back after the shot. Each piece out in a hand slot below (the
// EquipmentUser's hand slots: 1 SubWeapon, 2 ThirdWeapon, 3 Bow, 5 Tool,
// 6 SubTool; not the sword or shield) is sent as a PLAYER_POSE of its own
// skeleton, every bone, and written onto the piece of that skeleton in the
// puppet's hands. No new message: the skeleton id tells the poses apart.
inline constexpr std::array<std::uint32_t, 5> kPieceSlots{1, 2, 3, 5, 6};
inline constexpr std::uint32_t kMaxPieceBones = 64;      // bigger: not sent
inline constexpr std::uint64_t kPieceRefreshMs = 250;    // an unchanged piece, again
inline constexpr std::uint64_t kTrackForgetMs = 5000;    // a skeleton not heard from
inline constexpr std::size_t kMaxTracks = 8;             // skeletons kept per player

// One bone of a pose: the parts that move.
struct BonePose {
    std::uint16_t bone = 0;
    std::uint8_t flags = 0;
    std::optional<Quat> rotation;
    std::optional<Vec3> translation;
    std::optional<Vec3> scale;
};

struct Pose {
    std::uint32_t skeleton = 0;
    std::vector<BonePose> bones;  // increasing bone order
};

Quat RowsToQuat(const Rows& m);  // normalised, w >= 0
Rows QuatToRows(const Quat& q);  // q normalised first; identity if it is 0
std::array<std::int16_t, 4> Pack(const Quat& q);
Quat Unpack(const std::array<std::int16_t, 4>& q);
std::array<std::int16_t, 3> PackUnit(const Vec3& v);  // scaled by protocol::kPoseUnit
Vec3 UnpackUnit(const std::array<std::int16_t, 3>& v);
// Shortest-path normalised lerp from a to b; t in [0, 1].
Quat Nlerp(const Quat& a, const Quat& b, float t);

// A skeleton's id, sent with every pose: the bone count in the low 9 bits and
// a hash of the model's name ("Player_Child", "Player_Adult") above it, so a
// puppet applies only a pose of its own model.
std::uint32_t SkeletonId(std::uint32_t bone_count, std::string_view model_name);
std::uint32_t BoneCountOf(std::uint32_t skeleton);
// The name of the actor's model ("Player_Child", "Player_Adult") when it has
// a skeleton and an FMDL model resource; nothing when not (yet).
std::optional<std::string> ModelNameOf(CoopPuppet::Guest& guest, std::uint64_t actor);

// The newest poses of one remote player, and the blend shown now.
class Track {
public:
    void Push(Pose pose, std::uint64_t now_ms);
    // The pose to show at now_ms: shown one interval behind, the last two
    // blended, so a 30 Hz stream plays smooth at 60 frames a second.
    std::optional<Pose> At(std::uint64_t now_ms) const;
    std::uint64_t last_ms() const { return newest_ms_; }
    // `pose` (some bones of this track's skeleton: the sender sends only those
    // that changed most) with the bones it lacks taken from the newest pose.
    Pose Fill(Pose pose) const;

private:
    std::optional<Pose> older_;
    std::optional<Pose> newest_;
    std::uint64_t older_ms_ = 0;
    std::uint64_t newest_ms_ = 0;
};

// The sender's side of kMaxSendBones: which of a full pose's bones to send now.
class BonePicker {
public:
    // `full`: every moving bone, increasing order. Returns at most `budget`
    // of them, increasing order, and remembers them as sent at now_ms.
    // `face` (may be null): per bone, whether it is in the face tier, which takes up to `face_budget` more.
    std::vector<coop::protocol::PoseBone> Pick(std::uint32_t skeleton,
                                               const std::vector<coop::protocol::PoseBone>& full,
                                               std::uint64_t now_ms,
                                               std::size_t budget = kMaxSendBones,
                                               const std::vector<char>* face = nullptr,
                                               std::size_t face_budget = 0);
    // How far `now` is from `then`, in packed units; a part come or gone is far.
    static int Change(const coop::protocol::PoseBone& then, const coop::protocol::PoseBone& now);

private:
    struct Sent {
        coop::protocol::PoseBone bone;
        std::uint64_t ms = 0;
    };
    std::uint32_t skeleton_ = 0;
    std::map<std::uint16_t, Sent> sent_;
};

// The local player's actor, as coop::host::PlayerReader finds it; 0 none.
std::uint64_t FindPlayer(CoopPuppet::Guest& guest, std::uint64_t main_base);

// Calc thread: copy every bone's local transform of `from`'s skeleton onto
// `to`'s, when both skeletons are found and have the same bone count. For
// the fairies: the local Navi's wing beat onto each puppet's Navi, whose own
// actor plays no animation. `note` (may be null) gets both models and bone
// counts, or why nothing was copied.
bool CopySkeleton(CoopPuppet::Guest& guest, std::uint64_t from, std::uint64_t to,
                  std::string* note);

// Calc thread, once a frame: read the local player's skeleton and write the
// shown pose onto each live puppet. puppets: (player number, actor); the
// debug puppet (number 0) copies the local player's own pose. sources: (player
// number, actor) for a puppet driven by a Player of this game (local split's
// Saria, coop_local_saria.h): that Player's own pose and held pieces, this frame.
void OnCalcFrame(CoopPuppet::Guest& guest, std::uint64_t main_base,
                 const std::vector<std::pair<std::uint8_t, std::uint64_t>>& puppets,
                 std::uint64_t now_ms,
                 const std::vector<std::pair<std::uint8_t, std::uint64_t>>& sources = {});
// Network thread: send the newest local pose when it is time.
void Send(coop::net::Client& client, std::uint64_t now_ms);
// What Send sends now: Link's pose, then each held piece that changed (or
// every kPieceRefreshMs while it holds still). Empty when it is not time.
std::vector<coop::protocol::PlayerPose> TakeOutgoing(std::uint64_t server_now_us,
                                                     std::uint64_t now_ms);
// Network thread: keep a received PLAYER_POSE.
void OnEvent(const coop::net::Event& event, std::uint64_t now_ms);
void Receive(const coop::protocol::PlayerPose& pose, std::uint64_t now_ms);
// LICHII_COOP_DEBUG_POSE=1: a line a second with bone counts and rates.
// The pose copy wins over the AS commands: a puppet whose poses arrive plays
// no AS command of its own (see Drives). LICHII_COOP_POSE_AS=1 (as_too) plays
// them as well, as before the pose copy.
void SetLog(std::function<void(const std::string&)> log, bool debug, bool as_too = false);
// Calc thread: whether the pose copy drives this player's puppet now (poses
// arrived in the last kFreshMs), so the director plays no AS command on it.
bool Drives(std::uint8_t number, std::uint64_t now_ms);
inline constexpr std::uint64_t kFreshMs = 1000;

// Wrap 22 (Hookshot patch 0023), after the game copied a physics pose over a skeleton's local transforms (object:
// the copy's x0, bones first..end): an other-model puppet's retargeted pose is written back on. Any game thread.
void AfterSkeletonCopy(std::uint64_t object, int first, int end,
                       const std::function<bool(std::uint64_t, void*, std::size_t)>& read,
                       const std::function<bool(std::uint64_t, const void*, std::size_t)>& write);

// Calc thread (the same actor as KeepOwnBindOf below, which is this with her hair alone): her own face too
// (coop_pause_face.h). hair: Hair_Root kept at her bind (false: left to the animation). face: her own face on her
// face bones (null: left to the animation), moved on while `menu` (a menu is open); `adult`: the save's age she was
// made for, `adult_look`: her head and eyes scaled as the adult Saria's in play. Returns her skeleton's local array
// (0: not done); ForgetOwnBindOf forgets it.
struct PauseFaceIn {
    bool menu = false;
    bool adult = false;
    bool adult_look = true;
    std::uint64_t now_ms = 0;
};
std::uint64_t KeepOwnFaceOf(CoopPuppet::Guest& guest, std::uint64_t actor, bool hair, const PauseFaceIn* face);

// Calc thread (the pause close-up's Saria made by the game's pouch manager, coop_local_pause_saria.h): her own bind on
// the own-bind bones (Hair_Root) of `actor`, written now and again after each physics copy (wrap 22), as the
// retarget's KeepOwnBind does for a puppet: her pouch actor plays Link's Player_Pouch animations, which name Hair_Root
// (her hair upside down over her face, round PD5). Returns her skeleton's local array (0: not done). Forget: no
// longer (her actor gone; its local array may be another's next).
std::uint64_t KeepOwnBindOf(CoopPuppet::Guest& guest, std::uint64_t actor);
void ForgetOwnBindOf(std::uint64_t local);

// Calc thread (the same actor, coop_pause_body.h): her body as her in-play puppet's. What Link's pouch animation left
// on her bones is read as the retarget reads player 2's Link (the source skeleton: `link_actor`, the game's own
// close-up of this age) and written through the retarget's own writer: the adult proportions, the bind correction,
// the head's and eyes' scale, the hips, the mounts; and the bigger draw, on her Root's world matrix in the update
// (CoopPauseBody::Draw). Done now and again in each of the game's skeleton updates of hers (wrap 22), where the
// animation's values of the frame are. `local` 0: nothing done (off,
// no skeleton, or a kid's close-up without `sw.kid` and without her mask bone: coop_saria_mask.h). Forget: her actor is gone.
struct PauseBody {
    std::uint64_t local = 0;      // her skeleton's local array while it is mapped
    bool made = false;            // this call made the map (a new actor): worth a log line
    bool adult = false;           // the adult look (an adult source, LICHII_COOP_PROPORTIONS not own)
    std::size_t mapped = 0, corrected = 0;   // bones mapped by name, of those with a bind correction
    float draw = 1.0f;            // the bigger draw (DrawScaleFor)
    unsigned times = 0, in_update = 0;   // times the animation's values were mapped, of those in the game's update
    unsigned root_sized = 0, bones_sized = 0;   // times her Root's world matrix got the draw, bones scaled after an update
    int first = 0, end = 0;       // the update's ranges seen so far: the lowest first bone, the highest end
    unsigned restored = 0;        // updates after which the animation's values were put back (Switches::restore)
    bool mask_only = false;       // (coop_saria_mask.h) a kid's close-up: her body Link's animation, only her mask bone
                                  // (Head_2) held on her head; `local` set, `times` = the times it was written
};
PauseBody PauseBodyOf(CoopPuppet::Guest& guest, std::uint64_t actor, std::uint64_t link_actor,
                      const CoopPauseBody::Switches& sw);
void ForgetPauseBodyOf(std::uint64_t local);

// Wrap 22 after the update: how the puppet is drawn turned (its Root's world matrix) against the actor's own turn;
// the next AfterSkeletonCopy turns the Root by the difference (a model with a physics body).
void AfterSkeletonUpdate(std::uint64_t object, int first, int end,
                         const std::function<bool(std::uint64_t, void*, std::size_t)>& read);

// Calc thread, once a frame per puppet: whether its Ocarina is in its hand (CoopOcarina::HandBind held). While it is,
// an other-model puppet's head is bowed to the Ocarina (Link's look IK, which his pose arrives without).
void SetOcarinaPlaying(std::uint64_t actor, bool playing);
// Calc thread, once a frame per puppet: whether this puppet is riding tandem behind player 1 on Epona. While true,
// both arms use two-bone IK so the passenger's hands rest naturally on the rider's hips.
void SetTandemRide(std::uint64_t actor, bool riding);

// The Ocarina's placing (coop_pose.cpp, OcarinaToMouth), maths form (column vectors, q * v * q^-1):
// - the rotation turning direction a toward b, f of the way and at most max_rad;
Quat OcarinaArc(const Vec3& a, const Vec3& b, float f, float max_rad);
// - a two-bone IK: the world turns of the upper bone (about root) and then of the lower (about the joint as moved)
//   that bring end to target, bending in the plane the joint is in now; out of reach it stretches toward it (false);
bool TwoBoneIk(const Vec3& root, const Vec3& joint, const Vec3& end, const Vec3& target, Quat& upper, Quat& lower);
// - the Ocarina's world rotation against a head (its face forward and its up): its tube (+y) rising by rise radians
//   back into the mouth, its body (+x) level across, on the side the rotation now has it;
Quat OcarinaFrame(const Vec3& forward, const Vec3& up, const Quat& now, float rise);
// - the Ocarina's world rotation kept as the source holds it against the head: the hand's rotation against the head
//   before the bow (head_before), turned with the head as it is now (the placing's default; LICHII_COOP_OCARINA_FRAME
//   =level: OcarinaFrame). Whatever the Ocarina model's own axes are, it is drawn against her head as it is against his.
Quat OcarinaHold(const Quat& head_now, const Quat& head_before, const Quat& hand);

// A held item's actor pose (+0x31c position, +0x328 rotation rows) that draws it on a bone of its owner as the game
// draws Link's: the bone's world matrix (a skeleton world array entry, rows: p' = p * M, 16 floats; the arrays are
// kept against a moved origin, the owner's actor position minus its Root's world place) as an actor's place and rows
// (the actor's rows are the world matrix's columns). Checked against the game's own (Link's Ocarina, round 2).
struct HeldPose {
    Vec3 position{};
    std::array<float, 9> rows{};
};
HeldPose HeldItemPose(const std::array<float, 16>& bone_world, const Vec3& owner_position, const Vec3& owner_root_world);
Vec3 RotateBy(const Quat& q, const Vec3& v);

// How much bigger an other-model puppet is drawn (adult proportions: Saria at an adult Link's size), for its actor's
// matrix (Director::Pose). 1 for every other actor.
float DrawScaleFor(std::uint64_t actor);

// (coop_local_gear.h) An actor's skeleton for a reader outside the pose copy: its local array (a key that lasts as
// long as the skeleton), its world array (16 floats a bone, rows: p' = p * M; 0: none), its bone count and its
// model's name. Nothing when the actor has no model skeleton. And the bones of that skeleton with these names, in
// the names' order (-1: no such bone), read from its FSKL resource.
struct SkeletonView {
    std::uint64_t local = 0, world = 0;
    std::uint32_t count = 0;
    std::string model;
};
std::optional<SkeletonView> SkeletonViewOf(CoopPuppet::Guest& guest, std::uint64_t actor);
std::vector<int> BoneIndicesOf(CoopPuppet::Guest& guest, std::uint64_t actor, const std::vector<std::string>& names);

}  // namespace CoopPose
