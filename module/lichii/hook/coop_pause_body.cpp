// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_pause_body.h"

#include <cmath>
#include <cstring>

namespace CoopPauseBody {

void Switches::Take(std::string_view w) {
    if (w == "0" || w == "off" || w == "link") {
        on = false;
    } else if (w == "1" || w == "on" || w == "adult") {
        on = true;
        kid = false;
    } else if (w == "all") {
        on = true;
        kid = true;
    } else if (w == "root") {
        draw = Draw::root;
    } else if (w == "none") {
        draw = Draw::none;
    } else if (w == "steady" || w == "restore") {
        restore = true;
    } else if (w == "jumpy") {
        restore = noscale = false;
    } else if (w == "norestore") {
        restore = false;
    } else if (w == "noscale") {
        noscale = true;
    } else if (w == "scale") {
        noscale = false;
    } else if (w == "face") {
        noface = false;
    } else if (w == "noface") {
        noface = true;
    }
}

void Switches::TakeSteady(const char* value) {
    const std::string_view v(value != nullptr ? value : "");
    if (v == "0" || v == "off" || v == "jumpy") {
        restore = noscale = false;
    } else if (v == "all") {
        restore = noscale = true;
    } else if (v == "noscale") {
        restore = false;
        noscale = true;
    } else {
        restore = true;
        noscale = false;
    }
}

void Switches::TakeAll(std::string_view text) {
    std::size_t at = 0;
    const auto blank = [](char c) { return c == ' ' || c == ',' || c == '\n' || c == '\r' || c == '\t'; };
    while (at < text.size()) {
        while (at < text.size() && blank(text[at])) ++at;
        std::size_t end = at;
        while (end < text.size() && !blank(text[end])) ++end;
        if (end > at) Take(text.substr(at, end - at));
        at = end;
    }
}

Switches Switches::From(const char* body, const char* draw) {
    Switches s;
    if (body != nullptr) {
        const std::string_view b(body);
        if (b == "0" || b == "off" || b == "link" || b == "1" || b == "on" || b == "adult" || b == "all") s.Take(b);
    }
    if (draw != nullptr) {
        const std::string_view d(draw);
        if (d == "root" || d == "none") s.Take(d);
    }
    return s;
}

std::string Switches::Name() const {
    if (!on) return "off";
    std::string name = std::string(kid ? "all ages" : "adult") + (draw == Draw::root ? ", drawn bigger at her Root" : ", not drawn bigger");
    if (restore) name += ", steady";
    if (noscale) name += ", no head or eye scale";
    if (noface) name += ", her face off";
    return name;
}

namespace {
template <std::size_t N>
bool Same(const std::array<float, N>& a, const std::array<float, N>& b) {
    return std::memcmp(a.data(), b.data(), sizeof(float) * N) == 0;   // (bit for bit: what was written, read back)
}
}  // namespace

void Tracker::Reset(std::size_t bones) {
    source_.assign(bones, Parts{});
    wrote_.assign(bones, Parts{});
    have_ = false;
}

bool Tracker::See(const std::vector<Parts>& now) {
    if (now.size() != source_.size()) Reset(now.size());
    if (!have_) {
        source_ = now;
        return true;
    }
    bool news = false;
    for (std::size_t i = 0; i < now.size(); ++i) {
        if (!Same(now[i].rows, wrote_[i].rows)) { source_[i].rows = now[i].rows; news = true; }
        if (!Same(now[i].t, wrote_[i].t)) { source_[i].t = now[i].t; news = true; }
        if (!Same(now[i].s, wrote_[i].s)) { source_[i].s = now[i].s; news = true; }
    }
    return news;
}

std::vector<Tracker::Change> Tracker::Wrote(const std::vector<Parts>& now, const std::vector<Parts>& out) {
    std::vector<Change> changes;
    if (out.size() != source_.size() || now.size() != out.size()) return changes;
    for (std::size_t i = 0; i < out.size(); ++i) {
        std::uint8_t parts = 0;
        if (!Same(out[i].rows, now[i].rows)) parts |= part::kRows;
        if (!Same(out[i].t, now[i].t)) parts |= part::kT;
        if (!Same(out[i].s, now[i].s)) parts |= part::kS;
        if (parts != 0) changes.push_back(Change{static_cast<std::uint16_t>(i), parts});
    }
    wrote_ = out;
    have_ = true;
    return changes;
}

std::vector<Tracker::Change> Tracker::Ours(const std::vector<Parts>& now) const {
    std::vector<Change> changes;
    if (!have_ || now.size() != source_.size()) return changes;
    for (std::size_t i = 0; i < now.size(); ++i) {
        std::uint8_t parts = 0;
        if (Same(now[i].rows, wrote_[i].rows) && !Same(source_[i].rows, wrote_[i].rows)) parts |= part::kRows;
        if (Same(now[i].t, wrote_[i].t) && !Same(source_[i].t, wrote_[i].t)) parts |= part::kT;
        if (Same(now[i].s, wrote_[i].s) && !Same(source_[i].s, wrote_[i].s)) parts |= part::kS;
        if (parts != 0) changes.push_back(Change{static_cast<std::uint16_t>(i), parts});
    }
    return changes;
}

namespace {
float AxisLength(const World& m, int row) {
    return std::sqrt(m[row * 4] * m[row * 4] + m[row * 4 + 1] * m[row * 4 + 1] + m[row * 4 + 2] * m[row * 4 + 2]);
}
}  // namespace

World RootAtDraw(const World& root, float draw) {
    World out = root;
    for (int r = 0; r < 3; ++r) {
        const float n = AxisLength(root, r);
        if (!(n > 1e-6f) || !std::isfinite(n)) return root;
        for (int c = 0; c < 3; ++c) out[r * 4 + c] = root[r * 4 + c] * (draw / n);
    }
    return out;
}

bool HasDraw(const World& bone, float draw) {
    const float n = AxisLength(bone, 0);
    return std::isfinite(n) && std::fabs(n - draw) <= 0.02f * draw;
}

World BoneAtDraw(const World& bone, const World& root, float draw) {
    World out = bone;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) out[r * 4 + c] = bone[r * 4 + c] * draw;
    for (int c = 0; c < 3; ++c) out[12 + c] = root[12 + c] + (bone[12 + c] - root[12 + c]) * draw;
    return out;
}

}  // namespace CoopPauseBody
