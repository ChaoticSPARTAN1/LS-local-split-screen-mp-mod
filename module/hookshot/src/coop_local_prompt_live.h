// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: live per-seat button prompt state on the draw thread (reads longshot_options.ini + hos_coop_pad_info).
// Credit: ChaoticSPARTAN1.
#pragma once

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "common/logging.h"
#include "coop_host_sym.h"
#include "coop_local_prompt_face.h"
#include "hos_coop_pads.h"

namespace CoopLocalPromptLive {

class State {
public:
    static constexpr unsigned kRecheckDraws = 60;

    void Refresh(int want_seat = -1) {
        const bool need_pad = want_seat >= 0 && want_seat < 4 && pad_name_[static_cast<std::size_t>(want_seat)].empty();
        if (ticks_++ % kRecheckDraws != 0 && !need_pad) return;
        RefreshIni();
        RefreshPads();
        RefreshLiveBindings();
    }

    CoopLocalPromptFace::Face FaceOf(int seat) {
        const int s = seat >= 0 && seat < 4 ? seat : 0;
        Refresh(s);
        const std::size_t i = static_cast<std::size_t>(s);
        const std::string& pad = !pad_name_[i].empty() ? pad_name_[i] : first_pad_;
        const CoopLocalPromptFace::Face f = seat_binds_[i].ResolveFace(pad);
        if (last_face_[i] != static_cast<int>(f) && log_count_ < 16) {
            last_face_[i] = static_cast<int>(f);
            log_count_++;
            LOG_INFO(Core, "coop: local co-op: prompt face: player {} -> {} (pad '{}', preset {}, button_prompts {})",
                     i + 1, CoopLocalPromptFace::FaceName(f), pad.empty() ? "(none)" : pad,
                     seat_binds_[i].layout_preset, seat_binds_[i].button_prompts);
        }
        return f;
    }

    const CoopLocalPromptFace::Binds& BindsNow(int seat = 0) {
        const int s = seat >= 0 && seat < 4 ? seat : 0;
        Refresh(s);
        return seat_binds_[static_cast<std::size_t>(s)];
    }

    std::string Glyph(int seat, std::string_view key) {
        const int s = seat >= 0 && seat < 4 ? seat : 0;
        const auto f = FaceOf(s);
        return CoopLocalPromptFace::GlyphFor(key, f, seat_binds_[static_cast<std::size_t>(s)]);
    }

    std::string TranslateGuideGlyph(int seat, std::string_view utf8) {
        const int s = seat >= 0 && seat < 4 ? seat : 0;
        const auto f = FaceOf(s);
        return CoopLocalPromptFace::TranslateGuideGlyph(utf8, f, seat_binds_[static_cast<std::size_t>(s)]);
    }

private:
    using PadBindingFn = int (*)(int seat, int sw, int slot);

    void RefreshIni() {
        const char* env = std::getenv("HOS_OPTIONS_FILE");
        const std::filesystem::path path = (env != nullptr && *env != '\0')
                                               ? std::filesystem::path(env)
                                               : std::filesystem::path("longshot_options.ini");
        std::error_code ec;
        const auto sz = std::filesystem::file_size(path, ec);
        if (ec) return;
        const auto mt = std::filesystem::last_write_time(path, ec);
        if (ec) return;
        if (ini_loaded_ && sz == ini_size_ && mt == ini_mtime_) return;
        std::ifstream in(path, std::ios::binary);
        if (!in) return;
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        for (int s = 0; s < 4; ++s) seat_binds_[static_cast<std::size_t>(s)] = CoopLocalPromptFace::Binds::ParseIni(text, s);
        ini_loaded_ = true, ini_size_ = sz, ini_mtime_ = mt;
    }

    void RefreshLiveBindings() {
        if (!bind_looked_) {
            bind_looked_ = true;
            pad_binding_ = reinterpret_cast<PadBindingFn>(CoopHostSym::Find("hos_coop_pad_binding"));
        }
        if (pad_binding_ == nullptr) return;
        for (int s = 0; s < 4; ++s) {
            auto& b = seat_binds_[static_cast<std::size_t>(s)];
            for (int sw = 0; sw < CoopLocalPromptFace::kSwCount; ++sw) {
                const int code = pad_binding_(s, sw, 0);
                if (code >= 0 && code < CoopLocalPromptFace::kPadArtCount) b.pad[static_cast<std::size_t>(sw)] = code;
            }
        }
    }

    void RefreshPads() {
        if (!pad_looked_) {
            pad_looked_ = true;
            pad_info_ = reinterpret_cast<hos_coop_pad_info_fn>(CoopHostSym::Find(HOS_COOP_PAD_INFO));
        }
        if (pad_info_ == nullptr) return;
        pad_name_.fill({});
        first_pad_.clear();
        for (int slot = 1; slot <= 8; ++slot) {
            std::uint32_t serial = 0;
            int npad = 0;
            char name[128] = {};
            const int r = pad_info_(slot, &serial, name, sizeof(name), &npad);
            if (r < 0) break;
            if (r == 0 || name[0] == '\0') continue;
            if (first_pad_.empty()) first_pad_ = name;
            if (npad >= 0 && npad < 4 && pad_name_[static_cast<std::size_t>(npad)].empty())
                pad_name_[static_cast<std::size_t>(npad)] = name;
        }
    }

    unsigned ticks_ = 0;
    bool ini_loaded_ = false;
    std::uintmax_t ini_size_ = 0;
    std::filesystem::file_time_type ini_mtime_{};
    std::array<CoopLocalPromptFace::Binds, 4> seat_binds_{};
    bool pad_looked_ = false;
    hos_coop_pad_info_fn pad_info_ = nullptr;
    bool bind_looked_ = false;
    PadBindingFn pad_binding_ = nullptr;
    std::array<std::string, 4> pad_name_{};
    std::string first_pad_;
    std::array<int, 4> last_face_{-1, -1, -1, -1};
    int log_count_ = 0;
};

inline State& The() {
    static State s;
    return s;
}

inline std::string Glyph(int seat, std::string_view key) { return The().Glyph(seat, key); }
inline std::string TranslateGuideGlyph(int seat, std::string_view utf8) { return The().TranslateGuideGlyph(seat, utf8); }

}  // namespace CoopLocalPromptLive
