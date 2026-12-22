// SPDX-License-Identifier: GPL-3.0-or-later
// The B117 audit (RC3.0.1): every module-drawn picture keeps its alpha from the HUD pack's file to the RGBA the module
// hands the overlay (CoopPng, hookshot/src/coop_png.h). The overlay draws that RGBA as straight alpha (Dear ImGui's
// RGBA32 texture, SRC_ALPHA / ONE_MINUS_SRC_ALPHA), so a picture is see-through exactly where its decoded alpha is.
// Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "coop_png.h"

namespace {

std::uint32_t Crc(const std::uint8_t* p, std::size_t n, std::uint32_t c = 0xFFFFFFFFu) {
    for (std::size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return c;
}
void Put32(std::vector<std::uint8_t>& v, std::uint32_t x) {
    v.insert(v.end(), {static_cast<std::uint8_t>(x >> 24), static_cast<std::uint8_t>(x >> 16), static_cast<std::uint8_t>(x >> 8),
                       static_cast<std::uint8_t>(x)});
}
void Chunk(std::vector<std::uint8_t>& png, const char* tag, const std::vector<std::uint8_t>& body) {
    Put32(png, static_cast<std::uint32_t>(body.size()));
    std::vector<std::uint8_t> t(tag, tag + 4);
    t.insert(t.end(), body.begin(), body.end());
    png.insert(png.end(), t.begin(), t.end());
    Put32(png, Crc(t.data(), t.size()) ^ 0xFFFFFFFFu);
}
// zlib around one stored deflate block (no compression).
std::vector<std::uint8_t> Zlib(const std::vector<std::uint8_t>& raw) {
    std::vector<std::uint8_t> z{0x78, 0x01, 0x01};
    const auto n = static_cast<std::uint16_t>(raw.size());
    z.insert(z.end(), {static_cast<std::uint8_t>(n), static_cast<std::uint8_t>(n >> 8), static_cast<std::uint8_t>(~n),
                       static_cast<std::uint8_t>(~n >> 8)});
    z.insert(z.end(), raw.begin(), raw.end());
    std::uint32_t s1 = 1, s2 = 0;
    for (const std::uint8_t c : raw) s1 = (s1 + c) % 65521, s2 = (s2 + s1) % 65521;
    Put32(z, s2 << 16 | s1);
    return z;
}
// A w x h picture of colour type `type` (8-bit), rows of `channels` bytes a pixel, filter 0, with extra chunks before IDAT.
std::vector<std::uint8_t> Png(int w, int h, int type, const std::vector<std::uint8_t>& pixels,
                              const std::vector<std::pair<const char*, std::vector<std::uint8_t>>>& extra) {
    std::vector<std::uint8_t> png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    std::vector<std::uint8_t> ihdr;
    Put32(ihdr, static_cast<std::uint32_t>(w));
    Put32(ihdr, static_cast<std::uint32_t>(h));
    ihdr.insert(ihdr.end(), {8, static_cast<std::uint8_t>(type), 0, 0, 0});
    Chunk(png, "IHDR", ihdr);
    for (const auto& [tag, body] : extra) Chunk(png, tag, body);
    const std::size_t row = pixels.size() / static_cast<std::size_t>(h);
    std::vector<std::uint8_t> raw;
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), pixels.begin() + static_cast<long>(row) * y, pixels.begin() + static_cast<long>(row) * (y + 1));
    }
    Chunk(png, "IDAT", Zlib(raw));
    Chunk(png, "IEND", {});
    return png;
}
int AlphaAt(const CoopPng::Image& img, int x, int y) { return img.rgba[(static_cast<std::size_t>(y) * img.width + x) * 4 + 3]; }

}  // namespace

TEST_CASE("png alpha B117: an RGB picture's tRNS colour key is see-through, the rest opaque") {
    // 3 x 2: the key colour (10, 20, 30) at (0,0) and (2,1)
    const std::vector<std::uint8_t> px{10, 20, 30, 200, 0, 0, 0, 0, 255, 1, 2, 3, 9, 20, 30, 10, 20, 30};
    const auto png = Png(3, 2, 2, px, {{"tRNS", {0, 10, 0, 20, 0, 30}}});
    const auto img = CoopPng::Decode(png.data(), png.size());
    REQUIRE(img.has_value());
    CHECK(AlphaAt(*img, 0, 0) == 0);
    CHECK(AlphaAt(*img, 1, 0) == 255);
    CHECK(AlphaAt(*img, 2, 0) == 255);
    CHECK(AlphaAt(*img, 0, 1) == 255);
    CHECK(AlphaAt(*img, 1, 1) == 255);   // (9, 20, 30): close to the key is not the key
    CHECK(AlphaAt(*img, 2, 1) == 0);
    // its colour stays as in the file (straight alpha, never premultiplied)
    CHECK(img->rgba[0] == 10);
    CHECK(img->rgba[1] == 20);
    CHECK(img->rgba[2] == 30);
    // the switch off (LICHII_COOP_PNG_TRNS=0): RC3.0's reading, every pixel opaque
    const auto old = CoopPng::Decode(png.data(), png.size(), false);
    REQUIRE(old.has_value());
    CHECK(AlphaAt(*old, 0, 0) == 255);
}

TEST_CASE("png alpha B117: a grey picture's tRNS key, and a 16-bit key that no 8-bit sample matches") {
    const std::vector<std::uint8_t> px{7, 8, 7, 0};
    const auto keyed = Png(2, 2, 0, px, {{"tRNS", {0, 7}}});
    const auto a = CoopPng::Decode(keyed.data(), keyed.size());
    REQUIRE(a.has_value());
    CHECK(AlphaAt(*a, 0, 0) == 0);
    CHECK(AlphaAt(*a, 1, 0) == 255);
    CHECK(AlphaAt(*a, 0, 1) == 0);
    CHECK(AlphaAt(*a, 1, 1) == 255);
    const auto wide = Png(2, 2, 0, px, {{"tRNS", {1, 7}}});   // 0x0107: past 8 bits
    const auto b = CoopPng::Decode(wide.data(), wide.size());
    REQUIRE(b.has_value());
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x) CHECK(AlphaAt(*b, x, y) == 255);
}

TEST_CASE("png alpha B117: a palette's tRNS and straight RGBA keep their alpha exactly") {
    const auto pal = Png(3, 1, 3, {0, 1, 2}, {{"PLTE", {255, 0, 0, 0, 255, 0, 0, 0, 255}}, {"tRNS", {0, 128}}});
    const auto p = CoopPng::Decode(pal.data(), pal.size());
    REQUIRE(p.has_value());
    CHECK(AlphaAt(*p, 0, 0) == 0);
    CHECK(AlphaAt(*p, 1, 0) == 128);
    CHECK(AlphaAt(*p, 2, 0) == 255);   // (no tRNS entry: opaque)
    const auto rgba = Png(2, 1, 6, {200, 100, 50, 128, 255, 255, 255, 0}, {});
    const auto r = CoopPng::Decode(rgba.data(), rgba.size());
    REQUIRE(r.has_value());
    CHECK(r->rgba == std::vector<std::uint8_t>{200, 100, 50, 128, 255, 255, 255, 0});   // byte for byte, no premultiply
}

TEST_CASE("png alpha B117: every HUD pack picture decodes and the icons keep a see-through background") {
    namespace fs = std::filesystem;
    // (coop_tests runs in Coop-v3; LICHII_COOP_TEST_HUD_PACK=<folder> for another pack)
    std::vector<fs::path> candidates;
    if (const char* e = std::getenv("LICHII_COOP_TEST_HUD_PACK"); e != nullptr && *e) candidates.emplace_back(e);
    for (const char* rc : {"rc3.0.1", "rc3.0", "rc2.4"})
        candidates.push_back(fs::path(rc) / "data/game/mods/contents/0400486024DEC000/coop-puppet/coop_hud");
    fs::path pack;
    std::error_code ec;
    for (const auto& c : candidates)
        if (fs::is_directory(c, ec)) {
            pack = c;
            break;
        }
    if (pack.empty()) {   // (review 1: said as a warning, never a silent pass; coop_tests runs in Coop-v3 in our builds)
        WARN_MESSAGE(false, "no HUD pack found from " << fs::current_path(ec).string() << ": the pack scan is NOT run "
                            "(LICHII_COOP_TEST_HUD_PACK=<coop_hud folder>)");
        return;
    }
    int pictures = 0, icons = 0;
    for (auto it = fs::recursive_directory_iterator(pack, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file() || it->path().extension() != ".png") continue;
        const auto img = CoopPng::Load(it->path());
        INFO(it->path().string());
        REQUIRE(img.has_value());   // (a picture the module cannot read is drawn plainly or not at all)
        ++pictures;
        const std::string dir = it->path().parent_path().filename().string();
        const std::string name = it->path().filename().string();
        if (dir == "icons" || name.rfind("dpad-slot-", 0) == 0 || name == "slot-bg.png") {
            ++icons;
            // the four corners see-through: the picture has no background of its own
            const int w = img->width, h = img->height;
            CHECK(AlphaAt(*img, 0, 0) == 0);
            CHECK(AlphaAt(*img, w - 1, 0) == 0);
            CHECK(AlphaAt(*img, 0, h - 1) == 0);
            CHECK(AlphaAt(*img, w - 1, h - 1) == 0);
            std::size_t clear = 0;
            for (std::size_t i = 3; i < img->rgba.size(); i += 4) clear += img->rgba[i] == 0;
            CHECK(clear * 5 > img->rgba.size() / 4);   // (at least a fifth of it see-through)
        }
        if (name == "dpad-slot-base.png") {
            // (review 1) the badge's alpha is a clean shape, not a speckled field: almost no pixel is partly see-through
            std::size_t part = 0, n = img->rgba.size() / 4;
            for (std::size_t i = 3; i < img->rgba.size(); i += 4) part += img->rgba[i] > 0 && img->rgba[i] < 224;
            CHECK(part * 20 < n);   // (under 5 %)
        }
    }
    MESSAGE("HUD pack " << pack.string() << ": " << pictures << " pictures, " << icons << " icons and slot pictures checked");
    CHECK(pictures > 100);
    CHECK(icons > 40);
}
