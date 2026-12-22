// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_puppet_config.h"

#include <cstdlib>
#include <utility>

namespace CoopPuppetConfig {
namespace {

bool On(const std::string& v) {
    return !v.empty() && v != "0";
}

}  // namespace

CoopPuppet::PlannerSettings Settings(const EnvFn& env, const std::function<bool()>& pack_green,
                                     std::vector<std::string>* log, const PackTunicsFn& pack_tunics,
                                     const PackLookFn& pack_look) {
    CoopPuppet::PlannerSettings settings;
    // The test puppet has its own switch: the logs alone must not put a
    // second Link in the game (Alex's run of 2026-11-09 with the logs on).
    settings.debug = On(env("LICHII_COOP_TEST_PUPPET"));
    settings.test_full = settings.debug && On(env("LICHII_COOP_TEST_PUPPET_FULL"));
    if (settings.test_full) {
        if (const auto cycle = env("LICHII_COOP_TEST_PUPPET_FX_CYCLE_MS"); !cycle.empty()) {
            settings.test_fx_cycle_ms = std::strtoull(cycle.c_str(), nullptr, 10);
        }
    }
    settings.debug_anim = On(env("LICHII_COOP_DEBUG_ANIM"));
    if (auto actor = env("LICHII_COOP_PUPPET_ACTOR"); !actor.empty()) {
        settings.actor = std::move(actor);
    }
    settings.native_player = On(env("LICHII_COOP_NATIVE_PLAYER"));
    bool pack_plain = false;
    if (const auto tunics = env("LICHII_COOP_TUNICS"); tunics == "0" || tunics == "off") {
        settings.tunics = false;
    } else if (pack_tunics) {
        // A pack without the tunic puppets: the game refuses CoopPuppet_<Age>_<Colour>
        // (not in its ActorInfo), so every puppet is the plain one it has.
        if (const auto has = pack_tunics(); has && !*has) {
            settings.tunics = false;
            pack_plain = true;
            if (log != nullptr) {
                log->push_back("coop: the puppet pack has no tunic colours (made before them): every puppet is "
                               "the plain one; run make-puppet-pack again for the colours");
            }
        }
    }
    // The kit's tools/release/kit/scripts/kit-paths.ps1 Set-KitSelfTunic. Only
    // with a pack that has the green puppets (a hand-set switch and an older
    // pack must not leave green players without a puppet).
    if (const auto self = env("LICHII_COOP_SELF_TUNIC"); !self.empty() && self != "green") {
        settings.green_puppet = pack_green();
        if (log != nullptr) {
            log->push_back("coop: your Link wears " + self + "; green players " +
                           (settings.green_puppet
                                ? "get CoopPuppet_<Age>_Green"
                                : "get the plain puppet (the pack has no green puppet; make it again)"));
        }
    }
    if (const auto items = env("LICHII_COOP_LOOK_ITEMS"); pack_look && items != "0" && items != "off") {
        auto look = pack_look();
        settings.look_items = std::move(look.actors);
        settings.look_copies = settings.look_items.empty() ? 0 : look.copies;
        if (log != nullptr && settings.look_copies > 0) {
            log->push_back("coop: the puppet pack has " + std::to_string(settings.look_items.size()) +
                           " coloured items in " + std::to_string(settings.look_copies) +
                           " copies (gear colours on the puppets)");
        }
    }
    if (log != nullptr) {
        log->push_back(std::string("coop: puppets on, actor ") +
                       (settings.actor.empty() ? "by age" : settings.actor) +
                       (settings.tunics  ? ""
                        : pack_plain     ? ", tunics off (the pack has none)"
                                         : ", tunics off (LICHII_COOP_TUNICS=0)") +
                       (settings.native_player && settings.actor.empty()
                            ? ", NATIVE PLAYER TEST (LICHII_COOP_NATIVE_PLAYER): the game's own "
                              "Player_<Age>, left alone"
                            : "") +
                       (settings.debug ? ", test puppet beside you" : ""));
    }
    return settings;
}

}  // namespace CoopPuppetConfig

#ifdef LICHII_COOP

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>

#include "common/logging.h"
#include "coop_pack_dir.h"
#include "coop_face.h"
#include "coop_face_own.h"
#include "coop_warp_fx.h"

namespace CoopPuppetConfig {
namespace {

std::string Env(const char* name) {
#ifdef _MSC_VER
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) {
        return {};
    }
    std::string out(value);
    std::free(value);
    return out;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string();
#endif
}

// Every mod folder's coop_puppet.json under LoadDir/<title id>, as
// coop_spawn's PackStandIns looks. LoadDir is the emulator's load/ or
// Hookshot's mods\contents (hookshot/compat/common/fs/path_util.h).
std::vector<std::string> PackManifests() {
    std::vector<std::string> out;
    std::error_code ec;
    const auto title = CoopPackDir::ModsDir();
    for (const auto& mod : std::filesystem::directory_iterator(title, ec)) {
        std::ifstream in(mod.path() / "coop_puppet.json", std::ios::binary);
        if (!in) {
            continue;
        }
        out.emplace_back((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }
    return out;
}

bool PackGreenPuppets() {
    for (const auto& text : PackManifests()) {
        if (CoopPuppet::PackHasGreenPuppets(text)) {
            return true;
        }
    }
    return false;
}

// Any manifest with tunic puppets; std::nullopt with no manifest at all.
std::optional<bool> PackTunicPuppets() {
    const auto manifests = PackManifests();
    if (manifests.empty()) {
        return std::nullopt;
    }
    for (const auto& text : manifests) {
        if (CoopPuppet::PackHasTunicPuppets(text)) {
            return true;
        }
    }
    return false;
}

// Saria's own lid poses (coop_face.txt beside a coop_puppet.json, puppet_pack.saria_face at pack build): the first
// mod folder's that parses.
void PackFacePoses() {
    std::error_code ec;
    const auto title = CoopPackDir::ModsDir();
    for (const auto& mod : std::filesystem::directory_iterator(title, ec)) {
        std::ifstream in(mod.path() / "coop_face.txt", std::ios::binary);
        if (!in) {
            continue;
        }
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (auto poses = CoopFace::ParseLidPoses(text)) {
            LOG_INFO(Core, "coop: face: her own lid poses from the puppet pack ({} closed, {} angry bones): lids own",
                     poses->closed.size(), poses->angry.size());
            CoopFace::SetPackLidPoses(std::move(poses));
            return;
        }
    }
    LOG_INFO(Core, "coop: face: the puppet pack has no coop_face.txt (made before her own lid poses): her lids by "
                   "bones or swing; make the pack again for her own closed eyes");
}

// Saria's own face (coop_face_own.txt beside coop_face.txt, puppet_pack.saria_face_own: her resting face, her
// expressions, her face animations; coop_face_own.h): the first mod folder's that parses. Used only by local split's
// player 2 (her face in play and in her pause close-up), and read when she first asks: the normal co-op game never
// does. LICHII_COOP_FACE_OWN=0: not read.
std::shared_ptr<const CoopFaceOwn::Data> ReadFaceOwn() {
    if (Env("LICHII_COOP_FACE_OWN") == "0") {
        LOG_INFO(Core, "coop: face: her own face file is off (LICHII_COOP_FACE_OWN=0)");
        return nullptr;
    }
    std::error_code ec;
    const auto title = CoopPackDir::ModsDir();
    for (const auto& mod : std::filesystem::directory_iterator(title, ec)) {
        std::ifstream in(mod.path() / "coop_face_own.txt", std::ios::binary);
        if (!in) {
            continue;
        }
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (auto own = CoopFaceOwn::Parse(text)) {
            std::size_t samples = 0;
            for (const auto& [name, clip] : own->clips) samples += clip.samples.size();
            LOG_INFO(Core, "coop: face: her own face from the puppet pack ({} rest bones, {} expressions, {} animations, {} "
                           "samples): local split's player 2",
                     own->rest.size(), own->poses.size(), own->clips.size(), samples);
            return std::make_shared<const CoopFaceOwn::Data>(std::move(*own));
        }
    }
    LOG_INFO(Core, "coop: face: the puppet pack has no coop_face_own.txt: her face rests at her bind, her pause close-up's "
                   "face is still");
    return nullptr;
}

// The first manifest with item copies.
CoopPuppet::LookItems PackLook() {
    for (const auto& text : PackManifests()) {
        if (auto items = CoopPuppet::PackLookItems(text); items.copies > 0) {
            return items;
        }
    }
    return {};
}

}  // namespace

void Configure() {
    std::vector<std::string> lines;
    auto settings = Settings(Env, PackGreenPuppets, &lines, PackTunicPuppets, PackLook);
    for (const auto& text : PackManifests()) {   // (Saria's tunic outfits: DressSaria)
        if (text.find("\"CoopSaria_Child_Goron\"") != std::string::npos) settings.saria_outfits = true;
        if (text.find("\"CoopSaria_Adult\"") != std::string::npos) settings.saria_adult = true;
    }
    for (const auto& line : lines) {
        LOG_INFO(Core, "{}", line);
    }
    PackFacePoses();
    CoopFaceOwn::SetPackLoader(ReadFaceOwn);
    // The warp effects' lead (2026-11-16): the Planner asks the warp watcher whether to hold a puppet.
    // (none with the effects or their lead off: LICHII_COOP_WARP_FX=0, LICHII_COOP_WARP_FX_LEAD=0)
    if (Env("LICHII_COOP_WARP_FX") != "0" && Env("LICHII_COOP_WARP_FX_LEAD") != "0") {
        settings.warp_hold_shown = [](std::uint8_t number, CoopPuppet::Vec3* at) { return CoopWarpFx::HoldShownNow(number, at); };
        settings.warp_hold_hidden = [](std::uint8_t number) { return CoopWarpFx::HoldHiddenNow(number); };
    }
    const auto verbose = Env("LICHII_COOP_DEBUG_PUPPET");
    CoopPuppet::Configure(std::move(settings), On(verbose),
                          [](const std::string& line) { LOG_INFO(Core, "{}", line); });
}

}  // namespace CoopPuppetConfig

#endif  // LICHII_COOP
