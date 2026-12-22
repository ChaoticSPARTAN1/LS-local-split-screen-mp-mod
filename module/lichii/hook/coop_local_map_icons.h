// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the game's own map icons on player 2's minimap (HUD-INVENTORY H13, ledger B034). Credit:
// ChaoticSPARTAN1. Stream rc2hud-7. Builds on rc2ui-hud's minimap for her (coop_local_minimap.h: the area's Mini
// picture at the bottom right of her half, her arrow) and rc2ui-hud2's marks (both players, their cones).
//
// ChaoticSPARTAN1's hardware photo 2 (REFERENCE-HARDWARE-HUD-2.jpg, Kakariko, kid) shows the game's minimap with its icons: the double
// arrows at the area's exits (top, left, right) and the House of Skulltula's spider web. Player 1's half shows the game's
// own minimap (MapMenu_00 > Pa_MapIcon_00) with these; player 2's (the module's) had the picture and arrows only.
//
// What the game shows, from its own files (tools/puppet_pack/hud_mapicons.py reads them into the HUD pack's
// maps/icons.txt and maps/icons/*.png):
//  - Exits: MapIconEntranceAnchor placements (IconType 0) with the double arrow (MapIconArrow_00) a little past the
//    placement, turned by its IconRotate (degrees, counter-clockwise from up the map). IsVisible false: none.
//    A dungeon's door (IconType 1, Kakariko's well, the Deku Tree) shows NO arrow in the photo (the well) and in round
//    sak12 (player 1's game minimap, Kokiri Forest: the Deku Tree): left out unless asked for (kind "d").
//  - Places: MapIconFacilityAnchor (shops, minigames, Great Fairies, the House of Skulltula...), the picture the
//    layout's Type curve picks for its MapIconAnchorType, shown once its MapIconFacilityIsOpen Bool flag is set (the
//    flag names a first talk or the event that opens it). The photo's web = GatheringTokenGold_FirstTalk.
//  - Heart pieces taken: HeartPieceAnchor (its GameDataPath Bool, or the linked heart piece's 64-bit key), with the
//    game's "taken" heart (PaMapIconCollect_00 has only the ...Check pictures). One that a place links to is drawn by
//    the place (PaMapIconFacility_00's N_Collect_00 hearts at its upper right). [inference: never seen on hardware;
//    the round's later-game save must show one, single player and split]
//  - Gold Skulltulas taken (each Enemy_Skulltula_Gold placement's 64-bit key): the game's "taken" skull sign. No map
//    anchor names them, so whether the minimap shows them is not known: only when asked for (kind "s").
//  - Dungeon icons (doors, chests, the boss, Ruto, the water levels) wait for a dungeon minimap for her (ledger B023).
//
// Where (measured on ChaoticSPARTAN1's photo 2 and checked on round sak12's player 1 minimap): the Mini picture spans the
// capture's Height metres across AND down (kSpan 1.0), centred on its camera. The exits sit 2.35 % of the picture past
// their placement; an exit's arrows are 5.7 % of the picture across (the photo's three, sak12's two), a place 5.1 % (the
// photo's web), the taken marks 0.5 / 0.7 of a place (the layout's N_Collect_00 0.5 against the icons' 0.7). Each icon
// sits on its own dark shadow (its "Sh" picture, black at 0.55 as the HUD's hearts: sak12's arrows have dark edges). rc2ui-hud's 2000 / 1440 rule put the web at the
// hexagon roof's corner and the exits well inside the area; with 1.0 the web is on the roof and the arrows at the
// path ends, as in the photo. Her arrow and the players' marks use the same rule now (SpanPerHeight, below).
//
// How: the icons are drawn INTO her minimap's picture (Compose), so the area costs one overlay picture as before
// (the overlay holds at most 60 and never frees one: coop_draw_budget.h) and the exits' arrows turn as the game's do
// (the overlay cannot turn a picture). The picture is made again when an icon appears or goes (a flag changes): at
// most kMaxPerArea times per area per session, then the last one stays.
//
// Switches: LICHII_COOP_LOCAL_P2MAP_ICONS=0: none (her minimap as before). =all: every kind; or a list of kinds
// ("e,f,h,fh,d,x,s"); default "e,f,h,fh". LICHII_COOP_LOCAL_P2MAP_SPAN=<metres per Height>: the map rule (default 1;
// 1.3889 is rc2ui-hud's first rule). Off unless split with player 2 in play (it is part of her minimap).
//
// Standard C++ only, so the tests build it (tests/lichii/local_map_icons_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "coop/overlay/map_icons.hpp"

namespace CoopLocalMapIcons {

// ---- Switches ------------------------------------------------------------------------------------------------------
enum class Kind : int { exit, dungeon_in, dungeon_out, place, heart, place_heart, skull, count };
using Kinds = std::array<bool, static_cast<std::size_t>(Kind::count)>;

inline std::optional<Kind> KindOf(std::string_view s) {
    if (s == "e") return Kind::exit;
    if (s == "d") return Kind::dungeon_in;
    if (s == "x") return Kind::dungeon_out;
    if (s == "f") return Kind::place;
    if (s == "h") return Kind::heart;
    if (s == "fh") return Kind::place_heart;
    if (s == "s") return Kind::skull;
    return std::nullopt;
}
inline const char* NameOf(Kind k) {
    static constexpr const char* kNames[] = {"e", "d", "x", "f", "h", "fh", "s"};
    const auto i = static_cast<std::size_t>(k);
    return i < std::size(kNames) ? kNames[i] : "?";
}
inline Kinds DefaultKinds() {
    Kinds k{};
    for (Kind on : {Kind::exit, Kind::place, Kind::heart, Kind::place_heart}) k[static_cast<std::size_t>(on)] = true;
    return k;
}
// LICHII_COOP_LOCAL_P2MAP_ICONS: unset, "1" or "on": DefaultKinds; "0" or "off": none; "all": every kind; else a list
// of kinds ("e,f"); a list with no known kind: the default.
inline Kinds KindsFrom(const char* v) {
    if (v == nullptr || *v == 0 || std::strcmp(v, "1") == 0 || std::strcmp(v, "on") == 0) return DefaultKinds();
    if (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0) return Kinds{};
    Kinds k{};
    if (std::strcmp(v, "all") == 0) {
        k.fill(true);
        return k;
    }
    bool any = false;
    std::string_view rest(v);
    while (!rest.empty()) {
        const auto comma = rest.find(',');
        const std::string_view one = rest.substr(0, comma);
        if (const auto kind = KindOf(one)) k[static_cast<std::size_t>(*kind)] = true, any = true;
        if (comma == std::string_view::npos) break;
        rest.remove_prefix(comma + 1);
    }
    return any ? k : DefaultKinds();
}
inline const Kinds& TheKinds() {
    static const Kinds kinds = KindsFrom(std::getenv("LICHII_COOP_LOCAL_P2MAP_ICONS"));
    return kinds;
}
inline bool On() {
    const Kinds& k = TheKinds();
    return std::any_of(k.begin(), k.end(), [](bool b) { return b; });
}

// The Mini picture's span across and down, in metres per the capture's Height (measured: 1.0). A finite number in
// [0.25, 4]; anything else: the measured 1.
inline constexpr float kSpan = 1.0f;
inline float SpanFrom(const char* v) {
    if (v == nullptr || *v == 0) return kSpan;
    char* end = nullptr;
    const float f = std::strtof(v, &end);
    if (end == v || *end != 0 || !std::isfinite(f) || f < 0.25f || f > 4.0f) return kSpan;
    return f;
}
inline float SpanPerHeight() {
    static const float span = SpanFrom(std::getenv("LICHII_COOP_LOCAL_P2MAP_SPAN"));
    return span;
}

// ---- The pack's icons (maps/icons.txt, tools/puppet_pack/hud_mapicons.py) ----------------------------------------
// One "when" term: a Bool flag by name ("b:<name>") or a 64-bit key ("k:<16 hex>"). Its text is its id on the board.
struct Term {
    bool key64 = false;
    std::string name;        // the Bool flag's name (key64 false)
    std::uint64_t key = 0;   // the 64-bit key (key64 true)
    std::string text;        // as in the file
    bool operator==(const Term& o) const { return text == o.text; }
};
inline std::optional<Term> TermOf(std::string_view s) {
    Term t;
    t.text = std::string(s);
    if (s.size() > 2 && s.substr(0, 2) == "b:") {
        t.name = std::string(s.substr(2));
        return t;
    }
    if (s.size() == 18 && s.substr(0, 2) == "k:") {
        std::uint64_t v = 0;
        for (const char c : s.substr(2)) {
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return std::nullopt;
            v = v << 4 | static_cast<std::uint64_t>(d);
        }
        t.key64 = true, t.key = v;
        return t;
    }
    return std::nullopt;
}

struct Icon {
    Kind kind = Kind::exit;
    std::string picture;   // maps/icons/<picture>.png
    float x = 0, z = 0;    // the placement, world metres
    float turn = 0;        // degrees, counter-clockwise from up the map
    int slot = 0;          // a place's heart: 0 or 1
    std::vector<Term> when;   // all true (none: always)
};

class Table {
public:
    // icons.txt; a bad line is skipped and counted.
    static Table Parse(std::string_view text, int* bad = nullptr) {
        Table t;
        int bad_lines = 0;
        std::vector<Icon>* scene = nullptr;
        std::size_t at = 0;
        while (at <= text.size()) {
            const std::size_t nl = text.find('\n', at);
            std::string_view line = text.substr(at, nl == std::string_view::npos ? std::string_view::npos : nl - at);
            at = nl == std::string_view::npos ? text.size() + 1 : nl + 1;
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
            if (line.empty() || line.front() == '#') continue;
            std::istringstream in{std::string(line)};
            std::string word;
            in >> word;
            if (word == "scene") {
                std::string name;
                if (in >> name) {
                    scene = &t.scenes_[name];
                } else {
                    scene = nullptr, bad_lines++;
                }
                continue;
            }
            std::string kind, picture, when;
            Icon icon;
            if (word != "i" || scene == nullptr || !(in >> kind >> picture >> icon.x >> icon.z >> icon.turn >> icon.slot >> when) ||
                !std::isfinite(icon.x) || !std::isfinite(icon.z) || !std::isfinite(icon.turn) || icon.slot < 0 || icon.slot > 1 ||
                picture.empty() || picture.find('/') != std::string::npos || picture.find('\\') != std::string::npos ||
                picture.find("..") != std::string::npos) {
                bad_lines++;
                continue;
            }
            const auto k = KindOf(kind);
            bool ok = k.has_value();
            if (ok && when != "-") {
                std::string_view rest(when);
                while (ok && !rest.empty()) {
                    const auto amp = rest.find('&');
                    const auto term = TermOf(rest.substr(0, amp));
                    if (term) {
                        icon.when.push_back(*term);
                    } else {
                        ok = false;
                    }
                    if (amp == std::string_view::npos) break;
                    rest.remove_prefix(amp + 1);
                }
            }
            if (!ok) {
                bad_lines++;
                continue;
            }
            icon.kind = *k, icon.picture = picture;
            scene->push_back(std::move(icon));
        }
        if (bad != nullptr) *bad = bad_lines;
        return t;
    }
    // The icons of `scene` (the Banc scene name, e.g. KakarikoVillage_Adult_Alternative), else of the area's own era
    // scene (<location>_Child / _Adult). Null when none.
    const std::vector<Icon>* Find(std::string_view scene, std::string_view location = {}, bool adult = false) const {
        if (const auto it = scenes_.find(std::string(scene)); it != scenes_.end()) return &it->second;
        if (!location.empty())
            if (const auto it = scenes_.find(std::string(location) + (adult ? "_Adult" : "_Child")); it != scenes_.end())
                return &it->second;
        return nullptr;
    }
    std::size_t Scenes() const { return scenes_.size(); }
    std::size_t Icons() const {
        std::size_t n = 0;
        for (const auto& [_, v] : scenes_) n += v.size();
        return n;
    }

private:
    std::map<std::string, std::vector<Icon>, std::less<>> scenes_;
};

// ---- Which icons show ----------------------------------------------------------------------------------------------
// `value`: a term's value now (none: not read, or not in the game's tables: taken as false).
using Lookup = std::function<std::optional<bool>(const Term&)>;
inline bool Shows(const Icon& icon, const Kinds& kinds, const Lookup& value) {
    if (!kinds[static_cast<std::size_t>(icon.kind)]) return false;
    for (const Term& t : icon.when)
        if (!value || !value(t).value_or(false)) return false;
    return true;
}
// Bit i: icon i shows (the first 64 icons of an area; areas have at most about 15).
inline std::uint64_t Mask(const std::vector<Icon>& icons, const Kinds& kinds, const Lookup& value) {
    std::uint64_t m = 0;
    for (std::size_t i = 0; i < icons.size() && i < 64; i++)
        if (Shows(icons[i], kinds, value)) m |= std::uint64_t{1} << i;
    return m;
}
// Every term the area's icons of these kinds ask about, once each.
inline std::vector<Term> TermsOf(const std::vector<Icon>& icons, const Kinds& kinds) {
    std::vector<Term> out;
    for (const Icon& icon : icons) {
        if (!kinds[static_cast<std::size_t>(icon.kind)]) continue;
        for (const Term& t : icon.when)
            if (std::find(out.begin(), out.end(), t) == out.end()) out.push_back(t);
    }
    return out;
}

// ---- Where, on the picture (pixels of the picture, y down) ---------------------------------------------------------
inline constexpr float kExitIcon = 0.057f;      // an exit's arrows' box, a share of the picture's width
inline constexpr float kIcon = 0.051f;          // a place's box (the photo's web)
inline constexpr float kExitOut = 0.0235f;      // an exit's arrow past its placement, the way it points
inline constexpr float kCollect = kIcon * 0.5f / 0.7f;   // a taken mark's box (N_Collect_00 0.5 against the icons' 0.7)
// A place's hearts (PaMapIconFacility_00 > N_Collect_00 at 50, 50; hearts at 0 and 108, 12 inside it at 0.5), in the
// layout's units; one unit is kUnit of the picture's width (a place's 192 units * 0.7 = kIcon).
inline constexpr float kUnit = kIcon / (192.0f * 0.7f);
inline constexpr float kPlaceHeartX = 50.0f, kPlaceHeartStep = 54.0f, kPlaceHeartUp = 56.0f;
// The order they are drawn in (later over earlier): marks, exits, places, a place's hearts.
inline int Layer(Kind k) {
    switch (k) {
    case Kind::heart:
    case Kind::skull: return 0;
    case Kind::exit:
    case Kind::dungeon_in:
    case Kind::dungeon_out: return 1;
    case Kind::place: return 2;
    case Kind::place_heart: return 3;
    default: return 0;
    }
}

struct Placed {
    float x = 0, y = 0;   // the icon's middle
    float size = 0;       // its box across and down
    float angle = 0;      // radians, counter-clockwise on the picture (the picture's own up when 0)
};
// `w` x `h`: the picture's pixels; `span_per_height`: SpanPerHeight(). None for a bad capture or numbers.
inline std::optional<Placed> PlaceOn(const Icon& icon, const coop::overlay::map::Capture& c, float w, float h,
                                     float span_per_height = SpanPerHeight()) {
    if (!(w > 0) || !(h > 0) || !(c.height > 0) || !(span_per_height > 0) || !std::isfinite(icon.x) || !std::isfinite(icon.z))
        return std::nullopt;
    const float span = c.height * span_per_height;
    Placed p;
    p.x = ((icon.x - c.centre_x) / span + 0.5f) * w;
    p.y = ((icon.z - c.centre_z) / span + 0.5f) * h;
    const bool exit = icon.kind == Kind::exit || icon.kind == Kind::dungeon_in || icon.kind == Kind::dungeon_out;
    const bool mark = icon.kind == Kind::heart || icon.kind == Kind::skull || icon.kind == Kind::place_heart;
    p.size = (mark ? kCollect : exit ? kExitIcon : kIcon) * w;
    if (exit) {
        p.angle = icon.turn * 3.14159265f / 180.0f;
        // (up the picture, turned counter-clockwise: 0 up, 90 left, 270 right)
        p.x += -std::sin(p.angle) * kExitOut * w;
        p.y += -std::cos(p.angle) * kExitOut * w;
    }
    if (icon.kind == Kind::place_heart) {
        p.x += (kPlaceHeartX + kPlaceHeartStep * static_cast<float>(icon.slot)) * kUnit * w;
        p.y -= kPlaceHeartUp * kUnit * w;
    }
    return p;
}

// ---- Drawing an icon into the picture (RGBA, straight alpha, rows top down) ---------------------------------------
struct Rgba {
    int w = 0, h = 0;
    std::vector<std::uint8_t> px;   // w * h * 4
    bool Ok() const { return w > 0 && h > 0 && px.size() == static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4; }
};
// The icon picture `src` over `dst`, its box `at.size` across centred at (at.x, at.y), turned by at.angle: each pixel
// the mean of 4 x 4 bilinear samples (colour weighted by alpha), laid over what is there. Returns the pixels touched.
inline int Compose(Rgba& dst, const Rgba& src, const Placed& at) {
    if (!dst.Ok() || !src.Ok() || !(at.size > 0) || !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.angle))
        return 0;
    constexpr int kSub = 4;
    const float half = at.size * 0.7072f + 1.0f;   // (the turned box's reach)
    const int x0 = std::max(0, static_cast<int>(std::floor(at.x - half))), x1 = std::min(dst.w - 1, static_cast<int>(std::ceil(at.x + half)));
    const int y0 = std::max(0, static_cast<int>(std::floor(at.y - half))), y1 = std::min(dst.h - 1, static_cast<int>(std::ceil(at.y + half)));
    const float ca = std::cos(at.angle), sa = std::sin(at.angle);
    const auto texel = [&src](int x, int y, std::array<float, 4>& acc, float k) {
        if (x < 0 || y < 0 || x >= src.w || y >= src.h) return;
        const std::uint8_t* p = &src.px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(src.w) + static_cast<std::size_t>(x)) * 4];
        const float a = p[3] / 255.0f * k;
        acc[0] += p[0] * a, acc[1] += p[1] * a, acc[2] += p[2] * a, acc[3] += a;
    };
    int touched = 0;
    for (int py = y0; py <= y1; py++) {
        for (int px = x0; px <= x1; px++) {
            std::array<float, 4> acc{};
            for (int sy = 0; sy < kSub; sy++) {
                for (int sx = 0; sx < kSub; sx++) {
                    const float dx = static_cast<float>(px) + (static_cast<float>(sx) + 0.5f) / kSub - at.x;
                    const float dy = static_cast<float>(py) + (static_cast<float>(sy) + 0.5f) / kSub - at.y;
                    // (back by the turn: the icon's own frame; counter-clockwise on a y-down picture)
                    const float rx = dx * ca - dy * sa, ry = dx * sa + dy * ca;
                    const float fx = (rx / at.size + 0.5f) * static_cast<float>(src.w) - 0.5f;
                    const float fy = (ry / at.size + 0.5f) * static_cast<float>(src.h) - 0.5f;
                    if (fx < -1.0f || fy < -1.0f || fx > static_cast<float>(src.w) || fy > static_cast<float>(src.h)) continue;
                    const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
                    const float tx = fx - static_cast<float>(ix), ty = fy - static_cast<float>(iy);
                    texel(ix, iy, acc, (1 - tx) * (1 - ty));
                    texel(ix + 1, iy, acc, tx * (1 - ty));
                    texel(ix, iy + 1, acc, (1 - tx) * ty);
                    texel(ix + 1, iy + 1, acc, tx * ty);
                }
            }
            const float a = acc[3] / (kSub * kSub);
            if (a <= 0.0f) continue;
            std::uint8_t* d = &dst.px[(static_cast<std::size_t>(py) * static_cast<std::size_t>(dst.w) + static_cast<std::size_t>(px)) * 4];
            const float da = d[3] / 255.0f, oa = a + da * (1 - a);
            for (int k = 0; k < 3; k++) {
                const float top = acc[k] / acc[3];   // (the samples' colour, alpha weighted)
                const float v = (top * a + d[k] * da * (1 - a)) / oa;
                d[k] = static_cast<std::uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
            }
            d[3] = static_cast<std::uint8_t>(std::clamp(oa * 255.0f + 0.5f, 0.0f, 255.0f));
            touched++;
        }
    }
    return touched;
}

// The icons that show, in drawing order (Layer, then file order): indexes into `icons`.
inline std::vector<std::size_t> DrawOrder(const std::vector<Icon>& icons, std::uint64_t mask) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < icons.size() && i < 64; i++)
        if (mask >> i & 1) out.push_back(i);
    std::stable_sort(out.begin(), out.end(), [&icons](std::size_t a, std::size_t b) { return Layer(icons[a].kind) < Layer(icons[b].kind); });
    return out;
}

// ---- The flags, from the calc thread to the draw thread ------------------------------------------------------------
// The draw thread says which terms its area asks about (Want); the calc thread reads them from the game (Wanted, then
// Answer, at its pace); the draw thread reads the answers back (Value). `Ready`: answers for the terms asked last.
class Board {
public:
    void Want(const std::vector<Term>& terms) {
        std::lock_guard lock(m_);
        if (terms == wanted_) return;
        wanted_ = terms;
        asked_++;
    }
    std::pair<std::vector<Term>, std::uint64_t> Wanted() const {
        std::lock_guard lock(m_);
        return {wanted_, asked_};
    }
    void Answer(std::uint64_t asked, const std::map<std::string, std::optional<bool>>& values) {
        std::lock_guard lock(m_);
        if (asked != asked_) return;   // (a newer question came meanwhile)
        values_ = values;
        answered_ = asked;
    }
    bool Ready() const {
        std::lock_guard lock(m_);
        return answered_ == asked_;
    }
    std::optional<bool> Value(const Term& t) const {
        std::lock_guard lock(m_);
        const auto it = values_.find(t.text);
        return it != values_.end() ? it->second : std::nullopt;
    }
    void Clear() {
        std::lock_guard lock(m_);
        wanted_.clear(), values_.clear();
        asked_++, answered_ = asked_;
    }

private:
    mutable std::mutex m_;
    std::vector<Term> wanted_;
    std::map<std::string, std::optional<bool>> values_;
    std::uint64_t asked_ = 0, answered_ = 0;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

// The calc thread's step: every wanted term read through `bool_flag` (a Bool flag by name) and `key64` (a 64-bit key).
inline void AnswerNow(Board& board, const std::function<std::optional<bool>(const std::string&)>& bool_flag,
                      const std::function<std::optional<bool>(std::uint64_t)>& key64) {
    const auto [terms, asked] = board.Wanted();
    std::map<std::string, std::optional<bool>> values;
    for (const Term& t : terms) values[t.text] = t.key64 ? (key64 ? key64(t.key) : std::nullopt) : (bool_flag ? bool_flag(t.name) : std::nullopt);
    board.Answer(asked, values);
}

// ---- One area's pictures (the draw thread): when to make it again ----------------------------------------------------
inline constexpr int kMaxPerArea = 4;      // (each costs an overlay picture for good)
inline constexpr std::int64_t kWaitMs = 1000;   // (no answer this long after entering an area: drawn with what is known)
class Made {
public:
    // What to do for `file` with icons `mask`: Use(id) an existing picture, Make a new one, or Keep the last (no room
    // left for this area: kMaxPerArea reached).
    enum class Do { use, make, keep };
    struct Step {
        Do what = Do::make;
        int id = 0;
    };
    Step For(const std::string& file, std::uint64_t mask) const {
        const auto it = areas_.find(file);
        if (it == areas_.end()) return {Do::make, 0};
        for (const auto& [m, id] : it->second.made)
            if (m == mask) return {Do::use, id};
        if (static_cast<int>(it->second.made.size()) >= kMaxPerArea) return {Do::keep, it->second.last};
        return {Do::make, 0};
    }
    // A picture made for `file` with `mask` (0: it could not be made; the last good one is kept).
    void Note(const std::string& file, std::uint64_t mask, int id) {
        auto& a = areas_[file];
        a.made.emplace_back(mask, id != 0 ? id : a.last);
        if (id != 0) a.last = id;
    }
    // The last good picture for `file` (0: none).
    int Last(const std::string& file) const {
        const auto it = areas_.find(file);
        return it == areas_.end() ? 0 : it->second.last;
    }
    int Count(const std::string& file) const {
        const auto it = areas_.find(file);
        return it == areas_.end() ? 0 : static_cast<int>(it->second.made.size());
    }
    // (rc2r1-minimap-pool) A picture let go (coop_picture_pool.h): every mask that used it is forgotten, so it is made
    // again when next wanted (an area with none left starts afresh); the last good one is the newest left.
    void DropId(int id) {
        if (id == 0) return;
        for (auto it = areas_.begin(); it != areas_.end();) {
            auto& a = it->second;
            a.made.erase(std::remove_if(a.made.begin(), a.made.end(), [id](const auto& m) { return m.second == id; }), a.made.end());
            if (a.last == id) {
                a.last = 0;
                for (auto m = a.made.rbegin(); m != a.made.rend(); ++m)
                    if (m->second != 0) {
                        a.last = m->second;
                        break;
                    }
            }
            it = a.made.empty() ? areas_.erase(it) : std::next(it);
        }
    }

private:
    struct Area {
        std::vector<std::pair<std::uint64_t, int>> made;
        int last = 0;
    };
    std::map<std::string, Area> areas_;
};

}  // namespace CoopLocalMapIcons
