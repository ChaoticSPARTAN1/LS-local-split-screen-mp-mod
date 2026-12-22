// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2hud-1, review round 1, B1): a READ-ONLY probe of the game's own d-pad row in player 1's half,
// so a round can decide WHY no split still shows it (ledger B030), and so the module's row for him is drawn only when
// the game's is known to be hidden (never two rows). Credit: ChaoticSPARTAN1.
//
// What it reads (nothing is written, no game function is called), on the canvas thread at the HUD site (Game::HudFit,
// each 6th time PlayerStatus_00's canvas is set up), from the run's first split frame on: so in split AND in a
// whole-picture moment after it (player 2 left: the game's own row as single player has it), the two states to compare.
// Never before the split was on (single player and the normal co-op launch: nothing).
//  - PlayerStatus_00's screen: the canvas's owner (canvas - 0x1b8, the screen's vtable 0x84c0b710; coop_local_split.h
//    kCanvasScreen).
//  - Its layout holder [screen + 0x28] (coop_map_page.h kScreenLayout) and the layout [holder + 0x80] (stream
//    rc2r1-uiscale, B113: the game's FindPane 0x8078e2b0 reads [[holder + 0x40] + 0x40]; RC2.3 read the holder itself
//    and never found the layout; LICHII_COOP_LOCAL_HUD_FULL_ROOT=0: the holder only, as RC2.3), the holder itself
//    tried after it. Checked by its file name "PlayerStatus_00"; the
//    layout's panes [layout + 0x100] (0xb0 bytes each), their count [layout + 0x13c] & 0xffff, their names
//    [[layout + 0xf8] + 0x20] (one char* per pane, in the array's order); a pane's layout [pane + 0x18]. The renderer's
//    host/hos_wide_ui.c walks the HUD's panes the same way (LAYOUT_PANES, LAYOUT_COUNT, PANE_SIZE, RES_PANE_NAMES),
//    and so does rc2-auto-7 (coop_local_hud_full.h Find).
//  - Pa_GuideCross_00 (the game's whole d-pad row, the part PaGuideCross_00) and, as a pane that IS seen in his half,
//    N_ScaleL_00 (his hearts' group). Of each: the global 3 x 4 matrix (+0x28, column-major: its x axis +0x28..+0x30,
//    its y axis +0x34..+0x3c, its place +0x4c, +0x50; hos_wide_ui.c PANE_XX / PANE_YY / PANE_X / PANE_Y), its size
//    (+0x58, +0x5c) and its words +0x58 .. +0xac (own place, scale, alpha [where exactly: not known], flags +0xa8).
//  - The screen's word at +0x2c8: the handle of PlayerStatus_00's state IsOpenShortCut [inference from the game's
//    init code at 0x833f5d8c: what sets it was not traced], and 16 bytes where it points, when it is readable.
// What it says (the log, 60 lines at most, each with "split" or "whole picture"): when the panes are found (both panes'
// words in full), and each time the row's words, its drawn scale or the IsOpenShortCut words change (only what changed).
//
// The verdict (what gates player 1's module row in LICHII_COOP_LOCAL_P1_DPAD=auto):
//  - hidden: the row's global matrix has (near) no size in an axis (kCollapsed): the game draws it at nothing, so the
//    game's row is certainly not seen; or the rule LICHII_COOP_LOCAL_P1_DPAD_HIDDEN="<offset>:<mask>:<value>" (hex,
//    the row pane's 32-bit word at <offset>: hidden while (word & mask) == value) matches. The rule is what a round's
//    probe lines show (the word that differs between a still with the game's row and one without); it is set in the
//    launcher, no rebuild needed.
//  - shown: a rule is set and does not match.
//  - unknown: anything else (no rule and a drawn-size row, pane not found, stale). auto then draws nothing.
//
// Standard C++ only, so the tests build it (tests/lichii/local_p1_dpad_test.cpp, with a fake guest memory).
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace CoopLocalP1DpadProbe {

using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;

// ---- The game's data ------------------------------------------------------------------------------------------------
inline constexpr std::uint64_t kPlayerStatus = 0x84c0b710;   // PlayerStatus_00's screen vtable (coop_local_hud_anchor.h)
inline constexpr char kLayoutName[] = "PlayerStatus_00";
inline constexpr char kRowPane[] = "Pa_GuideCross_00";       // the game's d-pad row (Ocarina, d-pad, Navi, up / down)
inline constexpr char kRefPane[] = "N_ScaleL_00";            // his hearts' group: seen in his half
inline constexpr std::uint64_t kScreenLayout = 0x28;
inline constexpr std::uint64_t kHolderLayout = 0x80;         // (rc2r1-uiscale) the holder's layout
// (rc2r1-uiscale) The layout at [holder + 0x80] first: on unless "0" (the same switch as coop_local_hud_full.h RootOn).
inline bool RootFrom(const char* v) { return v == nullptr || std::strcmp(v, "0") != 0; }
inline bool RootOn() {
    static const bool on = RootFrom(std::getenv("LICHII_COOP_LOCAL_HUD_FULL_ROOT"));
    return on;
}
inline constexpr std::uint64_t kLayoutRes = 0xf8, kResName = 0x18, kResPaneNames = 0x20;
inline constexpr std::uint64_t kLayoutPanes = 0x100, kLayoutCount = 0x13c, kPaneSize = 0xb0;
inline constexpr std::uint64_t kPaneLayout = 0x18, kPaneMatrix = 0x28, kPaneFlags = 0xa8;
inline constexpr std::uint64_t kOpenShortCut = 0x2c8;        // screen + this: IsOpenShortCut's handle [inference]
inline constexpr std::uint32_t kMostPanes = 1024;
inline constexpr std::uint64_t kStateFrom = 0x58;            // the words compared and logged: +0x58 .. +0xac
inline constexpr std::size_t kWords = kPaneSize / 4;
inline constexpr float kCollapsed = 0.01f;                   // a matrix axis shorter than this: drawn at nothing

// ---- Finding the panes ----------------------------------------------------------------------------------------------
inline bool Read64(const ReadFn& read, std::uint64_t at, std::uint64_t& v) { return read && at != 0 && read(at, &v, 8); }
inline bool StringIs(const ReadFn& read, std::uint64_t at, const char* s) {
    const std::size_t n = std::strlen(s) + 1;
    char buf[64] = {};
    if (!read || at == 0 || n > sizeof buf || !read(at, buf, n)) return false;
    return std::memcmp(buf, s, n) == 0;
}

struct Found {
    std::uint64_t screen = 0, layout = 0, row = 0, ref = 0;   // `ref`: 0 when not found (the row alone is enough)
    bool operator==(const Found&) const = default;
};
// The panes of PlayerStatus_00's `screen`. Empty, with the reason in `why`, when anything does not check out.
inline std::optional<Found> Find(const ReadFn& read, std::uint64_t screen, std::string& why, bool root = RootOn()) {
    char b[200];
    const auto hex = [](std::uint64_t v) { return static_cast<unsigned long long>(v); };
    std::uint64_t vt = 0, layout = 0, res = 0, name = 0, names = 0, base = 0;
    std::uint32_t count = 0;
    if (!Read64(read, screen, vt) || vt != kPlayerStatus) {
        std::snprintf(b, sizeof b, "screen %#llx is not PlayerStatus_00 (vtable %#llx)", hex(screen), hex(vt));
        return why = b, std::nullopt;
    }
    const auto named = [&](std::uint64_t l) {
        return l != 0 && Read64(read, l + kLayoutRes, res) && Read64(read, res + kResName, name) && StringIs(read, name, kLayoutName);
    };
    std::uint64_t holder = 0, inner = 0;
    if (Read64(read, screen + kScreenLayout, holder) && holder != 0) {
        if (root && Read64(read, holder + kHolderLayout, inner) && named(inner)) layout = inner;
        else if (named(holder)) layout = holder;
    }
    if (layout == 0) {
        std::snprintf(b, sizeof b, "screen %#llx: its layout %#llx is not named %s ([holder + 0x80] %#llx; root %s)", hex(screen),
                      hex(holder), kLayoutName, hex(inner), root ? "on" : "off");
        return why = b, std::nullopt;
    }
    if (!Read64(read, res + kResPaneNames, names) || !Read64(read, layout + kLayoutPanes, base) || base == 0 ||
        !read(layout + kLayoutCount, &count, 4) || (count & 0xffff) == 0 || (count & 0xffff) > kMostPanes) {
        std::snprintf(b, sizeof b, "layout %#llx: no pane table (panes %#llx, count %u)", hex(layout), hex(base), count & 0xffff);
        return why = b, std::nullopt;
    }
    count &= 0xffff;
    Found f;
    f.screen = screen, f.layout = layout;
    for (std::uint32_t i = 0; i < count && (f.row == 0 || f.ref == 0); i++) {
        std::uint64_t n = 0;
        if (!Read64(read, names + 8ull * i, n)) continue;
        if (f.row == 0 && StringIs(read, n, kRowPane)) f.row = base + kPaneSize * i;
        else if (f.ref == 0 && StringIs(read, n, kRefPane)) f.ref = base + kPaneSize * i;
    }
    const auto belongs = [&](std::uint64_t pane) {
        std::uint64_t l = 0;
        return pane != 0 && Read64(read, pane + kPaneLayout, l) && l == layout;
    };
    if (!belongs(f.row)) {
        std::snprintf(b, sizeof b, "layout %#llx: no pane named %s (%u panes)", hex(layout), kRowPane, count);
        return why = b, std::nullopt;
    }
    if (!belongs(f.ref)) f.ref = 0;
    std::snprintf(b, sizeof b, "%s %#llx, %s %#llx in layout %#llx of PlayerStatus_00 %#llx", kRowPane, hex(f.row), kRefPane,
                  hex(f.ref), hex(layout), hex(screen));
    why = b;
    return f;
}

// ---- One look -------------------------------------------------------------------------------------------------------
struct Look {
    std::array<std::uint32_t, kWords> row{}, ref{};
    bool ref_ok = false;
    float sx = 0, sy = 0;                       // the row's drawn size factor across and up (its matrix's axes)
    std::uint64_t open = 0;                     // the screen's +0x2c8 word
    std::optional<std::array<std::uint32_t, 4>> open_at;   // 16 bytes where it points (readable only)
};
inline float WordFloat(std::uint32_t w) {
    float f;
    std::memcpy(&f, &w, 4);
    return f;
}
inline float AxisOf(const std::array<std::uint32_t, kWords>& p, std::uint64_t at) {
    const std::size_t i = static_cast<std::size_t>(at / 4);
    const float a = WordFloat(p[i]), b = WordFloat(p[i + 1]), c = WordFloat(p[i + 2]);
    const float l = std::sqrt(a * a + b * b + c * c);
    return std::isfinite(l) ? l : -1.0f;
}
inline std::optional<Look> LookAt(const ReadFn& read, const Found& f) {
    Look k;
    std::uint64_t layout = 0;
    if (!read || f.row == 0 || !Read64(read, f.row + kPaneLayout, layout) || layout != f.layout ||
        !read(f.row, k.row.data(), kPaneSize))
        return std::nullopt;
    k.ref_ok = f.ref != 0 && read(f.ref, k.ref.data(), kPaneSize);
    k.sx = AxisOf(k.row, kPaneMatrix);
    k.sy = AxisOf(k.row, kPaneMatrix + 12);
    if (Read64(read, f.screen + kOpenShortCut, k.open) && k.open != 0) {
        std::array<std::uint32_t, 4> at{};
        if (read(k.open, at.data(), sizeof at)) k.open_at = at;
    }
    return k;
}
// The same state for the log: the row's words +0x58 .. +0xac, its size factors (to 0.01) and IsOpenShortCut's words.
inline bool SameState(const Look& a, const Look& b) {
    for (std::size_t i = kStateFrom / 4; i < kWords; i++)
        if (a.row[i] != b.row[i]) return false;
    const auto q = [](float v) { return std::lround(v * 100.0f); };
    return q(a.sx) == q(b.sx) && q(a.sy) == q(b.sy) && a.open == b.open && a.open_at == b.open_at;
}
inline std::string Hex(std::uint32_t v) {
    char b[12];
    std::snprintf(b, sizeof b, "%08x", v);
    return b;
}
inline std::string WordsOf(const std::array<std::uint32_t, kWords>& p) {
    std::string s;
    for (std::size_t i = kStateFrom / 4; i < kWords; i++) s += (s.empty() ? "" : " ") + Hex(p[i]);
    return s;
}
inline std::string OpenOf(const Look& k) {
    char b[120];
    if (k.open_at)
        std::snprintf(b, sizeof b, "%#llx -> %08x %08x %08x %08x", static_cast<unsigned long long>(k.open), (*k.open_at)[0],
                      (*k.open_at)[1], (*k.open_at)[2], (*k.open_at)[3]);
    else std::snprintf(b, sizeof b, "%#llx", static_cast<unsigned long long>(k.open));
    return b;
}
// The whole look (the first line for a screen).
inline std::string Describe(const Look& k) {
    char b[96];
    std::snprintf(b, sizeof b, "drawn size %.3f x %.3f, flags +0xa8 %08x", static_cast<double>(k.sx), static_cast<double>(k.sy),
                  k.row[kPaneFlags / 4]);
    std::string s = std::string(kRowPane) + " " + b + ", words +0x58..+0xac: " + WordsOf(k.row);
    if (k.ref_ok) s += "; " + std::string(kRefPane) + " (seen) flags +0xa8 " + Hex(k.ref[kPaneFlags / 4]) + ", words: " + WordsOf(k.ref);
    return s + "; IsOpenShortCut +0x2c8 " + OpenOf(k);
}
// What changed from `a` to `b` (a later line).
inline std::string Changes(const Look& a, const Look& b) {
    std::string s;
    char t[64];
    for (std::size_t i = kStateFrom / 4; i < kWords; i++)
        if (a.row[i] != b.row[i]) {
            std::snprintf(t, sizeof t, "+%#zx %08x->%08x", i * 4, a.row[i], b.row[i]);
            s += (s.empty() ? "" : ", ") + std::string(t);
        }
    const auto q = [](float v) { return std::lround(v * 100.0f); };
    if (q(a.sx) != q(b.sx) || q(a.sy) != q(b.sy)) {
        std::snprintf(t, sizeof t, "drawn size %.3f x %.3f", static_cast<double>(b.sx), static_cast<double>(b.sy));
        s += (s.empty() ? "" : ", ") + std::string(t);
    }
    if (a.open != b.open || a.open_at != b.open_at) s += (s.empty() ? "" : ", ") + std::string("IsOpenShortCut ") + OpenOf(b);
    return s;
}

// ---- The verdict ----------------------------------------------------------------------------------------------------
enum class Verdict : std::uint8_t { unknown, hidden, shown };
inline const char* NameOf(Verdict v) {
    return v == Verdict::hidden ? "hidden" : v == Verdict::shown ? "shown" : "unknown";
}
struct Rule {
    std::uint64_t offset = 0;
    std::uint32_t mask = 0, value = 0;
    bool operator==(const Rule&) const = default;
};
// "<offset>:<mask>:<value>", each hex (with or without 0x); the offset 4-aligned inside the pane. Else none.
inline std::optional<Rule> RuleFrom(const char* text = std::getenv("LICHII_COOP_LOCAL_P1_DPAD_HIDDEN")) {
    if (text == nullptr || *text == '\0') return std::nullopt;
    Rule r;
    const char* p = text;
    char* end = nullptr;
    const unsigned long long o = std::strtoull(p, &end, 16);
    if (end == p || *end != ':') return std::nullopt;
    p = end + 1;
    const unsigned long long m = std::strtoull(p, &end, 16);
    if (end == p || *end != ':') return std::nullopt;
    p = end + 1;
    const unsigned long long v = std::strtoull(p, &end, 16);
    if (end == p || *end != '\0' || o >= kPaneSize || (o & 3) != 0 || m == 0 || m > 0xffffffffull || v > 0xffffffffull ||
        (v & ~m) != 0)
        return std::nullopt;
    r.offset = o, r.mask = static_cast<std::uint32_t>(m), r.value = static_cast<std::uint32_t>(v);
    return r;
}
inline bool Collapsed(const Look& k) { return (k.sx >= 0.0f && k.sx < kCollapsed) || (k.sy >= 0.0f && k.sy < kCollapsed); }
inline Verdict VerdictOf(const std::optional<Look>& k, const std::optional<Rule>& rule) {
    if (!k) return Verdict::unknown;
    if (Collapsed(*k)) return Verdict::hidden;
    if (!rule) return Verdict::unknown;
    const std::uint32_t w = k->row[static_cast<std::size_t>(rule->offset / 4)];
    return (w & rule->mask) == rule->value ? Verdict::hidden : Verdict::shown;
}

// ---- Between the threads --------------------------------------------------------------------------------------------
inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline constexpr std::int64_t kStaleMs = 1000;
// The canvas thread's verdict for the draw thread (unknown once stale: PlayerStatus_00 not drawn lately).
class Board {
public:
    void Set(Verdict v, std::int64_t now_ms = NowMs()) {
        v_.store(static_cast<int>(v), std::memory_order_relaxed);
        at_.store(now_ms, std::memory_order_relaxed);
    }
    Verdict Get(std::int64_t now_ms = NowMs()) const {
        const std::int64_t at = at_.load(std::memory_order_relaxed);
        if (at == kNever || now_ms < at || now_ms - at > kStaleMs) return Verdict::unknown;
        return static_cast<Verdict>(v_.load(std::memory_order_relaxed));
    }

private:
    static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::min();
    std::atomic<int> v_{0};
    std::atomic<std::int64_t> at_{kNever};
};
inline Board& TheBoard() {
    static Board b;
    return b;
}
// The probe's lines (60 at most in a run).
class Lines {
public:
    static constexpr int kMost = 60;
    void Say(std::string line) {
        std::lock_guard lock(m_);
        if (said_ >= kMost) return;
        said_++;
        pending_.push_back(std::move(line));
    }
    std::vector<std::string> Take() {
        std::lock_guard lock(m_);
        std::vector<std::string> out;
        out.swap(pending_);
        return out;
    }

private:
    std::mutex m_;
    std::vector<std::string> pending_;
    int said_ = 0;
};

// The switch LICHII_COOP_LOCAL_P1_DPAD_PROBE: unset/"1" on (reads and lines, from the run's first split frame), "0" off.
inline bool ProbeOn(const char* v = std::getenv("LICHII_COOP_LOCAL_P1_DPAD_PROBE")) {
    return !(v != nullptr && std::strcmp(v, "0") == 0);
}

// One step (pure): finds the panes when the screen changes, looks, says what is new and returns the verdict.
class Probe {
public:
    Verdict Step(const ReadFn& read, std::uint64_t screen, const std::optional<Rule>& rule, Lines& lines) {
        if (screen == 0) return Verdict::unknown;
        if (screen != searched_) {
            searched_ = screen, found_.reset(), last_.reset();
            std::string why;
            found_ = Find(read, screen, why);
            lines.Say(std::string("player 1's d-pad row probe: ") + (found_ ? "found " : "not found: ") + why);
        }
        if (!found_) return Verdict::unknown;
        const std::optional<Look> k = LookAt(read, *found_);
        if (!k) {
            if (last_) lines.Say(std::string("player 1's d-pad row probe: ") + kRowPane + " no longer readable");
            last_.reset(), searched_ = 0;   // (looked for again next time)
            return Verdict::unknown;
        }
        const Verdict v = VerdictOf(k, rule);
        if (!last_) lines.Say("player 1's d-pad row probe (verdict " + std::string(NameOf(v)) + "): " + Describe(*k));
        else if (!SameState(*last_, *k))
            lines.Say("player 1's d-pad row probe (verdict " + std::string(NameOf(v)) + "): " + Changes(*last_, *k));
        last_ = k;
        return v;
    }

private:
    std::uint64_t searched_ = 0;
    std::optional<Found> found_;
    std::optional<Look> last_;
};

// The HUD site's part (Game::HudFit, the canvas thread, each time PlayerStatus_00's canvas is set up): from the first
// split frame of the run on, every kEvery-th call, a step; its verdict to the board, its lines to `say`.
class CanvasProbe {
public:
    static constexpr int kEvery = 6;
    using SayFn = std::function<void(const std::string&)>;
    CanvasProbe(bool on = ProbeOn(), std::optional<Rule> rule = RuleFrom()) : on_(on), rule_(rule) {}
    void OnCanvas(std::uint64_t screen, bool split_now, const ReadFn& read, const SayFn& say, Board& board = TheBoard(),
                  std::int64_t now_ms = NowMs()) {
        if (!on_) return;
        std::lock_guard lock(m_);
        if (split_now) split_seen_ = true;
        if (!split_seen_ || n_++ % kEvery != 0) return;
        board.Set(probe_.Step(read, screen, rule_, lines_), now_ms);
        for (const std::string& l : lines_.Take())
            if (say) say(l + (split_now ? " [split]" : " [whole picture]"));
    }

private:
    const bool on_;
    const std::optional<Rule> rule_;
    std::mutex m_;
    bool split_seen_ = false;
    int n_ = 0;
    Probe probe_;
    Lines lines_;
};
inline CanvasProbe& TheCanvasProbe() {
    static CanvasProbe p;
    return p;
}

}  // namespace CoopLocalP1DpadProbe
