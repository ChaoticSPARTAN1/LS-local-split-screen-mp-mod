// SPDX-License-Identifier: GPL-3.0-or-later
//
// Co-op inside Hookshot (docs/hookshot.md): hookshot_coop.dll, loaded by our
// patch's host/coop_bridge.c. It runs lichii/hook's co-op unchanged: the
// emulator's API slice the hook uses is answered by hookshot/compat from the
// bridge's table (CoopRuntime below). What differs from the emulator is only
// how the hook is driven:
// - hos_coop_frame at the every-frame site runs CoopHook::OnFrame, then the
//   callers' game calls (CoopCallers::RunFrame) directly, where the emulator's
//   cave asks them one at a time through `svc #0xf4` (coop_svc.cpp);
// - the AI hold reads the same table the emulator's hold cave reads
//   (coop_hold.h), at the same place in main;
// - settings: coop.ini beside longshot.exe, then the LICHII_COOP_* variables,
//   as in the emulator (the kit's launcher sets them from coop-options.ini).
#include "coop_hookshot.h"
#include "coop_stall_watch.h"   // (rc2-freeze: the stall watch, LICHII_COOP_STALL_WATCH=0 off)

#include <algorithm>
#include <cctype>
#include <array>
#include <cstddef>
#include <atomic>
#include <mutex>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <bit>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/fs/path_util.h"
#include "common/logging.h"
#include "coop_host_sym.h"
#include "coop_i18n.h"
#include "coop_mods_edits.h"
#include "coop_ui_ipc.h"
#include "coop_ui_restart.h"
#include "coop_callers.h"
#include "coop_camera.h"
#include "coop_cheats.h"
#include "coop_cheats_panel.h"
#include "coop_charselect_live.h"
#include "coop_longshot_settings.h"
#include "coop_chatbox.h"
#include "coop_draw.h"
#include "coop_local_ocarina_self_draw.h"
#include "coop_flag_native.h"
#include "coop_flags.h"
#include "coop_game_build.h"
#include "coop_save.h"
#include "coop_hold.h"
#include "coop_counters.h"
#include "coop_difficulty.h"
#include "coop_actor_events.h"
#include "coop_boss_native.h"
#include "coop_dbno_game.h"
#include "coop_enemy_shots.h"
#include "coop_mods_runtime.h"
#include "coop_hook.h"
#include "coop_local_hud_full_move.h"   // (rc2-auto-7: player 1's full-size hearts, the game's thread's part)
#include "coop_hud.h"
#include "coop_hud_hearts.h"
#include "coop_link_sound.h"
#include "coop_local_saria.h"
#include "coop_local_heart_fx.h"
#include "coop_local_heart_credit.h"
#include "coop_local_voice2.h"
#include "coop_local_talk_half.h"
#include "coop_local_minigame.h"
#include "coop_local_tandem.h"
#include "coop_unequip.h"
#include "coop_map_page.h"
#include "coop_local_map_floor_pad.h"   // (rc2hud-27)
#include "coop_maps.h"
#include "coop_live_events.h"
#include "coop_objects_sync.h"
#include "coop_input.h"
#include "coop_look.h"
#include "coop_look_view.h"
#include "coop_local_divider.h"
#include "coop_local_qs_shade.h"
#include "coop_local_qs_padswap.h"   // (rc2r1-quickswap S3: the view watch waits under a quick swap)
#include "coop_local_hud_draw.h"
#include "coop_draw_budget.h"
#include "coop_local_game.h"
#include "coop_local_life_copy.h"
#include "coop_pose.h"
#include "coop_unequip_block.h"
#include "coop_character.h"
#include "coop_local_cam2.h"
#include "coop_local_boss_camera.h"
#include "coop_local_cam2_tunnel.h"
#include "coop_local_cam2_pull.h"
#include "coop_local_cam2_see.h"   // (rc2r1-shield, B092)
#include "coop_local_cam2_start.h" // (rc2-auto-15, B078)
#include "coop_local_cam2_tight.h" // (rc2-auto-15, B076)
#include "coop_local_view_restore.h" // (RC3.0.2: keep player 1's view + 8 intact across alternate frames)
#include "coop_local_spawn.h"
#include "coop_native_player.h"
#include "coop_local_layer.h"
#include "coop_local_probe.h"
#include "coop_local_lens_game.h"   // (rc2hud-24)
#include "coop_player_input.h"
#include "coop_png.h"
#include "coop_puppet.h"
#include "coop_puppet_config.h"
#include "coop_runtime.h"
#include "coop_save_root.h"   // (RC3.0.1, B119)
#include "coop_settings.h"
#include "coop_svc.h"
#include "coop_time.h"
#include "coop_pause.h"
#include "coop_title.h"
#include "coop_local_zvig.h"   // (rc2ui-zvig)
#include "core/core.h"
#include "coop_host_menu.h"
#include "hos_coop_api.h"
#include "hos_coop_actors.h"
#include "hos_coop_bosses.h"
#include "coop_local_map_marks.h"   // (rc2ui-hud2: the cameras' view cones on the minimaps)
#include "hos_coop_pads.h"
#include "hos_coop_sound.h"
#include "coop_local_navi_hint_game.h"   // (rc2hud-3: the game's Navi hint, watched for both rows' icons)
#include "hos_coop_unequip.h"
#include "hos_coop_host.h"
#include "hos_coop_world.h"
#include "hos_coop_view.h"
#include "coop_local_fairy_aim.h"
#include "coop_local_aim_game.h"   // (rc2ui-aim: aiming in the aiming player's own half)
#include "coop_local_audio.h"      // (RC3.0.3: P2 SLink2 audio proxy + haptics bridge)
#include "coop_local_shot_aim.h"
#include "coop_local_hook_aim_game.h"   // (rc2r1-hookshot, B110: player 2's hookshot aims with her own camera)
#include "coop_local_camfeed.h"
#include "coop_local_p1cam.h"
#include "coop_local_view_exports.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>

#include "coop_clipboard_posix.h"
#endif

namespace {

const HosCoopApi* g_api = nullptr;
std::string g_build;
std::atomic<bool> g_on{false};  // (read on the game's threads by the world hooks)
std::atomic<std::uint32_t> g_world_version{0};  // Hookshot's HOS_COOP_WORLD_VERSION, 0 until it says hello
std::atomic<std::uint64_t> g_world_wraps{0};    // the wraps that Hookshot has, a bit for each id
std::atomic<bool> g_present_seen{false};  // our patch's present site has run
std::atomic<bool> g_flag_setters{false};  // our flag writes go through the game's setters (coop_flag_native.h)
bool g_hold = false;
Core::System g_system;

std::string Env(const char* name) {
    const char* v = std::getenv(name);
    return v != nullptr ? std::string(v) : std::string();
}

bool EnvOn(const char* name) {
    const auto v = Env(name);
    return !v.empty() && v != "0";
}

std::uint64_t SteadyMs() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

class BridgeGuest final : public CoopPuppet::Guest {
public:
    bool Read(std::uint64_t address, void* out, std::size_t size) override {
        return CoopRuntime::Read(address, out, size);
    }
    bool Write(std::uint64_t address, const void* in, std::size_t size) override {
        return CoopRuntime::Write(address, in, size);
    }
};

// The game calls the hook's callers ask for this frame, made here.
// The actor a requestCreateActorAsync call names: x1 is {char*, capacity}.
std::string CreateName(const CoopPuppet::Call& c) {
    std::uint64_t text = 0;
    char name[0x41] = {};
    if (!CoopRuntime::Read(c.x[1], &text, sizeof text) || text == 0 ||
        !CoopRuntime::Read(text, name, sizeof name - 1)) {
        return {};
    }
    return std::string(name);
}

// Our patch 0002 (nx2/coop_puppet_guard.py) is in this longshot.exe: its log text is in the exe's read-only data.
// (Linux: always true, see the end.)
bool PuppetGuardInExe() {
#ifdef _WIN32
    static const char kMark[] = "coop: puppet guard: actor";
    const auto* base = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (base == nullptr) {
        return false;
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        if ((sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0 || (sec->Characteristics & IMAGE_SCN_MEM_READ) == 0) {
            continue;
        }
        const std::string_view data(reinterpret_cast<const char*>(base + sec->VirtualAddress),
                                    std::min<std::size_t>(sec->Misc.VirtualSize, sec->SizeOfRawData));
        if (data.find(std::string_view(kMark, sizeof(kMark) - 1)) != std::string_view::npos) {
            return true;
        }
    }
    return false;
#else
    return true;  // (Linux: Hookshot maps the whole guest window readable, so a puppet's null reads give 0 there
                  //  as on the emulator, with or without patch 0002; untested on Linux)
#endif
}

// coop_hookshot.h AllowLinkPuppets / RefuseCreate: without patch 0002 a Link-model puppet crashes Hookshot's game.
bool Refused(const CoopPuppet::Call& c) {
    static const bool allow = [] {
        const bool guard = PuppetGuardInExe();
        const bool on = CoopHookshot::AllowLinkPuppets(Env("LICHII_COOP_HOOKSHOT_LINK_PUPPETS"), guard);
        LOG_INFO(Core, "coop: Hookshot: other players as Link {} (puppet guard {} this longshot.exe{})",
                 on ? "on" : "off", guard ? "in" : "NOT in",
                 guard ? "" : ": build it again with Build-Hookshot-Coop for patch 0002");
        return on;
    }();
    if (c.function != CoopRuntime::MainBase() + CoopPuppet::addr::kCreate) {
        return false;
    }
    const std::string actor = CreateName(c);
    if (!CoopHookshot::RefuseCreate(actor, allow)) {
        return false;
    }
    static bool said = false;
    if (!said) {
        said = true;
        LOG_WARNING(Core,
                    "coop: Hookshot: {} not made (this longshot.exe has no puppet guard, or "
                    "LICHII_COOP_HOOKSHOT_LINK_PUPPETS=0); other players show as their fairy",
                    actor);
    }
    return true;
}

// True while this thread runs one of the module's own game calls: a create
// or a delete the game asks for inside it is ours (a copy, a remove), not
// the game's own doing.
thread_local bool t_own_call = false;
struct OwnCall {
    OwnCall() { t_own_call = true; }
    ~OwnCall() { t_own_call = false; }
    OwnCall(const OwnCall&) = delete;
    OwnCall& operator=(const OwnCall&) = delete;
};

// The flag writes that wait for the game's own setters (coop_flag_native.h), made here on the calc thread. A setter
// that cannot be called (no function there: another build of the lift) ends this: the writes go into the game's
// queues again, the ones that wait first.
void RunFlagSetters(void* ctx) {
    if (!g_flag_setters.load(std::memory_order_relaxed)) {
        return;
    }
    CoopHook::EmulatorMemory memory(g_system.ApplicationMemory(), CoopRuntime::MainBase());
    const bool ok = CoopFlagNative::RunSetters(
        memory, [ctx](std::uint64_t function, std::uint64_t x0, std::uint64_t x1, std::uint64_t x2,
                      std::optional<std::uint32_t> s0) {
            HosCoopCall k{};
            k.function = function;
            k.x[0] = x0;
            k.x[1] = x1;
            k.x[2] = x2;
            if (s0) std::memcpy(&k.s0, &*s0, sizeof k.s0);  // a Float setter's value
            std::uint64_t result = 0;
            return g_api->call(ctx, &k, &result) != 0;
        });
    if (ok) {
        return;
    }
    g_flag_setters.store(false);
    coop::host::GameFlags::use_calls(nullptr);
    std::size_t moved = 0, lost = 0;
    CoopFlagNative::Calls().run(coop::host::GameFlagCalls::kMost, [&](const coop::host::GameFlagWrite& w) {
        using coop::host::GameFlags;
        using coop::host::GameFlagType;
        const auto hash = static_cast<std::uint32_t>(w.id);
        bool done = false;
        switch (w.type) {
        case GameFlagType::boolean:
            done = GameFlags::set_bool(memory, hash, w.value != 0);
            break;
        case GameFlagType::int32:
            done = GameFlags::set_int(memory, hash, static_cast<std::int32_t>(w.value));
            break;
        case GameFlagType::float32:
            done = GameFlags::set_float(memory, hash, std::bit_cast<float>(w.value));
            break;
        case GameFlagType::enum32:
            done = GameFlags::set_enum(memory, hash, w.value);
            break;
        case GameFlagType::uint32:
            done = GameFlags::set_uint(memory, hash, w.value);
            break;
        case GameFlagType::key64:
            done = GameFlags::set_key64(memory, w.id, w.value != 0);
            break;
        }
        ++(done ? moved : lost);
        return true;
    });
    LOG_WARNING(Core, "coop: flags: a game setter could not be called: writes go into the game's queues from now on "
                      "({} waiting writes moved there, {} lost)", moved, lost);
}

// Every 10 s while anything moved: what the applier's wrap and the setter calls did.
void LogFlagNative() {
    static std::int64_t said_ms = 0;
    static std::uint64_t said_applies = 0, said_setters = 0;
    const std::int64_t now = SteadyMs();
    if (now - said_ms < 10'000) {
        return;
    }
    const CoopFlagNative::Counters& c = CoopFlagNative::Counts();
    const std::uint64_t applies = c.applies.load(), setters = c.setters.load();
    if (applies == said_applies && setters == said_setters) {
        return;
    }
    said_ms = now;
    said_applies = applies;
    said_setters = setters;
    LOG_INFO(Core, "coop: flags native: the game's applier ran {} times, {} writes read from its queues ({} dropped), "
                   "{} setter calls made for co-op ({} waiting, {} frames waited for room)",
             applies, c.writes.load(), CoopFlagNative::Events().dropped(), setters, CoopFlagNative::Calls().size(),
             c.no_room.load());
}

// Native boss sync (coop_boss_native.h): on when this hookshot.exe has
// both wraps (the hook table's rows 4 and 5) and LICHII_COOP_BOSS_NATIVE is not
// 0; the action verbs also need LICHII_COOP_BOSS_ACTIONS not 0.
bool WrapIn(std::uint32_t id) {  // (as CoopHookshot::HasWrap)
    return id < 64 && (g_world_wraps.load() >> id & 1) != 0;
}
void SetBossNative() {
    const bool brain = WrapIn(HOS_COOP_WRAP_BRAIN_VERB) && Env("LICHII_COOP_BOSS_NATIVE") != "0";
    const bool actions = brain && WrapIn(HOS_COOP_WRAP_ACTION_VERB) && Env("LICHII_COOP_BOSS_ACTIONS") != "0";
    CoopBossNative::Table& t = CoopBossNative::TheTable();
    if (t.BrainOn() == brain && t.ActionsOn() == actions) {
        return;
    }
    t.SetOn(brain, actions);
    LOG_INFO(Core, "coop: bosses: native sync {} (brain verbs {}, action verbs {}){}", brain ? "on" : "off",
             WrapIn(HOS_COOP_WRAP_BRAIN_VERB) ? "wrapped" : "not wrapped in this hookshot.exe",
             WrapIn(HOS_COOP_WRAP_ACTION_VERB) ? (actions ? "wrapped" : "wrapped, off") : "not wrapped",
             brain ? "" : ": bosses as before (owner's animations, gohma-sync)");
}

// Every 10 s while a boss is synced natively: the counts (first proof lines).
void LogBossNative() {
    static std::uint64_t said_ms = 0;
    static CoopBossNative::Counts said{};
    const std::uint64_t now = SteadyMs();
    if (now - said_ms < 10'000) {
        return;
    }
    const CoopBossNative::Counts c = CoopBossNative::TheTable().Totals();
    if (c.owner_brain == said.owner_brain && c.owner_action == said.owner_action && c.copy_skipped == said.copy_skipped &&
        c.brain_applied == said.brain_applied && c.action_applied == said.action_applied) {
        return;
    }
    said_ms = now;
    said = c;
    LOG_INFO(Core, "coop: bosses: ours sent {} brain + {} action verbs ({} by plug); copies: {} own skipped, {} brain + "
                   "{} action verbs put in ({} waited for a node), {} own minions not made, {} busy",
             c.owner_brain, c.owner_action, c.plug_actions, c.copy_skipped, c.brain_applied, c.action_applied,
             c.action_waiting, c.minions_stopped, c.busy);
}

void RunCalls(void* ctx) {
    BridgeGuest guest;
    CoopCallers::RunFrame(guest, SteadyMs(), CoopSvc::kCallsPerFrame, [ctx](const CoopPuppet::Call& c) {
        if (Refused(c)) {
            return std::optional<std::uint64_t>(0);  // as the game refusing it: asked again later
        }
        HosCoopCall k{};
        k.function = c.function;
        std::memcpy(k.x, c.x.data(), sizeof k.x);
        std::memcpy(k.stack, c.stack.data(), sizeof k.stack);
        k.s0 = c.s0;
        std::uint64_t x0 = 0;
        const OwnCall own;  // (what the game asks inside it is our own asking: World())
        if (!g_api->call(ctx, &k, &x0)) {
            LOG_WARNING(Core, "coop: no game function at {:#x}", c.function);
            return std::optional<std::uint64_t>();
        }
        return std::optional<std::uint64_t>(x0);
    });
}

}  // namespace

namespace CoopRuntime {
bool Running() {
    return g_api != nullptr;
}
std::uint64_t MainBase() {
    return g_api != nullptr ? g_api->main_base : 0;
}
const std::string& MainBuildHex() {
    return g_build;
}
std::filesystem::path GameDir() {
    if (g_api == nullptr || g_api->game_dir == nullptr) {
        return std::filesystem::path(".");
    }
    // UTF-8 from the bridge: a folder name outside the ANSI code page stays whole.
    const std::string dir = g_api->game_dir;
    return std::filesystem::path(std::u8string(dir.begin(), dir.end()));
}
bool Valid(std::uint64_t address, std::size_t size) {
    // The bridge checks a whole range before it copies: one byte at each end
    // says whether the range is mapped (Hookshot's guest memory has no holes
    // inside a mapped range the hook reads).
    std::uint8_t b = 0;
    return g_api != nullptr && size != 0 && address + size > address && g_api->read(address, &b, 1) != 0 &&
           g_api->read(address + size - 1, &b, 1) != 0;
}
bool Read(std::uint64_t address, void* out, std::size_t size) {
    return g_api != nullptr && g_api->read(address, out, size) != 0;
}
bool Write(std::uint64_t address, const void* in, std::size_t size) {
    return g_api != nullptr && g_api->write(address, in, size) != 0;
}
bool Cas32(std::uint64_t address, std::uint32_t expected, std::uint32_t desired, std::uint32_t& seen) {
    return g_api != nullptr && g_api->cas32(address, expected, desired, &seen) != 0;
}
void Log(const std::string& line) {
    if (g_api != nullptr && g_api->log != nullptr) {
        g_api->log(line.c_str());
    }
}
bool PadButtons(std::uint64_t& out) {
    if (!CoopHookshot::HasPadButtons(g_api)) {
        return false;
    }
    out = g_api->pad_buttons();
    return true;
}
}  // namespace CoopRuntime

// The emulator-only parts of the hook, as Hookshot has them.
namespace CoopSvc {
std::string Refusal() {
    return {};  // nothing to refuse: Hookshot applies no exefs patches (its host/mods.c)
}
}  // namespace CoopSvc

namespace CoopHookshot {

// Host and Join from the game's menu (hos_coop_host.h, coop_host_menu.h).
CoopHostMenu::Menu& HostMenu() {
    static CoopHostMenu::Menu menu([] {
        CoopHostMenu::Hooks h;
        h.connect = [](const CoopHostMenu::Target& t) {
            const auto ini = Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir) / "coop.ini";
            std::vector<std::string> errors;
            CoopHook::Settings s = CoopHook::LoadSettings(ini, errors);  // the colour, as the player set it
            s.server = t.server;
            s.port = t.port;
            s.name = t.name;
            s.password = t.password;
            return CoopHook::Begin(std::move(s));
        };
        h.disconnect = [] { CoopHook::End(); };
        h.client_id = [] { return CoopTitle::ClientId(); };
        h.log = [](const std::string& line) { LOG_INFO(Core, "{}", line); };
        h.default_name = [] {
            const auto ini = Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir) / "coop.ini";
            std::vector<std::string> errors;
            return CoopHook::LoadSettings(ini, errors).name;
        };
        return h;
    }());
    return menu;
}

namespace {

// F6 and F7 (CoopDraw::Keys), only while one of this process's windows has
// the keyboard. On Linux through the table's key_down (the SDL window's
// keys, none while it does not have the keyboard).
bool KeyDown(int vk) {
#ifdef _WIN32
    DWORD pid = 0;
    const HWND front = GetForegroundWindow();
    if (front == nullptr || (GetWindowThreadProcessId(front, &pid), pid) != GetCurrentProcessId()) {
        return false;
    }
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
#else
    return HasKeyDown(g_api) && g_api->key_down(static_cast<std::uint32_t>(vk)) != 0;
#endif
}

std::mutex g_keys_mutex;
CoopDraw::Keys g_keys;

// The chat box (coop_chatbox.h): the window's thread types, the game's input
// thread asks whether it has the keyboard, the render thread draws it.
std::mutex g_box_mutex;
CoopChatBox::Box g_box;
unsigned g_box_lead = 0;  // a double-byte code page's lead byte, waiting for its second
bool g_box_key_set = false;  // the open key was taken from LICHII_COOP_CHAT_KEY
// The tab's new open key (SetChatKey), taken by the next key press under g_box_mutex. Not a lock: the tab calls in
// holding CoopPause's own mutex, and TypeChar takes that one while it holds g_box_mutex (one lock order only).
constexpr std::uint64_t kNoChatKey = ~std::uint64_t{0};
std::atomic<std::uint64_t> g_box_key_next{kNoChatKey};

// (under g_box_mutex) "" = T, the box's own default.
void UseChatKey(const std::string& v) {
    if (v.empty()) {
        return;
    }
    if (const auto k = CoopChatBox::ParseOpenKey(v)) {
        g_box.SetOpenKey(*k);
        LOG_INFO(Core, "coop: chat box key: {}", *k == 0 ? std::string("off") : v);
    } else {
        LOG_WARNING(Core, "coop: LICHII_COOP_CHAT_KEY={} is not a letter, a digit, F1 to F12 or off; T opens the chat box", v);
    }
}
// The item cheats panel (coop_cheats_panel.h), under the same mutex.
CoopCheatsPanel::Panel g_cheats;

// The game look (coop_draw.h Look): the HUD pack's font and heart pictures,
// loaded through hos_coop_draw2's font and image calls on the render thread
// the first time it draws. Off for good when there is no pack, a file will
// not load, or Hookshot is older (it calls hos_coop_draw only).
enum : int { kLookNotYet = 0, kLookOn = 1, kLookOff = 2 };
std::atomic<int> g_look_state{kLookNotYet};
CoopDraw::Look g_look;  // the render thread's

std::string Utf8(const std::filesystem::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

void LoadLook(const HosCoopDraw& d) {
    const auto dir = CoopHud::Folder();  // it logs why not
    if (!dir) {
        g_look_state = kLookOff;
        return;
    }
    CoopDraw::Look l;
    l.regular = d.font(d.user, Utf8(*dir / "font-regular.otf").c_str());
    if (std::ifstream f(*dir / "font-regular.otf", std::ios::binary); f) {   // its metrics: the title prompt's words centred on its button
        l.regular_metrics = CoopDraw::MetricsOf({std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()});
    }
    l.medium = d.font(d.user, Utf8(*dir / "font-medium.otf").c_str());
    if (l.medium == 0) {
        l.medium = l.regular;
    }
    std::string missing = l.regular == 0 ? "font-regular.otf" : "";
    for (int q = 0; q < 5; ++q) {
        const std::string name = "heart-" + std::to_string(q) + ".png";
        const auto img = CoopPng::Load(*dir / name);
        l.hearts[q] = img ? CoopDrawBudget::Make(d, img->width, img->height, img->rgba.data(), false) : 0;   // (coop_draw_budget.h)
        if (l.hearts[q] == 0 && missing.empty()) {
            missing = name;
        }
    }
    if (!l.On()) {
        LOG_WARNING(Core, "coop: hud: {} in {} could not be loaded; plain look", missing, dir->string());
        g_look_state = kLookOff;
        return;
    }
    LOG_INFO(Core, "coop: hud: game look on Hookshot: the game font and heart pictures loaded");
    g_look = l;
    g_look_state = kLookOn;
}

// The game look may be used: not known to be off, and the pack is there.
bool LookPossible() {
    return g_look_state.load() != kLookOff && CoopHud::Folder().has_value();
}

std::vector<CoopCheatsPanel::Row> CheatRows() {
    static const std::vector<std::string> items = CoopCheats::Items();
    return CoopCheatsPanel::Rows(g_cheats.filter(), items);
}

// The flag Enter or a click chose, given (under g_box_mutex).
void GiveChosen(const std::vector<CoopCheatsPanel::Row>& rows) {
    if (const auto i = g_cheats.TakeGive(); i && *i < rows.size()) {
        CoopCheats::Give(rows[*i].flag);
        LOG_INFO(Core, "coop: cheats: give {}", rows[*i].flag);
    }
}

// The picture's size at the last draw: where the mouse is on it.
std::atomic<float> g_drawn_w{0.0f};
std::atomic<float> g_drawn_h{0.0f};

bool AsyncDown(int vk) {
#ifdef _WIN32
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
#else
    return HasKeyDown(g_api) && g_api->key_down(static_cast<std::uint32_t>(vk)) != 0;
#endif
}

// A WM_CHAR byte of the ANSI window as Unicode; 0 while a lead byte waits.
// On Linux the window hands code points already (SDL's typed text).
std::uint32_t FromCodePage(unsigned byte) {
#ifdef _WIN32
    char b[2];
    int n = 0;
    if (g_box_lead != 0) {
        b[n++] = static_cast<char>(g_box_lead);
        g_box_lead = 0;
    } else if (byte >= 0x80 && IsDBCSLeadByte(static_cast<BYTE>(byte))) {
        g_box_lead = byte;
        return 0;
    }
    b[n++] = static_cast<char>(byte);
    wchar_t w[2] = {};
    if (MultiByteToWideChar(CP_ACP, 0, b, n, w, 2) != 1) {
        return 0xFFFD;
    }
    return w[0];
#else
    return byte <= 0x10FFFF && (byte < 0xD800 || byte > 0xDFFF) ? byte : 0xFFFD;
#endif
}

// The players on the map (SetMapOptions): on unless the settings say off
// (0, no, off, false: as coop-options.ini is read, CoopTitleMenu::Options).
bool EnvOff(const char* name) {
    std::string v = Env(name);
    std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return v == "0" || v == "no" || v == "off" || v == "false";
}
std::atomic<bool> g_map_players{!EnvOff("LICHII_COOP_MAP")};
std::atomic<bool> g_map_names{!EnvOff("LICHII_COOP_MAP_NAMES")};

// The players on the maps (CoopDraw::MapShown), or null: the setting is
// off, our place is not known or has no map (coop_maps.txt), nobody else is
// there, or our own cutscene runs (the game hides its HUD). The minimap needs
// the game's camera (we play) and no game menu in front (patch 0018); the Map
// page's picture is CoopMapPage's. The present's thread only: the view, the
// players and their names keep their room between presents.
const CoopDraw::MapShown* MapScene(bool camera, std::uint8_t self) {
    static CoopHook::MapView view;
    static CoopDraw::MapShown m;
    static std::optional<int> page_open_floor;   // the game's floor when the Map page came up
    if (!g_map_players.load() || !CoopHook::CurrentMapView(view) || view.event || view.others.empty()) {
        page_open_floor.reset();
        return nullptr;
    }
    const auto* capture = CoopMaps::Maps().find(view.scene);
    if (capture == nullptr) {
        page_open_floor.reset();
        return nullptr;
    }
    static const float zoom = [] {
        const auto z = coop::overlay::map::parse_zoom(Env("LICHII_COOP_MINIMAP_ZOOM"));
        if (z) {
            LOG_INFO(Core, "coop: map: the minimap's zoom {} (LICHII_COOP_MINIMAP_ZOOM)", *z);
        }
        return z.value_or(1.0f);
    }();
    const auto menu = CoopMapPage::MenuState();
    const auto page = CoopMapPage::Shown(capture->dungeon);
    m.minimap = camera && !(menu && menu->menu_open);
    m.page.reset();
    m.page_floor = coop::overlay::map::floor_of(*capture, view.self[1]);
    if (page) {
        m.page = page->box;
        // The page opens on our floor; each floor up (the game's count) is one less in floor_of's.
        if (page->floors > 0) {
            if (!page_open_floor) page_open_floor = page->floor;
            m.page_floor += *page_open_floor - page->floor;
        }
    } else {
        page_open_floor.reset();
    }
    if (!m.minimap && !m.page) {
        return nullptr;
    }
    m.scene.assign(view.scene);
    m.self = view.self;
    m.capture = capture;
    m.metres_across = CoopDraw::MinimapMetres(*capture, zoom);
    const bool names = g_map_names.load();
    m.players.resize(view.others.size());
    m.names.resize(names ? view.others.size() : 0);
    for (std::size_t i = 0; i < view.others.size(); ++i) {
        const auto& o = view.others[i];
        auto& p = m.players[i];
        p.number = o.number;
        p.position = o.position;
        p.rotation = o.rotation;
        if (o.scene) {
            if (!p.scene) p.scene.emplace();
            p.scene->assign(*o.scene);
        } else {
            p.scene.reset();
        }
        p.fade = o.fade;
        const std::uint32_t c = CoopDraw::Lifted(CoopPuppet::NameColor(o.number, self));
        p.rgb = (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);  // (IM_COL32 to 0xRRGGBB)
        if (names) {
            if (o.name.empty()) {
                m.names[i] = "P" + std::to_string(o.number);
            } else {
                m.names[i].assign(o.name);
            }
        }
    }
    return &m;
}

}  // namespace

void SetMapOptions(bool players, bool names) {
    g_map_players.store(players);
    g_map_names.store(names);
}

CoopDraw::Scene DrawScene() {
    CoopDraw::Scene s;
    s.title = CoopTitle::View();
    {
        std::lock_guard lock(g_box_mutex);
        if (g_box.open()) {
            s.box = CoopDraw::ChatBoxView{g_box.text(), g_box.failed()};
        }
        if (g_cheats.open()) {
            CoopDraw::CheatsView v;
            v.filter = g_cheats.filter();
            for (const auto& r : CheatRows()) {
                v.rows.push_back(r.label);
            }
            v.selected = g_cheats.selected();
            v.result = CoopCheats::LastResult();
            s.cheats = std::move(v);
        }
    }
    s.chat = CoopDraw::ShownChat(CoopHook::ChatLines(), s.box.has_value());
    s.markers = CoopHook::CurrentMarkers();
    s.dbno = CoopDbno::Shown();  // down but not out: the ring
    bool list = false, panel = false;
    {
        std::lock_guard lock(g_keys_mutex);
        static bool panel_env = [] {
            g_keys.panel = EnvOn("LICHII_COOP_DEBUG_PANEL");
            return true;
        }();
        (void)panel_env;
        g_keys.Update(KeyDown(0x75 /* F6 */), KeyDown(0x76 /* F7 */));
        static const bool always = EnvOn("LICHII_COOP_SHOW_PLAYERS");  // tests: no F6 to hold
        list = g_keys.list || always;
        panel = g_keys.panel;
    }
    auto rows = CoopHook::PlayerList();
    // The HUD blocks, players' colours and place names are the game look's
    // (as the co-op window: LICHII_COOP_HUD=0 or no pack, the plain look).
    const bool game = LookPossible();
    if (game) {
        std::uint8_t self = 0;
        for (const auto& row : rows) {
            if (row.self) {
                self = row.number;
            }
        }
        for (std::uint8_t n = 1; n <= 4; ++n) {  // a tag with no name
            s.colours["P" + std::to_string(n)] = CoopDraw::Lifted(CoopPuppet::NameColor(n, self));
        }
        if (self != 0) {
            s.colours["you"] = CoopDraw::Lifted(CoopPuppet::NameColor(self, self));
        }
        for (const auto& row : rows) {
            if (row.number != 0 && !row.name.empty()) {
                s.colours[row.name] = CoopDraw::Lifted(CoopPuppet::NameColor(row.number, self));
            }
        }
    }
    for (const auto& row : game ? rows : std::vector<CoopHook::PlayerRow>{}) {
        if (row.self) {
            continue;
        }
        CoopDraw::HudBlock b;
        b.name = row.name.empty() ? "Player " + std::to_string(row.number) : row.name;
        if (row.scene && !row.scene->empty()) {
            b.place = CoopHud::PlaceName(*row.scene);
        }
        if (const auto life = CoopHud::PlayerLife(row.number); life && life->max > 0) {
            b.hearts = CoopHudHearts::Quarters(life->life, life->max);
        }
        b.dim = row.state != "connected";
        s.hud.push_back(std::move(b));
    }
    if (list) {
        if (game) {
            for (auto& row : rows) {
                if (row.scene && !row.scene->empty()) {
                    row.scene = CoopHud::PlaceName(*row.scene);
                }
            }
        }
        s.players = rows;
    }
    if (panel) {
        s.panel = CoopHook::OverlayLines();
    }
    {
        std::uint8_t self = 0;
        for (const auto& row : rows) {
            self = row.self ? row.number : self;
        }
        s.map = MapScene(s.markers.has_value(), self);
    }
    return s;
}

bool TypeKey(std::uint32_t vk, bool repeat) {
    if (CoopPause::Key(vk, repeat)) {   // the Multiplayer tab's field, while it is typed into
        return true;
    }
    if (!g_on) {
        return false;
    }
    std::lock_guard lock(g_box_mutex);
    // The cheats panel (F8, LICHII_COOP_CHEATS=1) when it is open or the chat box is not.
    if (g_cheats.open() || (!g_box.open() && CoopCheats::On())) {
        const auto rows = CheatRows();
        if (g_cheats.Key(vk, repeat, rows.size())) {
            GiveChosen(rows);
            return true;
        }
    }
    if (!g_box_key_set) {  // LICHII_COOP_CHAT_KEY: the key that opens the box (T unless set), until the tab sets one
        g_box_key_set = true;
        UseChatKey(Env("LICHII_COOP_CHAT_KEY"));
    }
    if (const std::uint64_t next = g_box_key_next.exchange(kNoChatKey); next != kNoChatKey) {
        g_box.SetOpenKey(static_cast<std::uint32_t>(next));   // (after the variable: the tab's choice wins)
    }
    const bool taken = g_box.Key(vk, repeat);
    if (auto text = g_box.TakeSend()) {
        const bool ok = CoopHook::SendChat(*text);
        g_box.Sent(ok);
        if (!ok) {
            LOG_INFO(Core, "coop: chat not sent (not connected, or refused); the box stays open");
        }
    }
    return taken;
}

bool TypeChar(std::uint32_t byte) {
    if (!g_on) {
        return false;
    }
    std::lock_guard lock(g_box_mutex);
    if (!CoopPause::KeysTaken() && !g_box.open() && !g_cheats.open()) {
        return false;
    }
    const std::uint32_t cp = FromCodePage(byte);
    if (cp == 0) {
        return true;
    }
    if (CoopPause::Char(cp)) {
        return true;
    }
    if (g_cheats.open()) {
        return g_cheats.Char(cp, CoopChatBox::Utf8(cp));
    }
    return g_box.Char(cp);
}

bool Mouse(float fx, float fy, int event) {
    if (!g_on || event < HOS_COOP_MOUSE_MOVE || event > HOS_COOP_MOUSE_WHEEL_DOWN) {
        return false;
    }
    std::lock_guard lock(g_box_mutex);
    if (!g_cheats.open()) {
        return false;
    }
    const auto rows = CheatRows();
    const float w = g_drawn_w.load(), h = g_drawn_h.load();
    std::optional<std::size_t> row;
    if (w > 0 && h > 0) {
        CoopDraw::CheatsView v;  // its layout only: how many rows, whether a result line shows
        v.rows.resize(rows.size());
        v.result = CoopCheats::LastResult();
        row = CoopDraw::CheatsRowAt(w, h, v, fx * w, fy * h);
    }
    static constexpr CoopCheatsPanel::Mouse kWhat[] = {CoopCheatsPanel::Mouse::kMove, CoopCheatsPanel::Mouse::kLeft,
                                                      CoopCheatsPanel::Mouse::kWheelUp,
                                                      CoopCheatsPanel::Mouse::kWheelDown};
    const bool taken = g_cheats.Pointer(kWhat[event], row, rows.size());
    GiveChosen(rows);
    return taken;
}

void SetChatKey(const std::string& key) {
    const std::string k = key.empty() ? std::string("T") : key;
    if (const auto vk = CoopChatBox::ParseOpenKey(k)) {
        g_box_key_next.store(*vk);   // (no g_box_mutex here: see g_box_key_next)
        LOG_INFO(Core, "coop: chat box key: {} (from the Multiplayer tab)", *vk == 0 ? std::string("off") : k);
    } else {
        LOG_WARNING(Core, "coop: chat key {} is not a letter, a digit, F1 to F12 or off; the key stays", k);
    }
}

bool KeysTaken() {
    if (CoopPause::KeysTaken()) {
        return true;
    }
    if (!g_on) {
        return false;
    }
    std::lock_guard lock(g_box_mutex);
    const bool closing = AsyncDown(0x0D) || AsyncDown(0x1B);
    const bool box = g_box.KeysTaken(closing);
    const bool cheats = g_cheats.KeysTaken(closing || AsyncDown(CoopCheatsPanel::kKeyToggle));
    return box || cheats;
}

// This game's controller and keyboard (coop_input.h): longshot.exe's patch 0015 exports the choice; the kit's
// LICHII_COOP_PAD and LICHII_COOP_KEYBOARD set it. Applied before co-op may turn itself off, so two games on one PC
// keep their own pads either way (the choice stays in the exe). An exe without patch 0015: every pad counts.
void UseInputSelect() {
    CoopInput::Exports e;
    e.select = reinterpret_cast<decltype(e.select)>(CoopHostSym::Find("hos_coop_input_select"));
    e.pad_name = reinterpret_cast<decltype(e.pad_name)>(CoopHostSym::Find("hos_coop_input_pad_name"));
    CoopInput::Bind(e);
    std::vector<std::string> warnings;
    const auto s = CoopInput::FromValues(Env("LICHII_COOP_PAD"), Env("LICHII_COOP_KEYBOARD"), &warnings);
    for (const auto& w : warnings) {
        LOG_WARNING(Core, "coop: {}", w);
    }
    CoopInput::Apply(s);
    if (!CoopInput::Available()) {
        if (s != CoopInput::Setting{}) {
            LOG_WARNING(Core, "coop: this Hookshot cannot choose a controller (patch 0015): every pad counts");
        }
        return;
    }
    LOG_INFO(Core, "coop: controller {}, keyboard {}", CoopInput::PadValue(s.pad), CoopInput::KeyboardValue(s.keyboard));
}

bool Start(const HosCoopApi* api) {
    if (api == nullptr || api->version != HOS_COOP_API_VERSION || api->size < kFirstApiSize) {
        return false;
    }
    CoopHostSym::Bind(api);
    g_api = api;
    g_build = api->main_build_id != nullptr ? api->main_build_id : "";
    if (!BuildSupported(g_build)) {
        LOG_WARNING(Core, "coop: {}", CoopGameBuild::LogRefusal(g_build));
        g_api = nullptr;
        return false;
    }
    LOG_INFO(Core, "coop: Hookshot module, game build {}, main at {:#x}{}", g_build.substr(0, 16), api->main_base,
             HasPadButtons(api) ? "" : "; this Hookshot gives no pad word (own Ocarina notes not sent: build it again)");
    // Started without the kit's launcher: its coop-options.ini switches still count.
    CoopTitle::ApplyKitOptions();
    UseInputSelect();
    const auto ini = Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir) / "coop.ini";
    std::vector<std::string> errors;
    // The Multiplayer tab (patch 0004's Hookshot and later, or HOS_COOP_MENU=1): the module stays loaded with co-op idle
    // until the player hosts or joins from the tab (coop_pause.h, hos_coop_host.h).
    const bool menu = EnvOn("HOS_COOP_MENU") || TitleMenuPossible(api, Env("LICHII_COOP_TITLE_MENU"));
    const bool server = CoopHook::LoadSettings(ini, errors).enabled() && errors.empty();
    for (const auto& e : errors) {
        LOG_WARNING(Core, "coop: {}", e);
    }
    if (!menu && !server) {
        CoopHook::Start();  // logs why co-op is off
        g_api = nullptr;
        return false;
    }
    if (!server) {
        LOG_INFO(Core, "coop: no server in coop.ini: co-op idle until Host or Join on the menu's Multiplayer tab");
    }
    // The same switches that make the emulator put its cave in.
    if (EnvOn("LICHII_COOP_PUPPET") || EnvOn("LICHII_COOP_DEBUG_PUPPET")) {
        CoopPuppetConfig::Configure();  // as the emulator's cave (coop_puppet_config.h)
    }
    g_hold = EnvOn("LICHII_COOP_OBJECTS_AI_HOLD");
    CoopLinkSound::SetProbe(EnvOn("LICHII_COOP_DEBUG_SOUND"));  // every user's sounds named once in the log
    // Flags through the game's own functions (coop_flag_native.h): its writes as events from the applier's wrap, ours
    // through its setters on the calc thread. LICHII_COOP_FLAG_EVENTS=0 / LICHII_COOP_FLAG_SETTERS=0: as on the
    // emulator (the table diff, writes into the game's queues).
    CoopFlagNative::Counts().events_on.store(Env("LICHII_COOP_FLAG_EVENTS") != "0");
    g_flag_setters.store(Env("LICHII_COOP_FLAG_SETTERS") != "0");
    coop::host::GameFlags::use_calls(g_flag_setters.load() ? &CoopFlagNative::Calls() : nullptr);
    LOG_INFO(Core, "coop: flags: the game's writes {}, our writes {}",
             CoopFlagNative::Counts().events_on.load() ? "as events from its applier (patch 0005's wrap)"
                                                       : "by reading the tables (LICHII_COOP_FLAG_EVENTS=0)",
             g_flag_setters.load() ? "through the game's setters on its calc thread"
                                   : "into the game's queues (LICHII_COOP_FLAG_SETTERS=0)");
    CoopHook::Start();
    g_on = true;
    CoopModsRuntime::Start();  // the mods folder and the code mods (docs/mods.md)
    CoopTitle::Init(api);
    CoopLongshotSettings::Init(api);  // Longshot's own settings rows (patch 0032 of the v3 set; none on an older exe)
    LOG_INFO(Core, "coop: Longshot settings API: {}", CoopLongshotSettings::Available() ? "there" : "not in this exe");
    CoopPause::Init(server);
    CoopLook::StartModule();  // the look chosen in the pause menu (coop_look.h)
    CoopCharSelectLive::Init();   // the character selector (coop_charselect_live.h; LICHII_COOP_CHARSELECT=0: off)
    return true;
}

void LocalProbe();   // (below)
void LocalLayer(void* ctx);   // (below)
void LocalAltStep();   // (below)

void Frame(void* ctx, int site) {
    if (site == HOS_COOP_SITE_PRESENT) CoopStallWatch::NotePresent();   // (rc2-freeze: the stall watch's count)
    if (!g_on) {
        return;
    }
    if (site == HOS_COOP_SITE_FRAME) {
        // (RC3.0.2) Restore player 1's gameplay camera matrix at view + 8 before BaseProcExecutor runs f_80594ab0.
        CoopLocalViewRestore::The().RestoreIfPending(
            [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); },
            [](std::uint64_t a, const void* in, std::size_t n) { return CoopRuntime::Write(a, in, n); },
            CoopRuntime::MainBase());
        CoopModsRuntime::Frame();
        CoopPause::Tick();   // the Multiplayer tab's follow-ups, also while the menu is closed
        CoopLook::Frame();   // a look chosen in the pause menu, once it closed
        CoopCharSelectLive::Frame();   // the character selector's files and local joins
        LocalProbe();
        if (ctx != nullptr) LocalLayer(ctx);
        LocalAltStep();
        if (CoopLocalHookAimGame::TheBoard().AnySeat()) {   // (rc2r1-hookshot: a seat whose player left is cleared)
            std::array<std::uint64_t, 3> seated{};
            if (CoopLocalGame::Game* game = CoopLocalGame::Installed())
                for (const CoopLocalGame::SeatNow& seat : game->Seats())
                    if (seat.player >= 1 && seat.player <= 3) seated[static_cast<std::size_t>(seat.player - 1)] = seat.actor;
            CoopLocalHookAimGame::TheBoard().Frame(seated);
        }
        CoopLocalViews::Frame();   // (the view manager; nothing unless its switches ask: coop_local_view_exports.h)
        CoopLocalHudFullMove::Frame();   // (rc2-auto-7) split screen: PlayerStatus_00's left group for the full size
    }
    if (site == HOS_COOP_SITE_PRESENT && !g_present_seen.exchange(true)) {
        LOG_INFO(Core, "coop: Hookshot calls co-op at each present (loads and pause included)");
    }
    if (site != HOS_COOP_SITE_PRESENT && g_world_version.load() == 0) {
        // A Hookshot built without patch 0005 never says hello (one with it does at the first hooked function the game
        // runs): say so once, some thousand frame hooks in.
        static std::atomic<std::uint32_t> frames{0};
        if (frames.fetch_add(1) == 3600) {
            LOG_WARNING(Core, "coop: world hooks: hookshot.exe has not said hello yet: built without patch 0005, or no "
                              "hooked game function ran so far (until it does: no pause counters, no flag events)");
        }
    }
    const FrameWork w = WorkAt(site, g_present_seen.load());
    if (w.on_frame) {
        CoopHook::OnFrame(g_system);
    }
    if (w.calls && ctx != nullptr) {
        RunFlagSetters(ctx);
        LogFlagNative();
        RunCalls(ctx);
        LogBossNative();
        CoopMapPage::Frame(ctx, g_api);   // the Map page's panes, found once while the game plays
        if (const CoopLocalGame::Game* game = CoopLocalGame::Installed())   // (rc2hud-3: the game's Navi hint watched)
            CoopLocalNaviHintGame::Frame(ctx, g_api, game->Players().Any());
    }
}

// (CREATE_FROM's caller and create argument until that thread's CREATE_REQUEST)
thread_local std::uint64_t t_create_from = 0;
thread_local std::uint64_t t_create_arg = 0;
// (CREATE_REQUEST's verdict until that thread's CREATE_STOP)
thread_local bool t_create_stop = false;
// (SHOOT_FROM's shooter until that thread's next CREATE_REQUEST; used only for
// the create the shoot code itself makes, by its return address)
thread_local std::uint64_t t_shooter = 0;
constexpr std::uint64_t kShootCreateReturn = 0xc17300;  // (after the bl at main+0xc172fc)

// The world hooks (patch 0005): the game's C hands its world events here instead of into caves and guest rings.
int World(std::uint32_t event, std::uint64_t a, std::uint64_t b) {
    if (!g_on) {
        return 0;
    }
    switch (event) {
    case HOS_COOP_WORLD_HELLO: {
        // (the first patch 0005 sent a = 0: level 1, with the flag applier's wrap)
        const WorldLevel level = HelloLevel(a, b);
        g_world_wraps.store(level.wraps);
        SetBossNative();
        if (g_world_version.exchange(level.version) != level.version) {
            LOG_INFO(Core, "coop: world hooks: hookshot.exe has level {} (this module {}), wraps {:#x}{}", level.version,
                     HOS_COOP_WORLD_VERSION, level.wraps,
                     level.version < HOS_COOP_WORLD_VERSION ? ": an older Hookshot build, some hooks are missing" : "");
            if ((level.wraps >> HOS_COOP_WRAP_SOUND_EMIT & 1) == 0) {
                LOG_INFO(Core, "coop: this Hookshot has no sound wrap (patch 0014): our Link's sounds are not sent");
            }
        }
        return 1;
    }
    case HOS_COOP_WORLD_COUNTER_START: {  // (coop_counters.h: the Objects walk reads the ring)
        CoopCounters::TheHostRing().Push(a);
        static std::atomic<bool> said{false};
        if (!said.exchange(true)) {
            LOG_INFO(Core, "coop: world hooks: first pause counter start from hookshot.exe (node {:#x})", a);
        }
        return 1;
    }
    // The actor events (patch 0007, hos_coop_actors.h; coop_actor_events.h:
    // the Objects step drains them on the frame hook). Only reads here.
    case HOS_COOP_WORLD_SHOOT_FROM: {  // (a: its first 8 bytes are the shooter's actor)
        std::uint64_t actor = 0;
        t_shooter = a != 0 && CoopRuntime::Read(a, &actor, sizeof actor) ? actor : 0;
        return 1;
    }
    case HOS_COOP_WORLD_CREATE_FROM: {  // (just before CREATE_REQUEST, on this thread)
        t_create_from = a;
        t_create_arg = b;
        return 1;
    }
    case HOS_COOP_WORLD_CREATE_REQUEST: {
        CoopActorEvents::Event e;
        e.kind = CoopActorEvents::Kind::Create;
        e.flags = t_own_call ? CoopActorEvents::kOwn : 0;
        e.a = a;
        e.b = b;
        e.from = std::exchange(t_create_from, 0);
        const std::uint64_t arg = std::exchange(t_create_arg, 0);
        std::uint64_t text = 0;  // (x1: its first 8 bytes point at the name; on the caller's stack: read now)
        char name[32] = {};
        if (a != 0 && CoopRuntime::Read(a, &text, sizeof text) && text != 0 &&
            CoopRuntime::Read(text, name, sizeof name - 1)) {
            e.SetName(name);
        }
        float place[3] = {};
        if (arg != 0 && CoopRuntime::Read(arg, place, sizeof place)) {
            for (int i = 0; i < 3; ++i) {
                std::memcpy(&e.place[i], &place[i], 4);
            }
        }
        // A copy enemy's own shot is not made at all (coop_enemy_shots.h):
        // the owner's game fires, and its shot comes as a copy, which is
        // one of our own creates and never stopped.
        // The shooter is the one the game's shoot code named, when this is
        // that code's own create; any other create is judged by its place.
        const std::uint64_t shooter = std::exchange(t_shooter, 0);
        const bool shot = e.from != 0 && e.from == CoopRuntime::MainBase() + kShootCreateReturn;
        t_create_stop = !t_own_call && name[0] != 0 &&
                        (CoopEnemyShots::StopAtCreate(name, {place[0], place[1], place[2]}, shot ? shooter : 0) ||
                         // Native boss sync: a copy boss's own minion (the owner's comes as a copy).
                         CoopBossNative::TheTable().CopyMakes(CoopObjects::MinionMaker(name)));
        if (t_create_stop) {
            e.flags |= CoopActorEvents::kStopped;
        }
        CoopActorEvents::TheRing().Push(e);
        return 1;
    }
    case HOS_COOP_WORLD_CREATE_STOP: {  // (a: our C's uint32, in hookshot.exe's memory)
        auto* stop = reinterpret_cast<std::uint32_t*>(static_cast<std::uintptr_t>(a));
        if (stop != nullptr && std::exchange(t_create_stop, false)) {
            *stop = 1;
        }
        return 1;
    }
    case HOS_COOP_WORLD_DELETE_REQUEST: {
        CoopActorEvents::Event e;
        e.kind = CoopActorEvents::Kind::Delete;
        e.flags = t_own_call ? CoopActorEvents::kOwn : 0;
        e.a = a;
        e.b = b;
        CoopActorEvents::TheRing().Push(e);
        return 1;
    }
    case HOS_COOP_WORLD_LIFE_STEP: {  // (b: our C's int32 sum, in hookshot.exe's memory)
        auto* sum = reinterpret_cast<std::int32_t*>(static_cast<std::uintptr_t>(b));
        if (sum == nullptr) {
            return 0;
        }
        if (!CoopActorEvents::LifeStepSeen().exchange(true, std::memory_order_relaxed)) {
            LOG_INFO(Core, "coop: actors: the game's Life step calls the module (patch 0007): hits go in through it");
        }
        // Difficulty (coop_difficulty.h): what the game takes of the frame's own damage. What another
        // game's hit gives (the life table) was scaled where that hit was dealt.
        const std::int32_t own = CoopDifficulty::TheKinds().Step(
            a, *sum, CoopDifficulty::Now(), CoopDifficulty::SteadyMs(), [a] {
                std::uint64_t attacker = 0;
                return CoopRuntime::Read(a + CoopDifficulty::kHitAttacker, &attacker, sizeof attacker) ? attacker
                                                                                                         : 0;
            });
        *sum = CoopActorEvents::Step(CoopActorEvents::TheRing(), CoopActorEvents::TheLifeTable(), a, own);
        // Down but not out (coop_dbno_game.h): our Link's last life is held back, after every other
        // change to the sum (difficulty, PvP), so the guard sees what would really be taken.
        if (a != 0 && a == CoopDbno::OurLifeComponent()) {
            std::uint64_t value = 0;
            std::int32_t life = 0;
            if (CoopRuntime::Read(a + CoopDbno::kLifeValueEntry, &value, sizeof value) && value != 0 &&
                CoopRuntime::Read(value + 8, &life, sizeof life)) {
                *sum = CoopDbno::LifeStep(a, life, *sum);
            }
        }
        *sum = CoopLocalGame::LifeStep(a, *sum);   // (local co-op: an extra player's last heart, coop_local_moments.h)
        return 1;
    }
    default:
        return 0;  // (a newer Hookshot's event this module does not know)
    }
}

WorldLevel WorldHooks() {
    return WorldLevel{g_world_version.load(), g_world_wraps.load()};
}

bool HasWrap(std::uint32_t id) {
    return id < 64 && (g_world_wraps.load() >> id & 1) != 0;
}

// The wrapped game functions (patch 0005, nx2/coop_world_wraps.py). The game's function always runs (0 at phase 0).
int Wrap(std::uint32_t id, int phase, std::uint64_t* x, void* /*ctx*/) {
    {   // (LICHII_COOP_DEBUG_LOCAL=1, research: each wrap id's first call, and whether co-op was on)
        static const bool debug = EnvOn("LICHII_COOP_DEBUG_LOCAL");
        static std::atomic<std::uint64_t> seen{0};
        if (debug && id < 64 && phase == 0 && (seen.fetch_or(1ull << id) & (1ull << id)) == 0) {
            LOG_INFO(Core, "coop: debug: wrap {} first called (co-op {})", id, g_on ? "on" : "off");
        }
    }
    if (!g_on || x == nullptr) {
        return 0;
    }
    if (id == 70 && phase == 0 && x[8] == 0x82c452a0) {
        static const bool enabled = Env("LICHII_COOP_LOCAL_HEART_CREDIT") != "0";
        if (!enabled) return 0;
        const auto target = CoopLocalHeartCredit::Native().Target(
            x[0], CoopLocalPickup::NowMs(), CoopLocalHeartFx::Probe(), CoopRuntime::Read);
        if (EnvOn("LICHII_COOP_QA_POSITIONS"))
            LOG_INFO(Core, "coop: QA ground heart native component {:#x}, redirect {:#x}", x[0], target);
        if (!target) return 0;
        x[0] = target;
        return 1;
    }
    // Private seat-camera query. No shared camera is modified.
    if (id == 69 && phase == 1 && x[8] == 0x82bafb18) {
        static const bool enabled = [] {
            const auto* flag = std::getenv("LICHII_COOP_LOCAL_SEAT_CAMERA");
            return !flag || std::strcmp(flag, "0") != 0;
        }();
        if (!enabled || !CoopLocalShotAim::TheSwitches().shot_aim || !CoopLocalHookAimGame::TheBoard().AnySeat())
            return 0;
        const auto seats = CoopLocalHookAimGame::TheBoard().Seats();
        const auto now = CoopLocalHookAim::NowMs();
        const auto choice = CoopLocalShotAim::SelectSeatCamera(
            [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); }, x[1], seats, now);
        const auto& [actor, view] = seats[0];
        static std::atomic<unsigned> count{0};
        static const bool trace_camera = EnvOn("LICHII_COOP_QA_SEAT_CAMERA");
        if (trace_camera && count.fetch_add(1) < 60) {
            LOG_INFO(Core, "coop: QA seat camera: {} owner {:#x} piece {} P2 {:#x} at {} view {} eye {},{},{} target {},{},{}",
                     choice.reason, choice.owner.player, choice.piece, actor, now, view.at_ms, view.eye[0], view.eye[1],
                     view.eye[2], view.target[0], view.target[1], view.target[2]);
        }
        if (!choice.selected) {
            CoopLocalShotAim::TheRunner().CompetingCamera(now);
            return 0;
        }
        const std::array<CoopLocalShotAim::Vec3, 2> camera{view.eye, view.target};
        static_assert(sizeof camera == 24);
        std::memcpy(x + 4, camera.data(), sizeof camera);
        CoopLocalShotAim::TheRunner().NoteSeatCamera(actor, now, view, choice.feet);
        return 1;
    }
    if (id == CoopLocalHookAim::kWrapAimInfo)   // (rc2r1-hookshot, B110: Hookshot patch 0119; coop_local_hook_aim.h)
        return CoopLocalHookAimGame::Wrap(
            phase, x, [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); },
            [](std::uint64_t a, const void* in, std::size_t n) { return CoopRuntime::Write(a, in, n); }, CoopRuntime::MainBase(),
            [](const std::string& line) { LOG_INFO(Core, "coop: {}", line); });
    if (id == 66) {   // (patch 0023, v4 wrap 66) the game's physics pose copy: an other-model puppet's pose goes back on after it
        thread_local std::uint64_t object = 0;
        thread_local int first = 0, end = 0;
        if (phase == 0) {
            object = x[0];
            first = static_cast<int>(static_cast<std::int32_t>(x[1]));
            end = static_cast<int>(static_cast<std::int32_t>(x[2]));
            // (before the update builds the world matrices from the locals: the drawn pose, and the cloth after it,
            // are the copied one; the physics' own pose was put on the locals before this)
            CoopPose::AfterSkeletonCopy(
                object, first, end, [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); },
                [](std::uint64_t a, const void* in, std::size_t n) { return CoopRuntime::Write(a, in, n); });
        } else if (object != 0) {
            CoopPose::AfterSkeletonUpdate(object, first, end,
                                          [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); });
            CoopPose::AfterSkeletonCopy(
                std::exchange(object, 0), first, end,
                [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); },
                [](std::uint64_t a, const void* in, std::size_t n) { return CoopRuntime::Write(a, in, n); });
        }
        return 0;
    }
    if (id == CoopPlayerInput::kWrapButtons || id == CoopPlayerInput::kWrapSticks ||
        id == CoopPlayerInput::kWrapInputOff || id == CoopPlayerInput::kWrapControllerGet ||
        id == CoopLocalInput::kWrapNodeIndexed || id == CoopLocalInput::kWrapNodeFirst) {
        // Local co-op: an extra player's Player reads its own controller. (native-puppets-b2's remote input, once
        // wired, is a second handler of these ids: both must run, and either may take phase 0.)
        return CoopLocalGame::Wrap(id, phase, x);
    }
    if (id == HOS_COOP_WRAP_SOUND_EMIT) {
        thread_local CoopLocalAudio::Board::SwapGuard p2_audio_guard{};
        const auto sread = [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); };
        const auto swrite = [](std::uint64_t a, const void* in, std::size_t n) { return CoopRuntime::Write(a, in, n); };
        // A sound the game starts (patch 0014): kept when it is on our own Link (coop_link_sound.h). Reads only.
        if (phase == 0) {
            static const bool trace_heal = [] {
                const char* enabled = std::getenv("LICHII_COOP_QA_POSITIONS");
                return enabled && *enabled == '1';
            }();
            auto& glow = CoopLocalHeartFx::Glow();
            if (glow.Pending() || trace_heal) {
                const auto key = CoopLinkSound::NameAt(x[1], sread);
                if (CoopLocalHeartFx::Route::Key(key)) {
                    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count();
                    const auto recipient = glow.Recipient(x[0], key, now, sread);
                    if (trace_heal) {
                        LOG_INFO(Core, "coop: QA recovery emit {} user {:#x} target {:#x} caller {:#x} at {} ms",
                                 key, x[0], recipient, x[30], now);
                    }
                    if (recipient) x[0] = recipient;
                }
            }
            CoopLinkSound::OnEmit(x[0], x[1], sread);
            // (local split: a voice key on a Saria seat's Player plays on her puppet instead, coop_local_saria.h; the
            // game is given a cell with no asset, its own "not found" path)
            if (const std::uint64_t cell = CoopLocalSaria::TheVoice().OnEmit(x[0], x[1], sread)) {
                x[1] = cell;
            } else if (CoopLocalVoice2::Enabled() && CoopLocalVoice2::The().Matches(x[0])) {
                const auto key = CoopLinkSound::NameAt(x[1], sread);
                if (CoopLocalSaria::IsVoiceKey(key)) {
                    const auto alt = CoopLocalVoice2::The().Copy(x[0], x[1], sread, swrite);
                    if (trace_heal) LOG_INFO(Core, "coop: QA second Link voice {} isolated {}", key, alt != 0);
                    if (alt) x[1] = alt;
                }
            }
        }
        CoopLocalAudio::The().OnSoundEmit(phase, x[0], x[1], sread, swrite, p2_audio_guard,
                                          [](const std::string& l) { LOG_INFO(Core, "coop: {}", l); });
        return 0;
    }
    if (id == HOS_COOP_WRAP_EQUIP_BY_NAME) {
        // The pouch's equip by name (coop_unequip.h): read only, the game's call always runs. Off, or not the pause
        // page's call in local split: returns at once.
        if (phase == 0) {
            CoopUnequip::OnEquipByName(x[1], x[30], CoopRuntime::MainBase(), [](std::uint64_t a, void* out, std::size_t n) {
                return CoopRuntime::Read(a, out, n);
            });
        }
        return 0;
    }
    if (id == HOS_COOP_WRAP_EVENT_REQUEST) {
        // The game asks for an event: its name at the request (phase 0: x1 is the request), whether the manager took
        // it after the game's function (phase 1: x0). Both on the same game thread, one after the other.
        thread_local char name[sizeof(CoopLiveEvents::GameRequest::name)];
        thread_local bool named = false;
        thread_local CoopLocalVoidOut::Decision voidout{};
        thread_local CoopLocalVoidOut::Links links{};
        thread_local CoopLocalHeartFx::Contact heart{};
        if (phase == 0) {
            heart = {};
            std::uint64_t text = 0;
            named = x[1] != 0 && CoopRuntime::Read(x[1] + CoopLiveEvents::addr::kArgName, &text, sizeof text) &&
                    text != 0 && CoopRuntime::Read(text, name, sizeof name - 1);
            name[sizeof name - 1] = 0;
            // Ground pickups can put the native item camera on a different player.
            // Read the requested item before the event manager consumes its arguments.
            static const bool trace_item = Env("LICHII_COOP_QA_POSITIONS") == "1";
            static const bool item_camera = Env("LICHII_COOP_LOCAL_HEART_CAMERA") != "0";
            if (named && (trace_item || CoopLocalVoidOut::TheGate().Split()) && std::strcmp(name, "Dm_SY_Get") == 0) {
                namespace e = CoopLiveEvents::addr;
                std::uint64_t entries = 0;
                std::uint32_t count = 0, capacity = 0;
                if (CoopRuntime::Read(x[1] + e::kArgEntries, &entries, sizeof entries) && entries &&
                    CoopRuntime::Read(x[1] + e::kArgCount, &count, sizeof count) &&
                    CoopRuntime::Read(x[1] + e::kArgCapacity, &capacity, sizeof capacity) && count <= capacity && count <= 32) {
                    for (std::uint32_t i = 0; i < count; ++i) {
                        const auto entry = entries + i * e::kArgEntrySize;
                        std::uint64_t key = 0, value = 0;
                        std::uint32_t type = 0;
                        char field[sizeof("ActorName")]{}, actor[96]{};
                        if (CoopRuntime::Read(entry + e::kEntryType, &type, sizeof type) && type == e::kTypeString &&
                            CoopRuntime::Read(entry + e::kEntryName, &key, sizeof key) && key &&
                            CoopRuntime::Read(key, field, sizeof field) && std::memcmp(field, "ActorName", sizeof field) == 0 &&
                            CoopRuntime::Read(entry + e::kEntryValue, &value, sizeof value) && value &&
                            CoopRuntime::Read(value, actor, sizeof actor - 1)) {
                            if (trace_item) LOG_INFO(Core, "coop: QA item presentation requests ActorName {}", actor);
                            if (std::strcmp(actor, "Obj_Heart") == 0 && CoopLocalVoidOut::TheGate().Split())
                                heart = CoopLocalHeartFx::Probe().Sample(CoopLocalPickup::NowMs(), CoopRuntime::Read);
                            // Use the same authored flow the game uses when its player camera is
                            // obstructed. Keep the original request classification for reunion and credit.
                            if (item_camera && heart.seat == 1) {
                                constexpr char replacement[] = "Dm_SY_Get_WithoutPlayer";
                                std::uint32_t capacity = 0;
                                if (text > x[1] && text - x[1] <= e::kArgSize - sizeof replacement &&
                                    CoopRuntime::Read(x[1] + e::kArgNameCap, &capacity, sizeof capacity) &&
                                    capacity >= sizeof replacement && CoopRuntime::Write(text, replacement, sizeof replacement))
                                    LOG_INFO(Core, "coop: using the item camera for player 2's isolated recovery tutorial");
                            }
                            break;
                        }
                    }
                }
            }
            // (rc2-auto-25, coop_local_voidout.h, through coop_local_game.h) split screen: an extra player's void-out
            // request is refused (the manager's "not taken"), so it does not take player 1 and the whole game back;
            // that player alone hides and comes back beside player 1. Only armed by the calc thread while split.
            // A split-screen transition can name its starter in these same link words.
            const bool want_links = CoopLocalTransition::Enabled() ||
                                    (CoopLocalVoidOut::Watched(name) && CoopLocalVoidOut::WantLinks(CoopLocalVoidOut::TheSwitches()));
            links = {};
            if (named && CoopLocalVoidOut::TheGate().Split() && want_links &&
                !CoopRuntime::Read(x[1] + CoopLocalVoidOut::kArgLinks, links.data(), sizeof links))
                links = {};
            voidout = named ? CoopLocalVoidOut::TheGate().OnRequest(name, links, CoopLocalVoidOut::NowMs())
                            : CoopLocalVoidOut::Decision{};
            if (voidout.verdict == CoopLocalVoidOut::Verdict::refuse) {
                x[0] = 0;
                return 1;
            }
        } else if (named) {
            named = false;
            CoopLiveEvents::TheGameRequests().Push(name, x[0] != 0);
            if (x[0] != 0 && !CoopLocalItemEvent::Auxiliary(name)) CoopLocalTalkHalf::The().NoteEvent(name);
            if (x[0] != 0 && CoopLocalVoidOut::TheGate().Split() &&
                (CoopLocalTransition::Enabled() || CoopLocalItemEvent::RetainsPlayers(name)))
                CoopLocalTransition::Requests().Accepted(name, links, CoopLocalVoidOut::NowMs(), std::move(heart));
            CoopLocalVoidOut::TheGate().Note(name, x[0] != 0, voidout, links, CoopLocalVoidOut::NowMs());
            voidout = {}, links = {};
        }
        return 0;
    }
    if (id == HOS_COOP_WRAP_BRAIN_VERB && phase == 0) {
        // Native boss sync: a boss's brain verb change (x0 BSA, w1 verb, w2 force). A copy's own is skipped
        // once the owner's verbs have come (1: the game's function does not run; x0 0 as a defined result, though
        // no caller reads one).
        if (!CoopBossNative::TheTable().OnBrainVerb(x[0], static_cast<std::int32_t>(x[1]), (x[2] & 1) != 0,
                                                    t_own_call)) {
            return 0;
        }
        x[0] = 0;
        return 1;
    }
    if (id == HOS_COOP_WRAP_ACTION_VERB && phase == 0) {
        // Native boss sync: a boss's action verb request (x0 BSA, x1 the request in guest memory).
        CoopBossNative::Table& t = CoopBossNative::TheTable();
        if (!t.ActionsOn() || x[1] == 0) {
            return 0;
        }
        CoopBossNative::Request r{};
        if (!CoopRuntime::Read(x[1], r.data(), r.size())) {
            return 0;
        }
        if (!t.OnActionVerb(x[0], r, (x[2] & 1) != 0, t_own_call)) {
            return 0;
        }
        // Skipped: the result its callers pass up is what the game gives for a request it took (0, its main path
        // main+0xc10f4; 2 and 3 are its refusals), so the asking node goes on as after its own request.
        x[0] = CoopBossNative::addr::kActionTaken;
        return 1;
    }
    if (id == HOS_COOP_WRAP_TIME_SET && phase == 0) {
        // The game's own time change, with its exact time: the time sync's jump (coop_time_sync.h, GameSet).
        CoopTime::OnGameSet(static_cast<std::uint32_t>(x[1]), static_cast<std::uint32_t>(x[2]),
                            static_cast<std::int32_t>(x[3]));
        return 0;
    }
    if (id == HOS_COOP_WRAP_FLAG_APPLY && phase == 0) {
        // The writes the game is about to apply, read from its queues (x0 = the manager): the flag watcher's events.
        CoopHook::EmulatorMemory memory(g_system.ApplicationMemory(), CoopRuntime::MainBase());
        static const bool qa_life = Env("LICHII_COOP_QA_POSITIONS") == "1";
        const auto* game = CoopLocalGame::Installed();
        CoopLocalLifeCopy::Probe probe;
        const bool corrected_life = game &&
            CoopLocalLifeCopy::BeforeApply(memory, x[0], game->Players(), qa_life ? &probe : nullptr);
        if (corrected_life) {
            static std::atomic<unsigned> corrected{0};
            if (corrected.fetch_add(1, std::memory_order_relaxed) < 5)
                LOG_INFO(Core, "coop: local co-op: kept player 1 life in the native HUD and save copy");
        }
        if (qa_life && game && game->Players().ActorOf(1)) {
            // Bound normal samples and misses separately so a long period
            // of equal health does not hide the first divergent write.
            static std::atomic<unsigned> samples{0}, misses{0};
            const int visible = coop::host::GameFlags(memory).get_int(CoopLocalLifeCopy::kLife).value_or(-1);
            const bool miss = probe.first > 0 && probe.first != probe.second && visible == probe.second;
            if (samples.fetch_add(1, std::memory_order_relaxed) % 300 == 0 ||
                (miss && misses.fetch_add(1, std::memory_order_relaxed) < 16)) {
                int count = 0, oldest = -1, newest = -1;
                coop::host::queued_flag_writes(memory, x[0], [&](const coop::host::GameFlagWrite& entry) {
                    if (entry.type != coop::host::GameFlagType::int32 || entry.id != CoopLocalLifeCopy::kLife) return;
                    newest = static_cast<int>(entry.value);
                    if (!count++) oldest = newest;
                });
                LOG_INFO(Core, "coop: QA life copy: {} P1 {} P2 {} visible {} manager {} Int word {:#x} writes {} first {} last {}",
                         corrected_life ? "corrected" : probe.state, probe.first, probe.second, visible,
                         coop::host::GameFlags::manager_address(memory) == x[0],
                         coop::host::read_u32(memory, x[0] + 0x100).value_or(0), count, oldest, newest);
            }
        }
        CoopFlagNative::OnApply(memory, x[0]);
        // First proof: how often the game applies its queued flag writes (one line at the first, then every 10 s).
        static std::atomic<std::uint64_t> runs{0};
        static std::atomic<std::int64_t> said_ms{0};
        const std::uint64_t n = runs.fetch_add(1, std::memory_order_relaxed) + 1;
        const std::int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count();
        std::int64_t last = said_ms.load(std::memory_order_relaxed);
        if ((n == 1 || now - last >= 10'000) && said_ms.compare_exchange_strong(last, now)) {
            LOG_INFO(Core, "coop: world wraps: the game's flag applier ran {} times so far (x0 {:#x})", n, x[0]);
        }
    }
    return 0;
}

// The AI hold (native-plan row 6): a held component's calc bits become
// (bits & and) | or, from the set the Objects step published in our own
// memory (CoopHold::TheHostTable; no guest table at main+0x3c46400).
std::uint32_t Hold(std::uint64_t component, std::uint32_t bits) {
    if (!g_hold || component == 0) {
        return bits;
    }
    return CoopHold::TheHostTable().Apply(component, bits);
}

void Stop() {
    CoopModsRuntime::Stop();
    HostMenu().Leave();  // our own server goes after our own client
    CoopHold::TheHostTable().Clear();  // (no copy stays held once co-op is off)
    CoopLocalViewRestore::The().Clear();
    if (g_on) {
        CoopLocalViews::Shutdown();   // (any thread: a stop flag and the stage file's clean end, nothing else)
        g_on = false;
        CoopLook::StopModule();
        CoopHook::Shutdown();
    }
}

void NoGameLook() {
    g_look_state = kLookOff;
}

void NoteDrawn(const HosCoopDraw& d) {
    g_drawn_w = d.width;
    g_drawn_h = d.height;
    CoopLocalViews::NoteOutput(d.width, d.height);
}

void DrawWithLook(const HosCoopDraw& d) {
    NoteDrawn(d);
    if (g_look_state.load() == kLookNotYet) {
        if (d.font && d.use_font && d.image && d.draw_image) {
            LoadLook(d);
        } else {
            g_look_state = kLookOff;
        }
    }
    CoopDraw::Draw(d, DrawScene(), g_look_state.load() == kLookOn ? g_look : CoopDraw::Look{});
    // Split screen: player 2's HUD in its view (coop_local_hud_draw.h; LICHII_COOP_LOCAL_P2HUD=0: none).
    CoopLocalHudDraw::Draw(d, g_look_state.load() == kLookOn ? g_look : CoopDraw::Look{}, CoopRuntime::MainBase(),
                           [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); });
    // Split screen: a local Saria's own Ocarina: its staff, notes and prompt in her half (coop_local_ocarina_self_draw.h).
    CoopLocalOcarinaSelfDraw::Draw(d, g_look_state.load() == kLookOn ? g_look : CoopDraw::Look{}, CoopRuntime::MainBase(),
                                   [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); });
    // The character selector and the title's Co-op badge (coop_charselect_live.h), over everything.
    CoopCharSelectLive::Draw(d, g_look_state.load() == kLookOn ? g_look : CoopDraw::Look{});
}

// Local co-op's research probe (coop_local_probe.h, LICHII_COOP_LOCAL_PROBE=1): the renderer's layers and the
// controller manager, logged every 10 s, five times. Reads only.
void LocalProbe() {
    static const bool wanted = [] {
        const char* v = std::getenv("LICHII_COOP_LOCAL_PROBE");
        return v != nullptr && *v != 0 && std::strcmp(v, "0") != 0;
    }();
    static int said = 0;
    static std::chrono::steady_clock::time_point next{};
    const auto now = std::chrono::steady_clock::now();
    if (!wanted || said >= 5 || now < next) return;
    next = now + std::chrono::seconds(10);
    said++;
    const CoopLocalProbe::ReadFn read = [](std::uint64_t a, void* out, std::size_t n) {
        return CoopRuntime::Read(a, out, n);
    };
    for (const auto lines : {&CoopLocalProbe::Layers, &CoopLocalProbe::Controllers})
        for (const std::string& line : (*lines)(read, CoopRuntime::MainBase()))
            LOG_INFO(Core, "coop: local probe {}: {}", said, line);
}

// Split screen, player 2's own camera (coop_local_cam2.h): made on the calc thread for the second layer's camera, given to
// hos_coop_view2 and hos_coop_local_view_layout. Only with the layer research (LICHII_COOP_LOCAL_LAYER=1).
CoopLocalCam2::Board& Cam2Board() {
    static CoopLocalCam2::Board board{CoopLocalCam2::Switches::FromEnv()};
    return board;
}
std::atomic<double> g_game_cam_yaw{0.0};
std::atomic<bool> g_game_cam_seen{false};
// (p1camlock research, LICHII_COOP_DEBUG_P1CAM=1: log lines only) The game camera's own eye and target as hos_coop_view
// got them (before any answer), and how many builds it answered.
struct P1CamDiag {
    std::mutex mu;
    double eye[3]{}, target[3]{};
    std::atomic<std::uint64_t> calls{0}, answered{0};
};
P1CamDiag& P1Diag() {
    static P1CamDiag d;
    return d;
}
bool P1DiagOn() {
    static const bool on = [] {
        const char* v = std::getenv("LICHII_COOP_DEBUG_P1CAM");
        return v != nullptr && std::string_view(v) == "1";
    }();
    return on;
}
// (rc2ui-aim) Guest reads and writes for coop_local_aim_game.h, and whose gameplay build the ratio hook is in: the
// feed's note (the unsqueezed route), else the squeezed alternate frames' turn (AltView, the same thread, just before).
const CoopLocalAimGame::ReadFn& AimRead() {
    static const CoopLocalAimGame::ReadFn read = [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); };
    return read;
}
thread_local int t_alt_build_player = -1;
int AimBuildPlayer() {
    if (const CoopLocalCamFeed::BuildNote* n = CoopLocalCamFeed::TheFeed().Current(); n != nullptr && n->player >= 0) return n->player;
    return t_alt_build_player;
}
// (rc2r1-shield, ledger B092; coop_local_cam2_see.h, LICHII_COOP_LOCAL_CAM2_LOCK_SEE=0 off) While player 2 frames its own
// Z-target, the look-at point stays where the centre ray crosses her body, so the depth probe (the centre of her part)
// reads her or what hides her and the pull-in works during a lock too.
// (item-shield, v3.1) `frame_mix`: the driver's framing (Driver::FrameMix), so the rule also eases out with the framing
// after the lock ends (no jump of the look-at point on the frame the lock ends). Never while her aim view is mixed in
// (rc2ui-aim: that look is hers to aim with). Returns the look-at point the driver made, when the rule moved it: her
// hookshot's aim (rc2r1-hookshot, SetHer) keeps the driver's way, so B092 changes only her picture, never her aim.
std::optional<CoopLocalCam2::Vec3> LocalCam2See(const CoopLocalCam2::In& in, CoopLocalCam2::Out& out, double frame_mix) {
    if (!out.look) return std::nullopt;
    if (const CoopLocalAimGame::State& aim = CoopLocalAimGame::St(); aim.look && aim.look_mix > 0.0) return std::nullopt;
    const CoopLocalCam2See::Switches& sw = CoopLocalCam2See::TheSwitches();
    const CoopLocalCam2See::Result r = CoopLocalCam2See::Keep(sw, CoopLocalCam2See::Framing(in.lock.has_value(), frame_mix),
                                                              out.look->eye, out.look->target, in.feet, in.adult);
    if (!r.acted) return std::nullopt;
    const CoopLocalCam2::Vec3 framed = out.look->target;
    out.look->target = r.aim;
    static CoopLocalCam2See::Say say;
    static const auto t0 = std::chrono::steady_clock::now();
    if (say.Due(sw, r, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()))
        LOG_INFO(Core, "{}", CoopLocalCam2See::Line(r, in.adult));
    return framed;
}
// The calc thread, each frame of the layer research: player 2's eye and target for the layer's camera, or none (the
// research camera then). `camera`: the layer's (0 before it is made); `slot`: its scene renderer slot (Attach).
std::optional<std::pair<CoopLocalLayer::Vec3, CoopLocalLayer::Vec3>> LocalCam2Step(std::uint64_t camera, int slot) {
    static CoopLocalCam2::Driver driver{CoopLocalCam2::Switches::FromEnv()};
    static bool said = false;
    if (!said) {
        said = true;
        const auto& w = driver.Sw();
        LOG_INFO(Core, "coop: local co-op: player 2's camera: {}, view2 {}, layout {}, its stick {}, walk turn {} (sign {}), "
                       "distance {} m",
                 w.cam ? "its own (FollowCam)" : "OFF (LICHII_COOP_LOCAL_CAM2=0: the research camera)", w.view2 ? "on" : "off",
                 w.layout ? "on" : "off", w.stick ? "on" : "off", w.turn ? "on" : "off", w.turn_sign, w.distance);
    }
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    CoopLocalCam2::In in;
    std::uint64_t actor = 0;
    if (game != nullptr && camera != 0 && slot >= 0)
        for (const CoopLocalGame::SeatNow& seat : game->Seats())
            if (seat.player == 1) actor = seat.actor;
    if (actor != 0) {
        std::array<float, 3> feet{};
        if (CoopRuntime::Read(actor + CoopNativePlayer::addr::kActorPosition, feet.data(), sizeof feet) &&
            std::isfinite(feet[0] + feet[1] + feet[2]))
            in.feet = CoopLocalCam2::Vec3{feet[0], feet[1], feet[2]};
        in.adult = game->FirstAdult();
        std::uint64_t buttons = 0;
        std::array<std::int32_t, 4> stick{};
        if (game->ReadPad(1, &buttons, stick.data())) in.sticks = stick, in.buttons = buttons;
    }
    if (g_game_cam_seen.load(std::memory_order_relaxed)) in.game_yaw = g_game_cam_yaw.load(std::memory_order_relaxed);
    static auto last = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    in.dt = std::chrono::duration<double>(now - last).count();
    last = now;
    CoopLocalFairyAim::BeforeCamera(1, in);   // (its own Z-target: the camera frames it; coop_local_fairy_aim.h)
    CoopLocalAimGame::BeforeCamera(1, actor, AimRead(), in);   // (rc2ui-aim: her aim view; coop_local_aim.h)
    CoopLocalCam2::Out out = driver.Step(in);
    const std::optional<CoopLocalCam2::Vec3> see_framed = LocalCam2See(in, out, driver.FrameMix());   // (rc2r1-shield, B092)
    CoopLocalAimGame::AfterCamera(1, out);
    CoopLocalHookAimGame::TheBoard().SetHer(1, actor, out.look ? out.look->eye.data() : nullptr,
                                            out.look ? (see_framed ? see_framed->data() : out.look->target.data()) : nullptr);   // (rc2r1-hookshot; item-shield: the driver's look-at, B092 never bends her aim)
    CoopLocalFairyAim::AfterCamera(1, out);
    if (game != nullptr) game->Pads().SetTurn(1, out.look ? out.turn : 0.0f);
    Cam2Board().Publish(camera, out.look, game != nullptr && game->SplitNow());
    if (game == nullptr || !game->Alt())   // (the view manager's feed; with alternate frames on, LocalAltStep feeds it)
        CoopLocalViews::PublishP2(out.look ? out.look->eye.data() : nullptr, out.look ? out.look->target.data() : nullptr, out.restarted);
    if (out.look && CoopLocalMapMarks::CamsWantedNow())   // (rc2ui-hud2; review S4: only for a cone that may be drawn)
        CoopLocalMapMarks::TheCams().Set(1, CoopLocalSplit::YawOf(out.look->eye, out.look->target));
    static auto next = now + std::chrono::seconds(10);
    static int reports = 0;
    if (out.look && now >= next && reports < 30) {
        next = now + std::chrono::seconds(10);
        reports++;
        const auto calls = Cam2Board().Take();
        int layout[2] = {1, 0};
        Cam2Board().Layout(layout);
        const auto p1 = CoopLocalGame::FirstLink();
        if (reports <= 2) {
            std::string seen;
            for (const std::uint64_t v : Cam2Board().Seen())
                if (v != 0) seen += fmt::format(" {:#x}", v);
            LOG_INFO(Core, "coop: local co-op: player 2's camera: the other views hos_coop_view2 saw:{}", seen);
        }
        LOG_INFO(Core, "coop: local co-op: player 2's camera: its Link {:#x} at {:.2f} {:.2f} {:.2f}, player 1 at {:.2f} {:.2f} "
                       "{:.2f}, game camera yaw {:.2f}", actor, in.feet ? (*in.feet)[0] : 0.0, in.feet ? (*in.feet)[1] : 0.0,
                 in.feet ? (*in.feet)[2] : 0.0, p1 ? (*p1)[0] : 0.0f, p1 ? (*p1)[1] : 0.0f, p1 ? (*p1)[2] : 0.0f,
                 in.game_yaw.value_or(99.0));
        LOG_INFO(Core, "coop: local co-op: player 2's camera: eye {:.2f} {:.2f} {:.2f}, target {:.2f} {:.2f} {:.2f}, walk turn "
                       "{:.2f} rad; hos_coop_view2 calls in 10 s: {} for its camera {:#x}, {} for other views; layout {} views",
                 out.look->eye[0], out.look->eye[1], out.look->eye[2], out.look->target[0], out.look->target[1],
                 out.look->target[2], out.turn, calls[0], camera, calls[1], layout[0]);
    }
    if (!out.look) return std::nullopt;
    return std::make_pair(CoopLocalLayer::Vec3{out.look->eye[0], out.look->eye[1], out.look->eye[2]},
                          CoopLocalLayer::Vec3{out.look->target[0], out.look->target[1], out.look->target[2]});
}

// Split screen by alternate frames (LICHII_COOP_LOCAL_ALT=1, or unset with RX_VK_SPLIT_POC=1: coop_local_split.h AltFrom,
// AltParity): player 2's FollowCam stepped every frame on the calc thread with player 2's seat actor (no second layer needed); hos_coop_view
// answers it on every other gameplay view build while the picture is split. Needs the views' shift on (patch 0026,
// LICHII_COOP_LOCAL_SHIFT unset) and the Longshot POC renderer (RX_VK_SPLIT_POC=1, Upscaler Off).
struct AltCam {
    std::mutex mu;
    std::optional<CoopLocalCam2::Look> look;
    std::atomic<std::uint64_t> builds{0}, p2_builds{0};
};
AltCam& Alt() {
    static AltCam alt;
    return alt;
}
void LocalAltStep() {
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (game == nullptr || !game->Alt()) return;
    if (!game->HasSeats()) {
        CoopLocalViewRestore::The().Clear();
    }
    static CoopLocalCam2::Driver driver{CoopLocalCam2::Switches::FromEnv()};
    static CoopLocalCam2Tight::Guard& guard = CoopLocalCam2Tight::TheGuard();
    static CoopLocalCam2Start::Facing start_facing;
    static bool start_locked = false;
    static bool said = false;
    if (!said) {
        said = true;
        const auto& sw = driver.Sw();
        const auto& ts = guard.Sw();
        const auto& ss = start_facing.Sw();
        LOG_INFO(Core, "coop: local co-op: split by alternate frames {}: player 2's camera on every other gameplay view "
                       "while split, full_rom {} (child {:.1f} m / adult {:.1f} m, clear {:.1f} m, invert_y {}), "
                       "floor {}, start behind her {}, tight {} (min {:.2f} m), view_restore {}, live_turn {}",
                 CoopLocalSplit::AltText(game->AltReason()), sw.full_rom ? "on" : "OFF", sw.distance, sw.distance_adult,
                 sw.clear, sw.invert_y ? "on" : "off", sw.floor ? "on" : "OFF", ss.start ? "on" : "OFF",
                 guard.On() ? "on" : "OFF", ts.min_dist, CoopLocalViewRestore::The().Switch().restore ? "on" : "OFF",
                 CoopLocalViewRestore::The().Switch().live_turn ? "on" : "OFF");
    }
    CoopLocalCam2::In in;
    std::uint64_t actor = 0;
    for (const CoopLocalGame::SeatNow& seat : game->Seats())
        if (seat.player == 1) actor = seat.actor;
    std::uint64_t cam_actor = actor;
    const bool tandem_riding = actor != 0 && CoopLocalTandem::The().Riding(1);
    const CoopLocalTandem::Snapshot tandem_snap = tandem_riding ? CoopLocalTandem::The().Snap() : CoopLocalTandem::Snapshot{};
    if (tandem_riding && tandem_snap.p1_actor != 0) cam_actor = tandem_snap.p1_actor;
    if (actor != 0) {
        std::array<float, 3> feet{};
        if (tandem_riding) {
            std::array<float, 3> p1_pos{};
            CoopLocalTandem::Mat3 p1_rows{};
            if (cam_actor != 0 &&
                CoopRuntime::Read(cam_actor + CoopNativePlayer::addr::kActorPosition, p1_pos.data(), sizeof p1_pos) &&
                CoopRuntime::Read(cam_actor + CoopLocalCam2Start::kActorRotation, p1_rows.data(), sizeof p1_rows) &&
                std::isfinite(p1_pos[0] + p1_pos[1] + p1_pos[2])) {
                const auto& tsw = CoopLocalTandem::TheSwitches();
                const auto sad = CoopLocalTandem::SaddleOffset(p1_pos, p1_rows, tsw.seat_back, tsw.seat_up);
                // Frame Epona + both riders centered in P2's half (saddle origin is already ~1.3m above ground).
                in.feet = CoopLocalCam2::Vec3{sad[0], sad[1] - 0.55f, sad[2]};
            } else {
                in.feet = CoopLocalCam2::Vec3{tandem_snap.saddle_pos[0], tandem_snap.saddle_pos[1] - 0.55f,
                                              tandem_snap.saddle_pos[2]};
            }
        } else if (CoopRuntime::Read(actor + CoopNativePlayer::addr::kActorPosition, feet.data(), sizeof feet) &&
                   std::isfinite(feet[0] + feet[1] + feet[2])) {
            in.feet = CoopLocalCam2::Vec3{feet[0], feet[1], feet[2]};
        }
        in.adult = game->FirstAdult();
        // Do not let character-selector navigation spin player 2's camera.
        if (!CoopCharacter::Picking(1)) {
            std::uint64_t buttons = 0;
            std::array<std::int32_t, 4> stick{};
            if (game->ReadPad(1, &buttons, stick.data())) in.sticks = stick, in.buttons = buttons;
        }
    }
    in.other = CoopLocalCam2Tight::As(game->FirstLink());
    // (p1camlock: while the picture is whole, a menu or the pause, player 2's right stick is the menu's, not its
    // camera's; coop_local_p1cam.h, LICHII_COOP_LOCAL_CAM2_MENU_HOLD=0 off)
    static const CoopLocalP1Cam::Switches p1cam_sw = CoopLocalP1Cam::Switches::FromEnv();
    static int held_said = 0;
    if (CoopLocalP1Cam::HoldWhileWhole(p1cam_sw, game->SplitNow(), in.sticks, in.buttons) && held_said < 20) {
        held_said++;
        LOG_INFO(Core, "coop: local co-op: player 2's right stick is the menu's now, not its camera's (the picture is whole)");
    }
    if (g_game_cam_seen.load(std::memory_order_relaxed)) in.game_yaw = g_game_cam_yaw.load(std::memory_order_relaxed);
    // (RC3.0.2) Poll Longshot's camera_speed and disable_camera_centering once per second so player 2 matches player 1.
    static auto last = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    in.dt = std::chrono::duration<double>(now - last).count();
    last = now;
    if (driver.Sw().settings && CoopLongshotSettings::Available()) {
        static auto next_poll = now - std::chrono::seconds(2);
        static double cached_speed = 1.0;
        static bool cached_auto_center = true;
        if (now >= next_poll) {
            next_poll = now + std::chrono::seconds(1);
            for (const CoopLongshotSettings::Setting& s : CoopLongshotSettings::All()) {
                if (s.key == "camera_speed" && s.value > 0) cached_speed = std::clamp(s.value / 100.0, 0.2, 3.0);
                else if (s.key == "disable_camera_centering") cached_auto_center = (s.value == 0);
            }
        }
        in.speed_scale = cached_speed;
        in.auto_center = cached_auto_center;
    }
    // (rc2-auto-15, B078) Player 2's real facing (actor+0x328): starts behind her and gives ZL accurate facing.
    {
        std::optional<CoopLocalCam2Start::Rows> rows;
        CoopLocalCam2Start::Rows r{};
        if (cam_actor != 0 && CoopRuntime::Read(cam_actor + CoopLocalCam2Start::kActorRotation, r.data(), sizeof r)) rows = r;
        in.own_yaw = start_facing.Step(in.feet, rows, !start_locked && (in.buttons & CoopLocalCam2::kButtonZl) == 0);
        in.settle_s = start_facing.Sw().settle_s;
        static int vote_said = 0;
        if (start_facing.DecidedNow() && vote_said < 20) {
            vote_said++;
            LOG_INFO(Core, "coop: local co-op: player 2's camera start: her facing read as {}", start_facing.VoteText());
        }
    }
    CoopLocalFairyAim::BeforeCamera(1, in);   // (its own Z-target: the camera frames it; coop_local_fairy_aim.h)
    CoopLocalAimGame::BeforeCamera(1, actor, AimRead(), in);   // (rc2ui-aim: her aim view; coop_local_aim.h)
    CoopLocalCam2::Out out = driver.Step(in);
    start_locked = in.lock.has_value();
    std::optional<CoopLocalCam2::Vec3> see_framed = LocalCam2See(in, out, driver.FrameMix());   // (rc2r1-shield, B092)
    CoopLocalAimGame::AfterCamera(1, out);   // (before the tight guard: keeps her aim view clear too)
    // (RC3.0.2) While AimCam is blended in, never pass a stale FollowCam see_framed target into HookAimGame::SetHer.
    if (CoopLocalAim::TheBoard().Get(1).mix > 0.0) see_framed.reset();
    else if (out.look && game->SplitNow()) {
        CoopLocalBossCamera::TheBoard().Apply(1, out.look->eye.data(), out.look->target.data(), false, now);
        if (guard.On() && guard.Sw().surfaces && !in.lock && !in.hold_yaw &&
            CoopLocalBossCamera::arena.load(std::memory_order_relaxed))
            CoopLocalCam2Tight::LowOrbit(out.look->eye, out.look->target);
    }
    double movement_yaw = out.look ? CoopLocalSplit::YawOf(out.look->eye, out.look->target) : 0.0;
    // (round M9 / rc2-auto-15 B076) Tight guard (default) or legacy pull-in when LICHII_COOP_LOCAL_CAM2_TIGHT=0.
    static CoopLocalCam2Pull::Pull pull{CoopLocalCam2Pull::Params::FromEnv()};
    static const bool pull_on = CoopLocalCam2Pull::On();
    static const bool tight_on = pull_on && guard.On();
    static const auto t0 = now;
    const double now_s = std::chrono::duration<double>(now - t0).count();
    if (out.restarted) pull.Reset(), guard.Reset();
    if (!out.look) guard.Reset();
    if (in.game_yaw) CoopLocalSpawn::TheYaw().Note(*in.game_yaw);
    if (tight_on && out.look) {
        const auto other = CoopLocalCam2Tight::As(game->FirstLink());
        if (const auto probe = CoopLocalCam2Pull::TheBoard().Take()) guard.Feed(*probe, now_s, other);
        if (const auto wide = CoopLocalCam2Tight::TheWideBoard().Take()) guard.FeedWide(*wide, now_s, other);
        const CoopLocalCam2::Vec3 driven = out.look->eye;
        out.look->eye = guard.Apply(driven, out.look->target, CoopLocalCam2Tight::BodyOf(in.feet, in.adult), in.dt, now_s, other,
                                    CoopLocalCam2Tight::OtherTop(game->FirstAdult()));
        if (const auto again = LocalCam2See(in, out, driver.FrameMix()); again && !see_framed) see_framed = again;
    } else if (pull_on && out.look) {
        if (const auto probe = CoopLocalCam2Pull::TheBoard().Take()) {
            std::optional<CoopLocalCam2::Look> shown;
            {
                std::lock_guard lk(Alt().mu);
                shown = Alt().look;
            }
            if (shown) pull.Feed(*probe, shown->eye, shown->target, now_s);
        }
        out.look->eye = pull.Apply(out.look->eye, out.look->target, in.dt, now_s);
        if (const auto again = LocalCam2See(in, out, driver.FrameMix()); again && !see_framed) see_framed = again;
    } else if (!out.look) {
        pull.Reset();
    }
    static CoopLocalCam2Tunnel::Camera tunnel;
    if (out.restarted || !out.look || !game->SplitNow()) tunnel.Reset();
    const bool crawling = actor && actor == CoopLocalCam2Tunnel::crawling_actor.load(std::memory_order_relaxed);
    if (out.look && game->SplitNow() && !tandem_riding && !in.hold_yaw && !in.lock &&
        tunnel.Apply(actor, crawling, in.feet, in.own_yaw, *out.look)) {
        see_framed.reset();
        movement_yaw = CoopLocalSplit::YawOf(out.look->eye, out.look->target);
    }
    static const bool trace_camera = [] {
        const char* value = std::getenv("LICHII_COOP_QA_POSITIONS");
        return value && std::string_view(value) == "1";
    }();
    static auto next_camera_sample = now;
    if (trace_camera && game->SplitNow() && out.look && in.feet && now >= next_camera_sample) {
        next_camera_sample = now + std::chrono::milliseconds(250);
        const auto& eye = out.look->eye;
        const auto& target = out.look->target;
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        LOG_INFO(Core, "coop: QA camera at {} ms: P2 feet {:.2f} {:.2f} {:.2f}, eye {:.2f} {:.2f} {:.2f}, "
                       "target {:.2f} {:.2f} {:.2f}, facing {:.3f}, crawl {}, hold {}, lock {}, walk yaw P1 {:.4f} P2 {:.4f}",
                 ms, (*in.feet)[0], (*in.feet)[1], (*in.feet)[2], eye[0], eye[1], eye[2],
                 target[0], target[1], target[2], in.own_yaw.value_or(99.), crawling,
                 static_cast<bool>(in.hold_yaw), in.lock.has_value(), in.game_yaw.value_or(99.), movement_yaw);
    }
    // (RC3.0.2) Recompute walk turn from the FINAL blended camera yaw (including AimCam) and zero when not split.
    const bool split_now = game->SplitNow();
    if (split_now && out.look && driver.Sw().turn && in.game_yaw) {
        out.turn = CoopLocalSplit::TurnFor(movement_yaw, *in.game_yaw, driver.Sw().turn_sign);
        game->Pads().SetTurn(1, out.turn);
        game->Pads().SetCameraYaws(1, movement_yaw, in.game_yaw, driver.Sw().turn_sign, true);
    } else {
        out.turn = 0.0f;
        game->Pads().SetTurn(1, 0.0f);
        game->Pads().SetCameraYaws(1, 0.0, in.game_yaw, driver.Sw().turn_sign, false);
    }
    CoopLocalFairyAim::AfterCamera(1, out);   // (as shown, after the pull-in: for the marker over its target)
    CoopLocalHookAimGame::TheBoard().SetHer(1, actor, out.look ? out.look->eye.data() : nullptr,
                                            out.look ? (see_framed ? see_framed->data() : out.look->target.data()) : nullptr);   // (rc2r1-hookshot: her camera as shown, for her hookshot's aim; item-shield: the driver's look-at, B092 never bends her aim)
    {
        std::lock_guard lk(Alt().mu);
        Alt().look = out.look;
    }
    CoopLocalViews::PublishP2(out.look ? out.look->eye.data() : nullptr, out.look ? out.look->target.data() : nullptr, out.restarted);
    if (out.look && CoopLocalMapMarks::CamsWantedNow())   // (rc2ui-hud2; review S4: only for a cone that may be drawn)
        CoopLocalMapMarks::TheCams().Set(1, CoopLocalSplit::YawOf(out.look->eye, out.look->target));
    {   // (p1camlock: a split the renderer did not take back, made again; coop_local_p1cam.h, LICHII_COOP_LOCAL_VIEW_WATCH=0 off)
        static CoopLocalP1Cam::Watch watch;
        // (rc2r1-quickswap S3: under a quick swap the game builds no gameplay view; no kick, a new 1.5 s after it)
        const bool qs_hold = CoopLocalQsPadSwap::The().HoldWatch();
        if (qs_hold) CoopLocalQsPadSwap::The().NoteHeldKick();
        const CoopLocalP1Cam::Watch::In w{now_s, game->SplitNow() && !qs_hold, out.look.has_value() && game->ViewOn(),
                                          CoopLocalP1Cam::Probes().load(std::memory_order_relaxed)};
        switch (watch.Step(p1cam_sw, w)) {
        case CoopLocalP1Cam::Watch::Act::kick:
            game->KickWhole(CoopLocalP1Cam::KickFrames(watch.InARow()));
            if (watch.Kicks() <= 40)
                LOG_INFO(Core, "coop: local co-op: views: the renderer did not take the split back (no depth probe for {} s): "
                               "whole for {} frames, then split again ({} so far)",
                         CoopLocalP1Cam::kQuietS, CoopLocalP1Cam::KickFrames(watch.InARow()), watch.Kicks());
            break;
        case CoopLocalP1Cam::Watch::Act::gave_up:
            LOG_INFO(Core, "coop: local co-op: views: still no depth probe after {} tries: left as it is until one comes",
                     CoopLocalP1Cam::kMostKicks);
            break;
        default: break;
        }
    }
    if (P1DiagOn() && game->HasSeats()) {   // (p1camlock research: twice a second, 4000 lines at most)
        static auto diag_next = now;
        static int diag_lines = 0;
        if (now >= diag_next && diag_lines < 4000) {
            diag_next = now + std::chrono::milliseconds(500);
            diag_lines++;
            double ge[3], gt[3];
            {
                std::lock_guard lk(P1Diag().mu);
                for (int i = 0; i < 3; i++) ge[i] = P1Diag().eye[i], gt[i] = P1Diag().target[i];
            }
            const auto p1 = game->FirstLink();
            LOG_INFO(Core, "coop: local co-op: p1cam: game eye {:.2f} {:.2f} {:.2f} target {:.2f} {:.2f} {:.2f}; P1 feet {}; "
                           "P2 feet {}; P2 eye {}; builds {} answered {}; depth probes {}; split {} view {} merge {} sticks2 {} {}",
                     ge[0], ge[1], ge[2], gt[0], gt[1], gt[2],
                     p1 ? fmt::format("{:.2f} {:.2f} {:.2f}", (*p1)[0], (*p1)[1], (*p1)[2]) : std::string("-"),
                     in.feet ? fmt::format("{:.2f} {:.2f} {:.2f}", (*in.feet)[0], (*in.feet)[1], (*in.feet)[2]) : std::string("-"),
                     out.look ? fmt::format("{:.2f} {:.2f} {:.2f}", out.look->eye[0], out.look->eye[1], out.look->eye[2]) : std::string("-"),
                     P1Diag().calls.exchange(0), P1Diag().answered.exchange(0), CoopLocalP1Cam::Probes().load(),
                     game->SplitNow() ? 1 : 0, game->ViewOn() ? 1 : 0, game->MergeOn() ? 1 : 0,
                     in.sticks ? (*in.sticks)[2] : 0, in.sticks ? (*in.sticks)[3] : 0);
        }
    }
    static auto next = now + std::chrono::seconds(10);
    static int reports = 0;
    if (now >= next && reports < 30) {
        next = now + std::chrono::seconds(10);
        reports++;
        const auto vr = CoopLocalViewRestore::The().Snapshot();
        LOG_INFO(Core, "coop: local co-op: alternate frames: player 2 {:#x}{}, split {}; gameplay view builds in 10 s: {}, "
                       "player 2's: {}; view+8 restore: saved {} restored {} skipped {} fail {} (live p1_fix {} p2_diff {}, "
                       "render_cam {:#x} input_cam {:#x})",
                 actor, out.look ? fmt::format(" eye {:.2f} {:.2f} {:.2f} pitch {:.1f} deg", out.look->eye[0],
                                               out.look->eye[1], out.look->eye[2], driver.Pitch() * 180.0 / CoopLocalSplit::kPi)
                                 : std::string(" (no camera)"),
                 game->SplitNow() ? "yes" : "no", Alt().builds.exchange(0), Alt().p2_builds.exchange(0),
                 vr.saved, vr.restored, vr.skipped_changed, vr.resolve_failed, vr.p1_live_fixes, vr.p2_live_diffs,
                 CoopLocalViewRestore::The().LastRenderView(), CoopLocalViewRestore::The().LastInputView());
        if (tight_on)
            LOG_INFO(Core, "coop: local co-op: player 2's camera tight: probes {} (hidden {}, held {}), points kept {}, distance {:.2f} m, "
                           "lowered {:.0f} deg, raised {:.0f} deg",
                     guard.Probes(), guard.Hidden(), guard.Held(), guard.Points(), guard.Distance(),
                     guard.Lowered() * 180.0 / CoopLocalCam2Pull::kPi, guard.Raised() * 180.0 / CoopLocalCam2Pull::kPi);
        else if (pull_on)
            LOG_INFO(Core, "coop: local co-op: player 2's camera pull-in: probes {} (hidden {}, held {}), points kept {}, distance {:.2f} m, "
                           "raised {:.0f} deg ({}, minimum {:.1f} m)",
                     pull.Probes(), pull.Hits(), pull.Confirmed(), pull.Points(), pull.Distance(), pull.Lift() * 180.0 / CoopLocalCam2Pull::kPi,
                     pull.Par().ease ? "eased" : "round M10's", pull.Par().ease ? pull.Par().min_dist : CoopLocalCam2Pull::kMinDist);
    }
}
// hos_coop_view's part: 1 with player 2's eye and target on its builds.
int AltView(double eye[3], double target[3]) {
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (game == nullptr || !game->Alt()) return 0;
    static CoopLocalSplit::AltParity parity;   // (the view-build thread)
    std::optional<CoopLocalCam2::Look> look;
    {
        std::lock_guard lk(Alt().mu);
        look = Alt().look;
    }
    Alt().builds.fetch_add(1, std::memory_order_relaxed);
    if (!parity.Next(game->SplitNow() && game->ViewOn() && look.has_value())) {
        game->AltEyeP1(CoopLocalSplit::Vec3{eye[0], eye[1], eye[2]});   // (cullfix: the game's own eye, player 1's)
        t_alt_build_player = game->SplitNow() ? 0 : -1;   // (rc2ui-aim)
        return 0;
    }
    t_alt_build_player = 1;   // (rc2ui-aim)
    for (int i = 0; i < 3; i++) eye[i] = look->eye[i], target[i] = look->target[i];
    game->AltEye(CoopLocalSplit::Vec3{eye[0], eye[1], eye[2]});
    Alt().p2_builds.fetch_add(1, std::memory_order_relaxed);
    return 1;
}

// Split screen's second world layer, research (coop_local_layer.h): LICHII_COOP_LOCAL_LAYER=1 only, with an exe whose
// call() and scratch() are there (patch 0004). The calc thread's every-frame site.
void LocalLayer(void* ctx) {
    static const bool wanted = [] {
        const char* v = std::getenv("LICHII_COOP_LOCAL_LAYER");
        return v != nullptr && std::string_view(v) == "1";
    }();
    if (!wanted || g_api == nullptr || g_api->size < offsetof(HosCoopApi, scratch) + sizeof(g_api->scratch) ||
        g_api->scratch == nullptr || g_api->call == nullptr)
        return;
    static CoopLocalLayer::Second second{[] {
        CoopLocalLayer::Game g;
        g.main_base = [] { return CoopRuntime::MainBase(); };
        g.read = [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); };
        g.write = [](std::uint64_t a, const void* in, std::size_t n) { return CoopRuntime::Write(a, in, n); };
        g.log = [](const std::string& line) { LOG_INFO(Core, "coop: {}", line); };
        return g;
    }()};
    static void* frame_ctx = nullptr;   // (this call's: scratch() and call() take it)
    frame_ctx = ctx;
    static const bool set = [] {
        second.Set([](const std::vector<std::uint8_t>& b) { return g_api->scratch(frame_ctx, b.data(), b.size()); },
                   [](std::uint64_t f, const std::array<std::uint64_t, 8>& x) -> std::optional<std::uint64_t> {
                       HosCoopCall k{};
                       k.function = f;
                       for (std::size_t i = 0; i < 8; i++) k.x[i] = x[i];
                       std::uint64_t x0 = 0;
                       if (!g_api->call(frame_ctx, &k, &x0)) return std::nullopt;
                       return x0;
                   });
        return true;
    }();
    (void)set;
    std::optional<std::array<float, 3>> first;
    if (const auto p = CoopLocalGame::FirstLink()) first = std::array<float, 3>{(*p)[0], (*p)[1], (*p)[2]};
    second.SetExternal(CoopLocalViews::OwnsLayer1());   // (the native driver then owns its shown bytes, rect and ratio)
    second.Step(first, LocalCam2Step(second.Camera(), second.AttachedSlot()));
    CoopLocalViews::NoteLayers(second.Layer(), second.Camera());
}

// Local co-op (coop_local_game.h): the exe's pads (patch 0016, hos_coop_pads.h) and the Player's wraps 16, 17 and 19.
// An exe without them: CoopLocal says NotSupported. LICHII_COOP_LOCAL=<pad slot> starts a second player on that pad
// at the first frame in play, without the menu (tests).
void UseLocalPads() {
    const auto find = [](const char* name) { return CoopHostSym::Find(name); };
    const auto info = reinterpret_cast<hos_coop_pad_info_fn>(find(HOS_COOP_PAD_INFO));
    const auto take = reinterpret_cast<hos_coop_pad_take_fn>(find(HOS_COOP_PAD_TAKE));
    CoopLocalGame::Deps deps;
    if (info && take) {
        deps.pads = [info] {
            std::vector<CoopLocalGame::Pad> pads;
            for (int slot = 1; slot <= 64; slot++) {   // (by place in SDL's list, from 1: patch 0016)
                char name[64] = {};
                std::uint32_t serial = 0;
                int npad = 0;
                const int there = info(slot, &serial, name, sizeof name, &npad);
                if (there < 0) break;
                if (there > 0) pads.push_back({slot, serial, name, npad});
            }
            return pads;
        };
        deps.take = [take](int slot, std::uint32_t serial, int npad) { return take(slot, serial, npad) != 0; };
    }
    // (phase 1: player 1's pad is the first one pressed, coop_local_bind.h)
    if (const auto read = reinterpret_cast<hos_coop_pad_read_fn>(find(HOS_COOP_PAD_READ)))
        deps.pad_read = [read](int slot, std::uint64_t* buttons, std::int32_t stick[4]) {
            return read(slot, buttons, stick) > 0;
        };
    deps.wraps = [] {
        return HasWrap(CoopPlayerInput::kWrapButtons) && HasWrap(CoopPlayerInput::kWrapSticks) &&
               HasWrap(CoopPlayerInput::kWrapInputOff) && HasWrap(CoopPlayerInput::kWrapControllerGet);
    };
    deps.main_base = [] { return CoopRuntime::MainBase(); };
    deps.slots = [] { return CoopPuppet::TheDirector().Slots(); };
    deps.read = [](std::uint64_t address, void* out, std::size_t size) { return CoopRuntime::Read(address, out, size); };
    deps.write = [](std::uint64_t address, const void* in, std::size_t size) {
        return CoopRuntime::Write(address, in, size);
    };
    deps.log = [](const std::string& line) { LOG_INFO(Core, "coop: {}", line); };
    LOG_INFO(Core, "coop: local co-op: {}", info && take ? "this Hookshot gives the module its pads (patch 0016)"
                                                          : "this Hookshot has no pads for local co-op (patch 0016)");
    CoopLocalGame::Install(std::move(deps));
    if (const char* slot = std::getenv("LICHII_COOP_LOCAL"); slot && *slot) {
        CoopLocalGame::AutoStart(std::atoi(slot));
    }
    if (const char* views = std::getenv("LICHII_COOP_LOCAL_VIEWS"); views && *views) {   // (tests: the split alone)
        CoopLocalGame::ForceViews(std::atoi(views));
        LOG_INFO(Core, "coop: local co-op: LICHII_COOP_LOCAL_VIEWS={}: the views split with no second player", views);
    }
}

}  // namespace CoopHookshot

extern "C" {
// The host's save for a guest (issue 167): longshot.exe's patch 0008 exports the account save's folder and a
// re-mount of it; with them a guest switches to the co-op folder when it joins (CoopSave, save::folder_choice).
// An exe without patch 0008: CoopSave as on a fixed folder (LICHII_COOP_HOST_SAVE, else the player's own).
void UseSaveSwitch() {
    using RootFn = int (*)(char*, size_t);
    using RemountFn = int (*)(const char*);
    const auto root = reinterpret_cast<RootFn>(CoopHostSym::Find("hos_coop_fs_save_root"));
    const auto remount = reinterpret_cast<RemountFn>(CoopHostSym::Find("hos_coop_fs_save_remount"));
    if (!root || !remount) {
        LOG_INFO(Core, "coop: save: this Hookshot has no save-folder switch (patch 0008): the host's save goes only to "
                       "a game started with LICHII_COOP_HOST_SAVE=1");
        return;
    }
    // (B119, RC3.0.1) The folder through CoopSaveRoot: on Longshot 3.1 the exe's call keeps the save lock (coop_save_root.h)
    CoopSave::SetSwitch(
        [] { return CoopSaveRoot::Get().value_or(std::string()); },
        [remount](const std::string& dir) { return remount(dir.c_str()) != 0; });
}

static void StartUiWindow();

COOP_HOOKSHOT_EXPORT int hos_coop_start(const HosCoopApi* api) {
    if (!CoopHookshot::Start(api)) return 0;
    CoopStallWatch::Start(api->game_dir);   // (rc2-freeze: one diagnosis folder at a freeze)
    UseSaveSwitch();
    CoopHookshot::UseLocalPads();
    StartUiWindow();
    return 1;
}
COOP_HOOKSHOT_EXPORT void hos_coop_frame(void* ctx, int site) {
    CoopHookshot::Frame(ctx, site);
}
COOP_HOOKSHOT_EXPORT uint32_t hos_coop_hold(uint64_t component, uint32_t bits) {
    return CoopHookshot::Hold(component, bits);
}
// The world hooks (hos_coop_world.h): Hookshot's host/coop_world.c, on the game's threads.
COOP_HOOKSHOT_EXPORT int hos_coop_world(uint32_t event, uint64_t a, uint64_t b) {
    return CoopHookshot::World(event, a, b);
}
COOP_HOOKSHOT_EXPORT int hos_coop_wrap(uint32_t id, int phase, uint64_t* x, void* ctx) {
    return CoopHookshot::Wrap(id, phase, x, ctx);
}
// Local co-op's pad reads (hos_coop_local.h, patch 0024): the controller each Link and menu read takes.
COOP_HOOKSHOT_EXPORT uint64_t hos_coop_local_ctl(int site, uint64_t component, uint64_t manager, uint64_t controller) {
    if (!g_on) return controller;
    // (coop_local_ocarina_self.h: a local Saria's own Ocarina: the menus do not get her d-pad, her Link stands still;
    // the guest memory only for PRESS=strip, which writes her own controller's cross bits and puts them back)
    static const CoopLocalOcarinaSelf::ReadFn read = [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); };
    static const CoopLocalOcarinaSelf::WriteFn write = [](std::uint64_t a, const void* in, std::size_t n) { return CoopRuntime::Write(a, in, n); };
    return CoopLocalOcarinaSelf::The().PadCtl(site, CoopLocalGame::PadCtl(site, component, manager, controller), controller,
                                              CoopLocalOcarinaSelf::NowMs(), read, write);
}
COOP_HOOKSHOT_EXPORT void hos_coop_local_turn(uint64_t component, float a[2], float b[2]) {
    if (g_on && a != nullptr && b != nullptr) CoopLocalGame::PadTurn(component, a, b);
}
COOP_HOOKSHOT_EXPORT void hos_coop_local_hud_fit(uint64_t canvas, float r0[4], float r1[4]) {
    if (g_on && r0 != nullptr && r1 != nullptr) CoopLocalGame::HudFit(canvas, r0, r1);
}
// Split screen, patch 0026 (hos_coop_local_views.h): each view in its own part of the picture.
COOP_HOOKSHOT_EXPORT void hos_coop_local_view_ratio(uint64_t projection, uint64_t camera, float* ratio) {
    (void)camera;
    if (g_on)   // (rc2ui-aim: each player's own angle of view, coop_local_aim_game.h OnBuild; LICHII_COOP_LOCAL_AIM_FOV=0 off)
        CoopLocalAimGame::OnBuild(CoopHookshot::AimBuildPlayer(), projection, CoopHookshot::AimRead(),
                                  [](std::uint64_t a, const void* in, std::size_t n) { return CoopRuntime::Write(a, in, n); },
                                  [](const std::string& line) { LOG_INFO(Core, "coop: {}", line); });
    if (g_on && CoopLocalViews::Ratio(projection, ratio)) return;   // (an unsqueezed view: its part's own ratio)
    if (g_on) CoopLocalGame::ViewRatio(projection, ratio);
}
COOP_HOOKSHOT_EXPORT void hos_coop_local_view_rows(uint64_t view, float* r0, float* r1, const float* r3, int site) {
    if (g_on && CoopLocalViews::Rows(view, r0, r1, r3, site)) return;   // (an unsqueezed view: no squeeze)
    if (g_on) CoopLocalGame::ViewRows(view, r0, r1, r3, site);
}
COOP_HOOKSHOT_EXPORT void hos_coop_local_view_shift(float out[2]) {
    if (out == nullptr) return;
    if (g_on && CoopLocalViews::Shift(out)) return;
    if (g_on) CoopLocalGame::ViewShift(out);
    else out[0] = out[1] = 0.0f;
}
// (rc2ui-aim) The edge blur of one player's aim, in that player's view only (Longshot's vk_view_slots.cpp view_aim_blur
// asks it once per view frame): 1 with out = {strength 0..1, start, end, radius px at 1080 lines}; 0: none.
COOP_HOOKSHOT_EXPORT int hos_coop_local_view_fx(int player, float out[4]) {
    return g_on ? CoopLocalAimGame::Fx(player, out) : 0;
}
COOP_HOOKSHOT_EXPORT void hos_coop_stop(void) {
    CoopUiIpc::StopServer();
    CoopStallWatch::Stop();
    CoopHookshot::Stop();
}
// Host and Join from the game's menu (hos_coop_host.h).
COOP_HOOKSHOT_EXPORT int hos_coop_host_start(const HosCoopHostOptions* options) {
    return CoopHookshot::HostMenu().HostStart(options);
}
COOP_HOOKSHOT_EXPORT int hos_coop_join(const HosCoopJoinOptions* options) {
    return CoopHookshot::HostMenu().Join(options);
}
COOP_HOOKSHOT_EXPORT int hos_coop_host_answer(const char* answer_code) {
    return CoopHookshot::HostMenu().Answer(answer_code);
}
COOP_HOOKSHOT_EXPORT void hos_coop_leave(void) {
    CoopHookshot::HostMenu().Leave();
}
COOP_HOOKSHOT_EXPORT void hos_coop_status(HosCoopStatus* out) {
    CoopHookshot::HostMenu().Status(out);
}
// Typing (hos_coop_api.h): the chat box. (Linux: Longshot calls these on the window's thread, SDL's: a Ctrl+V there
// reads SDL's clipboard, which needs no wl-paste or xclip: CoopClipboard::OnSdlThread)
COOP_HOOKSHOT_EXPORT int hos_coop_key(uint32_t vk, int repeat) {
#ifndef _WIN32
    const CoopClipboard::OnSdlThread sdl_thread;
#endif
    return CoopHookshot::TypeKey(vk, repeat != 0) || CoopModsRuntime::Key(vk, repeat != 0) ? 1 : 0;
}
COOP_HOOKSHOT_EXPORT int hos_coop_char(uint32_t ch) {
    return CoopHookshot::TypeChar(ch) ? 1 : 0;
}
COOP_HOOKSHOT_EXPORT int hos_coop_keys_taken(void) {
    return CoopHookshot::KeysTaken() ? 1 : 0;
}
// The mouse (hos_coop_api.h): the cheats panel's clicks.
COOP_HOOKSHOT_EXPORT int hos_coop_mouse(float fx, float fy, int event) {
    return CoopHookshot::Mouse(fx, fy, event) ? 1 : 0;
}
// Drawing over the picture (hos_coop_draw.h), on Hookshot's render thread.
// The title menu (hos_coop_api.h, patch 0004): the game's title screen and the pad first.
COOP_HOOKSHOT_EXPORT void hos_coop_title(void* ctx, uint64_t screen, int event) {
    if (g_on) {
        CoopTitle::OnTitle(ctx, screen, event);
    }
}
// The Multiplayer tab of Hookshot's menu (hos_coop_menu.h, patch 0012), from Hookshot's menu tick and present thread.
COOP_HOOKSHOT_EXPORT int hos_coop_menu_tabs(void) {
    return g_on ? CoopPause::Tabs() : 0;
}
COOP_HOOKSHOT_EXPORT const char* hos_coop_menu_tab_name(int tab) {
    return g_on ? CoopPause::TabName(tab) : nullptr;
}
COOP_HOOKSHOT_EXPORT int hos_coop_menu_page(int tab, HosCoopMenuPage* out) {
    return g_on && CoopPause::Page(tab, out) ? 1 : 0;
}
COOP_HOOKSHOT_EXPORT int hos_coop_menu_input(int tab, int event, int arg, int arg2) {
    return g_on && CoopPause::Input(tab, event, arg, arg2) ? 1 : 0;
}
COOP_HOOKSHOT_EXPORT int hos_coop_menu_wanted(void) {
    return g_on ? CoopPause::Wanted() : HOS_COOP_MENU_WANT_NOTHING;
}
// The picture beside the tab's page (hos_coop_menu_picture.h, patch 0019): the Customize page's Link.
COOP_HOOKSHOT_EXPORT int hos_coop_menu_picture(int tab, HosCoopMenuPicture* out) {
    return g_on && CoopPause::Picture(tab, out) ? 1 : 0;
}
static void StartUiWindow() {
    CoopUiIpc::SetLog([](const char* line) { LOG_INFO(Core, "{}", line); });
    CoopUiIpc::MenuCalls menu;
    menu.tabs = [] { return hos_coop_menu_tabs(); };
    menu.tab_name = [](int tab) { return hos_coop_menu_tab_name(tab); };
    menu.page = [](int tab, HosCoopMenuPage* out) { return hos_coop_menu_page(tab, out); };
    menu.input = [](int tab, int event, int arg, int arg2) { return hos_coop_menu_input(tab, event, arg, arg2); };
    menu.wanted = [] { return hos_coop_menu_wanted(); };
    menu.set_text = [](int tab, int row, const std::vector<std::uint32_t>& text) {
        return g_on && CoopPause::SetText(tab, row, text);
    };
    menu.mods = &CoopModsEdits::Global();
    menu.now_ms = [] {
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                              std::chrono::steady_clock::now().time_since_epoch())
                                              .count());
    };
    menu.picture = [](int tab, HosCoopMenuPicture* out) { return hos_coop_menu_picture(tab, out); };
    menu.restart_ask = [] {
        CoopUiIpc::RestartAsk ask;
        ask.kit = CoopUiRestart::Kit();
        ask.text = CoopI18n::Tr("Restart the game now?");
        return ask;
    };
    menu.restart = [](bool yes) {
        if (!yes) {
            LOG_INFO(Core, "restart: the Squadala window's question answered no");
            return;
        }
        CoopUiRestart::Restart([](const char* line) { LOG_INFO(Core, "{}", line); });
    };
    CoopUiIpc::StartServer(std::move(menu));
}
COOP_HOOKSHOT_EXPORT void hos_coop_set_quit(void (*quit)(int code)) {
    CoopUiRestart::SetQuit(quit);
}
// The gameplay camera (hos_coop_view.h, patch 0019): around your own Link while the Customize page shows him.
COOP_HOOKSHOT_EXPORT int hos_coop_view(double eye[3], double target[3]) {
    if (g_on)   // (split screen: a gameplay view was built, the world is not frozen; coop_local_menu_merge.h)
        if (CoopLocalGame::Game* game = CoopLocalGame::Installed()) game->NoteViewBuild();
    if (g_on && eye != nullptr && target != nullptr) {   // (split screen: the game camera's yaw, for player 2's walk turn)
        if (CoopHookshot::P1DiagOn()) {   // (p1camlock research)
            std::lock_guard lk(CoopHookshot::P1Diag().mu);
            for (int i = 0; i < 3; i++) CoopHookshot::P1Diag().eye[i] = eye[i], CoopHookshot::P1Diag().target[i] = target[i];
            CoopHookshot::P1Diag().calls.fetch_add(1, std::memory_order_relaxed);
        }
        CoopLocalHookAimGame::TheBoard().SetGameView(eye, target);   // (rc2r1-hookshot: player 1's view, before any answer)
        const double x = eye[0] - target[0], z = eye[2] - target[2];
        if (std::isfinite(x + z) && std::hypot(x, z) > 1e-6) {
            CoopHookshot::g_game_cam_yaw.store(std::atan2(x, z), std::memory_order_relaxed);
            CoopHookshot::g_game_cam_seen.store(true, std::memory_order_relaxed);
            if (CoopLocalMapMarks::CamsWantedNow()) CoopLocalMapMarks::TheCams().Set(0, std::atan2(x, z));   // (rc2ui-hud2: player 1's view cone)
        }
    }
    // (the view manager: an unsqueezed view build is its feed's; -1: not its, today's alternate frames go on)
    const bool local_seats = g_on && CoopLocalGame::HasSeats();
    const auto vr_read = [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); };
    const int fed = g_on ? CoopLocalViews::AnswerGameplay(eye, target) : -1;   // (a null pose: -1, its note emptied)
    if (fed == 1) {
        if (local_seats && eye != nullptr && target != nullptr)
            CoopLocalViewRestore::The().SaveBeforeOverwrite(vr_read, CoopRuntime::MainBase(), eye, target);
        CoopLocalLensGame::OnAltBuild(1, CoopRuntime::Read, CoopRuntime::Write, [](const std::string& l) { LOG_INFO(Core, "coop: {}", l); });
        return 1;
    }
    if (fed < 0 && g_on && eye != nullptr && target != nullptr && CoopHookshot::AltView(eye, target)) {   // (LICHII_COOP_LOCAL_ALT=1)
        if (local_seats) CoopLocalViewRestore::The().SaveBeforeOverwrite(vr_read, CoopRuntime::MainBase(), eye, target);
        if (CoopHookshot::P1DiagOn()) CoopHookshot::P1Diag().answered.fetch_add(1, std::memory_order_relaxed);
        CoopLocalLensGame::OnAltBuild(1, CoopRuntime::Read, CoopRuntime::Write, [](const std::string& l) { LOG_INFO(Core, "coop: {}", l); });   // (rc2hud-24: her own lens view)
        return 1;
    }
    if (local_seats) CoopLocalViewRestore::The().NoteWrittenView(vr_read, CoopRuntime::MainBase(), 0, eye, target);
    if (g_on) CoopLocalLensGame::OnAltBuild(0, CoopRuntime::Read, CoopRuntime::Write, [](const std::string& l) { LOG_INFO(Core, "coop: {}", l); });   // (rc2hud-24: his own)
    return fed == 2 || (g_on && CoopLookView::Camera(eye, target)) ? 1 : 0;
}
// Split screen (Hookshot patch 0037): any other view the game builds; player 2's camera is the second layer's.
// Longshot v3 (the multiplayer mod's patch 0028, host/oot_autoload.c): its "Skip title screen" asks before it chooses a
// button by itself. 1 = not now: the character selector (or its join panel) is up and the choice is the players'.
// 0 otherwise, and always with LICHII_COOP_TITLE_HOLD=0. An exe without patch 0028 never calls it. Nothing is thrown
// into Longshot's C; a failure holds.
COOP_HOOKSHOT_EXPORT int hos_coop_title_hold(void) noexcept {
    if (!g_on) {
        return 0;
    }
    try {
        static const bool off = Env("LICHII_COOP_TITLE_HOLD") == "0";
        return !off && CoopCharSelectLive::Wanted() ? 1 : 0;
    } catch (...) {
        return 1;
    }
}
COOP_HOOKSHOT_EXPORT int hos_coop_view2(uint64_t view, double eye[3], double target[3]) {
    if (g_on)
        if (const int fed = CoopLocalViews::AnswerOther(view, eye, target); fed >= 0) {
            if (fed == 1) CoopLocalLensGame::OnAltBuild(1, CoopRuntime::Read, CoopRuntime::Write, [](const std::string& l) { LOG_INFO(Core, "coop: {}", l); });
            return fed;
        }
    return g_on ? CoopHookshot::Cam2Board().Answer(view, eye, target) : 0;
}
// Split screen (round M9, the POC renderer's depth probe, RX_VK_SPLIT_POC=1): five percentiles of the view distances at
// the centre of player 2's part, on player 2's frames, for its camera's pull-in (coop_local_cam2_pull.h).
COOP_HOOKSHOT_EXPORT void hos_coop_local_view_probe(const float q[5], int part) {
    if (g_on) CoopLocalP1Cam::Probes().fetch_add(1, std::memory_order_relaxed);   // (p1camlock: the split keep runs)
    if (g_on && q != nullptr) CoopLocalCam2Pull::TheBoard().Put(q, part);
}
COOP_HOOKSHOT_EXPORT void hos_coop_local_view_probe_wide(const float* v, int cols, int rows, int part, float tan_x, float tan_y) {
    if (g_on && v != nullptr) CoopLocalCam2Tight::TheWideBoard().Put(v, cols, rows, part, tan_x, tan_y);
}
// Split screen (Longshot patch 0036): {views, stacked} for the renderer; {1, 0} unless player 2's view is live.
COOP_HOOKSHOT_EXPORT void hos_coop_local_view_layout(int out[2]) {
    if (out == nullptr) return;
    out[0] = 1, out[1] = 0;
    if (g_on && CoopLocalViews::Layout(out)) return;
    if (g_on) CoopHookshot::Cam2Board().Layout(out);
}
COOP_HOOKSHOT_EXPORT uint64_t hos_coop_pad(uint64_t buttons, int32_t stick[4]) {
    if (!g_on || stick == nullptr) {
        return buttons;
    }
    // The character selector holds player 1's pad while it is up, around the title's own step (AutoLoad's A).
    const uint64_t mine = CoopCharSelectLive::PadBefore(buttons, stick);
    buttons = CoopCharSelectLive::PadAfter(CoopTitle::OnPad(mine, stick), mine, stick);
    // Down but not out (coop_dbno_game.h): a downed Link crawls and uses nothing; beside one, A revives.
    CoopDbno::Pad pad{buttons, {stick[0], stick[1], stick[2], stick[3]}};
    pad = CoopDbno::OnPad(pad);
    for (int i = 0; i < 4; ++i) {
        stick[i] = pad.stick[i];
    }
    // Local split's own sword and shield take-off (coop_unequip_block.h): player 1's sword / shield buttons do not
    // reach their Link while their piece is off and the picture is split. Only with LICHII_COOP_UNEQUIP (the gate is
    // closed unless an extra local player is in play). Players 2 to 4: coop_unequip_pad.h, at their Link's own read.
    if (CoopUnequip::TheSwitches().on) pad.buttons = CoopUnequipBlock::TheGate().Filter(0, pad.buttons);
    // Split screen: while a menu or the pause screen is open, player 2's pad works it too (coop_local_menu_merge.h;
    // LICHII_COOP_LOCAL_PAUSE_MERGE=0: off). Not while the character selector has the pads.
    if (const CoopLocalGame::Game* game = CoopLocalGame::Installed(); game != nullptr && !CoopCharSelectLive::Wanted()) {
        // (coop_local_minigame.h) P2 single-actor minigame takeover: route P2's full controller to drive Shooting
        // Gallery, Bombchu Bowling, Fishing Pond, Horseback Archery, Horse Races, or Skull Kid Ocarina cleanly.
        if (CoopLocalMinigame::The().P2Owns()) {
            std::uint64_t p2_btn = 0;
            std::int32_t p2_stick[4] = {};
            if (game->ReadPad(1, &p2_btn, p2_stick)) {
                return CoopLocalMinigame::The().RoutePad(pad.buttons, stick, p2_btn, p2_stick);
            }
        }
        // (coop_local_tandem.h) Driver swap: while P2 holds the reins on Epona, route P2's left stick and spur (A)
        // to Epona while preserving P1's right stick for P1's camera.
        if (game->SplitNow() && CoopLocalTandem::The().P2Drives()) {
            std::uint64_t p2_btn = 0;
            std::int32_t p2_stick[4] = {};
            if (game->ReadPad(1, &p2_btn, p2_stick)) {
                pad.buttons = CoopLocalTandem::ApplyDriverPad(pad.buttons, stick, p2_btn, p2_stick);
            }
        }
        return CoopLocalMapFloorPad::OnPad(*game, pad.buttons, game->MenuMerge(pad.buttons, stick));   // (rc2hud-27, B035b)
    }
    return pad.buttons;
}
// Split screen: the bar between the views (coop_local_divider.h; a placeholder look), from the world layer's rect.
static std::optional<CoopLocalDivider::Bar> LocalDivider(float w, float h) {
    static const bool on = CoopLocalDivider::On();
    if (!on) return std::nullopt;
    return CoopLocalDivider::Now(CoopRuntime::MainBase(), [](std::uint64_t a, void* out, std::size_t n) {
        return CoopRuntime::Read(a, out, n);
    }, w, h);
}
// Split screen: the Z-target darkening over the whole half of the player who holds Z, to its bottom edge
// (coop_local_zvig.h, stream rc2ui-zvig; LICHII_COOP_LOCAL_ZVIG=0: none). Drawn first in DrawLocalDivider: under the
// bar and every other piece of ours, in both draw paths.
static_assert(CoopLocalZVig::kPadHeld == CoopLocalFairyFlight::kPadHeld && CoopLocalZVig::kPadZl == CoopLocalFairyFlight::kPadZl);
static void DrawZVig(const HosCoopDraw& d) {
    const CoopLocalZVig::Switches& sw = CoopLocalZVig::TheSwitches();
    if (!sw.Draws() || !d.rect) return;
    const auto read = [](std::uint64_t a, void* out, std::size_t n) { return CoopRuntime::Read(a, out, n); };
    const std::uint64_t main = CoopRuntime::MainBase();
    const auto rect = CoopLocalHud::LayerRect(main, read);
    const auto views = rect ? CoopLocalZVig::ViewsOf(*rect, d.width, d.height) : std::nullopt;
    bool z1 = false, z2 = false;
    if (views) {
        if (sw.p1)
            z1 = CoopLocalZVig::P1ZHeld(main, CoopLocalInput::addr::kControllerManager, CoopLocalInput::ControllerSlot(0),
                                        [&](std::uint64_t a, void* o, std::size_t n) {   // (rc2r1-quickswap: his own controller)
                                            return CoopLocalQsPadSwap::The().Swap().UnswappedRead(read, a, o, n);
                                        });
        if (sw.p2) {
            std::uint64_t buttons = 0;
            std::int32_t stick[4] = {};
            const CoopLocalGame::Game* game = CoopLocalGame::Installed();
            z2 = game != nullptr && game->ReadPad(1, &buttons, stick) && (buttons & CoopLocalFairyFlight::kButtonZ) != 0;
        }
    }
    static std::array<CoopLocalZVig::Fade, 2> fades;
    const CoopLocalZVig::Now now = CoopLocalZVig::Step(fades, views, z1, z2, sw, CoopLocalZVig::NowMs());
    static std::array<bool, 2> was{};
    static int said = 0;
    if (!now.views) {
        was = {};
        return;
    }
    // (the picture: made once, an optional one of the budget; none, or LICHII_COOP_LOCAL_ZVIG_RINGS=1: the rings)
    static int picture = -1;
    if (picture < 0 && !sw.rings && d.image && d.draw_image) {
        const std::vector<std::uint8_t> rgba = CoopLocalZVig::Picture(sw);
        picture = CoopDrawBudget::Make(d, CoopLocalZVig::kPictureSize, CoopLocalZVig::kPictureSize, rgba.data(), true);
    }
    for (std::size_t i = 0; i < 2; i++) {
        const float f = now.fade[i];
        const CoopLocalHud::Box& v = now.views->of[i];
        const bool image = picture > 0 && d.draw_image && !sw.rings;
        if (f > 0.0f) {
            if (image) {
                d.draw_image(d.user, picture, v.x, v.y, v.x + v.w, v.y + v.h, CoopLocalZVig::White(f));
            } else {
                for (const CoopLocalZVig::Band& b : CoopLocalZVig::Rings(v, sw, f))
                    d.rect(d.user, b.x0, b.y0, b.x1, b.y1, CoopLocalZVig::Black(b.alpha), 0.0f);
            }
        }
        // (the log: once each time it comes on, for the round's checks)
        const bool on = f > 0.0f;
        if (on && !was[i] && said < 40) {
            said++;
            LOG_INFO(Core, "coop: local co-op: Z-target: the darkening goes over player {}'s whole half, {:.0f},{:.0f} to "
                           "{:.0f},{:.0f} ({}, black {} at the edges, {} in the middle), window {:.0f}x{:.0f}",
                     i + 1, v.x, v.y, v.x + v.w, v.y + v.h, image ? "one picture" : "rings", sw.alpha, sw.base, d.width, d.height);
        }
        was[i] = on;
    }
}
static void DrawLocalDivider(const HosCoopDraw& d) {
    DrawZVig(d);   // (rc2ui-zvig: under the bar)
    static const bool cover = CoopLocalDivider::CoverOn();
    if (const auto bar = LocalDivider(d.width, d.height); bar && d.rect) {
        if (cover) {   // (tests: player 2's part, while it has no view of its own)
            const CoopLocalDivider::Bar c = CoopLocalDivider::CoverFor(*bar, d.width, d.height);
            d.rect(d.user, c.x0, c.y0, c.x1, c.y1, 0xFF000000u, 0.0f);
        }
        d.rect(d.user, bar->x0, bar->y0, bar->x1, bar->y1, CoopLocalDivider::kColour, 0.0f);
    }
}
// Split screen: the quick item swap's dark backdrop on to the bottom of its opener's half (coop_local_qs_shade.h,
// stream rc2ui-dim; LICHII_COOP_LOCAL_QS_SHADE=0: none). Under the divider and everything else of ours.
static void DrawQsShade(const HosCoopDraw& d) {
    const auto plan = CoopLocalQsShade::Now();
    if (!plan || !d.rect) return;
    const auto bands = CoopLocalQsShade::Bands(*plan, d.width, d.height, CoopLocalQsShade::TheSwitches());
    for (const CoopLocalQsShade::Band& b : bands) d.rect(d.user, b.x0, b.y0, b.x1, b.y1, CoopLocalQsShade::Colour(b.alpha), 0.0f);
    if (bands.empty()) return;
    // (the log: once each time it comes on, for the round's checks; the overlay's thread only)
    static int said = 0, last_owner = -1;
    static std::int64_t last_ms = 0;
    const std::int64_t now = CoopLocalQsShade::NowMs();
    if ((plan->owner != last_owner || now - last_ms > 500) && said < 40) {
        said++;
        LOG_INFO(Core, "coop: local co-op: quick swap: its dark backdrop goes on to the bottom of player {}'s half: {} band(s), "
                       "the first {:.0f},{:.0f} to {:.0f},{:.0f} (black, alpha {}), window {:.0f}x{:.0f}",
                 plan->owner + 1, bands.size(), bands[0].x0, bands[0].y0, bands[0].x1, bands[0].y1, static_cast<int>(bands[0].alpha),
                 d.width, d.height);
    }
    last_owner = plan->owner, last_ms = now;
}
COOP_HOOKSHOT_EXPORT int hos_coop_draw_wanted(void) {
    if (g_on && CoopCharSelectLive::Wanted()) return 1;   // the character selector, the title's Co-op badge
    return g_on && (CoopDraw::Wanted(CoopHookshot::DrawScene()) || CoopModsRuntime::OverlayWanted() ||
                    LocalDivider(1920.0f, 1080.0f).has_value() || CoopLocalQsShade::Now().has_value() ||
                    CoopLocalHudDraw::Find(CoopRuntime::MainBase(), [](std::uint64_t a, void* out, std::size_t n) {
                        return CoopRuntime::Read(a, out, n);
                    }, 1920.0f, 1080.0f).has_value())
               ? 1
               : 0;
}
COOP_HOOKSHOT_EXPORT void hos_coop_draw(const HosCoopDraw* d) {
    if (g_on && d != nullptr) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true)) {
            LOG_INFO(Core, "coop: drawing over Hookshot's picture: chat lines, name tags ({}x{}); plain look: "
                     "this Hookshot has no hos_coop_draw2 (build it again with our patch for the game look)",
                     static_cast<int>(d->width), static_cast<int>(d->height));
        }
        CoopHookshot::NoGameLook();
        CoopHookshot::NoteDrawn(*d);
        // An older Hookshot's table ends at text_width: the rest stays empty.
        HosCoopDraw t{};
        t.width = d->width;
        t.height = d->height;
        t.user = d->user;
        t.rect = d->rect;
        t.circle = d->circle;
        t.triangle = d->triangle;
        t.text = d->text;
        t.text_width = d->text_width;
        DrawQsShade(t);
        DrawLocalDivider(t);
        CoopDraw::Draw(t, CoopHookshot::DrawScene());
        CoopModsRuntime::Overlay(t);
    }
}
// The game's camera for the name tags (hos_coop_draw.h), on the thread that records Hookshot's draws: published as
// the emulator's renderer does (lichii/hook/coop_camera_track.h), the largest scene target of a frame. The game's
// clip y runs up, as on the emulator ("clip y up"); LICHII_COOP_CAMERA_FLIP_Y turns the markers over if not.
COOP_HOOKSHOT_EXPORT int hos_coop_camera_wanted(uint64_t frame, float width, float height) {
    return g_on && CoopCamera::Wanted() && CoopCamera::Better(frame, width, height) ? 1 : 0;
}
COOP_HOOKSHOT_EXPORT void hos_coop_camera(uint64_t frame, const float* block, float width, float height) {
    if (!g_on || !CoopHookshot::CameraBlockOk(block, width, height)) {
        return;
    }
    static std::atomic<bool> said{false};
    if (!said.exchange(true)) {
        LOG_INFO(Core, "coop: Hookshot hands co-op the game's camera ({}x{} scene): name tags on",
                 static_cast<int>(width), static_cast<int>(height));
    }
    CoopCamera::Publish(frame, block + CoopHookshot::kCameraMatrix, width, height, false);
}
// (rc2ui-aim) Player 2's aim reticle: the game's pointer pictures (the HUD pack's aim-*.png, tools/puppet_pack/aim_art.py)
// in the middle of her part, at her HUD's scale, while she aims (coop_local_aim.h Reticle; LICHII_COOP_LOCAL_AIM_RETICLE=0:
// none). No pictures in the pack: nothing (said once).
static void DrawAimReticle(const HosCoopDraw& d) {
    const CoopLocalAim::Switches& sw = CoopLocalAim::TheSwitches();
    if (!g_on || !sw.on || !sw.reticle || !sw.cam || !d.draw_image || !d.image) return;
    const CoopLocalAim::PlayerNow p2 = CoopLocalAim::TheBoard().Get(1);
    if (!p2.aiming || p2.item == CoopLocalAim::Item::none || p2.mix < 0.5) return;
    const auto now = CoopLocalHudDraw::Find(CoopRuntime::MainBase(), [](std::uint64_t a, void* out, std::size_t n) {
        return CoopRuntime::Read(a, out, n);
    }, d.width, d.height);
    static const std::optional<std::filesystem::path> dir = CoopHud::Folder();
    if (!now || !dir || !(now->view.w > 0.0f) || !(now->hud.w > 0.0f)) return;
    static std::map<std::string, int> loaded;   // (the draw thread's own)
    const auto picture = [&](CoopLocalAim::Pic pic) {
        const std::string name = CoopLocalAim::PicFile(pic);
        if (const auto it = loaded.find(name); it != loaded.end()) return it->second;
        int id = 0;
        if (const auto img = CoopPng::Load(*dir / name)) id = CoopDrawBudget::Make(d, img->width, img->height, img->rgba.data(), false);
        loaded.emplace(name, id);
        return id;
    };
    const float alpha = static_cast<float>(std::clamp((p2.mix - 0.5) * 2.0, 0.0, 1.0));
    const auto pieces = CoopLocalAim::Reticle(p2.item, now->view.x + now->view.w * 0.5f, now->view.y + now->view.h * 0.5f,
                                              now->hud.w / 3840.0f, alpha, sw, p2.hit_valid);
    int drawn = 0;
    for (const CoopLocalAim::Piece& p : pieces)
        if (const int id = picture(p.pic); id != 0) d.draw_image(d.user, id, p.x0, p.y0, p.x1, p.y1, p.tint), drawn++;
    static int said = -1;
    if (const int state = drawn > 0 ? 1 : 0; state != said) {
        said = state;
        LOG_INFO(Core, "coop: local co-op: aim: player 2's reticle {}", drawn > 0
                     ? fmt::format("is drawn in the middle of her part ({:.0f},{:.0f} {:.0f}x{:.0f}), {} pieces, the {}", now->view.x,
                                   now->view.y, now->view.w, now->view.h, drawn, CoopLocalAim::ItemText(p2.item))
                     : std::string("has no pictures (the HUD pack has no aim-*.png: tools/puppet_pack/aim_art.py)"));
    }
}
COOP_HOOKSHOT_EXPORT void hos_coop_draw2(const HosCoopDraw* d) {
    if (g_on && d != nullptr) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true)) {
            LOG_INFO(Core, "coop: drawing over Hookshot's picture: chat lines, name tags ({}x{})",
                     static_cast<int>(d->width), static_cast<int>(d->height));
        }
        DrawQsShade(*d);
        DrawLocalDivider(*d);
        CoopHookshot::DrawWithLook(*d);
        CoopModsRuntime::Overlay(*d);
        DrawAimReticle(*d);   // (rc2ui-aim)
    }
}
}
