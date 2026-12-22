// SPDX-License-Identifier: GPL-3.0-or-later
// The pose copy (coop_pose.h). No emulator header, so the unit tests build it.
#include "coop_pose.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>

#include "coop/net/client.hpp"
#include "coop/protocol/messages.hpp"
#include "coop_face.h"
#include "coop_face_own.h"
#include "coop_local_piece_pose.h"
#include "coop_local_tandem.h"
#include "coop_ocarina.h"
#include "coop_pause_face.h"
#include "coop_puppet.h"
#include "coop_saria_mask.h"

namespace CoopPose {

namespace proto = coop::protocol;

// ------------------------------------------------------------------ math

namespace {

Quat Normalised(Quat q) {
    const float n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(n > 1e-6f) || !std::isfinite(n)) {
        return {0, 0, 0, 1};
    }
    for (float& v : q) {
        v /= n;
    }
    return q;
}

std::int16_t ToS16(float v, float scale) {
    return static_cast<std::int16_t>(std::lround(std::clamp(v * scale, -32767.0f, 32767.0f)));
}

}  // namespace

// The column-vector convention (v' = M v). Which way the game means its rows
// does not matter: QuatToRows gives back exactly what RowsToQuat was given.
Quat RowsToQuat(const Rows& m) {
    const float m00 = m[0], m01 = m[1], m02 = m[2];
    const float m10 = m[3], m11 = m[4], m12 = m[5];
    const float m20 = m[6], m21 = m[7], m22 = m[8];
    Quat q{};
    const float trace = m00 + m11 + m22;
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s};
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q = {0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q = {(m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s};
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q = {(m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s};
    }
    q = Normalised(q);
    if (q[3] < 0.0f) {
        for (float& v : q) {
            v = -v;
        }
    }
    return q;
}

Rows QuatToRows(const Quat& in) {
    const Quat q = Normalised(in);
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    return {1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),
            2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
            2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y)};
}

std::array<std::int16_t, 4> Pack(const Quat& in) {
    const Quat q = Normalised(in);
    return {ToS16(q[0], 32767.0f), ToS16(q[1], 32767.0f), ToS16(q[2], 32767.0f),
            ToS16(q[3], 32767.0f)};
}

Quat Unpack(const std::array<std::int16_t, 4>& in) {
    return Normalised({in[0] / 32767.0f, in[1] / 32767.0f, in[2] / 32767.0f, in[3] / 32767.0f});
}

std::array<std::int16_t, 3> PackUnit(const Vec3& v) {
    return {ToS16(v[0], proto::kPoseUnit), ToS16(v[1], proto::kPoseUnit),
            ToS16(v[2], proto::kPoseUnit)};
}

Vec3 UnpackUnit(const std::array<std::int16_t, 3>& v) {
    return {v[0] / proto::kPoseUnit, v[1] / proto::kPoseUnit, v[2] / proto::kPoseUnit};
}

Quat Nlerp(const Quat& a, const Quat& b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    const float sign = dot < 0.0f ? -1.0f : 1.0f;
    Quat q{};
    for (std::size_t i = 0; i < 4; ++i) {
        q[i] = a[i] * (1.0f - t) + sign * b[i] * t;
    }
    return Normalised(q);
}

std::uint32_t SkeletonId(std::uint32_t bone_count, std::string_view model_name) {
    std::uint32_t hash = 2166136261u;  // FNV-1a
    for (const char c : model_name) {
        hash = (hash ^ static_cast<std::uint8_t>(c)) * 16777619u;
    }
    return (bone_count & 0x1ffu) | (hash << 9);
}

std::uint32_t BoneCountOf(std::uint32_t skeleton) {
    return skeleton & 0x1ffu;
}

namespace {

bool SameBones(const Pose& a, const Pose& b) {
    if (a.skeleton != b.skeleton || a.bones.size() != b.bones.size()) return false;
    for (std::size_t i = 0; i < a.bones.size(); ++i) {
        const BonePose& x = a.bones[i];
        const BonePose& y = b.bones[i];
        if (x.bone != y.bone || x.rotation.has_value() != y.rotation.has_value() ||
            x.translation.has_value() != y.translation.has_value() ||
            x.scale.has_value() != y.scale.has_value()) {
            return false;
        }
    }
    return true;
}

Vec3 Lerp(const Vec3& a, const Vec3& b, float t) {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

}  // namespace

void Track::Push(Pose pose, std::uint64_t now_ms) {
    if (newest_ && SameBones(*newest_, pose)) {
        older_ = std::move(newest_);
        older_ms_ = newest_ms_;
    } else {
        older_.reset();
    }
    newest_ = std::move(pose);
    newest_ms_ = now_ms;
}

Pose Track::Fill(Pose pose) const {
    if (!newest_ || newest_->skeleton != pose.skeleton) return pose;
    std::vector<BonePose> merged;
    merged.reserve(std::max(pose.bones.size(), newest_->bones.size()));
    std::size_t i = 0, j = 0;
    const auto& old = newest_->bones;
    while (i < pose.bones.size() || j < old.size()) {
        if (j == old.size() || (i < pose.bones.size() && pose.bones[i].bone <= old[j].bone)) {
            if (j < old.size() && pose.bones[i].bone == old[j].bone) ++j;
            merged.push_back(std::move(pose.bones[i++]));
        } else {
            merged.push_back(old[j++]);
        }
    }
    pose.bones = std::move(merged);
    return pose;
}

int BonePicker::Change(const proto::PoseBone& then, const proto::PoseBone& now) {
    constexpr int kFar = 1 << 20;
    int most = 0;
    auto part = [&](const auto& a, const auto& b) {
        if (a.has_value() != b.has_value()) {
            most = kFar;
            return;
        }
        if (!a) return;
        for (std::size_t k = 0; k < a->size(); ++k) {
            most = std::max(most, std::abs(int{(*a)[k]} - int{(*b)[k]}));
        }
    };
    part(then.rotation, now.rotation);
    part(then.translation, now.translation);
    part(then.scale, now.scale);
    if (then.flags != now.flags) most = std::max(most, kBoneStep + 1);
    return most;
}

std::vector<proto::PoseBone> BonePicker::Pick(std::uint32_t skeleton,
                                              const std::vector<proto::PoseBone>& full,
                                              std::uint64_t now_ms, std::size_t budget,
                                              const std::vector<char>* face, std::size_t face_budget) {
    if (skeleton != skeleton_) {
        skeleton_ = skeleton;
        sent_.clear();
    }
    // Two tiers. Refresh: up to kRefreshBones of the bones unsent for
    // kBoneRefreshMs, oldest first, whatever they changed: a big limb motion
    // never starves them. Then the rest by the change in packed units plus a
    // unit per millisecond of age; a bone never sent before any change.
    struct Wanted {
        std::int64_t priority;
        std::size_t index;
    };
    std::vector<Wanted> wanted, aged;
    wanted.reserve(full.size());
    for (std::size_t i = 0; i < full.size(); ++i) {
        const auto it = sent_.find(full[i].bone);
        if (it == sent_.end()) {
            wanted.push_back({std::int64_t{1} << 40, i});
            continue;
        }
        const std::uint64_t age = now_ms - std::min(now_ms, it->second.ms);
        const int change = Change(it->second.bone, full[i]);
        const std::int64_t priority = change + static_cast<std::int64_t>(age);
        if (age >= kBoneRefreshMs) {
            aged.push_back({static_cast<std::int64_t>(age), i});
            wanted.push_back({priority, i});  // also in the change tier, below
        } else if (change > kBoneStep) {
            wanted.push_back({priority, i});
        }
    }
    const auto first = [](const Wanted& a, const Wanted& b) {
        return a.priority != b.priority ? a.priority > b.priority : a.index < b.index;
    };
    // The face tier (kFaceSendBones): face bones that changed, most first, over and above the budget.
    std::vector<Wanted> faced;
    if (face != nullptr && face_budget > 0) {
        for (const Wanted& w : wanted) {
            const std::size_t b = full[w.index].bone;
            if (b >= face->size() || !(*face)[b]) continue;
            // (moved since sent, or never sent: a still face's refresh stays in the refresh tier)
            const auto it = sent_.find(full[w.index].bone);
            if (it != sent_.end() && Change(it->second.bone, full[w.index]) <= kBoneStep) continue;
            faced.push_back(w);
        }
        const std::size_t n = std::min(face_budget, faced.size());
        std::partial_sort(faced.begin(), faced.begin() + static_cast<std::ptrdiff_t>(n), faced.end(), first);
        faced.resize(n);
        std::vector<bool> taken(full.size(), false);
        for (const Wanted& w : faced) taken[w.index] = true;
        std::erase_if(wanted, [&](const Wanted& w) { return taken[w.index]; });
        std::erase_if(aged, [&](const Wanted& w) { return taken[w.index]; });
    }
    const std::size_t refresh = std::min({kRefreshBones, budget, aged.size()});
    std::partial_sort(aged.begin(), aged.begin() + static_cast<std::ptrdiff_t>(refresh),
                      aged.end(), first);
    aged.resize(refresh);
    if (refresh > 0) {
        std::vector<bool> taken(full.size(), false);
        for (const Wanted& w : aged) taken[w.index] = true;
        std::erase_if(wanted, [&](const Wanted& w) { return taken[w.index]; });
        budget -= refresh;
    }
    if (wanted.size() > budget) {
        std::nth_element(wanted.begin(), wanted.begin() + static_cast<std::ptrdiff_t>(budget),
                         wanted.end(), [](const Wanted& a, const Wanted& b) {
                             return a.priority != b.priority ? a.priority > b.priority
                                                             : a.index < b.index;
                         });
        wanted.resize(budget);
    }
    wanted.insert(wanted.end(), aged.begin(), aged.end());
    wanted.insert(wanted.end(), faced.begin(), faced.end());
    std::sort(wanted.begin(), wanted.end(),
              [](const Wanted& a, const Wanted& b) { return a.index < b.index; });
    std::vector<proto::PoseBone> out;
    out.reserve(wanted.size());
    for (const Wanted& w : wanted) {
        out.push_back(full[w.index]);
        sent_[full[w.index].bone] = {full[w.index], now_ms};
    }
    // Bones that stopped moving on our side are no longer in `full`: forget them.
    std::erase_if(sent_, [&](const auto& kv) {
        return !std::binary_search(full.begin(), full.end(), kv.second.bone,
                                   [](const proto::PoseBone& a, const proto::PoseBone& b) {
                                       return a.bone < b.bone;
                                   });
    });
    return out;
}

std::optional<Pose> Track::At(std::uint64_t now_ms) const {
    if (!newest_) {
        return std::nullopt;
    }
    if (!older_ || newest_ms_ <= older_ms_) {
        return newest_;
    }
    // older shows at newest_ms, newest one interval later.
    const float span = static_cast<float>(newest_ms_ - older_ms_);
    const float t = static_cast<float>(now_ms - std::min(now_ms, newest_ms_)) / span;
    if (t >= 1.0f) {
        return newest_;
    }
    Pose out = *newest_;
    for (std::size_t i = 0; i < out.bones.size(); ++i) {
        BonePose& b = out.bones[i];
        const BonePose& o = older_->bones[i];
        if (b.rotation) b.rotation = Nlerp(*o.rotation, *b.rotation, t);
        if (b.translation) b.translation = Lerp(*o.translation, *b.translation, t);
        if (b.scale) b.scale = Lerp(*o.scale, *b.scale, t);
        if (t < 0.5f) b.flags = o.flags;
    }
    return out;
}

// ------------------------------------------------------------------ the game side

namespace {

template <typename T>
bool ReadValue(CoopPuppet::Guest& guest, std::uint64_t at, T& out) {
    return at != 0 && guest.Read(at, &out, sizeof(T));
}

struct LocalMtx {
    std::uint32_t flags;
    std::uint32_t unused[3];
    float scale[4];
    float rows[12];  // three rows of 4, the 4th of each 0
    float translation[4];
};
static_assert(sizeof(LocalMtx) == addr::kLocalStride);

Rows RowsOf(const LocalMtx& b) {
    return {b.rows[0], b.rows[1], b.rows[2], b.rows[4], b.rows[5],
            b.rows[6], b.rows[8], b.rows[9], b.rows[10]};
}

struct Skeleton {
    std::uint64_t object = 0;  // the skeleton object (its first word: the FSKL resource)
    std::uint64_t local = 0;
    std::uint32_t count = 0;
    std::string model;  // "Player_Child", "Player_Adult"
};

// Actor -> its skeleton's local transform array, checking the model is one.
std::optional<Skeleton> FindSkeleton(CoopPuppet::Guest& guest, std::uint64_t actor) {
    std::uint64_t at = actor;
    std::uint64_t holder = 0;  // the struct the model object sits in
    for (std::size_t i = 0; i < addr::kSkeletonPath.size(); ++i) {
        if (i + 1 == addr::kSkeletonPath.size()) holder = at;
        if (!ReadValue(guest, at + addr::kSkeletonPath[i], at) || at == 0) {
            return std::nullopt;
        }
    }
    std::uint64_t resource = 0;
    char magic[4]{};
    if (!ReadValue(guest, holder + addr::kModelResource, resource) ||
        !guest.Read(resource, magic, sizeof(magic)) || std::memcmp(magic, "FMDL", 4) != 0) {
        return std::nullopt;
    }
    Skeleton s;
    std::uint16_t count = 0;
    if (!ReadValue(guest, at + addr::kBoneCount, count) ||
        !ReadValue(guest, at + addr::kLocalArray, s.local) || s.local == 0 || count == 0 ||
        count > kMaxBones) {
        return std::nullopt;
    }
    s.count = count;
    s.object = at;
    std::uint64_t name = 0;
    std::uint16_t length = 0;
    char text[64]{};
    if (ReadValue(guest, resource + addr::kModelName, name) && ReadValue(guest, name, length) &&
        length > 0 && length < sizeof(text) && guest.Read(name + 2, text, length)) {
        s.model.assign(text, length);
    }
    return s;
}

}  // namespace

std::optional<std::string> ModelNameOf(CoopPuppet::Guest& guest, std::uint64_t actor) {
    if (actor == 0) {
        return std::nullopt;
    }
    const auto s = FindSkeleton(guest, actor);
    if (!s || s->model.empty()) {
        return std::nullopt;
    }
    return s->model;
}

// The local player's actor, as coop::host::PlayerReader finds it (addresses.hpp).
std::uint64_t FindPlayer(CoopPuppet::Guest& guest, std::uint64_t main_base) {
    std::uint64_t scene = 0, table = 0, array = 0, manager = 0, must = 0;
    std::uint32_t count = 0;
    if (!ReadValue(guest, main_base + 0x4e97648, scene) || !ReadValue(guest, scene + 0x1f0, table) ||
        !ReadValue(guest, table + 0x50, count) || count < 0x10 ||
        !ReadValue(guest, table + 0x58, array) || !ReadValue(guest, array + 0x78, manager) ||
        !ReadValue(guest, manager + 0x30, must) || must == 0) {
        return 0;
    }
    for (const std::uint64_t link_at : {0x40, 0x50}) {
        std::uint64_t link = 0, holder = 0, actor = 0;
        std::uint32_t id = 0, holder_id = 0, state = 0;
        if (ReadValue(guest, manager + link_at, link) && ReadValue(guest, link + 0x10, id) &&
            id != 0xffffffffu && ReadValue(guest, link + 0x8, holder) &&
            ReadValue(guest, holder + 0x48, holder_id) && holder_id == id &&
            ReadValue(guest, holder + 0x40, actor) && ReadValue(guest, actor + 0x2c, state) &&
            state == 4) {
            return actor;
        }
    }
    return 0;
}

bool CopySkeleton(CoopPuppet::Guest& guest, std::uint64_t from, std::uint64_t to,
                  std::string* note) {
    const auto a = FindSkeleton(guest, from);
    const auto b = FindSkeleton(guest, to);
    if (!a || !b) {
        if (note) *note = !a ? "no skeleton on the source" : "no skeleton on the target";
        return false;
    }
    if (note) {
        *note = a->model + " " + std::to_string(a->count) + " bones -> " + b->model + " " +
                std::to_string(b->count) + " bones";
    }
    if (a->count != b->count) return false;
    std::vector<LocalMtx> bones(a->count);
    const std::size_t size = bones.size() * sizeof(LocalMtx);
    if (!guest.Read(a->local, bones.data(), size)) return false;
    for (const LocalMtx& m : bones) {
        if (!std::isfinite(m.rows[0]) || !std::isfinite(m.translation[0])) return false;
    }
    return guest.Write(b->local, bones.data(), size);
}

namespace {

bool Moved(const float* a, const float* b, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
        if (std::fabs(a[i] - b[i]) > kMoved) return true;
    }
    return false;
}

struct Written {
    std::uint64_t actor = 0;
    std::uint64_t local = 0;
    std::uint16_t bone = 0;
    float rows[12]{};
};

// Retargeting (Saria, docs/puppet.md "Other models"): a pose of one skeleton written onto a puppet of another by
// bone name. Both skeletons' names and bind translations are read from their FSKL resources in the game's memory.
struct BindBone {
    std::string name;
    Vec3 t{};
    Quat q{0, 0, 0, 1};      // local bind rotation
    int parent = -1;
    Quat wq{0, 0, 0, 1};     // world (model space) bind rotation
};
Quat QMul(const Quat& a, const Quat& b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
Quat QInv(const Quat& q) { return {-q[0], -q[1], -q[2], q[3]}; }
Quat EulerXYZ(float x, float y, float z) {   // (R = Rz * Ry * Rx, as the game's FSKL euler bones)
    const Quat qx{std::sin(x / 2), 0, 0, std::cos(x / 2)}, qy{0, std::sin(y / 2), 0, std::cos(y / 2)},
        qz{0, 0, std::sin(z / 2), std::cos(z / 2)};
    return QMul(qz, QMul(qy, qx));
}
namespace fskl {
inline constexpr std::uint64_t kBoneArray = 0x10;   // FSKL: pointer to the bones
inline constexpr std::uint64_t kBoneStride = 88;
inline constexpr std::uint64_t kBoneName = 0x0;     // pointer to u16 length + chars
inline constexpr std::uint64_t kBoneTranslation = 0x4c;
inline constexpr std::uint64_t kBoneParent = 0x22;      // i16
inline constexpr std::uint64_t kBoneFlags = 0x2c;       // u32: bits 12-14 == 1, the rotation is euler xyz
inline constexpr std::uint64_t kBoneRotation = 0x3c;    // 4 floats
}  // namespace fskl

std::vector<BindBone> ReadBind(CoopPuppet::Guest& guest, const Skeleton& skel) {
    std::vector<BindBone> out;
    std::uint64_t res = 0, bones = 0;
    char magic[4]{};
    if (!ReadValue(guest, skel.object, res) || res == 0 || !guest.Read(res, magic, 4) ||
        std::memcmp(magic, "FSKL", 4) != 0 || !ReadValue(guest, res + fskl::kBoneArray, bones) || bones == 0)
        return out;
    out.resize(skel.count);
    for (std::uint32_t i = 0; i < skel.count; ++i) {
        const std::uint64_t b = bones + fskl::kBoneStride * i;
        std::uint64_t name = 0;
        std::uint16_t length = 0;
        char text[96]{};
        if (ReadValue(guest, b + fskl::kBoneName, name) && ReadValue(guest, name, length) && length > 0 &&
            length < sizeof(text) && guest.Read(name + 2, text, length))
            out[i].name.assign(text, length);
        guest.Read(b + fskl::kBoneTranslation, out[i].t.data(), sizeof(Vec3));
        std::int16_t parent = -1;
        std::uint32_t flags = 0;
        float r[4]{};
        guest.Read(b + fskl::kBoneParent, &parent, 2);
        guest.Read(b + fskl::kBoneFlags, &flags, 4);
        guest.Read(b + fskl::kBoneRotation, r, sizeof(r));
        out[i].parent = parent;
        out[i].q = ((flags >> 12) & 7) == 1 ? EulerXYZ(r[0], r[1], r[2]) : Quat{r[0], r[1], r[2], r[3]};
    }
    for (std::uint32_t i = 0; i < skel.count; ++i) {   // (parents come before their children in an FSKL)
        const int p = out[i].parent;
        out[i].wq = p >= 0 && static_cast<std::uint32_t>(p) < i ? QMul(out[p].wq, out[i].q) : out[i].q;
    }
    return out;
}

// The bones a retarget writes: the body's (same names, same bind orientations in Link's and Saria's skeletons:
// saria-tools/skel.py). Not the face (other parents and bind angles; the puppet's own face stays), not the hair and
// clothes' physics bones (Ph_*, the game moves them), except the body's corrective helpers.
bool Retargets(std::string_view n) {
    static constexpr std::array<std::string_view, 12> kPrefix{
        "Spine_", "Clavicle_", "Arm_", "Wrist_", "Finger_", "Weapon_", "Leg_", "Ankle_", "Toe_", "Ph_Elbow_",
        "Ph_Wrist_Assist_", "Ph_Arm_1_Assist_"};
    static constexpr std::array<std::string_view, 9> kExact{"Root", "Skl_Root", "Waist", "Neck", "Head", "Pod_B",
                                                            "Ph_Clavicle_Assist_L", "Ph_Clavicle_Assist_R", ""};
    static constexpr std::array<std::string_view, 4> kHelper{"Ph_Ankle_Assist_", "Ph_Calf_", "", ""};
    for (auto e : kExact)
        if (!e.empty() && n == e) return true;
    for (auto p : kPrefix)
        if (n.substr(0, p.size()) == p) return true;
    for (auto p : kHelper)
        if (!p.empty() && n.substr(0, p.size()) == p) return true;
    return false;
}

// The eyes (2026-11-15). The puppet's own face is not retargeted, but its own AS plays Link's animations on it by name
// (the Ocarina's, his blinks): his eyelid turns, made for his eyelid binds, opened her upper lids wide over her eyes
// (a white band above the iris) where his close. Her eyeballs and eyelids take his through the bind correction (their
// turn from the bind as his), with her own offsets (LICHII_COOP_RETARGET_EYES=0: off).
bool RetargetsEye(std::string_view n) {
    static const bool on = [] { const char* e = std::getenv("LICHII_COOP_RETARGET_EYES"); return !(e && *e == '0'); }();
    static constexpr std::array<std::string_view, 12> kEye{
        "Eyeball_L",       "Eyeball_R",       "Eyelid_Up_L",      "Eyelid_Up_R",      "Eyelid_Down_L",    "Eyelid_Down_R",
        "Eyelid_Up_Mid_L", "Eyelid_Up_Mid_R", "Eyelid_Up_Out_L", "Eyelid_Up_Out_R", "Eyelid_Down_Mid_L", "Eyelid_Down_Mid_R"};
    return on && std::find(kEye.begin(), kEye.end(), n) != kEye.end();
}

bool ProportionsWanted() {   // (on unless LICHII_COOP_PROPORTIONS=own)
    static const bool on = [] { const char* e = std::getenv("LICHII_COOP_PROPORTIONS"); return !(e && std::string(e) == "own"); }();
    return on;
}
thread_local bool t_adult_source = false;   // (WriteMapped: this write's source is an adult skeleton)
bool SourceProportions() { return t_adult_source && ProportionsWanted(); }
// The adult-proportion look (2026-11-15, chosen by eye): the body drawn 1.25x for width, the head 0.92 on top of that,
// the eyes 0.9; the arms as the body (1.0)
constexpr float kAdultThick = 1.25f, kAdultHead = 0.82f, kAdultEye = 0.78f, kAdultArm = 1.0f;   // (ChaoticSPARTAN1 2026-11-15: head a little smaller, eyes more adult, less chibi; were 0.86 / 0.85)
// (and the whole figure a little smaller than the man she copies, on every axis: LICHII_COOP_ADULT_SIZE)
constexpr float kAdultSize = 0.94f;   // (head and eyes smaller: "more mature", user 2026-11-15)
std::mutex g_draw_mutex;
std::map<std::uint64_t, float> g_draw_scale;   // actor -> how much bigger it is drawn (Director::Pose)
float EnvScale(const char* name, float fallback) {
    const char* e = std::getenv(name);
    const float v = e ? std::strtof(e, nullptr) : fallback;
    return v > 0.3f && v < 3.0f ? v : fallback;
}
Vec3 Rotate(const Quat& q, const Vec3& v) {   // (q * v * q^-1)
    const Quat p = QMul(QMul(q, Quat{v[0], v[1], v[2], 0.0f}), QInv(q));
    return {p[0], p[1], p[2]};
}

// Link's bones his equipment finds on its wearer (the back mount Pod_A off Spine_2; Ph_ArmStrap off Arm_2_R, where a
// shield's strap goes): a puppet that has them only as renamed spare bones gets them held there (Retarget::Mount).
// Head_2 (coop_saria_outfit.h): the bone every mask is bound to. Saria's pack gives her a stand-in for it (a spare
// leaf renamed, tools: saria_mask_bone.py); held at Link's (his Head_2 sits on his Head, no offset) and sized with
// her head. A puppet with a real Head_2 under its Head (every Link) is not touched, and neither is a Saria from an
// older pack (no such bone). LICHII_COOP_SARIA_MASKS=0: not held. Never held in a run with no local co-op Saria.
constexpr const char* kMountBones[] = {"Pod_A", "Ph_ArmStrap", "Head_2"};

struct Retarget {
    std::vector<std::int16_t> to;   // per source bone: the puppet's bone, -1 none
    // per source bone: q_puppet = pre * q_source * post, with pre = (puppet parent's bind world)^-1 * (source parent's
    // bind world) and post = (source bind world)^-1 * (puppet bind world): the bone turns in the world as the source's
    // does from its bind, where the two skeletons' binds differ (adult Link's shoulders and legs against Saria's)
    std::vector<Quat> pre, post;
    std::size_t corrected = 0;
    // The back mount (sheathed shield and sword): Link's Pod_A hangs off Spine_2; the puppet's model copy has its
    // waist mount renamed Pod_A (saria.py), off Waist. Each write puts it where Link's would be on the puppet.
    // Adult proportions (LICHII_COOP_PROPORTIONS=source, Saria from adult Link): each mapped bone's offset from its
    // parent is the source's own (its bind's, turned by pre into the puppet's parent frame), so the puppet's body has
    // the source's bone lengths and its mesh follows; the head and eyes then scaled (LICHII_COOP_HEAD_SCALE, _EYE_SCALE)
    std::vector<Vec3> src_t;
    int head_dst = -1, eye_l_dst = -1, eye_r_dst = -1;
    int neck_dst = -1, lip_dst = -1, lip_down_dst = -1, weapon_r_dst = -1;   // (the Ocarina at her mouth: OcarinaToMouth)
    int arm2_l_dst = -1, arm2_r_dst = -1, wrist_l_dst = -1, wrist_r_dst = -1;
    int arm_l_dst = -1, arm_r_dst = -1;   // Arm_1_*: thickened (LICHII_COOP_ARM_SCALE), their subtrees kept as long
    std::vector<Vec3> dst_t;
    std::vector<int> dst_parent;
    // Mounts: bones of Link's that his equipment finds on its wearer, which the puppet's model copy has as renamed
    // spare bones under other parents (saria.py: Pod_A, off Waist, for the back mount; Ph_ArmStrap, off a skirt bone,
    // for a shield's strap). Each write puts the mount where Link's would be on the puppet: at the puppet's `follow`
    // bone (Link's parent of it) times Link's bind offset from it, then made local to its real parent.
    struct Mount {
        int dst = -1, follow = -1;
        Vec3 t{};
        Quat q{0, 0, 0, 1};
        std::string name;
    };
    std::vector<Mount> mounts;
    // per source bone: a hand prop bone (Weapon_*), whose offset from the wrist the animations move (child Link's
    // Weapon_R sits on his forearm for the shield and goes to his palm for the Ocarina): it always takes the source's
    // offset, or what the hand holds is not where Link's is (the Ocarina at Saria's chest, 2026-11-15)
    std::vector<char> prop;
    std::vector<char> own_offset;   // per source bone: rotation only, the puppet's own offset kept (the eyes)
    std::string eye_note;           // (the log: each eye bone's bind correction, pre/post degrees)
    int hips_src = -1, hips_dst = -1;
    Vec3 hips_src_bind{}, hips_dst_bind{};
    float ratio = 1.0f;
    std::size_t mapped = 0;
    int probe_dst = -1;   // the puppet's Arm_1_L: the bone the kept/overwritten count looks at
    // Bones of the puppet's own, not retargeted, that Link's animations also name: held at the puppet's bind on every
    // write (FindOwnBindBones, KeepOwnBind)
    struct OwnBind {
        int dst = -1;
        Rows rows{};   // (the bind rotation as the game keeps a local: the mounts' form)
        Vec3 t{};
    };
    std::vector<OwnBind> own_bind;
    // The face (coop_face.h, PLAN-saria-face.md): the source's face bones turned into the puppet's, which the body's
    // map above leaves out (Retargets). Built with the map; empty when either skeleton has no Face_Root. Where it
    // writes an eye bone (LICHII_COOP_FACE on, the bone's group on), the eye retarget (RetargetsEye) leaves it.
    CoopFace::Map face;
};

// Whether the face writes the puppet's bone of this name (one writer per eye bone: FaceWrites or RetargetsEye).
bool FaceWrites(const Retarget& r, const std::string& name, const std::map<std::string, int>& at) {
    const CoopFace::Settings fs = CoopFace::SettingsFromEnv();
    const auto it = at.find(name);
    return fs.on && it != at.end() && r.face.SourceOf(it->second) >= 0 &&
           fs.group_on[static_cast<std::size_t>(CoopFace::GroupOf(name))];
}

// Saria's hair (2026-11-15, "her hair badly broken while she plays the Ocarina"). Her Hair_Root, the bone her hair
// cloth hangs from (SimulMesh_Hair_Front / _Back), is under Head turned 180 degrees about its y against child Link's
// (under Head_2) and 4 cm further up (0.140 against 0.100; saria-tools/skel.py). The retarget never writes it, but
// whenever the puppet's own AS plays one of Link's animations (the Ocarina: Planner::SetOwnAnim -> Director::Animate;
// any animation while no pose drives it) every one of them names Hair_Root (identity, 0.1 up, flag rotate-zero:
// romfs Player_Child_*_Animation, all 277-bone sets), and her hair's anchor is turned upside down with the cloth on
// it. Such bones keep the puppet's own bind. A bone named here that the source's skeleton lacks is left alone.
constexpr const char* kOwnBindBones[] = {"Hair_Root"};

void FindOwnBindBones(Retarget& r, const std::vector<BindBone>& src, const std::vector<BindBone>& dst) {
    for (const char* name : kOwnBindBones) {
        const auto named = [name](const BindBone& b) { return b.name == name; };
        const auto d = std::find_if(dst.begin(), dst.end(), named);
        if (d == dst.end() || std::find_if(src.begin(), src.end(), named) == src.end()) continue;
        Retarget::OwnBind k;
        k.dst = static_cast<int>(d - dst.begin());
        k.rows = QuatToRows(d->q);
        k.t = d->t;
        r.own_bind.push_back(k);
    }
}

Retarget MakeRetarget(const std::vector<BindBone>& src, const std::vector<BindBone>& dst) {
    Retarget r;
    r.to.assign(src.size(), -1);
    r.prop.assign(src.size(), 0);
    r.own_offset.assign(src.size(), 0);
    std::map<std::string, int> at;
    for (std::size_t i = 0; i < dst.size(); ++i) at.emplace(dst[i].name, static_cast<int>(i));
    r.src_t.resize(src.size());
    for (std::size_t i = 0; i < src.size(); ++i) r.src_t[i] = src[i].t;
    r.dst_t.resize(dst.size());
    for (std::size_t i = 0; i < dst.size(); ++i) r.dst_t[i] = dst[i].t;
    r.dst_parent.resize(dst.size());
    for (std::size_t i = 0; i < dst.size(); ++i) {
        r.dst_parent[i] = dst[i].parent;
        if (dst[i].name == "Head") r.head_dst = static_cast<int>(i);
        if (dst[i].name == "Eyeball_L") r.eye_l_dst = static_cast<int>(i);
        if (dst[i].name == "Eyeball_R") r.eye_r_dst = static_cast<int>(i);
        if (dst[i].name == "Arm_1_L") r.arm_l_dst = static_cast<int>(i);
        if (dst[i].name == "Arm_1_R") r.arm_r_dst = static_cast<int>(i);
        if (dst[i].name == "Neck") r.neck_dst = static_cast<int>(i);
        if (dst[i].name == "Lip_Up") r.lip_dst = static_cast<int>(i);
        if (dst[i].name == "Weapon_R") r.weapon_r_dst = static_cast<int>(i);
        if (dst[i].name == "Lip_Down") r.lip_down_dst = static_cast<int>(i);
        if (dst[i].name == "Arm_2_L") r.arm2_l_dst = static_cast<int>(i);
        if (dst[i].name == "Arm_2_R") r.arm2_r_dst = static_cast<int>(i);
        if (dst[i].name == "Wrist_L") r.wrist_l_dst = static_cast<int>(i);
        if (dst[i].name == "Wrist_R") r.wrist_r_dst = static_cast<int>(i);
    }
    for (const char* name : kMountBones) {
        Retarget::Mount m;
        m.name = name;
        const auto d = at.find(name);
        if (d == at.end()) continue;
        if (m.name == CoopSariaOutfit::kMaskBone &&
            !CoopSariaOutfit::HoldsMaskBone(CoopSariaOutfit::TheGear(),
                                            CoopSariaOutfit::LocalSariaSeen().load(std::memory_order_relaxed))) {
            continue;
        }
        m.dst = d->second;
        for (std::size_t i = 0; i < src.size(); ++i) {
            if (src[i].name != name || src[i].parent < 0) continue;
            const auto f = at.find(src[src[i].parent].name);
            if (f == at.end()) break;
            m.follow = f->second;
            m.t = src[i].t;
            m.q = src[i].q;
        }
        // (a real one, under the bone Link's hangs off: mapped as any other)
        if (m.follow < 0 || r.dst_parent[m.dst] == m.follow) continue;
        r.mounts.push_back(m);
    }
    r.pre.assign(src.size(), Quat{0, 0, 0, 1});
    r.post.assign(src.size(), Quat{0, 0, 0, 1});
    {
        const auto bones = [](const std::vector<BindBone>& from) {
            std::vector<CoopFace::Bone> out;
            out.reserve(from.size());
            for (const BindBone& b : from) out.push_back(CoopFace::Bone{b.name, b.parent, b.t, b.q});
            return out;
        };
        r.face = CoopFace::Map(bones(src), bones(dst));
    }
    for (std::size_t i = 0; i < src.size(); ++i) {
        const bool eye = RetargetsEye(src[i].name) && !FaceWrites(r, src[i].name, at);
        if (!Retargets(src[i].name) && !eye) continue;
        const auto it = at.find(src[i].name);
        if (it == at.end()) continue;
        r.to[i] = static_cast<std::int16_t>(it->second);
        ++r.mapped;
        // (and the arm chain: her shoulders sit 1.3 cm lower under her head than child Link's and her upper arms are
        // 2 cm longer, so with her own offsets her hands came to her chest where his reach his mouth)
        static constexpr std::array<std::string_view, 9> kArm{"Clavicle_L", "Clavicle_R", "Arm_1_L", "Arm_1_R",
                                                              "Arm_2_L",    "Arm_2_R",    "Wrist_L", "Wrist_R", ""};
        const bool arm = std::find(kArm.begin(), kArm.end() - 1, std::string_view(src[i].name)) != kArm.end() - 1;
        if (src[i].name.rfind("Weapon_", 0) == 0 || arm) r.prop[i] = 1;
        if (eye) r.own_offset[i] = 1;
        const BindBone& d = dst[it->second];
        const Quat sp = src[i].parent >= 0 ? src[src[i].parent].wq : Quat{0, 0, 0, 1};
        const Quat dp = d.parent >= 0 ? dst[d.parent].wq : Quat{0, 0, 0, 1};
        r.pre[i] = QMul(QInv(dp), sp);
        r.post[i] = QMul(QInv(src[i].wq), d.wq);
        const auto off = [](const Quat& q) { return std::fabs(q[3]) < 0.9998f; };   // (more than about 2 degrees)
        if (off(r.pre[i]) || off(r.post[i])) ++r.corrected;
        if (eye) {
            char note[80];
            std::snprintf(note, sizeof note, " %s %.0f/%.0f", src[i].name.c_str(),
                          2.0f * std::acos(std::min(1.0f, std::fabs(r.pre[i][3]))) * 57.29578f,
                          2.0f * std::acos(std::min(1.0f, std::fabs(r.post[i][3]))) * 57.29578f);
            r.eye_note += note;
        }
        if (src[i].name == "Arm_1_L") r.probe_dst = it->second;
        if (src[i].name == "Skl_Root") {
            r.hips_src = static_cast<int>(i);
            r.hips_dst = it->second;
            r.hips_src_bind = src[i].t;
            r.hips_dst_bind = dst[it->second].t;
            if (src[i].t[1] > 0.01f) r.ratio = dst[it->second].t[1] / src[i].t[1];
        }
    }
    FindOwnBindBones(r, src, dst);
    return r;
}

struct State {
    std::mutex mutex;
    std::map<std::uint32_t, std::vector<BindBone>> binds;   // skeleton id -> bones (ours, read once)
    std::map<std::uint64_t, Retarget> retargets;             // (pose id << 32) | puppet id
    std::map<std::uint64_t, bool> retarget_logged;
    std::map<std::uint32_t, std::vector<char>> face_masks;  // skeleton id -> its face bones (the send's face tier)
    std::function<void(const std::string&)> log;
    bool debug = false;
    bool no_as = false;
    std::string local_model;  // our skeleton's model, for the debug line
    // The local skeleton: the first read and which parts have moved since.
    std::vector<LocalMtx> first;
    std::vector<std::uint8_t> moving;  // pose_part bits, sticky
    // Local pose, from the calc thread, for the network thread.
    std::optional<Pose> outbox;
    // The pieces in our hands (kPieceSlots), every bone each: the slingshot's
    // band and seed, the bow's string.
    std::vector<Pose> pieces_outbox;
    std::uint32_t outbox_serial = 0;
    std::uint32_t sent_serial = 0;
    std::uint64_t last_send_ms = 0;
    std::uint32_t sequence = 0;
    std::size_t last_size = 0;
    // What each piece skeleton was last sent as, and when: an unchanged
    // piece is sent again only after kPieceRefreshMs.
    struct PieceSent {
        std::vector<proto::PoseBone> bones;
        std::uint64_t ms = 0;
    };
    std::map<std::uint32_t, PieceSent> pieces_sent;
    // Which of Link's bones go in the next pose (kMaxSendBones).
    BonePicker picker;
    // Received, per player 1 to kMaxPlayers, one track per skeleton: Link's
    // body and each held piece arrive as poses of their own skeleton.
    std::array<std::map<std::uint32_t, Track>, std::size_t{proto::kMaxPlayers} + 1> tracks;
    // What was last written to each puppet, to see whether the game keeps it.
    std::vector<Written> written_last;
    // (local split, coop_local_saria.h) Each local Player that drives a puppet: its first read and moving parts,
    // as `first` / `moving` are for ours, by actor.
    struct Source {
        std::vector<LocalMtx> first;
        std::vector<std::uint8_t> moving;
        std::string model;
    };
    std::map<std::uint64_t, Source> sources;
    // Counters for the debug line.
    std::uint64_t log_ms = 0;
    unsigned sent = 0, received = 0, written = 0, refused = 0, kept = 0, overwritten = 0;
    unsigned pieces_sent_n = 0, pieces_written = 0;
};

// What was last written: kept for this many actors (puppets and pieces).
constexpr std::size_t kWrittenKeep = 32;

State& S() {
    static State state;
    return state;
}

void Say(State& s, const std::string& text) {
    if (s.log) s.log("pose: " + text);
}

// Calc thread, under the lock: an actor's skeleton as a pose of its moving bones, against `first` (its first read)
// and `moving` (which parts have moved since, sticky); `model` the skeleton's model last read.
std::optional<Pose> ReadMoving(std::vector<LocalMtx>& first, std::vector<std::uint8_t>& moving, std::string& model,
                               CoopPuppet::Guest& guest, std::uint64_t actor) {
    const auto skel = FindSkeleton(guest, actor);
    if (!skel) return std::nullopt;
    std::vector<LocalMtx> bones(skel->count);
    if (!guest.Read(skel->local, bones.data(), bones.size() * sizeof(LocalMtx))) {
        return std::nullopt;
    }
    for (const LocalMtx& b : bones) {
        if (!std::isfinite(b.rows[0]) || !std::isfinite(b.translation[0])) return std::nullopt;
    }
    if (first.size() != bones.size() || model != skel->model) {  // a new skeleton (age)
        first = bones;
        moving.assign(bones.size(), 0);
    }
    Pose pose;
    pose.skeleton = SkeletonId(skel->count, skel->model);
    model = skel->model;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        const LocalMtx& b = bones[i];
        const LocalMtx& f = first[i];
        std::uint8_t& m = moving[i];
        if (Moved(b.rows, f.rows, 12) || (b.flags & addr::kFlagMask) != (f.flags & addr::kFlagMask)) {
            m |= proto::pose_part::rotation;
        }
        if (Moved(b.translation, f.translation, 3)) m |= proto::pose_part::translation;
        if (Moved(b.scale, f.scale, 3)) m |= proto::pose_part::scale;
        if (m == 0) continue;
        BonePose out;
        out.bone = static_cast<std::uint16_t>(i);
        out.flags = static_cast<std::uint8_t>((b.flags & addr::kFlagMask) >> addr::kFlagShift);
        if (m & proto::pose_part::rotation) out.rotation = RowsToQuat(RowsOf(b));
        if (m & proto::pose_part::translation) {
            out.translation = Vec3{b.translation[0], b.translation[1], b.translation[2]};
        }
        if (m & proto::pose_part::scale) out.scale = Vec3{b.scale[0], b.scale[1], b.scale[2]};
        pose.bones.push_back(out);
    }
    return pose;
}

// Calc thread, under the lock: the local skeleton as a pose of its moving bones.
std::optional<Pose> ReadLocal(State& s, CoopPuppet::Guest& guest, std::uint64_t actor) {
    return ReadMoving(s.first, s.moving, s.local_model, guest, actor);
}

// Calc thread, under the lock: every bone of a held piece, as a pose. A
// piece is small, so all its bones go, not only the ones that moved since a
// first read: the puppet's copy of the piece may start in another state
// (pulled back) than ours did.
std::optional<Pose> ReadPiece(CoopPuppet::Guest& guest, const Skeleton& skel) {
    if (skel.count > kMaxPieceBones) return std::nullopt;
    std::vector<LocalMtx> bones(skel.count);
    if (!guest.Read(skel.local, bones.data(), bones.size() * sizeof(LocalMtx))) {
        return std::nullopt;
    }
    Pose pose;
    pose.skeleton = SkeletonId(skel.count, skel.model);
    for (std::size_t i = 0; i < bones.size(); ++i) {
        const LocalMtx& b = bones[i];
        if (!std::isfinite(b.rows[0]) || !std::isfinite(b.translation[0])) return std::nullopt;
        BonePose out;
        out.bone = static_cast<std::uint16_t>(i);
        out.flags = static_cast<std::uint8_t>((b.flags & addr::kFlagMask) >> addr::kFlagShift);
        out.rotation = RowsToQuat(RowsOf(b));
        out.translation = Vec3{b.translation[0], b.translation[1], b.translation[2]};
        out.scale = Vec3{b.scale[0], b.scale[1], b.scale[2]};
        pose.bones.push_back(out);
    }
    return pose;
}

// The pieces in an actor's hands (kPieceSlots) that are out and drawn now.
std::vector<std::uint64_t> HeldPieces(CoopPuppet::Guest& guest, std::uint64_t actor) {
    namespace pa = CoopPuppet::addr;
    std::vector<std::uint64_t> out;
    std::uint64_t parts = 0, eu = 0;
    if (!ReadValue(guest, actor + pa::kActorParts, parts) || parts == 0 ||
        !ReadValue(guest, parts + pa::kPartsEquipmentUser, eu) || eu == 0) {
        return out;
    }
    for (const std::uint32_t slot : kPieceSlots) {
        const std::uint64_t link = eu + pa::kEquipSlots + pa::kEquipSlotStride * slot;
        std::uint32_t id = 0xFFFFFFFFu, state = 0;
        std::uint64_t holder = 0, piece = 0;
        if (ReadValue(guest, link + pa::kEquipSlotId, id) && id != 0xFFFFFFFFu &&
            ReadValue(guest, link + pa::kEquipSlotHolder, holder) && holder != 0 &&
            ReadValue(guest, holder + pa::kHolderActor, piece) && piece != 0 && piece != actor &&
            ReadValue(guest, piece + pa::kActorState, state) && state == pa::kStatePresent) {
            out.push_back(piece);
        }
    }
    return out;
}

void TandemHandsOnHipsSameSkel(const State& s, std::uint32_t skeleton, std::vector<LocalMtx>& bones,
                               std::uint64_t actor, std::uint64_t local);

// Calc thread, under the lock: the pose onto a puppet's skeleton.
bool WritePose(State& s, CoopPuppet::Guest& guest, std::uint64_t actor, const Pose& pose) {
    const auto skel = FindSkeleton(guest, actor);
    if (!skel || SkeletonId(skel->count, skel->model) != pose.skeleton) return false;
    std::vector<LocalMtx> bones(skel->count);
    if (!guest.Read(skel->local, bones.data(), bones.size() * sizeof(LocalMtx))) return false;

    // Did the game keep what we wrote last frame?
    auto last = std::find_if(s.written_last.begin(), s.written_last.end(),
                             [actor](const Written& w) { return w.actor == actor; });
    if (last != s.written_last.end() && last->local == skel->local &&
        last->bone < bones.size()) {
        if (Moved(bones[last->bone].rows, last->rows, 12)) {
            ++s.overwritten;
        } else {
            ++s.kept;
        }
    }

    std::optional<std::uint16_t> probe;
    for (const BonePose& b : pose.bones) {
        if (b.bone >= bones.size()) continue;
        LocalMtx& m = bones[b.bone];
        m.flags = (m.flags & ~addr::kFlagMask) | (std::uint32_t{b.flags} << addr::kFlagShift);
        if (b.rotation) {
            const Rows r = QuatToRows(*b.rotation);
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t col = 0; col < 3; ++col) {
                    m.rows[row * 4 + col] = r[row * 3 + col];
                }
            }
            if (!probe) probe = b.bone;
        }
        if (b.translation) std::copy_n(b.translation->data(), 3, m.translation);
        if (b.scale) std::copy_n(b.scale->data(), 3, m.scale);
    }
    TandemHandsOnHipsSameSkel(s, pose.skeleton, bones, actor, skel->local);
    if (!guest.Write(skel->local, bones.data(), bones.size() * sizeof(LocalMtx))) return false;
    if (probe) {
        if (last == s.written_last.end()) {
            s.written_last.push_back({});
            last = s.written_last.end() - 1;
        }
        last->actor = actor;
        last->local = skel->local;
        last->bone = *probe;
        std::copy_n(bones[*probe].rows, 12, last->rows);
    }
    return true;
}

// What the last retarget wrote, per puppet skeleton (its local array): written again after the game's own pose copy
// of a model with physics (wrap 22, AfterSkeletonCopy), which otherwise puts the physics' pose back over it.
struct AfterEntry {
    std::uint16_t bone = 0;
    float rows[12]{};
    bool has_t = false;
    float t[3]{};
    bool has_s = false;     // (adult proportions: the head's and eyes' scale)
    float sc[3]{1, 1, 1};
    bool rows_too = true;
    bool clear_zero = false;   // (KeepOwnBind: its flags' rotate-zero and translate-zero bits cleared too)
};
std::mutex g_after_mutex;
std::map<std::uint64_t, std::vector<AfterEntry>> g_after;
struct AfterFacing {
    std::uint64_t actor = 0;
    int root = -1;          // the puppet's Root bone (turned)
    int measure = -1;       // its Skl_Root (measured: the Root itself is not in the update's ranges)
    float err = 0.0f;       // wanted yaw minus drawn yaw (radians), measured after the last update
    int logged = 0;
    int pod = -1;           // (research) the back mount bone
    int pod_logged = 0;
    // (research, 2026-11-16) the Ocarina as drawn: the game's world matrices of these bones while OcarinaToMouth acts
    bool oc_on = false;
    int oc_head = -1, oc_lip = -1, oc_lip_down = -1, oc_weapon = -1, oc_logged = 0;
};
std::map<std::uint64_t, AfterFacing> g_facing;
// (research, LICHII_COOP_OCARINA_DUMP) skeletons whose world array is wanted: their locals -> the update's world array
std::map<std::uint64_t, std::uint64_t> g_world_of;   // guarded by g_after_mutex
std::function<void(const std::string&)> g_after_log;   // (set with the pose log)

// A local's flag bits 26 and 27 (as an FSKA bone animation's): rotation zero, translation zero. Link's animations set
// rotate-zero on Hair_Root, which would keep the bind rotation written here from being used.
constexpr std::uint32_t kLocalRotTransZero = 0x0c000000u;

// The puppet's own-bind bones (Retarget::own_bind, FindOwnBindBones) put back at its bind, and the same written again
// after the physics' skeleton copy (AfterSkeletonCopy).
void KeepOwnBind(const Retarget& r, std::vector<LocalMtx>& bones, std::vector<AfterEntry>& after) {
    for (const Retarget::OwnBind& k : r.own_bind) {
        if (k.dst < 0 || static_cast<std::size_t>(k.dst) >= bones.size()) continue;
        LocalMtx& m = bones[k.dst];
        for (std::size_t row = 0; row < 3; ++row)
            for (std::size_t col = 0; col < 3; ++col) m.rows[row * 4 + col] = k.rows[row * 3 + col];
        std::copy_n(k.t.data(), 3, m.translation);
        m.flags &= ~kLocalRotTransZero;
        AfterEntry e;
        e.bone = static_cast<std::uint16_t>(k.dst);
        std::copy_n(m.rows, 12, e.rows);
        e.has_t = true;
        std::copy_n(m.translation, 3, e.t);
        e.clear_zero = true;
        after.push_back(e);
    }
}

// The Ocarina at the puppet's mouth (2026-11-15). Link's Ocarina animations hold the Ocarina a few cm off his lips;
// the game's look IK (Phive/LookIK/Player_Head: Spine_2, Neck, Head, at most 18 degrees down adult, 25 child) bows his
// head to it and the hand IK (Phive/HandIKParam/Player "Ocarina" mode: two-bone IK on Wrist_L/_R, its targets the
// wrists themselves with an offset the game's code sets, OverrideSelfBoneTargetOffset) moves his hands. Both act after
// the skeleton arrays the pose copy reads, and their targets are not in the data, so his pose arrives without them: a
// puppet showed its head upright and the Ocarina tilted under its chin. While its Ocarina is in hand the puppet does
// its own version, faded in and out over a few writes:
// - the bow (OcarinaToMouth: LICHII_COOP_OCARINA_BOW=0 off): Neck and Head turned toward the mouthpiece as the hands
//   hold it, a little, as his look IK would;
// - the placing (LICHII_COOP_OCARINA_PLACE=0 off): the Ocarina put level at her lips (OcarinaFrame), the mouthpiece's
//   end (kOcarinaMouthpiece) at the middle of her lips, then both arms brought to it with a two-bone IK (TwoBoneIk):
//   the right wrist so its Weapon_R holds it there, the left as it held it against the right. Link's finger poses stay.
// The mouthpiece's end in the Weapon_R frame (both Ocarinas' model, its Skl_Root bound to Weapon_R with no offset): the
// end of the tube that sticks out in +y (Item_Ocarina_Time and _Fairy bfres, vertices with y over 0.105).
inline constexpr Vec3 kOcarinaMouthpiece{0.052f, 0.104f, -0.002f};
struct OcarinaState {
    bool playing = false;
    float weight = 0.0f;
    int logged = 0;
};
std::mutex g_ocarina_mutex;
std::map<std::uint64_t, OcarinaState> g_ocarina_state;   // puppet actor -> its Ocarina's state
struct TandemState {
    bool riding = false;
    float weight = 0.0f;
};
std::mutex g_tandem_mutex;
std::map<std::uint64_t, TandemState> g_tandem_state;     // puppet actor -> its tandem horseback IK state
struct OcarinaTune {
    float neck_share = 0.5f;   // (the bow: the Neck's share of the turn, the rest is the Head's)
    float bow_deg = 12.0f;     // (the most the bow turns each joint)
    float step = 0.15f;        // (the weight's step per write)
    // (only with the Ocarina near the mouth: the full weight while the lip is within near of the mouthpiece, none from
    // far, so taking it out and putting it away, with the hands low, leave her alone)
    float near = 0.10f, far = 0.18f;
    float rise_deg = 15.0f;    // (placing: the tube rises this much from level into the mouth)
    float lip_front = 0.004f;  // (placing: the mouthpiece's end this far in front of the lips' middle)
};
struct BoneX {
    Quat q{0, 0, 0, 1};   // world rotation (maths form)
    Vec3 t{};
    float s = 1.0f;
};
BoneX WorldOf(const std::vector<LocalMtx>& bones, const std::vector<int>& parent, int i, int depth = 0) {
    const LocalMtx& m = bones[i];
    const Quat ql = QInv(RowsToQuat(RowsOf(m)));   // (game rows: the maths rotation transposed)
    const float sl = (m.scale[0] + m.scale[1] + m.scale[2]) / 3.0f;
    const Vec3 tl{m.translation[0], m.translation[1], m.translation[2]};
    const int p = static_cast<std::size_t>(i) < parent.size() ? parent[i] : -1;
    if (p < 0 || static_cast<std::size_t>(p) >= bones.size() || depth > 64) return BoneX{ql, tl, sl};
    const BoneX w = WorldOf(bones, parent, p, depth + 1);
    BoneX o;
    o.q = QMul(w.q, ql);
    const Vec3 r = Rotate(w.q, tl);
    for (int k = 0; k < 3; ++k) o.t[k] = w.t[k] + w.s * r[k];
    o.s = w.s * sl;
    return o;
}
// A bone's world rotation set (maths form): its local made from its parent's world rotation.
void SetWorldRotation(std::vector<LocalMtx>& bones, const std::vector<int>& parent, int i, const Quat& world) {
    const int p = parent[i];
    const Quat pq = p >= 0 ? WorldOf(bones, parent, p).q : Quat{0, 0, 0, 1};
    const Rows rows = QuatToRows(QInv(QMul(QInv(pq), world)));
    LocalMtx& m = bones[i];
    for (std::size_t row = 0; row < 3; ++row)
        for (std::size_t col = 0; col < 3; ++col) m.rows[row * 4 + col] = rows[row * 3 + col];
}
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
float Dist(const Vec3& a, const Vec3& b) {
    const Vec3 d = Sub(a, b);
    return std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}
// One arm (Arm_1, Arm_2, Wrist) to a wrist world pose: the two-bone IK, then the wrist's own turn.
void ArmTo(std::vector<LocalMtx>& bones, const std::vector<int>& parent, int arm1, int arm2, int wrist, const Vec3& to,
           const Quat& turn) {
    const BoneX a = WorldOf(bones, parent, arm1), b = WorldOf(bones, parent, arm2), c = WorldOf(bones, parent, wrist);
    Quat d1{0, 0, 0, 1}, d2{0, 0, 0, 1};
    TwoBoneIk(a.t, b.t, c.t, to, d1, d2);
    SetWorldRotation(bones, parent, arm1, QMul(d1, a.q));
    const BoneX b2 = WorldOf(bones, parent, arm2);
    SetWorldRotation(bones, parent, arm2, QMul(d2, b2.q));
    SetWorldRotation(bones, parent, wrist, turn);
}
// The bow and the placing, on the puppet's locals as they are about to be written (see above).
// `turned` gets each bone this turned (2026-11-16, round 1): their rotate-/translate-zero bits are cleared here and
// they always go on the after list (WriteMapped), so a bone at an identity bind (Arm_2_*, Wrist_*, Head: flag bit
// 0x04000000 in the model) is drawn with the turn and not at its bind rotation.
void OcarinaToMouth(State& s, const Retarget& r, std::vector<LocalMtx>& bones, std::uint64_t actor,
                    std::vector<int>& turned) {
    static const bool bow_on = [] { const char* e = std::getenv("LICHII_COOP_OCARINA_BOW"); return !(e && *e == '0'); }();
    static const bool place_on = [] { const char* e = std::getenv("LICHII_COOP_OCARINA_PLACE"); return !(e && *e == '0'); }();
    if ((!bow_on && !place_on) || r.neck_dst < 0 || r.head_dst < 0 || r.lip_dst < 0 || r.weapon_r_dst < 0) return;
    for (int i : {r.neck_dst, r.head_dst, r.lip_dst, r.weapon_r_dst})
        if (static_cast<std::size_t>(i) >= bones.size()) return;
    const OcarinaTune tune;
    float weight = 0.0f;
    bool say = false;
    {
        std::lock_guard lock(g_ocarina_mutex);
        const auto it = g_ocarina_state.find(actor);
        if (it == g_ocarina_state.end()) return;
        OcarinaState& o = it->second;
        o.weight = std::clamp(o.weight + (o.playing ? tune.step : -tune.step), 0.0f, 1.0f);
        weight = o.weight;
        say = s.debug && s.log && weight > 0.0f && (o.logged++ % 60) == 0;
        if (!o.playing && weight == 0.0f) {
            g_ocarina_state.erase(it);
            return;
        }
    }
    if (weight <= 0.0f) return;
    const BoneX hand = WorldOf(bones, r.dst_parent, r.weapon_r_dst);
    const BoneX head_before = WorldOf(bones, r.dst_parent, r.head_dst);   // (before the bow: Link's hold against it)
    const auto mouthpiece_of = [](const BoneX& h) {
        const Vec3 off = Rotate(h.q, kOcarinaMouthpiece);
        return Vec3{h.t[0] + h.s * off[0], h.t[1] + h.s * off[1], h.t[2] + h.s * off[2]};
    };
    const Vec3 target = mouthpiece_of(hand);
    Vec3 lip = WorldOf(bones, r.dst_parent, r.lip_dst).t;
    const float before = Dist(lip, target);
    const float reach = std::clamp((tune.far - before) / std::max(tune.far - tune.near, 1e-3f), 0.0f, 1.0f);
    weight *= reach * reach * (3.0f - 2.0f * reach);
    if (weight <= 0.0f) {
        if (say) s.log("coop: pose: ocarina mouth: the Ocarina is far from the mouth (" + std::to_string(before) + " m): left alone");
        return;
    }
    float turned_deg[2] = {0, 0};
    if (bow_on) {
        const float max_rad = tune.bow_deg / 57.29578f;
        int k = 0;
        for (const auto& [joint, share] : {std::pair{r.neck_dst, tune.neck_share}, std::pair{r.head_dst, 1.0f}}) {
            const BoneX j = WorldOf(bones, r.dst_parent, joint);
            const Vec3 a = Sub(lip, j.t), b = Sub(target, j.t);
            const Quat q = OcarinaArc(a, b, share * weight, max_rad);
            turned_deg[k++] = 2.0f * std::acos(std::clamp(q[3], -1.0f, 1.0f)) * 57.29578f;
            SetWorldRotation(bones, r.dst_parent, joint, QMul(q, j.q));
            turned.push_back(joint);
            const Vec3 moved = Rotate(q, a);
            for (int c = 0; c < 3; ++c) lip[c] = j.t[c] + moved[c];
        }
    }
    float placed = -1.0f;
    const bool arms = r.arm_l_dst >= 0 && r.arm_r_dst >= 0 && r.arm2_l_dst >= 0 && r.arm2_r_dst >= 0 &&
                      r.wrist_l_dst >= 0 && r.wrist_r_dst >= 0;
    if (place_on && arms) {
        // the Ocarina's pose wanted: level against the head, its mouthpiece's end at the lips' middle
        const BoneX head = WorldOf(bones, r.dst_parent, r.head_dst);
        const Vec3 up = Rotate(head.q, Vec3{1, 0, 0}), forward = Rotate(head.q, Vec3{0, 1, 0});   // (Head: x along the neck, y the face)
        Vec3 mouth = WorldOf(bones, r.dst_parent, r.lip_dst).t;
        if (r.lip_down_dst >= 0 && static_cast<std::size_t>(r.lip_down_dst) < bones.size()) {
            const Vec3 down = WorldOf(bones, r.dst_parent, r.lip_down_dst).t;
            for (int c = 0; c < 3; ++c) mouth[c] = (mouth[c] + down[c]) / 2;
        }
        for (int c = 0; c < 3; ++c) mouth[c] += tune.lip_front * head.s * forward[c];
        // The Ocarina's turn: Link's own hold against the head (the retargeted Weapon_R against the head as they came,
        // turned with the bow), so it is drawn as his is, whatever the model's own axes. LICHII_COOP_OCARINA_FRAME=level:
        // the older made-up frame (OcarinaFrame: body level across, tube 15 degrees up), which the offline simulation
        // (Coop/ocarina-sim) puts 24 to 28 degrees from Link's hold, where the kept hold is within 3.
        static const bool level = [] { const char* e = std::getenv("LICHII_COOP_OCARINA_FRAME"); return e && std::string_view(e) == "level"; }();
        const Quat held = OcarinaHold(head.q, head_before.q, hand.q);
        const Quat want = Nlerp(hand.q, level ? OcarinaFrame(forward, up, hand.q, tune.rise_deg / 57.29578f) : held, weight);
        const Vec3 off = Rotate(want, kOcarinaMouthpiece);
        Vec3 hand_to;   // (where Weapon_R goes: its mouthpiece end at the mouth, blended from where it is)
        for (int c = 0; c < 3; ++c) hand_to[c] = hand.t[c] + weight * ((mouth[c] - hand.s * off[c]) - hand.t[c]);
        // the right wrist: Weapon_R's offset from it kept; the left wrist: as it held the Ocarina before
        const BoneX wr = WorldOf(bones, r.dst_parent, r.wrist_r_dst), wl = WorldOf(bones, r.dst_parent, r.wrist_l_dst);
        const Quat rel_r = QMul(QInv(hand.q), wr.q), rel_l = QMul(QInv(hand.q), wl.q);
        const Vec3 at_r = Rotate(QInv(hand.q), Sub(wr.t, hand.t)), at_l = Rotate(QInv(hand.q), Sub(wl.t, hand.t));
        const auto wrist_to = [&](const Vec3& at) {
            const Vec3 v = Rotate(want, at);
            return Vec3{hand_to[0] + v[0], hand_to[1] + v[1], hand_to[2] + v[2]};
        };
        ArmTo(bones, r.dst_parent, r.arm_r_dst, r.arm2_r_dst, r.wrist_r_dst, wrist_to(at_r), QMul(want, rel_r));
        ArmTo(bones, r.dst_parent, r.arm_l_dst, r.arm2_l_dst, r.wrist_l_dst, wrist_to(at_l), QMul(want, rel_l));
        placed = Dist(mouthpiece_of(WorldOf(bones, r.dst_parent, r.weapon_r_dst)), mouth);
        for (int i : {r.arm_r_dst, r.arm2_r_dst, r.wrist_r_dst, r.arm_l_dst, r.arm2_l_dst, r.wrist_l_dst}) turned.push_back(i);
    }
    std::uint32_t zero_seen = 0;
    char zero_note[160] = "";
    for (int i : turned) {
        const std::uint32_t z = bones[i].flags & kLocalRotTransZero;
        if (z != 0) {
            ++zero_seen;
            const std::size_t used = std::strlen(zero_note);
            if (used + 16 < sizeof zero_note) std::snprintf(zero_note + used, sizeof zero_note - used, " %d:%x", i, z);
        }
        bones[i].flags &= ~kLocalRotTransZero;
    }
    char axes[160] = "";
    {
        const BoneX hd = WorldOf(bones, r.dst_parent, r.head_dst), wp = WorldOf(bones, r.dst_parent, r.weapon_r_dst);
        const Vec3 up = Rotate(hd.q, Vec3{1, 0, 0}), fwd = Rotate(hd.q, Vec3{0, 1, 0}), side = Rotate(hd.q, Vec3{0, 0, 1});
        const Vec3 ox = Rotate(wp.q, Vec3{1, 0, 0}), oy = Rotate(wp.q, Vec3{0, 1, 0});
        const auto dot = [](const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
        std::snprintf(axes, sizeof axes, " computed Ocarina x on head up/fwd/side %.2f %.2f %.2f, y %.2f %.2f %.2f",
                      dot(ox, up), dot(ox, fwd), dot(ox, side), dot(oy, up), dot(oy, fwd), dot(oy, side));
    }
    if (say) {
        char line[600];
        std::snprintf(line, sizeof line,
                      "coop: pose: ocarina mouth: weight %.2f, lip to mouthpiece %.3f m, bow neck %.1f head %.1f degrees; "
                      "placed: mouthpiece %.3f m from the lips (-1: not placed); %u turned bones had a zero bit (cleared):%s;%s",
                      weight, before, turned_deg[0], turned_deg[1], placed, zero_seen, zero_note, axes);
        s.log(line);
    }
}

// Tandem co-op horseback riding (coop_local_tandem.h): place the passenger's hands naturally on the front rider's hips
// via two-bone arm IK, building a sign-proof orthonormal basis from the passenger's live shoulders, hips, and head.
void TandemHandsOnHipsCore(int hips_i, int arm_l_i, int arm_r_i, int arm2_l_i, int arm2_r_i, int wrist_l_i,
                           int wrist_r_i, int head_i, int lip_i, const std::vector<int>& parent,
                           std::vector<LocalMtx>& bones, std::uint64_t actor, std::vector<int>& turned) {
    if (hips_i < 0 || arm_l_i < 0 || arm_r_i < 0 || arm2_l_i < 0 || arm2_r_i < 0 || wrist_l_i < 0 || wrist_r_i < 0) {
        return;
    }
    for (int i : {hips_i, arm_l_i, arm_r_i, arm2_l_i, arm2_r_i, wrist_l_i, wrist_r_i}) {
        if (static_cast<std::size_t>(i) >= bones.size()) return;
    }
    float weight = 0.0f;
    {
        std::lock_guard lock(g_tandem_mutex);
        const auto it = g_tandem_state.find(actor);
        if (it == g_tandem_state.end()) return;
        TandemState& ts = it->second;
        ts.weight = std::clamp(ts.weight + (ts.riding ? 0.20f : -0.20f), 0.0f, 1.0f);
        weight = ts.weight;
        if (!ts.riding && weight == 0.0f) {
            g_tandem_state.erase(it);
            return;
        }
    }
    if (weight <= 0.0f) return;

    const auto dot = [](const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const auto cross = [](const Vec3& a, const Vec3& b) -> Vec3 {
        return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    };
    const auto unit = [](const Vec3& v) -> Vec3 {
        const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        return l > 1e-6f ? Vec3{v[0] / l, v[1] / l, v[2] / l} : Vec3{0, 0, 0};
    };

    const Vec3 sh_l = WorldOf(bones, parent, arm_l_i).t;
    const Vec3 sh_r = WorldOf(bones, parent, arm_r_i).t;
    const Vec3 hips = WorldOf(bones, parent, hips_i).t;
    const Vec3 left = unit(Sub(sh_l, sh_r));
    const Vec3 mid_sh{(sh_l[0] + sh_r[0]) * 0.5f, (sh_l[1] + sh_r[1]) * 0.5f, (sh_l[2] + sh_r[2]) * 0.5f};
    const Vec3 raw_up = unit(Sub(mid_sh, hips));
    Vec3 fwd = unit(cross(left, raw_up));
    if (dot(left, left) < 0.5f || dot(raw_up, raw_up) < 0.5f || dot(fwd, fwd) < 0.5f) return;
    if (head_i >= 0 && lip_i >= 0 && static_cast<std::size_t>(head_i) < bones.size() &&
        static_cast<std::size_t>(lip_i) < bones.size()) {
        const Vec3 face = Sub(WorldOf(bones, parent, lip_i).t, WorldOf(bones, parent, head_i).t);
        if (dot(fwd, face) < 0.0f) fwd = {-fwd[0], -fwd[1], -fwd[2]};
    }
    Vec3 up = unit(cross(fwd, left));
    if (dot(up, raw_up) < 0.0f) up = {-up[0], -up[1], -up[2]};

    const auto& tsw = CoopLocalTandem::TheSwitches();
    const float inv_scale = 1.0f / std::max(DrawScaleFor(actor), 0.5f);
    const float hf = tsw.hip_fwd * inv_scale;
    const float hw = tsw.hip_width * inv_scale;
    const float hu = tsw.hip_up * inv_scale;

    const auto reach_arm = [&](int arm1, int arm2, int wrist, float side_sign) {
        const BoneX a = WorldOf(bones, parent, arm1);
        const BoneX b = WorldOf(bones, parent, arm2);
        const BoneX c = WorldOf(bones, parent, wrist);
        Vec3 want{};
        for (int k = 0; k < 3; ++k) {
            const float target_k = hips[k] + fwd[k] * hf + up[k] * hu + left[k] * (side_sign * hw);
            want[k] = c.t[k] + weight * (target_k - c.t[k]);
        }
        Quat d1{0, 0, 0, 1}, d2{0, 0, 0, 1};
        TwoBoneIk(a.t, b.t, c.t, want, d1, d2);
        SetWorldRotation(bones, parent, arm1, QMul(d1, a.q));
        const BoneX b2 = WorldOf(bones, parent, arm2);
        SetWorldRotation(bones, parent, arm2, QMul(d2, b2.q));
        for (int idx : {arm1, arm2, wrist}) {
            bones[idx].flags &= ~kLocalRotTransZero;
            turned.push_back(idx);
        }
    };
    reach_arm(arm_l_i, arm2_l_i, wrist_l_i, +1.0f);
    reach_arm(arm_r_i, arm2_r_i, wrist_r_i, -1.0f);
}

void TandemHandsOnHips(const Retarget& r, std::vector<LocalMtx>& bones, std::uint64_t actor,
                       std::vector<int>& turned) {
    TandemHandsOnHipsCore(r.hips_dst, r.arm_l_dst, r.arm_r_dst, r.arm2_l_dst, r.arm2_r_dst, r.wrist_l_dst,
                          r.wrist_r_dst, r.head_dst, r.lip_dst, r.dst_parent, bones, actor, turned);
}

void TandemHandsOnHipsSameSkel(const State& s, std::uint32_t skeleton, std::vector<LocalMtx>& bones,
                               std::uint64_t actor, std::uint64_t local) {
    {
        std::lock_guard lock(g_tandem_mutex);
        if (g_tandem_state.find(actor) == g_tandem_state.end()) return;
    }
    const auto bit = s.binds.find(skeleton);
    if (bit == s.binds.end() || bit->second.size() != bones.size()) return;
    const auto& bind = bit->second;
    std::vector<int> parent(bind.size(), -1);
    int hips_i = -1, arm_l = -1, arm_r = -1, arm2_l = -1, arm2_r = -1, wrist_l = -1, wrist_r = -1, head_i = -1, lip_i = -1;
    for (std::size_t i = 0; i < bind.size(); ++i) {
        parent[i] = bind[i].parent;
        const std::string& n = bind[i].name;
        if (n == "Waist" || (hips_i < 0 && n == "Skl_Root")) hips_i = static_cast<int>(i);
        else if (n == "Arm_1_L") arm_l = static_cast<int>(i);
        else if (n == "Arm_1_R") arm_r = static_cast<int>(i);
        else if (n == "Arm_2_L") arm2_l = static_cast<int>(i);
        else if (n == "Arm_2_R") arm2_r = static_cast<int>(i);
        else if (n == "Wrist_L") wrist_l = static_cast<int>(i);
        else if (n == "Wrist_R") wrist_r = static_cast<int>(i);
        else if (n == "Head") head_i = static_cast<int>(i);
        else if (n == "Lip_Up") lip_i = static_cast<int>(i);
    }
    std::vector<int> turned;
    TandemHandsOnHipsCore(hips_i, arm_l, arm_r, arm2_l, arm2_r, wrist_l, wrist_r, head_i, lip_i, parent, bones, actor, turned);
    if (local == 0) return;
    std::lock_guard lock(g_after_mutex);
    if (turned.empty()) {
        g_after.erase(local);
        return;
    }
    std::vector<AfterEntry> after;
    after.reserve(turned.size());
    for (int idx : turned) {
        AfterEntry e;
        e.bone = static_cast<std::uint16_t>(idx);
        std::copy_n(bones[idx].rows, 12, e.rows);
        e.clear_zero = true;
        after.push_back(e);
    }
    g_after[local] = std::move(after);
}

// One mount (Retarget::mounts) held where Link's bone of that name is: its local in `bones` rewritten so that its
// world is the puppet's `follow` bone's world times Link's bind offset from it (scaled by the hip ratio), whatever its
// real parent is doing. The mask stand-in (CoopSariaOutfit::kMaskBone) also gets its size: her head's (`adult_look`:
// the adult look's head scale) times LICHII_COOP_SARIA_MASK_SCALE. Used by every mapped write (WriteMapped) and, for a
// kid's pause close-up whose body is Link's animation, for the mask stand-in alone (HoldPauseMask). Nothing when the
// bones do not reach.
struct MountHeld {
    bool mask = false;
    float follow_at[3]{}, at[3]{};   // (the debug line: the follow bone's and the mount's world places)
};
std::optional<MountHeld> HoldMount(const Retarget& r, std::vector<LocalMtx>& bones, const Retarget::Mount& mt,
                                   bool adult_look) {
    // world of a puppet bone from the locals as written: W = Wparent * L (rows: column vectors)
    struct M { float R[9]; float t[3]; };
    const auto local_of = [&](int i) {
        M m{};
        // (the game keeps a local's rotation transposed against the column-vector maths here: the spine's
        // offsets, along its local x, came out forward instead of up)
        for (int a = 0; a < 3; ++a) {
            for (int c = 0; c < 3; ++c) m.R[a * 3 + c] = bones[i].rows[c * 4 + a];
            m.t[a] = bones[i].translation[a];
        }
        return m;
    };
    const auto mul = [](const M& p, const M& l) {
        M o{};
        for (int a = 0; a < 3; ++a) {
            for (int c = 0; c < 3; ++c)
                o.R[a * 3 + c] = p.R[a * 3 + 0] * l.R[0 * 3 + c] + p.R[a * 3 + 1] * l.R[1 * 3 + c] + p.R[a * 3 + 2] * l.R[2 * 3 + c];
            o.t[a] = p.R[a * 3 + 0] * l.t[0] + p.R[a * 3 + 1] * l.t[1] + p.R[a * 3 + 2] * l.t[2] + p.t[a];
        }
        return o;
    };
    std::function<M(int, int)> world = [&](int i, int depth) {
        M l = local_of(i);
        const int pa = r.dst_parent[i];
        return pa >= 0 && depth < 64 ? mul(world(pa, depth + 1), l) : l;
    };
    if (mt.dst < 0 || mt.follow < 0 || static_cast<std::size_t>(mt.dst) >= bones.size() ||
        static_cast<std::size_t>(mt.follow) >= bones.size() || static_cast<std::size_t>(mt.dst) >= r.dst_parent.size()) {
        return std::nullopt;
    }
    const int parent = r.dst_parent[mt.dst];
    if (parent < 0) return std::nullopt;
    const M fw = world(mt.follow, 0), pw = world(parent, 0);
    M ml{};
    const Rows mr = QuatToRows(mt.q);   // (as the game keeps it: transposed into the maths' form)
    for (int a = 0; a < 3; ++a)
        for (int c = 0; c < 3; ++c) ml.R[a * 3 + c] = mr[c * 3 + a];
    for (int a = 0; a < 3; ++a) ml.t[a] = mt.t[a] * r.ratio;
    const M want = mul(fw, ml);
    M inv{};   // parent^-1: transpose and back-rotate
    for (int a = 0; a < 3; ++a)
        for (int c = 0; c < 3; ++c) inv.R[a * 3 + c] = pw.R[c * 3 + a];
    for (int a = 0; a < 3; ++a)
        inv.t[a] = -(inv.R[a * 3 + 0] * pw.t[0] + inv.R[a * 3 + 1] * pw.t[1] + inv.R[a * 3 + 2] * pw.t[2]);
    const M out = mul(inv, want);
    LocalMtx& m = bones[mt.dst];
    for (int a = 0; a < 3; ++a) {
        for (int c = 0; c < 3; ++c) m.rows[c * 4 + a] = out.R[a * 3 + c];   // (back to the game's form)
        m.translation[a] = out.t[a];
    }
    m.flags &= ~kLocalRotTransZero;   // (Head_2 / Pod_A carry RotateZero/TranslateZero from Link's animations)
    MountHeld held;
    if (mt.name == CoopSariaOutfit::kMaskBone) {   // (the mask as big as her head is drawn)
        const float f = CoopSariaOutfit::MaskScale(CoopSariaOutfit::TheGear(),
                                                   adult_look ? EnvScale("LICHII_COOP_HEAD_SCALE", kAdultHead) : 1.0f);
        for (int a = 0; a < 3; ++a) m.scale[a] = f;
        held.mask = true;
    }
    std::copy_n(fw.t, 3, held.follow_at);
    std::copy_n(want.t, 3, held.at);
    return held;
}

// Calc thread, under the lock: a pose of another skeleton onto a puppet, through a Retarget (rotations and scales
// as they are; the hips' translation as Link's move from his bind, scaled to the puppet's hip height).
// `onto` (the pause close-up's body, PauseBodyOf): the puppet's locals are given and the result is left there: nothing
// is read from or written to the game, no face (coop_pause_face.h has hers there) and no after-copy list.
bool WriteMapped(State& s, CoopPuppet::Guest& guest, const Skeleton& skel, std::uint64_t actor, const Pose& pose,
                 const Retarget& r, std::vector<LocalMtx>* onto = nullptr) {
    t_adult_source = r.hips_src_bind[1] > 0.8f;   // (adult Link's hips 0.906, the child's 0.584)
    {
        std::lock_guard lock(g_draw_mutex);
        g_draw_scale[actor] = SourceProportions() ? EnvScale("LICHII_COOP_PUPPET_SCALE", kAdultThick) *
                                                        EnvScale("LICHII_COOP_ADULT_SIZE", kAdultSize)
                                                  : 1.0f;
    }
    std::vector<LocalMtx> read(onto != nullptr ? 0 : skel.count);
    std::vector<LocalMtx>& bones = onto != nullptr ? *onto : read;
    if (onto == nullptr && !guest.Read(skel.local, bones.data(), bones.size() * sizeof(LocalMtx))) return false;
    auto last = std::find_if(s.written_last.begin(), s.written_last.end(),
                             [actor](const Written& w) { return w.actor == actor; });
    if (last != s.written_last.end() && last->local == skel.local && last->bone < bones.size()) {
        if (Moved(bones[last->bone].rows, last->rows, 12)) ++s.overwritten; else ++s.kept;
    }
    std::optional<std::uint16_t> probe;
    for (const BonePose& b : pose.bones) {
        if (b.bone >= r.to.size() || r.to[b.bone] < 0) continue;
        const auto d = static_cast<std::uint16_t>(r.to[b.bone]);
        if (d >= bones.size()) continue;
        LocalMtx& m = bones[d];
        // (the puppet's own flag bits stay: its physics keeps state in them, and Link's made its skeleton update
        // write the bind pose back; LICHII_COOP_RETARGET_FLAGS=1 copies them as WritePose does)
        static const bool copy_flags = [] { const char* e = std::getenv("LICHII_COOP_RETARGET_FLAGS"); return e && *e == '1'; }();
        if (copy_flags) m.flags = (m.flags & ~addr::kFlagMask) | (std::uint32_t{b.flags} << addr::kFlagShift);
        if (b.rotation) {
            // (the game's rows are the transpose of the bind maths' rotation: its quaternion the conjugate, so the
            // correction pre * q * post on the real rotation is conj(post) * q_game * conj(pre) on the game's)
            const Rows q = QuatToRows(QMul(QInv(r.post[b.bone]), QMul(*b.rotation, QInv(r.pre[b.bone]))));
            for (std::size_t row = 0; row < 3; ++row)
                for (std::size_t col = 0; col < 3; ++col) m.rows[row * 4 + col] = q[row * 3 + col];
            if (!probe || static_cast<int>(d) == r.probe_dst) probe = d;
        }
        if (b.bone < r.own_offset.size() && r.own_offset[b.bone]) {
            // (the eyes: Link's turn only, at her own offset, which her AS playing his animations writes his into; and
            // no rotate- or translate-zero bit his animations may set)
            if (static_cast<std::size_t>(d) < r.dst_t.size()) std::copy_n(r.dst_t[d].data(), 3, m.translation);
            m.flags &= ~kLocalRotTransZero;
            continue;
        }
        if (b.scale) std::copy_n(b.scale->data(), 3, m.scale);
        // (with the puppet drawn bigger, LICHII_COOP_PUPPET_SCALE, for body width: the offsets divided by it, so its
        // height and limbs stay the source's)
        const float thick = SourceProportions() ? EnvScale("LICHII_COOP_PUPPET_SCALE", kAdultThick) : 1.0f;
        if (SourceProportions() && static_cast<int>(b.bone) != r.hips_src && b.bone < r.src_t.size()) {
            Vec3 t = Rotate(r.pre[b.bone], b.translation ? *b.translation : r.src_t[b.bone]);
            for (float& v : t) v /= thick;
            std::copy_n(t.data(), 3, m.translation);
        } else if (b.bone < r.prop.size() && r.prop[b.bone] && b.bone < r.src_t.size()) {
            const Vec3 t = Rotate(r.pre[b.bone], b.translation ? *b.translation : r.src_t[b.bone]);
            std::copy_n(t.data(), 3, m.translation);
        }
        if (b.translation && static_cast<int>(b.bone) == r.hips_src) {
            const float ratio = SourceProportions() ? 1.0f : r.ratio;   // (the source's own hip height)
            const Vec3& base = SourceProportions() ? r.hips_src_bind : r.hips_dst_bind;
            for (int i = 0; i < 3; ++i)
                m.translation[i] = (base[i] + ((*b.translation)[i] - r.hips_src_bind[i]) * ratio) / thick;
        }
    }
    // The face (LICHII_COOP_FACE=0: off): her face bones from the source's, before the adult proportions below (which
    // scale her eyes over what this writes) and before OcarinaToMouth (which turns her Neck and Head, so the face, under
    // the Head, turns with it, and places the Ocarina at her lips as this shapes them). Each written bone loses the
    // rotate- and translate-zero bits his animations may set (her own AS plays them on her bones by name) and goes into
    // the after-copy list as the body's do, so neither her AS nor the physics' pose copy leaves its value over these.
    std::vector<AfterEntry> face_after;
    if (const CoopFace::Settings fs = CoopFace::SettingsFromEnv(); fs.on && !r.face.Empty() && onto == nullptr) {
        std::vector<CoopFace::Local> now(r.to.size());
        std::vector<char> has(r.to.size(), 0);
        for (const BonePose& b : pose.bones) {
            if (b.bone >= now.size()) continue;
            CoopFace::Local& l = now[b.bone];
            if (b.rotation) l.q = QInv(*b.rotation);   // (the game's rows: the conjugate of the maths' turn)
            if (b.translation) l.t = *b.translation;
            if (b.scale) l.s = *b.scale;
            has[b.bone] = 1;
        }
        const auto writes = r.face.Apply(
            [&](int i) -> const CoopFace::Local* {
                return i >= 0 && static_cast<std::size_t>(i) < has.size() && has[i] ? &now[i] : nullptr;
            },
            fs);
        for (const CoopFace::Write& w : writes) {
            if (w.bone < 0 || static_cast<std::size_t>(w.bone) >= bones.size()) continue;
            LocalMtx& m = bones[w.bone];
            const Rows q = QuatToRows(QInv(w.q));   // (back to the game's form)
            for (std::size_t row = 0; row < 3; ++row)
                for (std::size_t col = 0; col < 3; ++col) m.rows[row * 4 + col] = q[row * 3 + col];
            std::copy_n(w.t.data(), 3, m.translation);
            std::copy_n(w.s.data(), 3, m.scale);
            m.flags &= ~kLocalRotTransZero;
            AfterEntry e;
            e.bone = static_cast<std::uint16_t>(w.bone);
            std::copy_n(m.rows, 12, e.rows);
            e.has_t = true;
            std::copy_n(m.translation, 3, e.t);
            e.has_s = true;
            std::copy_n(m.scale, 3, e.sc);
            e.clear_zero = true;
            face_after.push_back(e);
        }
        static const bool face_debug = [] { const char* e = std::getenv("LICHII_COOP_FACE_DEBUG"); return e && *e == '1'; }();
        static int face_every = 0;
        if (face_debug && s.log && (++face_every % 60) == 1) {
            char line[300];
            const auto ex = r.face.LastExpression();
            std::snprintf(line, sizeof line, "coop: face: %zu of %zu bones written (lids by %s, eyes %.0f/%.0f deg, size x%.2f), "
                          "%zu source face bones in this pose, base %s, own expression angry %.2f surprise %.2f hurt %.2f",
                          writes.size(), r.face.Mapped(),
                          std::string(CoopFace::LidModeName(fs.lids == CoopFace::LidMode::automatic || (fs.lids == CoopFace::LidMode::own && !r.face.OwnLids()) ? r.face.Lids() : fs.lids)).c_str(),
                          r.face.SourceOpening() * 57.29578f, r.face.PuppetOpening() * 57.29578f, r.face.SizeRatio(),
                          static_cast<std::size_t>(std::count(has.begin(), has.end(), 1)),
                          fs.rest && r.face.OwnRest() ? "her rest" : "her bind", ex[0], ex[1], ex[2]);
            s.log(line);
        }
    }
    if (SourceProportions()) {
        const float head = EnvScale("LICHII_COOP_HEAD_SCALE", kAdultHead), eye = EnvScale("LICHII_COOP_EYE_SCALE", kAdultEye);
        for (const auto& [i, f] : {std::pair{r.head_dst, head}, std::pair{r.eye_l_dst, eye}, std::pair{r.eye_r_dst, eye}}) {
            if (i >= 0 && static_cast<std::size_t>(i) < bones.size())
                for (float& v : bones[i].scale) v = f;
        }
    }
    std::vector<std::uint16_t> compensated;   // (unmapped bones whose offsets the arm scale shortened back)
    if (SourceProportions()) {
        const float arm = EnvScale("LICHII_COOP_ARM_SCALE", kAdultArm);
        if (arm != 1.0f) {
            std::vector<char> mapped(bones.size(), 0);
            for (std::size_t i = 0; i < r.to.size(); ++i)
                if (r.to[i] >= 0 && static_cast<std::size_t>(r.to[i]) < bones.size()) mapped[r.to[i]] = 1;
            for (int a : {r.arm_l_dst, r.arm_r_dst}) {
                if (a < 0 || static_cast<std::size_t>(a) >= bones.size()) continue;
                for (float& v : bones[a].scale) v *= arm;
            }
            // every bone below an arm: its offset divided by the arm's scale (children inherit it), from this frame's
            // value for a mapped bone, from its bind for the puppet's own
            for (std::size_t i = 0; i < bones.size() && i < r.dst_parent.size(); ++i) {
                int p = r.dst_parent[i];
                bool under = false;
                for (int depth = 0; p >= 0 && depth < 64; ++depth, p = r.dst_parent[p])
                    if (p == r.arm_l_dst || p == r.arm_r_dst) { under = true; break; }
                if (!under) continue;
                // (every bone below: the arm's scale reaches each offset in the subtree once, through the inherited matrix)
                const float* from = mapped[i] ? bones[i].translation : r.dst_t[i].data();
                float t[3] = {from[0] / arm, from[1] / arm, from[2] / arm};
                std::copy_n(t, 3, bones[i].translation);
                if (!mapped[i]) compensated.push_back(static_cast<std::uint16_t>(i));
            }
        }
    }
    std::vector<int> ocarina_turned;   // (OcarinaToMouth / TandemHandsOnHips: always re-written after physics, zero bits cleared)
    OcarinaToMouth(s, r, bones, actor, ocarina_turned);
    TandemHandsOnHips(r, bones, actor, ocarina_turned);
    std::vector<AfterEntry> own_after;   // (Saria's hair: KeepOwnBind)
    KeepOwnBind(r, bones, own_after);
    std::vector<std::uint16_t> mounted;
    int mask_dst = -1;   // (the Head_2 stand-in, when it was held this write: its scale goes with it)
    if (!r.mounts.empty()) {
        static int every = 0;
        const bool say = s.debug && s.log && (++every % 150) == 1;
        for (const Retarget::Mount& mt : r.mounts) {
            const auto held = HoldMount(r, bones, mt, SourceProportions());
            if (!held) continue;
            if (held->mask) mask_dst = mt.dst;
            mounted.push_back(static_cast<std::uint16_t>(mt.dst));
            if (say) {
                char line[300];
                std::snprintf(line, sizeof line,
                              "coop: pose: mount %s: follows bone %d at (%.2f %.2f %.2f), mount at (%.2f %.2f %.2f), "
                              "its local (%.2f %.2f %.2f) under bone %d",
                              mt.name.c_str(), mt.follow, held->follow_at[0], held->follow_at[1], held->follow_at[2],
                              held->at[0], held->at[1], held->at[2], bones[mt.dst].translation[0],
                              bones[mt.dst].translation[1], bones[mt.dst].translation[2], r.dst_parent[mt.dst]);
                s.log(line);
            }
        }
    }
    {
        std::vector<AfterEntry> after;
        after = std::move(own_after);
        after.insert(after.end(), face_after.begin(), face_after.end());   // (before the eyes' scale, below)
        for (const std::uint16_t pod : mounted) {
            AfterEntry e;
            e.bone = pod;
            std::copy_n(bones[pod].rows, 12, e.rows);
            e.has_t = true;
            std::copy_n(bones[pod].translation, 3, e.t);
            e.clear_zero = true;   // (clear RotateZero/TranslateZero so skeleton update honors mount local)
            if (static_cast<int>(pod) == mask_dst) {
                e.has_s = true;
                std::copy_n(bones[pod].scale, 3, e.sc);
            }
            after.push_back(e);
        }
        for (const BonePose& b : pose.bones) {
            if (b.bone >= r.to.size() || r.to[b.bone] < 0 || !b.rotation) continue;
            const auto d = static_cast<std::uint16_t>(r.to[b.bone]);
            if (d >= bones.size()) continue;
            AfterEntry e;
            e.bone = d;
            std::copy_n(bones[d].rows, 12, e.rows);
            const bool is_prop = b.bone < r.prop.size() && r.prop[b.bone];
            const bool is_own = b.bone < r.own_offset.size() && r.own_offset[b.bone];
            if (static_cast<int>(b.bone) == r.hips_src || SourceProportions() || is_own || is_prop) {
                e.has_t = true;
                std::copy_n(bones[d].translation, 3, e.t);
            }
            if (is_own || is_prop) e.clear_zero = true;
            if (SourceProportions() && static_cast<int>(d) == r.head_dst) {
                e.has_s = true;
                std::copy_n(bones[d].scale, 3, e.sc);
            }
            after.push_back(e);
        }
        if (SourceProportions()) {
            for (std::uint16_t i : compensated) {
                AfterEntry e;
                e.bone = i;
                e.rows_too = false;
                e.has_t = true;
                std::copy_n(bones[i].translation, 3, e.t);
                after.push_back(e);
            }
            for (int i : {r.arm_l_dst, r.arm_r_dst}) {
                for (AfterEntry& e : after)
                    if (static_cast<int>(e.bone) == i) { e.has_s = true; std::copy_n(bones[i].scale, 3, e.sc); }
            }
            for (int i : {r.eye_l_dst, r.eye_r_dst}) {
                if (i < 0 || static_cast<std::size_t>(i) >= bones.size()) continue;
                AfterEntry e;
                e.bone = static_cast<std::uint16_t>(i);
                e.rows_too = false;
                e.has_s = true;
                std::copy_n(bones[i].scale, 3, e.sc);
                after.push_back(e);
            }
        }
        for (const int i : ocarina_turned) {
            bool found = false;
            for (AfterEntry& e : after)
                if (static_cast<int>(e.bone) == i) { std::copy_n(bones[i].rows, 12, e.rows); e.rows_too = true; e.clear_zero = true; found = true; }
            if (found) continue;
            AfterEntry e;
            e.bone = static_cast<std::uint16_t>(i);
            std::copy_n(bones[i].rows, 12, e.rows);
            e.clear_zero = true;
            after.push_back(e);
        }
        if (onto != nullptr) return true;
        std::lock_guard lock(g_after_mutex);
        g_after[skel.local] = std::move(after);
        AfterFacing& f = g_facing[skel.local];
        f.actor = actor;
        if (f.root < 0 && !r.to.empty() && r.to[0] >= 0) f.root = r.to[0];   // (both skeletons' bone 0 is Root)
        f.measure = r.hips_dst;
        f.pod = mounted.empty() ? -1 : static_cast<int>(mounted.back());
        f.oc_on = s.debug && !ocarina_turned.empty();
        f.oc_head = r.head_dst;
        f.oc_lip = r.lip_dst;
        f.oc_lip_down = r.lip_down_dst;
        f.oc_weapon = r.weapon_r_dst;
    }
    if (s.debug && s.log && r.probe_dst >= 0 && static_cast<std::size_t>(r.probe_dst) < bones.size()) {
        static int every = 0;
        if (++every % 90 == 1 && last != s.written_last.end() && last->bone == static_cast<std::uint32_t>(r.probe_dst)) {
            LocalMtx before{};
            guest.Read(skel.local + sizeof(LocalMtx) * r.probe_dst, &before, sizeof(before));
            char line[300];
            std::snprintf(line, sizeof line,
                          "coop: pose: retarget Arm_1_L: last written row0 (%.3f %.3f %.3f), found next frame (%.3f %.3f %.3f), "
                          "writing (%.3f %.3f %.3f)",
                          last->rows[0], last->rows[1], last->rows[2], before.rows[0], before.rows[1], before.rows[2],
                          bones[r.probe_dst].rows[0], bones[r.probe_dst].rows[1], bones[r.probe_dst].rows[2]);
            s.log(line);
        }
    }
    if (!guest.Write(skel.local, bones.data(), bones.size() * sizeof(LocalMtx))) return false;
    if (probe) {
        if (last == s.written_last.end()) {
            s.written_last.push_back({});
            last = s.written_last.end() - 1;
        }
        last->actor = actor;
        last->local = skel.local;
        last->bone = *probe;
        std::copy_n(bones[*probe].rows, 12, last->rows);
    }
    return true;
}

// The actor's facing in degrees: its forward axis (rotation column 2) on the
// ground plane, atan2(x, z). "-" when it cannot be read.
std::string YawText(CoopPuppet::Guest& guest, std::uint64_t actor) {
    std::array<float, 9> m{};
    if (actor == 0 || !guest.Read(actor + 0x328, m.data(), sizeof(m))) return "-";
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%.0f", std::atan2(m[2], m[8]) * 57.29578f);
    return buf;
}

}  // namespace

namespace {
struct OwnCached {
    std::uint64_t local = 0;
    Retarget r;
    CoopPauseFace::Face face;      // (her own face: coop_pause_face.h)
    std::uint64_t face_ms = 0;     // the last frame her face moved on
    int face_said = 0;
};
std::map<std::uint64_t, OwnCached> g_own_cache;   // (calc thread only; per actor, its own-bind bones found once)
}  // namespace

std::uint64_t KeepOwnBindOf(CoopPuppet::Guest& guest, std::uint64_t actor) {
    return KeepOwnFaceOf(guest, actor, true, nullptr);
}

std::uint64_t KeepOwnFaceOf(CoopPuppet::Guest& guest, std::uint64_t actor, bool hair, const PauseFaceIn* face) {
    using Cached = OwnCached;
    auto& cache = g_own_cache;
    auto it = cache.find(actor);
    if (it == cache.end()) {
        const auto sk = FindSkeleton(guest, actor);
        if (!sk) return 0;
        const auto bind = ReadBind(guest, *sk);
        if (bind.empty()) return 0;
        Cached c;
        c.local = sk->local;
        if (hair) FindOwnBindBones(c.r, bind, bind);
        if (face != nullptr) {
            // Her face too: Link's pouch animations name her face bones with his locals. Her own face in their place
            // (coop_pause_face.h); the adult's head and eyes as in play (kAdultHead, kAdultEye).
            std::vector<CoopFace::Bone> named;
            for (const BindBone& b : bind) named.push_back(CoopFace::Bone{b.name, b.parent, b.t, b.q});
            const CoopPauseFace::Keep keep = CoopPauseFace::KeepFrom(std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_FACE"));
            const bool look = face->adult && face->adult_look;
            c.face = CoopPauseFace::Face(named, keep, CoopFaceOwn::Pack(),
                                         look ? EnvScale("LICHII_COOP_HEAD_SCALE", kAdultHead) : 1.0f,
                                         look ? EnvScale("LICHII_COOP_EYE_SCALE", kAdultEye) : 1.0f);
            if (g_after_log) g_after_log("coop: pose: pause face: " + c.face.Describe());
        }
        if (cache.size() > 8) cache.clear();
        it = cache.emplace(actor, std::move(c)).first;
    }
    Cached& c = it->second;
    if (c.r.own_bind.empty() && c.face.Empty()) return 0;
    std::vector<AfterEntry> after;
    for (const Retarget::OwnBind& k : c.r.own_bind) {
        const std::uint64_t at = c.local + static_cast<std::uint64_t>(k.dst) * addr::kLocalStride;
        LocalMtx m{};
        if (!guest.Read(at, &m, sizeof m)) return 0;
        std::vector<LocalMtx> one(static_cast<std::size_t>(k.dst) + 1);
        one[static_cast<std::size_t>(k.dst)] = m;
        Retarget r1;
        r1.own_bind.push_back(k);
        KeepOwnBind(r1, one, after);
        guest.Write(at, &one[static_cast<std::size_t>(k.dst)], sizeof m);
    }
    if (face != nullptr && !c.face.Empty()) {
        // Her face now, moved on by the time since the last frame while a menu is open (her close-up is asleep
        // otherwise: she keeps the face she had). Written as the retarget writes a face (WriteMapped): the game's rows
        // are the transpose of the maths' rotation, the zero bits cleared, and again after a physics copy.
        const float seconds = c.face_ms != 0 && face->now_ms > c.face_ms
                                  ? std::min(0.1f, static_cast<float>(face->now_ms - c.face_ms) / 1000.0f)
                                  : 0.0f;
        c.face_ms = face->now_ms;
        // Part by part (rows, offset, scale, the flags' two bits), never the whole local: another writer may hold
        // a part of the same bone (the close-up's body scales her eyeballs).
        for (const CoopPauseFace::BoneWrite& w : c.face.Step(seconds, face->menu)) {
            if (w.bone < 0) continue;
            const std::uint64_t at = c.local + static_cast<std::uint64_t>(w.bone) * addr::kLocalStride;
            AfterEntry e;
            e.bone = static_cast<std::uint16_t>(w.bone);
            e.rows_too = w.local;
            if (w.local) {
                const Rows q = QuatToRows(QInv(w.q));
                for (std::size_t row = 0; row < 3; ++row)
                    for (std::size_t col = 0; col < 3; ++col) e.rows[row * 4 + col] = q[row * 3 + col];
                e.has_t = true;
                std::copy_n(w.t.data(), 3, e.t);
                e.clear_zero = true;
                guest.Write(at + 0x20, e.rows, sizeof e.rows);
                guest.Write(at + 0x50, e.t, sizeof e.t);
                std::uint32_t flags = 0;
                if (guest.Read(at, &flags, 4) && (flags & kLocalRotTransZero) != 0) {
                    flags &= ~kLocalRotTransZero;
                    guest.Write(at, &flags, 4);
                }
            }
            if (w.scale) {
                e.has_s = true;
                std::copy_n(w.s.data(), 3, e.sc);
                guest.Write(at + 0x10, e.sc, sizeof e.sc);
            }
            after.push_back(e);
        }
        static const bool face_debug = [] { const char* e = std::getenv("LICHII_COOP_FACE_DEBUG"); return e && *e == '1'; }();
        if (face_debug && face->menu && g_after_log && (c.face_said++ % 30) == 0)
            g_after_log("coop: pose: pause face: " + c.face.Now() + ", " + std::to_string(after.size()) + " bones written");
    }
    std::lock_guard lock(g_after_mutex);
    g_after[c.local] = std::move(after);
    return c.local;
}

void ForgetOwnBindOf(std::uint64_t local) {
    for (auto it = g_own_cache.begin(); it != g_own_cache.end();)
        it = it->second.local == local ? g_own_cache.erase(it) : std::next(it);
    std::lock_guard lock(g_after_mutex);
    g_after.erase(local);
}

// ---------------------------------------------------------------- the pause close-up's body (coop_pause_body.h)

namespace {

// Her close-up actor's body, mapped from what Link's pouch animation left on her own bones (PauseBodyOf).
struct PauseRig {
    std::uint64_t actor = 0;
    Skeleton skel;
    Retarget r;                 // Link's close-up skeleton onto hers: the retarget her in-play puppet has
    std::vector<int> from;      // her bone -> Link's, -1 none
    bool proportions = false;   // (an adult source: the adult look)
    CoopPauseBody::Switches sw;
    CoopPauseBody::Tracker tracker;
    unsigned mapped = 0, in_update = 0;   // times the animation's values were mapped; of those, in the game's update
    unsigned root_sized = 0, bones_sized = 0;   // times her Root's world matrix got the draw; bones scaled after an update
    int first = 1 << 20, end = 0;   // the update's ranges seen: the lowest first bone, the highest end
    unsigned restored = 0;      // updates after which the animation's values were put back (Switches::restore)
    // (coop_saria_mask.h) A kid's close-up whose body is left to Link's animation: only her mask stand-in is held on
    // her head (HoldPauseMask), in the puppet step and before each of the game's skeleton updates of hers.
    bool mask_only = false;
    unsigned mask_held = 0;     // times it was written
};
// Set by AfterSkeletonUpdate (wrap 22's after phase, right before its AfterSkeletonCopy), taken by that call: the
// skeleton object whose update just ran on this thread.
thread_local std::uint64_t t_updated_object = 0;
std::mutex g_pause_body_mutex;
std::optional<PauseRig> g_pause_rig;                 // guarded by g_pause_body_mutex
std::atomic<std::uint64_t> g_pause_body_local{0};    // its local array (0 none): the update's quick check
State g_pause_body_state;                            // (WriteMapped's state for it: no log, no debug)

CoopPauseBody::Parts PartsOf(const LocalMtx& m) {
    CoopPauseBody::Parts p;
    std::copy_n(m.rows, 12, p.rows.data());
    std::copy_n(m.translation, 3, p.t.data());
    std::copy_n(m.scale, 3, p.s.data());
    return p;
}
void PutParts(LocalMtx& m, const CoopPauseBody::Parts& p) {
    std::copy_n(p.rows.data(), 12, m.rows);
    std::copy_n(p.t.data(), 3, m.translation);
    std::copy_n(p.s.data(), 3, m.scale);
}
bool WriteParts(CoopPuppet::Guest& guest, std::uint64_t local, const std::vector<CoopPauseBody::Tracker::Change>& changes,
                const std::vector<CoopPauseBody::Parts>& from) {
    bool ok = true;
    for (const auto& c : changes) {
        const std::uint64_t at = local + std::uint64_t{c.bone} * addr::kLocalStride;
        const CoopPauseBody::Parts& p = from[c.bone];
        if (c.parts & CoopPauseBody::part::kRows) ok = guest.Write(at + 0x20, p.rows.data(), sizeof(float) * 12) && ok;
        if (c.parts & CoopPauseBody::part::kT) ok = guest.Write(at + 0x50, p.t.data(), sizeof(float) * 3) && ok;
        if (c.parts & CoopPauseBody::part::kS) ok = guest.Write(at + 0x10, p.s.data(), sizeof(float) * 3) && ok;
    }
    return ok;
}

// Under g_pause_body_mutex: her skeleton read; whatever on it is the animation's is mapped as her in-play puppet's
// pose is (WriteMapped, onto a copy) and the parts that changed are written. Nothing new on it: nothing written.
bool ApplyPauseBody(PauseRig& rig, CoopPuppet::Guest& guest, bool in_update) {
    std::vector<LocalMtx> now(rig.skel.count);
    if (!guest.Read(rig.skel.local, now.data(), now.size() * sizeof(LocalMtx))) return false;
    std::vector<CoopPauseBody::Parts> seen(now.size());
    for (std::size_t i = 0; i < now.size(); ++i) {
        if (!std::isfinite(now[i].rows[0]) || !std::isfinite(now[i].translation[0])) return false;
        seen[i] = PartsOf(now[i]);
    }
    if (!rig.tracker.See(seen)) return true;
    std::vector<LocalMtx> bones = now;
    const std::vector<CoopPauseBody::Parts>& source = rig.tracker.Source();
    for (std::size_t i = 0; i < bones.size(); ++i) PutParts(bones[i], source[i]);
    // The animation's pose in Link's bone numbers, as ReadMoving gives player 2's Link's: a bone's offset only where
    // the animation moved it off her own (a bone it does not name keeps Link's bind offset, as Link's skeleton has).
    Pose pose;
    for (std::size_t i = 0; i < rig.r.to.size(); ++i) {
        const int d = rig.r.to[i];
        if (d < 0 || static_cast<std::size_t>(d) >= bones.size()) continue;
        const LocalMtx& m = bones[static_cast<std::size_t>(d)];
        BonePose b;
        b.bone = static_cast<std::uint16_t>(i);
        b.flags = static_cast<std::uint8_t>((m.flags & addr::kFlagMask) >> addr::kFlagShift);
        b.rotation = RowsToQuat(RowsOf(m));
        if (static_cast<std::size_t>(d) < rig.r.dst_t.size() && Moved(m.translation, rig.r.dst_t[static_cast<std::size_t>(d)].data(), 3))
            b.translation = Vec3{m.translation[0], m.translation[1], m.translation[2]};
        b.scale = Vec3{m.scale[0], m.scale[1], m.scale[2]};
        pose.bones.push_back(b);
    }
    if (!rig.proportions) {
        // (a kid's: her in-play puppet's bones outside the arms keep her own offsets, which the retarget never
        // writes; here Link's animation wrote his over them)
        for (std::size_t i = 0; i < rig.r.to.size(); ++i) {
            const int d = rig.r.to[i];
            if (d >= 0 && static_cast<std::size_t>(d) < bones.size() && static_cast<std::size_t>(d) < rig.r.dst_t.size())
                std::copy_n(rig.r.dst_t[static_cast<std::size_t>(d)].data(), 3, bones[static_cast<std::size_t>(d)].translation);
        }
    }
    if (!WriteMapped(g_pause_body_state, guest, rig.skel, rig.actor, pose, rig.r, &bones)) return false;
    if (rig.sw.noscale) {   // (her Head's and eyeballs' scales as the animation has them)
        for (const int i : {rig.r.head_dst, rig.r.eye_l_dst, rig.r.eye_r_dst})
            if (i >= 0 && static_cast<std::size_t>(i) < bones.size())
                std::copy_n(source[static_cast<std::size_t>(i)].s.data(), 3, bones[static_cast<std::size_t>(i)].scale);
    }
    std::vector<CoopPauseBody::Parts> out(bones.size());
    for (std::size_t i = 0; i < bones.size(); ++i) out[i] = PartsOf(bones[i]);
    ++rig.mapped;
    if (in_update) ++rig.in_update;
    return WriteParts(guest, rig.skel.local, rig.tracker.Wrote(seen, out), out);
}

// Under g_pause_body_mutex: our values on her skeleton replaced by the animation's they were made from.
void UnapplyPauseBody(PauseRig& rig, CoopPuppet::Guest& guest) {
    std::vector<LocalMtx> now(rig.skel.count);
    if (!guest.Read(rig.skel.local, now.data(), now.size() * sizeof(LocalMtx))) return;
    std::vector<CoopPauseBody::Parts> seen(now.size());
    for (std::size_t i = 0; i < now.size(); ++i) seen[i] = PartsOf(now[i]);
    WriteParts(guest, rig.skel.local, rig.tracker.Ours(seen), rig.tracker.Source());
    rig.tracker.Reset(now.size());
}

// Under g_pause_body_mutex (coop_saria_mask.h): a kid's close-up, her body Link's animation as it is: only the mask
// stand-in's local is rewritten, from the locals the animation left on her bones this frame, so its world is on her
// Head where Link's Head_2 is on his. Nothing else is written; nothing needs putting back (the animation writes that
// bone's local itself each frame, the stand-in having Link's bone's name). False: nothing held.
bool HoldPauseMask(PauseRig& rig, CoopPuppet::Guest& guest) {
    const Retarget::Mount* mask = nullptr;
    for (const Retarget::Mount& mt : rig.r.mounts)
        if (mt.name == CoopSariaOutfit::kMaskBone) mask = &mt;
    if (mask == nullptr || rig.skel.count == 0) return false;
    std::vector<LocalMtx> bones(rig.skel.count);
    if (!guest.Read(rig.skel.local, bones.data(), bones.size() * sizeof(LocalMtx))) return false;
    const LocalMtx before = bones[static_cast<std::size_t>(mask->dst)];
    if (!HoldMount(rig.r, bones, *mask, false)) return false;
    const LocalMtx& m = bones[static_cast<std::size_t>(mask->dst)];
    const std::uint64_t at = rig.skel.local + static_cast<std::uint64_t>(mask->dst) * addr::kLocalStride;
    bool ok = true;
    if (Moved(m.rows, before.rows, 12)) ok = guest.Write(at + 0x20, m.rows, sizeof(float) * 12) && ok;
    if (Moved(m.translation, before.translation, 3)) ok = guest.Write(at + 0x50, m.translation, sizeof(float) * 3) && ok;
    if (Moved(m.scale, before.scale, 3)) ok = guest.Write(at + 0x10, m.scale, sizeof(float) * 3) && ok;
    if (m.flags != before.flags) ok = guest.Write(at, &m.flags, sizeof(m.flags)) && ok;
    if (ok) ++rig.mask_held;
    return ok;
}

// Under g_pause_body_mutex, after the game's update built her world matrices (Switches::restore): our values taken
// off her bones again, the animation's own in their place, so the game never finds ours. The Tracker keeps what it
// knows: the next update maps the animation's values anew.
void RestorePauseBody(PauseRig& rig, CoopPuppet::Guest& guest) {
    std::vector<LocalMtx> now(rig.skel.count);
    if (!guest.Read(rig.skel.local, now.data(), now.size() * sizeof(LocalMtx))) return;
    std::vector<CoopPauseBody::Parts> seen(now.size());
    for (std::size_t i = 0; i < now.size(); ++i) seen[i] = PartsOf(now[i]);
    const auto ours = rig.tracker.Ours(seen);
    if (ours.empty()) return;
    WriteParts(guest, rig.skel.local, ours, rig.tracker.Source());
    ++rig.restored;
}

// Her Root's world matrix (the skeleton object's world array, entry 0) at this size: 1 takes the draw off again.
void SizePauseRoot(CoopPuppet::Guest& guest, std::uint64_t object, float size) {
    std::uint64_t world = 0;
    CoopPauseBody::World m{};
    if (!guest.Read(object + 0x20, &world, 8) || world == 0 || !guest.Read(world, m.data(), sizeof m)) return;
    const CoopPauseBody::World sized = CoopPauseBody::RootAtDraw(m, size);
    if (Moved(m.data(), sized.data(), 12)) guest.Write(world, sized.data(), sizeof(float) * 12);
}

// The game's skeleton update (wrap 22), any game thread: her skeleton as the animation and the physics left it this
// frame, mapped just before its world matrices are built.
// The bigger draw (Draw::root): her Root's world matrix is given the scale before the update builds the other bones'
// from it (the update's ranges start after the Root); a bone of this range the update built without it is scaled
// about the Root's place (called before and after the update: after it, that is every bone the scale did not reach).
void PauseBodyInUpdate(std::uint64_t local, std::uint64_t world, int first, int end, bool after,
                       const std::function<bool(std::uint64_t, void*, std::size_t)>& read,
                       const std::function<bool(std::uint64_t, const void*, std::size_t)>& write) {
    if (local == 0 || g_pause_body_local.load(std::memory_order_relaxed) != local) return;
    struct Fn : CoopPuppet::Guest {
        const std::function<bool(std::uint64_t, void*, std::size_t)>& r;
        const std::function<bool(std::uint64_t, const void*, std::size_t)>& w;
        Fn(const std::function<bool(std::uint64_t, void*, std::size_t)>& rd,
           const std::function<bool(std::uint64_t, const void*, std::size_t)>& wr) : r(rd), w(wr) {}
        bool Read(std::uint64_t a, void* out, std::size_t n) override { return r(a, out, n); }
        bool Write(std::uint64_t a, const void* in, std::size_t n) override { return w(a, in, n); }
    } guest(read, write);
    std::lock_guard lock(g_pause_body_mutex);
    if (!g_pause_rig || g_pause_rig->skel.local != local) return;
    PauseRig& rig = *g_pause_rig;
    rig.first = std::min(rig.first, first);
    rig.end = std::max(rig.end, end);
    if (rig.mask_only) {   // (a kid's close-up: her mask bone alone, before the update builds her world matrices)
        if (!after) HoldPauseMask(rig, guest);
        return;
    }
    if (rig.sw.restore && after) RestorePauseBody(rig, guest);
    else ApplyPauseBody(rig, guest, true);
    const float draw = DrawScaleFor(rig.actor);
    if (rig.sw.draw != CoopPauseBody::Draw::root || draw == 1.0f || world == 0) return;
    CoopPauseBody::World root{};
    if (!guest.Read(world, root.data(), sizeof root)) return;
    const CoopPauseBody::World sized = CoopPauseBody::RootAtDraw(root, draw);
    if (Moved(root.data(), sized.data(), 12)) {
        guest.Write(world, sized.data(), sizeof(float) * 12);
        ++rig.root_sized;
    }
    const int from = std::max(first, 1), to = std::min(end, static_cast<int>(rig.skel.count));
    if (to <= from) return;
    std::vector<CoopPauseBody::World> bones(static_cast<std::size_t>(to - from));
    if (!guest.Read(world + 0x40ull * static_cast<std::uint64_t>(from), bones.data(), bones.size() * sizeof(CoopPauseBody::World))) return;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        if (!CoopPauseBody::HasDraw(bones[i], 1.0f)) continue;   // (it has the draw, or a scale of its own)
        const CoopPauseBody::World fixed = CoopPauseBody::BoneAtDraw(bones[i], sized, draw);
        guest.Write(world + 0x40ull * (static_cast<std::uint64_t>(from) + i), fixed.data(), sizeof fixed);
        ++rig.bones_sized;
    }
}

}  // namespace

PauseBody PauseBodyOf(CoopPuppet::Guest& guest, std::uint64_t actor, std::uint64_t link_actor,
                      const CoopPauseBody::Switches& sw) {
    PauseBody out;
    std::lock_guard lock(g_pause_body_mutex);
    if (g_pause_rig && (g_pause_rig->actor != actor || !sw.on)) {   // (another actor, or turned off: ours taken off)
        g_pause_body_local.store(0, std::memory_order_relaxed);
        if (g_pause_rig->actor == actor) {
            UnapplyPauseBody(*g_pause_rig, guest);
            SizePauseRoot(guest, g_pause_rig->skel.object, 1.0f);
        }
        {
            std::lock_guard draw(g_draw_mutex);
            g_draw_scale.erase(g_pause_rig->actor);
        }
        g_pause_rig.reset();
    }
    if (!sw.on || actor == 0 || link_actor == 0) return out;
    if (!g_pause_rig) {
        const auto hers = FindSkeleton(guest, actor);
        const auto his = FindSkeleton(guest, link_actor);
        if (!hers || !his) return out;
        const auto dst = ReadBind(guest, *hers);
        const auto src = ReadBind(guest, *his);
        if (dst.empty() || src.empty()) return out;
        PauseRig rig;
        rig.actor = actor;
        rig.skel = *hers;
        rig.r = MakeRetarget(src, dst);
        rig.from.assign(dst.size(), -1);
        for (std::size_t i = 0; i < rig.r.to.size(); ++i)
            if (rig.r.to[i] >= 0 && static_cast<std::size_t>(rig.r.to[i]) < rig.from.size()) rig.from[rig.r.to[i]] = static_cast<int>(i);
        rig.proportions = rig.r.hips_src_bind[1] > 0.8f && ProportionsWanted();   // (as WriteMapped's SourceProportions)
        rig.sw = sw;
        rig.tracker.Reset(hers->count);
        g_pause_rig = std::move(rig);
        out.made = true;
    }
    PauseRig& rig = *g_pause_rig;
    out.mapped = rig.r.mapped;
    out.corrected = rig.r.corrected;
    out.adult = rig.proportions;
    if (rig.r.mapped == 0) return out;
    if (!rig.proportions && !sw.kid) {   // (a kid's close-up: Link's animation as it is)
        // (coop_saria_mask.h) ... but her mask stand-in held on her head, where a mask on her goes
        bool has_mount = false;
        for (const Retarget::Mount& mt : rig.r.mounts) has_mount = has_mount || mt.name == CoopSariaOutfit::kMaskBone;
        rig.mask_only = CoopSariaMask::HoldsKidCloseUp(CoopSariaMask::TheSwitches(), false, has_mount);
        if (!rig.mask_only || !HoldPauseMask(rig, guest)) {
            g_pause_body_local.store(rig.mask_only ? rig.skel.local : 0, std::memory_order_relaxed);
            if (!rig.mask_only) return out;
        }
        g_pause_body_local.store(rig.skel.local, std::memory_order_relaxed);
        out.local = rig.skel.local;
        out.mask_only = true;
        out.times = rig.mask_held;
        return out;
    }
    rig.mask_only = false;
    if (!(rig.sw == sw)) {   // (the draw's way changed at run time: mapped again from the animation's values)
        UnapplyPauseBody(rig, guest);
        SizePauseRoot(guest, rig.skel.object, 1.0f);
        rig.sw = sw;
    }
    // (restore: the puppet step neither writes nor takes off: the update maps before it builds her world matrices
    // and puts the animation's values back after, and it may be between the two on another thread right now)
    if (!rig.sw.restore && !ApplyPauseBody(rig, guest, false)) return out;
    g_pause_body_local.store(rig.skel.local, std::memory_order_relaxed);
    out.local = rig.skel.local;
    out.draw = DrawScaleFor(actor);
    out.times = rig.mapped;
    out.in_update = rig.in_update;
    out.root_sized = rig.root_sized;
    out.first = rig.first;
    out.end = rig.end;
    out.bones_sized = rig.bones_sized;
    out.restored = rig.restored;
    return out;
}

void ForgetPauseBodyOf(std::uint64_t local) {
    std::lock_guard lock(g_pause_body_mutex);
    if (!g_pause_rig || g_pause_rig->skel.local != local) return;
    g_pause_body_local.store(0, std::memory_order_relaxed);
    {
        std::lock_guard draw(g_draw_mutex);
        g_draw_scale.erase(g_pause_rig->actor);
    }
    g_pause_rig.reset();
}

void SetLog(std::function<void(const std::string&)> log, bool debug, bool as_too) {
    State& s = S();
    std::lock_guard lock(s.mutex);
    s.log = std::move(log);
    {
        std::lock_guard lock2(g_after_mutex);
        g_after_log = s.log;
    }
    s.debug = debug;
    s.no_as = !as_too;
}

bool Drives(std::uint8_t number, std::uint64_t now_ms) {
    State& s = S();
    std::lock_guard lock(s.mutex);
    if (!s.no_as || number == 0 || number >= s.tracks.size()) return false;
    std::uint64_t last = 0;
    for (const auto& [skeleton, track] : s.tracks[number]) last = std::max(last, track.last_ms());
    return last != 0 && now_ms - std::min(now_ms, last) < kFreshMs;
}

namespace {

// Calc thread, under the lock: the pose for `actor` (a puppet or a piece in
// its hands) from `number`'s poses of that skeleton, written. Nothing when
// no pose of its skeleton has come.
enum class Wrote { none, written, refused };
Wrote WriteFor(State& s, CoopPuppet::Guest& guest, std::uint8_t number, std::uint64_t actor,
               std::uint64_t now_ms, const Pose* given = nullptr) {
    const auto skel = FindSkeleton(guest, actor);
    if (!skel) return Wrote::none;
    const std::uint32_t id = SkeletonId(skel->count, skel->model);
    std::optional<Pose> pose;
    if (given != nullptr) {
        if (given->skeleton == id) pose = *given;   // (a local Player's own pose: its puppet, coop_local_saria.h)
    } else if (number == 0) {
        if (!s.debug) return Wrote::none;
        if (s.outbox && s.outbox->skeleton == id) {
            pose = s.outbox;  // the debug puppet mirrors us
        } else {
            for (const Pose& p : s.pieces_outbox) {
                if (p.skeleton == id) pose = p;
            }
        }
    } else {
        const auto& tracks = s.tracks[number];
        if (const auto it = tracks.find(id); it != tracks.end()) pose = it->second.At(now_ms);
    }
    if (!pose && skel->model.rfind("Player_", 0) != 0 && !skel->model.empty()) {
        // Another model (Saria): a pose of a skeleton we know the bones of, retargeted by name.
        std::optional<Pose> from;
        if (given != nullptr) {
            if (s.binds.count(given->skeleton)) from = *given;
        } else if (number == 0) {
            if (s.debug && s.outbox && s.binds.count(s.outbox->skeleton)) from = s.outbox;
        } else {
            for (const auto& [sid, track] : s.tracks[number])
                if (s.binds.count(sid)) { from = track.At(now_ms); if (from) break; }
        }
        if (!from) return Wrote::none;
        const std::uint64_t key = (std::uint64_t{from->skeleton} << 32) | id;
        auto it = s.retargets.find(key);
        if (it == s.retargets.end()) {
            const auto dst = ReadBind(guest, *skel);
            if (dst.empty()) return Wrote::refused;
            it = s.retargets.emplace(key, MakeRetarget(s.binds[from->skeleton], dst)).first;
            // (local split's player 2: her own resting face and expressions under the face map, coop_face_own.h.
            // A network puppet keeps her bind, as before.)
            bool own_face = false;
            if (given != nullptr)
                if (const auto own = CoopFaceOwn::Pack()) own_face = it->second.face.SetOwn(*own);
            if (own_face && s.log) {
                const CoopFace::Settings fs = CoopFace::SettingsFromEnv();
                s.log(std::string("coop: face: her own resting face under the face map (") + (fs.rest ? "rest" : "off: her bind") +
                      "), expressions " + (fs.rest && fs.own_expr && it->second.face.OwnExpressions() ? "her own" : "his moves"));
            }
            if (s.log && !s.retarget_logged[key]) {
                s.retarget_logged[key] = true;
                char line[200];
                std::snprintf(line, sizeof line, "coop: pose: retarget onto %s (%u bones): %zu bones mapped by name, %zu with a bind "
                              "correction, hips x%.3f", skel->model.c_str(), skel->count, it->second.mapped, it->second.corrected,
                              it->second.ratio);
                s.log(line);
                if (!it->second.eye_note.empty()) s.log("coop: pose: retarget eyes (bind correction pre/post):" + it->second.eye_note);
            }
        }
        if (it->second.mapped == 0) return Wrote::refused;
        return WriteMapped(s, guest, *skel, actor, *from, it->second) ? Wrote::written : Wrote::refused;
    }
    if (!pose) return Wrote::none;
    return WritePose(s, guest, actor, *pose) ? Wrote::written : Wrote::refused;
}

}  // namespace

// (research, 2026-11-16, for the offline Ocarina simulation) LICHII_COOP_OCARINA_DUMP=<dir>: once per age, about 3 s
// after the test puppet's Ocarina reached full weight, both skeletons (our Link's and the puppet's) and the pieces they
// hold: every bone's name, parent, local (flags, scale, game rows, translation) and world matrix (the game's skeleton
// update's array, 4x4 rows), plus each actor's place, rotation rows and draw scale. Files <dir>/<age>-link.txt and
// <age>-saria.txt (and -piece<N>). Nothing without the switch.
// The hand bind's correction (coop_ocarina.h, BindCorrection; LICHII_COOP_HAND_BIND_FIX=1 on, off by default since round
// 2 showed it does not take in a game). While a puppet's
// accessory is on its hand (HandBind), its drawn model in the hand bone's frame is measured once the identity bind has
// been drawn; an offset (round 2: the belt's Accessory1 offset, 133 degrees and 10 cm) gets its inverse registered for
// HandBind to write; then checked, and if the item is still off the other reading of the block's 3x3 is tried, then
// none (identity, as before). Each step waits a few frames for the game to draw the bind written.
struct BindFix {
    int frames = 0;
    int stage = 0;          // 0 measure, 1 check, 2 check transposed, 3 done
    bool holds = false;     // done: on the hand (corrected, or no offset); else the correction was dropped
    CoopOcarina::BindOffset offset;
};
std::map<std::uint64_t, BindFix> g_bind_fixes;   // bind block -> its state (calc thread only)
// Whether the hand bind fix has this block: measuring or checking it, or done with it on the hand (ATTACH stands aside).
bool BindFixHolds(std::uint64_t block) {
    if (!CoopOcarina::HandBindFixOn() || block == 0) return false;
    const auto it = g_bind_fixes.find(block);
    return it != g_bind_fixes.end() && (it->second.stage < 3 || it->second.holds);
}
static void CorrectHandBinds(CoopPuppet::Guest& guest, const std::vector<std::pair<std::uint8_t, std::uint64_t>>& puppets,
                             const std::function<void(const std::string&)>& log) {
    if (!CoopOcarina::HandBindFixOn()) return;
    // (Link's own puppets are left as they were unless LICHII_COOP_HAND_BIND_FIX=all)
    static const bool all = [] { const char* e = std::getenv("LICHII_COOP_HAND_BIND_FIX"); return e && std::string_view(e) == "all"; }();
    using Fix = BindFix;
    auto& fixes = g_bind_fixes;
    constexpr float kDoneDeg = 1.5f, kDoneMetres = 0.003f;
    constexpr int kWait = 4;
    const auto read_word = [&guest](std::uint64_t a) -> std::optional<std::uint64_t> {
        std::uint64_t w = 0;
        return guest.Read(a, &w, 8) ? std::optional<std::uint64_t>(w) : std::nullopt;
    };
    using HB = CoopOcarina::HandBind;
    for (const auto& [number, actor] : puppets) {
        if (actor == 0) continue;
        {
            std::lock_guard lock(g_ocarina_mutex);
            const auto it = g_ocarina_state.find(actor);
            if (it == g_ocarina_state.end() || !it->second.playing) continue;
        }
        const std::uint64_t block = HB::Find(read_word, actor);
        const auto word = block ? read_word(block + HB::kBindBone) : std::nullopt;
        if (!word) continue;
        const std::uint64_t hand = (*word >> 16) & 0xffff;
        if (hand != HB::kSariaHandBone && hand != HB::kHandBone && hand != HB::kAdultHandBone) continue;   // (on the belt)
        const auto skel = FindSkeleton(guest, actor);
        if (!skel || (!all && skel->model.rfind("Player_", 0) == 0)) continue;
        const std::uint64_t oca = HB::FindActor(read_word, actor);
        const auto item = oca ? FindSkeleton(guest, oca) : std::nullopt;
        std::uint64_t world = 0, item_world = 0;
        if (!skel || !item || hand >= skel->count || !ReadValue(guest, skel->object + 0x20, world) || world == 0 ||
            !ReadValue(guest, item->object + 0x20, item_world) || item_world == 0)
            continue;
        std::array<float, 16> bone{}, drawn{};
        if (!guest.Read(world + 0x40ull * hand, bone.data(), sizeof bone) ||
            !guest.Read(item_world + 0x40ull * (item->count > 1 ? 1u : 0u), drawn.data(), sizeof drawn))
            continue;
        Fix& f = fixes[block];
        if (f.stage == 3 || ++f.frames < kWait) continue;
        f.frames = 0;
        const CoopOcarina::BindOffset now = CoopOcarina::MeasureBindOffset(bone, drawn);
        const bool on_hand = now.degrees < kDoneDeg && now.metres < kDoneMetres;
        char line[220];
        if (f.stage == 0) {
            if (on_hand) {
                f.stage = 3;
                f.holds = true;
                std::snprintf(line, sizeof line, "coop: hand bind: P%u's held accessory is on its hand (%.1f deg, %.1f mm): no correction",
                              static_cast<unsigned>(number), now.degrees, now.metres * 1000);
            } else {
                f.offset = now;
                CoopOcarina::SetBindWords(block, CoopOcarina::PackBindMatrix(CoopOcarina::BindCorrection(now, false)));
                f.stage = 1;
                std::snprintf(line, sizeof line, "coop: hand bind: P%u's held accessory is %.1f deg and %.1f mm off its hand "
                              "(offset t %.3f %.3f %.3f): its inverse written as the bind", static_cast<unsigned>(number), now.degrees, now.metres * 1000,
                              now.translation[0], now.translation[1], now.translation[2]);
            }
        } else if (on_hand) {
            const bool transposed = f.stage == 2;
            f.stage = 3;
            f.holds = true;
            std::snprintf(line, sizeof line, "coop: hand bind: P%u corrected%s: %.1f deg, %.1f mm off its hand", static_cast<unsigned>(number),
                          transposed ? " (transposed)" : "", now.degrees, now.metres * 1000);
        } else if (f.stage == 1) {
            CoopOcarina::SetBindWords(block, CoopOcarina::PackBindMatrix(CoopOcarina::BindCorrection(f.offset, true)));
            f.stage = 2;
            std::snprintf(line, sizeof line, "coop: hand bind: P%u still %.1f deg, %.1f mm off: trying the 3x3 transposed",
                          static_cast<unsigned>(number), now.degrees, now.metres * 1000);
        } else {
            CoopOcarina::ClearBindWords(block);
            f.stage = 3;
            std::snprintf(line, sizeof line, "coop: hand bind: P%u still %.1f deg, %.1f mm off: correction dropped (identity)",
                          static_cast<unsigned>(number), now.degrees, now.metres * 1000);
        }
        if (log) log(line);
    }
}

// (LICHII_COOP_OCARINA_ATTACH: on by default, =0 off; the fallback of the hand bind fix, CorrectHandBinds) An other-model
// puppet's Ocarina, while it plays, put on its
// Weapon_R as drawn: round 2 showed Link's Ocarina actor and model exactly on his Weapon_R (identity bind), but Saria's
// 133 degrees and 12 cm off hers, at unit scale, matching no bone of her skeleton, her bind, nor her own animation's
// pose (Coop/ocarina-sim, sim 2026-11-16) while her Weapon_R itself is at her lips. So after the pose is written the
// Ocarina actor's place and rows (and its pending ones, +0x358/+0x364) and its model's world matrices are set from her
// Weapon_R's world matrix (with her draw scale, as her hands). Whether the game keeps them until it draws is what the
// test showed: it does (round 2, adult, module bcc1af82: level, the mouthpiece at her lips, front and side). It stands
// aside while the hand bind fix (CorrectHandBinds, LICHII_COOP_HAND_BIND_FIX) measures a block or has corrected it, and
// acts when that fix is off or dropped its correction.
static void AttachHeldOcarinas(CoopPuppet::Guest& guest, const std::vector<std::pair<std::uint8_t, std::uint64_t>>& puppets) {
    static const bool on = [] { const char* e = std::getenv("LICHII_COOP_OCARINA_ATTACH"); return !(e && *e == '0'); }();
    if (!on) return;
    static std::map<std::uint64_t, int> weapon_of;   // puppet local array -> its Weapon_R
    const auto read_word = [&guest](std::uint64_t a) -> std::optional<std::uint64_t> {
        std::uint64_t w = 0;
        return guest.Read(a, &w, 8) ? std::optional<std::uint64_t>(w) : std::nullopt;
    };
    for (const auto& [number, actor] : puppets) {
        if (actor == 0) continue;
        {
            std::lock_guard lock(g_ocarina_mutex);
            const auto it = g_ocarina_state.find(actor);
            if (it == g_ocarina_state.end() || !it->second.playing) continue;
        }
        const auto skel = FindSkeleton(guest, actor);
        if (!skel || skel->model.rfind("Player_", 0) == 0) continue;   // (Link's own puppets: the game's attach is right)
        auto wi = weapon_of.find(skel->local);
        if (wi == weapon_of.end()) {
            int found = -1;
            const auto bind = ReadBind(guest, *skel);
            for (std::size_t i = 0; i < bind.size(); ++i)
                if (bind[i].name == "Weapon_R") found = static_cast<int>(i);
            wi = weapon_of.emplace(skel->local, found).first;
        }
        if (wi->second < 0) continue;
        std::uint64_t world = 0;
        if (!ReadValue(guest, skel->object + 0x20, world) || world == 0) continue;
        std::array<float, 16> wr{}, root{};
        Vec3 position{};
        if (!guest.Read(world + 0x40ull * static_cast<std::uint64_t>(wi->second), wr.data(), sizeof wr) ||
            !guest.Read(world, root.data(), sizeof root) ||
            !guest.Read(actor + CoopPuppet::addr::kActorPosition, position.data(), sizeof position))
            continue;
        const std::uint64_t oca = CoopOcarina::HandBind::FindActor(read_word, actor);
        if (oca == 0) continue;
        if (BindFixHolds(CoopOcarina::HandBind::Find(read_word, actor))) continue;   // (the bind fix has it)
        const HeldPose p = HeldItemPose(wr, position, Vec3{root[12], root[13], root[14]});
        guest.Write(oca + CoopPuppet::addr::kActorPosition, p.position.data(), sizeof p.position);
        guest.Write(oca + CoopPuppet::addr::kActorPositionRequest, p.position.data(), sizeof p.position);
        guest.Write(oca + CoopPuppet::addr::kActorRotation, p.rows.data(), sizeof p.rows);
        guest.Write(oca + CoopPuppet::addr::kActorRotationRequest, p.rows.data(), sizeof p.rows);
        if (const auto item = FindSkeleton(guest, oca)) {   // (its Root and Skl_Root, both on the hand: identity binds)
            std::uint64_t iw = 0;
            if (ReadValue(guest, item->object + 0x20, iw) && iw != 0)
                for (std::uint32_t b = 0; b < std::min<std::uint32_t>(item->count, 2); ++b)
                    guest.Write(iw + 0x40ull * b, wr.data(), sizeof wr);
        }
    }
}

static void DumpOcarina(CoopPuppet::Guest& guest, std::uint64_t player,
                        const std::vector<std::pair<std::uint8_t, std::uint64_t>>& puppets) {
    static const std::string dir = [] { const char* e = std::getenv("LICHII_COOP_OCARINA_DUMP"); return std::string(e ? e : ""); }();
    if (dir.empty() || player == 0) return;
    static int frames = 0;
    static std::set<std::string> done;
    std::uint64_t actor = 0;
    for (const auto& [number, a] : puppets) if (number == 0 && a != 0) actor = a;
    if (actor == 0) return;
    float weight = 0.0f;
    {
        std::lock_guard lock(g_ocarina_mutex);
        const auto it = g_ocarina_state.find(actor);
        // (the Ocarina in hand: with LICHII_COOP_OCARINA_BOW=0 and _PLACE=0 OcarinaToMouth never raises the weight,
        // so being held counts as full)
        if (it != g_ocarina_state.end()) weight = it->second.playing ? std::max(it->second.weight, 1.0f) : it->second.weight;
    }
    const auto link = FindSkeleton(guest, player), puppet = FindSkeleton(guest, actor);
    if (weight < 0.99f || !link || !puppet) { frames = 0; return; }
    struct One { std::string who; Skeleton skel; std::uint64_t actor; };
    std::vector<One> all{{"link", *link, player}, {"saria", *puppet, actor}};
    // (the sim agent's diagnostic) each one's Ocarina actor: its model skeleton (Skl_Root's world), its actor matrix and
    // its model bind (bone word and 3x4 matrix), as drawn
    const auto read_word = [&guest](std::uint64_t a) -> std::optional<std::uint64_t> {
        std::uint64_t w = 0;
        return guest.Read(a, &w, 8) ? std::optional<std::uint64_t>(w) : std::nullopt;
    };
    for (const std::uint64_t owner : {player, actor}) {
        const std::uint64_t oca = CoopOcarina::HandBind::FindActor(read_word, owner);
        if (oca == 0) continue;
        if (const auto sk = FindSkeleton(guest, oca))
            all.push_back({std::string(owner == player ? "link" : "saria") + "-ocarina-" + sk->model, *sk, oca});
    }
    for (const std::uint64_t owner : {player, actor}) {
        int n = 0;
        for (const std::uint64_t piece : HeldPieces(guest, owner))
            if (const auto sk = FindSkeleton(guest, piece))
                all.push_back({std::string(owner == player ? "link" : "saria") + "-piece" + std::to_string(n++) + "-" + sk->model, *sk, 0});
    }
    {
        std::lock_guard lock(g_after_mutex);
        for (const One& o : all) g_world_of.try_emplace(o.skel.local, 0);
    }
    if (++frames != 90) return;
    static int takes = 0;   // (one dump per take-out: the first as <age>-*.txt, the next with -2, -3 ...)
    const std::string age0 = link->model == "Player_Adult" ? "adult" : "child";
    const std::string age = done.insert(age0).second ? age0 : age0 + "-" + std::to_string(++takes + 1);
    for (const One& o : all) {
        const std::string path = dir + "/" + age + "-" + o.who + ".txt";
        std::FILE* f = std::fopen(path.c_str(), "w");
        if (!f) continue;
        std::uint64_t world = 0;
        {
            std::lock_guard lock(g_after_mutex);
            world = g_world_of[o.skel.local];
        }
        // (no update of this skeleton seen through the hook: the skeleton object's own world pointer, +0x20 as the
        // update's x0 has it, checked by a bone count that matches)
        std::uint64_t world_own = 0;
        if (guest.Read(o.skel.object + 0x20, &world_own, sizeof world_own) && world == 0) world = world_own;
        const char* bow = std::getenv("LICHII_COOP_OCARINA_BOW");
        const char* place = std::getenv("LICHII_COOP_OCARINA_PLACE");
        std::fprintf(f, "# model %s, %u bones, locals 0x%llx, world 0x%llx (object+0x20: 0x%llx); ocarina held; "
                        "LICHII_COOP_OCARINA_BOW=%s LICHII_COOP_OCARINA_PLACE=%s (unset = on)\n",
                     o.skel.model.c_str(), o.skel.count, static_cast<unsigned long long>(o.skel.local),
                     static_cast<unsigned long long>(world), static_cast<unsigned long long>(world_own),
                     bow ? bow : "unset", place ? place : "unset");
        if (o.actor != 0) {
            float pos[3]{}, rot[9]{};
            guest.Read(o.actor + CoopPuppet::addr::kActorPosition, pos, sizeof pos);
            guest.Read(o.actor + CoopPuppet::addr::kActorRotation, rot, sizeof rot);
            std::fprintf(f, "# actor position %.4f %.4f %.4f rotation rows %.5f %.5f %.5f | %.5f %.5f %.5f | %.5f %.5f %.5f draw scale %.4f\n",
                         pos[0], pos[1], pos[2], rot[0], rot[1], rot[2], rot[3], rot[4], rot[5], rot[6], rot[7], rot[8], DrawScaleFor(o.actor));
            if (o.who.find("-ocarina-") != std::string::npos) {
                const auto read_word2 = [&guest](std::uint64_t a) -> std::optional<std::uint64_t> {
                    std::uint64_t w = 0;
                    return guest.Read(a, &w, 8) ? std::optional<std::uint64_t>(w) : std::nullopt;
                };
                const std::uint64_t owner = o.who.rfind("link", 0) == 0 ? player : actor;
                const std::uint64_t block = CoopOcarina::HandBind::Find(read_word2, owner);
                std::uint64_t bone = 0;
                float bind[12]{};
                if (block != 0) {
                    guest.Read(block + CoopOcarina::HandBind::kBindBone, &bone, 8);
                    guest.Read(block + CoopOcarina::HandBind::kBindMatrix, bind, sizeof bind);
                }
                std::fprintf(f, "# model bind block 0x%llx: bone word 0x%llx (bone %llu), matrix %.5f %.5f %.5f %.5f | %.5f %.5f %.5f %.5f | %.5f %.5f %.5f %.5f\n",
                             static_cast<unsigned long long>(block), static_cast<unsigned long long>(bone),
                             static_cast<unsigned long long>((bone >> 16) & 0xffff), bind[0], bind[1], bind[2], bind[3],
                             bind[4], bind[5], bind[6], bind[7], bind[8], bind[9], bind[10], bind[11]);
            }
        }
        std::fprintf(f, "# i name parent | flags | scale sx sy sz | rows r00 r01 r02 r10 r11 r12 r20 r21 r22 | t tx ty tz | world m0..m15 (rows: p' = p * M)\n");
        const auto names = ReadBind(guest, o.skel);
        std::vector<LocalMtx> locals(o.skel.count);
        const bool have_l = guest.Read(o.skel.local, locals.data(), locals.size() * sizeof(LocalMtx));
        std::vector<float> wm(std::size_t{o.skel.count} * 16, 0.0f);
        const bool have_w = world != 0 && guest.Read(world, wm.data(), wm.size() * sizeof(float));
        for (std::uint32_t i = 0; i < o.skel.count; ++i) {
            const std::string name = i < names.size() ? names[i].name : "?";
            const int parent = i < names.size() ? names[i].parent : -1;
            std::fprintf(f, "%u %s %d | ", i, name.c_str(), parent);
            if (have_l) {
                const LocalMtx& m = locals[i];
                std::fprintf(f, "%08x | %.6f %.6f %.6f | %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f | %.6f %.6f %.6f | ", m.flags,
                             m.scale[0], m.scale[1], m.scale[2], m.rows[0], m.rows[1], m.rows[2], m.rows[4], m.rows[5], m.rows[6],
                             m.rows[8], m.rows[9], m.rows[10], m.translation[0], m.translation[1], m.translation[2]);
            } else {
                std::fprintf(f, "- | - | - | - | ");
            }
            if (have_w) {
                for (int k = 0; k < 16; ++k) std::fprintf(f, "%.6f ", wm[std::size_t{i} * 16 + k]);
            } else {
                std::fprintf(f, "-");
            }
            std::fprintf(f, "\n");
        }
        std::fclose(f);
        if (g_after_log) g_after_log("coop: pose: ocarina dump: wrote " + path + (have_w ? "" : " (no world array seen)"));
    }
}

void OnCalcFrame(CoopPuppet::Guest& guest, std::uint64_t main_base,
                 const std::vector<std::pair<std::uint8_t, std::uint64_t>>& puppets,
                 std::uint64_t now_ms,
                 const std::vector<std::pair<std::uint8_t, std::uint64_t>>& sources) {
    State& s = S();
    std::lock_guard lock(s.mutex);
    const std::uint64_t player = main_base != 0 ? FindPlayer(guest, main_base) : 0;
    if (player != 0) {
        if (auto local = ReadLocal(s, guest, player)) {
            if (!s.binds.count(local->skeleton)) {   // (our skeleton's bones, for retargeting onto other models)
                if (const auto sk = FindSkeleton(guest, player)) {
                    auto b = ReadBind(guest, *sk);
                    if (!b.empty()) s.binds[local->skeleton] = std::move(b);
                }
            }
            s.last_size = local->bones.size();
            s.outbox = std::move(local);
            s.pieces_outbox.clear();
            for (const std::uint64_t piece : HeldPieces(guest, player)) {
                if (const auto skel = FindSkeleton(guest, piece)) {
                    if (auto pose = ReadPiece(guest, *skel)) {
                        s.pieces_outbox.push_back(std::move(*pose));
                    }
                }
            }
            ++s.outbox_serial;
        }
    }
    DumpOcarina(guest, player, puppets);
    // (local split, coop_local_saria.h) A puppet driven by a local Player of this game: that Player's own pose this
    // frame, and the pieces in its hands, as ours are read for the test puppet.
    struct Driven {
        Pose body;
        std::vector<Pose> pieces;
    };
    std::map<std::uint8_t, Driven> driven;
    for (const auto& [number, source] : sources) {
        if (source == 0) continue;
        State::Source& src = s.sources[source];
        if (source == player && src.first.empty() && !s.first.empty()) {
            // (coop_local_ocarina_p2_show.h: player 1's Link lends her his Ocarina pose) his first pose and the bones
            // that moved this session, as ours are kept above, so his whole pose goes to her from the first frame
            src.first = s.first, src.moving = s.moving, src.model = s.local_model;
        }
        auto body = ReadMoving(src.first, src.moving, src.model, guest, source);
        if (!body) continue;
        if (!s.binds.count(body->skeleton)) {   // (its bones, for the retarget onto her model)
            if (const auto sk = FindSkeleton(guest, source)) {
                auto b = ReadBind(guest, *sk);
                if (!b.empty()) s.binds[body->skeleton] = std::move(b);
            }
        }
        Driven d{std::move(*body), {}};
        for (const std::uint64_t piece : HeldPieces(guest, source)) {
            if (const auto skel = FindSkeleton(guest, piece)) {
                if (auto pose = ReadPiece(guest, *skel)) d.pieces.push_back(std::move(*pose));
            }
        }
        driven[number] = std::move(d);
    }
    if (s.sources.size() > sources.size() + 4) {   // (Players gone: their reads forgotten)
        for (auto it = s.sources.begin(); it != s.sources.end();) {
            const bool used = std::any_of(sources.begin(), sources.end(), [&](const auto& p) { return p.second == it->first; });
            it = used ? std::next(it) : s.sources.erase(it);
        }
    }
    for (const auto& [number, actor] : puppets) {
        if (const auto d = driven.find(number); actor != 0 && d != driven.end()) {
            if (WriteFor(s, guest, number, actor, now_ms, &d->second.body) == Wrote::written) ++s.written;
            for (const std::uint64_t piece : HeldPieces(guest, actor)) {
                for (const Pose& p : d->second.pieces) {
                    if (WriteFor(s, guest, number, piece, now_ms, &p) == Wrote::written) {
                        ++s.pieces_written;
                        break;
                    }
                }
            }
            continue;
        }
        if (actor == 0 || number >= s.tracks.size()) continue;
        const Wrote body = WriteFor(s, guest, number, actor, now_ms);
        if (body == Wrote::written) {
            ++s.written;
        } else if (body == Wrote::refused ||
                   (number != 0 && !s.tracks[number].empty())) {
            ++s.refused;  // poses come, none of this puppet's skeleton (age)
        }
        for (const std::uint64_t piece : HeldPieces(guest, actor)) {
            const Wrote w = WriteFor(s, guest, number, piece, now_ms);
            if (w == Wrote::written) {
                ++s.pieces_written;
            }
        }
    }
    CorrectHandBinds(guest, puppets, s.log);
    AttachHeldOcarinas(guest, puppets);
    if (s.written_last.size() > kWrittenKeep) {
        s.written_last.erase(s.written_last.begin(),
                             s.written_last.end() - static_cast<std::ptrdiff_t>(kWrittenKeep));
    }
    if (s.debug && now_ms - s.log_ms >= 1000) {
        s.log_ms = now_ms;
        // Facing, for checking that a puppet turns with its player: ours and
        // each puppet's, from the actor's rotation (+0x328).
        std::string facing = "; yaw ours " + YawText(guest, player);
        for (const auto& [number, actor] : puppets) {
            facing += ", P" + std::to_string(number) + " " + YawText(guest, actor);
        }
        Say(s, (s.local_model.empty() ? std::string("?") : s.local_model) + " " +
                   std::to_string(s.first.size()) + " bones, " + std::to_string(s.last_size) +
                   " moving; " + std::to_string(s.sent) + " sent/s, " +
                   std::to_string(s.received) + " received/s, " + std::to_string(s.written) +
                   " written/s, " + std::to_string(s.refused) + " refused/s; held pieces " +
                   std::to_string(s.pieces_outbox.size()) + " ours, " +
                   std::to_string(s.pieces_sent_n) + " sent/s, " + std::to_string(s.pieces_written) +
                   " written/s; last write kept " +
                   std::to_string(s.kept) + ", overwritten " + std::to_string(s.overwritten) +
                   facing);
        s.sent = s.received = s.written = s.refused = s.kept = s.overwritten = 0;
        s.pieces_sent_n = s.pieces_written = 0;
    }
}

namespace {

std::vector<proto::PoseBone> Encode(const Pose& pose) {
    std::vector<proto::PoseBone> bones;
    bones.reserve(pose.bones.size());
    for (const BonePose& b : pose.bones) {
        proto::PoseBone out;
        out.bone = b.bone;
        out.flags = b.flags;
        if (b.rotation) out.rotation = Pack(*b.rotation);
        if (b.translation) out.translation = PackUnit(*b.translation);
        if (b.scale) out.scale = PackUnit(*b.scale);
        bones.push_back(out);
    }
    return bones;
}

}  // namespace

std::vector<proto::PlayerPose> TakeOutgoing(std::uint64_t server_now_us, std::uint64_t now_ms) {
    std::vector<proto::PlayerPose> out;
    State& s = S();
    std::lock_guard lock(s.mutex);
    if (!s.outbox || s.outbox_serial == s.sent_serial ||
        now_ms - s.last_send_ms < 1000 / kSendHz) {
        return out;
    }
    s.sent_serial = s.outbox_serial;
    s.last_send_ms = now_ms;
    proto::PlayerPose body;
    body.time = {server_now_us, ++s.sequence};
    body.skeleton = s.outbox->skeleton;
    // Sent even with no bone changed: the receiver keeps its puppet's pose
    // fresh (Drives) and its blend interval right.
    static const std::size_t face_send = [] {
        const char* on = std::getenv("LICHII_COOP_FACE_SEND");
        if (on && *on == '0') return std::size_t{0};
        const char* n = std::getenv("LICHII_COOP_FACE_SEND_BONES");
        const long v = n ? std::strtol(n, nullptr, 10) : static_cast<long>(kFaceSendBones);
        return v >= 0 && v <= static_cast<long>(kMaxSendBones) ? static_cast<std::size_t>(v) : kFaceSendBones;
    }();
    const std::vector<char>* face = nullptr;
    if (face_send > 0) {
        auto it = s.face_masks.find(body.skeleton);
        if (it == s.face_masks.end()) {
            if (const auto b = s.binds.find(body.skeleton); b != s.binds.end()) {
                std::vector<CoopFace::Bone> bones;
                for (const BindBone& x : b->second) bones.push_back(CoopFace::Bone{x.name, x.parent, x.t, x.q});
                it = s.face_masks.emplace(body.skeleton, CoopFace::FaceMask(bones)).first;
            }
        }
        if (it != s.face_masks.end()) face = &it->second;
    }
    body.bones = s.picker.Pick(body.skeleton, Encode(*s.outbox), now_ms, kMaxSendBones, face, face_send);
    out.push_back(std::move(body));
    ++s.sent;
    // Each piece in our hands as a pose of its own skeleton: when it changed,
    // or now and then while it holds still (a late joiner, a lost packet).
    for (const Pose& piece : s.pieces_outbox) {
        std::vector<proto::PoseBone> bones = Encode(piece);
        auto& last = s.pieces_sent[piece.skeleton];
        if (last.ms != 0 && last.bones == bones && now_ms - last.ms < kPieceRefreshMs) continue;
        last.bones = bones;
        last.ms = now_ms;
        proto::PlayerPose m;
        m.time = {server_now_us, ++s.sequence};
        m.skeleton = piece.skeleton;
        m.bones = std::move(bones);
        out.push_back(std::move(m));
        ++s.pieces_sent_n;
    }
    std::erase_if(s.pieces_sent, [&](const auto& kv) {
        return now_ms - kv.second.ms > 10 * kPieceRefreshMs;  // put away long ago
    });
    return out;
}

void Send(coop::net::Client& client, std::uint64_t now_ms) {
    for (const proto::PlayerPose& m : TakeOutgoing(client.server_now_us(), now_ms)) {
        client.send(m);
    }
}

void OnEvent(const coop::net::Event& event, std::uint64_t now_ms) {
    if (event.kind != coop::net::EventKind::message) return;
    const auto* m = std::get_if<proto::PlayerPose>(&event.message);
    if (m == nullptr) return;
    Receive(*m, now_ms);
}

void Receive(const proto::PlayerPose& m, std::uint64_t now_ms) {
    Pose pose;
    pose.skeleton = m.skeleton;
    pose.bones.reserve(m.bones.size());
    for (const proto::PoseBone& b : m.bones) {
        BonePose out;
        out.bone = b.bone;
        out.flags = b.flags;
        if (b.rotation) out.rotation = Unpack(*b.rotation);
        if (b.translation) out.translation = UnpackUnit(*b.translation);
        if (b.scale) out.scale = UnpackUnit(*b.scale);
        pose.bones.push_back(out);
    }
    State& s = S();
    std::lock_guard lock(s.mutex);
    if (m.player_number == 0 || m.player_number >= s.tracks.size()) return;
    auto& tracks = s.tracks[m.player_number];
    auto& track = tracks[m.skeleton];
    track.Push(track.Fill(std::move(pose)), now_ms);
    // Skeletons not heard from for a while (a piece put away, the other age).
    std::erase_if(tracks, [&](const auto& kv) {
        return now_ms - std::min(now_ms, kv.second.last_ms()) > kTrackForgetMs;
    });
    while (tracks.size() > kMaxTracks) {
        auto oldest = tracks.begin();
        for (auto it = tracks.begin(); it != tracks.end(); ++it) {
            if (it->second.last_ms() < oldest->second.last_ms()) oldest = it;
        }
        tracks.erase(oldest);
    }
    ++s.received;
}

void AfterSkeletonCopy(std::uint64_t object, int first, int end,
                       const std::function<bool(std::uint64_t, void*, std::size_t)>& read,
                       const std::function<bool(std::uint64_t, const void*, std::size_t)>& write) {
    std::uint64_t local = 0, world = 0;
    if (!read(object + 0x18, &local, 8) || local == 0) return;
    read(object + 0x20, &world, 8);
    const bool after = std::exchange(t_updated_object, 0) == object;   // (wrap 22's after phase)
    PauseBodyInUpdate(local, world, first, end, after, read, write);   // (the pause close-up's Saria: her body as in play)
    CoopLocalPiecePose::InUpdate(object, local, world, first, end, after, read, write);   // (local split: her pieces posed as her Player's)
    std::lock_guard lock(g_after_mutex);
    {   // (research, once each) a skeleton update whose WORLD array is a retarget target's "local" array
        static std::atomic<int> said{0};
        if (world != 0 && g_after.count(world) && said.fetch_add(1) < 3 && g_after_log)
            g_after_log("coop: pose: retarget: the skeleton update " + std::to_string(object) + " writes its world matrices into the array we write as locals (" +
                        std::to_string(world) + "); its locals are at " + std::to_string(local));
    }
    const auto it = g_after.find(local);
    if (it == g_after.end()) return;
    const auto fit = g_facing.find(local);
    for (const AfterEntry& e : it->second) {
        if (e.bone < first || e.bone >= end) continue;
        const std::uint64_t at = local + std::uint64_t{e.bone} * addr::kLocalStride;
        float rows[12];
        std::copy_n(e.rows, 12, rows);
        if (fit != g_facing.end() && static_cast<int>(e.bone) == fit->second.root && fit->second.err != 0.0f) {
            // (a model with a physics body is drawn at the body's turn, not the actor's: its Root turned by the
            // difference, about the up axis, so it faces where the actor does)
            const float c = std::cos(fit->second.err), sn = std::sin(fit->second.err);
            const float ry[9] = {c, 0, sn, 0, 1, 0, -sn, 0, c};
            float out[12]{};
            for (int r = 0; r < 3; ++r)
                for (int col = 0; col < 3; ++col)
                    out[r * 4 + col] = ry[r * 3 + 0] * rows[0 * 4 + col] + ry[r * 3 + 1] * rows[1 * 4 + col] +
                                       ry[r * 3 + 2] * rows[2 * 4 + col];
            std::copy_n(out, 12, rows);
        }
        if (e.rows_too) write(at + 0x20, rows, sizeof(rows));
        if (e.has_t) write(at + 0x50, e.t, sizeof(e.t));
        if (e.has_s) write(at + 0x10, e.sc, sizeof(e.sc));
        if (e.clear_zero) {
            std::uint32_t flags = 0;
            if (read(at, &flags, 4) && (flags & kLocalRotTransZero) != 0) {
                flags &= ~kLocalRotTransZero;
                write(at, &flags, 4);
            }
        }
    }
}

void AfterSkeletonUpdate(std::uint64_t object, int first, int end,
                         const std::function<bool(std::uint64_t, void*, std::size_t)>& read) {
    t_updated_object = object;   // (the AfterSkeletonCopy that follows on this thread is the update's after call)
    std::uint64_t local = 0, world = 0;
    if (!read(object + 0x18, &local, 8) || local == 0 || !read(object + 0x20, &world, 8) || world == 0) return;
    std::lock_guard lock(g_after_mutex);
    if (const auto wit = g_world_of.find(local); wit != g_world_of.end()) wit->second = world;
    const auto fit = g_facing.find(local);
    if (fit != g_facing.end() && fit->second.pod >= 0 && g_after_log && (++fit->second.pod_logged % 120) == 1) {
        // (research) gear on the back mount: does the game's update reach the bone, and where does it put it
        float w[16]{};
        const int pb = fit->second.pod;
        const bool in = pb >= first && pb < end;
        for (int b : {pb, fit->second.measure}) {
            if (b < 0) continue;
            read(world + 0x40ull * static_cast<std::uint64_t>(b), w, sizeof(w));
            char line[400];
            std::snprintf(line, sizeof line, "coop: pose: back mount world: update [%d,%d) %s bone %d: %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f",
                          first, end, in ? "covers" : "skips", b, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11], w[12], w[13], w[14], w[15]);
            g_after_log(line);
        }
    }
    if (fit != g_facing.end() && fit->second.oc_on && g_after_log && fit->second.oc_weapon >= first &&
        fit->second.oc_weapon < end && fit->second.oc_head >= first && fit->second.oc_head < end &&
        fit->second.oc_lip >= first && fit->second.oc_lip < end && (++fit->second.oc_logged % 60) == 1) {
        // (research) where the game draws the Ocarina's mouthpiece against her lips, and its axes against her head
        // (world rows: p' = p * M, rows 0-2 the axes, row 3 the place)
        AfterFacing& f = fit->second;
        float hw[16]{}, lw[16]{}, dw[16]{}, ww[16]{};
        read(world + 0x40ull * static_cast<std::uint64_t>(f.oc_head), hw, sizeof hw);
        read(world + 0x40ull * static_cast<std::uint64_t>(f.oc_lip), lw, sizeof lw);
        if (f.oc_lip_down >= first && f.oc_lip_down < end) read(world + 0x40ull * static_cast<std::uint64_t>(f.oc_lip_down), dw, sizeof dw);
        else std::copy_n(lw, 16, dw);
        read(world + 0x40ull * static_cast<std::uint64_t>(f.oc_weapon), ww, sizeof ww);
        const auto row = [](const float* m, int i) { return Vec3{m[i * 4], m[i * 4 + 1], m[i * 4 + 2]}; };
        const auto unit = [](Vec3 v) { const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 1e-9f) for (float& x : v) x /= l; return v; };
        const auto dot = [](const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
        Vec3 mp{};
        for (int c = 0; c < 3; ++c)
            mp[c] = kOcarinaMouthpiece[0] * ww[c] + kOcarinaMouthpiece[1] * ww[4 + c] + kOcarinaMouthpiece[2] * ww[8 + c] + ww[12 + c];
        Vec3 lip{};
        for (int c = 0; c < 3; ++c) lip[c] = (lw[12 + c] + dw[12 + c]) / 2;
        const float scale = std::sqrt(dot(row(ww, 0), row(ww, 0)));
        const Vec3 up = unit(row(hw, 0)), fwd = unit(row(hw, 1)), side = unit(row(hw, 2));
        const Vec3 ox = unit(row(ww, 0)), oy = unit(row(ww, 1));
        char line[400];
        std::snprintf(line, sizeof line,
                      "coop: pose: ocarina drawn: mouthpiece %.3f from the lips (world units, bone scale %.2f); "
                      "Ocarina x on head up/fwd/side %.2f %.2f %.2f, y %.2f %.2f %.2f",
                      Dist(mp, lip), scale, dot(ox, up), dot(ox, fwd), dot(ox, side), dot(oy, up), dot(oy, fwd), dot(oy, side));
        g_after_log(line);
    }
    if (fit == g_facing.end() || fit->second.measure < first || fit->second.measure >= end || fit->second.actor == 0)
        return;
    AfterFacing& f = fit->second;
    float w[16]{}, m[9]{};
    if (!read(world + 0x40ull * static_cast<std::uint64_t>(f.measure), w, sizeof(w)) || !read(f.actor + 0x328, m, sizeof(m)))
        return;
    // drawn yaw: the Root's world vectors as the actor's matrix rows (YawText's atan2(m[2], m[8]))
    const float drawn = std::atan2(w[2], w[10]);
    const float wanted = std::atan2(m[2], m[8]);
    float d = wanted - drawn + f.err;
    while (d > 3.14159265f) d -= 6.2831853f;
    while (d < -3.14159265f) d += 6.2831853f;
    if ((++f.logged % 240) == 1 && g_after_log) {
        char line[400];
        std::snprintf(line, sizeof line, "coop: pose: facing: drawn %.0f, wanted %.0f, correction %.0f (degrees); hips world row0 %.2f %.2f %.2f row1 %.2f %.2f %.2f row2 %.2f %.2f %.2f",
                      drawn * 57.2958f, wanted * 57.2958f, d * 57.2958f, w[0], w[1], w[2], w[4], w[5], w[6], w[8], w[9], w[10]);
        g_after_log(line);
    }
    f.err = d;
}

void SetOcarinaPlaying(std::uint64_t actor, bool playing) {
    std::lock_guard lock(g_ocarina_mutex);
    if (!playing) {
        const auto it = g_ocarina_state.find(actor);
        if (it != g_ocarina_state.end()) it->second.playing = false;
        return;
    }
    g_ocarina_state[actor].playing = true;
}

void SetTandemRide(std::uint64_t actor, bool riding) {
    std::lock_guard lock(g_tandem_mutex);
    if (!riding) {
        const auto it = g_tandem_state.find(actor);
        if (it != g_tandem_state.end()) it->second.riding = false;
        return;
    }
    g_tandem_state[actor].riding = true;
}

Quat OcarinaArc(const Vec3& a, const Vec3& b, float f, float max_rad) {
    const auto len = [](const Vec3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };
    const float la = len(a), lb = len(b);
    if (la < 1e-6f || lb < 1e-6f) return {0, 0, 0, 1};
    const Vec3 x{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    const float lx = len(x);
    if (lx < 1e-9f) return {0, 0, 0, 1};
    const float d = (a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / (la * lb);
    const float angle = std::min(std::acos(std::clamp(d, -1.0f, 1.0f)) * f, max_rad);
    const float sn = std::sin(angle / 2) / lx;
    return {x[0] * sn, x[1] * sn, x[2] * sn, std::cos(angle / 2)};
}

bool TwoBoneIk(const Vec3& root, const Vec3& joint, const Vec3& end, const Vec3& target, Quat& upper, Quat& lower) {
    upper = lower = Quat{0, 0, 0, 1};
    const Vec3 rj = Sub(joint, root), je = Sub(end, joint), rt = Sub(target, root);
    const float a = Dist(joint, root), b = Dist(end, joint), c0 = Dist(target, root);
    if (a < 1e-6f || b < 1e-6f || c0 < 1e-6f) return false;
    const float c = std::clamp(c0, std::fabs(a - b) + 1e-4f, a + b - 1e-4f);
    const Vec3 d{rt[0] / c0, rt[1] / c0, rt[2] / c0};
    // the bend's plane: the joint's side of the root-target line as it is (else any side square to it)
    const float along = rj[0] * d[0] + rj[1] * d[1] + rj[2] * d[2];
    Vec3 n{rj[0] - along * d[0], rj[1] - along * d[1], rj[2] - along * d[2]};
    float ln = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (ln < 1e-5f) {
        const Vec3 t = std::fabs(d[0]) < 0.9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        n = {d[1] * t[2] - d[2] * t[1], d[2] * t[0] - d[0] * t[2], d[0] * t[1] - d[1] * t[0]};
        ln = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    }
    for (float& v : n) v /= ln;
    const float cos_a = std::clamp((a * a + c * c - b * b) / (2 * a * c), -1.0f, 1.0f);
    const float sin_a = std::sqrt(std::max(0.0f, 1 - cos_a * cos_a));
    const Vec3 joint_to{root[0] + a * (cos_a * d[0] + sin_a * n[0]), root[1] + a * (cos_a * d[1] + sin_a * n[1]),
                        root[2] + a * (cos_a * d[2] + sin_a * n[2])};
    upper = OcarinaArc(rj, Sub(joint_to, root), 1.0f, 4.0f);
    const Vec3 je2 = Rotate(upper, je);   // (the lower bone carried by the upper's turn)
    const Vec3 end_to{root[0] + d[0] * c, root[1] + d[1] * c, root[2] + d[2] * c};
    lower = OcarinaArc(je2, Sub(end_to, joint_to), 1.0f, 4.0f);
    return c0 <= a + b && c0 >= std::fabs(a - b);
}

Quat OcarinaFrame(const Vec3& forward, const Vec3& up, const Quat& now, float rise) {
    const auto norm = [](Vec3 v) {
        const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (l > 1e-9f) for (float& x : v) x /= l;
        return v;
    };
    const auto cross = [](const Vec3& a, const Vec3& b) {
        return Vec3{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    };
    const auto dot = [](const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const Vec3 f = norm(forward);
    Vec3 u = norm(up);
    const float fu = dot(u, f);
    u = norm(Vec3{u[0] - fu * f[0], u[1] - fu * f[1], u[2] - fu * f[2]});
    // the tube (+y) from the body back into the mouth, rising; the body (x) level across, on the side it is now
    const Vec3 y = norm(Vec3{-f[0] * std::cos(rise) + u[0] * std::sin(rise), -f[1] * std::cos(rise) + u[1] * std::sin(rise),
                             -f[2] * std::cos(rise) + u[2] * std::sin(rise)});
    Vec3 x = norm(cross(y, u));
    const Vec3 x_now = Rotate(now, Vec3{1, 0, 0}), z_now = Rotate(now, Vec3{0, 0, 1});
    Vec3 z = cross(x, y);
    if (dot(x, x_now) + dot(z, z_now) < 0) {
        x = Vec3{-x[0], -x[1], -x[2]};
        z = cross(x, y);
    }
    // (the rows of the game's form are the axes; its quaternion is the maths one's conjugate)
    return QInv(RowsToQuat(Rows{x[0], x[1], x[2], y[0], y[1], y[2], z[0], z[1], z[2]}));
}

HeldPose HeldItemPose(const std::array<float, 16>& bone_world, const Vec3& owner_position, const Vec3& owner_root_world) {
    HeldPose p;
    for (int c = 0; c < 3; ++c) p.position[c] = bone_world[12 + c] + (owner_position[c] - owner_root_world[c]);
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) p.rows[r * 3 + c] = bone_world[c * 4 + r];
    return p;
}

Quat OcarinaHold(const Quat& head_now, const Quat& head_before, const Quat& hand) {
    return Normalised(QMul(head_now, QMul(QInv(head_before), hand)));
}

Vec3 RotateBy(const Quat& q, const Vec3& v) { return Rotate(q, v); }

float DrawScaleFor(std::uint64_t actor) {
    std::lock_guard lock(g_draw_mutex);
    const auto it = g_draw_scale.find(actor);
    return it == g_draw_scale.end() ? 1.0f : it->second;
}

std::optional<SkeletonView> SkeletonViewOf(CoopPuppet::Guest& guest, std::uint64_t actor) {
    const auto skel = actor != 0 ? FindSkeleton(guest, actor) : std::nullopt;
    if (!skel) return std::nullopt;
    SkeletonView v;
    v.local = skel->local;
    v.count = skel->count;
    v.model = skel->model;
    if (!ReadValue(guest, skel->object + 0x20, v.world)) v.world = 0;
    return v;
}

std::vector<int> BoneIndicesOf(CoopPuppet::Guest& guest, std::uint64_t actor, const std::vector<std::string>& names) {
    std::vector<int> out(names.size(), -1);
    const auto skel = actor != 0 ? FindSkeleton(guest, actor) : std::nullopt;
    if (!skel) return out;
    const auto bind = ReadBind(guest, *skel);
    for (std::size_t i = 0; i < bind.size(); ++i)
        for (std::size_t n = 0; n < names.size(); ++n)
            if (out[n] < 0 && bind[i].name == names[n]) out[n] = static_cast<int>(i);
    return out;
}

}  // namespace CoopPose
