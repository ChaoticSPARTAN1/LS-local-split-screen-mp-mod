// Tests for "is what Saria holds of her Player's own really drawn" (lichii/hook/coop_local_hook_draw.h, stream
// rc2-hookhand): the switches, the draw-unit walk on a fake game memory, the gate verdict, the watch and its lines.
// Credit: ChaoticSPARTAN1.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_hook_draw.h"

namespace {

using namespace CoopLocalHookDraw;
namespace ad = CoopLocalHookDraw::addr;

Switches Env(const std::map<std::string, std::string>& env) {
    return Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

// A byte-addressed fake of the game's memory: a read of any byte never written fails, as an unmapped page would.
class Fake : public CoopPuppet::Guest {
public:
    bool Read(std::uint64_t address, void* out, std::size_t size) override {
        auto* o = static_cast<std::uint8_t*>(out);
        for (std::size_t i = 0; i < size; ++i) {
            const auto it = mem.find(address + i);
            if (it == mem.end()) return false;
            o[i] = it->second;
        }
        ++reads;
        return true;
    }
    bool Write(std::uint64_t address, const void* in, std::size_t size) override {
        const auto* p = static_cast<const std::uint8_t*>(in);
        for (std::size_t i = 0; i < size; ++i) mem[address + i] = p[i];
        writes.push_back(address);
        return true;
    }
    template <typename T>
    void Put(std::uint64_t address, T v) {
        std::uint8_t b[sizeof(T)];
        std::memcpy(b, &v, sizeof(T));
        for (std::size_t i = 0; i < sizeof(T); ++i) mem[address + i] = b[i];
    }
    template <typename T>
    T Get(std::uint64_t address) {
        T v{};
        Read(address, &v, sizeof v);
        return v;
    }
    std::map<std::uint64_t, std::uint8_t> mem;
    std::vector<std::uint64_t> writes;
    int reads = 0;
};

constexpr std::uint64_t kMain = 0x80000000;
constexpr std::uint64_t kDefaultGetter = 0x80123450;

// One actor laid out as the game's show walks it: parts, model, the component (default getter) with `flags.size()`
// units, and `more` further lists of `more_units` units each. Returns the addresses of the units' flag words.
struct Built {
    std::uint64_t actor = 0, model = 0, parts = 0, component = 0;
    std::vector<std::uint64_t> flag_words;
};
Built Build(Fake& g, std::uint64_t base, const std::vector<std::uint32_t>& flags, int more = 0,
            const std::vector<std::uint32_t>& more_flags = {}, bool custom_getter = false) {
    Built b;
    g.Put<std::uint64_t>(kMain + ad::kDefaultGetterCell, kDefaultGetter);
    b.actor = base;
    b.parts = base + 0x10000;
    b.model = base + 0x20000;
    b.component = base + 0x30000;
    const std::uint64_t vtable = base + 0x38000;
    g.Put<std::uint64_t>(b.actor + ad::kActorParts, b.parts);
    g.Put<std::uint32_t>(b.actor + ad::kActorFlags, ad::kActorModelDrawn);
    g.Put<std::uint64_t>(b.parts + ad::kPartsModel, b.model);
    g.Put<std::uint64_t>(b.parts + ad::kPartsComponent, b.component);
    g.Put<std::uint64_t>(b.model + ad::kModelActor, b.actor);
    g.Put<std::uint8_t>(b.model + ad::kModelMask, 0);
    g.Put<std::uint32_t>(b.model + ad::kModelDirty, 0);
    g.Put<std::uint32_t>(b.model + ad::kModelKind, 0x100u);
    g.Put<std::uint16_t>(b.model + ad::kModelInherit, 0x7);
    g.Put<std::uint64_t>(b.component, vtable);
    g.Put<std::uint64_t>(vtable + ad::kComponentGetter, custom_getter ? 0x80999990 : kDefaultGetter);
    std::uint64_t next = base + 0x40000;
    const auto list_of = [&](const std::vector<std::uint32_t>& fl) {
        const std::uint64_t list = next, array = next + 0x100;
        next += 0x200 + ((8 * fl.size() + 0xff) & ~std::size_t{0xff});   // (room for the whole entry array)
        g.Put<std::int32_t>(list + ad::kListCount, static_cast<std::int32_t>(fl.size()));
        g.Put<std::uint64_t>(list + ad::kListArray, array);
        for (std::size_t i = 0; i < fl.size(); ++i) {
            const std::uint64_t entry = next, unit = next + 0x100, render = next + 0x200, node = next + 0x300;
            next += 0x400;
            g.Put<std::uint64_t>(array + 8 * i, entry);
            g.Put<std::uint64_t>(entry + ad::kEntryUnit, unit);
            g.Put<std::uint64_t>(unit + ad::kUnitRender, render);
            g.Put<std::uint64_t>(render + ad::kRenderNode, node);
            g.Put<std::uint32_t>(node + ad::kNodeFlags, fl[i]);
            b.flag_words.push_back(node + ad::kNodeFlags);
        }
        return list;
    };
    g.Put<std::uint64_t>(b.component + ad::kComponentList, list_of(flags));
    if (more > 0) {
        const std::uint64_t holder = next, array = next + 0x100;
        next += 0x400;
        g.Put<std::uint64_t>(b.parts + ad::kPartsMoreLists, holder);
        g.Put<std::int32_t>(holder + ad::kListCount, more);
        g.Put<std::uint64_t>(holder + ad::kListArray, array);
        for (int i = 0; i < more; ++i) g.Put<std::uint64_t>(array + ad::kMoreStride * static_cast<std::uint64_t>(i), list_of(more_flags));
    } else {
        g.Put<std::uint64_t>(b.parts + ad::kPartsMoreLists, 0);
    }
    return b;
}

constexpr std::uint32_t H = ad::kFlagHideable, X = ad::kFlagHidden;

}  // namespace

TEST_CASE("hook draw: switches (default: the fix and the lines on, 0 / log / off)") {
    const Switches d = Env({});
    CHECK(d.show == Switches::Show::units);
    CHECK(d.log);
    CHECK(d.boomerang);
    CHECK(d.Acts());
    CHECK(d.Writes());
    const Switches off = Env({{"LICHII_COOP_LOCAL_HOOK_SHOW", "0"}});
    CHECK(off.show == Switches::Show::off);
    CHECK_FALSE(off.Writes());
    CHECK(off.Acts());   // (the lines still read: the A/B launch measures the same with the fix off)
    CHECK(Env({{"LICHII_COOP_LOCAL_HOOK_SHOW", "off"}}).show == Switches::Show::off);
    const Switches log = Env({{"LICHII_COOP_LOCAL_HOOK_SHOW", "log"}});
    CHECK(log.show == Switches::Show::log);
    CHECK_FALSE(log.Writes());
    const Switches none = Env({{"LICHII_COOP_LOCAL_HOOK_SHOW", "0"}, {"LICHII_COOP_LOCAL_HOOK_DRAWLOG", "0"}});
    CHECK_FALSE(none.Acts());   // (both 0: RC2 exactly, not even a read)
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_HOOK_BOOMERANG", "0"}}).boomerang);
    CHECK(Env({{"LICHII_COOP_LOCAL_HOOK_SHOW", "1"}}).show == Switches::Show::units);   // (anything else: the default)
    CHECK(std::string(Text(Switches::Show::log)) == "log");
}

TEST_CASE("hook draw: which pieces are her Player's own") {
    CHECK(IsHookName("Weapon_Range_Hookshot"));
    CHECK(IsHookName("Weapon_Range_Longshot"));
    CHECK_FALSE(IsHookName("Weapon_Range_Bow"));
    CHECK(IsBoomerangName("Weapon_Boomerang"));
    CHECK(IsBoomerangName("Item_Boomerang"));
    CHECK_FALSE(IsBoomerangName("CoopShot_Boomerang"));   // (a remote player's stand-in)
    CHECK_FALSE(IsBoomerangName("Boomerang"));
    CHECK_FALSE(IsBoomerangName("Weapon_Range_SlingShot"));
}

TEST_CASE("hook draw: the unit walk counts as the game's show walks, and shows only hideable hidden units") {
    Fake g;
    // component: hideable+hidden, hideable shown, NOT hideable but with 0x400 (the game never touches it: neither do we)
    const Built b = Build(g, 0x1000000, {H | X, H, X}, 2, {H | X | 0x1, 0x20});
    SUBCASE("read only") {
        const Units u = WalkUnits(g, kMain, b.actor, false);
        CHECK(u.read);
        CHECK_FALSE(u.custom);
        CHECK(u.lists == 3);
        CHECK(u.units == 7);
        CHECK(u.hideable == 4);
        CHECK(u.hidden == 3);
        CHECK(u.shown == 0);
        CHECK(g.writes.empty());
    }
    SUBCASE("show") {
        const Units u = WalkUnits(g, kMain, b.actor, true);
        CHECK(u.hidden == 3);
        CHECK(u.shown == 3);
        CHECK(g.Get<std::uint32_t>(b.flag_words[0]) == H);
        CHECK(g.Get<std::uint32_t>(b.flag_words[1]) == H);
        CHECK(g.Get<std::uint32_t>(b.flag_words[2]) == X);   // (not hideable: left as it is)
        CHECK(g.Get<std::uint32_t>(b.flag_words[3]) == (H | 0x1));   // (other bits kept)
        CHECK(g.Get<std::uint32_t>(b.flag_words[4]) == 0x20);
        CHECK(g.writes.size() == 3);
        // a second walk finds nothing hidden and writes nothing
        g.writes.clear();
        const Units again = WalkUnits(g, kMain, b.actor, true);
        CHECK(again.hidden == 0);
        CHECK(g.writes.empty());
    }
}

TEST_CASE("hook draw: a custom getter, bad pointers and long lists are never walked past") {
    SUBCASE("custom getter: its list is not walked, nothing written") {
        Fake g;
        const Built b = Build(g, 0x2000000, {H | X}, 0, {}, true);
        const Units u = WalkUnits(g, kMain, b.actor, true);
        CHECK(u.read);
        CHECK(u.custom);
        CHECK(u.units == 0);
        CHECK(g.writes.empty());
    }
    SUBCASE("no default getter cell (main not known): treated as custom") {
        Fake g;
        const Built b = Build(g, 0x2000000, {H | X});
        const Units u = WalkUnits(g, 0, b.actor, true);
        CHECK(u.custom);
        CHECK(g.writes.empty());
    }
    SUBCASE("a unit whose render pointer is unreadable is skipped, the rest walked") {
        Fake g;
        const Built b = Build(g, 0x2000000, {H | X, H | X});
        // break the first unit's render -> node link
        for (std::uint64_t i = 0; i < 8; ++i) g.mem.erase(b.flag_words[0] - ad::kNodeFlags - 0x300 + 0x200 + ad::kRenderNode + i);
        const Units u = WalkUnits(g, kMain, b.actor, true);
        CHECK(u.units == 1);
        CHECK(u.shown == 1);
        CHECK(g.Get<std::uint32_t>(b.flag_words[0]) == (H | X));
    }
    SUBCASE("an empty or negative count") {
        Fake g;
        const Built b = Build(g, 0x2000000, {});
        CHECK(WalkUnits(g, kMain, b.actor, true).lists == 0);
        std::uint64_t list = 0;
        g.Read(b.component + ad::kComponentList, &list, 8);
        g.Put<std::int32_t>(list + ad::kListCount, -5);
        CHECK(WalkUnits(g, kMain, b.actor, true).units == 0);
    }
    SUBCASE("more units than our bound: cut, never past it") {
        Fake g;
        std::vector<std::uint32_t> many(static_cast<std::size_t>(kMostUnits) + 5, H | X);
        const Built b = Build(g, 0x2000000, many);
        const Units u = WalkUnits(g, kMain, b.actor, true);
        CHECK(u.cut);
        CHECK(u.units == kMostUnits);
        CHECK(g.Get<std::uint32_t>(b.flag_words.back()) == (H | X));
    }
    SUBCASE("no actor / no parts") {
        Fake g;
        CHECK_FALSE(WalkUnits(g, kMain, 0, true).read);
        CHECK_FALSE(WalkUnits(g, kMain, 0x5000000, true).read);
        CHECK(g.writes.empty());
    }
}

TEST_CASE("hook draw: the state, and the gate the game left") {
    Fake g;
    const Built piece = Build(g, 0x1000000, {H, H});
    const Built ref = Build(g, 0x3000000, {H});
    const State r = ReadState(g, kMain, ref.actor, false);
    REQUIRE(r.read);
    CHECK(RefDrawsBit19(&r));
    SUBCASE("all open") {
        const State s = ReadState(g, kMain, piece.actor, false);
        CHECK(s.read);
        CHECK(s.model == piece.model);
        CHECK(s.inherit == 0x7);
        CHECK(Judge(s, &r) == Gate::open);
        CHECK(After(Gate::open, s, &r, false) == Gate::open);
    }
    SUBCASE("our bit (round saa2): mask") {
        g.Put<std::uint8_t>(piece.model + ad::kModelMask, ad::kOurs);
        CHECK(Judge(ReadState(g, kMain, piece.actor, false), &r) == Gate::mask);
    }
    SUBCASE("the hide byte 0, the unit hidden by the hidden owner (saa6): units") {
        for (const auto w : piece.flag_words) g.Put<std::uint32_t>(w, H | X);
        const State s = ReadState(g, kMain, piece.actor, false);
        CHECK(s.mask == 0);
        CHECK(Judge(s, &r) == Gate::units);
        CHECK(After(Gate::units, s, &r, false) == Gate::units);   // (nothing shown: still shut)
    }
    SUBCASE("the update never took the byte's change: not-taken, pending: waits") {
        g.Put<std::uint32_t>(piece.actor + ad::kActorFlags, 0);
        CHECK(Judge(ReadState(g, kMain, piece.actor, false), &r) == Gate::not_taken);
        CHECK(WantsRedo(Gate::not_taken));
        CHECK_FALSE(WantsRedo(Gate::units));
        g.Put<std::uint32_t>(piece.model + ad::kModelDirty, ad::kDirtyVisible);
        CHECK(Judge(ReadState(g, kMain, piece.actor, false), &r) == Gate::waits);
    }
    SUBCASE("bit 19 is only a gate when the drawn reference has it") {
        g.Put<std::uint32_t>(piece.actor + ad::kActorFlags, 0);
        g.Put<std::uint32_t>(ref.actor + ad::kActorFlags, 0);
        const State r0 = ReadState(g, kMain, ref.actor, false);
        CHECK_FALSE(RefDrawsBit19(&r0));
        CHECK(Judge(ReadState(g, kMain, piece.actor, false), &r0) == Gate::open);
        CHECK(Judge(ReadState(g, kMain, piece.actor, false), nullptr) == Gate::open);
    }
    SUBCASE("review B2: what we cannot see is unknown, never open") {
        g.Put<std::uint32_t>(piece.model + ad::kModelKind, 0x100u | ad::kKindUnitsHidden);
        const State k = ReadState(g, kMain, piece.actor, false);
        CHECK(Judge(k, &r) == Gate::unknown);
        CHECK(std::string(OpenText(Judge(k, &r))) == "?");
        CHECK_FALSE(Shut(Gate::unknown));
        CHECK(Shut(Gate::units));
        CHECK(Shut(Gate::unreadable));
        CHECK_FALSE(Shut(Gate::open));
        // a custom list getter: its list is not walked, so not judged open
        Fake c;
        const Built cu = Build(c, 0x2000000, {H}, 0, {}, true);
        CHECK(Judge(ReadState(c, kMain, cu.actor, false), &r) == Gate::unknown);
        // a list cut at our bound
        Fake m;
        const Built many = Build(m, 0x2000000, std::vector<std::uint32_t>(static_cast<std::size_t>(kMostUnits) + 1, H));
        CHECK(Judge(ReadState(m, kMain, many.actor, false), &r) == Gate::unknown);
        // units the game hid, shown by us, on a kind-0x1000 model: after our write it is unknown, not open
        g.Put<std::uint32_t>(piece.flag_words[0], H | X);
        const State w = ReadState(g, kMain, piece.actor, true);
        CHECK(Judge(w, &r) == Gate::units);
        CHECK(After(Gate::units, w, &r, false) == Gate::unknown);
    }
    SUBCASE("unreadable model, no units at all") {
        Fake h;
        CHECK(Judge(ReadState(h, kMain, 0x1234, false), &r) == Gate::unreadable);
        const Built empty = Build(g, 0x4000000, {});
        CHECK(Judge(ReadState(g, kMain, empty.actor, false), &r) == Gate::no_units);
    }
    SUBCASE("words only (walk_units false): no unit read, no write") {
        for (const auto w : piece.flag_words) g.Put<std::uint32_t>(w, H | X);
        g.writes.clear();
        const State s = ReadState(g, kMain, piece.actor, true, false);
        CHECK(s.units.units == 0);
        CHECK(g.writes.empty());
    }
}

TEST_CASE("hook draw: saa6 end to end - attached but not drawn, then shown") {
    // Her Player's hook: hide byte 0 (we took our bit off), its units hidden by the hidden owner's hide.
    Fake g;
    const Built hook = Build(g, 0x1000000, {H | X, H | X, H | X}, 1, {H | X});
    const Built her = Build(g, 0x3000000, {H, H});
    const State r = ReadState(g, kMain, her.actor, false, false);
    SUBCASE("fix off (LICHII_COOP_LOCAL_HOOK_SHOW=0 / log): drawn 0, gate units, nothing written") {
        const State s = ReadState(g, kMain, hook.actor, false);
        const Gate before = Judge(s, &r);
        CHECK(before == Gate::units);
        CHECK(After(before, s, &r, false) == Gate::units);
        CHECK(g.writes.empty());
    }
    SUBCASE("fix on: every hidden unit shown, gates-open 1 (by our own write: not proof)") {
        const State s = ReadState(g, kMain, hook.actor, true);
        const Gate before = Judge(s, &r);
        CHECK(before == Gate::units);   // (the line says what the game left)
        CHECK(s.units.shown == 4);
        CHECK(After(before, s, &r, false) == Gate::open);
        for (const auto w : hook.flag_words) CHECK(g.Get<std::uint32_t>(w) == H);
        // only the hook's own words were written: never her model or her Player's
        for (const auto a : g.writes) CHECK((a >= 0x1000000 && a < 0x2000000));
    }
    SUBCASE("fix on, units shown, but the model never took the change: a redo is asked, then it waits") {
        g.Put<std::uint32_t>(hook.actor + ad::kActorFlags, 0);
        const State s = ReadState(g, kMain, hook.actor, true);
        const Gate before = Judge(s, &r);
        const Gate mid = After(before, s, &r, false);
        CHECK(mid == Gate::not_taken);
        CHECK(WantsRedo(mid));
        CHECK(After(before, s, &r, true) == Gate::waits);
    }
}

TEST_CASE("hook draw: the fix writes only at HER hand (review B3 / B4)") {
    // B4: the hook carried to her hand this frame
    ShowGate hook;
    hook.carried_now = true;
    CHECK(MayShow(hook));
    // B4: saa6 l.11581 - the hook sat 0.493 m from her Player's hand at take-out; the carry refused (not carried, not
    // kept): never shown, however near either body's hand (the old 0.60 m kHandReach test let it through)
    hook = ShowGate{};
    hook.to_her_hand = 0.493f;
    CHECK_FALSE(MayShow(hook));
    hook.to_her_hand = 0.05f;   // (near her hand, but the game placed it, not our carry: e.g. holstered, settling)
    CHECK_FALSE(MayShow(hook));
    // kept where the carry left it, still at her hand: shown; her hand moved away since: not
    hook.kept = true;
    CHECK(MayShow(hook));
    hook.to_her_hand = kNearHand + 0.01f;
    CHECK_FALSE(MayShow(hook));
    hook.to_her_hand = -1.0f;   // (no hand bone of hers read)
    CHECK_FALSE(MayShow(hook));
    hook.to_her_hand = std::nanf("");
    CHECK_FALSE(MayShow(hook));
    // B3: the kid's boomerang at her PLAYER's hand (sak12: 0.03-0.3 m from hers): only within kNearHand of HER hand
    ShowGate boom;
    boom.needs_carry = false;
    boom.to_her_hand = 0.30f;
    CHECK_FALSE(MayShow(boom));
    boom.to_her_hand = 0.16f;
    CHECK_FALSE(MayShow(boom));
    boom.to_her_hand = 0.03f;
    CHECK(MayShow(boom));
    boom.to_her_hand = -1.0f;   // (its place unread)
    CHECK_FALSE(MayShow(boom));
    // B3: a bomb / nut: carried to her grip this frame, or by its place at her hand
    ShowGate bomb;
    bomb.needs_carry = false;
    bomb.carried_now = true;
    CHECK(MayShow(bomb));
    bomb.carried_now = false;
    bomb.to_her_hand = 0.12f;
    CHECK(MayShow(bomb));
    bomb.to_her_hand = 0.7f;   // (saa6: Player and puppet hands up to 0.7 m apart)
    CHECK_FALSE(MayShow(bomb));
    CHECK_FALSE(MayShow(ShowGate{}));   // (nothing known: no write)
}

TEST_CASE("hook draw: the watch counts, says on change and once a second, paces the redo") {
    Watch w;
    auto st = w.Frame(0xA, Gate::units, Gate::open, false, 1000);
    CHECK(st.say);   // (a new piece)
    st = w.Frame(0xA, Gate::units, Gate::open, false, 1016);
    CHECK_FALSE(st.say);
    st = w.Frame(0xA, Gate::units, Gate::units, false, 1032);
    CHECK(st.say);   // (the verdict changed)
    st = w.Frame(0xA, Gate::units, Gate::units, false, 1500);
    CHECK_FALSE(st.say);
    st = w.Frame(0xA, Gate::units, Gate::units, false, 2033);
    CHECK(st.say);   // (a second)
    CHECK(w.Now().frames == 5);
    CHECK(w.Now().open == 2);
    CHECK(w.Now().shut == 5);
    CHECK(w.Now().unknown == 0);
    SUBCASE("unknown frames are counted apart, never as open") {
        Watch u;
        u.Frame(0xD, Gate::open, Gate::unknown, false, 100);
        u.Frame(0xD, Gate::open, Gate::open, false, 116);
        CHECK(u.Now().unknown == 1);
        CHECK(u.Now().open == 1);
        CHECK(u.LetGo().unknown == 1);
    }
    SUBCASE("redo: at once, then every kRedoFrames frames, at most kMostRedos") {
        Watch r;
        int redos = 0;
        std::vector<int> at;
        for (int f = 0; f < 2000; ++f)
            if (r.Frame(0xB, Gate::not_taken, Gate::not_taken, true, 5000 + 16 * static_cast<std::uint64_t>(f)).redo) {
                ++redos;
                at.push_back(f);
            }
        CHECK(redos == kMostRedos);
        REQUIRE(at.size() >= 2);
        CHECK(at[0] == 0);
        CHECK(at[1] - at[0] == kRedoFrames);
    }
    SUBCASE("a new piece starts anew, let go gives the counters once") {
        st = w.Frame(0xC, Gate::open, Gate::open, false, 2050);
        CHECK(st.say);
        CHECK(w.Now().frames == 1);
        const auto s = w.LetGo();
        CHECK(s.piece == 0xC);
        CHECK(s.frames == 1);
        CHECK(s.open == 1);
        CHECK(w.LetGo().piece == 0);   // (nothing more)
    }
}

TEST_CASE("hook draw: the lines") {
    Line l;
    l.player = 1;
    l.adult = true;
    l.name = "Weapon_Range_Hookshot";
    l.what = "hook";
    l.before = Gate::units;
    l.after = Gate::open;
    l.piece.read = true;
    l.piece.units.units = 5, l.piece.units.hideable = 5, l.piece.units.hidden = 5, l.piece.units.shown = 5;
    l.owner.read = true;
    l.owner.mask = 0x80;
    l.root_to_hand = 0.031f;
    l.scale = 0.94f;
    l.frames = 46, l.open = 46, l.shut_by_game = 46;
    l.may_show = true;
    const std::string t = DrawLine(l);
    // (review B2: never "drawn"; B1: the root is the carry's)
    CHECK(t.starts_with("coop: draw: P2 adult 'Weapon_Range_Hookshot' hook gates-open 1 gate open (game: units) show units "
                        "at-her-hand 1 "));
    CHECK(t.find(" units 5/5/5 shown 5 root(carry) 0.031 scale 0.940 redo 0 frames 46 open 46 unknown 0 shut 46 redos 0 | "
                 "owner mask 0x80") != std::string::npos);
    CHECK(t.find("| ref mask ? ") != std::string::npos);   // (an unread reference says so)
    CHECK(t.ends_with(" (not proof: stills decide)"));      // (and the buffer is long enough for a whole line)
    CHECK(t.find(" drawn ") == std::string::npos);
    l.after = Gate::units;
    CHECK(DrawLine(l).find("gates-open 0 gate units (game: units)") != std::string::npos);
    l.after = Gate::unknown;
    CHECK(DrawLine(l).find("gates-open ? gate unknown (game: units)") != std::string::npos);
    l.name = std::string(60, 'N');   // (a long actor name still ends the line whole)
    CHECK(DrawLine(l).ends_with(" (not proof: stills decide)"));
    CHECK(LetGoLine(1, false, "Weapon_Boomerang", 200, 150, 10, 200) ==
          "coop: draw: P2 kid 'Weapon_Boomerang' let go: held 200 frames, gates open 150 (75%), unknown 10, the game had it "
          "shut 200 (not proof: stills decide)");
    CHECK(LetGoLine(1, true, "x", 0, 0, 0, 0).find("gates open 0 (0%)") != std::string::npos);
}

TEST_CASE("hook draw: a root's scale") {
    std::array<float, 16> m{0.94f, 0, 0, 0, 0, 0.94f, 0, 0, 0, 0, 0.94f, 0, 1, 2, 3, 1};
    CHECK(RowScale(m) == doctest::Approx(0.94f));
    m.fill(0);
    CHECK(RowScale(m) == 0.0f);
}
