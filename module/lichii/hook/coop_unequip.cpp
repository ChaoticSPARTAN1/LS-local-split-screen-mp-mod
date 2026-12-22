// SPDX-License-Identifier: GPL-3.0-or-later
// Local split's own sword and shield take-off: the parts with no game code (coop_unequip.h). Credit: ChaoticSPARTAN1.
#include "coop_unequip.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace CoopUnequip {

namespace {

bool Is(const char* v, std::string_view word) { return v != nullptr && word == v; }
bool Yes(const char* v) { return Is(v, "1") || Is(v, "on"); }
bool No(const char* v) { return Is(v, "0") || Is(v, "off"); }

template <typename T>
bool ReadAt(const Read& read, std::uint64_t at, T& out) {
    return read && read(at, &out, sizeof out);
}

}  // namespace

// --- Switches ---------------------------------------------------------------------------------------------------------

std::uint8_t BitFrom(const char* text) {
    if (text == nullptr || *text == 0) return kDefaultBit;
    char* end = nullptr;
    const unsigned long v = std::strtoul(text, &end, 16);
    if (end == text || *end != 0 || v == 0 || v > 0xff || (v & (v - 1)) != 0 || v == kSariaBit ||
        (v & kGameBits) != 0) {
        return kDefaultBit;   // (not one bit, local split's own, or one the game's setter writes)
    }
    return static_cast<std::uint8_t>(v);
}

Switches Switches::From(const char* on, const char* hide, const char* bit, const char* debug) {
    Switches s;
    s.on = Yes(on);
    s.hide = !No(hide);
    s.bit = BitFrom(bit);
    s.debug = Yes(debug);
    return s;
}

Switches Switches::FromEnv() {
    return From(std::getenv("LICHII_COOP_UNEQUIP"), std::getenv("LICHII_COOP_UNEQUIP_HIDE"),
                std::getenv("LICHII_COOP_UNEQUIP_BIT"), std::getenv("LICHII_COOP_DEBUG_UNEQUIP"));
}

// --- The state and the press ----------------------------------------------------------------------------------------

std::optional<Kind> KindOf(std::string_view piece) {
    if (piece.starts_with("Weapon_Sword_") && piece.size() > 13) return Kind::sword;
    if (piece.starts_with("Weapon_Shield_") && piece.size() > 14) return Kind::shield;
    return std::nullopt;
}

std::string Text(const Verdict& v, std::string_view piece) {
    if (v.act == Act::pass) return {};
    std::string line = "player " + std::to_string(v.seat + 1);
    switch (v.act) {
    case Act::take_off: line += " took off the "; break;
    case Act::put_on: line += " put the "; break;
    default: line += " equipped another "; break;
    }
    line += std::string(Name(v.kind));
    if (v.act == Act::put_on) line += " back on";
    line += " (" + std::string(piece) + ")";
    if (v.act == Act::equip) line += ": worn again";
    return line;
}

void Book::Set(bool active, const Worn& worn) {
    std::lock_guard lock(mutex_);
    if (!active && active_) {
        seats_ = {};
        have_last_ = false;
    }
    active_ = active;
    worn_ = worn;
}

bool Book::Active() const {
    std::lock_guard lock(mutex_);
    return active_;
}

Verdict Book::Press(int owner, std::uint64_t return_offset, std::string_view piece, std::int64_t now_ms) {
    std::lock_guard lock(mutex_);
    if (!active_ || return_offset != addr::kPauseReturn) return {};
    ++presses_;
    if (owner < 0 || owner >= kSeats || piece.empty()) return {};
    const std::optional<Kind> kind = KindOf(piece);
    if (!kind) return {};
    // One press, one call: the same call again at once (a page that asks twice) is not a second press.
    if (have_last_ && last_owner_ == owner && last_piece_ == piece && now_ms - last_ms_ >= 0 &&
        now_ms - last_ms_ < kRepeatMs) {
        last_ms_ = now_ms;
        return {};
    }
    have_last_ = true;
    last_owner_ = owner;
    last_piece_ = std::string(piece);
    last_ms_ = now_ms;
    SeatState& s = seats_[static_cast<std::size_t>(owner)];
    bool& off = *kind == Kind::sword ? s.sword_off : s.shield_off;
    const std::string& worn = *kind == Kind::sword ? worn_.weapon : worn_.shield;
    Verdict v;
    v.kind = *kind;
    v.seat = owner;
    if (piece == worn) {
        off = !off;
        v.act = off ? Act::take_off : Act::put_on;
        return v;
    }
    // Another piece of that kind: the game's own equip (the save's worn piece changes, for everyone). The owner
    // asked for it, so the owner wears that kind; the other seats keep their own choice.
    if (!off) return {};
    off = false;
    v.act = Act::equip;
    return v;
}

void Book::Leave(int seat) {
    std::lock_guard lock(mutex_);
    if (seat >= 1 && seat < kSeats) seats_[static_cast<std::size_t>(seat)] = {};
}

Seats Book::Now() const {
    std::lock_guard lock(mutex_);
    return seats_;
}

Worn Book::WornNow() const {
    std::lock_guard lock(mutex_);
    return worn_;
}

std::uint64_t Book::Presses() const {
    std::lock_guard lock(mutex_);
    return presses_;
}

// --- The bodies and the hide -----------------------------------------------------------------------------------------

std::string TextAt(const Read& read, std::uint64_t text) {
    std::string out;
    std::uint64_t at = text;
    while (text != 0 && read && out.size() < 64) {
        char step[8] = {};
        const std::size_t count = 8 - static_cast<std::size_t>(at % 8);   // (never over an 8-byte boundary)
        if (!read(at, step, count)) return {};
        for (std::size_t i = 0; i < count; ++i) {
            if (step[i] == 0) return out;
            out += step[i];
        }
        at += count;
    }
    return {};
}

std::uint64_t PieceIn(const Read& read, std::uint64_t actor, std::uint32_t slot, bool asleep_ok) {
    std::uint64_t parts = 0, eu = 0, holder = 0, piece = 0;
    std::uint32_t id = addr::kEmptyId, state = 0;
    if (actor == 0 || slot >= 8 || !ReadAt(read, actor + addr::kActorParts, parts) || parts == 0 ||
        !ReadAt(read, parts + addr::kPartsEquipmentUser, eu) || eu == 0) {
        return 0;
    }
    const std::uint64_t link = eu + addr::kEquipSlots + addr::kEquipSlotStride * slot;
    if (!ReadAt(read, link + addr::kEquipSlotId, id) || id == addr::kEmptyId ||
        !ReadAt(read, link + addr::kEquipSlotHolder, holder) || holder == 0 ||
        !ReadAt(read, holder + addr::kHolderActor, piece) || piece == 0 || piece == actor ||
        !ReadAt(read, piece + addr::kActorState, state) ||
        (state != addr::kStatePresent && !(asleep_ok && state == addr::kStateAsleep))) {
        return 0;
    }
    return piece;
}

std::string PieceName(const Read& read, std::uint64_t piece) {
    std::uint64_t text = 0;
    if (piece == 0 || !ReadAt(read, piece + addr::kActorName, text)) return {};
    return TextAt(read, text);
}

Pieces Plan(const Read& read, const std::vector<Body>& bodies, const Seats& seats, const Worn& worn) {
    Pieces out;
    for (const Body& b : bodies) {
        if (b.actor == 0) continue;
        const SeatState state = b.seat >= 0 && b.seat < kSeats ? seats[static_cast<std::size_t>(b.seat)] : SeatState{};
        const auto take = [&](std::uint32_t slot, bool off, const std::string& flag) {
            const std::uint64_t piece = PieceIn(read, b.actor, slot, b.asleep_ok);
            if (piece == 0) return;
            out.live.insert(piece);
            if (off && !flag.empty() && PieceName(read, piece) == flag) out.hidden.insert(piece);
        };
        take(addr::kSlotSword, state.sword_off, worn.weapon);
        take(addr::kSlotShield, state.shield_off, worn.shield);
    }
    return out;
}

bool IsCloseUpName(std::string_view n) { return n.starts_with("PouchPlayer_") || n.starts_with("CoopPouchSaria_"); }

std::vector<Body> CloseUps::Step(const Read& read, std::uint64_t shown, int owner) {
    const auto present = [&](std::uint64_t actor) {
        std::uint32_t state = 0;
        return actor != 0 && ReadAt(read, actor + addr::kActorState, state) &&
               (state == addr::kStatePresent || state == addr::kStateAsleep) && IsCloseUpName(PieceName(read, actor));
    };
    for (auto it = known_.begin(); it != known_.end();) it = present(*it) ? std::next(it) : known_.erase(it);
    if (shown != 0 && present(shown)) known_.insert(shown);
    std::vector<Body> out;
    for (const std::uint64_t actor : known_) out.push_back(Body{actor == shown ? owner : -1, actor, true});
    return out;
}

Hider::Result Hider::Apply(const Read& read, const Write& write, const ModelOf& model_of, const Pieces& pieces,
                           std::uint8_t bit, int patience) {
    Result r;
    // The mask with our bit on or off, and the game's dirty bit when "drawn" changes (as its own setter does).
    const auto put = [&](std::uint64_t model, std::uint8_t mask, bool on) {
        const std::uint8_t now = on ? static_cast<std::uint8_t>(mask | bit) : static_cast<std::uint8_t>(mask & ~bit);
        if (now == mask) return true;
        if (!write || !write(model + addr::kHideMask, &now, 1)) return false;
        if ((mask == 0) != (now == 0)) {
            std::uint32_t dirty = 0;
            if (ReadAt(read, model + addr::kHideDirty, dirty)) {
                dirty |= addr::kHideDirtyDrawn;
                write(model + addr::kHideDirty, &dirty, 4);
            }
        }
        return true;
    };
    // A piece's actor as it reads now: 0 gone (unreadable, deleted, or another actor there), else its state.
    const auto state_of = [&](std::uint64_t piece, const std::string& name) -> std::uint32_t {
        std::uint32_t state = 0;
        if (!ReadAt(read, piece + addr::kActorState, state) || state == 0 || state > addr::kStateAsleep) return 0;
        return PieceName(read, piece) == name ? state : 0;
    };
    // Our bit off the model it was set on, while that is still the piece's model (a model made anew never had it).
    const auto show = [&](std::uint64_t piece, const Mine& mine) {
        std::uint8_t mask = 0;
        if (!model_of || model_of(piece) != mine.model || !ReadAt(read, mine.model + addr::kHideMask, mask)) return;
        put(mine.model, mask, false);
    };
    for (auto it = mine_.begin(); it != mine_.end();) {
        Mine& mine = it->second;
        if (pieces.hidden.count(it->first)) {   // wanted and in sight (again): kept, the loop below sets it
            mine.lost = 0;
            ++it;
            continue;
        }
        if (pieces.live.count(it->first)) {     // in sight (again) and not wanted: shown
            show(it->first, mine);
            ++r.cleared;
            it = mine_.erase(it);
            continue;
        }
        // In no body's slot this frame. Gone with its actor: forgotten, never written. Else LOST: kept with its bit
        // until it is seen again; after `patience` frames as the same present or asleep actor it is shown and let go.
        const std::uint32_t state = state_of(it->first, mine.name);
        if (state == 0) {
            ++r.forgotten;
            it = mine_.erase(it);
            continue;
        }
        if (mine.lost++ == 0) ++r.lost;
        if (mine.lost > patience && (state == addr::kStatePresent || state == addr::kStateAsleep) && model_of &&
            model_of(it->first) == mine.model) {
            show(it->first, mine);
            ++r.cleared;
            it = mine_.erase(it);
            continue;
        }
        ++it;
    }
    for (auto it = foreign_.begin(); it != foreign_.end();) {
        std::uint32_t state = 0;
        const bool gone = !pieces.live.count(*it) &&
                          (!ReadAt(read, *it + addr::kActorState, state) || state == 0 || state > addr::kStateAsleep);
        it = gone ? foreign_.erase(it) : std::next(it);
    }
    for (const std::uint64_t piece : pieces.hidden) {
        const std::uint64_t model = model_of ? model_of(piece) : 0;
        std::uint8_t mask = 0;
        if (model == 0 || !ReadAt(read, model + addr::kHideMask, mask)) continue;   // (no model yet: next frame)
        const auto have = mine_.find(piece);
        if (have == mine_.end()) {
            if ((mask & bit) != 0) {   // someone else's reason: not ours to set or to clear
                if (foreign_.insert(piece).second) r.foreign.push_back(piece);
                continue;
            }
            foreign_.erase(piece);     // (their reason is off again: ours may go on)
            if (!put(model, mask, true)) continue;
            mine_[piece] = Mine{model, PieceName(read, piece), 0};
            ++r.set;
        } else {
            have->second.model = model;
            put(model, mask, true);   // (set again when something cleared it: a piece's model made anew)
        }
    }
    return r;
}

}  // namespace CoopUnequip
