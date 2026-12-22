// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: aiming in the aiming player's own half (stream rc2ui-aim; ChaoticSPARTAN1 2026-11-21: "check hook shot edge blur
// screen effect works in split screen too"; Coop/PARALLEL-RULES.md "Aim view + edge blur per half"). Credit:
// ChaoticSPARTAN1.
//
// What single player does (read from the game's files, 2026-11-21; nothing here was run):
//  - The aim camera is the game's PlayerCamera in one of its "Aiming" modes (romfs Pack/Actor/PlayerCamera.pack.zs,
//    Camera/PlayerCamera.game__camera__PlayerCameraAIParam.bgyml, Params: Hookshot, Bow, Bow_Child, Boomerang; with Z
//    held: HookshotLockOn, BowLockOn, BowLockOn_Child). It is NOT first person: an over-the-shoulder camera behind the
//    Link, angle of view 40 degrees (Normal: 50), 1.7 to 4.1 m back by its latitude, 0.2 m (hook) / 0.3 m (bow) /
//    0.13 m (child bow) / 0.28 m (boomerang) to the side, latitude -85 to 70 degrees by the right stick.
//  - Its reticle is the game's UIPointerScreen (layout Pointer_00: N_Arrow / N_Boomerang / N_Hookshot, pictures
//    BowPointer_00, BowPointerTen_00 and their shadows).
//  - Its edge blur is a post effect of the game's own world draw (agl DepthOfField "Vignetting*" parameters,
//    EnableVignettingBlur; romfs agl/DepthOfFieldParam), drawn into the frame the game renders.
// Why split showed nothing for player 2 (saa6 adult-hook-*-aim, adult-it-Hookshot-2-aim): the game has ONE
// PlayerCamera and it follows player 1. Player 2's Player aims (its 'LockOnTurn' command, the game's red sight line)
// but her half keeps the module's follow camera (coop_local_cam2.h), no pointer screen is made for her and the frame
// the game renders for her half is player 1's camera state (alternate frames: only eye and target are hers).
//
// What this file adds (each part has its own switch; nothing acts unless local split is on and a player aims):
//  1. Sense: who aims. An aim item (hookshot, longshot, bow, slingshot, boomerang) in hand (the Player's equipment,
//     drawn bit) AND an aiming command (LockOn*, Bow*, Sling*, *Aim*, Boomerang*, HookshotShoot) or the item button
//     held (player 2's own pad, ZR) or, for player 1, his game camera's angle narrowed to the aim's (the ratio hook).
//  2. Player 2's aim camera, from the game's own Aiming parameters (ParamsFor): behind her, turned with her Player
//     (her left stick turns her, the game's own aim turn), her right stick moves its latitude, eased in and out
//     (ChangeInterpolationFrame 10); her follow camera is held behind her meanwhile, so it returns cleanly.
//  3. The angle of view per player at each gameplay view build (the ratio hook, main+0x4c5334: proven after the
//     build's angle and its sin / cos / tan stores, before the dirty byte): player 2's builds get her own angle (40 while
//     she aims, eased) and, while player 1 aims, the angle of ordinary play (FovLatch) instead of his narrowed one.
//     Player 1's builds are never touched.
//  4. The edge blur, per view: the renderer blurs the edges of the aiming player's view picture only (hos_coop_local_
//     view_fx, Longshot's vk_view_slots view_aim_blur); the other view is untouched.
//  5. Player 2's reticle: the game's pointer pictures (HUD pack aim-*.png, from Pointer_00's textures) in the middle of
//     her part, at the HUD's own scale. Player 1's is the game's own pointer screen.
//
// Switches (read once; each "=0" restores today's behaviour for that part):
//   LICHII_COOP_LOCAL_AIM=0            everything here off (today)
//   LICHII_COOP_LOCAL_AIM_CAM=0        player 2 keeps her follow camera while aiming
//   LICHII_COOP_LOCAL_AIM_FOV=0        no build's angle is changed
//   LICHII_COOP_LOCAL_AIM_FOV_KEEP=0   player 2's builds take player 1's narrowed angle while he aims (as today)
//   LICHII_COOP_LOCAL_AIM_BLUR=0       no edge blur asked of the renderer; _BLUR_P1=0 / _BLUR_P2=0: not for that player
//   LICHII_COOP_LOCAL_AIM_RETICLE=0    no reticle drawn for player 2
//   LICHII_COOP_LOCAL_AIM_P1_FOV=0     player 1's narrowed game angle is not used to sense his aim
// Tuning [guesses until a round; ChaoticSPARTAN1's stills decide]:
//   _AIM_SIDE=-1 (the camera to her left), _AIM_INVERT=1 (right stick up lowers the latitude), _AIM_SCALE=<0.3..1.5>
//   (0.625: her follow camera's 2.5 m against the game's 4 m), _AIM_EASE_MS=<50..1000> (250), _AIM_LINGER_MS=<0..1000>
//   (150), _AIM_BLUR_STRENGTH=<0..100> % (100), _AIM_BLUR_START / _AIM_BLUR_END=<0..200> % of the half-diagonal (45 /
//   120), _AIM_BLUR_PX=<1..40> at a 1080-line view (10), _AIM_RETICLE_GAP=<16..200> layout units (56),
//   _AIM_RETICLE_SIZE=<25..400> % (100), _AIM_P1_FOV_DEG=<30..49> (45), _AIM_ANIMS=<commands, comma separated>.
//   LICHII_COOP_DEBUG_LOCAL_AIM=1: a line each time a player's aim starts or ends (item, command, how it was sensed).
//
// Standard C++ only (tests/lichii/local_aim_test.cpp). The game side is coop_local_aim_game.h.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CoopLocalAim {

using Vec3 = std::array<double, 3>;
inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kDeg = kPi / 180.0;
inline constexpr int kPlayers = 2;   // 0: player 1, 1: player 2

// --- What is aimed with ------------------------------------------------------------------------------------------

enum class Item : std::uint8_t { none, hookshot, longshot, bow, slingshot, boomerang };

inline bool Has(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }

// An actor or item name as the game has them (the inventory probe, the gear lines: Weapon_Range_Hookshot,
// Weapon_Range_Longshot, Weapon_Range_Bow, Weapon_Range_SlingShot, Weapon_Boomerang; the HUD's Item_Hookshot ...).
inline Item ItemOf(std::string_view name) {
    if (name.empty()) return Item::none;
    if (Has(name, "Longshot") || Has(name, "LongShot")) return Item::longshot;
    if (Has(name, "Hookshot") || Has(name, "HookShot")) return Item::hookshot;
    if (Has(name, "SlingShot") || Has(name, "Slingshot")) return Item::slingshot;
    if (Has(name, "Boomerang")) return Item::boomerang;
    if (Has(name, "Arrow") || Has(name, "Pouch")) return Item::none;   // (arrows, quivers: not the bow in hand)
    if (Has(name, "Range_Bow") || (name.size() >= 4 && name.substr(name.size() - 4) == "_Bow")) return Item::bow;
    return Item::none;
}
inline const char* ItemText(Item i) {
    switch (i) {
    case Item::hookshot: return "hookshot";
    case Item::longshot: return "longshot";
    case Item::bow: return "bow";
    case Item::slingshot: return "slingshot";
    case Item::boomerang: return "boomerang";
    default: return "nothing";
    }
}

// The Player's hand slots as the protocol's Equipment names them, each with whether it is drawn (in hand).
struct Hand {
    std::string name;
    bool drawn = false;
};
// The first aim item in hand, else none.
inline Item InHand(const std::vector<Hand>& hands) {
    for (const Hand& h : hands)
        if (h.drawn)
            if (const Item i = ItemOf(h.name); i != Item::none) return i;
    return Item::none;
}

// An AS command that is aiming or shooting with an aim item (seen in saa6: LockOnTurn / LockOnWait / LockOnMove while
// the hookshot aims, HookshotShoot, BowCharge / BowReLoad / BowShoot; the slingshot's and the boomerang's commands were
// never logged: Sling*, Boomerang* and *Aim* are guesses). `extra`: LICHII_COOP_LOCAL_AIM_ANIMS.
inline bool AimCommand(std::string_view anim, const std::vector<std::string>& extra = {}) {
    if (anim.empty()) return false;
    const auto starts = [&](std::string_view p) { return anim.substr(0, p.size()) == p; };
    if (starts("LockOn") || starts("Bow") || starts("Sling") || starts("Boomerang") || anim == "HookshotShoot" ||
        Has(anim, "Aim"))
        return true;
    for (const std::string& e : extra)
        if (!e.empty() && anim == e) return true;
    return false;
}

// --- Switches ------------------------------------------------------------------------------------------------------

struct Switches {
    bool on = true, cam = true, fov = true, fov_keep = true, blur = true, blur_p1 = true, blur_p2 = true, reticle = true;
    bool p1_by_fov = true, invert = false, stick_x = true, stick_x_all = false, debug = false;
    int side = -1;                // -1: camera to her left (matches P1's left-shoulder aim; clears hair & fairy)
    double scale = 1.0;           // (RC3.0.2) P1-parity over-the-shoulder scale (LICHII_COOP_LOCAL_AIM_SCALE=0.625 for RC3.0.1)
    double ease_s = 0.25;         // in and out (the game: ChangeInterpolationFrame 10 frames)
    double linger_s = 0.15;       // a gap this long in the sensing does not end an aim (a command changing over)
    double lat_rate_deg = 92.0;   // degrees a second at full right stick Y (her follow camera's 1.6 rad/s)
    double yaw_rate_deg = 112.0;  // degrees a second at full right stick X (matches P1 LngStickScale = 0.7)
    float blur_strength = 1.0f, blur_start = 0.45f, blur_end = 1.2f, blur_px = 10.0f;
    float reticle_gap = 56.0f, reticle_size = 1.0f;   // layout units (3840 x 2160) from the middle; picture scale
    double p1_fov_deg = 45.0;     // player 1's game angle under this (with an aim item in hand): he aims
    std::vector<std::string> anims;

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return static_cast<const char*>(std::getenv(n));
    }) {
        Switches s;
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        const auto is = [&](const char* n, const char* w) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, w) == 0;
        };
        const auto num = [&](const char* n, double lo, double hi, double& out) {
            const char* v = get(n);
            if (v == nullptr || *v == 0) return;
            char* end = nullptr;
            const double d = std::strtod(v, &end);
            if (end != v && std::isfinite(d) && d >= lo && d <= hi) out = d;
        };
        s.on = !off("LICHII_COOP_LOCAL_AIM");
        s.cam = !off("LICHII_COOP_LOCAL_AIM_CAM");
        s.fov = !off("LICHII_COOP_LOCAL_AIM_FOV");
        s.fov_keep = !off("LICHII_COOP_LOCAL_AIM_FOV_KEEP");
        s.blur = !off("LICHII_COOP_LOCAL_AIM_BLUR");
        s.blur_p1 = !off("LICHII_COOP_LOCAL_AIM_BLUR_P1");
        s.blur_p2 = !off("LICHII_COOP_LOCAL_AIM_BLUR_P2");
        s.reticle = !off("LICHII_COOP_LOCAL_AIM_RETICLE");
        s.p1_by_fov = !off("LICHII_COOP_LOCAL_AIM_P1_FOV");
        s.invert = is("LICHII_COOP_LOCAL_AIM_INVERT", "1");
        s.stick_x = !off("LICHII_COOP_LOCAL_AIM_STICK_X");
        s.stick_x_all = is("LICHII_COOP_LOCAL_AIM_STICK_X", "all");
        s.debug = is("LICHII_COOP_DEBUG_LOCAL_AIM", "1");
        if (is("LICHII_COOP_LOCAL_AIM_SIDE", "1") || is("LICHII_COOP_LOCAL_AIM_SIDE", "+1")) s.side = 1;
        else if (is("LICHII_COOP_LOCAL_AIM_SIDE", "-1")) s.side = -1;
        num("LICHII_COOP_LOCAL_AIM_SCALE", 0.3, 1.5, s.scale);
        double ms = s.ease_s * 1000.0;
        num("LICHII_COOP_LOCAL_AIM_EASE_MS", 50.0, 1000.0, ms);
        s.ease_s = ms / 1000.0;
        ms = s.linger_s * 1000.0;
        num("LICHII_COOP_LOCAL_AIM_LINGER_MS", 0.0, 1000.0, ms);
        s.linger_s = ms / 1000.0;
        double pc = s.blur_strength * 100.0;
        num("LICHII_COOP_LOCAL_AIM_BLUR_STRENGTH", 0.0, 100.0, pc);
        s.blur_strength = static_cast<float>(pc / 100.0);
        pc = s.blur_start * 100.0;
        num("LICHII_COOP_LOCAL_AIM_BLUR_START", 0.0, 200.0, pc);
        s.blur_start = static_cast<float>(pc / 100.0);
        pc = s.blur_end * 100.0;
        num("LICHII_COOP_LOCAL_AIM_BLUR_END", 0.0, 200.0, pc);
        s.blur_end = static_cast<float>(pc / 100.0);
        if (!(s.blur_end > s.blur_start + 0.01f)) s.blur_start = 0.45f, s.blur_end = 1.2f;   // (an empty ramp: the defaults)
        double px = s.blur_px;
        num("LICHII_COOP_LOCAL_AIM_BLUR_PX", 1.0, 40.0, px);
        s.blur_px = static_cast<float>(px);
        double gap = s.reticle_gap;
        num("LICHII_COOP_LOCAL_AIM_RETICLE_GAP", 16.0, 200.0, gap);
        s.reticle_gap = static_cast<float>(gap);
        pc = s.reticle_size * 100.0;
        num("LICHII_COOP_LOCAL_AIM_RETICLE_SIZE", 25.0, 400.0, pc);
        s.reticle_size = static_cast<float>(pc / 100.0);
        num("LICHII_COOP_LOCAL_AIM_P1_FOV_DEG", 30.0, 49.0, s.p1_fov_deg);
        if (const char* v = get("LICHII_COOP_LOCAL_AIM_ANIMS"); v != nullptr) {
            std::string_view all(v);
            while (!all.empty()) {
                const std::size_t comma = all.find(',');
                std::string_view one = all.substr(0, comma);
                while (!one.empty() && one.front() == ' ') one.remove_prefix(1);
                while (!one.empty() && one.back() == ' ') one.remove_suffix(1);
                if (!one.empty() && s.anims.size() < 16) s.anims.emplace_back(one);
                if (comma == std::string_view::npos) break;
                all.remove_prefix(comma + 1);
            }
        }
        return s;
    }
    bool BlurFor(int player) const { return on && blur && (player == 0 ? blur_p1 : player == 1 ? blur_p2 : false); }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// --- Sensing -------------------------------------------------------------------------------------------------------

// What was read of one player this calc frame.
struct Sense {
    Item item = Item::none;   // the aim item in hand (InHand)
    bool command = false;     // its AS command aims or shoots (AimCommand)
    bool trigger = false;     // its item button (ZR) held (player 2's own pad)
    bool narrow = false;      // its game camera's angle is the aim's (player 1, the ratio hook)
};
inline bool Aiming(const Sense& s) { return s.item != Item::none && (s.command || s.trigger || s.narrow); }
inline const char* HowText(const Sense& s) {
    return s.command ? "its command" : s.trigger ? "the item button" : s.narrow ? "its camera's angle" : "-";
}

inline double Smooth(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// One player's aim over time: on at once, off after `linger_s` of not aiming; `mix` eases 0..1 over `ease_s`.
class Detector {
public:
    struct Out {
        bool aiming = false;
        double mix = 0.0;        // 0: not at all, 1: wholly the aim's (eased: Smooth(mix) for looks)
        Item item = Item::none;  // what it aims (kept while it eases out)
        bool started = false, ended = false;
    };
    Out Step(bool aiming_now, Item item, double dt, const Switches& s) {
        dt = std::clamp(std::isfinite(dt) ? dt : 0.0, 0.0, 0.1);
        Out o;
        if (aiming_now) {
            off_for_ = 0.0;
            if (!on_) on_ = true, o.started = true;
            item_ = item;
        } else if (on_) {
            off_for_ += dt;
            if (off_for_ >= s.linger_s) on_ = false, o.ended = true;
        }
        const double want = on_ ? 1.0 : 0.0;
        const double step = s.ease_s > 0.0 ? dt / s.ease_s : 1.0;
        mix_ = std::clamp(mix_ + std::clamp(want - mix_, -step, step), 0.0, 1.0);
        if (!on_ && mix_ <= 0.0) item_ = Item::none;
        o.aiming = on_, o.mix = mix_, o.item = item_;
        return o;
    }
    void Reset() { on_ = false, mix_ = 0.0, off_for_ = 0.0, item_ = Item::none; }
    bool On() const { return on_; }
    double Mix() const { return mix_; }

private:
    bool on_ = false;
    double mix_ = 0.0, off_for_ = 0.0;
    Item item_ = Item::none;
};

// --- Player 2's aim camera -----------------------------------------------------------------------------------------

// The game's Aiming camera (PlayerCameraAIParam Params, values as resolved there; lat in degrees, camera elevation:
// positive above the Link looking down; radius between RadiusMin at RadiusMinLat and RadiusMax at RadiusMaxLat with the
// LatRatioPowExponent curve [the curve's form is a guess]; side: SideOffset).
struct CamParams {
    double fovy_deg = 40.0;
    double radius_min = 1.7, radius_max = 4.1, radius_min_lat = -70.0, radius_max_lat = 0.0, lat_pow = 2.5;
    double side = 0.2;    // native SideOffset = 0.2 over left shoulder (side = -1) clears hair & fairy
    double lat_min = -85.0, lat_max = 70.0;
    double setup_lat = 2.0;   // SetupLatForAuto + SetupLatOffsetForAuto: where an aim starts
};
inline CamParams ParamsFor(Item item, bool adult) {
    CamParams p;   // Hookshot: Bow's with SideOffset 0.2, IsControllShieldAimDir (the longshot uses it too [guess])
    switch (item) {
    case Item::bow:
        if (!adult) return ParamsFor(Item::slingshot, false);
        p.side = 0.3;
        break;
    case Item::slingshot:   // Bow_Child (the child's bow camera: the slingshot; 0.20 clears child hair in 8:9 split)
        p.radius_min = 1.33, p.radius_max = 3.6, p.side = 0.20, p.setup_lat = 5.0 - 8.0;
        break;
    case Item::boomerang:   // Boomerang
        p.radius_min = 1.27, p.radius_max = 3.6, p.lat_pow = 4.0, p.side = 0.28, p.setup_lat = 5.0 - 8.0;
        break;
    default: break;
    }
    return p;
}
inline double RadiusAt(const CamParams& p, double lat_deg) {
    const double span = p.radius_max_lat - p.radius_min_lat;
    const double t = span != 0.0 ? std::clamp((lat_deg - p.radius_min_lat) / span, 0.0, 1.0) : 1.0;
    return p.radius_min + (p.radius_max - p.radius_min) * std::pow(t, p.lat_pow);
}
// The camera yaw (coop_local_split.h: yaw 0 looks down -z, the eye at +z behind) that looks the way `forward` points
// (an actor's own z axis, CoopLocalFairyFlight::Forward). None for a forward with no level part.
inline std::optional<double> YawOfForward(const Vec3& f) {
    if (!std::isfinite(f[0] + f[1] + f[2]) || std::hypot(f[0], f[2]) < 1e-3) return std::nullopt;
    return std::atan2(-f[0], -f[2]);
}

struct Look {
    Vec3 eye{}, target{};
};
// The aim camera's look: pivot at shoulder height over her feet (1.60 m adult, 1.35 m child), looking the camera yaw's
// way at -lat, from `radius` behind and `side` to the right (screen right) of the pivot. When looking steeply up,
// clamps radius so the eye stays at least 0.35 m above her feet (never clips underground at lat = -85 deg).
inline Look AimLook(const Vec3& feet, bool adult, double yaw, double lat_deg, const CamParams& p, double scale, int side) {
    const double h = adult ? 1.60 : 1.35;
    const double pitch = -lat_deg * kDeg;   // (the look's pitch: up positive)
    const Vec3 dir{-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
    const Vec3 right{std::cos(yaw), 0.0, -std::sin(yaw)};
    double r = RadiusAt(p, lat_deg) * scale;
    const double s = p.side * scale * (side < 0 ? -1.0 : 1.0);
    const Vec3 pivot{feet[0] + right[0] * s, feet[1] + h, feet[2] + right[2] * s};
    // Ground-clearance clamp on steep look-up: pivot.y - dir.y * r >= feet.y + 0.35
    if (dir[1] > 1e-3) {
        const double max_r = std::max(0.45, (h - 0.35) / dir[1]);
        r = std::min(r, max_r);
    }
    Look l;
    for (int i = 0; i < 3; i++) {
        l.eye[static_cast<std::size_t>(i)] = pivot[static_cast<std::size_t>(i)] - dir[static_cast<std::size_t>(i)] * r;
        l.target[static_cast<std::size_t>(i)] = pivot[static_cast<std::size_t>(i)] + dir[static_cast<std::size_t>(i)] * 2.0;
    }
    return l;
}
inline Look Blend(const Look& a, const Look& b, double t) {
    t = Smooth(t);
    Look l;
    for (std::size_t i = 0; i < 3; i++) {
        l.eye[i] = a.eye[i] + (b.eye[i] - a.eye[i]) * t;
        l.target[i] = a.target[i] + (b.target[i] - a.target[i]) * t;
    }
    return l;
}

inline double WrapYaw(double a) {
    while (a > kPi) a -= 2.0 * kPi;
    while (a < -kPi) a += 2.0 * kPi;
    return a;
}

// Player 2's aim camera over time (the calc thread): her latitude and right-stick yaw offset, set at each aim's start
// and moved smoothly by her right stick.
class AimCam {
public:
    struct In {
        std::optional<Vec3> feet;
        std::optional<Vec3> forward;   // her Player's own z axis (actor +0x328 rows: [2], [5], [8])
        bool adult = false;
        float stick_x = 0.0f;          // her right stick X, -1..1
        float stick_y = 0.0f;          // her right stick Y, -1..1 (UP = +1)
        double dt = 1.0 / 30.0;
        double speed_scale = 1.0;      // Longshot camera_speed / 100.0
    };
    // `d`: this frame's Detector out. Returns the aim look (none: no aim now, or nothing to place it with) and, while she
    // aims, the yaw her follow camera is held at (`hold`).
    std::optional<Look> Step(const Detector::Out& d, const In& in, const Switches& s, std::optional<double>* hold = nullptr) {
        if (hold != nullptr) hold->reset();
        if (d.started || d.item != item_) {
            if (d.item != Item::none) params_ = ParamsFor(d.item, in.adult), lat_ = params_.setup_lat;
            yaw_offset_ = 0.0;
            item_ = d.item;
        }
        if (d.mix <= 0.0 || d.item == Item::none || !in.feet) {
            if (d.mix <= 0.0) yaw_.reset(), yaw_offset_ = 0.0;
            return std::nullopt;
        }
        // Latch base yaw on aim start (or ease-out when !d.aiming) so LockOnTurn can never create a feedback loop
        // dragging P2's AimCam toward P1's Camera Slot 0; right-stick X pans freely full 360 deg.
        if (in.forward && (!yaw_ || d.started || !d.aiming))
            if (const auto y = YawOfForward(*in.forward)) yaw_ = *y;
        if (!yaw_) return std::nullopt;
        if (d.aiming) {
            const double dt = std::clamp(std::isfinite(in.dt) ? in.dt : 0.0, 0.0, 0.1);
            const double spd = std::clamp(std::isfinite(in.speed_scale) ? in.speed_scale : 1.0, 0.1, 4.0);
            constexpr double kDead = 0.08;
            double sx = 0.0, sy = 0.0;
            const double mag = std::hypot(static_cast<double>(in.stick_x), static_cast<double>(in.stick_y));
            if (std::isfinite(mag) && mag > kDead) {
                const double norm = std::min(1.0, (mag - kDead) / (1.0 - kDead));
                const double curved = std::pow(norm, 1.35);
                sx = (static_cast<double>(in.stick_x) / mag) * curved;
                sy = (static_cast<double>(in.stick_y) / mag) * curved;
            }
            // Stick UP (+y) decreases lat_ so pitch (-lat_deg) increases -> camera looks UP (matches P1).
            const double y_sign = s.invert ? 1.0 : -1.0;
            lat_ = std::clamp(lat_ + y_sign * sy * s.lat_rate_deg * spd * dt, params_.lat_min, params_.lat_max);
            // Right-stick X yaw: full 360-degree aiming on all ranged items (Hookshot/Longshot/Bow/Slingshot/Boomerang).
            const bool allow_x = s.stick_x &&
                                 (s.stick_x_all || d.item == Item::hookshot || d.item == Item::longshot ||
                                  d.item == Item::bow || d.item == Item::slingshot || d.item == Item::boomerang);
            if (allow_x && std::fabs(sx) > 0.0) {
                yaw_offset_ = WrapYaw(yaw_offset_ - sx * s.yaw_rate_deg * kDeg * spd * dt);
            }
            if (hold != nullptr) *hold = WrapYaw(*yaw_ + yaw_offset_);
        }
        return AimLook(*in.feet, in.adult, WrapYaw(*yaw_ + yaw_offset_), lat_, params_, s.scale, s.side);
    }
    double Lat() const { return lat_; }
    double YawOffset() const { return yaw_offset_; }
    const CamParams& Params() const { return params_; }

private:
    CamParams params_{};
    Item item_ = Item::none;
    double lat_ = 2.0;
    double yaw_offset_ = 0.0;
    std::optional<double> yaw_;
};

// --- The angle of view per build (the view thread) -----------------------------------------------------------------

// Player 1's builds are never changed; they latch his angle of ordinary play (not aiming). Player 2's builds: unchanged
// unless someone aims; then the latched angle (else the build's own), eased toward her aim angle by her mix.
class FovLatch {
public:
    // `live`: the angle this build stored (radians). Returns the angle to write instead, or none.
    std::optional<float> Build(int player, float live, double p1_mix, double p2_mix, double p2_aim_rad, const Switches& s) {
        if (!s.on || !s.fov || !(live > 0.0f) || !std::isfinite(live)) return std::nullopt;
        if (player == 0) {
            if (p1_mix <= 0.0) latched_ = live, have_ = true;
            return std::nullopt;
        }
        if (player != 1) return std::nullopt;
        const bool p1_aims = p1_mix > 0.0 && s.fov_keep, p2_aims = p2_mix > 0.0 && s.cam && p2_aim_rad > 0.0;
        if (!p1_aims && !p2_aims) return std::nullopt;
        const double base = p1_aims && have_ ? latched_ : live;
        const double a = p2_aims ? base + (p2_aim_rad - base) * Smooth(p2_mix) : base;
        const float out = static_cast<float>(a);
        if (!(out > 0.0f) || std::fabs(out - live) < 1e-5f) return std::nullopt;
        return out;
    }
    void SceneChanged() { have_ = false; }
    bool Have() const { return have_; }
    float Latched() const { return latched_; }

private:
    float latched_ = 0.0f;
    bool have_ = false;
};
// sin, cos, tan of half the angle (the projection's +0xa4 / +0xa8 / +0xac, as the game's build stores them).
inline std::array<float, 3> TrigOf(float angle) {
    const float half = angle * 0.5f;
    return {std::sin(half), std::cos(half), std::tan(half)};
}

// --- The edge blur asked of the renderer -----------------------------------------------------------------------------

// hos_coop_local_view_fx's four floats: strength 0..1 (eased), where the blur starts and is full (fractions of the way
// from the view's middle to its edge, an ellipse of the view's own shape: agl's vignetting shape 0), and its radius in
// pixels at a 1080-line view (the renderer scales it by the view's height).
struct Fx {
    float strength = 0.0f, start = 0.45f, end = 1.2f, radius_px = 10.0f;
};
inline std::optional<Fx> FxFor(int player, double mix, const Switches& s) {
    if (!s.BlurFor(player) || !(mix > 0.0)) return std::nullopt;
    Fx f;
    f.strength = static_cast<float>(Smooth(mix)) * s.blur_strength;
    f.start = s.blur_start, f.end = s.blur_end, f.radius_px = s.blur_px;
    if (!(f.strength > 0.0f)) return std::nullopt;
    return f;
}

// --- Player 2's reticle ----------------------------------------------------------------------------------------------

// The HUD pack's pointer pictures (tools/puppet_pack/aim_art.py, from Pointer_00's textures): a bar upright and lying,
// the dot, each with its shadow.
enum class Pic : std::uint8_t { line_v, line_h, dot, line_v_sh, line_h_sh, dot_sh, count };
inline const char* PicFile(Pic p) {
    switch (p) {
    case Pic::line_v: return "aim-line-v.png";
    case Pic::line_h: return "aim-line-h.png";
    case Pic::dot: return "aim-dot.png";
    case Pic::line_v_sh: return "aim-line-v-sh.png";
    case Pic::line_h_sh: return "aim-line-h-sh.png";
    case Pic::dot_sh: return "aim-dot-sh.png";
    default: return "";
    }
}
struct Piece {
    Pic pic = Pic::dot;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::uint32_t tint = 0xFFFFFFFFu;   // IM_COL32: alpha in the high byte
};
// The game's pointer for `item` centred on (cx, cy): hookshot, longshot, boomerang: four bars (up, left, down, right);
// bow, slingshot: three bars (up, left, right) and the dot (N_Arrow*). Layout units times `scale` (the HUD's own: its
// box width / 3840); shadows first. `alpha` 0..1.
inline std::vector<Piece> Reticle(Item item, float cx, float cy, float scale, float alpha, const Switches& s,
                                  bool hit_valid = false) {
    std::vector<Piece> out;
    if (item == Item::none || !(scale > 0.0f) || !(alpha > 0.0f)) return out;
    const bool hook_hit = hit_valid && (item == Item::hookshot || item == Item::longshot);
    const float k = scale * s.reticle_size;
    const float g = s.reticle_gap * scale * (hook_hit ? 0.82f : 1.0f);
    const std::uint32_t a_byte = static_cast<std::uint32_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f) << 24;
    // IM_COL32 is ABGR: bright red (R=255, G=56, B=56) when Hookshot/Longshot hovers a valid stickable wooden target.
    const std::uint32_t tint = a_byte | (hook_hit ? 0x003838FFu : 0x00FFFFFFu);
    const std::uint32_t sh_tint = a_byte | 0x00FFFFFFu;
    const auto put = [&](Pic pic, Pic sh, float x, float y, float w, float h) {
        const float hw = w * k * 0.5f, hh = h * k * 0.5f;
        out.push_back({sh, x - hw, y - hh, x + hw, y + hh, sh_tint});
        out.push_back({pic, x - hw, y - hh, x + hw, y + hh, tint});
    };
    const bool arrow = item == Item::bow || item == Item::slingshot;
    put(Pic::line_v, Pic::line_v_sh, cx, cy - g, 32.0f, 64.0f);                       // up
    put(Pic::line_h, Pic::line_h_sh, cx - g, cy, 64.0f, 32.0f);                       // left
    if (!arrow) put(Pic::line_v, Pic::line_v_sh, cx, cy + g, 32.0f, 64.0f);           // down
    put(Pic::line_h, Pic::line_h_sh, cx + g, cy, 64.0f, 32.0f);                       // right
    if (arrow) put(Pic::dot, Pic::dot_sh, cx, cy, 32.0f, 32.0f);                       // the point
    return out;
}

// --- The board (calc thread writes; the view, draw and renderer threads read) ---------------------------------------

struct PlayerNow {
    double mix = 0.0;
    bool aiming = false;
    bool hit_valid = false;     // true when Hookshot/Longshot HookshotComponent+0x6b4 == 3 (valid stickable target)
    Item item = Item::none;
    double aim_fov_rad = 0.0;   // player 2: the angle her aim camera wants (40 degrees), 0: none
};
class Board {
public:
    void Set(int player, const PlayerNow& n) {
        if (player < 0 || player >= kPlayers) return;
        std::lock_guard lk(mu_);
        now_[static_cast<std::size_t>(player)] = n;
    }
    PlayerNow Get(int player) const {
        if (player < 0 || player >= kPlayers) return {};
        std::lock_guard lk(mu_);
        return now_[static_cast<std::size_t>(player)];
    }
    void Clear() {
        std::lock_guard lk(mu_);
        now_ = {};
    }
    // Player 1's narrowed game angle, from the ratio hook (the view thread), for the calc thread's Sense::narrow.
    void NoteP1Angle(float angle_rad) {
        std::lock_guard lk(mu_);
        p1_angle_ = angle_rad;
    }
    float P1Angle() const {
        std::lock_guard lk(mu_);
        return p1_angle_;
    }

private:
    mutable std::mutex mu_;
    std::array<PlayerNow, kPlayers> now_{};
    float p1_angle_ = 0.0f;
};
inline Board& TheBoard() {
    static Board b;
    return b;
}

}  // namespace CoopLocalAim
