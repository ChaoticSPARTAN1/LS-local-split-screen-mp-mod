// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_charselect.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "coop_title_menu.h"

namespace CoopCharSelect {

// ---------------------------------------------------------------------------------------------- Keys

Dir Keys::DirOf(const PadIn& in) {
    const std::uint64_t b = in.buttons;
    if (b & (kLeft | kStickLeft)) return Dir::left;
    if (b & (kRight | kStickRight)) return Dir::right;
    if (b & (kUp | kStickUp)) return Dir::up;
    if (b & (kDown | kStickDown)) return Dir::down;
    const std::int32_t ax = std::abs(in.lx), ay = std::abs(in.ly);
    if (ax >= kStickPress && ax >= ay) return in.lx < 0 ? Dir::left : Dir::right;
    if (ay >= kStickPress) return in.ly > 0 ? Dir::up : Dir::down;
    return Dir::none;
}

void Keys::Arm(const PadIn& in) {
    last_ = in.buttons;
    held_ = DirOf(in);
    dir_masked_ = held_ != Dir::none;
    next_ms_ = 0;
}

Keys::Out Keys::Step(const PadIn& in, std::uint64_t now_ms) {
    Out out;
    const std::uint64_t pressed = in.buttons & ~last_;
    last_ = in.buttons;
    out.a = (pressed & kA) != 0;
    out.b = (pressed & kB) != 0;
    const Dir d = DirOf(in);
    if (dir_masked_) {
        if (d == Dir::none) {
            dir_masked_ = false;
            held_ = Dir::none;
        }
        return out;
    }
    if (d != held_) {
        held_ = d;
        if (d != Dir::none) {
            out.dir = d;
            next_ms_ = now_ms + kRepeatFirstMs;
        }
    } else if (d != Dir::none && now_ms >= next_ms_) {
        out.dir = d;
        next_ms_ = now_ms + kRepeatMs;
    }
    return out;
}

// ---------------------------------------------------------------------------------------------- Selector

Pick Turn(const Pick& p, Row row, int step) {
    Pick out = p;
    if (row == Row::character) {
        out.character = p.character == Character::link ? Character::saria : Character::link;
        return out;
    }
    const auto n = static_cast<int>(CoopCharacter::kTunics.size());
    const int at = static_cast<int>(CoopCharacter::TunicIndex(p.tunic).value_or(0));
    const int next = ((at + step) % n + n) % n;
    out.tunic = std::string(CoopCharacter::kTunics[static_cast<std::size_t>(next)]);
    return out;
}

void Selector::Open(Why why, std::vector<Panel> panels) {
    why_ = why;
    panels_ = std::move(panels);
    for (auto& p : panels_) {
        p.ready = false;
        p.row = Row::character;
        if (!CoopCharacter::TunicIndex(p.pick.tunic)) p.pick.tunic = "green";
    }
    open_ = !panels_.empty();
}

const Panel* Selector::PanelOf(int seat) const {
    for (const auto& p : panels_) {
        if (p.seat == seat) return &p;
    }
    return nullptr;
}

bool Selector::AllReady() const {
    return !panels_.empty() && std::all_of(panels_.begin(), panels_.end(), [](const Panel& p) { return p.ready; });
}

Selector::Result Selector::Press(int seat, const Keys::Out& k) {
    if (!open_) return Result::none;
    auto it = std::find_if(panels_.begin(), panels_.end(), [&](const Panel& p) { return p.seat == seat; });
    if (it == panels_.end()) return Result::none;
    Panel& p = *it;
    if (k.a) {
        if (p.ready) return Result::none;
        p.ready = true;
        return AllReady() ? Result::done : Result::ready;
    }
    if (k.b) {
        if (p.ready) {
            p.ready = false;
            return Result::unready;
        }
        if (why_ != Why::join && (p.seat == 0 || panels_.size() == 1)) {
            Close();
            return Result::cancelled;
        }
        return Result::none;
    }
    if (p.ready || k.dir == Dir::none) return Result::none;
    if (k.dir == Dir::up || k.dir == Dir::down) {
        const Row want = p.pick.character == Character::link && k.dir == Dir::down ? Row::tunic : Row::character;
        if (want == p.row) return Result::none;
        p.row = want;
        return Result::changed;
    }
    p.pick = Turn(p.pick, p.row, k.dir == Dir::right ? 1 : -1);
    if (p.pick.character == Character::saria) p.row = Row::character;
    return Result::changed;
}

Selector::Result Selector::Drop(int seat) {
    if (!open_) return Result::none;
    const auto before = panels_.size();
    panels_.erase(std::remove_if(panels_.begin(), panels_.end(), [&](const Panel& p) { return p.seat == seat; }),
                  panels_.end());
    if (panels_.size() == before) return Result::none;
    if (panels_.empty()) {
        Close();
        return Result::cancelled;
    }
    return AllReady() ? Result::done : Result::changed;
}

void Selector::Add(const Panel& panel) {
    if (!open_ || Has(panel.seat)) return;
    Panel p = panel;
    p.ready = false;
    p.row = Row::character;
    panels_.push_back(p);
    std::sort(panels_.begin(), panels_.end(), [](const Panel& a, const Panel& b) { return a.seat < b.seat; });
}

std::vector<Panel> Selector::Take() {
    std::vector<Panel> out = std::move(panels_);
    Close();
    return out;
}

// ---------------------------------------------------------------------------------------------- Record

std::string RecordKey(const std::optional<std::string>& slot, int seat) {
    return (slot ? *slot : std::string("last")) + ".p" + std::to_string(seat + 1);
}

std::optional<Pick> Recorded(std::string_view text, const std::optional<std::string>& slot, int seat) {
    if (slot) {
        if (const auto v = CoopTitleMenu::IniGet(text, RecordKey(slot, seat))) {
            if (auto p = CoopCharacter::Parse(*v)) return p;
        }
    }
    if (const auto v = CoopTitleMenu::IniGet(text, RecordKey(std::nullopt, seat))) {
        if (auto p = CoopCharacter::Parse(*v)) return p;
    }
    return std::nullopt;
}

std::string Remember(std::string_view text, const std::optional<std::string>& slot, int seat, const Pick& p) {
    std::string out(text);
    if (out.empty()) {
        out = "# Co-op characters (the character selector): who each player plays as.\n"
              "# last.pN: the last choice of player N; slot_NN.pN: the choice for that save (a co-op save).\n";
    }
    const std::string value = CoopCharacter::Text(p);
    out = CoopTitleMenu::IniSet(out, RecordKey(std::nullopt, seat), value, true);
    if (slot) out = CoopTitleMenu::IniSet(out, RecordKey(slot, seat), value, true);
    return out;
}

bool IsCoopSave(std::string_view text, std::string_view slot) {
    return !SaveCharacters(text, slot).empty();
}

std::vector<Pick> SaveCharacters(std::string_view text, std::string_view slot) {
    std::vector<Pick> out;
    if (slot.empty()) return out;
    for (int seat = 0; seat < CoopCharacter::kMostSeats; ++seat) {
        if (const auto v = CoopTitleMenu::IniGet(text, RecordKey(std::string(slot), seat))) {
            if (auto p = CoopCharacter::Parse(*v)) out.push_back(*p);
        }
    }
    return out;
}

Pick DefaultFor(int seat, std::string_view worn_tunic) {
    Pick p;
    if (seat <= 0) {
        if (const auto i = CoopCharacter::TunicIndex(worn_tunic)) p.tunic = std::string(CoopCharacter::kTunics[*i]);
        return p;
    }
    static constexpr std::array<std::string_view, 4> kByNumber{"blue", "red", "green", "yellow"};
    p.tunic = std::string(kByNumber[static_cast<std::size_t>(std::min(seat, 3))]);
    return p;
}

std::optional<std::string> Newest(const std::vector<SlotTime>& now) {
    const SlotTime* best = nullptr;
    for (const auto& s : now) {
        if (best == nullptr || s.time > best->time || (s.time == best->time && s.slot < best->slot)) best = &s;
    }
    return best ? std::optional<std::string>(best->slot) : std::nullopt;
}

std::optional<std::string> PlayedSlot(const std::vector<SlotTime>& before, const std::vector<SlotTime>& now) {
    std::vector<SlotTime> changed;
    for (const auto& s : now) {
        const auto it = std::find_if(before.begin(), before.end(), [&](const SlotTime& b) { return b.slot == s.slot; });
        if (it == before.end() || s.time > it->time) changed.push_back(s);
    }
    return Newest(changed);
}

std::vector<Panel> MergePicks(const std::vector<Panel>& earlier, const std::vector<Panel>& later) {
    std::vector<Panel> out = earlier;
    for (const Panel& p : later) {
        const auto it = std::find_if(out.begin(), out.end(), [&](const Panel& o) { return o.seat == p.seat; });
        if (it != out.end()) *it = p;
        else out.push_back(p);
    }
    return out;
}

// ---------------------------------------------------------------------------------------------- TitleGate

std::optional<Why> TitleGate::OnA(const In& in, bool by_auto) {
    (void)by_auto;
    See(in);
    if (!in.coop_on || !in.title_up || cleared_) return std::nullopt;
    return StartOf(in.focused, in.continue_first);
}

void TitleGate::See(const In& in) {
    if (in.title_up) {
        was_up_ = true;
        gone_since_ = 0;
        return;
    }
    if (!was_up_) return;
    if (gone_since_ == 0) gone_since_ = in.now_ms == 0 ? 1 : in.now_ms;
    if (in.now_ms - gone_since_ >= kGoneMs) {
        // A new visit of the title next time: ask again (the player backed out of the file list, or played and quit).
        cleared_ = false;
        was_up_ = false;
        gone_since_ = 0;
    }
}

void TitleGate::Done(bool by_auto, std::uint64_t now_ms) {
    (void)now_ms;
    cleared_ = true;
    pending_ = !by_auto;
    pressing_ = false;
}

bool TitleGate::PressNow(bool a_held_raw, std::uint64_t now_ms) {
    if (pending_ && !a_held_raw) {
        pending_ = false;
        pressing_ = true;
        press_from_ = now_ms;
    }
    if (!pressing_) return false;
    if (now_ms - press_from_ < kPressMs) return true;
    pressing_ = false;
    return false;
}

// ---------------------------------------------------------------------------------------------- Layout

namespace {
constexpr float kPanelW = 400.0f, kPanelH = 440.0f, kGap = 32.0f;   // game units (1280 x 720)
}  // namespace

Picture PictureOf(float width, float height) {
    const float s = std::min(width / 16.0f, height / 9.0f);
    Picture p;
    p.width = 16.0f * s;
    p.height = 9.0f * s;
    p.left = (width - p.width) / 2;
    p.top = (height - p.height) / 2;
    p.u = p.height / 720.0f;
    return p;
}

static Box Centred(float cx, float cy, float w, float h) {
    return {cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2};
}

std::vector<Box> PanelBoxes(float width, float height, std::size_t count, const std::vector<Box>& views) {
    std::vector<Box> out;
    if (count == 0) return out;
    const Picture p = PictureOf(width, height);
    const float pw = kPanelW * p.u, ph = kPanelH * p.u;
    if (views.size() >= count) {
        for (std::size_t i = 0; i < count; ++i) {
            const Box v{views[i].x0 * width, views[i].y0 * height, views[i].x1 * width, views[i].y1 * height};
            const float room = 0.92f;
            const float s = std::min({1.0f, v.w() * room / pw, v.h() * room / ph});
            out.push_back(Centred((v.x0 + v.x1) / 2, (v.y0 + v.y1) / 2, pw * s, ph * s));
        }
        return out;
    }
    const float n = static_cast<float>(count);
    const float total = n * pw + (n - 1) * kGap * p.u;
    const float s = std::min(1.0f, p.width * 0.94f / total);
    const float w = pw * s, h = ph * s, gap = kGap * p.u * s;
    float x = p.left + (p.width - (n * w + (n - 1) * gap)) / 2;
    const float cy = p.top + p.height * 0.5f;
    for (std::size_t i = 0; i < count; ++i) {
        out.push_back({x, cy - h / 2, x + w, cy + h / 2});
        x += w + gap;
    }
    return out;
}

Box BadgeBox(float width, float height) {
    const Picture p = PictureOf(width, height);
    const float x0 = p.left + 48.0f * p.u, y1 = p.top + p.height - 82.0f * p.u;
    return {x0, y1 - 46.0f * p.u, x0 + 330.0f * p.u, y1};
}

// ---------------------------------------------------------------------------------------------- Recolour

void Recolour(std::vector<std::uint8_t>& rgba, std::uint32_t rgb) {
    const auto green = [](const std::uint8_t* t) {
        const int r = t[0], g = t[1], b = t[2];
        return t[3] > 0 && g >= 24 && g * 100 > r * 115 && g * 100 > b * 115;
    };
    const auto lum = [](const std::uint8_t* t) { return 0.299 * t[0] + 0.587 * t[1] + 0.114 * t[2]; };
    double sum = 0;
    std::size_t n = 0;
    for (std::size_t i = 0; i + 3 < rgba.size(); i += 4) {
        if (green(&rgba[i])) sum += lum(&rgba[i]), ++n;
    }
    if (n == 0 || sum <= 0) return;
    const double avg = sum / static_cast<double>(n);
    const double tr = (rgb >> 16) & 0xFF, tg = (rgb >> 8) & 0xFF, tb = rgb & 0xFF;
    for (std::size_t i = 0; i + 3 < rgba.size(); i += 4) {
        if (!green(&rgba[i])) continue;
        const double k = lum(&rgba[i]) / avg;
        const auto put = [&](std::size_t c, double v) {
            rgba[i + c] = static_cast<std::uint8_t>(std::clamp(v * k + 0.5, 0.0, 255.0));
        };
        put(0, tr), put(1, tg), put(2, tb);
    }
}

}  // namespace CoopCharSelect
