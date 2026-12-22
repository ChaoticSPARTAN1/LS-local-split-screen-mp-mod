// SPDX-License-Identifier: GPL-3.0-or-later
// Saria's own face (coop_face_own.h). The file's maker and the reference is tools/puppet_pack/saria_face_own.py.
#include "coop_face_own.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <mutex>
#include <sstream>
#include <utility>

namespace CoopFaceOwn {

namespace {

Quat QMul(const Quat& a, const Quat& b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
Quat QInv(const Quat& q) { return {-q[0], -q[1], -q[2], q[3]}; }
Quat QNorm(const Quat& q) {
    const float n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    return n < 1e-12f ? Quat{0, 0, 0, 1} : Quat{q[0] / n, q[1] / n, q[2] / n, q[3] / n};
}
Quat QSlerp(const Quat& a, Quat b, float t) {
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    if (d < 0) {
        b = {-b[0], -b[1], -b[2], -b[3]};
        d = -d;
    }
    float ka = 1.0f - t, kb = t;
    if (d < 0.9995f) {
        const float w = std::acos(std::clamp(d, -1.0f, 1.0f)), s = std::sin(w);
        ka = std::sin((1.0f - t) * w) / s;
        kb = std::sin(t * w) / s;
    }
    return QNorm({a[0] * ka + b[0] * kb, a[1] * ka + b[1] * kb, a[2] * ka + b[2] * kb, a[3] * ka + b[3] * kb});
}

std::mutex g_mutex;
std::shared_ptr<const Data> g_pack;
std::function<std::shared_ptr<const Data>()> g_loader;

bool ReadLocal(std::istringstream& f, Local& l) {
    if (!(f >> l.q[0] >> l.q[1] >> l.q[2] >> l.q[3] >> l.t[0] >> l.t[1] >> l.t[2] >> l.s[0] >> l.s[1] >> l.s[2]))
        return false;
    l.q = QNorm(l.q);
    return true;
}

bool IsLid(std::string_view name) { return name.substr(0, 7) == "Eyelid_"; }

}  // namespace

Local Blend(const Local& a, const Local& b, float t) {
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    Local o;
    o.q = QSlerp(a.q, b.q, t);
    for (int i = 0; i < 3; ++i) {
        o.t[i] = a.t[i] + (b.t[i] - a.t[i]) * t;
        o.s[i] = a.s[i] + (b.s[i] - a.s[i]) * t;
    }
    return o;
}

void Clip::At(float frame, std::vector<Local>& out) const {
    out.resize(bones.size());
    if (samples.empty()) return;
    if (loop && frames > 0.0f) {
        frame = std::fmod(frame, frames);
        if (frame < 0.0f) frame += frames;
    }
    const auto hi = std::upper_bound(at.begin(), at.end(), frame);
    if (hi == at.begin()) {
        out = samples.front();
        return;
    }
    if (hi == at.end()) {
        out = samples.back();
        return;
    }
    const std::size_t j = static_cast<std::size_t>(hi - at.begin()), i = j - 1;
    const float span = at[j] - at[i], t = span > 1e-6f ? (frame - at[i]) / span : 1.0f;
    for (std::size_t b = 0; b < bones.size(); ++b) out[b] = Blend(samples[i][b], samples[j][b], t);
}

const Clip* Data::ClipNamed(std::string_view name) const {
    const auto it = clips.find(name);
    return it == clips.end() ? nullptr : &it->second;
}

const std::vector<Named>* Data::PoseNamed(std::string_view name) const {
    const auto it = poses.find(name);
    return it == poses.end() ? nullptr : &it->second;
}

std::optional<Data> Parse(std::string_view text) {
    Data out;
    bool open = false;
    Clip* clip = nullptr;
    std::vector<char> have;   // (the sample being read: which bones it has)
    std::vector<std::string> bad;
    const auto close_sample = [&] {
        if (clip != nullptr && !clip->samples.empty() &&
            std::find(have.begin(), have.end(), 0) != have.end())
            bad.push_back(clip->name);
    };
    std::istringstream in{std::string(text)};
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream f(line);
        std::string kind;
        if (!(f >> kind) || kind[0] == '#') continue;
        if (kind == "open") {
            if (f >> out.open) open = true;
        } else if (kind == "rest") {
            Named n;
            if (f >> n.bone && ReadLocal(f, n.l)) out.rest.push_back(std::move(n));
        } else if (kind == "pose") {
            std::string name;
            Named n;
            if (f >> name >> n.bone && ReadLocal(f, n.l)) out.poses[name].push_back(std::move(n));
        } else if (kind == "clip") {
            close_sample();
            Clip c;
            int loop = 0;
            clip = nullptr;
            if (f >> c.name >> c.frames >> c.fps >> loop && c.frames > 0.0f && c.fps > 0.0f) {
                c.loop = loop != 0;
                const std::string name = c.name;
                clip = &(out.clips[name] = std::move(c));
            }
            have.clear();
        } else if (kind == "bone" && clip != nullptr) {
            std::size_t i = 0;
            std::string name;
            if (f >> i >> name && i == clip->bones.size() && clip->samples.empty()) clip->bones.push_back(std::move(name));
        } else if (kind == "at" && clip != nullptr) {
            close_sample();
            float frame = 0.0f;
            if (f >> frame && (clip->at.empty() || frame > clip->at.back())) {
                clip->at.push_back(frame);
                clip->samples.emplace_back(clip->bones.size());
                have.assign(clip->bones.size(), 0);
            } else {
                bad.push_back(clip->name);
            }
        } else if (kind == "k" && clip != nullptr && !clip->samples.empty()) {
            std::size_t i = 0;
            Local l;
            if (f >> i && i < clip->bones.size() && i < have.size() && ReadLocal(f, l)) {
                clip->samples.back()[i] = l;
                have[i] = 1;
            }
        }
    }
    close_sample();
    for (const std::string& name : bad) out.clips.erase(name);
    for (auto it = out.clips.begin(); it != out.clips.end();)
        it = it->second.samples.empty() || it->second.bones.empty() ? out.clips.erase(it) : std::next(it);
    if (!open || out.rest.empty()) return std::nullopt;
    return out;
}

void SetPack(std::shared_ptr<const Data> data) {
    const std::lock_guard lock(g_mutex);
    g_pack = std::move(data);
    g_loader = nullptr;
}

void SetPackLoader(std::function<std::shared_ptr<const Data>()> loader) {
    const std::lock_guard lock(g_mutex);
    g_pack = nullptr;
    g_loader = std::move(loader);
}

std::shared_ptr<const Data> Pack() {
    const std::lock_guard lock(g_mutex);
    if (g_loader) {   // (the first ask: read now, once)
        const auto loader = std::move(g_loader);
        g_loader = nullptr;
        g_pack = loader();
    }
    return g_pack;
}

// --- Idle -----------------------------------------------------------------------------------------------------------

Idle::Track Idle::TrackOf(std::string_view name) const {
    Track t;
    const Clip* c = data_->ClipNamed(name);
    if (c == nullptr) return t;
    t.to.assign(c->bones.size(), -1);
    t.lid.assign(c->bones.size(), 0);
    for (std::size_t b = 0; b < c->bones.size(); ++b) {
        for (std::size_t r = 0; r < data_->rest.size(); ++r)
            if (data_->rest[r].bone == c->bones[b]) t.to[b] = static_cast<int>(r);
        t.lid[b] = IsLid(c->bones[b]) ? 1 : 0;
    }
    t.clip = c;
    return t;
}

Idle::Idle(std::shared_ptr<const Data> data, Level level, std::function<float()> random)
    : data_(std::move(data)), level_(level), random_(std::move(random)) {
    if (!data_) return;
    wait_ = TrackOf("wait");
    blink_clip_ = TrackOf("blink");
    random_a_ = TrackOf("random_a");
    random_b_ = TrackOf("random_b");
    if (level_ == Level::own && random_a_.clip == nullptr && random_b_.clip == nullptr) level_ = Level::blink;
    if (level_ != Level::rest && (wait_.clip == nullptr || blink_clip_.clip == nullptr)) level_ = Level::rest;
    if (level_ != Level::rest) {
        base_ = Base::wait;
        blink_clip_.clip->At(0.0f, blink0_);
    }
    Compose();
}

const std::vector<Named>& Idle::Bones() const {
    static const std::vector<Named> none;
    return data_ ? data_->rest : none;
}

std::string_view Idle::Playing() const {
    const Track* base = BaseTrack();
    if (base == nullptr || base->clip == nullptr) return "rest";
    return base->clip->name;
}

float Idle::Random() {
    if (random_) return random_();
    seed_ = seed_ * 1664525u + 1013904223u;   // (a fixed sequence: the same close-up every launch)
    return static_cast<float>(seed_ >> 8) / 16777216.0f;
}

void Idle::Advance(float seconds) {
    const Track* base = BaseTrack();
    if (!data_ || level_ == Level::rest || base == nullptr || !(seconds > 0.0f)) return;
    const float f = seconds * base->clip->fps;
    frame_ += f;
    if (fade_ > 0.0f) fade_ = std::max(0.0f, fade_ - f);
    const auto change = [this](Base to) {
        from_ = now_;
        fade_ = kFadeFrames;
        base_ = to;
        frame_ = 0.0f;
        blink_ = -1.0f;
        since_blink_ = 0.0f;
    };
    if (base_ != Base::wait) {   // (one of her random waits, once through; they blink by themselves)
        if (frame_ >= base->clip->frames - 1e-3f) change(Base::wait);
    } else {
        if (frame_ >= wait_.clip->frames) frame_ = std::fmod(frame_, wait_.clip->frames);
        if (blink_ >= 0.0f) {
            blink_ += f;
            if (blink_ >= blink_clip_.clip->frames - 1e-3f) {
                blink_ = -1.0f;
                since_blink_ = 0.0f;
                if (level_ == Level::own && Random() < kRandomChance) {
                    Base pick = next_b_ ? Base::random_b : Base::random_a;
                    if ((pick == Base::random_a ? random_a_ : random_b_).clip == nullptr)
                        pick = pick == Base::random_a ? Base::random_b : Base::random_a;
                    next_b_ = !next_b_;
                    change(pick);
                }
            }
        } else {
            since_blink_ += f;
            if (since_blink_ >= kBlinkEveryFrames - 1e-3f) blink_ = 0.0f;
        }
    }
    Compose();
}

void Idle::Compose() {
    if (!data_) return;
    now_.resize(data_->rest.size());
    for (std::size_t r = 0; r < now_.size(); ++r) now_[r] = data_->rest[r].l;
    const Track* base = BaseTrack();
    if (base == nullptr || base->clip == nullptr) return;
    base->clip->At(frame_, scratch_);
    for (std::size_t b = 0; b < scratch_.size(); ++b)
        if (base->to[b] >= 0) now_[static_cast<std::size_t>(base->to[b])] = scratch_[b];
    if (fade_ > 0.0f && from_.size() == now_.size()) {
        const float w = 1.0f - fade_ / kFadeFrames;
        for (std::size_t r = 0; r < now_.size(); ++r) now_[r] = Blend(from_[r], now_[r], w);
    }
    if (blink_ < 0.0f || blink_clip_.clip == nullptr) return;
    // Her blink over the wait: her lids go to the blink's own (her closed line), eased in and out of the wait's;
    // its other bones (her brows, her eyeballs) move from where the wait has them as far as the blink moves them.
    const float left = blink_clip_.clip->frames - blink_;
    const float w = std::clamp(std::min(blink_ / kBlinkIn, left / kBlinkOut), 0.0f, 1.0f);
    blink_clip_.clip->At(blink_, scratch_);
    for (std::size_t b = 0; b < scratch_.size(); ++b) {
        if (blink_clip_.to[b] < 0) continue;
        Local& l = now_[static_cast<std::size_t>(blink_clip_.to[b])];
        if (blink_clip_.lid[b]) {
            l = Blend(l, scratch_[b], w);
            continue;
        }
        const Local& b0 = blink0_[b];
        l.q = QNorm(QMul(l.q, QMul(QInv(b0.q), scratch_[b].q)));
        for (int i = 0; i < 3; ++i) {
            l.t[i] += scratch_[b].t[i] - b0.t[i];
            if (std::fabs(b0.s[i]) > 1e-6f) l.s[i] *= scratch_[b].s[i] / b0.s[i];
        }
    }
}

}  // namespace CoopFaceOwn
