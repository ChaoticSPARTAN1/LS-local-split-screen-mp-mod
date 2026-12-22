// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen tests: a few of the second view's switches changed while the game runs, so several variants are seen in
// one launch (ChaoticSPARTAN1's batch rule: small rounds, flags batched per launch).
//
// LICHII_COOP_LOCAL_LIVE=<file>: the calc thread reads that file at most once a second. Each line "key=value"; a key
// that is missing (or the whole file) leaves the launch's own setting. Keys:
//   show1=0|1    the second layer marked shown like the first (coop_local_layer.h, LICHII_COOP_LOCAL_SHOW1, off by default)
//   layout=0|1   hos_coop_local_view_layout's two views (coop_local_cam2.h, LICHII_COOP_LOCAL_LAYOUT)
//   ratio1=<r>   the second layer's projection ratio (w / h): 0 = leave the game's, unset = the view's own shape
// Unset (the default): nothing is read, nothing changes. Only used while the layer research runs.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>

namespace CoopLocalLive {

struct Values {
    std::optional<bool> show1;
    std::optional<bool> layout;
    std::optional<float> ratio1;
    bool operator==(const Values&) const = default;
};

// The file's text to values (unknown keys and bad values are skipped).
inline Values Parse(const std::string& text) {
    Values v;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), val = line.substr(eq + 1);
        if (val.empty()) continue;
        if (key == "show1" && (val == "0" || val == "1")) v.show1 = val == "1";
        else if (key == "layout" && (val == "0" || val == "1")) v.layout = val == "1";
        else if (key == "ratio1") {
            char* e = nullptr;
            const float r = std::strtof(val.c_str(), &e);
            if (e != val.c_str() && r >= 0.0f && r <= 8.0f) v.ratio1 = r;
        }
    }
    return v;
}

// -1: not set (the launch's own), 0 / 1: set.
inline int Tri(const std::optional<bool>& b) { return b ? (*b ? 1 : 0) : -1; }

class Board {
public:
    // The calc thread: the file again when a second has passed. True when the values changed (to log them).
    bool Poll(const char* path = std::getenv("LICHII_COOP_LOCAL_LIVE")) {
        if (path == nullptr || *path == '\0') return false;
        const auto now = std::chrono::steady_clock::now();
        if (read_once_ && now < next_) return false;
        read_once_ = true;
        next_ = now + std::chrono::seconds(1);
        std::string text;
        if (std::FILE* f = std::fopen(path, "rb")) {
            char b[512];
            const std::size_t n = std::fread(b, 1, sizeof b, f);
            std::fclose(f);
            text.assign(b, n);
        }
        return Set(Parse(text));
    }
    bool Set(const Values& v) {
        if (v == now_) return false;
        now_ = v;
        show1_.store(Tri(v.show1), std::memory_order_release);
        layout_.store(Tri(v.layout), std::memory_order_release);
        ratio1_.store(v.ratio1 ? *v.ratio1 : -1.0f, std::memory_order_release);
        return true;
    }
    bool Show1(bool launch) const { const int t = show1_.load(std::memory_order_acquire); return t < 0 ? launch : t == 1; }
    bool Layout(bool launch) const { const int t = layout_.load(std::memory_order_acquire); return t < 0 ? launch : t == 1; }
    // The ratio to write: none = leave the game's; else `own` (the view's shape) unless the file names one.
    std::optional<float> Ratio1(float own) const {
        const float r = ratio1_.load(std::memory_order_acquire);
        if (r < 0.0f) return own;
        if (r == 0.0f) return std::nullopt;
        return r;
    }
    std::string Describe() const {
        char b[160];
        std::snprintf(b, sizeof b, "show1 %s, layout %s, ratio1 %s",
                      now_.show1 ? (*now_.show1 ? "1" : "0") : "launch", now_.layout ? (*now_.layout ? "1" : "0") : "launch",
                      now_.ratio1 ? std::to_string(*now_.ratio1).c_str() : "own");
        return b;
    }

private:
    std::atomic<int> show1_{-1}, layout_{-1};
    std::atomic<float> ratio1_{-1.0f};
    Values now_{};
    bool read_once_ = false;
    std::chrono::steady_clock::time_point next_{};
};

inline Board& Live() {
    static Board b;
    return b;
}

}  // namespace CoopLocalLive
