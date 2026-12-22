// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: Saria in the pause screen's character close-up (coop_local_pause_saria.h).
#include "coop_local_pause_saria.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <span>
#include <system_error>

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_character.h"
#include "coop_colors.h"
#include "coop_local_game.h"
#include "coop_local_moments.h"
#include "coop_pose.h"
#ifdef LICHII_COOP
#include "coop_pack_dir.h"
#endif

namespace CoopLocalPauseSaria {

namespace {

bool Is(const char* v, std::string_view what) { return v != nullptr && std::string_view(v) == what; }

// The adult's head and eyes in the close-up (Switches::adult_look): ours unless this build has the close-up's whole
// body from her in-play puppet (coop_pause_body.h, another patch), which scales them itself.
// Round FF1 (2026-11-17): the adult look's head/eye writes made the adult close-up's head jump every 3.3 s and had no
// visible gain, so it is off by default in every build (LICHII_COOP_LOCAL_P2_PAUSE_SARIA_ADULT_LOOK=1 turns it on).
constexpr bool kAdultLookDefault = false;

std::string Hex(std::uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%llx", static_cast<unsigned long long>(v));
    return b;
}

template <typename T>
bool ReadAt(const Read& read, std::uint64_t address, T& out) {
    return address != 0 && read && read(address, &out, sizeof(T));
}

}  // namespace

// --- Switches -----------------------------------------------------------------------------------------------------

Switches Switches::From(const char* mode, const char* show_link, const char* actor, const char* debug,
                        const char* park) {
    Switches s;
    if (Is(mode, "0") || Is(mode, "off")) s.mode = Mode::off;   // (the game's Link, as before)
    else if (Is(mode, "always")) s.mode = Mode::always;
    else s.mode = Mode::owner;   // (unset, 1, on: the DEFAULT since round PD5/PD6, the manager way draws her)
    s.hide_link = !Is(show_link, "1");
    if (actor != nullptr) s.actor = actor;
    s.debug = Is(debug, "1");
    s.park_by_mask = !Is(park, "drop");
    s.wait_unhidden = Is(park, "show");
    return s;
}

Switches Switches::FromEnv() {
    Switches s = From(std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA"), std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_SHOW_LINK"),
                std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_ACTOR"), std::getenv("LICHII_COOP_DEBUG_LOCAL_PAUSE_SARIA"),
                std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_PARK"));
    s.follow_matrix = !Is(std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_FOLLOW"), "0");
    s.form = FormFrom(std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_CREATE"));
    {
        const char* face = std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_FACE");
        s.keep_face = !(Is(face, "0") || Is(face, "off") || Is(face, "link"));
        const char* look = std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_ADULT_LOOK");
        s.adult_look = Is(look, "1") || (!Is(look, "0") && kAdultLookDefault);
    }
    s.make_in_pause = Is(std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_MAKE"), "pause");
    s.way = Is(std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_WAY"), "director") ? Way::director : Way::manager;
    s.keep_hair = !Is(std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_HAIR"), "0");
    s.watch_minus = !Is(std::getenv("LICHII_COOP_PAUSE_SARIA_MINUS"), "0");
    s.body = CoopPauseBody::Switches::From(std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_BODY"),
                                           std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_BODY_DRAW"));
    s.body.TakeSteady(std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_BODY_STEADY"));   // (round M16b's jump)
    if (const char* f = std::getenv("LICHII_COOP_DEBUG_LOCAL_PAUSE_SARIA_BODY_FILE"); f != nullptr) s.body_file = f;
    s.tunic = CoopPauseTunic::Switches::FromEnv();
    if (const char* p = std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_PROBE"); p != nullptr && std::string_view(p).rfind("world-bit", 0) == 0) {
        const std::string_view v(p);
        s.probe_from = v.size() > 10 && v[9] == ':' ? std::max(1, std::atoi(p + 10)) : 1;
    }
    return s;
}

CoopPuppet::Target::Form Switches::FormFrom(const char* v) {
    if (Is(v, "director")) return CoopPuppet::Target::Form::director;
    if (Is(v, "menu98")) return CoopPuppet::Target::Form::menu98;
    return CoopPuppet::Target::Form::menu;   // (unset or anything else: the game's close-up create form)
}

const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// --- The preview ---------------------------------------------------------------------------------------------------

std::optional<bool> PreviewAdult(std::string_view name) {
    if (name == kChildPreview) return false;
    if (name == kAdultPreview) return true;
    return std::nullopt;
}

bool PackHasActor(const std::string& title_dir, std::string_view actor) {
    if (actor.empty() || actor.find('/') != std::string_view::npos || actor.find('\\') != std::string_view::npos) return false;
    std::error_code ec;
    const std::string file = std::string(actor) + ".pack.zs";
    for (const auto& mod : std::filesystem::directory_iterator(title_dir, ec)) {
        std::error_code ec2;
        if (std::filesystem::is_regular_file(mod.path() / "romfs" / "Pack" / "Actor" / file, ec2)) return true;
    }
    return false;
}

std::string NameOf(const Read& read, std::uint64_t actor) {
    std::uint64_t text = 0;
    if (!ReadAt(read, actor + walk::kName, text) || text == 0) return {};
    // Up to each 8-byte boundary at a time, so no read passes a page end the name does not reach.
    std::string name;
    std::uint64_t at = text;
    while (name.size() < 64) {
        char step[8] = {};
        const std::size_t count = 8 - static_cast<std::size_t>(at % 8);
        if (!read(at, step, count)) return {};
        for (std::size_t i = 0; i < count; ++i) {
            if (step[i] == 0) return name;
            name += step[i];
        }
        at += count;
    }
    return {};
}

bool IsPreview(const Read& read, std::uint64_t actor, std::string* name, bool asleep_ok) {
    std::uint32_t state = 0;
    if (actor == 0 || !ReadAt(read, actor + CoopPuppet::addr::kActorState, state) ||
        (state != CoopPuppet::addr::kStatePresent && !(asleep_ok && state == kStateAsleep))) {
        return false;
    }
    std::string n = NameOf(read, actor);
    if (!PreviewAdult(n)) return false;
    if (name) *name = std::move(n);
    return true;
}

std::uint64_t FindPreview(const Read& read, std::uint64_t main_base, std::string* name) {
    std::uint64_t manager = 0, lists = 0, node = 0;
    if (main_base == 0 || !ReadAt(read, main_base + walk::kManagerPtr, manager) || manager == 0 ||
        !ReadAt(read, manager + walk::kLists, lists) || lists == 0) {
        return 0;
    }
    const std::uint64_t head = lists + walk::kHead;
    if (!ReadAt(read, head, node)) return 0;
    for (std::size_t n = 0; node != 0 && node != head && n < walk::kMost; ++n) {
        std::uint64_t owner = 0, next = 0;
        if (!ReadAt(read, node + walk::kOwner, owner) || !ReadAt(read, node, next)) return 0;
        if (owner + walk::kNode == node && IsPreview(read, owner, name, true)) return owner;   // (an actor's own node)
        node = next;
    }
    return 0;
}

std::uint64_t PouchManager(const Read& read, std::uint64_t main_base) {
    std::uint64_t owner = 0, manager = 0;
    if (main_base == 0 || !ReadAt(read, main_base + pouch::kOwnerPtr, owner) || owner == 0 ||
        !ReadAt(read, owner + pouch::kManager, manager)) {
        return 0;
    }
    return manager;
}

// --- The owner ---------------------------------------------------------------------------------------------------

int Owner::Step(bool open, std::int64_t now_ms,
                const std::array<std::optional<std::uint64_t>, CoopLocalInput::kMostExtra>& pads, int lock) {
    const std::uint64_t open_mask = TheSwitches().watch_minus ? (kPlus | kMinus) : kPlus;
    for (std::size_t i = 0; i < pads.size(); ++i) {
        const std::uint64_t b = pads[i].value_or(0);
        if ((b & ~was_[i] & open_mask) != 0) plus_ms_[i] = now_ms;
        was_[i] = b;
    }
    if (!open) {
        open_ = false;
        owner_ = -1;
        return owner_;
    }
    if (open_) {   // (kept for as long as it is open; a plus pressed in it closes it, it opens no next one)
        for (auto& at : plus_ms_) at = 0;
        return owner_;
    }
    open_ = true;
    owner_ = 0;
    std::int64_t best = 0;
    for (std::size_t i = 0; i < plus_ms_.size(); ++i) {
        const std::int64_t at = plus_ms_[i];
        if (at > 0 && now_ms >= at && now_ms - at <= kOpenWindowMs && at > best) {
            best = at;
            owner_ = static_cast<int>(i) + 1;
        }
    }
    if (owner_ == 0 && lock >= 1 && lock <= CoopLocalInput::kMostExtra) owner_ = lock;
    for (auto& at : plus_ms_) at = 0;   // (a press opens one menu only)
    return owner_;
}

// --- The plan ----------------------------------------------------------------------------------------------------------

std::string Planner::ActorFor(const Switches& sw, bool adult) {
    if (sw.actor == kPuppet) return std::string(kActor);
    if (!sw.actor.empty()) return sw.actor;
    return std::string(adult ? kPouchAdult : kPouchChild);
}

std::optional<CoopPuppet::Target> Planner::Plan(const In& in, const CoopPuppet::Planner& dress) {
    showing_ = 0;
    if (sw_.mode == Switches::Mode::off || !in.actor_ok) return std::nullopt;   // (no actor of hers: the game's Link)
    const bool saria_now = std::any_of(in.saria.begin(), in.saria.end(), [](bool b) { return b; });
    if (saria_now) {
        any_ = true;
        saria_ms_ = in.now_ms;
    } else if (!any_ || in.now_ms - saria_ms_ > kKeepMs) {
        any_ = false;
        made_ = false;
        last_.reset();
        turn_.reset();
        return std::nullopt;   // (never or no longer a Saria seat: the Director deletes her)
    }
    const bool readable = in.preview != 0 && in.position.has_value();
    if (readable) {
        last_ = in.position;
        turn_ = in.rotation ? CoopPuppet::QuatToMatrix(*in.rotation) : CoopPuppet::Mat3{1, 0, 0, 0, 1, 0, 0, 0, 1};
    }
    // (no preview seen yet: it is only in the actor list while a menu is open. She is made now anyway, parked below the
    // scene's origin where the close-up stands, so the first pause has her: nothing is made while the world is frozen)
    const Vec3 origin{0.0f, 0.0f, 0.0f};

    int seat = 0;
    if (saria_now && in.menu_open) {
        if (sw_.mode == Switches::Mode::always) {
            for (int k = 1; k <= CoopLocalInput::kMostExtra && seat == 0; k++)
                if (in.saria[static_cast<std::size_t>(k - 1)]) seat = k;
        } else if (in.owner >= 1 && in.owner <= CoopLocalInput::kMostExtra &&
                   in.saria[static_cast<std::size_t>(in.owner - 1)]) {
            seat = in.owner;
        }
    }

    if (sw_.make_in_pause && !made_) {
        if (seat == 0 || !readable) return std::nullopt;   // (not yet: first made in her player's pause screen)
        made_ = true;
    }
    CoopPuppet::Target t;
    t.number = kNumber;
    t.child = !in.adult;   // (the save's age: the close-up's own name read "PouchPlayer_Adult" on a kid save, M12a)
    t.actor = ActorFor(sw_, in.adult);
    t.position = last_.value_or(origin);
    if (turn_) t.rotation = *turn_;
    if (readable) {
        t.gear = in.gear;
        t.drawn = in.drawn;
    }
    if (t.child) CoopPuppet::Planner::DropAdultArmor(t.gear);
    if (sw_.actor == kPuppet) dress.DressSaria(t, in.outfit, in.gear_rules);
    t.form = sw_.actor == kPuppet ? CoopPuppet::Target::Form::director : sw_.form;   // (a pouch actor as the game makes its own)
    if (seat != 0 && readable) {
        t.source = in.preview;
        t.show = CoopPuppet::Show::show;
        t.why = "her player's pause screen";
        showing_ = seat;
    } else if (sw_.park_by_mask) {
        // (waits on the close-up's place, hidden by her model's mask in the cave: while the pause freezes the world her
        // calc does not run, so a place given then never reaches her model; PS3 dumps)
        t.show = CoopPuppet::Show::show;
        t.why = "waiting on the close-up, hidden";
    } else {
        t.show = CoopPuppet::Show::hide;
        t.why = "no pause screen of hers";
    }
    return t;
}

// --- The cave ----------------------------------------------------------------------------------------------------------

namespace {

struct Hidden {
    std::uint64_t preview = 0;
    std::uint64_t model = 0;
    std::vector<std::uint64_t> pieces;
    std::uint64_t log_ms = 0;
};
Hidden g_hidden;   // calc thread only
std::atomic<std::uint64_t> g_main_base{0};   // (AddTargets', for the debug dump of the pouch manager)
struct Probe {
    bool was_on = false;
    int shows = 0;              // her shows so far (the PROBE switch's N)
    std::uint64_t cleared = 0;  // her model whose world bit the probe cleared (0: none)
};
Probe g_probe;   // calc thread only

Read ReadOf(CoopPuppet::Guest& guest) {
    return [&guest](std::uint64_t a, void* out, std::size_t n) { return guest.Read(a, out, n); };
}

void Restore(CoopPuppet::Guest& guest, const std::function<void(const std::string&)>& say) {
    if (g_hidden.preview == 0) return;
    // (a preview the game deleted is never written; one asleep is: the menu closed before this frame saw it, M12a/PS2,
    // and it is woken at the same address with our bit still set)
    if (IsPreview(ReadOf(guest), g_hidden.preview, nullptr, true)) {
        CoopLocalSaria::SetModelHidden(guest, CoopColors::ModelOf(guest, g_hidden.preview), false);
        for (const std::uint64_t piece : g_hidden.pieces) {
            std::uint32_t state = 0;
            if (guest.Read(piece + CoopPuppet::addr::kActorState, &state, 4) && state == CoopPuppet::addr::kStatePresent)
                CoopLocalSaria::SetModelHidden(guest, CoopColors::ModelOf(guest, piece), false);
        }
        say("the close-up's Link " + Hex(g_hidden.preview) + " drawn again");
    }
    g_hidden = Hidden{};
}

}  // namespace

void ResetCave() {
    g_hidden = Hidden{};
    g_probe = Probe{};
}

void CaveFrame(CoopPuppet::Guest& guest, const std::vector<CoopLocalSaria::Driven>& driven, std::uint64_t now_ms,
               const std::function<void(const std::string&)>& log, const Switches& sw) {
    const auto say = [&log](const std::string& line) {
        if (log) log("local Saria: pause: " + line);
    };
    const CoopLocalSaria::Driven* d = nullptr;
    for (const auto& x : driven)
        if (x.number == kNumber) d = &x;
    const bool on = d != nullptr && d->live && d->shown && d->source != 0 && IsPreview(ReadOf(guest), d->source);
    if (d != nullptr && d->live && d->puppet != 0) {
        const std::uint64_t her = CoopColors::ModelOf(guest, d->puppet);
        // Her own model: hidden while she waits on the close-up's place, drawn while she shows (park_by_mask).
        if (sw.park_by_mask && her != 0) CoopLocalSaria::SetModelHidden(guest, her, !on && !sw.wait_unhidden);
        // While she shows: the close-up's model matrix on hers each frame (its place and the right stick's turn). Her
        // calc, which would apply the Director's place, does not run while the pause freezes the world.
        if (on && sw.follow_matrix && her != 0) {
            const std::uint64_t theirs = CoopColors::ModelOf(guest, d->source);
            float m[12] = {};
            bool ok = theirs != 0 && guest.Read(theirs + kModelMatrix, m, sizeof m);
            for (const float v : m) ok = ok && std::isfinite(v);
            if (ok) guest.Write(her + kModelMatrix, m, sizeof m);
        }
    }
    {   // (each show: the flag words of her model, the close-up's and the pieces'; the world-bit probe)
        const std::uint64_t her = d != nullptr && d->live && d->puppet != 0 ? CoopColors::ModelOf(guest, d->puppet) : 0;
        if (on && !g_probe.was_on) {
            ++g_probe.shows;
            if (sw.debug && her != 0) {
                std::uint32_t fh = 0, fc = 0;
                guest.Read(her + kModelFlags, &fh, 4);
                guest.Read(CoopColors::ModelOf(guest, d->source) + kModelFlags, &fc, 4);
                std::string line = "show " + std::to_string(g_probe.shows) + ": model +0x128 hers " + Hex(fh) + ", close-up's " + Hex(fc) + ", her pieces:";
                for (const std::uint64_t piece : CoopLocalSaria::PiecesOfActor(guest, d->puppet)) {
                    std::uint32_t fp = 0;
                    const std::uint64_t pm = CoopColors::ModelOf(guest, piece);
                    guest.Read(pm + kModelFlags, &fp, 4);
                    line += " " + Hex(piece) + " model " + Hex(pm) + " " + Hex(fp) + ";";
                }
                say(line);
            }
        }
        g_probe.was_on = on;
        const bool want = on && sw.probe_from > 0 && g_probe.shows >= sw.probe_from && her != 0;
        if (want && g_probe.cleared == 0) {
            std::uint32_t f = 0;
            if (guest.Read(her + kModelFlags, &f, 4)) {
                const std::uint32_t g = f & ~kModelWorldBit;
                guest.Write(her + kModelFlags, &g, 4);
                g_probe.cleared = her;
                say("probe: her model " + Hex(her) + " +0x128 " + Hex(f) + " -> " + Hex(g));
            }
        } else if (!want && g_probe.cleared != 0) {
            if (her == g_probe.cleared) {
                std::uint32_t f = 0;
                if (guest.Read(her + kModelFlags, &f, 4)) {
                    const std::uint32_t g = f | kModelWorldBit;
                    guest.Write(her + kModelFlags, &g, 4);
                    say("probe: her model " + Hex(her) + " +0x128 back to " + Hex(g));
                }
            }
            g_probe.cleared = 0;
        }
    }
    const bool hide = sw.hide_link && on;
    if (!hide || g_hidden.preview != d->source) Restore(guest, say);
    if (!hide) return;
    const bool first = g_hidden.preview == 0;
    g_hidden.preview = d->source;
    g_hidden.model = CoopColors::ModelOf(guest, d->source);
    const auto before = CoopLocalSaria::SetModelHidden(guest, g_hidden.model, true);
    std::vector<std::uint64_t> now = CoopLocalSaria::PiecesOfActor(guest, d->source);
    for (const std::uint64_t piece : now) CoopLocalSaria::SetModelHidden(guest, CoopColors::ModelOf(guest, piece), true);
    // (a piece no longer worn is the game's again; one put on now is hidden from now on)
    for (const std::uint64_t piece : g_hidden.pieces)
        if (std::find(now.begin(), now.end(), piece) == now.end()) {
            std::uint32_t state = 0;
            if (guest.Read(piece + CoopPuppet::addr::kActorState, &state, 4) && state == CoopPuppet::addr::kStatePresent)
                CoopLocalSaria::SetModelHidden(guest, CoopColors::ModelOf(guest, piece), false);
        }
    g_hidden.pieces = std::move(now);
    if (first) {
        say("the close-up's Link " + Hex(d->source) + " hidden (model " + Hex(g_hidden.model) + ", mask " +
            Hex(before.value_or(0)) + ", " + std::to_string(g_hidden.pieces.size()) + " pieces); Saria " +
            Hex(d->puppet) + " shows in its place");
        // (what tells the two apart for the close-up's drawing: each one's flag words at +0x10 and +0x14 (the game's
        // close-up create sets bit 0x10000 of +0x14, main+0xc18510's delegate), and each model's first words)
        std::uint32_t a[2] = {}, b[2] = {};
        guest.Read(d->source + 0x10, a, sizeof a);
        if (d->puppet != 0) guest.Read(d->puppet + 0x10, b, sizeof b);
        const std::uint64_t pm = d->puppet != 0 ? CoopColors::ModelOf(guest, d->puppet) : 0;
        std::uint32_t ma[8] = {}, mb[8] = {};
        if (g_hidden.model != 0) guest.Read(g_hidden.model, ma, sizeof ma);
        if (pm != 0) guest.Read(pm, mb, sizeof mb);
        char line[400];
        std::snprintf(line, sizeof line,
                      "flags: close-up +0x10 0x%08x +0x14 0x%08x, Saria +0x10 0x%08x +0x14 0x%08x; models 0x%llx "
                      "[%08x %08x %08x %08x %08x %08x %08x %08x] / 0x%llx [%08x %08x %08x %08x %08x %08x %08x %08x]",
                      a[0], a[1], b[0], b[1], static_cast<unsigned long long>(g_hidden.model), ma[0], ma[1], ma[2],
                      ma[3], ma[4], ma[5], ma[6], ma[7], static_cast<unsigned long long>(pm), mb[0], mb[1], mb[2], mb[3],
                      mb[4], mb[5], mb[6], mb[7]);
        say(line);
        if (sw.debug) {   // (debug: the close-up's, hers and a world puppet's actor and model, to tell what the close-up draws)
            std::uint64_t world = 0;
            for (const auto& x : driven)
                if (x.number != kNumber && x.live && x.puppet != 0) world = x.puppet;
            const auto dump = [&guest, &say](const char* tag, std::uint64_t at, std::size_t bytes) {
                if (at == 0) return;
                for (std::size_t off = 0; off < bytes; off += 64) {
                    std::uint32_t w[16] = {};
                    if (!guest.Read(at + off, w, sizeof w)) return;
                    char l[260];
                    int n = std::snprintf(l, sizeof l, "dump %s 0x%llx +0x%03zx:", tag, static_cast<unsigned long long>(at), off);
                    for (const std::uint32_t v : w) n += std::snprintf(l + n, sizeof l - static_cast<std::size_t>(n), " %08x", v);
                    say(l);
                }
            };
            dump("preview-actor", d->source, 0x800);
            dump("saria-actor", d->puppet, 0x800);
            dump("world-actor", world, 0x800);
            dump("preview-model", g_hidden.model, 0x1400);
            dump("saria-model", pm, 0x1400);
            dump("world-model", world != 0 ? CoopColors::ModelOf(guest, world) : 0, 0x1000);
            const std::uint64_t manager = PouchManager(ReadOf(guest), g_main_base.load(std::memory_order_relaxed));
            dump("pouch-manager", manager, 0x400);
            std::uint32_t fa = 0, fb = 0, sa = 0, sb = 0;
            guest.Read(d->source + 0x4a8, &fa, 4);
            if (d->puppet != 0) guest.Read(d->puppet + 0x4a8, &fb, 4);
            guest.Read(d->source + CoopPuppet::addr::kActorState, &sa, 4);
            if (d->puppet != 0) guest.Read(d->puppet + CoopPuppet::addr::kActorState, &sb, 4);
            std::uint64_t slot = 0;
            if (manager != 0) guest.Read(manager + pouch::kCloseUp, &slot, 8);
            char l2[220];
            std::snprintf(l2, sizeof l2, "actor +0x4a8: close-up 0x%08x (state %u), Saria 0x%08x (state %u); pouch manager 0x%llx, its close-up slot 0x%llx",
                          fa, sa, fb, sb, static_cast<unsigned long long>(manager), static_cast<unsigned long long>(slot));
            say(l2);
        }
    }
    if (sw.debug && now_ms - g_hidden.log_ms >= 1000) {
        g_hidden.log_ms = now_ms;
        Vec3 a{}, b{};
        CoopPuppet::Mat3 r{};
        CoopLocalSaria::SourcePlace(guest, d->source, a, r);
        if (d->puppet != 0) guest.Read(d->puppet + CoopPuppet::addr::kActorPosition, b.data(), sizeof b);
        // (her actor matrix +0x600's translation: whether her own calc runs in the pause; the close-up's model's)
        float ha[12] = {}, pm[12] = {};
        if (d->puppet != 0) guest.Read(d->puppet + 0x600, ha, sizeof ha);
        guest.Read(g_hidden.model + kModelMatrix, pm, sizeof pm);
        char line[320];
        std::snprintf(line, sizeof line,
                      "close-up at (%.2f, %.2f, %.2f) turn (%.2f, %.2f), Saria at (%.2f, %.2f, %.2f), mask 0x%02x; "
                      "her +0x600 (%.2f, %.2f, %.2f) then (%.2f, %.2f, %.2f); close-up model t (%.2f, %.2f, %.2f)",
                      a[0], a[1], a[2], r[0], r[2], b[0], b[1], b[2], before.value_or(0), ha[0], ha[1], ha[2], ha[3],
                      ha[4], ha[5], pm[3], pm[7], pm[11]);
        say(line);
    }
}

// --- The manager way ----------------------------------------------------------------------------------------------

std::optional<Link> ReadLink(CoopPuppet::Guest& guest, std::uint64_t mgr) {
    Link l;
    if (mgr == 0 || !guest.Read(mgr + manager::kLinkSlot, &l.slot, 8) || !guest.Read(mgr + manager::kLinkId, &l.id, 8))
        return std::nullopt;
    return l;
}

bool WriteLink(CoopPuppet::Guest& guest, std::uint64_t mgr, const Link& link) {
    return mgr != 0 && guest.Write(mgr + manager::kLinkSlot, &link.slot, 8) && guest.Write(mgr + manager::kLinkId, &link.id, 8);
}

std::uint64_t ActorOf(CoopPuppet::Guest& guest, const Link& link) {
    std::uint64_t actor = 0;
    std::uint32_t id = 0, state = 0;
    if (!link.Valid() || !guest.Read(link.slot + manager::kSlotId, &id, 4) || id != static_cast<std::uint32_t>(link.id) ||
        !guest.Read(link.slot + manager::kSlotActor, &actor, 8) || actor == 0 ||
        !guest.Read(actor + CoopPuppet::addr::kActorState, &state, 4) || (state >= 7 && state <= 11)) {
        return 0;
    }
    return actor;
}

std::string ActorParamPath(std::string_view actor) {
    return "Work/Actor/" + std::string(actor) + ".engine__actor__ActorParam.gyml";
}

namespace {

std::atomic<bool> g_wish_on{false}, g_wish_menu{false}, g_wish_hers{false}, g_wish_adult{false};
std::atomic<std::uint8_t> g_wish_tunic{0}, g_wish_pack{0};   // (coop_pause_tunic.h)

using CoopPauseTunic::Tunic;
constexpr std::size_t kGreen = CoopPauseTunic::Index(Tunic::kokiri);

struct Mgr {
    enum class St { need_block, allocating, idle, requested, ready, failed };
    St st = St::need_block;
    std::uint64_t block = 0;
    std::uint64_t mgr = 0;
    Link link0;          // the game's close-up (Link)
    // Hers, once the manager has made them: her green outfit's actor (kGreen: always), and an adult's Goron and Zora
    // outfits' (coop_pause_tunic.h).
    std::array<Link, CoopPauseTunic::kTunics> var;
    std::size_t making = kGreen;                                    // the outfit the manager is making (requested)
    std::array<int, CoopPauseTunic::kTunics> var_tries{};           // creates tried for an outfit
    std::array<std::uint64_t, CoopPauseTunic::kTunics> var_retry{}; // not tried again before
    std::array<bool, CoopPauseTunic::kTunics> given_up{};
    std::uint64_t active = 0;     // the actor her hair, face and body are kept on (the outfit that shows)
    std::size_t active_at = kGreen;
    CoopPauseTunic::Live live;    // an outfit change while her menu is open
    bool adult = false;  // the age she was made for
    std::uint64_t since_ms = 0;
    std::uint64_t retry_ms = 0;
    std::uint64_t last_request = ~std::uint64_t{0};
    bool pending = false;   // a call of ours is with the cave
    int tries = 0;
    std::uint64_t menu_ms = 0;   // last frame a menu was open
    bool late_said = false;
    std::uint64_t hair_local = 0;   // her skeleton's local array while her hair keeps its bind
    std::uint64_t body_local = 0;   // the same while her body is her in-play puppet's (coop_pause_body.h)
    CoopPauseBody::Switches body;   // (its switches now: the environment's, or the debug file's)
    bool body_read = false;
    bool face_off = false;          // (the debug file's noface: her face left to Link's animation, a test)
    std::uint64_t body_file_ms = 0, body_said_ms = 0;
    std::uint64_t frame_ms = ~std::uint64_t{0};
};
constexpr std::uint64_t kSettleMs = 300;
Mgr g_mgr;   // calc thread only

std::string HexL(const Link& l) {
    char b[64];
    std::snprintf(b, sizeof b, "{slot 0x%llx, id 0x%llx}", static_cast<unsigned long long>(l.slot), static_cast<unsigned long long>(l.id));
    return b;
}

// A new start (a new scene, her actor gone, the age changed): her outfits' actors are the manager's to make again.
void ForgetOutfits(Mgr& m) {
    m.var = {};
    m.var_tries = {};
    m.var_retry = {};
    m.given_up = {};
    m.making = kGreen;
    m.active = 0;
    m.active_at = kGreen;
    m.live.Drop();
}

// The menu actor's bit (the actor's word +0x4ac, bit 0x10000), as the pouch manager sets it before it shows a menu
// actor and clears it before it puts one to sleep (main+0xd0a3c0).
bool SetMenuShown(CoopPuppet::Guest& guest, std::uint64_t actor, bool shown) {
    std::uint32_t word = 0;
    if (actor == 0 || !guest.Read(actor + CoopPauseTunic::addr::kMenuFlags, &word, 4)) return false;
    const std::uint32_t next = shown ? word | CoopPauseTunic::addr::kMenuShown : word & ~CoopPauseTunic::addr::kMenuShown;
    return next == word || guest.Write(actor + CoopPauseTunic::addr::kMenuFlags, &next, 4);
}

}  // namespace

void Publish(const Wish& w) {
    g_wish_menu.store(w.menu, std::memory_order_relaxed);
    g_wish_hers.store(w.hers, std::memory_order_relaxed);
    g_wish_adult.store(w.adult, std::memory_order_relaxed);
    g_wish_tunic.store(static_cast<std::uint8_t>(w.tunic), std::memory_order_relaxed);
    g_wish_pack.store(w.pack, std::memory_order_relaxed);
    g_wish_on.store(w.on, std::memory_order_release);
}

void ResetManager() {
    g_mgr = Mgr{};
    Publish(Wish{});
}

void CallDone(std::optional<std::uint64_t> result) {
    Mgr& m = g_mgr;
    m.pending = false;
    if (m.st == Mgr::St::allocating) {
        if (result && *result != 0) {
            m.block = *result;
            m.st = Mgr::St::idle;
        } else {
            m.st = Mgr::St::need_block;
        }
    }
}

std::optional<CoopPuppet::Call> NextCall(CoopPuppet::Guest& guest, std::uint64_t main_base, std::uint64_t now_ms,
                                         const std::function<void(const std::string&)>& log, const Switches& sw) {
    Mgr& m = g_mgr;
    const auto say = [&log](const std::string& line) {
        if (log) log("local Saria: pause (manager): " + line);
    };
    if (m.pending || main_base == 0) return std::nullopt;
    if (m.st == Mgr::St::ready && now_ms == m.frame_ms) return std::nullopt;   // (once a frame: the cave asks after each call)
    m.frame_ms = now_ms;
    const bool on = g_wish_on.load(std::memory_order_acquire) && sw.way == Switches::Way::manager &&
                    sw.mode != Switches::Mode::off;
    const bool menu = g_wish_menu.load(std::memory_order_relaxed);
    const bool hers_wanted = g_wish_hers.load(std::memory_order_relaxed);
    const bool adult = g_wish_adult.load(std::memory_order_relaxed);
    if (!on && (m.st != Mgr::St::ready && m.st != Mgr::St::requested)) return std::nullopt;   // (nothing of ours: nothing read)
    const std::uint64_t mgr = PouchManager([&guest](std::uint64_t a, void* o, std::size_t n) { return guest.Read(a, o, n); }, main_base);
    const auto now = mgr != 0 ? ReadLink(guest, mgr) : std::nullopt;
    if (mgr == 0 || !now) return std::nullopt;
    if (m.mgr != 0 && mgr != m.mgr && m.st != Mgr::St::need_block && m.st != Mgr::St::allocating) {
        say("the pouch manager changed: starting again");
        ForgetOutfits(m);
        m.st = Mgr::St::idle;
    }
    m.mgr = mgr;
    using CoopPauseTunic::kTunics;
    const auto guest_read = [&guest](std::uint64_t a, void* o, std::size_t n) { return guest.Read(a, o, n); };
    // Which of her outfits' links `l` is (kTunics: none of hers).
    const auto mine = [&m](const Link& l) {
        for (std::size_t i = 0; i < kTunics; ++i)
            if (m.var[i].Valid() && l == m.var[i]) return i;
        return kTunics;
    };
    const auto outfit = [](std::size_t i) { return std::string(CoopPauseTunic::Name(CoopPauseTunic::kAll[i])); };
    // The manager's create (main+0xc18510) of outfit `which`: her ActorParam path as LoadBancImpl gives the game's
    // (Work/Actor/PouchPlayer_<Age>...), the close-up link emptied for it (the manager makes one only when its slot
    // and link are empty); Link's is put back as soon as the manager has her.
    const auto make = [&](std::size_t which, bool for_adult) -> std::optional<CoopPuppet::Call> {
        std::uint64_t request = 0;
        if (!guest.Read(mgr + manager::kRequest, &request, 8) || request != 0) return std::nullopt;
        const std::string path = ActorParamPath(CoopPauseTunic::OutfitActor(for_adult, CoopPauseTunic::kAll[which]));
        std::array<char, manager::kBlockSize - 0x10> text{};
        std::memcpy(text.data(), path.data(), std::min(path.size(), text.size() - 1));
        const std::uint64_t ptr = m.block + 0x10;
        if (!guest.Write(m.block, &ptr, 8) || !guest.Write(m.block + 0x10, text.data(), text.size())) return std::nullopt;
        m.link0 = *now;
        Link empty;
        empty.id = (now->id & ~std::uint64_t{0xFFFFFFFFu}) | manager::kNoId;
        if (!WriteLink(guest, mgr, empty)) return std::nullopt;
        m.making = which;
        m.since_ms = now_ms;
        m.last_request = ~std::uint64_t{0};
        m.st = Mgr::St::requested;
        say("Link's close-up link " + HexL(m.link0) + " set aside; the manager makes " + path);
        m.pending = true;
        CoopPuppet::Call c;
        c.function = main_base + manager::kCreate;
        c.x[0] = mgr;
        c.x[1] = m.block;
        c.x[2] = for_adult ? 0 : 1;
        return c;
    };
    switch (m.st) {
    case Mgr::St::need_block: {
        if (!on) return std::nullopt;
        m.st = Mgr::St::allocating;
        m.pending = true;
        CoopPuppet::Call c;
        c.function = main_base + CoopPuppet::addr::kMalloc;
        c.x[0] = manager::kBlockSize;
        return c;
    }
    case Mgr::St::allocating:
        return std::nullopt;
    case Mgr::St::idle: {
        if (!on || menu || now_ms < m.retry_ms || !now->Valid() || ActorOf(guest, *now) == 0) return std::nullopt;
        ForgetOutfits(m);
        auto c = make(kGreen, adult);
        if (c) {
            m.adult = adult;
            ++m.tries;
        }
        return c;
    }
    case Mgr::St::requested: {
        std::uint64_t request = 0;
        guest.Read(mgr + manager::kRequest, &request, 8);
        if (request != m.last_request) {
            std::uint32_t rs = 0;
            if (request != 0) guest.Read(request, &rs, 4);
            say("its request slot 0x" + [&] { char b[40]; std::snprintf(b, sizeof b, "%llx (state %u)", static_cast<unsigned long long>(request), rs & 0xFFFF); return std::string(b); }());
            m.last_request = request;
        }
        if (now->Valid() && !(*now == m.link0)) {
            m.var[m.making] = *now;
            const std::uint64_t her = ActorOf(guest, *now);
            say("the manager made her" + (m.making == kGreen ? std::string() : " " + outfit(m.making) + " outfit") + ": link " +
                HexL(*now) + ", actor " + Hex(her) + (her != 0 ? " (" + NameOf(guest_read, her) + ")" : std::string()));
            m.st = Mgr::St::ready;
            return std::nullopt;   // (Link's link goes back below, next frame, while no menu is open)
        }
        if (now_ms - m.since_ms > static_cast<std::uint64_t>(manager::kWaitMs)) {
            if (!now->Valid()) WriteLink(guest, mgr, m.link0);
            if (m.making == kGreen) {
                say("no close-up of hers after " + std::to_string(manager::kWaitMs) + " ms: Link's link back" +
                    (m.tries < 3 ? ", tried again in 20 s" : ", given up (the close-up stays Link)"));
                m.st = m.tries < 3 ? Mgr::St::idle : Mgr::St::failed;
                m.retry_ms = now_ms + 20000;
            } else {   // (an outfit: her green one shows for it meanwhile)
                const bool again = m.var_tries[m.making] < 2;
                say("no close-up of her " + outfit(m.making) + " outfit after " + std::to_string(manager::kWaitMs) +
                    " ms: Link's link back" + (again ? ", tried again in 20 s" : ", given up (her green outfit shows for it)"));
                m.given_up[m.making] = !again;
                m.var_retry[m.making] = now_ms + 20000;
                m.st = Mgr::St::ready;
            }
        }
        return std::nullopt;
    }
    case Mgr::St::ready: {
        const std::uint64_t her = ActorOf(guest, m.var[kGreen]);
        const std::uint64_t link = ActorOf(guest, m.link0);
        if (mine(*now) == kTunics && !(*now == m.link0)) {   // (the game made a new close-up: a new scene)
            say("the close-up link is the game's own new one " + HexL(*now) + ": she is made again");
            ForgetOutfits(m);
            m.st = Mgr::St::idle;
            m.tries = 0;
            return std::nullopt;
        }
        if (her == 0 || link == 0 || (on && adult != m.adult)) {
            if (m.hair_local != 0) CoopPose::ForgetOwnBindOf(m.hair_local);
            m.hair_local = 0;
            if (m.body_local != 0) CoopPose::ForgetPauseBodyOf(m.body_local);
            m.body_local = 0;
            if (mine(*now) != kTunics && link != 0) WriteLink(guest, mgr, m.link0);
            say(her == 0 ? "her close-up is gone: Link's link back" : link == 0 ? "Link's close-up is gone" : "the age changed: she is made again");
            ForgetOutfits(m);
            m.st = Mgr::St::idle;
            m.tries = 0;
            return std::nullopt;
        }
        // An outfit's actor that is gone (her green one's is above) is made again; her green one shows meanwhile.
        for (std::size_t i = 0; i < kTunics; ++i) {
            if (i == kGreen || !m.var[i].Valid() || ActorOf(guest, m.var[i]) != 0) continue;
            say("her " + outfit(i) + " outfit's close-up is gone: made again");
            const bool linked = *now == m.var[i];
            m.var[i] = Link{};
            if (linked) {
                WriteLink(guest, mgr, m.link0);
                return std::nullopt;
            }
        }
        // The outfit that shows: the equipped tunic's when its actor is made, else her green one (coop_pause_tunic.h).
        CoopPauseTunic::Set set;
        const std::uint8_t pack = g_wish_pack.load(std::memory_order_relaxed);
        for (std::size_t i = 0; i < kTunics; ++i) {
            set.made[i] = m.var[i].Valid();
            set.pack[i] = (pack >> i & 1) != 0;
            set.given_up[i] = m.given_up[i];
        }
        const std::uint8_t worn = g_wish_tunic.load(std::memory_order_relaxed);
        // (the wish is the outfit to show already: a kid's is Kokiri unless the row "Saria outfit" chose another)
        const Tunic equipped = worn < kTunics ? CoopPauseTunic::kAll[worn] : Tunic::kokiri;
        const std::size_t show = CoopPauseTunic::Index(CoopPauseTunic::Pick(equipped, set, sw.tunic));
        const std::uint64_t shown = show == kGreen ? her : ActorOf(guest, m.var[show]);
        if (shown != m.active) {
            // Her hair, face and body move to the actor that shows. The one they leave gets the animation's own
            // values back on its body (it sleeps with them until it shows again), unless it is gone.
            if (m.hair_local != 0) CoopPose::ForgetOwnBindOf(m.hair_local);
            m.hair_local = 0;
            if (m.body_local != 0) {
                bool alive = false;
                for (std::size_t i = 0; i < kTunics; ++i) alive = alive || (m.var[i].Valid() && ActorOf(guest, m.var[i]) == m.active);
                if (alive && m.active != 0) {
                    CoopPauseBody::Switches off = m.body;
                    off.on = false;
                    CoopPose::PauseBodyOf(guest, m.active, link, off);
                } else {
                    CoopPose::ForgetPauseBodyOf(m.body_local);
                }
            }
            m.body_local = 0;
            if (m.active != 0 || show != kGreen)
                say("her outfit: " + outfit(show) + " (" + NameOf(guest_read, shown) + " " + Hex(shown) + ")");
            m.active = shown;
            m.active_at = show;
        }
        if (m.face_off != m.body.noface) {   // (a test, the debug file: her face off or on again, found anew)
            m.face_off = m.body.noface;
            if (m.hair_local != 0) CoopPose::ForgetOwnBindOf(m.hair_local);
            m.hair_local = 0;
        }
        if (sw.keep_hair || sw.keep_face) {   // (her hair: her own bind on Hair_Root, PD5; her face: her own, coop_pause_face.h)
            const CoopPose::PauseFaceIn face{menu, m.adult, sw.adult_look, now_ms};
            const std::uint64_t local = CoopPose::KeepOwnFaceOf(guest, shown, sw.keep_hair, sw.keep_face && !m.face_off ? &face : nullptr);
            if (local != m.hair_local && local != 0) say("her hair keeps her own bind (skeleton " + Hex(local) + ")");
            if (local != 0) m.hair_local = local;
        }
        {   // (her body: as her in-play puppet's, the adult proportions; coop_pause_body.h)
            if (!m.body_read) {
                m.body_read = true;
                m.body = sw.body;
            }
            if (!sw.body_file.empty() && now_ms - m.body_file_ms >= 1000) {   // (a test: A/B in one launch)
                m.body_file_ms = now_ms;
                CoopPauseBody::Switches b = sw.body;
                if (std::FILE* f = std::fopen(sw.body_file.c_str(), "rb"); f != nullptr) {
                    char text[128] = {};
                    const std::size_t n = std::fread(text, 1, sizeof text - 1, f);
                    std::fclose(f);
                    b.TakeAll(std::string_view(text, n));
                }
                if (!(b == m.body)) {
                    m.body = b;
                    say("her body: switches now " + b.Name() + " (debug file)");
                }
            }
            const CoopPose::PauseBody b = CoopPose::PauseBodyOf(guest, shown, link, m.body);
            if (b.made) {
                char line[240];
                std::snprintf(line, sizeof line, "her body: Link's close-up skeleton onto hers: %zu bones mapped by name, %zu with a "
                              "bind correction, %s (%s)", b.mapped, b.corrected,
                              b.adult ? "the adult proportions as in play" : "a kid's", m.body.Name().c_str());
                say(line);
            }
            if (b.local != m.body_local) {
                char line[200];
                std::snprintf(line, sizeof line, "her body is her in-play puppet's (skeleton 0x%llx, drawn x%.3f)",
                              static_cast<unsigned long long>(b.local), b.draw);
                // (coop_saria_mask.h: a kid's close-up keeps Link's animation, only her mask bone is held on her head)
                say(b.local == 0 ? std::string("her body is left to Link's animation")
                    : b.mask_only ? "her body is left to Link's animation; her mask bone (Head_2) is held on her head "
                                    "(skeleton " + Hex(b.local) + ")"
                                  : std::string(line));
            }
            m.body_local = b.local;
            if (sw.debug && b.local != 0 && now_ms - m.body_said_ms >= 2000) {
                m.body_said_ms = now_ms;
                say("her body: the animation's values mapped " + std::to_string(b.times) + " times, " +
                    std::to_string(b.in_update) + " of them in the game's skeleton update; her Root's world matrix sized " +
                    std::to_string(b.root_sized) + " times, " + std::to_string(b.bones_sized) + " bones sized after an update (updates of bones " +
                    std::to_string(b.first) + " to " + std::to_string(b.end) + "); the animation's values put back after " +
                    std::to_string(b.restored) + " updates");
            }
        }
        // The next outfit's actor, in play, while Link's link is in its place and no pause of hers is coming.
        if (on && !menu && !hers_wanted && *now == m.link0 && !m.live.Busy()) {
            CoopPauseTunic::Set due = set;   // (one whose create just failed waits its 20 s: the other one first)
            for (std::size_t i = 0; i < kTunics; ++i) due.given_up[i] = due.given_up[i] || now_ms < m.var_retry[i];
            const auto next = CoopPauseTunic::NextToMake(due, m.adult, sw.tunic, true);   // (a kid: only the row's, `pack`)
            if (next && *next != Tunic::kokiri) {
                if (auto c = make(CoopPauseTunic::Index(*next), m.adult)) {
                    ++m.var_tries[CoopPauseTunic::Index(*next)];
                    return c;
                }
            }
        }
        const Link& want = on && hers_wanted ? m.var[show] : m.link0;
        if (!m.live.Busy() && !(*now == want)) {
            // While a menu is open only before the manager wakes its close-up (the pause opens in the frame of the
            // press: PD4), or, from one outfit of hers to another, with the game's own show and sleep calls
            // (coop_pause_tunic.h); while none is, once it has had time to put it to sleep.
            const std::size_t at = mine(*now);
            const bool hers_next = &want != &m.link0;
            const std::uint64_t from_actor = at == kTunics ? link : ActorOf(guest, m.var[at]);
            const std::uint64_t to_actor = hers_next ? shown : link;
            std::uint32_t cur = 0, other = 0;
            guest.Read(from_actor + CoopPuppet::addr::kActorState, &cur, 4);
            guest.Read(to_actor + CoopPuppet::addr::kActorState, &other, 4);
            const std::string to = hers_next ? "Saria " + (show == kGreen ? std::string() : "(" + outfit(show) + ") ") + Hex(shown)
                                             : "Link " + Hex(link);
            const std::string states = "states " + std::to_string(cur) + " -> " + std::to_string(other) + ")";
            if (!menu) {
                if (now_ms - m.menu_ms >= kSettleMs) {
                    WriteLink(guest, mgr, want);
                    say("close-up link -> " + to + " (menu closed, " + states);
                }
            } else {
                switch (CoopPauseTunic::SwapInMenu(cur, other, at != kTunics && hers_next, sw.tunic)) {
                case CoopPauseTunic::Swap::link:
                    WriteLink(guest, mgr, want);
                    say("close-up link -> " + to + " (menu open, " + states);
                    break;
                case CoopPauseTunic::Swap::live:
                    // The game's own order (main+0xd0a3c0): the new one's bit, then show; the old one's bit, then sleep.
                    if (SetMenuShown(guest, to_actor, true) && WriteLink(guest, mgr, want)) {
                        m.live.Start(from_actor, to_actor);
                        say("close-up link -> " + to + " (her menu is open: shown by the game's own call, the " +
                            (at == kGreen ? std::string("green") : outfit(at)) + " one put to sleep, " + states);
                    }
                    break;
                case CoopPauseTunic::Swap::wait:
                    break;
                case CoopPauseTunic::Swap::none:
                    if (!m.late_said) {
                        m.late_said = true;
                        say(std::string("too late for this menu: the close-up is awake (") + (at == kTunics ? "Link" : "Saria") + " shows)");
                    }
                    break;
                }
            }
        }
        if (menu) {
            m.menu_ms = now_ms;
        } else {
            m.late_said = false;
        }
        if (m.live.Busy()) {   // (one call a frame: show the new outfit's actor, then put the old one's to sleep)
            CoopPuppet::Call c;
            if (m.live.Now() == CoopPauseTunic::Live::Step::show) {
                m.live.Done();
                c.function = main_base + CoopPauseTunic::addr::kShow;
                c.x[0] = mgr;
                c.x[1] = 0;   // (entry 0: the close-up)
                m.pending = true;
                return c;
            }
            const std::uint64_t old = m.live.From();
            m.live.Done();
            bool alive = false;
            for (std::size_t i = 0; i < kTunics; ++i) alive = alive || (m.var[i].Valid() && ActorOf(guest, m.var[i]) == old);
            std::uint32_t state = 0;
            if (alive && old != ActorOf(guest, *now) && guest.Read(old + CoopPuppet::addr::kActorState, &state, 4) &&
                state == CoopPauseTunic::addr::kStatePresent && SetMenuShown(guest, old, false)) {
                c.function = main_base + CoopPauseTunic::addr::kSleep;
                c.x[0] = old;
                c.x[1] = 0;   // (reason 0, the pouch manager's)
                m.pending = true;
                return c;
            }
        }
        return std::nullopt;
    }
    case Mgr::St::failed:
        if (m.var[kGreen].Valid() && *now == m.var[kGreen]) WriteLink(guest, mgr, m.link0);
        return std::nullopt;
    }
    return std::nullopt;
}

// --- The glue ----------------------------------------------------------------------------------------------------------

namespace {

class SeatMemory final : public coop::host::GameMemory {
public:
    SeatMemory(std::uint64_t base, const CoopLocalGame::Game& game) : base_(base), game_(game) {}
    std::uint64_t main_base() const override { return base_; }
    bool read(std::uint64_t address, std::span<std::uint8_t> out) override {
        return game_.Read(address, out.data(), out.size());
    }

private:
    std::uint64_t base_;
    const CoopLocalGame::Game& game_;
};

struct Glue {
    Planner planner{TheSwitches()};
    Owner owner;
    coop::host::PlayerReader::DrawnState drawn{};
    std::uint64_t preview = 0;
    std::string preview_name;
    std::int64_t next_walk_ms = 0;
    int owner_said = -1;
    int showing_said = 0;
    bool planned = false;
    std::string checked_actor;   // the last actor looked for in the mod folders, and whether it was there
    bool actor_ok = false;
    // (the manager way)
    bool wished = false;
    std::array<std::uint64_t, CoopLocalInput::kMostExtra> plus_was{};
    std::uint64_t hers_ms = 0;   // when a Saria seat's plus opened (or is opening) a menu; 0 none
    bool menu_prev = false;
    bool menu_said = false;
    bool hers_said = false;
    // (coop_pause_tunic.h)
    std::uint8_t pack = 0;                        // her outfits' actors the pack has, a bit each
    CoopPauseTunic::Tunic tunic = CoopPauseTunic::Tunic::kokiri;   // the equipped tunic as last read
    std::string armor;                            // its flag's text (CoopPauseTunic::Wanted)
    std::string kid_key;                          // (coop_saria_outfit.h) the kid's chosen outfit last looked for
    CoopSariaOutfit::Outfit outfit_said = CoopSariaOutfit::Outfit::match;
    std::uint64_t tunic_ms = 0;
    bool tunic_read = false;
};
Glue& G() {
    static Glue g;
    return g;
}

constexpr std::int64_t kWalkEveryMs = 500;   // the preview looked for at most twice a second while none is known

}  // namespace

void AddTargets(CoopPuppet::Input& input, const CoopPuppet::Planner& dress, std::uint64_t main_base,
                std::uint64_t now_ms) {
    const Switches& sw = TheSwitches();
    Glue& g = G();
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (sw.mode == Switches::Mode::off || game == nullptr || main_base == 0 || input.main_base == 0) return;
    g_main_base.store(main_base, std::memory_order_relaxed);
    const CoopLocalSaria::Switches& seat_sw = CoopLocalSaria::TheSwitches();
    In in;
    in.now_ms = now_ms;
    in.adult = game->FirstAdult();
    in.gear_rules = &CoopSariaOutfit::TheGear();
    bool any = false;
    for (const CoopLocalGame::SeatNow& s : CoopLocalGame::Seats()) {
        if (s.player < 1 || s.player > CoopLocalInput::kMostExtra || s.actor == 0) continue;
        const bool saria = CoopLocalSaria::PlaysSaria(seat_sw, s.player, CoopCharacter::Of(s.player));
        in.saria[static_cast<std::size_t>(s.player - 1)] = saria;
        if (saria && !any) in.outfit = CoopSariaOutfit::Now(s.player);   // (the row "Saria outfit": the first Saria seat's)
        any = any || saria;
    }
    if (sw.way == Switches::Way::manager) {   // (the manager way: the cave's NextCall does the rest)
        if (!any && !g.wished) return;   // (no Saria seat, never one: nothing read)
        g.wished = any;
        {   // (her pouch actor's pack: an older pack without it keeps the game's Link)
            const std::string want = std::string(in.adult ? kPouchAdult : kPouchChild);
            if (want != g.checked_actor) {
                g.checked_actor = want;
#ifdef LICHII_COOP
                const auto title = CoopPackDir::ModsDir();
                g.actor_ok = PackHasActor(title.string(), want);
#else
                g.actor_ok = PackHasActor("mods/contents/0400486024DEC000", want);
#endif
                game->Note("pause Saria (manager): her actor " + want + (g.actor_ok ? " is in the pack" :
                           " is not in the pack (an older pack): the close-up stays the game's Link"));
                // Her Goron and Zora outfits' actors (coop_pause_tunic.h): an adult's, where the pack has them.
                g.pack = 0;
                g.kid_key.clear();
                std::string outfits;
                for (const CoopPauseTunic::Tunic t : CoopPauseTunic::kAll) {
                    if (t == CoopPauseTunic::Tunic::kokiri || !in.adult || !g.actor_ok || !sw.tunic.on) continue;
                    const std::string actor = CoopPauseTunic::ActorFor(true, t);
#ifdef LICHII_COOP
                    const bool has = PackHasActor(title.string(), actor);
#else
                    const bool has = PackHasActor("mods/contents/0400486024DEC000", actor);
#endif
                    if (has) g.pack |= static_cast<std::uint8_t>(1u << CoopPauseTunic::Index(t));
                    outfits += std::string(outfits.empty() ? "" : ", ") + actor + (has ? "" : " (not in the pack: her green one for it)");
                }
                if (!outfits.empty()) game->Note("pause Saria (manager): her outfits for the equipped tunic: " + outfits);
            }
        }
        // (coop_saria_outfit.h) A kid's outfit by the row "Saria outfit": its close-up actor
        // (CoopPouchSaria_Child_Goron / _Zora), looked for when the row chose it; no other is asked for a kid.
        if (any && !in.adult && g.actor_ok && sw.tunic.on) {
            const CoopPauseTunic::Tunic kid = CoopPauseTunic::Wanted(in.outfit, {}, false);
            const std::string key = std::string(kPouchChild) + "/" + std::string(CoopPauseTunic::Name(kid));
            if (key != g.kid_key) {
                g.kid_key = key;
                g.pack = 0;
                if (kid != CoopPauseTunic::Tunic::kokiri) {
                    const std::string actor = CoopPauseTunic::OutfitActor(false, kid);
#ifdef LICHII_COOP
                    const auto kid_title = CoopPackDir::ModsDir();
                    const bool has = PackHasActor(kid_title.string(), actor);
#else
                    const bool has = PackHasActor("mods/contents/0400486024DEC000", actor);
#endif
                    if (has) g.pack |= static_cast<std::uint8_t>(1u << CoopPauseTunic::Index(kid));
                    game->Note("pause Saria (manager): the row's outfit for a kid: " + actor +
                               (has ? "" : " (not in the pack: her green one for it)"));
                }
            }
        }
        if (any && in.outfit != g.outfit_said) {
            g.outfit_said = in.outfit;
            game->Note("pause Saria (manager): the row \"Saria outfit\" says " +
                       std::string(CoopSariaOutfit::Label(in.outfit)));
        }
        Wish w;
        w.on = any && g.actor_ok;
        w.adult = in.adult;
        w.menu = game->MomentsNow().why == CoopLocalMoments::Why::menu || game->Pads().MenuOwner() >= 0;
        // The equipped tunic (PlayerStatus.EquipArmor, the flag her in-play outfit follows; it changes as soon as a
        // tunic is equipped in the menu): each frame while a menu is open, four times a second otherwise. A read
        // that fails keeps the last one.
        if (any && in.adult && g.pack != 0 && (w.menu || !g.tunic_read || now_ms - g.tunic_ms >= 250)) {
            g.tunic_ms = now_ms;
            SeatMemory memory(main_base, *game);
            coop::host::GameFlags flags(memory);
            if (const auto armor = flags.get_string64(CoopPauseTunic::kEquipArmorFlag)) {
                const CoopPauseTunic::Tunic t = CoopPauseTunic::TunicOf(*armor, true);
                if (t != g.tunic || !g.tunic_read) {
                    game->Note("pause Saria (manager): the equipped tunic is " + std::string(CoopPauseTunic::Name(t)) +
                               " (" + (armor->empty() ? std::string("none") : *armor) + "): her close-up's outfit " +
                               CoopPauseTunic::ActorFor(true, t));
                }
                g.tunic = t;
                g.armor = *armor;
                g.tunic_read = true;
            }
        }
        // (the one helper the figure in play asks too, CoopSariaOutfit::Suffix: match = the equipped tunic's for an
        // adult and Kokiri for a kid, exactly as before the row)
        w.tunic = CoopPauseTunic::Wanted(in.outfit, g.armor, in.adult);
        w.pack = g.pack;
        // Hers: a Saria seat's plus that opens a menu (the menu was closed the frame before: the pad router marks
        // the menu open in the frame of the press, PD4), kept while that menu is open, or for kOpenWindowMs if none
        // opens. Player 1's pad is not read here: any other open is Link's.
        const std::uint64_t open_mask = sw.watch_minus ? (kPlus | kMinus) : kPlus;
        for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
            std::uint64_t b = 0;
            std::int32_t st[4] = {};
            const auto i = static_cast<std::size_t>(k - 1);
            if (!game->ReadPad(k, &b, st)) b = 0;
            if ((b & ~g.plus_was[i] & open_mask) != 0 && !g.menu_prev) {
                g.hers_ms = in.saria[i] ? now_ms : 0;
                if (in.saria[i]) game->Note("pause Saria (manager): player " + std::to_string(k + 1) + "'s menu button: her close-up next");
            }
            g.plus_was[i] = b;
        }
        if (g.menu_prev && !w.menu) g.hers_ms = 0;   // (her menu closed)
        if (!w.menu && g.hers_ms != 0 && now_ms - g.hers_ms > static_cast<std::uint64_t>(kOpenWindowMs)) g.hers_ms = 0;
        g.menu_prev = w.menu;
        w.hers = any && (sw.mode == Switches::Mode::always || g.hers_ms != 0);
        if (w.menu != g.menu_said) {
            g.menu_said = w.menu;
            if (w.menu) game->Note(std::string("pause Saria (manager): a menu opened, the close-up link was ") + (g.hers_said ? "hers" : "Link's"));
        }
        g.hers_said = w.hers;
        Publish(w);
        return;
    }
    if (!any && !g.planned) return;   // (no Saria seat, nothing of hers: nothing read, nothing planned)
    {   // (her actor's pack: looked for once per actor name; an older pack without it keeps the game's Link)
        const std::string want = Planner::ActorFor(sw, in.adult);
        if (want != g.checked_actor) {
            g.checked_actor = want;
#ifdef LICHII_COOP
            const auto title = CoopPackDir::ModsDir();
            g.actor_ok = PackHasActor(title.string(), want);
#else
            g.actor_ok = PackHasActor("mods/contents/0400486024DEC000", want);   // (tests: no game folder)
#endif
            if (!g.actor_ok && PreviewAdult(want)) g.actor_ok = true;   // (_ACTOR=PouchPlayer_<Age>: the game's own, a test)
            game->Note("pause Saria: her actor " + want + (g.actor_ok ? " is in the pack" :
                       " is not in the pack (an older pack): the close-up stays the game's Link"));
        }
        in.actor_ok = g.actor_ok;
    }

    // Who opened the menu: the seat whose plus was pressed just before, else the pad router's lock.
    std::array<std::optional<std::uint64_t>, CoopLocalInput::kMostExtra> pads{};
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        std::uint64_t b = 0;
        std::int32_t st[4] = {};
        if (game->ReadPad(k, &b, st)) pads[static_cast<std::size_t>(k - 1)] = b;
    }
    in.menu_open = game->MomentsNow().why == CoopLocalMoments::Why::menu || game->Pads().MenuOwner() >= 0;
    in.owner = g.owner.Step(in.menu_open, static_cast<std::int64_t>(now_ms), pads, game->Pads().MenuOwner());
    if (in.owner != g.owner_said) {
        if (in.owner >= 0) game->Note("pause Saria: a menu opened by player " + std::to_string(in.owner + 1));
        g.owner_said = in.owner;
    }

    // The game's preview: the one known while it stays a present preview, else looked for again.
    const Read read = [game](std::uint64_t a, void* out, std::size_t n) { return game->Read(a, out, n); };
    if (g.preview != 0 && !IsPreview(read, g.preview, &g.preview_name, true)) g.preview = 0;
    if (g.preview == 0 && static_cast<std::int64_t>(now_ms) >= g.next_walk_ms) {
        g.next_walk_ms = static_cast<std::int64_t>(now_ms) + kWalkEveryMs;
        g.preview = FindPreview(read, main_base, &g.preview_name);
        if (g.preview != 0) game->Note("pause Saria: the close-up is " + g.preview_name + " " + Hex(g.preview));
    }
    in.preview = g.preview;
    in.preview_name = g.preview_name;
    if (g.preview != 0) {
        SeatMemory memory(main_base, *game);
        coop::host::PlayerReader reader(memory, &g.drawn);
        reader.set_actor(g.preview);
        if (const auto r = reader.read()) {
            in.position = r->position;
            in.rotation = r->rotation;
            if (r->equipment) {
                in.gear = CoopPuppet::GearOf(*r->equipment);
                in.drawn = r->equipment->drawn;
            }
        }
    }
    auto t = g.planner.Plan(in, dress);
    g.planned = t.has_value();
    const int showing = g.planner.Showing();
    if (showing != g.showing_said) {
        game->Note(showing != 0 ? "pause Saria: player " + std::to_string(showing + 1) + "'s pause screen: Saria (" +
                                      (t ? t->actor : std::string("?")) + ") on the close-up"
                                : std::string("pause Saria: the close-up is the game's again"));
        g.showing_said = showing;
    }
    if (t) input.targets.push_back(std::move(*t));
}

}  // namespace CoopLocalPauseSaria
