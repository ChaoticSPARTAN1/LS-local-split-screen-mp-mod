// Tests for split screen's HUD, stream rc2hud-5 (HUD-INVENTORY H08, ledger B024/B033): player 2's item slot as the game's
// own (lichii/hook/coop_local_item_slot.h). The places are checked against player 1's half of round sak12 (the game's
// own slot, 960 x 540 HUD box): frame middle 886.5,64.5; page dots at 865.5/874/899/907.5; RB at y 23; RT at y 105;
// the count's right edge at 912.5, its middle at y 86. The labels: the game's button glyphs from the font Longshot serves
// (fix round 1, review 1 B1; the font reading ported from rc2-auto-8 with its tests), the drawn caps only as the
// fallback. Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_item_slot.h"

namespace {

using namespace CoopLocalItemSlot;
using CoopLocalHud::BLook;

// Player 1's HUD box in side by side at 1920 x 1080 (the keep fit: 960 x 540 at the top of his half); player 2's.
const Box kP1Hud{0, 0, 960, 540};
const Box kP2Hud{960, 0, 960, 540};

State Bombs() {
    State s;
    s.icon = "Item_Bomb";
    s.count = {20, 30};
    return s;
}
float MidX(const Box& b) { return b.x + b.w * 0.5f; }
float MidY(const Box& b) { return b.y + b.h * 0.5f; }
const Pic* Find(const Slot& s, Art a) {
    for (const Pic& p : s.pics)
        if (p.art == a) return &p;
    return nullptr;
}

// ---- Font fixtures (as rc2-auto-8's tests) -------------------------------------------------------------------------

// A minimal OpenType file: the table directory with head (upem at +18) and hhea (ascender +4, descender +6).
std::vector<std::uint8_t> TinyFont(int upem, int asc, int desc) {
    std::vector<std::uint8_t> f(12 + 2 * 16 + 54 + 36, 0);
    std::memcpy(f.data(), "OTTO", 4);
    f[4] = 0, f[5] = 2;
    const auto put16 = [&f](std::size_t o, int v) { f[o] = static_cast<std::uint8_t>((v >> 8) & 0xFF), f[o + 1] = static_cast<std::uint8_t>(v & 0xFF); };
    const auto put32 = [&f](std::size_t o, std::uint32_t v) {
        for (int i = 0; i < 4; i++) f[o + i] = static_cast<std::uint8_t>(v >> (24 - 8 * i));
    };
    const std::size_t head = 12 + 32, hhea = head + 54;
    std::memcpy(&f[12], "head", 4), put32(12 + 8, static_cast<std::uint32_t>(head)), put32(12 + 12, 54);
    std::memcpy(&f[28], "hhea", 4), put32(28 + 8, static_cast<std::uint32_t>(hhea)), put32(28 + 12, 36);
    put16(head + 18, upem);
    put16(hhea + 4, asc), put16(hhea + 6, desc);
    return f;
}

// Longshot's .bfotf: the magic and the size (big-endian), XORed with the key, then the font XORed per LE word.
std::vector<std::uint8_t> Obfuscate(const std::vector<std::uint8_t>& plain, std::uint32_t key) {
    const std::array<std::uint8_t, 4> k{static_cast<std::uint8_t>(key), static_cast<std::uint8_t>(key >> 8),
                                        static_cast<std::uint8_t>(key >> 16), static_cast<std::uint8_t>(key >> 24)};
    const std::uint32_t magic = 0x18029a7fu ^ key;
    std::vector<std::uint8_t> b{static_cast<std::uint8_t>(magic), static_cast<std::uint8_t>(magic >> 8),
                                static_cast<std::uint8_t>(magic >> 16), static_cast<std::uint8_t>(magic >> 24)};
    const auto n = static_cast<std::uint32_t>(plain.size());
    for (int i = 0; i < 4; i++) b.push_back(static_cast<std::uint8_t>((n >> (24 - 8 * i)) ^ k[i]));
    for (std::size_t i = 0; i < plain.size(); i++) b.push_back(plain[i] ^ k[i % 4]);
    return b;
}

// A zstd frame as Longshot writes the served font: FHD 0x80 (a 4-byte content size, a window byte), raw blocks.
std::vector<std::uint8_t> ZstdRawFrame(const std::vector<std::uint8_t>& data, std::size_t block = 1u << 16,
                                       bool checksum = false) {
    std::vector<std::uint8_t> b{0x28, 0xB5, 0x2F, 0xFD, static_cast<std::uint8_t>(0x80 | (checksum ? 4 : 0)), 0x38};
    const auto n = static_cast<std::uint32_t>(data.size());
    for (int i = 0; i < 4; i++) b.push_back(static_cast<std::uint8_t>(n >> (8 * i)));
    std::size_t at = 0;
    do {
        const std::size_t size = std::min(block, data.size() - at);
        const bool last = at + size == data.size();
        const std::uint32_t h = (last ? 1u : 0u) | static_cast<std::uint32_t>(size) << 3;
        b.push_back(static_cast<std::uint8_t>(h)), b.push_back(static_cast<std::uint8_t>(h >> 8)), b.push_back(static_cast<std::uint8_t>(h >> 16));
        b.insert(b.end(), data.begin() + static_cast<std::ptrdiff_t>(at), data.begin() + static_cast<std::ptrdiff_t>(at + size));
        at += size;
    } while (at < data.size());
    if (checksum) b.insert(b.end(), {1, 2, 3, 4});
    return b;
}

void WriteBytes(const std::filesystem::path& p, const std::vector<std::uint8_t>& b) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}

// Where the tests write their few small files: ITEM_SLOT_TEST_DIR (the stream's scratch, tools/check.sh), else the
// temporary folder.
std::filesystem::path TestDir(const char* name) {
    const char* v = std::getenv("ITEM_SLOT_TEST_DIR");
    const std::filesystem::path root = v != nullptr && *v != '\0' ? std::filesystem::path(v) : std::filesystem::temp_directory_path();
    return root / name;
}

// Whether a plain OpenType font maps a code point (its cmap's format 4 or 12 subtable), for the real served font.
bool MapsCodePoint(const std::vector<std::uint8_t>& f, std::uint32_t cp) {
    const auto u16 = [&f](std::size_t o) { return o + 2 <= f.size() ? static_cast<std::uint32_t>(f[o] << 8 | f[o + 1]) : 0u; };
    const auto u32 = [&f](std::size_t o) {
        return o + 4 <= f.size() ? static_cast<std::uint32_t>(f[o]) << 24 | f[o + 1] << 16 | f[o + 2] << 8 | f[o + 3] : 0u;
    };
    std::size_t cmap = 0;
    for (std::uint32_t i = 0; i < u16(4); i++)
        if (12 + 16 * i + 16 <= f.size() && std::memcmp(&f[12 + 16 * i], "cmap", 4) == 0) cmap = u32(12 + 16 * i + 8);
    if (cmap == 0) return false;
    for (std::uint32_t i = 0; i < u16(cmap + 2); i++) {
        const std::size_t sub = cmap + u32(cmap + 4 + 8 * i + 4);
        const std::uint32_t format = u16(sub);
        if (format == 4) {
            const std::uint32_t segs = u16(sub + 6) / 2;
            const std::size_t ends = sub + 14, starts = ends + 2 * segs + 2, deltas = starts + 2 * segs, offs = deltas + 2 * segs;
            for (std::uint32_t k = 0; k < segs; k++) {
                const std::uint32_t end = u16(ends + 2 * k), start = u16(starts + 2 * k);
                if (cp < start || cp > end) continue;
                const std::uint32_t ro = u16(offs + 2 * k);
                if (ro == 0) return ((cp + u16(deltas + 2 * k)) & 0xFFFF) != 0;
                const std::uint32_t g = u16(offs + 2 * k + ro + 2 * (cp - start));
                return g != 0;
            }
        } else if (format == 12) {
            for (std::uint32_t k = 0; k < u32(sub + 12); k++) {
                const std::size_t g = sub + 16 + 12 * k;
                if (cp >= u32(g) && cp <= u32(g + 4)) return true;
            }
        }
    }
    return false;
}

// ---- A fake draw table (HosCoopDraw's members) --------------------------------------------------------------------
struct Call {
    std::string what;   // "rect", "text"
    float x = 0, y = 0, px = 0;
    std::uint32_t rgba = 0;
    std::string s;
    int font = 0;
};
struct Record {
    std::vector<Call> calls;
    std::vector<std::string> fonts;
    int font_now = 0;
    int font_id = 40;   // (the next id font() gives; 0: it fails)
};
Record& Rec() {
    static Record r;
    return r;
}
struct FakeDraw {
    float width = 1920, height = 1080;
    void* user = nullptr;
    void (*rect)(void*, float, float, float, float, std::uint32_t, float) = [](void*, float x0, float y0, float, float, std::uint32_t c,
                                                                                 float) {
        Rec().calls.push_back({"rect", x0, y0, 0, c, {}, Rec().font_now});
    };
    void (*text)(void*, float, float, float, std::uint32_t, const char*) = [](void*, float x, float y, float px, std::uint32_t c,
                                                                                const char* s) {
        Rec().calls.push_back({"text", x, y, px, c, s, Rec().font_now});
    };
    float (*text_width)(void*, float, const char*) = [](void*, float px, const char*) { return 0.9f * px; };
    int (*font)(void*, const char*) = [](void*, const char* path) {
        Rec().fonts.push_back(path);
        return Rec().font_id == 0 ? 0 : Rec().font_id + static_cast<int>(Rec().fonts.size());
    };
    void (*use_font)(void*, int) = [](void*, int id) { Rec().font_now = id; };
};

}  // namespace

TEST_CASE("item slot: switches") {
    CHECK(On(nullptr));
    CHECK(On("1"));
    CHECK_FALSE(On("0"));
    CHECK(KeysFrom(nullptr) == Keys::xbox);
    CHECK(KeysFrom("switch") == Keys::nx);
    CHECK(KeysFrom("0") == Keys::none);
    CHECK(KeysFrom("x") == Keys::xbox);
    CHECK_FALSE(LowFrom(nullptr));
    CHECK_FALSE(LowFrom("0"));
    CHECK(LowFrom("1"));
    CHECK(CountFrom(nullptr));
    CHECK_FALSE(CountFrom("0"));
    CHECK(KeyWords(Keys::xbox)[0] == "RB");
    CHECK(KeyWords(Keys::xbox)[1] == "RT");
    CHECK(KeyWords(Keys::nx)[0] == "R");
    CHECK(KeyWords(Keys::nx)[1] == "ZR");
    CHECK(KeyWords(Keys::none)[0].empty());
    CHECK(GlyphsFrom(nullptr));
    CHECK(GlyphsFrom("1"));
    CHECK_FALSE(GlyphsFrom("0"));
    CHECK(ServedFontPath(nullptr) == std::filesystem::path("cache/prompts/External.bfotf.zs"));
    CHECK(ServedFontPath("") == std::filesystem::path("cache/prompts/External.bfotf.zs"));
    CHECK(ServedFontPath("/x/y.zs") == std::filesystem::path("/x/y.zs"));
}

TEST_CASE("item slot: each ammo item reads the pouch count docs/items.md names") {
    // PouchData.<item>.StockNum hashes from docs/items.md's pouch table
    CHECK(StockHash("Item_Bomb") == 0xdb1bcd4fu);
    CHECK(StockHash("Item_DekuStick") == 0xb9494411u);
    CHECK(StockHash("Item_DekuNut") == 0xf30d9f54u);
    CHECK(StockHash("Item_DekuSeed") == 0x5fadf7fcu);
    CHECK(StockHash("Item_Arrow_Normal") == 0x518ec74bu);
    CHECK(StockHash("Item_Bombchu") == 0xdf7c517au);
    CHECK(StockHash("Item_MagicBean") == 0xb003124du);
    REQUIRE(AmmoOf("Weapon_Range_SlingShot") != nullptr);
    CHECK(AmmoOf("Weapon_Range_SlingShot")->ammo == "Item_DekuSeed");
    CHECK(AmmoOf("Pouch_Range_BowAndArrow_Fire")->ammo == "Item_Arrow_Normal");
    CHECK(AmmoOf("Weapon_Range_Bow")->capacity == kCapArrow);
    CHECK(AmmoOf("Item_Bombchu")->capacity == kCapBomb);
    // every icon with a count is one the HUD pack has (coop_local_hud.h kItemIcons)
    for (const AmmoRow& r : kAmmo) {
        bool known = false;
        for (const auto& i : CoopLocalHud::kItemIcons) known = known || r.icon == i.icon;
        CHECK_MESSAGE(known, r.icon);
    }
    // no count for items without ammo
    CHECK(AmmoOf("Item_Hookshot") == nullptr);
    CHECK(AmmoOf("Item_Boomerang") == nullptr);
    CHECK(AmmoOf("Item_Bottle") == nullptr);
    CHECK(AmmoOf("") == nullptr);
}

TEST_CASE("item slot: her count from the game's flags") {
    std::map<std::uint32_t, std::int32_t> flags{{StockHash("Item_Bomb"), 20}, {kCapBomb, 30}, {StockHash("Item_DekuStick"), 10},
                                                {kCapStick, 10}, {StockHash("Item_Bombchu"), 5000}};
    const auto get = [&flags](std::uint32_t h) -> std::optional<std::int32_t> {
        const auto it = flags.find(h);
        if (it == flags.end()) return std::nullopt;
        return it->second;
    };
    CHECK(Sample("Item_Bomb", get) == Count{20, 30});
    CHECK(Sample("Item_DekuStick", get) == Count{10, 10});
    CHECK(Sample("Item_Bombchu", get) == Count{999, 30});     // (held to 3 digits; Bomb capacity 30)
    CHECK(Sample("Item_DekuNut", get) == Count{});            // (not read: none drawn)
    CHECK(Sample("Item_Hookshot", get) == Count{});           // (no ammo)
    CHECK(Sample("Item_Bomb", {}) == Count{});
    flags[StockHash("Item_DekuNut")] = -3;
    CHECK(Sample("Item_DekuNut", get) == Count{});
    flags[StockHash("Item_DekuNut")] = 0;
    CHECK(Sample("Item_DekuNut", get) == Count{0, 0});        // (0 nuts: a grey 0, as the game's)
}

TEST_CASE("item slot: the count's colour follows the game's NumMax and NumMin") {
    CHECK(LookOf({20, 30}) == NumLook::normal);
    CHECK(LookOf({30, 30}) == NumLook::full);
    CHECK(LookOf({31, 30}) == NumLook::full);
    CHECK(LookOf({0, 30}) == NumLook::empty);
    CHECK(LookOf({50, 0}) == NumLook::normal);   // (capacity unknown: never green)
    CHECK(NumColour(NumLook::normal) == Rgba(255, 253, 228, 255));
    CHECK(NumColour(NumLook::full) == kNumFull);
    CHECK(NumColour(NumLook::empty) == kNumEmpty);
    CHECK(kNumFull != kNumNormal);
}

TEST_CASE("item slot: placed where the game places player 1's (sak12, 960 x 540 box)") {
    const auto s = Place(kP1Hud, Bombs(), 341.0f);
    REQUIRE(s.has_value());
    CHECK(MidX(s->frame) == doctest::Approx(886.5f).epsilon(0.001));
    CHECK(MidY(s->frame) == doctest::Approx(64.5f).epsilon(0.001));
    CHECK(s->frame.w == doctest::Approx(380.0f * 0.85f * 0.25f));
    REQUIRE(s->dots.size() == 4);
    CHECK(MidX(s->dots[0].at) == doctest::Approx(865.5f));
    CHECK(MidX(s->dots[1].at) == doctest::Approx(874.0f));
    CHECK(MidX(s->dots[2].at) == doctest::Approx(899.0f));
    CHECK(MidX(s->dots[3].at) == doctest::Approx(907.5f));
    CHECK(MidY(s->dots[0].at) == doctest::Approx(26.0f));
    CHECK(s->dots[0].at.w == doctest::Approx(5.0f));
    CHECK(s->dots[0].rgba == kDotOuter);
    CHECK(s->dots[1].rgba == kDotInner);
    CHECK(s->dots[2].rgba == kDotInner);
    CHECK(s->dots[3].rgba == kDotOuter);
    REQUIRE(s->short_cut.has_value());
    CHECK(s->short_cut->word == "RB");
    CHECK(s->short_cut->x == doctest::Approx(886.5f));
    CHECK(s->short_cut->y == doctest::Approx(23.0f));
    REQUIRE(s->assign.has_value());
    CHECK(s->assign->word == "RT");
    CHECK(s->assign->y == doctest::Approx(105.3f).epsilon(0.002));
    CHECK(s->assign->h > s->short_cut->h);   // (a trigger's cap is taller than a bumper's)
    REQUIRE(s->num.has_value());
    CHECK(s->num->s == "20");
    CHECK(s->num->right == doctest::Approx(912.5f));
    CHECK(s->num->mid_y == doctest::Approx(86.6f).epsilon(0.002));
    CHECK(s->num->cap == doctest::Approx(11.5f));
    CHECK(s->num->rgba == kNumNormal);
    CHECK(s->num->alpha == doctest::Approx(1.0f));
    // drawn in the game's order: shadow, base, ornament, icon
    REQUIRE(s->pics.size() == 4);
    CHECK(s->pics[0].art == Art::shadow);
    CHECK(s->pics[1].art == Art::base);
    CHECK(s->pics[2].art == Art::deco);
    CHECK(s->pics[3].art == Art::icon);
}

TEST_CASE("item slot: player 2's at the same height and place in her half as player 1's in his (B024)") {
    const auto p1 = Place(kP1Hud, Bombs(), 341.0f);
    const auto p2 = Place(kP2Hud, Bombs(), 341.0f);
    REQUIRE(p1.has_value());
    REQUIRE(p2.has_value());
    CHECK(MidX(p2->frame) - kP2Hud.x == doctest::Approx(MidX(p1->frame) - kP1Hud.x));
    CHECK(MidY(p2->frame) == doctest::Approx(MidY(p1->frame)));
    CHECK(p2->frame.w == doctest::Approx(p1->frame.w));
    CHECK(p2->assign->y == doctest::Approx(p1->assign->y));
    CHECK(p2->num->right - kP2Hud.x == doctest::Approx(p1->num->right - kP1Hud.x));
    // stacked (top / bottom): her HUD box is the bottom view's, the slot at its top right
    const Box below{0, 540, 1920, 540};
    const Box hud = CoopLocalHud::HudBox(below, 1920, 1080);
    const auto st = Place(hud, Bombs(), 341.0f);
    REQUIRE(st.has_value());
    CHECK(MidY(st->frame) == doctest::Approx(540.0f + 64.5f).epsilon(0.001));
    CHECK(st->frame.x + st->frame.w < hud.x + hud.w);
    // the game's whole HUD at 1080 lines (a full-size view): 2 x player 1's half-size numbers
    const auto big = Place(Box{0, 0, 1920, 1080}, Bombs(), 341.0f);
    CHECK(MidX(big->frame) == doctest::Approx(1773.0f));
    CHECK(MidY(big->frame) == doctest::Approx(129.0f));
}

TEST_CASE("item slot: the icon as large as its picture, as the game's (bomb fills, stick reaches out)") {
    const auto bomb = Place(kP1Hud, Bombs(), 341.0f);
    State st = Bombs();
    st.icon = "Item_DekuStick";
    const auto stick = Place(kP1Hud, st, 683.0f);
    const Pic* b = Find(*bomb, Art::icon);
    const Pic* k = Find(*stick, Art::icon);
    REQUIRE(b != nullptr);
    REQUIRE(k != nullptr);
    CHECK(b->at.w == doctest::Approx(58.0f).epsilon(0.01));    // (sak12: the bomb's picture about 58 px)
    CHECK(k->at.w == doctest::Approx(108.8f).epsilon(0.01));   // (sak12: the stick 103 px of 0.95 of its picture)
    CHECK(MidX(k->at) == doctest::Approx(886.5f));
    CHECK(MidY(k->at) == doctest::Approx(64.5f));
    CHECK(k->at.w > bomb->frame.w);
    // not known yet: drawn as a 341 px one
    const auto unknown = Place(kP1Hud, Bombs(), 0.0f);
    CHECK(Find(*unknown, Art::icon)->at.w == doctest::Approx(b->at.w));
}

TEST_CASE("item slot: none without an item, none in her event, dimmed while she cannot use it") {
    State s = Bombs();
    s.icon.clear();
    CHECK_FALSE(Place(kP2Hud, s, 341.0f).has_value());   // (the game: no item assigned, no slot)
    s = Bombs();
    s.b = BLook::hidden;
    CHECK_FALSE(Place(kP2Hud, s, 341.0f).has_value());
    CHECK_FALSE(Place(Box{}, Bombs(), 341.0f).has_value());
    s = Bombs();
    s.b = BLook::dim;
    const auto dim = Place(kP2Hud, s, 341.0f);
    REQUIRE(dim.has_value());
    CHECK(Find(*dim, Art::icon)->tint == CoopLocalHud::Dimmed(0xFFFFFFFFu));
    CHECK(dim->num->alpha == doctest::Approx(kInvalidAlpha));
    CHECK(Find(*dim, Art::base)->tint == kBaseTint);   // (the frame stays)
    const auto shown = Place(kP2Hud, Bombs(), 341.0f);
    CHECK(Find(*shown, Art::icon)->tint == 0xFFFFFFFFu);
}

TEST_CASE("item slot: the count only for an item with ammo, its colour by the bag") {
    State s = Bombs();
    s.count = {};
    CHECK_FALSE(Place(kP2Hud, s, 341.0f)->num.has_value());
    s.count = {30, 30};
    CHECK(Place(kP2Hud, s, 341.0f)->num->rgba == kNumFull);
    s.count = {0, 30};
    CHECK(Place(kP2Hud, s, 341.0f)->num->s == "0");
    CHECK(Place(kP2Hud, s, 341.0f)->num->rgba == kNumEmpty);
    s.count = {20, 30};
    s.count_on = false;
    CHECK_FALSE(Place(kP2Hud, s, 341.0f)->num.has_value());
}

TEST_CASE("item slot: labels by the keys switch, the low place") {
    State s = Bombs();
    s.keys = Keys::nx;
    auto slot = Place(kP2Hud, s, 341.0f);
    CHECK(slot->short_cut->word == "R");
    CHECK(slot->assign->word == "ZR");
    s.keys = Keys::none;
    slot = Place(kP2Hud, s, 341.0f);
    CHECK_FALSE(slot->short_cut.has_value());
    CHECK_FALSE(slot->assign.has_value());
    CHECK(slot->dots.size() == 4);   // (the dots stay)
    s = Bombs();
    s.low = true;
    const auto low = Place(kP2Hud, s, 341.0f);
    const auto top = Place(kP2Hud, Bombs(), 341.0f);
    CHECK(MidY(low->frame) - MidY(top->frame) == doctest::Approx(60.0f));
    CHECK(MidY(low->dots[0].at) - MidY(top->dots[0].at) == doctest::Approx(60.0f));
    CHECK(low->short_cut->y - top->short_cut->y == doctest::Approx(60.0f));
    CHECK(MidX(low->frame) == doctest::Approx(MidX(top->frame)));
}

TEST_CASE("item slot: a key cap is at least the game's width and grows with a long word") {
    const float u = 0.25f;
    const Cap c{886.5f, 23.0f, kBumperH * u, kCapLetters * u, "RB", kShortEm * u, kGlyphR};
    const Box narrow = CapBox(c, 6.0f, u);
    CHECK(narrow.w == doctest::Approx(kCapW * u));
    CHECK(MidX(narrow) == doctest::Approx(886.5f));
    CHECK(MidY(narrow) == doctest::Approx(23.0f));
    CHECK(narrow.h == doctest::Approx(kBumperH * u));
    const Box wide = CapBox(c, 30.0f, u);
    CHECK(wide.w == doctest::Approx(30.0f + 2 * kCapPad * u));
    CHECK(MidX(wide) == doctest::Approx(886.5f));
}

TEST_CASE("item slot: the count board, fresh and for her current item only") {
    Board b;
    const auto t0 = Board::Clock::now();
    CHECK_FALSE(b.Get("Item_Bomb", t0).has_value());
    b.Set("Item_Bomb", {20, 30}, t0);
    REQUIRE(b.Get("Item_Bomb", t0 + std::chrono::milliseconds(500)).has_value());
    CHECK(*b.Get("Item_Bomb", t0) == Count{20, 30});
    CHECK_FALSE(b.Get("Item_DekuStick", t0).has_value());   // (her item changed: none until the next sample)
    CHECK_FALSE(b.Get("Item_Bomb", t0 + std::chrono::milliseconds(1500)).has_value());
}

TEST_CASE("item slot: with it on, the module's old round item button is not laid out (the draw clears her item)") {
    CoopLocalHud::Stats st;
    st.life = st.max_life = 12;
    st.item = "";   // (coop_local_hud_draw.cpp clears it while the slot is on)
    const auto l = CoopLocalHud::Place(kP2Hud, st, true);
    for (const CoopLocalHud::Piece& p : l.pieces) {
        CHECK(p.art != CoopLocalHud::Art::Icon);
        CHECK(p.art != CoopLocalHud::Art::ItemBase);
    }
    st.item = "Item_Bomb";   // (switch off: the old button, as RC2)
    bool icon = false;
    for (const CoopLocalHud::Piece& p : CoopLocalHud::Place(kP2Hud, st, true).pieces) icon = icon || p.icon == "Item_Bomb";
    CHECK(icon);
}

// ---- The game's button glyphs (fix round 1, review 1 B1) -----------------------------------------------------------

TEST_CASE("item slot: the labels carry the game's glyphs, R over the frame and ZR under it, at player 1's size") {
    const auto s = Place(kP1Hud, Bombs(), 341.0f);
    REQUIRE(s.has_value());
    REQUIRE(s->short_cut.has_value());
    REQUIRE(s->assign.has_value());
    CHECK(s->short_cut->glyph == std::string("\xEE\x81\x85"));   // U+E045, the Switch R (RB on an Xbox pad)
    CHECK(s->assign->glyph == std::string("\xEE\x81\x87"));      // U+E047, the Switch ZR (RT)
    // player 1's glyphs in sak12 (960 x 540 HUD box): em 19 and 24 px (rc2-auto-8: 25.3 and 32 grid units at 0.75 px)
    CHECK(s->short_cut->em == doctest::Approx(19.0f).epsilon(0.01));
    CHECK(s->assign->em == doctest::Approx(24.0f).epsilon(0.01));
    // the glyphs whatever words the fallback uses
    State nx = Bombs();
    nx.keys = Keys::nx;
    const auto n = Place(kP2Hud, nx, 341.0f);
    CHECK(n->short_cut->glyph == std::string(kGlyphR));
    CHECK(n->assign->glyph == std::string(kGlyphZR));
    // at full size (a 1920 x 1080 HUD box) the glyphs are twice as large
    const auto big = Place(Box{0, 0, 1920, 1080}, Bombs(), 341.0f);
    CHECK(big->short_cut->em == doctest::Approx(2.0f * s->short_cut->em));
}

TEST_CASE("item slot: zstd raw frames as Longshot serves the font") {
    std::vector<std::uint8_t> data(70000);
    for (std::size_t i = 0; i < data.size(); i++) data[i] = static_cast<std::uint8_t>(i * 7);
    CHECK(ZstdRaw(ZstdRawFrame(data)) == data);
    CHECK(ZstdRaw(ZstdRawFrame(data, 1000, true)) == data);
    CHECK(ZstdRaw(ZstdRawFrame({1, 2, 3})) == std::vector<std::uint8_t>{1, 2, 3});
    std::vector<std::uint8_t> rle{0x28, 0xB5, 0x2F, 0xFD, 0x20, 5};   // (an RLE block)
    const std::uint32_t h = 1u | (1u << 1) | (4u << 3);
    rle.insert(rle.end(), {static_cast<std::uint8_t>(h), static_cast<std::uint8_t>(h >> 8), static_cast<std::uint8_t>(h >> 16), 9});
    CHECK(ZstdRaw(rle) == std::vector<std::uint8_t>{9, 9, 9, 9});
    auto compressed = ZstdRawFrame({1, 2, 3});
    compressed[10] |= 0x04;   // (block type 2: not decoded)
    CHECK_FALSE(ZstdRaw(compressed));
    auto bad = ZstdRawFrame({1, 2, 3});
    bad[0] = 0;
    CHECK_FALSE(ZstdRaw(bad));
    auto cut = ZstdRawFrame(data);
    cut.resize(cut.size() - 10);
    CHECK_FALSE(ZstdRaw(cut));
    CHECK_FALSE(ZstdRaw(ZstdRawFrame(data), 1000));
}

TEST_CASE("item slot: the .bfotf unpacks to the plain font, and only a font") {
    const auto font = TinyFont(1000, 700, -300);
    CHECK(Deobfuscate(Obfuscate(font, 0x028501a6u)) == font);   // (the game's key, hud.py FONT_KEY)
    CHECK(Deobfuscate(Obfuscate(font, 0x12345678u)) == font);
    auto wrong = Obfuscate(font, 0x028501a6u);
    wrong.push_back(0);
    CHECK_FALSE(Deobfuscate(wrong));   // (the size does not match)
    CHECK_FALSE(Deobfuscate(Obfuscate(std::vector<std::uint8_t>(40, 'x'), 0x028501a6u)));   // (no font in it)
    CHECK_FALSE(Deobfuscate({1, 2, 3}));
    CHECK(PlainFont(ZstdRawFrame(Obfuscate(font, 0x028501a6u))) == font);
    CHECK(PlainFont(Obfuscate(font, 0x028501a6u)) == font);
    CHECK(PlainFont(font) == font);
    CHECK_FALSE(PlainFont({0x28, 0xB5, 0x2F, 0xFD, 0, 0}));
    CHECK_FALSE(PlainFont({}));
}

TEST_CASE("item slot: the glyph's middle lands on the label's middle, as Dear ImGui sizes the font") {
    const auto s = ScaleOf(TinyFont(1000, 700, -300));   // (Longshot's External font: upem 1000, hhea 700 / -300)
    REQUIRE(s);
    CHECK(s->em_per_px == doctest::Approx(1.0f));
    CHECK(s->ascent == doctest::Approx(0.7f));
    const auto slot = Place(kP1Hud, Bombs(), 341.0f);
    for (const Cap* c : {&*slot->short_cut, &*slot->assign}) {
        const KeyText t = KeyTextFor(*c, *s);
        CHECK(t.px == doctest::Approx(c->em));
        CHECK(t.top + s->ascent * t.px - kGlyphMid * c->em == doctest::Approx(c->y));
    }
    // sak12's RB middle at y 23 and RT at y 105 (player 1's half)
    CHECK(slot->short_cut->y == doctest::Approx(23.0f));
    CHECK(slot->assign->y == doctest::Approx(105.3f).epsilon(0.002));
    const auto wide = ScaleOf(TinyFont(2048, 1900, -500));
    REQUIRE(wide);
    CHECK(wide->em_per_px == doctest::Approx(2048.0f / 2400.0f));
    CHECK(KeyTextFor(*slot->short_cut, *wide).px == doctest::Approx(slot->short_cut->em * 2400.0f / 2048.0f));
    CHECK_FALSE(ScaleOf(TinyFont(0, 700, -300)));
    CHECK_FALSE(ScaleOf({1, 2, 3}));
}

TEST_CASE("item slot: the served font is loaded through the table, again only when it changes") {
    namespace fs = std::filesystem;
    const fs::path dir = TestDir("item-slot-test-font");
    fs::remove_all(dir);
    const fs::path served = dir / "External.bfotf.zs";
    WriteBytes(served, ZstdRawFrame(Obfuscate(TinyFont(1000, 700, -300), 0x028501a6u)));
    Rec() = Record{};
    FakeDraw d;
    KeysFont<FakeDraw> font(served);
    std::string said;
    const auto f = font.Get(d, &said);
    REQUIRE(f);
    CHECK(f->first == 41);
    CHECK(f->second.ascent == doctest::Approx(0.7f));
    REQUIRE(Rec().fonts.size() == 1);
    CHECK(fs::exists(Rec().fonts[0]));
    CHECK(said.find("the game's button font") == 0);
    for (int i = 0; i < 2 * KeysFont<FakeDraw>::kRecheck; i++) CHECK(font.Get(d, nullptr)->first == 41);
    CHECK(Rec().fonts.size() == 1);   // (unchanged: not loaded again)
    // the same font in a later launch: the same file (named by its bytes), so the copies do not pile up
    CHECK(fs::path(Rec().fonts[0]).filename() == KeysFileName(TinyFont(1000, 700, -300)));
    KeysFont<FakeDraw> again(served);
    REQUIRE(again.Get(d, nullptr));
    REQUIRE(Rec().fonts.size() == 2);
    CHECK(Rec().fonts[1] == Rec().fonts[0]);
    CHECK(KeysFileName(TinyFont(1000, 700, -300)) != KeysFileName(TinyFont(2048, 700, -300)));
    // a missing font: none, and why (the reason stays between the checks)
    KeysFont<FakeDraw> none(dir / "missing.zs");
    CHECK_FALSE(none.Get(d, &said));
    CHECK(said.find("no served button font") == 0);
    CHECK_FALSE(none.Get(d, &said));
    CHECK(said.find("no served button font") == 0);
    // a file that is no font
    WriteBytes(dir / "junk.zs", {1, 2, 3, 4, 5});
    KeysFont<FakeDraw> junk(dir / "junk.zs");
    CHECK_FALSE(junk.Get(d, &said));
    CHECK(said.find("could not be unpacked") != std::string::npos);
    // Hookshot cannot load it: none, and why
    Rec().font_id = 0;
    const std::size_t before = Rec().fonts.size();
    KeysFont<FakeDraw> refused(served);
    CHECK_FALSE(refused.Get(d, &said));
    CHECK(Rec().fonts.size() == before + 1);
    CHECK(said.find("could not load") != std::string::npos);
    // a draw table without a font loader (an older Hookshot): none, and why
    FakeDraw old;
    old.font = nullptr;
    KeysFont<FakeDraw> no_loader(served);
    CHECK_FALSE(no_loader.Get(old, &said));
    CHECK(said.find("no font loader") != std::string::npos);
    for (const auto& p : Rec().fonts) fs::remove(p);
    fs::remove_all(dir);
}

TEST_CASE("item slot: a label drawn as the game's glyph, centred, in the cap colour, with the served font") {
    Rec() = Record{};
    FakeDraw d;
    const auto slot = Place(kP2Hud, Bombs(), 341.0f);
    const std::optional<std::pair<int, Scale>> font{std::pair{41, Scale{1.0f, 0.7f}}};
    REQUIRE(DrawGlyph(d, font, *slot->short_cut, kCapFill));
    REQUIRE(Rec().calls.size() == 1);
    const Call& c = Rec().calls[0];
    CHECK(c.what == "text");
    CHECK(c.s == std::string(kGlyphR));
    CHECK(c.font == 41);   // (drawn with the served font, not the HUD's)
    CHECK(c.rgba == kCapFill);
    CHECK(c.px == doctest::Approx(slot->short_cut->em));
    CHECK(c.x + 0.5f * 0.9f * c.px == doctest::Approx(slot->short_cut->x));   // (centred: the fake's width is 0.9 px)
    CHECK(c.x + 0.5f * 0.9f * c.px - 960.0f == doctest::Approx(886.5f));       // (her half, player 1's place)
    CHECK(Rec().font_now == 0);   // (the font handed back)
    CHECK(DrawGlyph(d, font, *slot->assign, kCapFill));
    CHECK(Rec().calls.back().s == std::string(kGlyphZR));
    // no rectangle: the glyph is the game's whole prompt, not a box with a word
    for (const Call& k : Rec().calls) CHECK(k.what != "rect");
    // cannot: the caller draws the fallback cap
    CHECK_FALSE(DrawGlyph(d, std::nullopt, *slot->short_cut, kCapFill));
    CHECK_FALSE(DrawGlyph(d, std::optional<std::pair<int, Scale>>{std::pair{0, Scale{}}}, *slot->short_cut, kCapFill));
    Cap bare = *slot->short_cut;
    bare.glyph.clear();
    CHECK_FALSE(DrawGlyph(d, font, bare, kCapFill));
    FakeDraw no_text;
    no_text.text = nullptr;
    CHECK_FALSE(DrawGlyph(no_text, font, *slot->short_cut, kCapFill));
    CHECK(Rec().calls.size() == 2);   // (nothing drawn by the refusals)
}

TEST_CASE("item slot: the real served font unpacks and has the R and ZR glyphs") {
    // ITEM_SLOT_SERVED_FONT: the game folder's cache/prompts/External.bfotf.zs (tools/check.sh: the RC2 game's)
    const char* p = std::getenv("ITEM_SLOT_SERVED_FONT");
    if (p == nullptr || *p == '\0' || !std::filesystem::exists(p)) {
        MESSAGE("ITEM_SLOT_SERVED_FONT not set or missing: the real font is not checked");
        return;
    }
    const auto plain = PlainFont(ReadFile(p));
    REQUIRE(plain);
    CHECK(std::memcmp(plain->data(), "OTTO", 4) == 0);
    const auto scale = ScaleOf(*plain);
    REQUIRE(scale);
    CHECK(scale->ascent > 0.3f);
    CHECK(scale->ascent < 1.0f);
    CHECK(MapsCodePoint(*plain, 0xE045));
    CHECK(MapsCodePoint(*plain, 0xE047));
    MESSAGE("real served font: " << plain->size() << " bytes, em/px " << scale->em_per_px << ", ascent " << scale->ascent);
}
