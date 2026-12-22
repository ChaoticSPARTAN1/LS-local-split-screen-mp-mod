// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_pause_face.h"

#include <cstddef>
#include <cstdio>
#include <string_view>
#include <utility>

namespace CoopPauseFace {

Keep KeepFrom(const char* value) {
    if (value == nullptr) return Keep::own;
    const std::string_view v(value);
    if (v == "0" || v == "off" || v == "link") return Keep::hair;
    if (v == "eyes") return Keep::face_eyes_free;
    if (v == "bind") return Keep::face;
    if (v == "rest") return Keep::rest;
    if (v == "blink") return Keep::blink;
    return Keep::own;
}

const char* KeepName(Keep keep) {
    switch (keep) {
    case Keep::hair: return "hair";
    case Keep::face_eyes_free: return "bind, eyes free";
    case Keep::face: return "bind";
    case Keep::rest: return "rest";
    case Keep::blink: return "blink";
    default: return "own";
    }
}

std::vector<int> OwnBindBones(const std::vector<CoopFace::Bone>& bones, Keep keep) {
    std::vector<int> out;
    const std::vector<char> face = keep == Keep::hair ? std::vector<char>(bones.size(), 0) : CoopFace::FaceMask(bones);
    for (std::size_t i = 0; i < bones.size(); ++i) {
        const std::string_view name = bones[i].name;
        bool own = name == kHairRoot;
        if (!own && face[i]) {
            own = !(keep == Keep::face_eyes_free && (name == "Eyeball_L" || name == "Eyeball_R"));
        }
        if (own) out.push_back(static_cast<int>(i));
    }
    return out;
}

Face::Face(const std::vector<CoopFace::Bone>& bind, Keep keep, std::shared_ptr<const CoopFaceOwn::Data> own, float head,
           float eye, std::function<float()> random)
    : keep_(keep), head_(head), eye_(eye) {
    if (keep_ == Keep::hair) return;
    for (const int i : OwnBindBones(bind, keep_)) {
        const CoopFace::Bone& b = bind[static_cast<std::size_t>(i)];
        if (b.name == kHairRoot) continue;   // (her hair's root stays with the own-bind list: coop_pose.cpp)
        BoneWrite w;
        w.bone = i;
        w.q = b.q;
        w.t = b.t;
        bind_.push_back(w);
    }
    face_bones_ = bind_.size();
    if (face_bones_ == 0) {   // (no face: another model's pouch actor, left as it was)
        keep_ = Keep::hair;
        return;
    }
    if (keep_ == Keep::rest || keep_ == Keep::blink || keep_ == Keep::own) {
        std::size_t found = 0;
        if (own) {
            for (const CoopFaceOwn::Named& n : own->rest)
                for (const BoneWrite& w : bind_)
                    if (bind[static_cast<std::size_t>(w.bone)].name == n.bone) ++found;
        }
        if (!own || found * 2 < bind_.size()) {
            keep_ = Keep::face;   // (no file, or not her skeleton's: her bind)
        } else {
            const CoopFaceOwn::Level level = keep_ == Keep::own     ? CoopFaceOwn::Level::own
                                             : keep_ == Keep::blink ? CoopFaceOwn::Level::blink
                                                                    : CoopFaceOwn::Level::rest;
            idle_ = CoopFaceOwn::Idle(std::move(own), level, std::move(random));
            keep_ = idle_.Does() == CoopFaceOwn::Level::own     ? Keep::own
                    : idle_.Does() == CoopFaceOwn::Level::blink ? Keep::blink
                                                                : Keep::rest;
            const std::vector<CoopFaceOwn::Named>& names = idle_.Bones();
            from_idle_.assign(bind_.size(), -1);
            for (std::size_t k = 0; k < bind_.size(); ++k)
                for (std::size_t r = 0; r < names.size(); ++r)
                    if (names[r].bone == bind[static_cast<std::size_t>(bind_[k].bone)].name) from_idle_[k] = static_cast<int>(r);
        }
    }
    for (BoneWrite& w : bind_) {   // (the adult's eyes)
        const std::string_view name = bind[static_cast<std::size_t>(w.bone)].name;
        if (name != "Eyeball_L" && name != "Eyeball_R") continue;
        // (her eyeballs' scale is the adult look's or nobody's of ours: Link's animation keeps writing 1 there, and a
        // build with the close-up's whole body, coop_pause_body.h, scales them itself)
        w.s = {eye_, eye_, eye_};
        w.scale = eye_ != 1.0f;
    }
    if (head_ != 1.0f) {   // (the adult's head: its scale only)
        for (std::size_t i = 0; i < bind.size(); ++i) {
            if (bind[i].name != "Head") continue;
            BoneWrite w;
            w.bone = static_cast<int>(i);
            w.local = false;
            w.s = {head_, head_, head_};
            bind_.push_back(w);
            from_idle_.resize(bind_.size(), -1);
        }
    }
    writes_ = bind_;
    Step(0.0f, false);
}

const std::vector<BoneWrite>& Face::Step(float seconds, bool animate) {
    if (!idle_.Ok()) return writes_;
    if (animate) idle_.Advance(seconds);
    const std::vector<CoopFaceOwn::Local>& now = idle_.Now();
    for (std::size_t k = 0; k < writes_.size() && k < from_idle_.size(); ++k) {
        if (from_idle_[k] < 0) continue;
        const CoopFaceOwn::Local& l = now[static_cast<std::size_t>(from_idle_[k])];
        BoneWrite& w = writes_[k];
        w.q = l.q;
        w.t = l.t;
        for (int i = 0; i < 3; ++i) w.s[i] = l.s[i] * bind_[k].s[i];   // (the adult's eye scale over the animation's)
    }
    return writes_;
}

std::string Face::Describe() const {
    if (keep_ == Keep::hair) return "her face is left to Link's animation (hair)";
    char line[200];
    std::snprintf(line, sizeof line, "her own face on %zu bones (%s)", face_bones_, KeepName(keep_));
    std::string out = line;
    if (keep_ == Keep::own) out += ": her resting face, her wait, her blink, her random waits";
    else if (keep_ == Keep::blink) out += ": her resting face, her wait, her blink";
    else if (keep_ == Keep::rest) out += ": her resting face, still";
    else out += ": her bind, still";
    if (head_ != 1.0f || eye_ != 1.0f) {
        std::snprintf(line, sizeof line, ", adult head x%.2f eyes x%.2f", head_, eye_);
        out += line;
    }
    return out;
}

std::string Face::Now() const {
    if (!idle_.Ok()) return KeepName(keep_);
    char line[120];
    std::snprintf(line, sizeof line, "%s frame %.0f, blink %.1f", std::string(idle_.Playing()).c_str(), idle_.Frame(),
                  idle_.Blink());
    return line;
}

}  // namespace CoopPauseFace
