// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: player k as Saria (coop_local_saria.h).
#include "coop_local_saria.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <span>

#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_local_hotkey_p2.h"
#include "coop_colors.h"
#include "coop_local_game.h"
#include "coop_local_gear.h"
#include "coop_local_held.h"
#include "coop_local_ocarina_p2.h"
#include "coop_local_ocarina_p2_show.h"
#include "coop_local_tandem.h"
#include "coop_ocarina.h"
#include "coop_puppet_sound.h"

namespace CoopLocalSaria {

namespace {

bool Is(const char* v, std::string_view what) { return v != nullptr && std::string_view(v) == what; }

constexpr std::string_view kVoiceKeys[] = {
#include "coop_local_saria_voice.inc"
};

std::string Hex(std::uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%llx", static_cast<unsigned long long>(v));
    return b;
}

}  // namespace

// --- Switches -----------------------------------------------------------------------------------------------------

Switches Switches::From(const char* mode, const char* show_link, const char* gear, const char* voice,
                        const char* debug) {
    Switches s;
    if (Is(mode, "0") || Is(mode, "off")) s.mode = Mode::off;
    else if (Is(mode, "1") || Is(mode, "on")) s.mode = Mode::force;
    s.hide_link = !Is(show_link, "1");
    s.gear_on_her = !Is(gear, "source");
    s.voice = !Is(voice, "link") && !Is(voice, "0");
    s.debug = Is(debug, "1");
    return s;
}

Switches Switches::FromEnv() {
    return From(std::getenv("LICHII_COOP_LOCAL_P2_SARIA"), std::getenv("LICHII_COOP_LOCAL_P2_SARIA_SHOW_LINK"),
                std::getenv("LICHII_COOP_LOCAL_P2_SARIA_GEAR"), std::getenv("LICHII_COOP_LOCAL_P2_SARIA_VOICE"),
                std::getenv("LICHII_COOP_DEBUG_LOCAL_SARIA"));
}

const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

bool PlaysSaria(const Switches& sw, int player, const std::optional<CoopCharacter::Pick>& pick) {
    if (player < 1 || player > CoopLocalInput::kMostExtra || sw.mode == Switches::Mode::off) return false;
    if (sw.mode == Switches::Mode::force && player == 1) return true;   // (tests: player 2)
    return pick && pick->character == CoopCharacter::Character::saria;
}

// --- The voice --------------------------------------------------------------------------------------------------------

bool IsVoiceKey(std::string_view key) {
    return std::binary_search(std::begin(kVoiceKeys), std::end(kVoiceKeys), key);
}

std::size_t VoiceKeyCount() { return std::size(kVoiceKeys); }

void Voice::Set(int player, std::uint64_t user, std::uint64_t zero_cell) {
    if (player < 1 || player > CoopLocalInput::kMostExtra) return;
    const auto i = static_cast<std::size_t>(player - 1);
    Seat& s = seats_[i];
    std::lock_guard lock(mutex_);
    if (s.user.load(std::memory_order_relaxed) != user || s.zero.load(std::memory_order_relaxed) != zero_cell)
        kept_[i].clear();   // the Player or puppet changed, or she left the scene
    s.zero.store(zero_cell, std::memory_order_relaxed);
    s.user.store(user, std::memory_order_release);
}

std::uint64_t Voice::OnEmit(std::uint64_t user, std::uint64_t asset_cell, const CoopLinkSound::Read& read) {
    if (user == 0) return 0;
    for (std::size_t i = 0; i < seats_.size(); ++i) {
        Seat& s = seats_[i];
        if (s.user.load(std::memory_order_relaxed) != user) continue;   // (nearly every call: not hers)
        const std::string name = CoopLinkSound::NameAt(asset_cell, read);
        if (name.empty() || !IsVoiceKey(name)) return 0;   // (steps, the sword, items: Link's, as they are)
        // The actor can change while we read the name. Publish a replacement and mute the
        // original as one operation. If the queue fills, keep this cue on the Player.
        std::lock_guard lock(mutex_);
        if (s.user.load(std::memory_order_relaxed) != user || kept_[i].size() >= kKeptMax) return 0;
        kept_[i].push_back(name);
        const std::uint64_t zero = s.zero.load(std::memory_order_relaxed);
        if (zero != 0) s.muted.fetch_add(1, std::memory_order_relaxed);
        return zero;
    }
    return 0;
}

std::vector<CoopLinkSound::Sound> Voice::Take(int player, std::uint64_t now_ms) {
    std::vector<CoopLinkSound::Sound> out;
    if (player < 1 || player > CoopLocalInput::kMostExtra) return out;
    std::vector<std::string> names;
    {
        std::lock_guard lock(mutex_);
        names.swap(kept_[static_cast<std::size_t>(player - 1)]);
    }
    for (auto& n : names) out.push_back({std::move(n), now_ms});
    return out;
}

std::uint32_t Voice::Muted(int player) const {
    if (player < 1 || player > CoopLocalInput::kMostExtra) return 0;
    return seats_[static_cast<std::size_t>(player - 1)].muted.load(std::memory_order_relaxed);
}

Voice& TheVoice() {
    static Voice voice;
    return voice;
}

// --- The plan ----------------------------------------------------------------------------------------------------------

std::vector<CoopPuppet::Target> Planner::Plan(const std::vector<SeatIn>& seats, bool adult,
                                              const CoopPuppet::Planner& dress, std::uint64_t now_ms,
                                              const Holds& holds) {
    std::vector<CoopPuppet::Target> out;
    seen_.clear();
    if (sw_.mode == Switches::Mode::off) return out;
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        Memo& m = memo_[static_cast<std::size_t>(k - 1)];
        const SeatIn* seat = nullptr;
        for (const auto& s : seats)
            if (s.player == k) seat = &s;
        const std::uint8_t number = NumberFor(k);
        CoopPuppet::Target t;
        t.number = number;
        t.actor = std::string(kActor);
        t.child = !adult;
        if (seat != nullptr && !seat->saria && seat->tandem_link && seat->actor != 0 && seat->position.has_value() &&
            seat->pose_from != 0) {
            // (coop_local_tandem.h) Link-P2 riding tandem behind P1 via CoopPuppet_<Age>[_<Tunic>] (zero warp flash).
            t.actor = dress.ActorFor(adult, seat->link_color);
            t.position = *seat->position;
            t.rotation = seat->rotation ? CoopPuppet::QuatToMatrix(*seat->rotation) : CoopPuppet::Mat3{1, 0, 0, 0, 1, 0, 0, 0, 1};
            t.gear = seat->gear;
            if (t.child) CoopPuppet::Planner::DropAdultArmor(t.gear);
            t.drawn = std::uint8_t{0};
            t.source = seat->actor;
            t.pose_source = seat->pose_from;
            t.tandem_ride = true;
            t.show = CoopPuppet::Show::show;
            t.why = "tandem link";
            m = Memo{};
            out.push_back(std::move(t));
            continue;
        }
        if (seat == nullptr || !seat->saria) {
            // Not (or no longer) Saria: parked a moment, so the Director takes her out of sight at once.
            if (!m.saria || !m.last || now_ms - m.last_ms > kKeepMs) {
                m = Memo{};
                continue;
            }
            t.position = *m.last;
            t.show = CoopPuppet::Show::hide;
            t.why = seat == nullptr ? "the player left" : "the player is Link again";
            m.meant = false;
            out.push_back(std::move(t));
            continue;
        }
        m.saria = true;
        m.last_ms = now_ms;
        const bool live = seat->actor != 0 && seat->position.has_value();
        if (live) {
            m.last = seat->position;
            m.turn = seat->rotation ? CoopPuppet::QuatToMatrix(*seat->rotation) : CoopPuppet::Mat3{1, 0, 0, 0, 1, 0, 0, 0, 1};
        }
        if (!m.last) continue;   // (never seen in play: nowhere to make her yet)
        t.position = *m.last;
        if (m.turn) t.rotation = *m.turn;
        if (sw_.gear_on_her) {
            t.gear = seat->gear;
            t.drawn = seat->drawn;
        } else {
            for (auto& g : t.gear) g = std::string();   // (her Player's own pieces are drawn: she wears none)
            t.drawn = std::uint8_t{0};
        }
        if (t.child) CoopPuppet::Planner::DropAdultArmor(t.gear);
        dress.DressSaria(t, seat->outfit, seat->gear_rules);
        // The warp effects' lead, as the puppets' Planner does it for a remote player.
        const bool lead = static_cast<bool>(holds.hidden);
        if (lead && live && !m.meant) m.arrive_until = now_ms + kWarpGraceMs;
        if (lead && !live && m.meant) m.depart_until = now_ms + kWarpGraceMs;
        m.meant = live;
        Vec3 at{};
        if (live) {
            t.source = seat->actor;
            if (lead && (now_ms < m.arrive_until || holds.hidden(number))) {
                t.show = CoopPuppet::Show::hide;   // (parked until her arrival effect plays; her Player stays hidden)
                t.why = "warp fx";
            } else {
                t.show = CoopPuppet::Show::show;
                t.why = "local player";
            }
        } else if (holds.shown && holds.shown(number, &at)) {
            t.position = at;   // (drawn where she was until her departure effect plays)
            t.show = CoopPuppet::Show::show;
            t.why = "warp fx";
        } else if (now_ms < m.depart_until) {
            t.show = CoopPuppet::Show::show;
            t.why = "warp fx";
        } else {
            t.show = CoopPuppet::Show::hide;
            t.why = "the player is away";
        }
        // Her Ocarina in her hand while the Player plays one (coop_ocarina.h), as the test puppet's.
        // (coop_local_ocarina_p2_show.h: the Ocarina her d-pad opened, which Link plays: his command, his pose)
        // (coop_local_tandem.h: riding tandem behind Link on Epona: posed from Link's live riding skeleton)
        const bool tandem = live && seat->tandem_ride && seat->pose_from != 0;
        const bool lent = !tandem && live && seat->ocarina_anim.has_value() && seat->pose_from != 0;
        const std::string anim = lent ? *seat->ocarina_anim : live && seat->anim ? *seat->anim : std::string();
        if (tandem && t.show == CoopPuppet::Show::show) {
            t.tandem_ride = true;
            t.pose_source = seat->pose_from;
        } else if (lent && t.show == CoopPuppet::Show::show) {
            t.pose_source = seat->pose_from;
        }
        if (CoopOcarina::HandBind::Playing(anim)) {
            if (anim != m.anim_last) ++m.anim_serial;
            t.anim = CoopPuppet::Anim{anim, 0.0f, 1.0f};
            t.anim_serial = m.anim_serial;
        }
        m.anim_last = anim;
        if (live && t.show == CoopPuppet::Show::show) t.sounds = seat->sounds;
        seen_.push_back(SeenNow{number, adult, t.position, live});
        out.push_back(std::move(t));
    }
    return out;
}

// --- The cave ----------------------------------------------------------------------------------------------------------

namespace {

template <typename T>
bool ReadAt(CoopPuppet::Guest& guest, std::uint64_t address, T& out) {
    return address != 0 && guest.Read(address, &out, sizeof(T));
}

// An actor's name (the char* at actor + 0x260), read up to each 8-byte boundary at a time so no read passes a page
// end the name does not reach; "" when it cannot be read.
std::string NameAt(CoopPuppet::Guest& guest, std::uint64_t text) {
    std::string name;
    std::uint64_t at = text;
    while (text != 0 && name.size() < 64) {
        char step[8] = {};
        const std::size_t count = 8 - static_cast<std::size_t>(at % 8);
        if (!guest.Read(at, step, count)) return {};
        for (std::size_t i = 0; i < count; ++i) {
            if (step[i] == 0) return name;
            name += step[i];
        }
        at += count;
    }
    return {};
}

// The pieces worn and held by a Player: the actors in its EquipmentUser's 8 hand slots and 13 armor links
// (CoopPuppet::addr: the {holder, id} links), but never a piece the puppet must not wear (GearIsUnsafe, the hookshot:
// its own Player keeps showing it, so it is not hidden either).
// `shown`: (round 3 H3, coop_local_held.h) the other way round: only the pieces her Player shows as hers (the
// hookshot, bombs, nuts: her puppet has no copy of them).
std::vector<std::uint64_t> PiecesOf(CoopPuppet::Guest& guest, std::uint64_t actor, bool shown = false) {
    namespace a = CoopPuppet::addr;
    std::vector<std::uint64_t> out;
    std::uint64_t parts = 0, eu = 0;
    if (!ReadAt(guest, actor + a::kActorParts, parts) || parts == 0 ||
        !ReadAt(guest, parts + a::kPartsEquipmentUser, eu) || eu == 0) {
        return out;
    }
    const auto take = [&](std::uint64_t link) {
        std::uint32_t id = 0xFFFFFFFFu, state = 0, holder_id = 0;
        std::uint64_t holder = 0, piece = 0, name = 0;
        if (!ReadAt(guest, link + a::kEquipSlotId, id) || id == 0xFFFFFFFFu ||
            !ReadAt(guest, link + a::kEquipSlotHolder, holder) || holder == 0 ||
            !ReadAt(guest, holder + a::kHolderId, holder_id) || holder_id != id ||
            !ReadAt(guest, holder + a::kHolderActor, piece) || piece == 0 || piece == actor ||
            !ReadAt(guest, piece + a::kActorState, state) || state != a::kStatePresent) {
            return;
        }
        const bool mine = ReadAt(guest, piece + 0x260, name) &&
                          [&] {
                              const std::string n = NameAt(guest, name);
                              return CoopPuppet::GearIsUnsafe(n) || CoopLocalHeld::ShownByPlayer(CoopLocalHeld::TheSwitches(), n);
                          }();
        if (mine != shown) return;
        if (std::find(out.begin(), out.end(), piece) == out.end()) out.push_back(piece);
    };
    for (std::uint64_t i = 0; i < 8; ++i) take(eu + a::kEquipSlots + a::kEquipSlotStride * i);
    for (std::uint64_t i = 0; i < a::kArmorLinkCount; ++i) take(eu + a::kArmorLinks + a::kEquipSlotStride * i);
    return out;
}

// Our reason on or off in one model's mask, with the game's dirty bit; the mask before, nothing when unreadable.
std::optional<std::uint8_t> SetHidden(CoopPuppet::Guest& guest, std::uint64_t model, bool on) {
    std::uint8_t mask = 0;
    if (model == 0 || !ReadAt(guest, model + hide::kMask, mask)) return std::nullopt;
    const hide::Next n = hide::Apply(mask, on);
    if (n.mask != mask) guest.Write(model + hide::kMask, &n.mask, 1);
    if (n.mark_dirty) {
        std::uint32_t dirty = 0;
        if (ReadAt(guest, model + hide::kDirty, dirty)) {
            dirty |= hide::kDirtyDrawn;
            guest.Write(model + hide::kDirty, &dirty, 4);
        }
    }
    return mask;
}

struct Hidden {
    std::uint8_t number = 0;
    std::uint64_t model = 0;
    std::uint8_t mask = 0;               // the game's mask last seen (debug, changes logged)
    std::set<std::uint64_t> pieces;      // hidden piece actors
    std::uint64_t log_ms = 0;
};
std::map<std::uint64_t, Hidden> g_hidden;   // by Player (calc thread only)

}  // namespace

std::optional<std::uint8_t> SetModelHidden(CoopPuppet::Guest& guest, std::uint64_t model, bool on) {
    return SetHidden(guest, model, on);
}
std::vector<std::uint64_t> PiecesOfActor(CoopPuppet::Guest& guest, std::uint64_t actor) { return PiecesOf(guest, actor); }

bool GameHidesSource(CoopPuppet::Guest& guest, std::uint64_t source) {
    const std::uint64_t model = CoopColors::ModelOf(guest, source);
    std::uint8_t mask = 0;
    return model != 0 && ReadAt(guest, model + hide::kMask, mask) && hide::GameHides(mask);
}

bool SourcePlace(CoopPuppet::Guest& guest, std::uint64_t source, Vec3& at, CoopPuppet::Mat3& rows) {
    std::uint32_t state = 0;
    if (!ReadAt(guest, source + CoopPuppet::addr::kActorState, state) || state != CoopPuppet::addr::kStatePresent ||
        !ReadAt(guest, source + CoopPuppet::addr::kActorPosition, at) ||
        !ReadAt(guest, source + CoopPuppet::addr::kActorRotation, rows)) {
        return false;
    }
    for (float v : at)
        if (!std::isfinite(v)) return false;
    for (float v : rows)
        if (!std::isfinite(v)) return false;
    return true;
}

void CaveFrame(CoopPuppet::Guest& guest, const std::vector<Driven>& driven, const std::vector<std::uint64_t>& players,
               std::uint64_t now_ms, const std::function<void(const std::string&)>& log) {
    const Switches& sw = TheSwitches();
    const auto say = [&log](const std::string& line) {
        if (log) log("local Saria: " + line);
    };
    std::array<bool, CoopLocalInput::kMostExtra> voiced{};
    std::set<std::uint64_t> wanted;
    for (const Driven& d : driven) {
        const int k = PlayerOf(d.number);
        if (k == 0 || d.source == 0 || !d.live ||
            std::find(players.begin(), players.end(), d.source) == players.end()) {
            continue;
        }
        if (d.is_saria && sw.voice && d.shown && d.block != 0) {
            const std::uint64_t zero = d.block + kZeroCell;
            const std::uint64_t nothing = 0;
            // A visible model can arrive before its sound bank. Until the puppet has a
            // separate SLink accessor and the empty cell is writable, let the Player speak.
            const auto source = CoopPuppetSound::SoundUser(guest, d.source);
            const auto dest = d.puppet ? CoopPuppetSound::SoundUser(guest, d.puppet) : 0;
            std::uint64_t resource = 0, accessor = 0;
            if (source && dest && dest != source &&
                ReadAt(guest, dest + CoopPuppetSound::addr::kUserResource, resource) && resource &&
                ReadAt(guest, resource + CoopPuppetSound::addr::kResourceAccessor, accessor) && accessor &&
                guest.Write(zero, &nothing, sizeof nothing)) {
                TheVoice().Set(k, source, zero);
                voiced[static_cast<std::size_t>(k - 1)] = true;
            }
        }
        if (!sw.hide_link) continue;
        wanted.insert(d.source);
        Hidden& h = g_hidden[d.source];
        const bool first = h.model == 0;
        h.number = d.number;
        h.model = CoopColors::ModelOf(guest, d.source);
        const auto before = SetHidden(guest, h.model, true);
        if (first && h.model != 0) {
            say("player " + std::to_string(k + 1) + "'s Link " + Hex(d.source) + " hidden (model " + Hex(h.model) +
                ", mask " + Hex(before.value_or(0)) + "); her puppet " + Hex(d.puppet) + " plays it");
        }
        if (before && (*before & ~hide::kOurs) != (h.mask & ~hide::kOurs) && sw.debug) {
            say("player " + std::to_string(k + 1) + "'s Link mask " + Hex(h.mask) + " -> " + Hex(*before));
        }
        if (before) h.mask = *before;
        if (sw.gear_on_her) {
            std::set<std::uint64_t> now;
            for (const std::uint64_t piece : PiecesOf(guest, d.source)) {
                SetHidden(guest, CoopColors::ModelOf(guest, piece), true);
                now.insert(piece);
            }
            h.pieces = std::move(now);   // (a piece no longer worn is the game's again: never written after)
        }
        // (round 3 H3) What her Player holds that her puppet has no copy of is seen as hers: our hide bit off while it
        // is present (a piece actor the game made again may still carry the bit of an earlier piece). Never the model
        // of the Player itself.
        if (CoopLocalHeld::TheSwitches().show)
            for (const std::uint64_t piece : PiecesOf(guest, d.source, true)) {
                const std::uint64_t pm = CoopColors::ModelOf(guest, piece);
                std::uint8_t mask = 0;
                if (pm != 0 && pm != h.model && ReadAt(guest, pm + hide::kMask, mask) && (mask & hide::kOurs) != 0) {
                    SetHidden(guest, pm, false);
                    if (sw.debug) say("player " + std::to_string(k + 1) + "'s piece " + Hex(piece) + " drawn as hers (mask " + Hex(mask) + ")");
                }
            }
        if (sw.debug && now_ms - h.log_ms >= 1000) {
            h.log_ms = now_ms;
            Vec3 a{}, b{};
            CoopPuppet::Mat3 r{};
            SourcePlace(guest, d.source, a, r);
            if (d.puppet != 0) ReadAt(guest, d.puppet + CoopPuppet::addr::kActorPosition, b);
            char line[200];
            std::snprintf(line, sizeof line,
                          "player %d: Link at (%.2f, %.2f, %.2f), Saria at (%.2f, %.2f, %.2f), mask 0x%02x, %zu pieces "
                          "hidden, %u voice keys muted",
                          k + 1, a[0], a[1], a[2], b[0], b[1], b[2], h.mask, h.pieces.size(), TheVoice().Muted(k));
            say(line);
        }
    }
    for (int k = 1; k <= CoopLocalInput::kMostExtra; k++) {
        if (!voiced[static_cast<std::size_t>(k - 1)]) TheVoice().Set(k, 0, 0);
    }
    for (auto it = g_hidden.begin(); it != g_hidden.end();) {
        if (wanted.count(it->first)) {
            ++it;
            continue;
        }
        // Her puppet is gone, or not live: the Link is shown again, while that Player is still in play. A Player
        // the game deleted is never written (its model went with it).
        if (std::find(players.begin(), players.end(), it->first) != players.end()) {
            const std::uint64_t model = CoopColors::ModelOf(guest, it->first);
            if (model != 0) SetHidden(guest, model, false);
            for (const std::uint64_t piece : PiecesOf(guest, it->first)) {
                SetHidden(guest, CoopColors::ModelOf(guest, piece), false);
            }
            say("player " + std::to_string(PlayerOf(it->second.number) + 1) + "'s Link " + Hex(it->first) +
                " drawn again");
        }
        it = g_hidden.erase(it);
    }
}

// --- The glue ----------------------------------------------------------------------------------------------------------

namespace {

// Guest memory for coop::host's readers, through local co-op's own read (any thread).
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
    std::array<coop::host::PlayerReader::DrawnState, CoopLocalInput::kMostExtra> drawn{};
    std::vector<SeenNow> seen;
    std::array<bool, CoopLocalInput::kMostExtra> said{};
    // (coop_saria_outfit.h) The outfit last said in the log for each seat's Saria (the row "Saria outfit").
    std::array<CoopSariaOutfit::Outfit, CoopLocalInput::kMostExtra> outfit_said{};
    CoopLocalOcarinaP2Show::Notes show_notes;   // (coop_local_ocarina_p2_show.h)
};
Glue& G() {
    static Glue g;
    return g;
}

}  // namespace

void AddTargets(CoopPuppet::Input& input, const CoopPuppet::Planner& dress, std::uint64_t main_base,
                std::uint64_t now_ms) {
    const Switches& sw = TheSwitches();
    Glue& g = G();
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (sw.mode == Switches::Mode::off || game == nullptr || main_base == 0 || input.main_base == 0) {
        g.seen.clear();
        return;
    }
    std::vector<SeatIn> seats;
    SeatMemory memory(main_base, *game);
    // (coop_local_ocarina_p2_show.h) An Ocarina an extra player's d-pad opened: player 1's Link's command and skeleton,
    // read only while one is up.
    namespace show = CoopLocalOcarinaP2Show;
    const CoopLocalOcarinaP2::Snapshot oc = CoopLocalOcarinaP2::The().Now();
    std::uint64_t p1_actor = 0;
    std::optional<std::string> p1_anim;
    if (show::TheSwitches().on && oc.on && oc.owner >= 1) {
        coop::host::PlayerReader p1(memory);   // (no actor set: player 1's Link)
        p1_actor = p1.find_player_actor().value_or(0);
        if (const auto a = p1.read_animation()) p1_anim = a->name;
    }
    for (const CoopLocalGame::SeatNow& s : CoopLocalGame::Seats()) {
        if (s.player < 1 || s.player > CoopLocalInput::kMostExtra) continue;
        SeatIn in;
        in.player = s.player;
        in.saria = PlaysSaria(sw, s.player, CoopCharacter::Of(s.player));
        in.outfit = CoopSariaOutfit::Now(s.player);       // (the row "Saria outfit": coop_saria_outfit.h)
        in.gear_rules = &CoopSariaOutfit::TheGear();      // (boots and masks on her skeleton)
        auto& said = g.said[static_cast<std::size_t>(s.player - 1)];
        if (in.saria != said) {
            said = in.saria;
            game->Note("player " + std::to_string(s.player + 1) + (in.saria ? " plays Saria" : " plays Link") +
                       (sw.mode == Switches::Mode::force && s.player == 1 ? " (LICHII_COOP_LOCAL_P2_SARIA=1)" : ""));
        }
        if (!in.saria) {
            if (s.actor != 0 && CoopLocalTandem::The().Riding(s.player)) {
                const CoopLocalTandem::Snapshot snap = CoopLocalTandem::The().Snap();
                if (snap.riding && snap.p1_actor != 0) {
                    in.tandem_link = true;
                    in.tandem_ride = true;
                    in.actor = s.actor;
                    in.pose_from = snap.p1_actor;
                    in.position = snap.saddle_pos;
                    in.rotation = snap.saddle_rot;
                    in.drawn = std::uint8_t{0};
                    if (const auto pick = CoopCharacter::Of(s.player); pick && !pick->tunic.empty()) {
                        in.link_color = CoopColors::Parse(pick->tunic);
                    }
                    coop::host::PlayerReader reader(memory, &g.drawn[static_cast<std::size_t>(s.player - 1)]);
                    reader.set_actor(s.actor);
                    if (const auto r = reader.read(); r && r->equipment) {
                        in.gear = CoopPuppet::GearOf(*r->equipment);
                        CoopLocalHotkeyP2::DressSeat(s.player, in.gear);
                    }
                }
            }
            seats.push_back(std::move(in));
            continue;
        }
        CoopSariaOutfit::LocalSariaSeen().store(true, std::memory_order_relaxed);   // (her mask bone is held from now on)
        if (auto& o = g.outfit_said[static_cast<std::size_t>(s.player - 1)]; o != in.outfit) {
            o = in.outfit;   // (said when it is not the default, and at each change: a round reads it)
            game->Note("player " + std::to_string(s.player + 1) + "'s Saria outfit: " +
                       std::string(CoopSariaOutfit::Label(in.outfit)));
        }
        in.actor = s.actor;
        if (s.actor != 0) {
            coop::host::PlayerReader reader(memory, &g.drawn[static_cast<std::size_t>(s.player - 1)]);
            reader.set_actor(s.actor);
            if (const auto r = reader.read()) {
                in.position = r->position;
                in.rotation = r->rotation;
                if (r->equipment) {
                    in.gear = CoopPuppet::GearOf(*r->equipment);
                    in.drawn = r->equipment->drawn;
                }
                // (coop_local_hotkey_p2.h) Her head and boots are her own (her d-pad), not the save's one worn flag.
                static_assert(CoopPuppet::kGearKinds[CoopLocalHotkeyP2::kGearHead] == 7 &&
                              CoopPuppet::kGearKinds[CoopLocalHotkeyP2::kGearBoots] == 9);   // (head, boots)
                CoopLocalHotkeyP2::DressSeat(s.player, in.gear);
                if (r->animation) in.anim = r->animation->name;
                // (coop_local_gear.h: the save's sword and shield for her Player's own slots, her command for its probe)
                CoopLocalGear::SetWanted(s.player, r->equipment ? r->equipment->weapon : std::nullopt,
                                         r->equipment ? r->equipment->shield : std::nullopt, in.anim);
            } else {
                in.actor = 0;   // (not readable this frame: as not in play)
            }
        }
        {   // (coop_local_ocarina_p2_show.h) the Ocarina her d-pad opened, which Link plays: shown on her
            show::In si;
            si.seat = s.player, si.saria = true, si.actor = in.actor, si.owner = oc.owner;
            if (in.anim) si.own_anim = std::string_view(*in.anim);
            si.own_mode = CoopLocalOcarinaP2::The().Switch().mode == CoopLocalOcarinaP2::Mode::own;
            si.p1_actor = p1_actor;
            if (p1_anim) si.p1_anim = std::string_view(*p1_anim);
            const show::Out so = show::Decide(show::TheSwitches(), si);
            if (so.on) in.ocarina_anim = so.anim, in.pose_from = so.pose_from;
            for (const std::string& line : g.show_notes.Step(s.player, so)) game->Note(line);
        }
        if (in.actor != 0 && CoopLocalTandem::The().Riding(s.player)) {
            const CoopLocalTandem::Snapshot snap = CoopLocalTandem::The().Snap();
            if (snap.riding && snap.p1_actor != 0) {
                in.tandem_ride = true;
                in.pose_from = snap.p1_actor;
                in.position = snap.saddle_pos;
                in.rotation = snap.saddle_rot;
                in.drawn = std::uint8_t{0};   // (weapons sheathed while riding behind player 1)
                in.ocarina_anim.reset();
            }
        }
        in.sounds = TheVoice().Take(s.player, now_ms);
        seats.push_back(std::move(in));
    }
    Holds holds;
    holds.shown = dress.settings().warp_hold_shown;
    holds.hidden = dress.settings().warp_hold_hidden;
    for (auto& t : g.planner.Plan(seats, game->FirstAdult(), dress, now_ms, holds)) input.targets.push_back(std::move(t));
    g.seen = g.planner.Seen();
}

std::vector<SeenNow> SeenSeats() { return G().seen; }

}  // namespace CoopLocalSaria
