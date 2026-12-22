// SPDX-License-Identifier: GPL-3.0-or-later
// Local split's own sword and shield take-off: the game side (coop_unequip.h). Credit: ChaoticSPARTAN1.
#include "coop_unequip.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <span>

#include "coop/host/game_flags.hpp"
#include "coop/host/game_memory.hpp"
#include "coop/host/player_reader.hpp"
#include "coop_colors.h"
#include "coop_local_game.h"
#include "coop_local_pause_saria.h"
#include "coop_local_saria.h"
#include "coop_pose.h"
#include "coop_puppet.h"
#include "coop_unequip_block.h"
#include "coop_unequip_pad.h"
#include "coop_local_input.h"
#include "coop_local_qs_padswap.h"   // (rc2r1-quickswap: no learning while controller 0 and hers are traded)

namespace CoopUnequip {

const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

Book& TheBook() {
    static Book b;
    return b;
}

namespace {

class Memory final : public coop::host::GameMemory {
public:
    Memory(std::uint64_t base, const CoopLocalGame::Game& game) : base_(base), game_(game) {}
    std::uint64_t main_base() const override { return base_; }
    bool read(std::uint64_t address, std::span<std::uint8_t> out) override {
        return game_.Read(address, out.data(), out.size());
    }

private:
    std::uint64_t base_;
    const CoopLocalGame::Game& game_;
};

struct Glue {
    Hider hider;
    CloseUps close_ups;
    Worn worn;
    bool worn_read = false;
    std::uint64_t worn_ms = 0;
    Seats said{};
    bool said_on = false;
    std::uint64_t debug_ms = 0;
    // (coop_unequip_block.h) the buttons
    CoopUnequipBlock::Learner learner;
    std::array<coop::host::PlayerReader::DrawnState, kSeats> drawn{};
    std::array<std::uint64_t, kSeats> mask_said{};
    std::array<std::uint64_t, kSeats> blocked_said{};
    std::array<std::uint64_t, kSeats> loose_ms{};   // (a removed piece seen in hand: the last line's time)
    // (coop_unequip_pad.h) the extra players' Link reads: the game's own bits, what was said
    CoopUnequipPad::BitLearner bits;
    std::array<std::uint32_t, kSeats> strip_said{};
    std::array<std::uint64_t, kSeats> unknown_said{};
    std::array<bool, kSeats> taken_said{};
    bool dropped_said = false;
};
Glue& G() {
    static Glue g;
    return g;
}

std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool st_any(const Seats& now, int k) { return now[static_cast<std::size_t>(k)].Any(); }

std::string Hex(std::uint64_t v) {
    char text[24];
    std::snprintf(text, sizeof text, "0x%llx", static_cast<unsigned long long>(v));
    return text;
}

}  // namespace

void OnEquipByName(std::uint64_t name_cell, std::uint64_t return_address, std::uint64_t main_base, const Read& read) {
    const Switches& sw = TheSwitches();
    // (off, single player, normal co-op, or any call that is not the pause page's: nothing is read)
    if (!sw.on || main_base == 0 || return_address != main_base + addr::kPauseReturn || !TheBook().Active()) return;
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    if (game == nullptr || name_cell == 0) return;
    std::uint64_t text = 0;
    if (!read || !read(name_cell, &text, 8)) return;
    const std::string piece = TextAt(read, text);
    const int owner = game->Pads().MenuOwner();
    const Verdict v = TheBook().Press(owner, addr::kPauseReturn, piece, NowMs());
    if (v.act != Act::pass) {
        game->Note("unequip: " + Text(v, piece));
    } else if (sw.debug) {
        game->Note("unequip: debug: A on '" + piece + "' in the pause, owner " + std::to_string(owner) + ": the game's own");
    }
}

void ResetCave() {
    G() = Glue{};
    for (int k = 1; k < kSeats; ++k) CoopUnequipPad::TheStrip().SetMask(k, 0);   // (coop_unequip_pad.h)
}

namespace {
// (coop_unequip_block.h) Each frame while the book is active: the shield's button learned from the game, the gate set
// for the emulator's input thread (closed unless the picture is split), and a line for each change and for a removed
// piece seen in a player's hand anyway (the round's check that the block holds).
void Buttons(CoopPuppet::Guest& guest, Glue& g, CoopLocalGame::Game& game, std::uint64_t main_base, const Seats& now,
             const std::vector<CoopLocalGame::SeatNow>& seats, std::uint64_t now_ms,
             const std::function<void(const std::string&)>& say) {
    namespace UB = CoopUnequipBlock;
    const UB::Switches& bs = UB::TheSwitches();
    UB::Gate& gate = UB::TheGate();
    std::array<std::uint64_t, kSeats> actor{};
    if (const std::uint64_t first = CoopPose::FindPlayer(guest, main_base)) actor[0] = first;
    for (const CoopLocalGame::SeatNow& s : seats)
        if (s.player >= 1 && s.player < kSeats) actor[static_cast<std::size_t>(s.player)] = s.actor;
    Memory memory(main_base, game);
    namespace UP = CoopUnequipPad;
    const UP::Switches& ps = UP::TheSwitches();
    std::uint64_t manager = 0;
    guest.Read(main_base + CoopLocalInput::addr::kControllerManager, &manager, 8);
    for (int k = 0; k < kSeats; ++k) {
        const std::uint64_t a = actor[static_cast<std::size_t>(k)];
        if (a == 0) continue;
        coop::host::PlayerReader reader(memory, &g.drawn[static_cast<std::size_t>(k)]);
        reader.set_actor(a);
        const auto anim = reader.read_animation();
        const bool guarding = anim && UB::IsGuard(anim->name);
        std::uint64_t held = 0;
        bool have = false;
        if (k == 0) {
            held = gate.Raw(0), have = true;
        } else {
            std::int32_t stick[4]{};
            have = game.ReadPad(k, &held, stick);
        }
        if (bs.learn && have) {
            if (const auto learned = g.learner.See(k, guarding, held, bs.sword)) {
                say("the shield's button, read from the game: " + UB::NamesOf(*learned) + " (held through " +
                    std::to_string(UB::Learner::kGuards) + "+ guards)" +
                    (bs.shield_set ? "; LICHII_COOP_UNEQUIP_SHIELD_BUTTONS=" + UB::NamesOf(bs.shield) + " counts"
                     : *learned == bs.shield ? "; the default, as guessed"
                                             : "; NOT the default " + UB::NamesOf(bs.shield) + ": blocked from now on"));
            }
        }
        // (coop_unequip_pad.h) The game's own bit of each button, from this player's pad beside their controller's
        // words: only in split play (no menu merge) and only while nothing of this player's is blocked (player 1's
        // Npad filter, or a strip in flight, would make the two differ).
        std::uint64_t ctl = 0;
        if (have && game.SplitNow() && gate.Mask(k) == 0 && UP::TheStrip().Mask(k) == 0 && manager != 0 &&
            !CoopLocalQsPadSwap::The().Swap().Active() &&
            guest.Read(manager + CoopLocalInput::ControllerSlot(static_cast<std::uint32_t>(k)), &ctl, 8) && ctl != 0) {
            std::uint32_t w8 = 0, w114 = 0;
            if (guest.Read(ctl + UP::kLearnHeld, &w8, 4) && guest.Read(ctl + UP::kLearn114, &w114, 4)) {
                if (const std::uint64_t learned = g.bits.See(k, held, w8, w114)) {
                    for (int i = 0; i < UP::kNpadButtons; ++i) {
                        if (((learned >> i) & 1u) == 0) continue;
                        const int bit = g.bits.Bit(i);
                        const bool sword = ((bs.sword >> i) & 1u) != 0;
                        say("the game's own bit for " + UB::NamesOf(1ull << i) + ": bit " + std::to_string(bit) + " (" +
                            Hex(1ull << bit) + "), read from player " + std::to_string(k + 1) + "'s pad (" +
                            std::to_string(g.bits.Presses(i)) + " presses)" +
                            (sword ? (static_cast<std::uint32_t>(1u << bit) == UP::kSwordDefault
                                          ? "; the sword's default, as read from the code"
                                          : "; NOT the sword's default " + Hex(UP::kSwordDefault) + ": this one from now on")
                                   : ""));
                    }
                }
            }
        }
        // A removed piece in this player's hand anyway: the block did not hold (or the piece came another way).
        const SeatState& st = now[static_cast<std::size_t>(k)];
        if (st.Any() && game.SplitNow()) {
            const auto eq = reader.read_equipment();
            const std::uint8_t drawn = eq && eq->drawn ? *eq->drawn : 0;
            const bool sword_out = st.sword_off && (drawn & (1u << addr::kSlotSword)) != 0;
            const bool shield_up = st.shield_off && guarding;
            if ((sword_out || shield_up) && now_ms - g.loose_ms[static_cast<std::size_t>(k)] >= 2000) {
                g.loose_ms[static_cast<std::size_t>(k)] = now_ms;
                say("player " + std::to_string(k + 1) + ": " + (sword_out ? "the removed sword is in hand" : "") +
                    (sword_out && shield_up ? " and " : "") + (shield_up ? "the removed shield is up" : "") +
                    " (buttons held " + UB::NamesOf(held) + ", blocked " + UB::NamesOf(gate.Mask(k)) + ")");
            }
        }
    }
    std::array<bool, kSeats> sword_off{}, shield_off{};
    for (int k = 0; k < kSeats; ++k) {
        sword_off[static_cast<std::size_t>(k)] = now[static_cast<std::size_t>(k)].sword_off;
        shield_off[static_cast<std::size_t>(k)] = now[static_cast<std::size_t>(k)].shield_off;
    }
    const bool open = bs.on && game.SplitNow();
    gate.Set(open, sword_off, shield_off, bs.sword, UB::ShieldButtons(bs, g.learner.Learned()));
    for (int k = 0; k < kSeats; ++k) {
        const std::uint64_t m = gate.Mask(k);
        std::uint64_t& said = g.mask_said[static_cast<std::size_t>(k)];
        if (m != said) {
            said = m;
            if (m != 0 || st_any(now, k))
                say("player " + std::to_string(k + 1) + "'s buttons blocked: " + UB::NamesOf(m) +
                    (m == 0 ? (open ? "" : " (not split now: menus, talks and cutscenes keep every button)") : ""));
        }
        if (k >= 1) {
            // (coop_unequip_pad.h) Players 2 to 4: the same buttons, as the game's own bits, out of their Link's read.
            const std::uint64_t shield_npad = UB::ShieldButtons(bs, g.learner.Learned());
            std::uint64_t unknown_sword = 0, unknown_shield = 0;
            const std::uint32_t game_mask =
                UP::PieceMask(ps.sword, m & bs.sword, g.bits, UP::kSwordDefault, &unknown_sword) |
                UP::PieceMask(ps.shield, m & shield_npad & ~bs.sword, g.bits, 0, &unknown_shield);
            const std::uint32_t strip = ps.strip ? game_mask : 0;
            UP::TheStrip().SetMask(k, strip);
            std::uint32_t& ssaid = g.strip_said[static_cast<std::size_t>(k)];
            if (strip != ssaid) {
                ssaid = strip;
                say("player " + std::to_string(k + 1) + "'s Link reads its pad without the game's bits " + Hex(strip) +
                    (strip == 0 ? " (nothing taken out)" : " (taken out of its own controller for its own read only)"));
            }
            const std::uint64_t unknown = ps.strip ? (unknown_sword | unknown_shield) : 0;
            std::uint64_t& usaid = g.unknown_said[static_cast<std::size_t>(k)];
            if (unknown != usaid) {
                usaid = unknown;
                if (unknown != 0)
                    say("player " + std::to_string(k + 1) + "'s " + UB::NamesOf(unknown) +
                        " is NOT blocked yet: the game's own bit for it is not read yet (any player presses it a few times "
                        "in split play while their own piece is on; or LICHII_COOP_UNEQUIP_GAME_SHIELD=0x<hex>)");
            }
            if (!g.taken_said[static_cast<std::size_t>(k)] && UP::TheStrip().Taken(k) != 0) {
                g.taken_said[static_cast<std::size_t>(k)] = true;
                say("player " + std::to_string(k + 1) + ": a blocked button was taken out of their Link's read (first "
                    "time; put back at its stick read: " + std::to_string(UP::TheStrip().GivenBack()) + " so far)");
            }
        }
        const std::uint64_t b = gate.Blocked(k);
        if (TheSwitches().debug && b != g.blocked_said[static_cast<std::size_t>(k)] &&
            now_ms - g.debug_ms >= 1000) {
            g.blocked_said[static_cast<std::size_t>(k)] = b;
            say("debug: player " + std::to_string(k + 1) + ": " + std::to_string(b) + " pad reads with a blocked button");
        }
    }
    if (!g.dropped_said && CoopUnequipPad::TheStrip().Dropped() != 0) {
        g.dropped_said = true;
        say("a Link's button read was not followed by its stick read (patch 0024's site 1), so the bits taken out were "
            "not put back that frame (the game fills the controller anew each frame)");
    }
}
}  // namespace

void CaveFrame(CoopPuppet::Guest& guest, const std::vector<CoopLocalSaria::Driven>& driven, std::uint64_t main_base,
               std::uint64_t now_ms, const std::function<void(const std::string&)>& log) {
    const Switches& sw = TheSwitches();
    if (!sw.on) return;
    Glue& g = G();
    CoopLocalGame::Game* game = CoopLocalGame::Installed();
    const std::vector<CoopLocalGame::SeatNow> seats =
        game != nullptr && main_base != 0 ? CoopLocalGame::Seats() : std::vector<CoopLocalGame::SeatNow>{};
    const bool active = !seats.empty();
    Book& book = TheBook();
    if (!active && g.hider.Size() == 0) {
        // No extra player in play and nothing of ours on any model: single player and normal co-op end here.
        if (book.Active()) book.Set(false, Worn{});
        CoopUnequipBlock::TheGate().Set(false, {}, {}, 0, 0);   // (coop_unequip_block.h: nothing blocked)
        for (int k = 1; k < kSeats; ++k) CoopUnequipPad::TheStrip().SetMask(k, 0);   // (coop_unequip_pad.h: the same)
        g.close_ups = CloseUps{};
        g.said_on = false;
        g.said = {};
        return;
    }
    const auto say = [&log](const std::string& line) {
        if (log) log("unequip: " + line);
    };
    const Read read = [&guest](std::uint64_t a, void* out, std::size_t n) { return guest.Read(a, out, n); };
    const Write write = [&guest](std::uint64_t a, const void* in, std::size_t n) { return guest.Write(a, in, n); };
    const int owner = active ? game->Pads().MenuOwner() : -1;
    // What the save wears: each frame while a menu has an owner, four times a second otherwise. A failed read
    // keeps the last one.
    if (active && (owner >= 0 || !g.worn_read || now_ms - g.worn_ms >= 250)) {
        g.worn_ms = now_ms;
        Memory memory(main_base, *game);
        coop::host::GameFlags flags(memory);
        const auto weapon = flags.get_string64(kEquipWeaponFlag);
        const auto shield = flags.get_string64(kEquipShieldFlag);
        if (weapon && shield) {
            g.worn = Worn{*weapon, *shield};
            g.worn_read = true;
        }
    }
    book.Set(active && g.worn_read, g.worn);
    // TEST ONLY (batch 5's round): LICHII_COOP_UNEQUIP_TEST_FILE names a file of lines "SEAT sword|shield" (seat 0 =
    // player 1). Each line counts as that seat's A on the piece the save wears, as if it came from the pause page;
    // the file is emptied when read. Unset (the default): nothing is read. It stands in for the pause press while the
    // game is not built with wrap 25 (the press itself is then NOT proven by a round that uses this).
    static const char* const test_file = std::getenv("LICHII_COOP_UNEQUIP_TEST_FILE");
    static std::uint64_t test_ms = 0;
    if (test_file != nullptr && *test_file != 0 && active && g.worn_read && now_ms - test_ms >= 250) {
        test_ms = now_ms;
        std::vector<std::pair<int, std::string>> asked;
        {
            std::ifstream in(test_file);
            int seat = 0;
            std::string kind;
            while (in >> seat >> kind) asked.emplace_back(seat, kind);
        }
        if (!asked.empty()) {
            std::ofstream(test_file, std::ios::trunc).flush();
            std::int64_t at = NowMs();
            for (const auto& [seat, kind] : asked) {
                const std::string& piece = kind == "shield" ? g.worn.shield : g.worn.weapon;
                const Verdict v = book.Press(seat, addr::kPauseReturn, piece, at);
                at += 10000;   // (lines of one read are separate presses, not one page asking twice)
                say("TEST FILE press (not the pause page's): seat " + std::to_string(seat) + " " + kind + " '" + piece +
                    "': " + (v.act != Act::pass ? Text(v, piece) : std::string("not taken")));
            }
        }
    }
    if (active && !g.said_on) {
        g.said_on = true;
        say(std::string("on (LICHII_COOP_UNEQUIP=1, a probe): A on the worn sword or shield in a player's own pause menu "
                        "hides it or shows it again, for that player only; looks only, the piece still swings and blocks") +
            (sw.hide ? "" : "; LICHII_COOP_UNEQUIP_HIDE=0: nothing is hidden"));
    }
    // The seats in play: a seat that left wears everything again.
    std::array<bool, kSeats> in_play{};
    in_play[0] = true;
    for (const CoopLocalGame::SeatNow& s : seats)
        if (s.player >= 1 && s.player < kSeats) in_play[static_cast<std::size_t>(s.player)] = true;
    for (int k = 1; k < kSeats; ++k)
        if (!in_play[static_cast<std::size_t>(k)]) book.Leave(k);
    const Seats now = book.Now();

    std::vector<Body> bodies;
    if (const std::uint64_t first = CoopPose::FindPlayer(guest, main_base)) bodies.push_back(Body{0, first});
    for (const CoopLocalGame::SeatNow& s : seats)
        if (s.player >= 1 && s.player < kSeats && s.actor != 0) bodies.push_back(Body{s.player, s.actor});
    for (const CoopLocalSaria::Driven& d : driven) {
        if (d.puppet == 0 || !d.live || !d.is_saria) continue;
        if (const int k = CoopLocalSaria::PlayerOf(d.number)) {
            bodies.push_back(Body{k, d.puppet});   // her puppet in play
        } else if (d.number == CoopLocalPauseSaria::kNumber) {
            bodies.push_back(Body{owner, d.puppet});   // (the director way's close-up puppet)
        }
    }
    std::uint64_t shown = 0;
    if (const std::uint64_t manager = CoopLocalPauseSaria::PouchManager(read, main_base)) {
        if (const auto link = CoopLocalPauseSaria::ReadLink(guest, manager)) {
            if (link->Valid()) shown = CoopLocalPauseSaria::ActorOf(guest, *link);
        }
    }
    for (const Body& b : g.close_ups.Step(read, shown, owner)) bodies.push_back(b);

    Pieces pieces = Plan(read, bodies, now, g.worn);
    if (!sw.hide) pieces.hidden.clear();
    const Hider::Result r = g.hider.Apply(
        read, write, [&guest](std::uint64_t actor) { return CoopColors::ModelOf(guest, actor); }, pieces, sw.bit);
    for (int k = 0; k < kSeats; ++k) {
        const SeatState& a = now[static_cast<std::size_t>(k)];
        SeatState& b = g.said[static_cast<std::size_t>(k)];
        if (a == b) continue;
        b = a;
        say("player " + std::to_string(k + 1) + " wears " + (a.sword_off ? "no sword" : "the sword") + " and " +
            (a.shield_off ? "no shield" : "the shield") + " (the save: '" + g.worn.weapon + "', '" + g.worn.shield + "')");
    }
    for (const std::uint64_t piece : r.foreign) {
        say("piece " + Hex(piece) + " ('" + PieceName(read, piece) + "') already has bit " + Hex(sw.bit) +
            " in its hide mask: not ours, left alone (try LICHII_COOP_UNEQUIP_BIT=10)");
    }
    if (sw.debug && (r.lost != 0 || r.forgotten != 0)) {
        say("debug: " + std::to_string(r.lost) + " hidden piece(s) out of sight (kept in the books), " +
            std::to_string(r.forgotten) + " gone with their actor (not written)");
    }
    if (r.set != 0 || r.cleared != 0) {
        say(std::to_string(r.set) + " piece(s) hidden, " + std::to_string(r.cleared) + " shown again; " +
            std::to_string(g.hider.Size()) + " hidden now");
    }
    if (active) {
        Buttons(guest, g, *game, main_base, now, seats, now_ms, say);
    } else {
        CoopUnequipBlock::TheGate().Set(false, {}, {}, 0, 0);   // (no extra player now: every button gets through)
        for (int k = 1; k < kSeats; ++k) CoopUnequipPad::TheStrip().SetMask(k, 0);
    }
    if (sw.debug && now_ms - g.debug_ms >= 1000) {
        g.debug_ms = now_ms;
        std::string line = "debug: owner " + std::to_string(owner) + ", presses " + std::to_string(book.Presses()) + ", bodies";
        for (const Body& b : bodies) {
            line += " [" + std::to_string(b.seat) + " " + Hex(b.actor) + " sword " +
                    Hex(PieceIn(read, b.actor, addr::kSlotSword, b.asleep_ok)) + " shield " +
                    Hex(PieceIn(read, b.actor, addr::kSlotShield, b.asleep_ok)) + "]";
        }
        say(line + ", live " + std::to_string(pieces.live.size()) + ", hidden " + std::to_string(g.hider.Size()));
    }
}

}  // namespace CoopUnequip
