// SPDX-License-Identifier: GPL-3.0-or-later
// Local split (module-only): Genuine physical controller haptics/rumble for Player 2+ (SDL2/SDL3 direct rumble).
// OoT 1.1.1 only drives Npad 0 vibration, and host/pad_sdl.c silences taken co-op pads once on take
// (when rumble_lo || rumble_hi is non-zero, then skips them forever). Borrowing the already-open SDL_GameController*
// via dlopen(libSDL*, RTLD_NOLOAD) + SDL_GameControllerFromInstanceID lets hookshot_coop.so deliver crisp, zero-fight
// tactile rumble to P2's controller on Bow, Slingshot, Hookshot, Boomerang, Bombs, Deku Nuts, Sword/Shield, Damage,
// Stone of Agony, and Horse Gallop. Credit: ChaoticSPARTAN1.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>

#ifdef __linux__
#include <dlfcn.h>
#include <link.h>
#endif

namespace CoopLocalHaptics {

enum class Event : std::uint8_t {
    none = 0,
    bow_draw,
    bow_release,
    sling_draw,
    sling_release,
    hook_stick,
    hook_fire,
    hook_chain,
    hook_latch,
    boom_throw,
    boom_hit,
    bomb_blast,
    nut_flash,
    sword_hit,
    shield_guard,
    damage,
    agony_pulse,
    horse_gallop,
};

inline const char* EventName(Event e) {
    switch (e) {
    case Event::bow_draw: return "bow_draw";
    case Event::bow_release: return "bow_release";
    case Event::sling_draw: return "sling_draw";
    case Event::sling_release: return "sling_release";
    case Event::hook_stick: return "hook_stick";
    case Event::hook_fire: return "hook_fire";
    case Event::hook_chain: return "hook_chain";
    case Event::hook_latch: return "hook_latch";
    case Event::boom_throw: return "boom_throw";
    case Event::boom_hit: return "boom_hit";
    case Event::bomb_blast: return "bomb_blast";
    case Event::nut_flash: return "nut_flash";
    case Event::sword_hit: return "sword_hit";
    case Event::shield_guard: return "shield_guard";
    case Event::damage: return "damage";
    case Event::agony_pulse: return "agony_pulse";
    case Event::horse_gallop: return "horse_gallop";
    default: return "none";
    }
}

struct Pulse {
    std::uint16_t low = 0;       // low-frequency motor (0..65535)
    std::uint16_t high = 0;      // high-frequency motor (0..65535)
    std::uint32_t ms = 0;        // duration ms
    std::uint8_t priority = 0;   // higher overrides lower while active
};

inline Pulse ProfileFor(Event e, float scale = 1.0f) {
    const float s = std::clamp(std::isfinite(scale) ? scale : 1.0f, 0.0f, 1.0f);
    const auto sc = [&](std::uint32_t v) -> std::uint16_t {
        return static_cast<std::uint16_t>(std::clamp(static_cast<int>(v * s + 0.5f), 0, 65535));
    };
    switch (e) {
    case Event::bow_draw:      return {sc(0x2400), sc(0x4800),  75, 2};
    case Event::bow_release:   return {sc(0x6000), sc(0x9000), 110, 6};
    case Event::sling_draw:    return {sc(0x1E00), sc(0x3E00),  70, 2};
    case Event::sling_release: return {sc(0x5000), sc(0x8000),  95, 6};
    case Event::hook_stick:    return {sc(0x1800), sc(0x4400),  55, 3};
    case Event::hook_fire:     return {sc(0x7000), sc(0x8400), 120, 7};
    case Event::hook_chain:    return {sc(0x2200), sc(0x4600),  85, 3};
    case Event::hook_latch:    return {sc(0x8800), sc(0xA400), 120, 8};
    case Event::boom_throw:    return {sc(0x3000), sc(0x5500),  85, 4};
    case Event::boom_hit:      return {sc(0x4800), sc(0x7000),  90, 5};
    case Event::bomb_blast:    return {sc(0xE000), sc(0xB000), 260, 10};
    case Event::nut_flash:     return {sc(0x5200), sc(0x9400), 120, 7};
    case Event::sword_hit:     return {sc(0x6800), sc(0x7800), 100, 6};
    case Event::shield_guard:  return {sc(0x8600), sc(0xA000), 130, 8};
    case Event::damage:        return {sc(0xC800), sc(0x9800), 220, 9};
    case Event::agony_pulse:   return {sc(0x4000), sc(0x6000), 140, 4};
    case Event::horse_gallop:  return {sc(0x3400), sc(0x1E00),  65, 2};
    default: return {};
    }
}

// Classifies an OoT SLink2 asset key emitted on a P2-owned user into a P2 haptic Event.
inline Event ClassifySoundKey(std::string_view key) {
    if (key.empty()) return Event::none;
    const auto has = [&](std::string_view needle) { return key.find(needle) != std::string_view::npos; };
    if (has("Chemical_Explosion") || has("Explosion")) return Event::bomb_blast;
    if (has("Chemical_Light") || has("DekuNut_Explosion")) return Event::nut_flash;
    if (has("Release1") || has("Shoot_Normal") || has("Shoot_Fire") || has("Shoot_Ice") || has("Shoot_Light")) {
        return Event::bow_release;
    }
    if (key == "Shoot" || has("SlingShot_Bullet") || has("Hit_SlingShot")) return Event::sling_release;
    if (has("MagicArrow_Charge") || has("Draw_0")) return Event::bow_draw;
    if (has("Charge_0")) return Event::sling_draw;
    if (has("ShotStart")) return Event::hook_fire;
    if (has("HookReflect") || has("Hit_HookShot")) return Event::hook_latch;
    if (has("LaunchChainLoop") || has("ReturnChainLoop")) return Event::hook_chain;
    if (has("Flying_00") || has("Flying_Water")) return Event::boom_throw;
    if (has("Hit_Boomerang") || has("BoomerangCatch")) return Event::boom_hit;
    if (has("Guard") || has("Shield")) return Event::shield_guard;
    if (has("Hit_Bow_Arrow") || has("DamageHit_") || has("Sword") || has("Hammer")) return Event::sword_hit;
    if (has("Horse_") || has("Hoof")) return Event::horse_gallop;
    return Event::none;
}

struct Switches {
    bool on = true;      // LICHII_COOP_LOCAL_P2_RUMBLE=0 off
    bool debug = false;  // LICHII_COOP_DEBUG_P2_RUMBLE=1 log

    static Switches FromEnv() {
        Switches s;
        if (const char* v = std::getenv("LICHII_COOP_LOCAL_P2_RUMBLE")) {
            if (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0 || std::strcmp(v, "false") == 0) s.on = false;
        }
        if (const char* d = std::getenv("LICHII_COOP_DEBUG_P2_RUMBLE")) {
            if (std::strcmp(d, "1") == 0) s.debug = true;
        }
        return s;
    }
};

inline const Switches& TheSwitches() {
    static const Switches sw = Switches::FromEnv();
    return sw;
}

// Pure unit-testable priority mixer & rate limiter (<= 60 Hz).
class Mixer {
public:
    using SendFn = std::function<bool(std::uint16_t low, std::uint16_t high, std::uint32_t ms)>;

    bool Trigger(Event e, std::int64_t now_ms, float scale, const SendFn& send) {
        const Pulse p = ProfileFor(e, scale);
        if (p.ms == 0 || (p.low == 0 && p.high == 0)) return false;
        // Do not let a low-priority loop (e.g. chain hum / bow draw) clobber an active higher-priority impact.
        if (now_ms < active_until_ms_ && p.priority < active_prio_) return false;
        // Throttle identical repeated triggers to at most ~30 Hz (33 ms) so loops never spam SDL.
        if (e == last_event_ && now_ms >= last_send_ms_ && (now_ms - last_send_ms_) < 33) return false;

        active_until_ms_ = now_ms + static_cast<std::int64_t>(p.ms);
        active_prio_ = p.priority;
        last_send_ms_ = now_ms;
        last_event_ = e;
        ++triggers_;
        if (send && send(p.low, p.high, p.ms)) {
            ++sent_;
            return true;
        }
        return false;
    }

    void Stop(const SendFn& send) {
        active_until_ms_ = 0;
        active_prio_ = 0;
        last_event_ = Event::none;
        if (send) send(0, 0, 0);
    }

    std::uint64_t Triggers() const { return triggers_; }
    std::uint64_t Sent() const { return sent_; }
    Event LastEvent() const { return last_event_; }

private:
    std::int64_t active_until_ms_ = 0;
    std::int64_t last_send_ms_ = 0;
    std::uint8_t active_prio_ = 0;
    Event last_event_ = Event::none;
    std::uint64_t triggers_ = 0;
    std::uint64_t sent_ = 0;
};

// Direct SDL2 gamepad rumble bridge (borrows host/pad_sdl.c's already-open SDL_GameController*, never Open/Close!).
class SdlBridge {
public:
    bool RumblePad(const std::string& p2_name, const std::string& p1_name, std::uint16_t low, std::uint16_t high,
                   std::uint32_t ms) {
#ifdef __linux__
        EnsureLoaded();
        if (!ok_) return false;
        const int n = fn_num_joysticks_();
        if (n <= 0) return false;
        void* fallback_gc = nullptr;
        void* matched_gc = nullptr;
        int matched_same_name = 0;
        const bool same_model = !p2_name.empty() && p2_name == p1_name;
        for (int i = 0; i < n; ++i) {
            if (!fn_is_gc_(i)) continue;
            const std::int32_t id = fn_dev_inst_id_(i);
            if (id < 0) continue;
            void* gc = fn_gc_from_id_(id);
            if (gc == nullptr || !fn_gc_attached_(gc)) continue;
            const char* cname = fn_gc_name_(gc);
            const std::string name = cname ? cname : "";
            if (!p2_name.empty() && name == p2_name) {
                ++matched_same_name;
                // When P1 & P2 use identical controllers, skip index 0 (P1) and prefer the 2nd matching open handle!
                if (!same_model || matched_same_name >= 2) {
                    matched_gc = gc;
                    break;
                }
                fallback_gc = gc;
            } else if (i > 0 && fallback_gc == nullptr && (p1_name.empty() || name != p1_name)) {
                fallback_gc = gc;
            }
        }
        void* target = matched_gc ? matched_gc : fallback_gc;
        if (target == nullptr) return false;
        return fn_gc_rumble_(target, low, high, ms) == 0;
#else
        (void)p2_name;
        (void)p1_name;
        (void)low;
        (void)high;
        (void)ms;
        return false;
#endif
    }

private:
#ifdef __linux__
    static int FindSdlCb(struct dl_phdr_info* info, std::size_t, void* data) {
        if (!info || !info->dlpi_name) return 0;
        const std::string_view p(info->dlpi_name);
        if (p.find("libSDL2") != std::string_view::npos) {
            *static_cast<std::string*>(data) = std::string(p);
            return 1;
        }
        return 0;
    }

    void EnsureLoaded() {
        if (tried_) return;
        tried_ = true;
        std::string path;
        dl_iterate_phdr(FindSdlCb, &path);
        if (path.empty()) return;
        void* h = dlopen(path.c_str(), RTLD_NOLOAD | RTLD_LAZY);
        if (!h) return;
        fn_num_joysticks_ = reinterpret_cast<int (*)()>(dlsym(h, "SDL_NumJoysticks"));
        fn_is_gc_ = reinterpret_cast<int (*)(int)>(dlsym(h, "SDL_IsGameController"));
        fn_dev_inst_id_ = reinterpret_cast<std::int32_t (*)(int)>(dlsym(h, "SDL_JoystickGetDeviceInstanceID"));
        fn_gc_from_id_ = reinterpret_cast<void* (*)(std::int32_t)>(dlsym(h, "SDL_GameControllerFromInstanceID"));
        fn_gc_attached_ = reinterpret_cast<int (*)(void*)>(dlsym(h, "SDL_GameControllerGetAttached"));
        fn_gc_name_ = reinterpret_cast<const char* (*)(void*)>(dlsym(h, "SDL_GameControllerName"));
        fn_gc_rumble_ = reinterpret_cast<int (*)(void*, std::uint16_t, std::uint16_t, std::uint32_t)>(
            dlsym(h, "SDL_GameControllerRumble"));
        ok_ = fn_num_joysticks_ && fn_is_gc_ && fn_dev_inst_id_ && fn_gc_from_id_ && fn_gc_attached_ &&
              fn_gc_name_ && fn_gc_rumble_;
    }

    bool tried_ = false;
    bool ok_ = false;
    int (*fn_num_joysticks_)() = nullptr;
    int (*fn_is_gc_)(int) = nullptr;
    std::int32_t (*fn_dev_inst_id_)(int) = nullptr;
    void* (*fn_gc_from_id_)(std::int32_t) = nullptr;
    int (*fn_gc_attached_)(void*) = nullptr;
    const char* (*fn_gc_name_)(void*) = nullptr;
    int (*fn_gc_rumble_)(void*, std::uint16_t, std::uint16_t, std::uint32_t) = nullptr;
#endif
};

class Service {
public:
    void SetPadNames(std::string p1_name, std::string p2_name) {
        std::lock_guard lk(mu_);
        p1_name_ = std::move(p1_name);
        p2_name_ = std::move(p2_name);
    }

    void Trigger(Event e, float scale = 1.0f, const std::function<void(const std::string&)>& log = {}) {
        const Switches& sw = TheSwitches();
        if (!sw.on || e == Event::none) return;
        const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count();
        std::lock_guard lk(mu_);
        const bool sent = mixer_.Trigger(e, now_ms, scale, [&](std::uint16_t lo, std::uint16_t hi, std::uint32_t ms) {
            return sdl_.RumblePad(p2_name_, p1_name_, lo, hi, ms);
        });
        if (log && (sw.debug || said_ < 16)) {
            ++said_;
            const Pulse p = ProfileFor(e, scale);
            log("local co-op: p2_haptics: event=" + std::string(EventName(e)) + " lo=" + std::to_string(p.low) +
                " hi=" + std::to_string(p.high) + " ms=" + std::to_string(p.ms) +
                " pad=" + (sent ? "sdl" : "virtual"));
        }
    }

    void OnSoundKey(std::string_view key, float scale = 1.0f, const std::function<void(const std::string&)>& log = {}) {
        const Event e = ClassifySoundKey(key);
        if (e != Event::none) Trigger(e, scale, log);
    }

    void Stop() {
        std::lock_guard lk(mu_);
        mixer_.Stop([&](std::uint16_t lo, std::uint16_t hi, std::uint32_t ms) {
            return sdl_.RumblePad(p2_name_, p1_name_, lo, hi, ms);
        });
    }

    std::uint64_t Triggers() const {
        std::lock_guard lk(mu_);
        return mixer_.Triggers();
    }

private:
    mutable std::mutex mu_;
    std::string p1_name_;
    std::string p2_name_;
    Mixer mixer_;
    SdlBridge sdl_;
    int said_ = 0;
};

inline Service& The() {
    static Service s;
    return s;
}

}  // namespace CoopLocalHaptics
