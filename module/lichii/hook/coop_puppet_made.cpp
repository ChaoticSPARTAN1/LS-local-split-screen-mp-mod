// SPDX-License-Identifier: GPL-3.0-or-later
// Puppet actors the game has handed over but not finished (coop_puppet_made.h). Credit: ChaoticSPARTAN1.
#include "coop_puppet_made.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace CoopPuppetMade {

namespace {

std::string Hex(std::uint64_t v) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "0x%llx", static_cast<unsigned long long>(v));
    return buf;
}

template <typename T>
bool ReadAt(const Memory& memory, std::uint64_t address, T& out) {
    return address != 0 && memory.read && memory.read(address, &out, sizeof(T));
}

// Whether the actor's name (the char* at actor + layout.name) reads as exactly `name`.
bool NameIs(const Memory& memory, const Layout& layout, std::uint64_t actor, const std::string& name) {
    std::uint64_t text = 0;
    if (name.empty() || name.size() >= 64 || !ReadAt(memory, actor + layout.name, text) || text == 0) return false;
    char got[64] = {};
    if (!memory.read(text, got, name.size() + 1)) return false;
    return got[name.size()] == 0 && std::string_view(got, name.size()) == name;
}

}  // namespace

Mode ModeFrom(const char* value) {
    if (value == nullptr || *value == 0) return Mode::local;
    const std::string_view v(value);
    if (v == "0" || v == "off") return Mode::off;
    if (v == "1" || v == "on") return Mode::on;
    return Mode::local;
}

Mode TheMode() {
    static const Mode mode = ModeFrom(std::getenv("LICHII_COOP_PUPPET_KEEP_MADE"));
    return mode;
}

Timeout Keeper::OnTimeout(bool on, bool have, std::uint32_t state, bool fallback, std::uint64_t waited_ms) {
    if (!on || !have || Gone(state)) return Timeout::retry;
    if (fallback || waited_ms > kStuckMs) return Timeout::give_up;
    return Timeout::wait;
}

std::string Keeper::Who(const Kept& k) {
    return "P" + std::to_string(k.number) + ": the " + k.name + " actor " + Hex(k.actor) + " given up on";
}

bool Keeper::Holds(std::uint64_t actor) const {
    return std::any_of(kept_.begin(), kept_.end(), [actor](const Kept& k) { return k.actor == actor; });
}

void Keeper::GiveUp(const Memory& memory, const Layout& layout, std::uint8_t number, const std::string& name,
                    std::uint64_t actor, std::uint64_t vtable, std::uint64_t now_ms, const Log& log) {
    (void)now_ms;
    if (actor == 0 || vtable == 0 || Holds(actor)) return;
    if (kept_.size() >= kMost) {
        if (log) log("P" + std::to_string(number) + ": too many unfinished actors kept; " + Hex(actor) + " is not watched");
        return;
    }
    Kept k;
    k.number = number;
    k.name = name;
    k.actor = actor;
    k.vtable = vtable;
    k.named = NameIs(memory, layout, actor, name);
    kept_.push_back(k);
    if (log) log(Who(k) + " is kept in mind: deleted as soon as the game has finished making it");
}

void Keeper::Frame(const Memory& memory, const Layout& layout, const std::vector<std::uint64_t>& in_use,
                   std::uint64_t now_ms, const Log& log) {
    const auto say = [&log](const std::string& line) {
        if (log) log(line);
    };
    for (auto it = kept_.begin(); it != kept_.end();) {
        Kept& k = *it;
        if (k.actor == asking_) {   // (its delete call is being made this frame)
            ++it;
            continue;
        }
        std::uint64_t vtable = 0;
        std::uint32_t state = 0;
        if (!ReadAt(memory, k.actor, vtable) || vtable != k.vtable || !ReadAt(memory, k.actor + layout.state, state)) {
            say(Who(k) + " is gone (the game freed it)");
            it = kept_.erase(it);
            continue;
        }
        if (Gone(state)) {
            say(Who(k) + (k.asks > 0 ? " is deleted" : " is gone (the game deleted it)") + " (state " +
                std::to_string(state) + ")");
            it = kept_.erase(it);
            continue;
        }
        if (std::find(in_use.begin(), in_use.end(), k.actor) != in_use.end() ||
            (k.named && !NameIs(memory, layout, k.actor, k.name))) {
            say(Who(k) + ": that address is another actor now; left alone");
            it = kept_.erase(it);
            continue;
        }
        if (state == layout.present) {
            if (!k.parked) {
                std::array<float, 3> at{};
                if (ReadAt(memory, k.actor + layout.position, at) && std::isfinite(at[0]) && std::isfinite(at[1]) &&
                    std::isfinite(at[2])) {
                    at[1] -= layout.drop;
                    k.park = at;
                    k.parked = true;
                    say(Who(k) + " is finished by the game now: parked under the floor and deleted");
                }
            }
            if (k.parked && memory.write) {
                memory.write(k.actor + layout.position, k.park.data(), sizeof k.park);
                memory.write(k.actor + layout.position_request, k.park.data(), sizeof k.park);
            }
            if (k.parked && k.asks >= kAsks && now_ms - k.asked_ms >= kAskAgainMs) {
                say(Who(k) + ": the game did not delete it after " + std::to_string(kAsks) +
                    " asks; it stays parked under the floor until the scene goes");
                it = kept_.erase(it);
                continue;
            }
        }
        ++it;
    }
}

std::optional<std::uint64_t> Keeper::NextDelete(std::uint64_t now_ms) {
    if (asking_ != 0) return std::nullopt;
    for (Kept& k : kept_) {
        if (!k.parked || k.asks >= kAsks || (k.asks > 0 && now_ms - k.asked_ms < kAskAgainMs)) continue;
        ++k.asks;
        k.asked_ms = now_ms;
        asking_ = k.actor;
        return k.actor;
    }
    return std::nullopt;
}

void Keeper::Asked(std::uint64_t result, const Log& log) {
    for (const Kept& k : kept_) {
        if (k.actor == asking_ && log) log(Who(k) + ": delete requested (returned " + Hex(result & 0xff) + ")");
    }
    asking_ = 0;
}

void Keeper::NotAsked() {
    for (Kept& k : kept_) {
        if (k.actor == asking_ && k.asks > 0) {
            --k.asks;   // (the cave did not make the call: asked again next frame)
            k.asked_ms = 0;
        }
    }
    asking_ = 0;
}

}  // namespace CoopPuppetMade
