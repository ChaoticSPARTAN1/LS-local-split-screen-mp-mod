// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (stream rc2r1-minimap-pool, ledger B105): the split HUD's overlay pictures, kept by key, let go when
// they are not drawn for a while and room is needed. Credit: ChaoticSPARTAN1.
//
// Why: Hookshot keeps every picture the module hands it (hos_coop_draw.h image) and the module may hold 60
// (coop_draw_budget.h). The HUD pack has far more than 60 (its hearts, keys, d-pad and fairy pieces, 46 item icons, 39
// minimaps, place-card lines, ...) and every one drawn once in a run stayed for good, so by the adult part of round
// rc2.1r1b the 60 places were full and player 2's Mini_KokiriForest_Adult_00.png could not be made (log 68673/68675).
//
// What (each part only for the split HUD's own pictures, which are made only in local split with player 2 seated):
// - Pool: the pictures by key (a pack file, or "icons|<map file>|<mask>" for her minimap with the game's icons), each
//   with the draw frame it was last asked for. A picture not asked for in `idle_frames` frames may be let go.
// - Get / MakeIn: a picture within the budget; with no room left, the least recently used idle ones are let go
//   (Hookshot's forget_image, handed by hos_coop_draw_forget) and the picture is made again in their place. A picture
//   that had no room is tried again later (every kRetryFrames frames, only when there may be room), not given up for
//   good as before. A file that would not load is not tried again.
// - Probe: the B105 line (who holds the places when one is refused), Held().
//
// Switches (read once):
// - LICHII_COOP_LOCAL_PICTURE_FORGET: unset / 1 on; 0 = never let go (as RC2.1). Needs a Hookshot with forget_image (the
//   rc2r1-minimap-pool renderer patch; RX_VK_COOP_FORGET=0 there hands none): without it nothing is let go.
// - LICHII_COOP_LOCAL_MAP_RESERVE: places kept for her minimap pictures (coop_draw_budget.h SetMapReserve). Unset: 6;
//   0 = none (as RC2.1); at most 16. Works with RC2.1's renderer too.
// - LICHII_COOP_LOCAL_PICTURE_IDLE: frames a picture must go undrawn before it may be let go. Unset: 120; 2 to 3600.
// - LICHII_COOP_LOCAL_PICTURE_PROBE: the most B105 probe lines and let-go lines. Unset: 24; 0 = none.
//
// Standard C++ only (no game, no Hookshot), so the tests build it.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "coop_draw_budget.h"

namespace CoopPicturePool {

using CoopDrawBudget::Kind;

inline constexpr int kDefaultMapReserve = 6;
inline constexpr int kMaxMapReserve = 16;
inline constexpr int kDefaultIdleFrames = 120;   // (2 s at 60 frames a second)
inline constexpr int kLetGoPerFrame = 2;          // (Hookshot frees them a few frames later: kept few at once)
inline constexpr int kRetryFrames = 30;           // (a picture refused for room: asked again at most this often)
inline constexpr int kDefaultProbeLines = 24;

struct Switches {
    bool forget = true;
    int map_reserve = kDefaultMapReserve;
    int idle_frames = kDefaultIdleFrames;
    int probe_lines = kDefaultProbeLines;
};

inline std::optional<int> IntOf(const char* v) {
    if (v == nullptr || *v == 0) return std::nullopt;
    char* end = nullptr;
    const long n = std::strtol(v, &end, 10);
    if (end == v || *end != 0) return std::nullopt;
    return static_cast<int>(std::clamp<long>(n, -1000000, 1000000));
}

inline Switches SwitchesFrom(const char* forget, const char* reserve, const char* idle, const char* probe) {
    Switches s;
    s.forget = !(forget != nullptr && std::string_view(forget) == "0");
    if (const auto n = IntOf(reserve)) s.map_reserve = std::clamp(*n, 0, kMaxMapReserve);
    if (const auto n = IntOf(idle)) s.idle_frames = std::clamp(*n, 2, 3600);
    if (const auto n = IntOf(probe)) s.probe_lines = std::clamp(*n, 0, 1000);
    return s;
}

inline const Switches& TheSwitches() {
    static const Switches s = SwitchesFrom(std::getenv("LICHII_COOP_LOCAL_PICTURE_FORGET"), std::getenv("LICHII_COOP_LOCAL_MAP_RESERVE"),
                                           std::getenv("LICHII_COOP_LOCAL_PICTURE_IDLE"), std::getenv("LICHII_COOP_LOCAL_PICTURE_PROBE"));
    return s;
}

// Hookshot's forget_image (hos_coop_forget_image_fn in the renderer's gpu/vk/hos_coop_draw.h; the module's copy of that
// header stays the bridge patch's), handed once by hos_coop_draw_forget; none from an older Hookshot.
using ForgetFn = void (*)(int id);
inline std::atomic<ForgetFn>& Forget() {
    static std::atomic<ForgetFn> fn{nullptr};
    return fn;
}

// The probe's group for a key: "maps" (her minimap pictures), "item icons" (icons/...), else the file name up to its
// first '-' (fairy-rays-00.png -> "fairy", place-line-0-bar.png -> "place").
inline std::string FileName(std::string_view key) {
    if (key.rfind("icons|", 0) == 0) {
        key.remove_prefix(6);
        if (const auto bar = key.find('|'); bar != std::string_view::npos) key = key.substr(0, bar);
    }
    if (const auto slash = key.find_last_of("/\\"); slash != std::string_view::npos) key.remove_prefix(slash + 1);
    return std::string(key);
}
inline std::string GroupOf(std::string_view key, Kind kind) {
    if (kind == Kind::map || key.rfind("icons|", 0) == 0) return "maps";
    const auto slash = key.find_last_of("/\\");
    if (slash != std::string_view::npos && slash >= 6 && key.substr(slash - 6, 6) == "/icons") return "item icons";
    std::string name = FileName(key);
    if (const auto dash = name.find_first_of("-_"); dash != std::string::npos && dash > 0) name.resize(dash);
    else if (const auto dot = name.rfind('.'); dot != std::string::npos && dot > 0) name.resize(dot);
    return name;
}

enum class Fail { none, load, room };

struct Entry {
    int id = 0, w = 0, h = 0;
    Kind kind = Kind::needed;
    std::uint64_t used = 0;       // (the draw frame it was last asked for)
    Fail fail = Fail::none;
    std::uint64_t failed_at = 0;  // (the frame it was last refused for room)
};

// What a Get / MakeIn did, for the caller's log lines and owners (the minimap icons' table).
struct Events {
    struct Gone {
        std::string key;
        int id = 0;
        Kind kind = Kind::needed;
        std::uint64_t idle = 0;
    };
    std::vector<Gone> let_go;
    bool refused = false;   // (no room, even after letting go)
    bool made = false;
};

class Pool {
public:
    // Once a draw frame, before the HUD asks for its pictures.
    void Frame() {
        frame_++;
        let_go_now_ = 0;
    }
    std::uint64_t Now() const { return frame_; }

    Entry* Find(const std::string& key) {
        const auto it = entries_.find(key);
        return it == entries_.end() ? nullptr : &it->second;
    }
    const Entry* Find(const std::string& key) const {
        const auto it = entries_.find(key);
        return it == entries_.end() ? nullptr : &it->second;
    }
    // Marks a picture as drawn this frame (by its id: the minimap icons' table hands ids back).
    void TouchId(int id) {
        if (id == 0) return;
        if (const auto it = by_id_.find(id); it != by_id_.end())
            if (Entry* e = Find(it->second)) e->used = frame_;
    }
    void Put(const std::string& key, const Entry& e) {
        if (const Entry* old = Find(key); old != nullptr && old->id != 0) by_id_.erase(old->id);
        entries_[key] = e;
        if (e.id != 0) by_id_[e.id] = key;
    }
    // The least recently used picture not asked for in `idle` frames: its key (none: nothing may go).
    std::optional<std::string> Victim(std::uint64_t idle) const {
        const std::string* best = nullptr;
        std::uint64_t oldest = 0;
        for (const auto& [key, e] : entries_) {
            if (e.id == 0 || frame_ < e.used + idle) continue;
            if (best == nullptr || e.used < oldest) best = &key, oldest = e.used;
        }
        return best ? std::optional<std::string>(*best) : std::nullopt;
    }
    // Takes it out (its id is no longer handed out); its entry as it was. The owner hook hears of it first, before the
    // id can be handed out again by Hookshot for another picture (the minimap icons' table, Made::DropId).
    std::optional<Entry> Drop(const std::string& key) {
        const auto it = entries_.find(key);
        if (it == entries_.end()) return std::nullopt;
        Entry e = it->second;
        if (e.id != 0) by_id_.erase(e.id);
        entries_.erase(it);
        if (on_drop_ && e.id != 0) on_drop_(key, e.id);
        return e;
    }
    void OnDrop(std::function<void(const std::string& key, int id)> fn) { on_drop_ = std::move(fn); }
    bool MayLetGoNow() const { return let_go_now_ < kLetGoPerFrame; }
    void NoteLetGo() { let_go_now_++, let_go_total_++; }
    int LetGoTotal() const { return let_go_total_; }
    // Pictures held now (made, not let go).
    int Held() const { return static_cast<int>(by_id_.size()); }
    // The probe's text: the groups holding places, most first ("item icons 14, fairy 12, maps 2 (Mini_A.png, ...)").
    std::string HeldText(std::size_t most = 12) const {
        std::map<std::string, int> count;
        std::vector<std::string> maps;
        for (const auto& [key, e] : entries_) {
            if (e.id == 0) continue;
            const std::string g = GroupOf(key, e.kind);
            count[g]++;
            if (g == "maps" && maps.size() < 6) maps.push_back(FileName(key) + (key.rfind("icons|", 0) == 0 ? "+icons" : ""));
        }
        std::vector<std::pair<std::string, int>> v(count.begin(), count.end());
        std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        std::string s;
        for (std::size_t i = 0; i < v.size() && i < most; i++) {
            if (!s.empty()) s += ", ";
            s += v[i].first + " " + std::to_string(v[i].second);
            if (v[i].first == "maps" && !maps.empty()) {
                s += " (";
                for (std::size_t k = 0; k < maps.size(); k++) s += (k ? ", " : "") + maps[k];
                s += ")";
            }
        }
        if (v.size() > most) s += ", ...";
        return s.empty() ? std::string("none") : s;
    }

private:
    std::map<std::string, Entry> entries_;
    std::map<int, std::string> by_id_;
    std::function<void(const std::string&, int)> on_drop_;
    std::uint64_t frame_ = 1;
    int let_go_now_ = 0, let_go_total_ = 0;
};

// Lets go of idle pictures, one at a time (kLetGoPerFrame a frame at most), until `budget` has room for `kind` or none
// may go. True when there is room.
inline bool MakeRoom(Pool& pool, CoopDrawBudget::Budget& budget, Kind kind, ForgetFn forget, const Switches& sw, Events& ev) {
    while (!budget.Room(kind)) {
        if (forget == nullptr || !sw.forget || !pool.MayLetGoNow()) return false;
        const auto victim = pool.Victim(static_cast<std::uint64_t>(sw.idle_frames));
        if (!victim) return false;
        const auto gone = pool.Drop(*victim);
        if (!gone || gone->id == 0) return false;
        forget(gone->id);
        budget.Give(gone->kind);
        pool.NoteLetGo();
        ev.let_go.push_back({*victim, gone->id, gone->kind, pool.Now() - gone->used});
    }
    return true;
}

// May a picture refused for room be tried again now? (Not more often than kRetryFrames, and only when there is room or
// something may be let go for it.)
inline bool RetryNow(const Pool& pool, const Entry& e, const CoopDrawBudget::Budget& budget, ForgetFn forget, const Switches& sw) {
    if (pool.Now() < e.failed_at + kRetryFrames) return false;
    if (budget.Room(e.kind)) return true;
    return forget != nullptr && sw.forget && pool.MayLetGoNow() && pool.Victim(static_cast<std::uint64_t>(sw.idle_frames)).has_value();
}

// Pixels already in hand (her minimap with the game's icons drawn in): made as `key` within the budget, letting go of
// idle pictures for room. `make(w, h, rgba, kind)`: the picture's id through the overlay's table (CoopDrawBudget::Make),
// 0 when not made.
template <class MakeFn>
Entry MakeIn(Pool& pool, CoopDrawBudget::Budget& budget, const std::string& key, Kind kind, int w, int h, const unsigned char* rgba,
             const MakeFn& make, ForgetFn forget, const Switches& sw, Events& ev) {
    Entry e;
    e.kind = kind, e.w = w, e.h = h, e.used = pool.Now();
    if (MakeRoom(pool, budget, kind, forget, sw, ev)) e.id = make(w, h, rgba, kind);
    if (e.id == 0) {
        e.fail = Fail::room, e.failed_at = pool.Now();
        ev.refused = true;
    } else {
        ev.made = true;
    }
    pool.Put(key, e);
    return e;
}

// A pack file's picture by `key`: the one held (marked drawn), else loaded (`load()`: std::optional of a picture with
// width, height and rgba) and made within the budget. A file that would not load: Fail::load, not tried again.
template <class LoadFn, class MakeFn>
Entry Get(Pool& pool, CoopDrawBudget::Budget& budget, const std::string& key, Kind kind, const LoadFn& load, const MakeFn& make,
          ForgetFn forget, const Switches& sw, Events& ev) {
    if (Entry* e = pool.Find(key)) {
        if (e->id != 0) {
            e->used = pool.Now();
            return *e;
        }
        if (e->fail == Fail::load) return *e;
        if (e->fail == Fail::room && !RetryNow(pool, *e, budget, forget, sw)) return *e;
    }
    auto img = load();
    if (!img) {
        Entry e;
        e.kind = kind, e.fail = Fail::load, e.used = pool.Now();
        pool.Put(key, e);
        return e;
    }
    return MakeIn(pool, budget, key, kind, img->width, img->height, img->rgba.data(), make, forget, sw, ev);
}

}  // namespace CoopPicturePool
