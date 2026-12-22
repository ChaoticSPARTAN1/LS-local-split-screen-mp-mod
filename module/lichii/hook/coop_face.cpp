// SPDX-License-Identifier: GPL-3.0-or-later
// A face of another model on a puppet (coop_face.h). The reference for the maths is
// tools/puppet_pack/saria_face.py, which also checks a player's dump.
#include "coop_face.h"

#include "coop_face_own.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <mutex>
#include <sstream>
#include <tuple>

namespace CoopFace {

namespace {

constexpr Quat kIdentity{0, 0, 0, 1};

Quat QMul(const Quat& a, const Quat& b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
Quat QInv(const Quat& q) { return {-q[0], -q[1], -q[2], q[3]}; }
Quat QNorm(const Quat& q) {
    const float n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    return n < 1e-12f ? kIdentity : Quat{q[0] / n, q[1] / n, q[2] / n, q[3] / n};
}
Vec3 Add(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 Scale(const Vec3& a, float k) { return {a[0] * k, a[1] * k, a[2] * k}; }
float Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Vec3 Unit(const Vec3& a) {
    const float n = std::sqrt(Dot(a, a));
    return n < 1e-12f ? Vec3{0, 0, 0} : Scale(a, 1.0f / n);
}
Vec3 Rotate(const Quat& q, const Vec3& v) {
    const Quat p = QMul(QMul(q, Quat{v[0], v[1], v[2], 0.0f}), QInv(q));
    return {p[0], p[1], p[2]};
}
Quat AxisAngle(const Vec3& axis, float rad) {
    const Vec3 a = Unit(axis);
    const float h = std::sin(rad / 2);
    return QNorm({a[0] * h, a[1] * h, a[2] * h, std::cos(rad / 2)});
}
// The turn q taken t of the way (t above 1: more of it).
Quat SlerpIdentity(Quat q, float t) {
    q = QNorm(q);
    if (q[3] < 0) q = {-q[0], -q[1], -q[2], -q[3]};
    const float half = std::acos(std::clamp(q[3], -1.0f, 1.0f));
    const float s = std::sin(half);
    if (s < 1e-7f) return kIdentity;
    const float k = std::sin(half * t) / s;
    return QNorm({q[0] * k, q[1] * k, q[2] * k, std::cos(half * t)});
}
// From a toward b, t of the way (0 to 1), and the same for offsets.
Quat QSlerp(const Quat& a, Quat b, float t) {
    if (t <= 0.0f) return a;
    if (a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0) b = {-b[0], -b[1], -b[2], -b[3]};
    return QNorm(QMul(a, SlerpIdentity(QMul(QInv(a), b), t)));
}
Vec3 Lerp(const Vec3& a, const Vec3& b, float t) { return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t}; }

// The pack's lid poses (SetPackLidPoses), for every Map made after.
std::mutex g_pack_mutex;
std::optional<LidPoses> g_pack_poses;

// The signed angle (radians) about `axis` from v0 to v1, both seen along the axis.
float AngleAbout(const Vec3& axis, const Vec3& v0, const Vec3& v1) {
    const Vec3 a = Unit(axis);
    const Vec3 p0 = Sub(v0, Scale(a, Dot(v0, a))), p1 = Sub(v1, Scale(a, Dot(v1, a)));
    return std::atan2(Dot(Cross(p0, p1), a), Dot(p0, p1));
}

// Her bone <- the source's, first found (child Link's brows: the moving bone under the helper; his middle brow).
struct Alias {
    std::string_view dst;
    std::array<std::string_view, 2> src;
};
constexpr std::array<Alias, 5> kAliases{{{"Eyebrow", {"Eyebrow", "Eyebrow_1"}},
                                         {"Eyebrow_In_L", {"Eyebrow_In_1_L", "Eyebrow_In_L"}},
                                         {"Eyebrow_In_R", {"Eyebrow_In_1_R", "Eyebrow_In_R"}},
                                         {"Eyebrow_Mid_L", {"Eyebrow_Mid_1_L", "Eyebrow_Mid_L"}},
                                         {"Eyebrow_Mid_R", {"Eyebrow_Mid_1_R", "Eyebrow_Mid_R"}}}};

bool Starts(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }
bool Ends(std::string_view s, std::string_view p) { return s.size() >= p.size() && s.substr(s.size() - p.size()) == p; }

int IndexOf(const std::vector<Bone>& bones, std::string_view name) {
    for (std::size_t i = 0; i < bones.size(); ++i)
        if (bones[i].name == name) return static_cast<int>(i);
    return -1;
}

float ParseGain(const char* v, float fallback) {
    if (v == nullptr || *v == '\0') return fallback;
    char* end = nullptr;
    const float f = std::strtof(v, &end);
    return end != v && f >= 0.0f && f <= 2.0f ? f : fallback;
}

}  // namespace

Group GroupOf(std::string_view n) {
    if (Starts(n, "Eyelid_Up")) return Group::lids_up;
    if (Starts(n, "Eyelid_Down")) return Group::lids_down;
    if (Starts(n, "Eyeball_")) return Group::eyes;
    if (Starts(n, "Eyebrow")) return Group::brows;
    if (Starts(n, "Ear_")) return Group::ears;
    for (std::string_view p : {"Lip_", "Chin", "Cheek_", "SmileLine_", "Nose", "Teeth_", "Tongue_"})
        if (Starts(n, p)) return Group::mouth;
    return Group::other;
}

std::string_view GroupName(Group g) {
    static constexpr std::array<std::string_view, kGroups> kNames{"lids_up", "lids_down", "eyes", "brows",
                                                                  "ears",    "mouth",     "other"};
    return kNames[static_cast<std::size_t>(g)];
}

bool IsHelper(std::string_view name) { return Starts(name, "Ph_"); }

std::string_view LidModeName(LidMode m) {
    switch (m) {
    case LidMode::bones: return "bones";
    case LidMode::swing: return "swing";
    case LidMode::own: return "own";
    default: return "automatic";
    }
}

std::optional<LidPoses> ParseLidPoses(std::string_view text) {
    LidPoses out;
    bool open = false;
    std::istringstream in{std::string(text)};
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream f(line);
        std::string kind;
        if (!(f >> kind) || kind[0] == '#') continue;
        if (kind == "open") {
            if (f >> out.open) open = true;
        } else if (kind == "shut") {
            float a = 0, b = 0;
            if (f >> a >> b) out.sources.emplace_back(a, b);
        } else if (kind == "closed" || kind == "angry") {
            LidPoses::Local l;
            if (f >> l.bone >> l.q[0] >> l.q[1] >> l.q[2] >> l.q[3] >> l.t[0] >> l.t[1] >> l.t[2]) {
                l.q = QNorm(l.q);
                (kind == "closed" ? out.closed : out.angry).push_back(std::move(l));
            }
        }
    }
    if (!open || out.closed.empty()) return std::nullopt;
    return out;
}

void SetPackLidPoses(std::optional<LidPoses> poses) {
    const std::lock_guard lock(g_pack_mutex);
    g_pack_poses = std::move(poses);
}

std::vector<char> FaceSet(const std::vector<Bone>& bones) {
    std::vector<char> out(bones.size(), 0);
    const int root = IndexOf(bones, "Face_Root");
    if (root < 0) return out;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        int j = static_cast<int>(i);
        for (int depth = 0; j >= 0 && j != root && depth < 512; ++depth) j = bones[j].parent;
        if (j == root || bones[i].name == "Ear_L" || bones[i].name == "Ear_R") out[i] = 1;
    }
    return out;
}

std::vector<char> FaceMask(const std::vector<Bone>& bones) {
    std::vector<char> out = FaceSet(bones);
    for (std::size_t i = 0; i < bones.size(); ++i)
        if (out[i] && IsHelper(bones[i].name)) out[i] = 0;
    return out;
}

Settings SettingsFrom(const std::function<const char*(const char*)>& env) {
    Settings s;
    if (const char* v = env("LICHII_COOP_FACE"); v && *v == '0') s.on = false;
    if (const char* v = env("LICHII_COOP_FACE_OFF"); v) {
        std::string_view list(v);
        while (!list.empty()) {
            const auto comma = list.find(',');
            const std::string_view item = list.substr(0, comma);
            list = comma == std::string_view::npos ? std::string_view() : list.substr(comma + 1);
            if (item == "lids") {
                s.group_on[static_cast<std::size_t>(Group::lids_up)] = false;
                s.group_on[static_cast<std::size_t>(Group::lids_down)] = false;
            }
            for (std::size_t g = 0; g < kGroups; ++g)
                if (item == GroupName(static_cast<Group>(g))) s.group_on[g] = false;
        }
    }
    if (const char* v = env("LICHII_COOP_FACE_LIDS"); v) {
        const std::string_view m(v);
        s.lids = m == "bones" ? LidMode::bones : m == "swing" ? LidMode::swing : m == "own" ? LidMode::own : LidMode::automatic;
    }
    const float lid = ParseGain(env("LICHII_COOP_FACE_LID_GAIN"), 1.0f);
    s.gain[static_cast<std::size_t>(Group::lids_up)] = lid;
    s.gain[static_cast<std::size_t>(Group::lids_down)] = lid;
    s.gain[static_cast<std::size_t>(Group::brows)] = ParseGain(env("LICHII_COOP_FACE_BROW_GAIN"), kSoftGain);
    s.gain[static_cast<std::size_t>(Group::mouth)] = ParseGain(env("LICHII_COOP_FACE_MOUTH_GAIN"), kSoftGain);
    s.gain[static_cast<std::size_t>(Group::eyes)] = ParseGain(env("LICHII_COOP_FACE_EYE_GAIN"), 1.0f);
    s.move = ParseGain(env("LICHII_COOP_FACE_MOVE"), 1.0f);
    s.brow_tilt = ParseGain(env("LICHII_COOP_FACE_BROW_TILT"), 1.0f);
    s.angry_lids = ParseGain(env("LICHII_COOP_FACE_ANGRY_LIDS"), 0.0f);   // (off: ChaoticSPARTAN1, only her rig's, A/B first)
    if (const char* v = env("LICHII_COOP_FACE_REST"); v && *v == '0') s.rest = false;
    if (const char* v = env("LICHII_COOP_FACE_MODE"); v && std::string_view(v) == "own") s.own_expr = true;
    return s;
}

Settings SettingsFromEnv() {
    static const Settings s = SettingsFrom([](const char* n) { return std::getenv(n); });
    return s;
}

std::vector<Map::Rel> Map::Worlds(const std::vector<Bone>& bones, const std::vector<char>& member,
                                  const std::function<Rel(int)>& local) {
    // (each member in the face's frame; a parent that is no member is the frame itself: the face's bones hang off
    // the frame directly or through members)
    std::vector<Rel> out(bones.size());
    for (std::size_t i = 0; i < bones.size(); ++i) {
        if (!member[i]) continue;
        const Rel l = local(static_cast<int>(i));
        const int p = bones[i].parent;
        if (p >= 0 && member[p]) {
            out[i].q = QNorm(QMul(out[p].q, l.q));
            out[i].p = Add(out[p].p, Rotate(out[p].q, l.p));
        } else {
            out[i] = {QNorm(l.q), l.p};
        }
    }
    return out;
}

Map::Eyes Map::FindEyes(const std::vector<Bone>& bones, const std::vector<Rel>& bind) {
    Eyes e;
    const int cl = IndexOf(bones, "Eyeball_Root_L"), cr = IndexOf(bones, "Eyeball_Root_R");
    if (cl < 0 || cr < 0) return e;
    e.axis = Unit(Sub(bind[cl].p, bind[cr].p));
    const std::array<std::string_view, 2> sides{"L", "R"};
    for (std::size_t k = 0; k < 2; ++k) {
        const std::string side(sides[k]);
        const int c = k == 0 ? cl : cr;
        const int ur = IndexOf(bones, "Eyelid_Up_" + side), ue = IndexOf(bones, "Eyelid_Up_Mid_" + side);
        const int dr = IndexOf(bones, "Eyelid_Down_" + side), de = IndexOf(bones, "Eyelid_Down_Mid_" + side);
        if (ur < 0 || ue < 0 || dr < 0 || de < 0) return Eyes{};
        Eye& eye = e.eye[k];
        eye.centre = bind[c].p;
        eye.up = {ur, ue, Sub(bind[ue].p, eye.centre), 1.0f};
        eye.down = {dr, de, Sub(bind[de].p, eye.centre), 1.0f};
        const float span = AngleAbout(e.axis, eye.up.v, eye.down.v);
        eye.span = std::fabs(span);
        eye.up.sign = span > 0 ? 1.0f : -1.0f;
        eye.down.sign = -eye.up.sign;
    }
    e.ok = true;
    return e;
}

Map::Map(const std::vector<Bone>& src, const std::vector<Bone>& dst) : src_(src), dst_(dst) {
    src_face_ = FaceSet(src_);
    dst_face_ = FaceSet(dst_);
    pair_of_.assign(dst_.size(), -1);
    dst_group_.resize(dst_.size());
    std::map<std::string, int, std::less<>> src_at;
    for (std::size_t i = 0; i < src_.size(); ++i)
        if (src_face_[i] && !IsHelper(src_[i].name)) src_at.emplace(src_[i].name, static_cast<int>(i));
    for (std::size_t d = 0; d < dst_.size(); ++d) {
        dst_group_[d] = GroupOf(dst_[d].name);
        if (!dst_face_[d] || IsHelper(dst_[d].name)) continue;
        std::array<std::string_view, 2> cands{dst_[d].name, ""};
        for (const Alias& a : kAliases)
            if (a.dst == dst_[d].name) cands = a.src;
        int found = -1;
        for (std::string_view c : cands) {
            if (c.empty()) continue;
            const auto it = src_at.find(c);
            if (it != src_at.end()) { found = it->second; break; }
        }
        if (found < 0) {
            missing_.push_back(dst_[d].name);
            continue;
        }
        pair_of_[d] = found;
        pairs_.emplace_back(static_cast<int>(d), found);
    }
    src_bind_ = Worlds(src_, src_face_, [&](int i) { return Rel{src_[i].q, src_[i].t}; });
    dst_bind_ = Worlds(dst_, dst_face_, [&](int i) { return Rel{dst_[i].q, dst_[i].t}; });
    {   // the faces' size: the eyes' distance apart
        const auto iod = [](const std::vector<Bone>& b, const std::vector<Rel>& w) {
            const int l = IndexOf(b, "Eyeball_L"), r = IndexOf(b, "Eyeball_R");
            if (l < 0 || r < 0) return 0.0f;
            const Vec3 d = Sub(w[l].p, w[r].p);
            return std::sqrt(Dot(d, d));
        };
        const float a = iod(src_, src_bind_), b = iod(dst_, dst_bind_);
        ratio_ = a > 1e-6f && b > 1e-6f ? b / a : 1.0f;
    }
    src_eyes_ = FindEyes(src_, src_bind_);
    dst_eyes_ = FindEyes(dst_, dst_bind_);
    if (src_eyes_.ok && dst_eyes_.ok && src_eyes_.Opening() > 1e-3f) {
        const float a = src_eyes_.Opening(), b = dst_eyes_.Opening();
        lid_ratio_ = b / a;
        lid_mode_ = std::fabs(b - a) / b < 0.08f ? LidMode::bones : LidMode::swing;
    }
    // the faces' up: the model's up (+y) in each face's frame (Head_2, else Head) at bind
    const auto model_up = [](const std::vector<Bone>& bones, Vec3& up) {
        int frame = IndexOf(bones, "Head_2");
        // (a Head_2 the face does not hang under is no face frame: Saria's newer pack has a bone of that name for
        // the masks, a renamed spare leaf far from her head, coop_saria_outfit.h. Her frame stays her Head, so her
        // face is exactly as with the older pack. Link's Head_2 is above his Face_Root: as before.)
        if (frame >= 0) {
            bool above = false;
            for (int i = IndexOf(bones, "Face_Root"), depth = 0;
                 i >= 0 && static_cast<std::size_t>(i) < bones.size() && depth < 512; ++depth) {
                if (i == frame) {
                    above = true;
                    break;
                }
                i = bones[i].parent;
            }
            if (!above) frame = -1;
        }
        if (frame < 0) frame = IndexOf(bones, "Head");
        std::vector<int> chain;
        for (int i = frame, depth = 0; i >= 0 && static_cast<std::size_t>(i) < bones.size() && depth < 512; ++depth) {
            chain.push_back(i);
            i = bones[i].parent;
        }
        Quat q = kIdentity;
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) q = QNorm(QMul(q, bones[*it].q));
        if (!chain.empty()) up = Unit(Rotate(QInv(q), Vec3{0, 1, 0}));
    };
    model_up(dst_, up_);
    model_up(src_, src_up_);
    for (std::size_t k = 0; k < 2; ++k) {   // her brows, side by side (the brow tilt)
        const std::string side = k == 0 ? "_L" : "_R";
        Brow& b = brows_[k];
        b.in = IndexOf(dst_, "Eyebrow_In" + side);
        b.mid = IndexOf(dst_, "Eyebrow_Mid" + side);
        b.out = IndexOf(dst_, "Eyebrow_Out" + side);
        if (b.in < 0 || b.mid < 0 || b.out < 0 || pair_of_[b.in] < 0 || pair_of_[b.mid] < 0 || pair_of_[b.out] < 0)
            continue;
        Vec3 along = Sub(dst_bind_[b.out].p, dst_bind_[b.in].p);
        along = Unit(Sub(along, Scale(up_, Dot(along, up_))));
        b.ok = Dot(along, along) > 0.5f;
        b.along = along;
    }
    lid_mode_old_ = lid_mode_;
    std::optional<LidPoses> pack;
    {
        const std::lock_guard lock(g_pack_mutex);
        pack = g_pack_poses;
    }
    if (pack) SetLidPoses(*pack);
}

bool Map::SetLidPoses(const LidPoses& poses) {
    if (!src_eyes_.ok || !dst_eyes_.ok) return false;
    constexpr float kDeg = 3.14159265f / 180.0f;
    const float mine = dst_eyes_.Opening() / kDeg, his = src_eyes_.Opening() / kDeg;
    if (std::fabs(mine - poses.open) > kPoseMatchDeg) return false;   // (not her skeleton's)
    bool found = false;
    float shut = 0.0f;
    for (const auto& [bind, gap_mm] : poses.sources)
        if (std::fabs(his - bind) <= kPoseMatchDeg) { shut = gap_mm / 1000.0f; found = true; }
    if (!found || std::min(LidGap(src_bind_, 0), LidGap(src_bind_, 1)) - shut < 0.002f) return false;   // (none for him)
    std::vector<Own> closed(dst_.size()), angry(dst_.size());
    bool any = false, any_angry = false;
    for (const auto& [list, into, flag] : {std::tuple{&poses.closed, &closed, &any}, std::tuple{&poses.angry, &angry, &any_angry}}) {
        for (const LidPoses::Local& l : *list) {
            const int d = IndexOf(dst_, l.bone);
            if (d < 0 || !dst_face_[d] || (dst_group_[d] != Group::lids_up && dst_group_[d] != Group::lids_down)) continue;
            (*into)[d] = Own{true, l.q, l.t};
            *flag = true;
        }
    }
    if (!any) return false;
    closed_ = std::move(closed);
    angry_ = std::move(angry);
    own_angry_ = any_angry;
    src_shut_ = shut;
    own_ok_ = true;
    lid_mode_ = LidMode::own;
    return true;
}

float Map::LidGap(const std::vector<Rel>& worlds, std::size_t eye) const {
    const Eye& e = src_eyes_.eye[eye];
    return Dot(Sub(worlds[e.up.edge].p, worlds[e.down.edge].p), src_up_);
}

std::array<float, 2> Map::Closing(const std::vector<Rel>& now) const {
    std::array<float, 2> out{0, 0};
    for (std::size_t k = 0; k < 2; ++k) {
        const float bind = LidGap(src_bind_, k);
        out[k] = (bind - LidGap(now, k)) / std::max(1e-6f, (bind - src_shut_) * kLidShutAt);
    }
    return out;
}

std::vector<Map::Own> Map::OwnLocals(const std::array<float, 2>& closing, float mood, const Settings& s,
                                     const std::vector<Bone>& base) const {
    std::vector<Own> out(dst_.size());
    for (std::size_t d = 0; d < dst_.size(); ++d) {
        if (!closed_[d].on && !angry_[d].on) continue;
        const Group g = dst_group_[d];
        if (!s.group_on[static_cast<std::size_t>(g)]) continue;
        const Bone& b = base[d];
        Quat q = b.q;
        Vec3 t = b.t;
        if (mood > 0.0f && angry_[d].on) {
            q = QSlerp(q, angry_[d].q, mood);
            t = Lerp(t, angry_[d].t, mood);
        }
        if (closed_[d].on) {
            const std::size_t eye = Ends(b.name, "_R") ? 1 : 0;
            const float f = std::clamp(closing[eye] * s.gain[static_cast<std::size_t>(g)], 0.0f, 1.0f);
            q = QSlerp(q, closed_[d].q, f);
            t = Lerp(t, closed_[d].t, f);
        }
        out[d] = Own{true, q, t};
    }
    return out;
}

float Map::BrowDropMm(const std::vector<Rel>& next, const std::vector<Rel>& base) const {
    float sum = 0.0f;
    int n = 0;
    for (const Brow& b : brows_) {
        if (!b.ok) continue;
        for (const int d : {b.in, b.mid, b.out}) {
            sum += Dot(Sub(base[d].p, next[d].p), up_);
            ++n;
        }
    }
    return n > 0 ? sum / static_cast<float>(n) * 1000.0f : 0.0f;
}

float Map::SourceBrowDropMm(const std::vector<Rel>& now) const {
    float sum = 0.0f;
    int n = 0;
    for (const Brow& b : brows_) {
        if (!b.ok) continue;
        for (const int d : {b.in, b.mid, b.out}) {
            const int src = pair_of_[d];
            sum += Dot(Sub(src_bind_[src].p, now[src].p), src_up_);
            ++n;
        }
    }
    return n > 0 ? sum / static_cast<float>(n) * 1000.0f : 0.0f;
}

bool Map::SetOwn(const CoopFaceOwn::Data& own) {
    if (!dst_eyes_.ok) return false;
    constexpr float kDeg = 3.14159265f / 180.0f;
    if (std::fabs(dst_eyes_.Opening() / kDeg - own.open) > kPoseMatchDeg) return false;   // (not her skeleton's)
    std::vector<Bone> rest = dst_;
    std::vector<Vec3> scale(dst_.size(), Vec3{1, 1, 1});
    bool any = false;
    for (const CoopFaceOwn::Named& n : own.rest) {
        const int d = IndexOf(dst_, n.bone);
        if (d < 0 || !dst_face_[d] || IsHelper(n.bone)) continue;
        rest[d].q = n.l.q;
        rest[d].t = n.l.t;
        scale[d] = n.l.s;
        any = true;
    }
    if (!any) return false;
    rest_ = std::move(rest);
    rest_s_ = std::move(scale);
    rest_w_ = Worlds(rest_, dst_face_, [&](int i) { return Rel{rest_[i].q, rest_[i].t}; });
    has_rest_ = true;
    has_expr_ = false;
    constexpr std::array<std::string_view, 3> kNames{"angry", "surprise", "hurt"};
    for (std::size_t k = 0; k < kNames.size(); ++k) {
        expr_[k].assign(dst_.size(), Expr{});
        const std::vector<CoopFaceOwn::Named>* pose = own.PoseNamed(kNames[k]);
        if (pose == nullptr) continue;
        for (const CoopFaceOwn::Named& n : *pose) {
            const int d = IndexOf(dst_, n.bone);
            if (d < 0 || !dst_face_[d] || IsHelper(n.bone)) continue;
            expr_[k][d] = Expr{true, n.l.q, n.l.t, n.l.s};
            if (k == 0) has_expr_ = true;   // (her angry face at least)
        }
    }
    return true;
}

bool Map::Writes(int d, const Settings& s) const {
    return pair_of_[d] >= 0 && s.group_on[static_cast<std::size_t>(dst_group_[d])];
}

int Map::Anchor(int d, const Settings& s) const {
    int p = dst_[d].parent;
    for (int depth = 0; p >= 0 && dst_face_[p] && depth < 512; ++depth) {
        if (Writes(p, s)) return p;
        p = dst_[p].parent;
    }
    return -1;
}

std::vector<Write> Map::Apply(const std::function<const Local*(int)>& src_local, const Settings& s) const {
    if (!s.on || pairs_.empty()) return {};
    const auto src_l = [&](int i) {
        const Bone& b = src_[i];
        const Local* l = IsHelper(b.name) ? nullptr : src_local(i);
        return Rel{l && l->q ? QNorm(*l->q) : b.q, l && l->t ? *l->t : b.t};
    };
    const std::vector<Rel> now = Worlds(src_, src_face_, src_l);
    const auto gain = [&](Group g) { return s.gain[static_cast<std::size_t>(g)]; };

    // (swing) per puppet bone: 1 a lid root, with its turn round the eye; 2 another bone of that lid
    std::vector<char> swing(dst_.size(), 0);
    std::vector<Quat> swing_q(dst_.size(), kIdentity);
    LidMode mode = s.lids == LidMode::automatic ? lid_mode_ : s.lids;
    if (mode == LidMode::own && !own_ok_) mode = lid_mode_old_;   // (no poses of hers: the way without them)
    if (mode == LidMode::swing && src_eyes_.ok && dst_eyes_.ok) {
        for (std::size_t k = 0; k < 2; ++k) {
            const Eye& se = src_eyes_.eye[k];
            const Eye& de = dst_eyes_.eye[k];
            for (const bool up : {true, false}) {
                const Group g = up ? Group::lids_up : Group::lids_down;
                if (!s.group_on[static_cast<std::size_t>(g)]) continue;
                const Lid& sl = up ? se.up : se.down;
                const Lid& dl = up ? de.up : de.down;
                const float travel = AngleAbout(src_eyes_.axis, sl.v, Sub(now[sl.edge].p, se.centre)) * sl.sign;
                const float turn = travel * lid_ratio_ * gain(g);
                // (about the axis his lid's root turned about, when it turned: a closing lid's axis leans with the
                // eye's slant, and about the eyes' line alone her inner corners stayed open; else that line)
                Vec3 axis = Scale(dst_eyes_.axis, dl.sign);
                const Quat his = QNorm(QMul(now[sl.root].q, QInv(src_bind_[sl.root].q)));
                if (std::fabs(his[3]) < std::cos(3.0f * 3.14159265f / 180.0f / 2.0f)) {
                    Vec3 lean = Unit({his[0], his[1], his[2]});
                    if (Dot(lean, axis) < 0) lean = Scale(lean, -1.0f);
                    if (Dot(lean, axis) > 0.7f) axis = lean;   // (not a turn some other way: a squint's roll, a look)
                }
                swing[dl.root] = 1;
                swing_q[dl.root] = AxisAngle(axis, turn);
                const std::string side = k == 0 ? "_L" : "_R";
                const std::string prefix = up ? "Eyelid_Up_" : "Eyelid_Down_";
                for (std::size_t d = 0; d < dst_.size(); ++d)
                    if (static_cast<int>(d) != dl.root && pair_of_[d] >= 0 && Starts(dst_[d].name, prefix) &&
                        Ends(dst_[d].name, side))
                        swing[d] = 2;
            }
        }
    }

    // (own lids) her lid bones' locals: her closed pose by how far his eyes are shut
    const std::array<float, 2> closing = mode == LidMode::own ? Closing(now) : std::array<float, 2>{0, 0};

    // What his rest gives her: her bind, or her own resting face (SetOwn), or (her own expressions) her rest gone
    // toward her angry, surprised or hurt face by his brows and eyes.
    const bool rest = s.rest && has_rest_;
    Base base{rest ? &rest_ : &dst_, rest ? &rest_w_ : &dst_bind_, rest ? &rest_s_ : nullptr, nullptr};
    const bool brows = s.group_on[static_cast<std::size_t>(Group::brows)] && Brows();
    std::vector<Bone> expr_bones;
    std::vector<Rel> expr_worlds;
    std::vector<Vec3> expr_scale;
    std::vector<char> direct;
    last_expr_ = {0, 0, 0};
    const bool expr = rest && s.own_expr && has_expr_ && brows;
    if (expr) {
        const float drop = SourceBrowDropMm(now);
        const float shut = std::clamp(std::min(closing[0], closing[1]), 0.0f, 1.0f);
        float angry = std::clamp(drop / kExprDropMm, 0.0f, 1.0f);
        const float surprise = std::clamp(-drop / kExprRiseMm, 0.0f, 1.0f);
        const float hurt = mode == LidMode::own ? angry * shut : 0.0f;
        angry *= 1.0f - hurt;
        last_expr_ = {angry, surprise, hurt};
        expr_bones = rest_;
        expr_scale = rest_s_;
        direct.assign(dst_.size(), 0);
        const std::array<float, 3> w{angry, surprise, hurt};
        for (std::size_t d = 0; d < dst_.size(); ++d) {
            if (!dst_face_[d]) continue;
            for (std::size_t k = 0; k < w.size(); ++k) {
                if (w[k] <= 0.0f || !expr_[k][d].on) continue;
                expr_bones[d].q = QSlerp(expr_bones[d].q, expr_[k][d].q, w[k]);
                expr_bones[d].t = Lerp(expr_bones[d].t, expr_[k][d].t, w[k]);
                expr_scale[d] = Lerp(expr_scale[d], expr_[k][d].s, w[k]);
            }
            if (dst_group_[d] == Group::brows && pair_of_[d] >= 0) direct[d] = 1;
        }
        expr_worlds = Worlds(expr_bones, dst_face_, [&](int i) { return Rel{expr_bones[i].q, expr_bones[i].t}; });
        base = Base{&expr_bones, &expr_worlds, &expr_scale, &direct};
    }
    std::vector<Own> own = mode == LidMode::own ? OwnLocals(closing, 0.0f, s, *base.bones) : std::vector<Own>{};

    std::vector<Rel> next(dst_.size());   // her face bones' new worlds (the frame's space)
    const std::vector<Tilt> none;
    std::vector<Write> out = Pass(src_local, now, s, swing, swing_q, none, own, base, next);
    if (expr) return out;   // (her own brows and her own angry lids are in the base: no tilt, no second pass)
    // Angry lids: her own angry lids by how far her brows dropped (the first pass), under the closing.
    float mood = 0.0f;
    if (mode == LidMode::own && own_angry_ && s.angry_lids > 0.0f && brows) {
        mood = std::clamp(BrowDropMm(next, *base.worlds) / kAngryLidsDropMm, 0.0f, 1.0f) * std::min(s.angry_lids, 1.0f);
        if (mood > 0.0f) own = OwnLocals(closing, mood, s, *base.bones);
    }
    // The brow tilt: per side, the turn about the brow's pivot for the millimetres its bones dropped (the first
    // pass), then the pass again with the brow's bones turned so (and the angry lids).
    std::vector<Tilt> tilt(dst_.size());
    bool any = false;
    for (const Brow& b : brows_) {
        if (s.brow_tilt <= 0.0f || !brows) break;
        if (!b.ok) continue;
        float drop = 0.0f;
        for (const int d : {b.in, b.mid, b.out}) drop += Dot(Sub((*base.worlds)[d].p, next[d].p), up_);
        const float mm = drop / 3.0f * 1000.0f;
        const float deg = std::clamp(kBrowTiltDegPerMm * s.brow_tilt * mm, -kBrowTiltMaxDeg, kBrowTiltMaxDeg);
        if (std::fabs(deg) < 1e-4f) continue;
        Tilt t;
        t.on = true;
        t.q = AxisAngle(Cross(b.along, up_), deg * 3.14159265f / 180.0f);
        t.pivot = Add(next[b.mid].p, Scale(Sub(next[b.out].p, next[b.mid].p), kBrowTiltPivot));
        for (const int d : {b.in, b.mid, b.out}) tilt[d] = t;
        any = true;
    }
    if (!any && mood <= 0.0f) return out;
    return Pass(src_local, now, s, swing, swing_q, any ? tilt : none, own, base, next);
}

std::vector<Write> Map::Pass(const std::function<const Local*(int)>& src_local, const std::vector<Rel>& now,
                             const Settings& s, const std::vector<char>& swing, const std::vector<Quat>& swing_q,
                             const std::vector<Tilt>& tilt, const std::vector<Own>& own, const Base& base,
                             std::vector<Rel>& next) const {
    std::vector<Write> out;
    const std::vector<Rel>& base_w = *base.worlds;
    const auto gain = [&](Group g) { return s.gain[static_cast<std::size_t>(g)]; };
    const Rel frame{};
    const auto rel = [](const Rel& a, const Rel& b) {   // b in a's space
        const Quat ia = QInv(a.q);
        return Rel{QNorm(QMul(ia, b.q)), Rotate(ia, Sub(b.p, a.p))};
    };
    const auto compose = [](const Rel& a, const Rel& b) { return Rel{QNorm(QMul(a.q, b.q)), Add(a.p, Rotate(a.q, b.p))}; };
    std::vector<char> done(dst_.size(), 0);
    for (std::size_t di = 0; di < dst_.size(); ++di) {
        if (!dst_face_[di]) continue;
        const int d = static_cast<int>(di);
        const Bone& b = (*base.bones)[d];
        const Rel parent_now = b.parent >= 0 && done[b.parent] ? next[b.parent] : frame;
        const bool write = Writes(d, s) || swing[d] == 1 || (!own.empty() && own[d].on);
        if (!write) {   // (left as the game has it: her bind)
            next[d] = compose(parent_now, Rel{dst_[d].q, dst_[d].t});
            done[d] = 1;
            continue;
        }
        if (!own.empty() && own[d].on) {   // (her own lids: her local between her open and closed poses)
            out.push_back(Write{d, own[d].q, own[d].t, base.scale != nullptr ? (*base.scale)[d] : Vec3{1, 1, 1}});
            next[d] = compose(parent_now, Rel{own[d].q, own[d].t});
            done[d] = 1;
            continue;
        }
        Rel world;
        Vec3 scale = base.scale != nullptr ? (*base.scale)[d] : Vec3{1, 1, 1};
        if (base.direct != nullptr && (*base.direct)[d]) {   // (her own expression's bone: as the base has it)
            world = compose(parent_now, Rel{b.q, b.t});
        } else if (swing[d] == 1) {   // (the root: turned round the eye's centre, where it sits)
            world = Rel{QNorm(QMul(swing_q[d], base_w[d].q)), base_w[d].p};
        } else {
            const int src = pair_of_[d];
            const int a = Anchor(d, s);
            const int sa = a >= 0 ? pair_of_[a] : -1;
            const Rel& s_anchor_bind = sa >= 0 ? src_bind_[sa] : frame;
            const Rel& d_anchor_bind = a >= 0 ? base_w[a] : frame;
            const Rel s_bind = rel(s_anchor_bind, src_bind_[src]);
            const Rel s_now = rel(sa >= 0 ? now[sa] : frame, now[src]);
            const Rel d_bind = rel(d_anchor_bind, base_w[d]);
            const Quat align = QMul(QInv(d_anchor_bind.q), s_anchor_bind.q);   // his anchor's frame into hers
            Quat turn = QNorm(QMul(s_now.q, QInv(s_bind.q)));
            const Group g = dst_group_[d];
            if (swing[d] == 0 && gain(g) != 1.0f) turn = SlerpIdentity(turn, gain(g));
            turn = QNorm(QMul(QMul(align, turn), QInv(align)));
            Vec3 p = d_bind.p;
            if (swing[d] == 0)   // (a swung lid's other bones: turned as his, not moved)
                p = Add(p, Scale(Rotate(align, Sub(s_now.p, s_bind.p)), ratio_ * s.move * gain(g)));
            world = compose(a >= 0 ? next[a] : frame, Rel{QNorm(QMul(turn, d_bind.q)), p});
            if (!tilt.empty() && tilt[d].on && !(a >= 0 && tilt[a].on)) {   // (the brow tilt: about the brow's pivot)
                const Tilt& t = tilt[d];
                world = Rel{QNorm(QMul(t.q, world.q)), Add(t.pivot, Rotate(t.q, Sub(world.p, t.pivot)))};
            }
            if (const Local* l = IsHelper(src_[src].name) ? nullptr : src_local(src); l && l->s)
                scale = {scale[0] * (*l->s)[0], scale[1] * (*l->s)[1], scale[2] * (*l->s)[2]};
        }
        const Rel local = rel(parent_now, world);
        out.push_back(Write{d, local.q, local.p, scale});
        next[d] = world;
        done[d] = 1;
    }
    return out;
}

}  // namespace CoopFace
