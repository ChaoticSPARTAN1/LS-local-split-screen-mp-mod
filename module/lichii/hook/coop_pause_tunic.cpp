// SPDX-License-Identifier: GPL-3.0-or-later
// The pause close-up's Saria in the equipped tunic's outfit (coop_pause_tunic.h). Credit: ChaoticSPARTAN1.
#include "coop_pause_tunic.h"

#include <cstdlib>

namespace CoopPauseTunic {

namespace {
bool Off(const char* v, std::string_view also = {}) {
    if (v == nullptr) return false;
    const std::string_view s(v);
    return s == "0" || s == "off" || (!also.empty() && s == also);
}
}  // namespace

Tunic TunicOf(std::string_view armor, bool adult) {
    if (!adult) return Tunic::kokiri;
    if (armor == "Armor_Adult_Goron") return Tunic::goron;
    if (armor == "Armor_Adult_Zora") return Tunic::zora;
    return Tunic::kokiri;
}

std::string_view Name(Tunic t) {
    switch (t) {
    case Tunic::goron: return "Goron";
    case Tunic::zora: return "Zora";
    case Tunic::kokiri: break;
    }
    return "Kokiri";
}

std::string ActorFor(bool adult, Tunic t) {
    if (!adult) return "CoopPouchSaria_Child";
    std::string actor = "CoopPouchSaria_Adult";
    if (t != Tunic::kokiri) actor += "_" + std::string(Name(t));
    return actor;
}

std::string OutfitActor(bool adult, Tunic t) {
    std::string actor = adult ? "CoopPouchSaria_Adult" : "CoopPouchSaria_Child";
    if (t != Tunic::kokiri) actor += "_" + std::string(Name(t));
    return actor;
}

Tunic Wanted(CoopSariaOutfit::Outfit outfit, std::string_view equipped, bool adult) {
    return kAll[CoopSariaOutfit::PauseTunic(outfit, equipped, adult)];
}

Switches Switches::From(const char* tunic, const char* live) {
    Switches s;
    s.on = !Off(tunic, "green");
    s.live = !Off(live);
    return s;
}

Switches Switches::FromEnv() {
    return From(std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_TUNIC"),
                std::getenv("LICHII_COOP_LOCAL_P2_PAUSE_SARIA_TUNIC_LIVE"));
}

std::optional<Tunic> NextToMake(const Set& set, bool adult, const Switches& sw, bool kid_outfits) {
    if (!set.made[Index(Tunic::kokiri)]) return Tunic::kokiri;   // (her green one: always, as before)
    if ((!adult && !kid_outfits) || !sw.on) return std::nullopt;
    for (const Tunic t : {Tunic::goron, Tunic::zora}) {
        const std::size_t i = Index(t);
        if (set.pack[i] && !set.made[i] && !set.given_up[i]) return t;
    }
    return std::nullopt;
}

Tunic Pick(Tunic want, const Set& set, const Switches& sw) {
    return sw.on && set.made[Index(want)] ? want : Tunic::kokiri;
}

Swap SwapInMenu(std::uint32_t from, std::uint32_t to, bool both_hers, const Switches& sw) {
    if (!both_hers) return from != addr::kStatePresent ? Swap::link : Swap::none;   // (as before the outfits)
    if (from == addr::kStateAsleep) return Swap::link;
    if (!sw.on || !sw.live) return Swap::none;
    return from == addr::kStatePresent && to == addr::kStateAsleep ? Swap::live : Swap::wait;
}

}  // namespace CoopPauseTunic
