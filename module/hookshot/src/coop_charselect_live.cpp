// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_charselect_live.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <fmt/format.h>

#include "common/logging.h"
#include "coop_character.h"
#include "coop_charselect.h"
#include "coop_colors.h"
#include "coop_draw_budget.h"
#include "coop_hud.h"
#include "coop_local.h"
#include "coop_local_game.h"
#include "coop_local_guide_sets.h"
#include "coop_local_guides.h"
#include "coop_local_item_slot.h"
#include "coop_local_layout.h"
#include "coop_local_prompt_live.h"
#include "coop_look.h"
#include "coop_pause_files.h"
#include "coop_png.h"
#include "coop_save.h"
#include "coop_save_root.h"
#include "coop_title.h"
#include "coop_title_menu.h"

namespace CoopCharSelectLive {

namespace {

namespace fs = std::filesystem;
using namespace CoopCharSelect;
using CoopCharacter::Character;
using CoopCharacter::Pick;

std::uint64_t NowMs() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

bool EnvOff(const char* name) {
    const std::string v = CoopFiles::Env(name);
    return v == "0" || v == "off";
}

CoopCharacter::Mode g_mode = CoopCharacter::Mode::off;   // Init
bool g_badge_on = true;
bool g_join_on = true;
bool g_continue_first_on = true;   // LICHII_COOP_CHARSELECT_CONTINUE_FIRST=0: the title's first order always (StartOf)

// --- The save folder (Hookshot patch 0008's hos_coop_fs_save_root): the record goes beside it ---
// (B119, RC3.0.1: through CoopSaveRoot, which never calls the exe's export on Longshot 3.1: there it keeps the save
// lock and the next save load hangs. coop_save_root.h; LICHII_COOP_SAVE_ROOT_SAFE=0: the exe's call as in RC3.0. On 3.1
// the folder stays the account's for the whole run, also after a network guest's switch to <folder>-coop: such a
// guest's choice is kept beside the account folder, not the co-op one)
std::optional<fs::path> SaveRoot() {
    const auto got = CoopSaveRoot::Get();
    if (!got || got->empty()) return std::nullopt;
    std::string root(*got);
#ifndef _WIN32
    // (Longshot on Linux gives the tail Windows' way: ".../longshot\save\<account>"; seen in the rc4 logs)
    std::replace(root.begin(), root.end(), '\\', '/');
#endif
    return CoopFiles::PathOf(root);
}
// The record: <save folder>.coop-characters.ini, beside the account's save folder (not inside it, so the game's own
// save files and the host's save transfer never see it). A guest's co-op folder (<folder>-coop) has its own.
std::optional<fs::path> RecordPath() {
    auto root = SaveRoot();
    if (!root) return std::nullopt;
    fs::path p = *root;
    if (p.filename().empty()) p = p.parent_path();
    return p.parent_path() / (p.filename().string() + "." + kRecordFile);
}
std::vector<SlotTime> Slots() {
    std::vector<SlotTime> out;
    const auto root = SaveRoot();
    if (!root) return out;
    std::error_code ec;
    for (fs::directory_iterator it(*root, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name.rfind("slot_", 0) != 0 || name.find('.') != std::string::npos) continue;
        std::error_code e2;
        const auto t = fs::last_write_time(it->path() / "progress.sav", e2);
        if (e2) continue;
        out.push_back({name, static_cast<std::int64_t>(t.time_since_epoch().count())});
    }
    return out;
}

// --- Everything below under g_mutex (pad thread, frame thread, draw thread) ---
std::mutex g_mutex;
Selector g_sel;
std::array<Keys, CoopCharacter::kMostSeats> g_keys{};
TitleGate g_gate;
bool g_by_auto = false;           // the selector held AutoLoad's A (its next A goes in by itself)
std::uint64_t g_p1_mask = 0;      // player 1's buttons held when it closed: not passed on until let go
std::uint64_t g_last_raw = 0;     // player 1's last buttons (for A's press)
std::uint64_t g_auto_last = 0;    // what the title's step added last poll
bool g_menu_wanted = false;
std::vector<int> g_seats;         // the local extra players in play (Frame)
std::array<bool, CoopCharacter::kMostSeats> g_join_asked{};
std::string g_worn_tunic = "green";
// Files (read and written on the frame thread only)
std::string g_record;             // the record's text, as read last
std::optional<std::string> g_newest;   // the newest slot (Continue's likely file)
bool g_has_save = false;          // the account has a save: the title shows Continue first
std::optional<std::string> g_session_slot;   // the save being played (Continue's likely file, then the one written)
std::vector<Pick> g_badge;        // the newest slot's characters when it is a co-op save
bool g_local_armed = false;       // coop-options.ini local_coop = on (the Local co-op page's switch)
std::uint64_t g_files_ms = 0;
struct Write {
    std::vector<Panel> picks;
};
std::optional<Write> g_write;     // the choice, to be written by Frame
struct Watch {
    std::vector<SlotTime> before;
    std::vector<Panel> picks;
};
std::optional<Watch> g_watch;     // which slot the choice belongs to: the one the game writes next
std::uint64_t g_watch_ms = 0;
bool g_said_no_root = false;

bool CoopOnLocked() {
    const bool local = !g_seats.empty() || g_local_armed || CoopLocal::Get().state != CoopLocal::State::Off;
    if (g_mode == CoopCharacter::Mode::split) return local;
    return local || CoopSave::SessionLive();
}

Pick Preselect(int seat, const std::optional<std::string>& slot) {
    if (const auto r = Recorded(g_record, slot, seat)) return *r;
    return DefaultFor(seat, seat == 0 ? g_worn_tunic : std::string_view());
}

PadIn PadOfSeat(int seat) {
    PadIn in;
    if (seat <= 0) return in;
    auto* game = CoopLocalGame::Installed();
    std::uint64_t b = 0;
    std::int32_t st[4] = {};
    if (game != nullptr && game->ReadPad(seat, &b, st)) {
        in.buttons = b;
        in.lx = st[0];
        in.ly = st[1];
    }
    return in;
}

void OpenLocked(Why why, const PadIn& p1, bool with_p1) {
    std::vector<Panel> panels;
    // The save each seat's pick is shown from: Continue's likely file; none for a new game; in play (the co-op menu,
    // a join) the save being played, so player 2 gets the character kept with that save.
    if (why == Why::title_continue) g_session_slot = g_newest;
    else if (why == Why::title_new) g_session_slot.reset();
    const std::optional<std::string> slot = g_session_slot;
    if (with_p1) panels.push_back({0, Preselect(0, slot)});
    for (const int k : g_seats) {
        if (k > 0 && k < CoopCharacter::kMostSeats) panels.push_back({k, Preselect(k, slot)});
    }
    g_sel.Open(why, panels);
    for (const auto& p : g_sel.panels()) {
        g_keys[static_cast<std::size_t>(p.seat)].Arm(p.seat == 0 ? p1 : PadOfSeat(p.seat));
        CoopCharacter::SetPicking(p.seat, p.seat != 0);
    }
    static constexpr const char* kWhy[] = {"New Game on the title", "Continue on the title", "the co-op menu",
                                           "a local player joined"};
    LOG_INFO(Core, "coop: character selector: open for {} player(s) ({}){}", g_sel.panels().size(),
             kWhy[static_cast<int>(why)], slot ? " (the save " + *slot + "'s choice first)" : "");
}

// Player 1's tunic: worn as a CoopLook (your own Link repainted, saved, sent to the others) when it differs.
void WearP1(const Pick& p) {
    if (p.character != Character::link) return;
    CoopLook::Look look = CoopLook::Shown();
    if (CoopLook::TunicName(look[CoopLook::Part::tunic]) == p.tunic) return;
    look[CoopLook::Part::tunic] = CoopColors::Parse(p.tunic);
    CoopLook::SetPending(look);
    CoopLook::ApplyOnUnpause();
}

void FinishLocked(std::uint64_t now) {
    const Why why = g_sel.why();
    const auto picks = g_sel.Take();
    std::string line;
    for (const auto& p : picks) {
        CoopCharacter::Set(p.seat, p.pick);
        CoopCharacter::SetPicking(p.seat, false);
        if (p.seat == 0) WearP1(p.pick);
        line += fmt::format("{}P{} {}", line.empty() ? "" : ", ", p.seat + 1, CoopCharacter::Text(p.pick));
    }
    LOG_INFO(Core, "coop: character selector: chosen: {}", line);
    if (why == Why::title_new || why == Why::title_continue) g_gate.Done(g_by_auto, now);
    if (why == Why::menu && CoopTitle::MenuUp()) g_gate.Done(true, now);   // (chosen at the title: Continue goes on)
    if (g_write) {
        g_write->picks.insert(g_write->picks.end(), picks.begin(), picks.end());
    } else {
        g_write = Write{picks};
    }
}

void CancelLocked() {
    const Why why = g_sel.why();
    for (int s = 0; s < CoopCharacter::kMostSeats; ++s) CoopCharacter::SetPicking(s, false);
    g_sel.Close();
    if (why == Why::title_new || why == Why::title_continue) g_gate.Cancelled();
    LOG_INFO(Core, "coop: character selector: closed with B (nothing changed)");
}

// (fixes4) Each change on a panel, said in the log, so a round can tell a press that never came from one the panel
// dropped (round M11a: player 2's "right" was never put in by the test pad). Local co-op only.
// LICHII_COOP_CHARSELECT_PRESS_LOG=0: silent.
bool g_press_log_on = true;
int g_press_said = 0;
void SayPress(int seat, Selector::Result r) {
    if (!g_press_log_on || g_press_said >= 200) return;
    // (local co-op only: a normal co-op launch logs as before)
    if (g_seats.empty() && !g_local_armed && CoopLocal::Get().state == CoopLocal::State::Off) return;
    if (r != Selector::Result::changed && r != Selector::Result::ready && r != Selector::Result::unready) return;
    const Panel* p = g_sel.PanelOf(seat);
    if (p == nullptr) return;
    g_press_said++;
    LOG_INFO(Core, "coop: character selector: P{} {}{}", seat + 1, CoopCharacter::Text(p->pick),
             r == Selector::Result::ready     ? " (ready)"
             : r == Selector::Result::unready ? " (not ready)"
             : p->row == Row::tunic           ? " (tunic row)"
                                              : "");
}

void Handle(Selector::Result r, std::uint64_t now) {
    if (r == Selector::Result::done) FinishLocked(now);
    else if (r == Selector::Result::cancelled) CancelLocked();
}

// Whether player 1's pad belongs to the selector now (held back from the game).
bool HoldsP1Locked() {
    return g_sel.open() && g_sel.Has(0);
}

TitleGate::In TitleIn(std::uint64_t now) {
    TitleGate::In in;
    in.title_up = CoopTitle::MenuUp();
    in.focused = in.title_up ? CoopTitle::FocusedButton() : -1;
    in.coop_on = CoopOnLocked();
    in.now_ms = now;
    in.continue_first = g_continue_first_on && g_has_save;
    return in;
}

}  // namespace

void Init() {
    g_mode = CoopCharacter::EnvMode();
    g_badge_on = !EnvOff("LICHII_COOP_CHARSELECT_BADGE");
    g_join_on = !EnvOff("LICHII_COOP_CHARSELECT_JOIN");
    g_continue_first_on = !EnvOff("LICHII_COOP_CHARSELECT_CONTINUE_FIRST");
    g_press_log_on = !EnvOff("LICHII_COOP_CHARSELECT_PRESS_LOG");
    LOG_INFO(Core, "coop: character selector: {}{}{}{}",
             g_mode == CoopCharacter::Mode::off     ? "off (LICHII_COOP_CHARSELECT=0)"
             : g_mode == CoopCharacter::Mode::split ? "on with local co-op only (LICHII_COOP_CHARSELECT=split)"
                                                    : "on whenever co-op is on (LICHII_COOP_CHARSELECT=0 turns it off)",
             g_mode != CoopCharacter::Mode::off && !g_badge_on ? ", no title badge" : "",
             g_mode != CoopCharacter::Mode::off && !g_join_on ? ", not asked on a local join" : "",
             g_mode != CoopCharacter::Mode::off && !CoopSaveRoot::Available()
                 ? "; this Hookshot has no save-folder export (patch 0008): choices are not kept with the save"
                 : "");
}

bool MenuRow() {
    return CoopCharacter::EnvMode() != CoopCharacter::Mode::off;   // (asked before Init too)
}

void OpenFromMenu() {
    if (g_mode == CoopCharacter::Mode::off) return;
    std::lock_guard lock(g_mutex);
    g_menu_wanted = true;
}

std::uint64_t PadBefore(std::uint64_t buttons, std::int32_t stick[4]) {
    if (g_mode == CoopCharacter::Mode::off) return buttons;
    const std::uint64_t now = NowMs();
    const std::uint64_t raw = buttons;
    const PadIn p1{raw, stick ? stick[0] : 0, stick ? stick[1] : 0};
    std::lock_guard lock(g_mutex);
    g_p1_mask &= raw;
    const TitleGate::In in = TitleIn(now);
    g_gate.See(in);
    if (g_menu_wanted) {
        g_menu_wanted = false;
        if (!g_sel.open()) {
            g_by_auto = false;
            OpenLocked(Why::menu, p1, true);
        } else if (!g_sel.Has(0)) {
            g_sel.Add({0, Preselect(0, g_session_slot)});
            g_keys[0].Arm(p1);
        }
    }
    const bool a_new = (raw & kA) != 0 && (g_last_raw & kA) == 0 && (g_p1_mask & kA) == 0;
    g_last_raw = raw;
    if (!g_sel.open() && a_new) {
        if (const auto why = g_gate.OnA(in, false)) {
            g_by_auto = false;
            OpenLocked(*why, p1, true);
        }
    }
    bool held = false;
    if (g_sel.open()) {
        held = HoldsP1Locked();
        if (held) {
            const Selector::Result r = g_sel.Press(0, g_keys[0].Step(p1, now));
            SayPress(0, r);
            Handle(r, now);
        }
        // The local extra players' panels, each with its own pad (read whether it is taken or not).
        for (int s = 1; s < CoopCharacter::kMostSeats && g_sel.open(); ++s) {
            if (!g_sel.Has(s)) continue;
            const Selector::Result r = g_sel.Press(s, g_keys[static_cast<std::size_t>(s)].Step(PadOfSeat(s), now));
            SayPress(s, r);
            Handle(r, now);
        }
        if (held && !g_sel.open()) g_p1_mask = raw;   // (closed on this press: the press stays with us until let go)
    }
    if (held) {
        if (stick) stick[0] = stick[1] = stick[2] = stick[3] = 0;
        buttons = 0;
    }
    buttons &= ~g_p1_mask;
    if (g_gate.PressNow((raw & kA) != 0, now)) {
        buttons |= kA;   // the start goes on: the A the selector took, given back
    }
    return buttons;
}

std::uint64_t PadAfter(std::uint64_t buttons, std::uint64_t before, std::int32_t stick[4]) {
    if (g_mode == CoopCharacter::Mode::off) return buttons;
    const std::uint64_t now = NowMs();
    std::lock_guard lock(g_mutex);
    const std::uint64_t added = buttons & ~before;   // the title's own step put these in (AutoLoad's A)
    const bool auto_a = (added & kA) != 0 && (g_auto_last & kA) == 0;
    g_auto_last = added;
    if (!g_sel.open() && auto_a) {
        if (const auto why = g_gate.OnA(TitleIn(now), true)) {
            g_by_auto = true;
            OpenLocked(*why, PadIn{g_last_raw, 0, 0}, true);
        }
    }
    if (HoldsP1Locked()) {
        if (stick) stick[0] = stick[1] = stick[2] = stick[3] = 0;
        return 0;
    }
    return buttons;
}

void Frame() {
    if (g_mode == CoopCharacter::Mode::off) return;
    const std::uint64_t now = NowMs();
    // The local extra players now (the frame thread is theirs).
    std::vector<int> seats;
    for (const auto& s : CoopLocalGame::Seats()) seats.push_back(s.player);
    std::sort(seats.begin(), seats.end());
    std::optional<Write> write;
    bool files_due = false;
    {
        std::lock_guard lock(g_mutex);
        g_worn_tunic = CoopLook::TunicName(CoopLook::Shown()[CoopLook::Part::tunic]);
        for (const int k : g_seats) {
            if (std::find(seats.begin(), seats.end(), k) != seats.end()) continue;
            // gone: their panel goes, their choice is forgotten (consumers go back to their own default)
            Handle(g_sel.Drop(k), now);
            CoopCharacter::SetPicking(k, false);
            CoopCharacter::Clear(k);
            g_join_asked[static_cast<std::size_t>(k)] = false;
        }
        for (const int k : seats) {
            if (k <= 0 || k >= CoopCharacter::kMostSeats) continue;
            const bool fresh = std::find(g_seats.begin(), g_seats.end(), k) == g_seats.end();
            if (!fresh || g_join_asked[static_cast<std::size_t>(k)]) continue;
            g_join_asked[static_cast<std::size_t>(k)] = true;
            if (!g_join_on) continue;
            const Panel panel{k, Preselect(k, g_session_slot)};
            if (g_sel.open()) {
                g_sel.Add(panel);
            } else {
                g_by_auto = false;
                g_sel.Open(Why::join, {panel});
                LOG_INFO(Core, "coop: character selector: player {} joined: they pick with their own controller{}", k + 1,
                         g_session_slot ? " (the save " + *g_session_slot + "'s choice first)" : "");
            }
            g_keys[static_cast<std::size_t>(k)].Arm(PadOfSeat(k));
            CoopCharacter::SetPicking(k, true);
        }
        g_seats = seats;
        write = std::move(g_write);
        g_write.reset();
        // (only on the title, while a choice waits for its save, or right after a choice: nothing in plain play)
        files_due = write.has_value() || (now - g_files_ms >= 2000 && (g_watch.has_value() || CoopTitle::MenuUp()));
        if (files_due) g_files_ms = now;
    }
    if (!files_due) return;
    // Files: the record, the slots, the Local co-op switch (every 2 s, and at once after a choice).
    const auto path = RecordPath();
    std::string record = path ? CoopFiles::ReadText(*path) : std::string();
    const auto slots = Slots();
    if (write && path) {
        for (const auto& p : write->picks) record = Remember(record, std::nullopt, p.seat, p.pick);
        CoopFiles::WriteText(*path, record);
    } else if (write && !g_said_no_root) {
        g_said_no_root = true;
        LOG_INFO(Core, "coop: character selector: no save folder known (Hookshot without patch 0008): the choice "
                       "is used for this run only");
    }
    std::optional<std::string> played;
    {
        std::lock_guard lock(g_mutex);
        if (write) {
            // The choice belongs to the save the game writes next (the one being played: it saves at every door).
            // (a later choice, player 2's after player 1's at the title, joins the one waiting: both kept)
            if (g_watch) g_watch->picks = MergePicks(g_watch->picks, write->picks);
            else g_watch = Watch{slots, write->picks};
            g_watch_ms = now;
        } else if (g_watch) {
            played = PlayedSlot(g_watch->before, slots);
        }
    }
    if (played && path) {
        std::vector<Panel> picks;
        {
            std::lock_guard lock(g_mutex);
            picks = g_watch ? g_watch->picks : std::vector<Panel>{};
            g_watch.reset();
        }
        for (const auto& p : picks) record = Remember(record, *played, p.seat, p.pick);
        CoopFiles::WriteText(*path, record);
        {
            std::lock_guard lock(g_mutex);
            g_session_slot = played;   // (the save being played, for a later join or the co-op menu)
        }
        LOG_INFO(Core, "coop: character selector: the choice is kept with the save {} (a co-op save now)", *played);
    }
    const auto newest = Newest(slots);
    std::vector<Pick> badge = newest ? SaveCharacters(record, *newest) : std::vector<Pick>{};
    bool armed = false;
    if (const auto kit = CoopFiles::FindKit()) {
        const std::string options = CoopFiles::ReadText(*kit / "coop-options.ini");
        const auto v = CoopTitleMenu::IniGet(options, "local_coop");
        armed = v && (*v == "on" || *v == "1" || *v == "yes");
        // (menujoin's own switches: LICHII_COOP_LOCAL_MENU=0 or LICHII_COOP_LOCAL=0 mean the saved line arms nothing)
        armed = armed && CoopLocalMenu::MenuOn() && !CoopLocalMenu::EnvNow().forced_off;
    }
    std::lock_guard lock(g_mutex);
    g_record = std::move(record);
    g_newest = newest;
    g_has_save = !slots.empty();
    g_badge = std::move(badge);
    g_local_armed = armed;
}

// ---------------------------------------------------------------------------------------------- drawing

namespace {

constexpr std::uint32_t Rgba(int r, int g, int b, int a) {
    return CoopDraw::Rgba(r, g, b, a);
}
constexpr std::uint32_t kGold = CoopDraw::kHighlight;
constexpr std::uint32_t kWhite = Rgba(255, 255, 255, 255);
constexpr std::uint32_t kDimText = Rgba(200, 190, 170, 255);

// The pictures (draw thread only).
struct Art {
    bool tried = false;
    int panel = 0, window = 0, cursor = 0, arrow = 0, key_a = 0, key_b = 0, badge = 0, saria = 0;
    std::optional<CoopPng::Image> link;   // recoloured per tunic on first use
    std::map<std::string, int> link_by_tunic;
};
Art g_art;

void LoadArt(const HosCoopDraw& d) {
    g_art.tried = true;
    if (!d.image || !d.draw_image) return;
    const auto dir = CoopHud::Folder();
    if (!dir) return;
    const fs::path folder = *dir / "charselect";
    std::string missing;
    // (coop_draw_budget.h: the panel and the characters are needed; the frame, cursor, arrows, keys and badge are
    // made only while room stays for the P2 HUD, each drawn plainly without its picture)
    std::string skipped;
    const auto load = [&](const char* name, bool optional) {
        const auto img = CoopPng::Load(folder / name);
        if (!img) {
            missing += std::string(missing.empty() ? "" : ", ") + name;
            return 0;
        }
        const int id = CoopDrawBudget::Make(d, img->width, img->height, img->rgba.data(), optional);
        if (id == 0) skipped += std::string(skipped.empty() ? "" : ", ") + name;
        return id;
    };
    g_art.panel = load("panel.png", false);
    g_art.saria = load("saria.png", false);
    g_art.window = load("window.png", true);
    g_art.cursor = load("cursor.png", true);
    g_art.arrow = load("arrow.png", true);
    g_art.key_a = load("key-a.png", true);
    g_art.key_b = load("key-b.png", true);
    g_art.badge = load("badge.png", true);
    if (!skipped.empty())
        LOG_INFO(Core, "coop: character selector: {} drawn plainly (the overlay's picture budget: {} of {} used)", skipped,
                 CoopDrawBudget::The().Used(), CoopDrawBudget::The().Cap());
    g_art.link = CoopPng::Load(folder / "link.png");
    if (!g_art.link) missing += std::string(missing.empty() ? "" : ", ") + "link.png";
    if (missing.empty()) {
        LOG_INFO(Core, "coop: character selector: the game's pictures loaded ({})", folder.string());
    } else {
        LOG_INFO(Core, "coop: character selector: {} not in {} (tools/puppet_pack/charselect_art.py): those parts "
                       "are drawn plainly", missing, folder.string());
    }
}

int LinkImage(const HosCoopDraw& d, const std::string& tunic) {
    if (!g_art.link) return 0;
    if (const auto it = g_art.link_by_tunic.find(tunic); it != g_art.link_by_tunic.end()) return it->second;
    std::vector<std::uint8_t> px = g_art.link->rgba;
    if (tunic != "green") {
        if (const auto rgb = CoopColors::Parse(tunic)) Recolour(px, *rgb);
    }
    // (the first tunic's picture is needed; another tunic's only while room stays: else the plain tunic circle)
    const int id = CoopDrawBudget::Make(d, g_art.link->width, g_art.link->height, px.data(), !g_art.link_by_tunic.empty());
    g_art.link_by_tunic[tunic] = id;
    return id;
}

// Text as the game's HUD draws it: a soft dark rim and a drop shadow (coop_draw.cpp GameText).
void Text(const HosCoopDraw& d, float x, float y, float px, std::uint32_t fill, const std::string& s) {
    const int a = static_cast<int>(fill >> 24);
    const float o = std::max(1.0f, px / 16.0f);
    const std::uint32_t rim = Rgba(0, 0, 0, 70 * a / 255);
    static constexpr float kAround[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (const auto& k : kAround) d.text(d.user, x + k[0] * o * 0.8f, y + k[1] * o * 0.8f, px, rim, s.c_str());
    d.text(d.user, x + o, y + o * 1.3f, px, Rgba(0, 0, 0, 150 * a / 255), s.c_str());
    d.text(d.user, x, y, px, fill, s.c_str());
}
float Width(const HosCoopDraw& d, float px, const std::string& s) {
    return d.text_width ? d.text_width(d.user, px, s.c_str()) : px * 0.55f * static_cast<float>(s.size());
}
void Centre(const HosCoopDraw& d, float cx, float y, float px, std::uint32_t fill, const std::string& s) {
    Text(d, cx - Width(d, px, s) / 2, y, px, fill, s);
}
// Served button font (cache/prompts/External.bfotf.zs) so Play/OK and Back/Change prompts follow the active controller face.
std::optional<std::pair<int, CoopLocalItemSlot::Scale>> KeysFontNow(const HosCoopDraw& d) {
    static const bool on = CoopLocalGuideSets::GlyphsOn();
    if (!on || d.use_font == nullptr) return std::nullopt;
    static CoopLocalItemSlot::KeysFont<HosCoopDraw> served(CoopLocalItemSlot::ServedFontPath());
    return served.Get(d, nullptr);
}

// A key prompt: the game's served button glyph (or static key picture / plain letter fallback) on a dark round base, then the word.
float Prompt(const HosCoopDraw& d, int text_font, int seat, float x, float cy, float px, int key_img, const char* letter,
             const std::string& word) {
    const float r = px * 0.62f;
    const auto keys_font = KeysFontNow(d);
    const std::string g8 = keys_font ? CoopLocalPromptLive::Glyph(seat, letter) : std::string();
    bool drew_glyph = false;
    if (!g8.empty()) {
        d.circle(d.user, x + r, cy, r * 0.92f, Rgba(0, 0, 0, 180), 0.0f);
        CoopLocalItemSlot::Cap c;
        c.x = x + r, c.y = cy, c.em = (2.0f * r) / 0.62f, c.glyph = g8;
        drew_glyph = CoopLocalItemSlot::DrawGlyph(d, keys_font, c, kWhite);
        if (d.use_font) d.use_font(d.user, text_font);
    }
    if (!drew_glyph) {
        d.circle(d.user, x + r, cy, r, Rgba(0, 0, 0, 150), 0.0f);
        d.circle(d.user, x + r, cy, r, Rgba(255, 255, 255, 220), std::max(1.0f, px / 14.0f));
        if (key_img != 0) {
            d.draw_image(d.user, key_img, x + r - r * 0.8f, cy - r * 0.8f, x + r + r * 0.8f, cy + r * 0.8f, kWhite);
        } else {
            Centre(d, x + r, cy - px * 0.5f, px * 0.8f, kWhite, letter);
        }
    }
    Text(d, x + 2 * r + px * 0.35f, cy - px * 0.55f, px, kWhite, word);
    return x + 2 * r + px * 0.35f + Width(d, px, word) + px;
}

void DrawPanel(const HosCoopDraw& d, int text_font, const Box& b, const Panel& p, bool title_flow) {
    const float u = b.h() / 440.0f;
    // The game's menu panel, else a dark plate with a gold rim.
    if (g_art.panel != 0) {
        d.draw_image(d.user, g_art.panel, b.x0, b.y0, b.x1, b.y1, Rgba(255, 255, 255, 245));
    } else {
        d.rect(d.user, b.x0, b.y0, b.x1, b.y1, Rgba(28, 22, 14, 235), 8 * u);
        d.rect(d.user, b.x0 + 3 * u, b.y0 + 3 * u, b.x1 - 3 * u, b.y0 + 5 * u, Rgba(255, 206, 82, 160), 0);
    }
    const float cx = (b.x0 + b.x1) / 2;
    // Heading strip: "Player N"
    const float hy0 = b.y0 + 14 * u, hy1 = hy0 + 44 * u;
    if (g_art.window != 0) d.draw_image(d.user, g_art.window, b.x0 + 16 * u, hy0, b.x1 - 16 * u, hy1, Rgba(14, 10, 6, 200));
    Centre(d, cx, hy0 + 8 * u, 26 * u, kGold, "Player " + std::to_string(p.seat + 1));
    // The picture of the choice
    const bool link = p.pick.character == Character::link;
    const float pic = 170 * u, py0 = hy1 + 14 * u;
    const int img = link ? 0 : g_art.saria;
    d.circle(d.user, cx, py0 + pic / 2, pic * 0.56f, Rgba(0, 0, 0, 90), 0.0f);
    if (link) {
        if (const int li = LinkImage(d, p.pick.tunic); li != 0) {
            d.draw_image(d.user, li, cx - pic / 2, py0, cx + pic / 2, py0 + pic, kWhite);
        } else if (const auto rgb = CoopColors::Parse(p.pick.tunic)) {
            d.circle(d.user, cx, py0 + pic / 2, pic * 0.35f, Rgba((*rgb >> 16) & 0xFF, (*rgb >> 8) & 0xFF, *rgb & 0xFF, 255), 0.0f);
        }
    } else if (img != 0) {
        d.draw_image(d.user, img, cx - pic / 2, py0, cx + pic / 2, py0 + pic, kWhite);
    } else {
        d.circle(d.user, cx, py0 + pic / 2, pic * 0.35f, Rgba(90, 200, 90, 255), 0.0f);
    }
    // The rows: the character, and Link's tunic
    const float row_h = 46 * u, px = 26 * u;
    float ry = py0 + pic + 12 * u;
    const auto row = [&](bool focused, const std::string& label, const std::string& value) {
        if (focused && !p.ready) {
            if (g_art.cursor != 0) {
                d.draw_image(d.user, g_art.cursor, b.x0 + 18 * u, ry - 6 * u, b.x1 - 18 * u, ry + row_h + 6 * u,
                             Rgba(255, 206, 82, 170));
            } else {
                d.rect(d.user, b.x0 + 22 * u, ry, b.x1 - 22 * u, ry + row_h, Rgba(255, 206, 82, 60), 6 * u);
            }
        }
        const float ty = ry + (row_h - px) / 2;
        Text(d, b.x0 + 34 * u, ty, px * 0.8f, kDimText, label);
        const float vx = b.x0 + b.w() * 0.62f;
        Centre(d, vx, ty, px, focused ? kWhite : kDimText, value);
        if (focused && !p.ready) {
            const float aw = 26 * u, half = Width(d, px, value) / 2 + 10 * u;
            const float my = ry + row_h / 2;
            if (g_art.arrow != 0) {
                d.draw_image(d.user, g_art.arrow, vx - half - aw, my - aw / 2, vx - half, my + aw / 2, kGold);
                d.draw_image(d.user, g_art.arrow, vx + half + aw, my - aw / 2, vx + half, my + aw / 2, kGold);   // (mirrored)
            } else {
                d.triangle(d.user, vx - half, my - aw / 3, vx - half, my + aw / 3, vx - half - aw / 2, my, kGold);
                d.triangle(d.user, vx + half, my - aw / 3, vx + half + aw / 2, my, vx + half, my + aw / 3, kGold);
            }
        }
        ry += row_h + 4 * u;
    };
    row(p.row == Row::character, "Character", CoopCharacter::Name(p.pick.character));
    if (link) {
        std::string t = p.pick.tunic;
        if (!t.empty()) t[0] = static_cast<char>(t[0] - 'a' + 'A');
        row(p.row == Row::tunic, "Tunic", t);
    }
    // Prompts at the bottom
    const float py = b.y1 - 30 * u, ppx = 20 * u;
    if (p.ready) {
        Centre(d, cx, py - 44 * u, 26 * u, kGold, "Ready");
        Prompt(d, text_font, p.seat, b.x0 + 34 * u, py, ppx, g_art.key_b, "B", "Change");
    } else {
        float x = Prompt(d, text_font, p.seat, b.x0 + 34 * u, py, ppx, g_art.key_a, "A", title_flow ? "Play" : "OK");
        if (title_flow && p.seat == 0) Prompt(d, text_font, p.seat, x, py, ppx, g_art.key_b, "B", "Back");
    }
}

void DrawBadge(const HosCoopDraw& d, const std::vector<Pick>& chars) {
    const Box b = BadgeBox(d.width, d.height);
    const float u = b.h() / 46.0f;
    if (g_art.badge != 0) {
        d.draw_image(d.user, g_art.badge, b.x0, b.y0, b.x0 + 118 * u, b.y1, Rgba(20, 14, 8, 210));
    } else {
        d.rect(d.user, b.x0, b.y0, b.x0 + 118 * u, b.y1, Rgba(20, 14, 8, 200), 8 * u);
    }
    Centre(d, b.x0 + 59 * u, b.y0 + 9 * u, 26 * u, kGold, "Co-op");
    // Then each player's character: a small picture and the name
    float x = b.x0 + 128 * u;
    const float s = 40 * u;
    std::string names;
    for (const auto& c : chars) {
        const int img = c.character == Character::link ? LinkImage(d, c.tunic) : g_art.saria;
        if (img != 0) {
            d.draw_image(d.user, img, x, b.y0 + 3 * u, x + s, b.y0 + 3 * u + s, kWhite);
            x += s + 4 * u;
        }
        names += std::string(names.empty() ? "" : " + ") + CoopCharacter::Name(c.character);
    }
    Text(d, x + 6 * u, b.y0 + 11 * u, 22 * u, kWhite, names);
}

}  // namespace

bool Wanted() {
    if (g_mode == CoopCharacter::Mode::off) return false;
    std::lock_guard lock(g_mutex);
    if (g_sel.open()) return true;
    return g_badge_on && !g_badge.empty() && CoopTitle::MenuUp();
}

void Draw(const HosCoopDraw& d, const CoopDraw::Look& look) {
    if (g_mode == CoopCharacter::Mode::off) return;
    std::vector<Panel> panels;
    Why why = Why::menu;
    std::vector<Pick> badge;
    std::vector<int> seats;
    {
        std::lock_guard lock(g_mutex);
        if (g_sel.open()) {
            panels = g_sel.panels();
            why = g_sel.why();
        } else if (g_badge_on && !g_badge.empty() && CoopTitle::MenuUp()) {
            badge = g_badge;
        }
        seats = g_seats;
    }
    if (panels.empty() && badge.empty()) return;
    if (!g_art.tried) LoadArt(d);
    const int text_font = look.On() ? look.medium : 0;
    if (d.use_font) d.use_font(d.user, text_font);
    if (!badge.empty()) {
        DrawBadge(d, badge);
        if (d.use_font) d.use_font(d.user, 0);
        return;
    }
    const bool title_flow = why == Why::title_new || why == Why::title_continue;
    // Each player's panel in their own view while the views are split (a join during play), else side by side.
    std::vector<Box> views;
    auto* game = CoopLocalGame::Installed();
    if (game != nullptr && game->SplitNow()) {
        const auto st = CoopLocal::Get();
        const int players = 1 + static_cast<int>(seats.size());
        const auto place = CoopLocalLayout::Place(players, st.split, 10000, 10000);
        for (const auto& p : panels) {
            const auto at = std::find(seats.begin(), seats.end(), p.seat);
            const int view = p.seat == 0 ? 0 : at == seats.end() ? -1 : 1 + static_cast<int>(at - seats.begin());
            if (view < 0 || view >= place.count) {
                views.clear();
                break;
            }
            const auto& r = place.rect[static_cast<std::size_t>(view)];
            views.push_back({r.x / 10000.0f, r.y / 10000.0f, (r.x + r.w) / 10000.0f, (r.y + r.h) / 10000.0f});
        }
    }
    if (why != Why::join) {
        d.rect(d.user, 0, 0, d.width, d.height, Rgba(0, 0, 0, 150), 0);   // the game dimmed behind, as its menus
        const Picture pic = PictureOf(d.width, d.height);
        if (views.empty()) {
            Centre(d, pic.left + pic.width / 2, pic.top + 34 * pic.u, 34 * pic.u, kWhite,
                   panels.size() > 1 ? "Choose your characters" : "Choose your character");
        }
    }
    const auto boxes = PanelBoxes(d.width, d.height, panels.size(), views);
    {   // (the log: where the panels went, each time the set of panels or the split changes, ten times at most)
        static std::string said_last;
        static int said = 0;
        std::string where;
        for (std::size_t i = 0; i < panels.size() && i < boxes.size(); ++i)
            where += fmt::format("{}P{} at {:.0f},{:.0f}-{:.0f},{:.0f}", where.empty() ? "" : "; ", panels[i].seat + 1,
                                 boxes[i].x0, boxes[i].y0, boxes[i].x1, boxes[i].y1);
        where += fmt::format(" in {:.0f}x{:.0f}, {}", d.width, d.height, views.empty() ? "whole picture" : "per view");
        if (where != said_last && said < 10) {
            said_last = where;
            said++;
            LOG_INFO(Core, "coop: character selector: drawn: {} (pictures {} of {})", where, CoopDrawBudget::The().Used(),
                     CoopDrawBudget::The().Cap());
        }
    }
    for (std::size_t i = 0; i < panels.size() && i < boxes.size(); ++i) DrawPanel(d, text_font, boxes[i], panels[i], title_flow);
    if (d.use_font) d.use_font(d.user, 0);
}

}  // namespace CoopCharSelectLive
