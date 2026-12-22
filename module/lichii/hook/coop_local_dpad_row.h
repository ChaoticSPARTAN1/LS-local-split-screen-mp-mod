// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's d-pad shortcut row under her hearts, as the game's own is under player 1's (stream
// rc2ui-hud2, 2026-11-21). Credit: ChaoticSPARTAN1.
//
// What the game does (ChaoticSPARTAN1's photo of the real Switch 2 HUD, single player): directly under the hearts a row of the
// d-pad's shortcuts: the Ocarina (d-pad left), the d-pad itself, Navi (d-pad right). In the game's layout it is the
// PaGuideCross_00 part of PlayerStatus_00 (N_Ocarina_00, N_Navi_00, N_Up_00 / N_Down_00 for the head and boot
// shortcuts), each icon with its own state the game's code sets (IsOcarinaVisible, IsNaviIconVisible, IsHeadVisible,
// IsBootVisible; read from the layout 2026-11-21).
// Why it was missing in split:
//  - player 2's half: her HUD is the module's own (coop_local_hud.h) and it had no d-pad row at all. Added here.
//  - player 1's half: his HUD is the game's own PlayerStatus_00, fitted whole (hearts and the row are one screen,
//    one canvas); the module never hides any of its parts. The rounds' saves hold no Ocarina (Coop/test-saves/README:
//    "Kokiri Sword/Ocarina NOT unlocked"; round sak9: "HeldList names no Item_Ocarina_*"), so the game itself showed no
//    row [inference: proven only by a still with a save that has the Ocarina, BUILD-READY.md].
//
// Her row (LICHII_COOP_LOCAL_P2_DPAD; unset: "auto"):
//  - auto: shown while the shared Ocarina is had (PlayerStatus.EquipOcarina names one: her d-pad left opens it,
//    coop_local_ocarina_p2.h), as the game's row came only with it in our rounds; "always": shown with or without it;
//    "0": none, as before. Never while her B button is hidden (an event, the Ocarina played: the game hides its HUD).
//  - the Ocarina's own icon (the HUD pack's icons/Item_Ocarina_Fairy.png or _Time.png), the d-pad (four dots, as the
//    game's d-pad mark), and her fairy (the game's HUDNaviIcon pictures, fairy-body.png and fairy-flare.png, tinted
//    with her fairy's colour) while Saria's fairy is on (LICHII_COOP_LOCAL_FAIRY). Head and boot shortcuts: rc2hud-2
//    (coop_local_dpad_ud.h: the up and down slots over / under the d-pad mark, and State::mp_push).
//  - placed at the photo's place, measured against its hearts (which match coop_local_hud.h's grid): the row's middle
//    kRowY under the HUD's top, moved down by the magic bar and by a second row of hearts [guess: not in the photo].
//  - (review B2) not drawn while her quick swap carousel is up (coop_local_hud2_gate.h); (review S1) its pictures are
//    optional ones of the picture budget: without room the row shows without them.
//
// Standard C++ only, so the tests build it (tests/lichii/local_hud2_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_local_hud.h"

namespace CoopLocalDpadRow {

using CoopLocalHud::Box;

// ---- Switches ------------------------------------------------------------------------------------------------------
enum class Mode : std::uint8_t { off, automatic, always };
inline Mode ModeFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_P2_DPAD")) {
    if (value != nullptr && std::strcmp(value, "0") == 0) return Mode::off;
    if (value != nullptr && std::strcmp(value, "always") == 0) return Mode::always;
    return Mode::automatic;
}
// Saria's fairy (CoopLocalFairy::Switches: on for any value but unset, "" and "0").
inline bool FairyFrom(const char* value = std::getenv("LICHII_COOP_LOCAL_FAIRY")) {
    return value != nullptr && value[0] != '\0' && std::strcmp(value, "0") != 0;
}
// Her fairy's colour as the icon's tint (IM_COL32 order: 0xAABBGGRR): white blended toward the colour by its strength,
// as coop_local_fairy_sense.h's Colour reads LICHII_COOP_LOCAL_FAIRY_COLOUR ("kokiri" or unset: 0xA41E1D; "0" / "off":
// none, white) and LICHII_COOP_LOCAL_FAIRY_COLOUR_STRENGTH (0.05 to 1, else 0.6).
inline constexpr std::uint32_t kKokiriRgb = 0xA41E1Du;
inline constexpr float kStrength = 0.6f;
inline std::uint32_t FairyTint(const char* colour = std::getenv("LICHII_COOP_LOCAL_FAIRY_COLOUR"),
                               const char* strength = std::getenv("LICHII_COOP_LOCAL_FAIRY_COLOUR_STRENGTH")) {
    const std::string_view text = colour != nullptr ? colour : "";
    if (text == "0" || text == "off") return 0xFFFFFFFFu;
    std::uint32_t rgb = kKokiriRgb;
    if (!text.empty() && text != "kokiri") {
        std::string_view hex = text;
        if (hex[0] == '#') hex.remove_prefix(1);
        std::uint32_t v = 0;
        bool ok = hex.size() == 6;
        for (const char ch : hex) {
            const int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
            if (d < 0) ok = false;
            v = (v << 4) | static_cast<std::uint32_t>(d < 0 ? 0 : d);
        }
        if (ok) rgb = v;
    }
    float s = kStrength;
    if (strength != nullptr && strength[0] != '\0') {
        const double d = std::atof(strength);
        if (d >= 0.05 && d <= 1.0) s = static_cast<float>(d);
    }
    const auto mix = [s](std::uint32_t c) { return static_cast<std::uint32_t>(255.0f * (1.0f - s) + static_cast<float>(c) * s + 0.5f); };
    const std::uint32_t r = mix((rgb >> 16) & 0xFFu), g = mix((rgb >> 8) & 0xFFu), b = mix(rgb & 0xFFu);
    return 0xFF000000u | (b << 16) | (g << 8) | r;
}

// ---- What it shows -------------------------------------------------------------------------------------------------
inline constexpr std::uint32_t kEquipOcarina = 0xb72cd3fc;   // PlayerStatus.EquipOcarina, String64 (docs/items.md)
// The Ocarina's icon (the HUD pack's icons/<name>.png, the game's UI/Tex/Icon art) for EquipOcarina's actor name; "" for
// none or a name the pack has no icon for.
inline std::string OcarinaIcon(std::string_view equip) {
    if (equip == "Item_Ocarina_Fairy" || equip == "Item_Ocarina_Time") return std::string(equip);
    return {};
}

struct State {
    std::string ocarina;                              // OcarinaIcon of the shared EquipOcarina ("" none)
    bool fairy = false;                               // Saria's fairy is on
    CoopLocalHud::BLook b = CoopLocalHud::BLook::shown;   // her B button (hidden: the game's whole HUD is away)
    int max_life = -1, mp_max = -1;                   // her hearts and magic bar (the row goes under them)
    // (rc2hud-2) how far the magic bar pushes the row down: this first guess (15), or with the d-pad's up slot
    // showing 10 more (coop_local_dpad_ud.h MpRowPush, the draws set it)
    float mp_push = CoopLocalHud::kMpGap + CoopLocalHud::kMpH;
};
inline bool Shown(Mode m, const State& s) {
    if (m == Mode::off || s.b == CoopLocalHud::BLook::hidden) return false;
    return m == Mode::always || !s.ocarina.empty();
}

// ---- Where it goes (the HUD grid, 1280 x 720, coop_local_hud.h) ---------------------------------------------------
// Measured on ChaoticSPARTAN1's photo: the hearts there sit at x 69, y 48, 25 apart in this grid (coop_local_hud.h: 68, 51, 26),
// the Ocarina at 43, 144 (46 across), the d-pad at 83 (22), the fairy at 119 (38).
inline constexpr float kRowY = 144.0f;
inline constexpr float kOcarinaX = 43.0f, kOcarinaPx = 46.0f;
inline constexpr float kCrossX = 83.0f, kCrossPx = 24.0f;
inline constexpr float kFairyX = 119.0f, kFairyPx = 40.0f, kFlareScale = 1.3f;
inline constexpr std::uint32_t kDotFill = 0xFFFFFFFFu;   // the d-pad mark: four white dots with a dark rim
inline constexpr std::uint32_t kDotRim = 0xB4000000u;
inline constexpr std::uint32_t kFlareAlpha = 0xC8u;

struct Pic {
    std::string file;   // the HUD pack's file
    Box at;
    std::uint32_t tint = 0xFFFFFFFFu;
};
struct Dot {
    float x = 0, y = 0, r = 0;
    std::uint32_t rgba = 0;
};
struct Row {
    std::vector<Pic> pics;
    std::vector<Dot> dots;   // drawn in order (rims first)
    float y = 0;             // the row's middle (window pixels)
};

// The row's middle in the grid: under one row of hearts as measured; one more heart row and the magic bar push it down.
inline float RowY(const State& s) {
    using namespace CoopLocalHud;
    float y = kRowY;
    if (s.max_life > 0) {
        const int hearts = std::clamp((s.max_life + 3) / 4, 0, kMostHearts);
        // (rc2hud-0) the game's row step (coop_local_hearts_fx.h RowStep: 20, or 26 with LICHII_COOP_LOCAL_P2HEARTS_ROW=0)
        y += std::max(0, (hearts + kHeartsPerRow - 1) / kHeartsPerRow - 1) * CoopLocalHeartsFx::RowStep();
    }
    if (s.mp_max > 0) y += s.mp_push;
    return y;
}

inline Row Place(const Box& hud, const State& s, std::uint32_t fairy_tint = 0xFFFFFFFFu) {
    Row row;
    if (!(hud.w > 0) || !(hud.h > 0)) return row;
    const float u = hud.h / CoopLocalHud::kGridH;
    const float gy = RowY(s);
    const auto square = [&](float gx, float size) {
        return Box{hud.x + (gx - size * 0.5f) * u, hud.y + (gy - size * 0.5f) * u, size * u, size * u};
    };
    row.y = hud.y + gy * u;
    if (!s.ocarina.empty()) row.pics.push_back({"icons/" + s.ocarina + ".png", square(kOcarinaX, kOcarinaPx), 0xFFFFFFFFu});
    // The d-pad: a dot up, down, left and right of its middle.
    const float cx = hud.x + kCrossX * u, cy = row.y, off = kCrossPx * 0.32f * u;
    static constexpr std::array<std::array<float, 2>, 4> kDirs{{{0, -1}, {0, 1}, {-1, 0}, {1, 0}}};
    for (const auto& d : kDirs) row.dots.push_back({cx + d[0] * off, cy + d[1] * off, kCrossPx * 0.2f * u, kDotRim});
    for (const auto& d : kDirs) row.dots.push_back({cx + d[0] * off, cy + d[1] * off, kCrossPx * 0.14f * u, kDotFill});
    if (s.fairy) {
        row.pics.push_back({"fairy-flare.png", square(kFairyX, kFairyPx * kFlareScale), (fairy_tint & 0x00FFFFFFu) | (kFlareAlpha << 24)});
        row.pics.push_back({"fairy-body.png", square(kFairyX, kFairyPx), fairy_tint});
    }
    return row;
}

// ---- The shared Ocarina, from the calc thread to the draw thread --------------------------------------------------
class Board {
public:
    static constexpr std::int64_t kStaleMs = 1000;
    using Clock = std::chrono::steady_clock;
    void Set(const std::string& ocarina, Clock::time_point now = Clock::now()) {
        std::lock_guard lock(m_);
        ocarina_ = ocarina, at_ = now, has_ = true;
    }
    std::optional<std::string> Get(Clock::time_point now = Clock::now()) const {
        std::lock_guard lock(m_);
        if (!has_ || now - at_ > std::chrono::milliseconds(kStaleMs)) return std::nullopt;
        return ocarina_;
    }

private:
    mutable std::mutex m_;
    std::string ocarina_;
    Clock::time_point at_{};
    bool has_ = false;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}

}  // namespace CoopLocalDpadRow
