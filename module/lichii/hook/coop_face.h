// SPDX-License-Identifier: GPL-3.0-or-later
// A face of another model on a puppet (Saria, PLAN-saria-face.md): the other player's Link's face bones, as his
// animations left them, turned into the puppet's own.
//
// Link's face is a skeleton face: about 60 bones under Face_Root (eyelids, brows, lips, cheeks, smile lines, chin,
// nose, teeth, tongue) and the eyeballs, moved by his face animations (Face_*, Ocarina_*_Face_*, EyeScroll_*, the
// Voice_* mouth shapes) and by the face tracks of his body animations. The pose copy (coop_pose.h) already sends
// those bones; the body retarget leaves them out. Saria's face has the same bones by name, hung differently (no
// Head_2 or Mouth_Root), turned differently at bind (child Link's eyelid roots 71 to 79 degrees from hers) and a few
// millimetres apart, so locals are not copied: each of her bones is measured against its anchor (its nearest mapped
// ancestor, or the face's frame: Head_2 for Link, Head for her) and makes the turn and move from its bind there that
// Link's bone makes from his, turned into her anchor's frame, the move scaled by the faces' size.
//
// Eyelids. When the two faces' eyes open about as wide (child Link and Saria) the lids go bone by bone as above.
// When they do not (adult Link's eyes open 42 degrees of eyeball, hers 52), his lids close by moving their edge bones
// up to 15 mm, which on her rounder eyes went through the eyeball (offline render, 2026-11-15); then each of her lid
// roots swings round her eyeball as far, for her opening, as his lid's edge swings round his.
//
// Her own lids (LidMode::own, the default when the puppet pack has her poses: PLAN-saria-face.md section 10). Bone by
// bone and swing shut her eyes with his eyes' slant (child: her closed line 5 degrees off her own) and left an iris
// sliver. With her own poses (LidPoses, made from the player's game files at pack build, coop_face.txt beside
// coop_puppet.json; never in this repository) each of her lid bones goes from her open bind toward her own closed pose
// (her lids shut, her own closed line) by how far his eye is shut: the gap up his face between his upper and lower
// lids' edge bones, from his bind's (0) to his own shut pose's (1). (Not the angle between the edges about his eye:
// his squeezed hurt face, shut with no iris showing, keeps 31 of his 49 degrees there, its gap past his shut pose's.) Angry lids (LICHII_COOP_FACE_ANGRY_LIDS, default off): her
// own angry face's lids (her lower lids up, a squint; her upper lids get no inner-corner-down angle there), by how far
// her brows dropped (kAngryLidsDropMm: all of it) times the knob, under the closing (shut is shut).
//
// Ph_* bones are the model's helper bones (the lids following the eyeballs, the brows): held at their bind on
// Link's side and never written on hers, where her own helper bones (the puppet keeps her HelperBoneList) drive them.
//
// Brow tilt (LICHII_COOP_FACE_BROW_TILT). Link's brows rest in a 20-degree V, inner end low; his battle face mostly
// drops them (4 to 5 mm) and turns them only 1 or 2 degrees more. Hers rest level, so the same drop alone showed no
// expression (offline sheet face-brows-v3). With the tilt, each of her brows (Eyebrow_In/_Mid/_Out of a side) also
// turns, square to her face, about a point halfway between its middle and outer bones, by kBrowTiltDegPerMm per
// millimetre its bones dropped on average (at most kBrowTiltMaxDeg): dropped brows (battle, effort, pain) frown with
// the inner end low, raised ones lift it, as her own angry and surprised faces do; a brow his face already tilts
// (worry) barely moves on average and keeps his tilt.
//
// Her own resting face and expressions (coop_face_own.h, local split's player 2 only: SetOwn). Her bind is not her
// resting face (her own Face_Def_Normal_Wait starts 32 of her face bones away from it), and Link's rest is his bind, so
// his rest gave her bind: the flat model-sheet face. With her rest (LICHII_COOP_FACE_REST, default on) everything
// above starts from her resting face in place of her bind: the turns and moves his bones make from his bind are made
// from her rest, her lids close from her resting lids. Her own expressions (LICHII_COOP_FACE_MODE=own, default
// delta: ChaoticSPARTAN1 picked the soft brows and mouth on a sheet, so this waits for his look): her brows are no longer his
// moves at 0.7 plus the tilt, her face goes from her rest toward her own angry face by how far his brows dropped
// (kExprDropMm: all of it), toward her surprised face by how far they rose (kExprRiseMm), toward her hurt face when
// his eyes are also shut; his mouth's moves (speech, shouts) still go on top, his eyes' turns as before.
//
// No emulator code: the unit tests build it. Quaternions here are the maths' rotations; the game keeps a local's
// rows transposed (coop_pose.cpp, WriteMapped), so its quaternion is the conjugate.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CoopFaceOwn {
struct Data;
}

namespace CoopFace {

using Quat = std::array<float, 4>;  // x, y, z, w
using Vec3 = std::array<float, 3>;

// A bone at bind: its local turn and offset under its parent (parents come first, as in an FSKL).
struct Bone {
    std::string name;
    int parent = -1;
    Vec3 t{};
    Quat q{0, 0, 0, 1};
};

// A source bone's local now; a part it lacks is taken at its bind.
struct Local {
    std::optional<Quat> q;
    std::optional<Vec3> t;
    std::optional<Vec3> s;
};

// Groups of face bones, each with its own off switch and gain (Settings).
enum class Group : std::uint8_t { lids_up, lids_down, eyes, brows, ears, mouth, other };
inline constexpr std::size_t kGroups = 7;
Group GroupOf(std::string_view name);
std::string_view GroupName(Group g);
bool IsHelper(std::string_view name);   // Ph_*

// The face: Face_Root's subtree and the ears. FaceMask: per bone, whether it is a face bone the animations move
// (not a helper), for the sender (coop_pose.h, BonePicker's face tier).
std::vector<char> FaceSet(const std::vector<Bone>& bones);
std::vector<char> FaceMask(const std::vector<Bone>& bones);

enum class LidMode : std::uint8_t { automatic, bones, swing, own };
std::string_view LidModeName(LidMode m);

// Her own lid poses (coop_face.txt, puppet_pack.saria_face.pack_poses): her lids' opening at bind (degrees, to tell
// her skeleton), each Link's lids' opening at bind (degrees, to tell him) and their gap shut (mm), her lid bones'
// locals closed and angry.
struct LidPoses {
    struct Local {
        std::string bone;
        Quat q{0, 0, 0, 1};
        Vec3 t{};
    };
    float open = 0.0f;
    std::vector<std::pair<float, float>> sources;   // (his lids' opening at bind (deg), their gap shut (mm))
    std::vector<Local> closed, angry;
};
std::optional<LidPoses> ParseLidPoses(std::string_view text);   // (nullopt: no open line or no closed bone)
// The pack's poses for every Map made after (coop_puppet_config.cpp sets them from the pack; nullopt: none).
void SetPackLidPoses(std::optional<LidPoses> poses);
inline constexpr float kPoseMatchDeg = 1.5f;      // (a pose file fits a skeleton whose openings match within this)
inline constexpr float kAngryLidsDropMm = 2.0f;
// (his iris is gone 95% of the way from his bind's lid gap to his shut pose's: offline renders of both Links; her
// lids are shut from there)
inline constexpr float kLidShutAt = 0.95f;

// ChaoticSPARTAN1's pick (2026-11-16, sheet face-battle-ab-offline-v2): the brows and mouth at 0.7 of Link's ("soft").
inline constexpr float kSoftGain = 0.7f;
inline constexpr float kBrowTiltDegPerMm = 6.0f;
inline constexpr float kBrowTiltMaxDeg = 16.0f;
inline constexpr float kBrowTiltPivot = 0.5f;   // (the turn's centre: from the middle bone (0) toward the outer (1))

// Settings{} is the map alone (every gain 1, no tilt); SettingsFrom gives the game's defaults (soft, tilt 1).
struct Settings {
    bool on = true;
    std::array<bool, kGroups> group_on{true, true, true, true, true, true, true};
    // gain per group (1: as his), on both the turn and the move: a brow is mostly moved (Link's scowl moves his
    // brow bones 4 to 9 mm and turns them 1 to 10 degrees), so a gain on the turn alone barely softened it.
    std::array<float, kGroups> gain{1, 1, 1, 1, 1, 1, 1};
    float move = 1.0f;                                       // gain on the moves (times the size ratio)
    LidMode lids = LidMode::automatic;
    float brow_tilt = 0.0f;                                  // the brow tilt's gain (0: none)
    float angry_lids = 0.0f;                                 // her own angry lids' gain (own lids; 0: none)
    bool rest = true;                                        // her own resting face under it all (SetOwn; else her bind)
    bool own_expr = false;                                   // her own expressions in place of his brows' moves (SetOwn)
};
inline constexpr float kExprDropMm = 4.0f;   // (his battle face drops his brows 4 to 5 mm)
inline constexpr float kExprRiseMm = 3.0f;
// From the environment (`env`: getenv or a test's table):
//   LICHII_COOP_FACE=0                  off: her face is left as it is (before this, her bind)
//   LICHII_COOP_FACE_OFF=mouth,ears     groups left alone: lids (both), lids_up, lids_down, eyes, brows, ears, mouth
//   LICHII_COOP_FACE_LIDS=bones|swing   the eyelids' way across (default: the map's own choice)
//   LICHII_COOP_FACE_LID_GAIN=1.1       more (or less) of the lids' motion; _BROW_GAIN, _MOUTH_GAIN, _EYE_GAIN alike
//                                       (default 1; brows and mouth 0.7, kSoftGain)
//   LICHII_COOP_FACE_MOVE=1             gain on the moves
//   LICHII_COOP_FACE_BROW_TILT=1        the brow tilt's gain (default 1; 0: none, the brows only as his move them)
//   LICHII_COOP_FACE_LIDS=own           her own closed pose by his closing (the default with the pack's poses)
//   LICHII_COOP_FACE_ANGRY_LIDS=0.7     her own angry lids' gain (default 0: off; 0.7 = soft)
//   LICHII_COOP_FACE_REST=0             her bind under it all, as before her own resting face
//   LICHII_COOP_FACE_MODE=own           her own expressions (default delta: his brows' and mouth's moves)
// Gains outside [0, 2] are ignored.
Settings SettingsFrom(const std::function<const char*(const char*)>& env);
Settings SettingsFromEnv();   // (the process environment, read once)

// One of her bones to write: its local turn and offset under its parent, and its scale.
struct Write {
    int bone = -1;
    Quat q{0, 0, 0, 1};
    Vec3 t{};
    Vec3 s{1, 1, 1};
};

class Map {
public:
    Map() = default;
    // src: the source's skeleton (Link's), dst: the puppet's (Saria's).
    Map(const std::vector<Bone>& src, const std::vector<Bone>& dst);

    bool Empty() const { return pairs_.empty(); }
    std::size_t Mapped() const { return pairs_.size(); }
    float SizeRatio() const { return ratio_; }
    float LidRatio() const { return lid_ratio_; }
    bool Brows() const { return brows_[0].ok || brows_[1].ok; }   // (the brow tilt has brows to turn)
    LidMode Lids() const { return lid_mode_; }       // bones, swing or own
    // Her own lid poses (true: taken; the lids then go own): only when they are this puppet's and name this source.
    bool SetLidPoses(const LidPoses& poses);
    bool OwnLids() const { return own_ok_; }
    bool AngryLids() const { return own_angry_; }
    // Her own resting face and expressions (true: taken): only when they are this puppet's (her lids' opening).
    bool SetOwn(const CoopFaceOwn::Data& own);
    bool OwnRest() const { return has_rest_; }
    bool OwnExpressions() const { return has_expr_; }
    // (own expressions) how far toward her angry, surprised and hurt faces the last Apply went (0 to 1 each)
    std::array<float, 3> LastExpression() const { return last_expr_; }
    // The model's up in each face's frame at bind (the frame: Head_2 when the face hangs under one, else Head).
    Vec3 PuppetUp() const { return up_; }
    Vec3 SourceUp() const { return src_up_; }
    float SourceOpening() const { return src_eyes_.ok ? src_eyes_.Opening() : 0.0f;  }   // radians
    float PuppetOpening() const { return dst_eyes_.ok ? dst_eyes_.Opening() : 0.0f; }
    const std::vector<std::string>& Missing() const { return missing_; }   // her face bones with no match
    int SourceOf(int dst) const { return dst >= 0 && static_cast<std::size_t>(dst) < pair_of_.size() ? pair_of_[dst] : -1; }

    // src_local(i): the source's bone i now, or null (at its bind). Her face bones to write, in bone order.
    std::vector<Write> Apply(const std::function<const Local*(int)>& src_local, const Settings& s) const;

private:
    struct Rel {
        Quat q{0, 0, 0, 1};
        Vec3 p{};
    };
    struct Lid {
        int root = -1, edge = -1;
        Vec3 v{};          // the edge from the eye's centre, at bind
        float sign = 1.0f; // closing: about the eyes' axis by this sign
    };
    struct Eye {
        Vec3 centre{};
        float span = 0.0f; // the opening between the lids' edges (radians)
        Lid up, down;
    };
    struct Brow {
        bool ok = false;
        int in = -1, mid = -1, out = -1;
        Vec3 along{};      // inner end to outer end, square to her face's up (the frame's space)
    };
    struct Own {           // (own lids) a lid bone's local, or its pose
        bool on = false;
        Quat q{0, 0, 0, 1};
        Vec3 t{};
    };
    struct Tilt {
        bool on = false;
        Vec3 pivot{};
        Quat q{0, 0, 0, 1};
    };
    struct Eyes {
        bool ok = false;
        Vec3 axis{};       // the eyes' line (Eyeball_Root_L - _R)
        std::array<Eye, 2> eye{};
        float Opening() const { return (eye[0].span + eye[1].span) / 2; }
    };

    static Eyes FindEyes(const std::vector<Bone>& bones, const std::vector<Rel>& bind);
    static std::vector<Rel> Worlds(const std::vector<Bone>& bones, const std::vector<char>& member,
                                   const std::function<Rel(int)>& local);
    int Anchor(int d, const Settings& s) const;
    bool Writes(int d, const Settings& s) const;
    // One pass over her face bones (the brow tilt runs a second with `tilt`); fills `next`, her bones' new worlds.
    // `base`: her bones where his rest puts them (her bind, her rest, or her rest gone toward an expression), with
    // their worlds and scales; `direct`: bones written as the base has them (her own expression's brows).
    struct Base {
        const std::vector<Bone>* bones = nullptr;
        const std::vector<Rel>* worlds = nullptr;
        const std::vector<Vec3>* scale = nullptr;   // (null: all 1)
        const std::vector<char>* direct = nullptr;  // (null: none)
    };
    std::vector<Write> Pass(const std::function<const Local*(int)>& src_local, const std::vector<Rel>& now,
                            const Settings& s, const std::vector<char>& swing, const std::vector<Quat>& swing_q,
                            const std::vector<Tilt>& tilt, const std::vector<Own>& own, const Base& base,
                            std::vector<Rel>& next) const;
    // (own lids) per eye, how far his eye is shut (0 to 1); her lid bones' locals for it and `mood` (angry lids)
    std::array<float, 2> Closing(const std::vector<Rel>& now) const;
    float LidGap(const std::vector<Rel>& worlds, std::size_t eye) const;   // (his, metres, up his face)
    std::vector<Own> OwnLocals(const std::array<float, 2>& closing, float mood, const Settings& s,
                               const std::vector<Bone>& base) const;
    float BrowDropMm(const std::vector<Rel>& next, const std::vector<Rel>& base) const;
    float SourceBrowDropMm(const std::vector<Rel>& now) const;   // (his brows, down his face, from his bind)

    std::vector<Bone> src_, dst_;
    std::vector<char> src_face_, dst_face_;
    std::vector<int> pair_of_;            // per puppet bone: the source bone, -1 none
    std::vector<std::pair<int, int>> pairs_;
    std::vector<Group> dst_group_;
    std::vector<Rel> src_bind_, dst_bind_;
    std::vector<std::string> missing_;
    Eyes src_eyes_, dst_eyes_;
    Vec3 up_{0, 1, 0};                    // the model's up in her face's frame, at bind
    std::array<Brow, 2> brows_{};
    LidMode lid_mode_old_ = LidMode::bones;   // (without her own poses)
    bool own_ok_ = false, own_angry_ = false;
    float src_shut_ = 0.0f;                   // his lids' gap shut (metres)
    Vec3 src_up_{0, 1, 0};                    // the model's up in his face's frame, at bind
    std::vector<Own> closed_, angry_;         // per puppet bone
    float ratio_ = 1.0f, lid_ratio_ = 1.0f;
    LidMode lid_mode_ = LidMode::bones;
    // (her own face, SetOwn) her bones at her rest, their worlds and scales; her expressions per puppet bone
    bool has_rest_ = false, has_expr_ = false;
    std::vector<Bone> rest_;
    std::vector<Rel> rest_w_;
    std::vector<Vec3> rest_s_;
    struct Expr {
        bool on = false;
        Quat q{0, 0, 0, 1};
        Vec3 t{}, s{1, 1, 1};
    };
    std::array<std::vector<Expr>, 3> expr_;   // angry, surprise, hurt
    mutable std::array<float, 3> last_expr_{};
};

}  // namespace CoopFace
